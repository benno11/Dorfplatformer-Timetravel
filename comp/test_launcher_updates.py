import hashlib
import json
import pathlib
import runpy
import tempfile
import unittest
from unittest.mock import patch
from types import SimpleNamespace

publisher = runpy.run_path(str(pathlib.Path(__file__).with_name("publish-launcher-updates.py")))

class LauncherFeedTest(unittest.TestCase):
    def test_build_ids(self):
        for value in ("202612312359", "202701010000", "202802290905"):
            self.assertTrue(publisher["valid_id"](value))
        for value in ("499", "202602300905", "202612312460", "../202612310000"):
            self.assertFalse(publisher["valid_id"](value))

    def test_package_identity(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            out = root / "out"
            out.mkdir()
            for arch in ("x86", "x64"):
                (root / f"df-launcher-panel-{arch}-setup.exe").write_bytes(arch.encode())
            manifest, files = publisher["stage"]("202612170905", root, out)
            data = json.loads(manifest.read_text())
            self.assertEqual(data["build_id"], "202612170905")
            self.assertEqual(len(files), 2)
            for arch, package in data["packages"].items():
                self.assertEqual(package["asset"], f"df-launcher-panel-{arch}-202612170905-setup.exe")
                self.assertEqual(package["sha256"], hashlib.sha256(arch.encode()).hexdigest())
                self.assertEqual(package["size"], len(arch))
            (root / "df-launcher-panel-x64-setup.exe").unlink()
            with self.assertRaises(FileNotFoundError):
                publisher["stage"]("202612170906", root, out)

    def test_publication_order_and_older_run(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            for arch in ("x86", "x64"):
                (root / f"df-launcher-panel-{arch}-setup.exe").write_bytes(arch.encode())
            calls = []
            def fake_gh(*args, check=True):
                calls.append(args)
                if args[0] == "view":
                    return SimpleNamespace(returncode=0, stdout=json.dumps({"assets": [
                        {"name": "launcher-update.json"},
                        {"name": "df-launcher-panel-x64-202612170903-setup.exe"},
                        {"name": "df-launcher-panel-x64-202612170904-setup.exe"},
                        {"name": "game-unrelated.exe"}]}), stderr="")
                if args[0] == "download":
                    folder = pathlib.Path(args[args.index("--dir") + 1])
                    (folder / "launcher-update.json").write_text(json.dumps({"build_id": "202612170904"}))
                return SimpleNamespace(returncode=0, stdout="", stderr="")
            with patch.dict(publisher["publish"].__globals__, {"gh": fake_gh}):
                publisher["publish"]("202612170903", root)
                self.assertFalse(any(c[0] == "upload" for c in calls))
                calls.clear()
                publisher["publish"]("202612170905", root)
            uploads = [c for c in calls if c[0] == "upload"]
            self.assertEqual(len(uploads), 2)
            self.assertIn("202612170905-setup.exe", uploads[0][2])
            self.assertIn("202612170905-setup.exe", uploads[0][3])
            self.assertTrue(uploads[1][2].endswith("launcher-update.json"))
            deletes = [c[2] for c in calls if c[0] == "delete-asset"]
            self.assertEqual(deletes, ["df-launcher-panel-x64-202612170903-setup.exe"])

if __name__ == "__main__":
    unittest.main()
