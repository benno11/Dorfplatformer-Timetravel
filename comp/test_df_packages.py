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
        self.new = self.base / "new"
        self.out = self.base / "packages"
        for folder, version in ((self.old, 499), (self.new, 567)):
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
        (self.old / "assets/obsolete.txt").write_text("obsolete")
        (self.root / "current_version.txt").write_text("499\n")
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
