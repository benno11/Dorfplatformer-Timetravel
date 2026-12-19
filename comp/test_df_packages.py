import io
import json
from pathlib import Path
import tempfile
import unittest

import df_packages as p


class Response(io.BytesIO):
    def __init__(self, data, status, headers=None):
        super().__init__(data)
        self.status = status
        self.headers = headers or {}


class PackagesTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.base = Path(self.temp.name)
        self.root = self.base / "installed"
        self.old = self.root / "versions/499"
        old_source = self.base / "old-source"
        self.new = self.base / "new"
        self.out = self.base / "old-packages"
        self.calls = []
        for folder, version in ((old_source, 499), (self.new, 567)):
            for name, value in {
                "assets/config.json": json.dumps({"version": "3.0.0", "version_id": version, "update_edition": "full"}).encode(),
                "platformer": b"executable",
                "assets/sfx/click.wav": b"same-click",
                "assets/sfx/jump.wav": b"new-jump" if version == 567 else b"old-jump",
                "assets/music/theme.ogg": b"same music",
                "assets/images/background.png": b"same image",
                "assets/menus/main.menu": b"same menu",
            }.items():
                path = folder / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(value)
        (old_source / "assets/obsolete.txt").write_text("obsolete")
        p.create(old_source, self.out, "linux-x64", "full")
        old_index = json.loads((self.out / p.INDEX).read_bytes())
        # The first published DFPKG indexes did not include compressed hashes.
        for package in old_index["packages"]:
            for entry in package["files"]:
                entry.pop("frame_sha256", None)
        p.install(old_index, "https://example.test/", self.root, open_request=self.transport)
        self.old_index = old_index
        self.out = self.base / "packages"
        p.create(self.new, self.out, "linux-x64", "full")
        self.index = json.loads((self.out / p.INDEX).read_bytes())
        self.calls = []

    def transport(self, url, headers, full=False, corrupt=False):
        name = url.rsplit("/", 1)[-1]
        data = (self.out / name).read_bytes()
        first, last = map(int, headers["Range"].split("=")[1].split("-"))
        self.calls.append((name, first, last))
        if full:
            return Response(data, 200)
        part = data[first:last+1]
        if corrupt:
            part = bytes([part[0] ^ 1]) + part[1:]
        return Response(part, 206, {"Content-Range": f"bytes {first}-{last}/{len(data)}"})

    def test_only_changed_frames_and_atomic_switch(self):
        final = p.install(self.index, "https://example.test/", self.root, open_request=self.transport)
        self.assertEqual((self.root / "current_version.txt").read_text().strip(), "567")
        self.assertEqual((final / "assets/sfx/jump.wav").read_bytes(), b"new-jump")
        self.assertFalse((final / "assets/obsolete.txt").exists())
        self.assertTrue((self.old / "assets/obsolete.txt").exists())
        self.assertEqual(len(self.calls), 2)
        sfx = next(x for x in self.index["packages"] if x["category"] == "sfx")
        jump = next(x for x in sfx["files"] if x["path"].endswith("jump.wav"))
        self.assertIn((sfx["name"], jump["offset"], jump["offset"] + jump["length"] - 1), self.calls)
        self.assertFalse(any("music-" in name or "images-" in name or "menus-" in name for name, *_ in self.calls))
        for package in self.index["packages"]:
            archive = self.root / "packages" / package["name"]
            self.assertEqual(p.file_hash(archive), package["sha256"])
            self.assertTrue(archive.with_suffix(".dfpkg.json").is_file())

    def test_range_unsupported(self):
        result = p.install(self.index, "https://example.test/", self.root,
                           open_request=lambda u,h: self.transport(u,h,full=True))
        self.assertEqual((result / "assets/sfx/jump.wav").read_bytes(), b"new-jump")
        self.assertEqual(len(self.calls), 2)

    def test_corruption_preserves_old_build(self):
        with self.assertRaises((ValueError, p.zlib.error)):
            p.install(self.index, "https://example.test/", self.root,
                      open_request=lambda u,h: self.transport(u,h,corrupt=True))
        self.assertEqual((self.root / "current_version.txt").read_text().strip(), "499")
        self.assertFalse((self.root / "versions/567").exists())
        self.assertFalse((self.root / ".df-package-update.lock").exists())

    def test_deterministic(self):
        other = self.base / "other"
        p.create(self.new, other, "linux-x64", "full")
        self.assertEqual((other / p.INDEX).read_bytes(), (self.out / p.INDEX).read_bytes())

    def test_target_identity(self):
        with self.assertRaises(ValueError):
            p.validate(self.index, "windows-x64", "full", "567")
        with self.assertRaises(ValueError):
            p.validate(self.index, "linux-x64", "lite", "567")

    def test_unsafe_paths(self):
        for name in ("../escape", "/absolute", "a/../b", "a\\b", "a:stream", "CON.txt", "."):
            with self.assertRaises(ValueError):
                p.safe_path(name)

    def test_fresh_install(self):
        root = self.base / "fresh"
        final = p.install(self.index, "https://example.test/", root, open_request=self.transport)
        self.assertTrue((final / "platformer").is_file())
        self.assertEqual((root / "current_version.txt").read_text().strip(), "567")

    def test_cleanup_forces_complete_payload(self):
        cache = self.root / "packages"
        marker = self.root / "save.dat"
        marker.write_bytes(b"save")
        unrelated = cache / "keep.txt"
        unrelated.write_text("not a package")
        expected = sum(f.stat().st_size for f in cache.iterdir() if f.name != "keep.txt")
        self.assertEqual(p.clear_cache(self.root), expected)
        self.assertEqual(list(cache.iterdir()), [unrelated])
        self.assertTrue(self.old.is_dir())
        self.assertEqual(marker.read_bytes(), b"save")
        self.assertEqual((self.root / "current_version.txt").read_text().strip(), "499")
        p.install(self.index, "https://example.test/", self.root, open_request=self.transport)
        self.assertEqual(sum(last-first+1 for _, first, last in self.calls),
                         sum(package["size"] for package in self.index["packages"]))
        self.assertEqual(len(self.calls), len(self.index["packages"]))
        self.assertEqual(marker.read_bytes(), b"save")

    def test_cleanup_obeys_update_lock(self):
        lock = self.root / ".df-package-update.lock"
        lock.mkdir()
        with self.assertRaises(ValueError):
            p.clear_cache(self.root)
        self.assertTrue(any((self.root / "packages").glob("*.dfpkg")))
        lock.rmdir()

    def test_corrupt_cached_archive_is_repaired(self):
        music = next(p for p in self.index["packages"] if p["category"] == "music")
        archive = self.root / "packages" / music["name"]
        data = archive.read_bytes()
        archive.write_bytes(bytes([data[0] ^ 1]) + data[1:])
        final = p.install(self.index, "https://example.test/", self.root, open_request=self.transport)
        self.assertEqual((final / "assets/music/theme.ogg").read_bytes(), b"same music")
        self.assertTrue(any(name == music["name"] for name, *_ in self.calls))
        self.assertEqual(p.file_hash(archive), music["sha256"])

    def test_cache_survives_installed_file_change(self):
        (self.old / "assets/music/theme.ogg").write_bytes(b"modified installed file")
        final = p.install(self.index, "https://example.test/", self.root, open_request=self.transport)
        self.assertEqual((final / "assets/music/theme.ogg").read_bytes(), b"same music")
        self.assertFalse(any("music-" in name for name, *_ in self.calls))

    def test_misnumbered_build_can_migrate_to_500(self):
        old = self.root / "versions/568"
        self.old.rename(old)
        config = old / "assets/config.json"
        config.write_text(json.dumps({"version":"3.0.0", "version_id":568, "update_edition":"full"}))
        (self.root / "current_version.txt").write_text("568\n")
        (self.new / "assets/config.json").write_text(json.dumps({"version":"3.0.0", "version_id":500, "update_edition":"full"}))
        self.out = self.base / "corrected"
        p.create(self.new, self.out, "linux-x64", "full")
        manifest = json.loads((self.out / p.INDEX).read_bytes())
        final = p.install(manifest, "https://example.test/", self.root, open_request=self.transport)
        self.assertEqual(final.name, "500")
        self.assertEqual((self.root / "current_version.txt").read_text().strip(), "500")
        self.assertTrue(old.is_dir())

    def test_correction_is_narrowly_scoped(self):
        for build in (567, 568):
            self.assertTrue(p.is_build_id_correction({"version":"3.0.0", "version_id":build}, "3.0.0", 500))
        for config, version, build in [
            ({"version":"3.0.0", "version_id":569}, "3.0.0", 500),
            ({"version":"3.1.0", "version_id":568}, "3.0.0", 500),
            ({"version":"3.0.0", "version_id":568}, "2.3.2", 500),
            ({"version":"3.0.0", "version_id":568}, "3.0.0", 499),
        ]:
            self.assertFalse(p.is_build_id_correction(config, version, build))

    def test_pre_30_no_index(self):
        config = self.new / "assets/config.json"
        config.write_text(json.dumps({"version":"2.3.2", "version_id": 450}))
        out = self.base / "legacy"
        p.create(self.new, out, "linux-x64", "full")
        self.assertFalse((out / p.INDEX).exists())

    def test_official_urls(self):
        for tag, expected in (("build-567-1-linux-x64-full", p.INDEX), ("draft-main-567", "df-package-index-linux-x64-full.json")):
            base, target, edition, index = p.official(p.PREFIX + tag + "/platformer-x64-linux.zip")
            self.assertEqual((target, edition, index), ("linux-x64", "full", expected))


if __name__ == "__main__":
    unittest.main()
