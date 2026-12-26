import importlib.util
import io
import json
from pathlib import Path
import tarfile
import tempfile
import unittest
from unittest.mock import patch
import zipfile

spec = importlib.util.spec_from_file_location("packs", Path(__file__).with_name("dependency-packs.py"))
p = importlib.util.module_from_spec(spec)
spec.loader.exec_module(p)


class DependencyPackTests(unittest.TestCase):
    def info(self, target="windows-x64"):
        recipe = p.load_lock()["targets"][target]
        return dict(schema=1, key="a"*64, tag=f"pack-v1-{target}-" + "a"*24,
                    target=target, toolchain="test-toolchain", recipe=recipe, repository="owner/repo")

    def manifest(self, info, archive):
        return {**{k: info[k] for k in ("schema", "target", "tag", "key", "toolchain")},
                "archive":p.ARCHIVE, "size":archive.stat().st_size, "sha256":p.digest(archive),
                "game_commit":"b"*40}

    def archive(self, root, entries):
        path = root / p.ARCHIVE
        with zipfile.ZipFile(path, "w") as archive:
            for name, data in entries.items():
                archive.writestr(name, data)
        return path

    def test_key_ignores_game_sources_but_changes_for_recipe_and_toolchain(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root/"comp").mkdir()
            (root/"src").mkdir()
            lock = p.load_lock()
            recipe = lock["targets"]["linux-x64"]
            recipe["recipe_files"] = ["comp/recipe.txt"]
            (root/"comp/dependency-pack-lock.json").write_text(json.dumps(lock))
            (root/"comp/recipe.txt").write_text("one")
            first = p.identity("linux-x64", root, "compiler")
            (root/"src/game.c").write_text("game update")
            self.assertEqual(p.identity("linux-x64", root, "compiler")["key"], first["key"])
            self.assertNotEqual(p.identity("linux-x64", root, "new compiler")["key"], first["key"])
            (root/"comp/recipe.txt").write_text("two")
            self.assertNotEqual(p.identity("linux-x64", root, "compiler")["key"], first["key"])

    def test_restore_verified_binary_cache(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            name = "cache/ab/ab" + "0"*62 + ".zip"
            info = self.info()
            archive = self.archive(root, {name:b"compiled library"})
            p.apply_pack(info, self.manifest(info, archive), archive, root/"restored")
            self.assertEqual((root/"restored"/name).read_bytes(), b"compiled library")

    def test_checksum_target_and_path_validation(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            info = self.info()
            archive = self.archive(root, {"../escape":b"bad"})
            manifest = self.manifest(info, archive)
            with self.assertRaises(ValueError):
                p.apply_pack(info, manifest, archive, root/"restored")
            self.assertFalse((root/"escape").exists())
            archive = self.archive(root, {"cache/ab/ab" + "0"*62 + ".zip":b"data"})
            manifest = self.manifest(info, archive)
            with self.assertRaises(ValueError):
                p.apply_pack(info, {**manifest, "sha256":"0"*64}, archive, root/"restored")
            with self.assertRaises(ValueError):
                p.apply_pack(self.info("windows-x86"), manifest, archive, root/"restored")

    def test_android_requires_every_component_and_abi(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            info = self.info("android-universal")
            entries = {f"android-install/{abi}/{component}/lib/library.a":b"compiled"
                       for abi in info["recipe"]["abis"] for component in info["recipe"]["components"]}
            archive = self.archive(root, entries)
            p.apply_pack(info, self.manifest(info, archive), archive, root/"restored")
            self.assertTrue((root/"restored/android-install/x86_64/SDL_mixer/lib/library.a").exists())
            entries.pop(next(iter(entries)))
            archive = self.archive(root, entries)
            with self.assertRaises(ValueError):
                p.apply_pack(info, self.manifest(info, archive), archive, root/"restored")

    def test_missing_pack_falls_back_to_source(self):
        from urllib.error import HTTPError
        with tempfile.TemporaryDirectory() as directory, patch.object(
                p, "request", side_effect=HTTPError("url", 404, "missing", None, None)):
            root = Path(directory)
            self.assertFalse(p.restore(self.info(), root))
            self.assertTrue((root/p.PACK_DIR/"cache").is_dir())

    def test_linux_tool_archive_rejects_escape_symlink(self):
        with tempfile.TemporaryDirectory() as directory:
            archive = Path(directory)/"tools.tar.gz"
            with tarfile.open(archive, "w:gz") as tar:
                good = tarfile.TarInfo("df-build-tools/bin/tool")
                good.size = 3
                tar.addfile(good, io.BytesIO(b"abc"))
                link = tarfile.TarInfo("df-build-tools/bin/python3")
                link.type = tarfile.SYMTYPE
                link.linkname = "tool"
                tar.addfile(link)
            p.check_tools(archive)
            with tarfile.open(archive, "w:gz") as tar:
                link.linkname = "/etc/passwd"
                tar.addfile(link)
            with self.assertRaises(ValueError):
                p.check_tools(archive)


if __name__ == "__main__":
    unittest.main()
