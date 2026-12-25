import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import desktop_install as desktop
import df_packages as packages


class OfflineLauncherTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = Path(temp.name)
        self.bundle = self.base / "extracted"
        self.bundle.mkdir()
        (self.bundle / "launcher.png").write_bytes(b"test icon")
        (self.bundle / "df-launcher").write_text("#!/bin/sh\nexit 0\n")
        (self.bundle / "df-launcher").chmod(0o755)
        (self.bundle / "_internal").mkdir()
        (self.bundle / "_internal/runtime.so").write_bytes(b"test runtime")
        for edition in ("full", "lite"):
            source = self.base / edition
            (source / "assets").mkdir(parents=True)
            (source / "assets/config.json").write_text(json.dumps({
                "version": "3.0.2", "version_id": 610, "update_edition": edition
            }))
            (source / "platformer").write_bytes(edition.encode())
            packages.create(source, self.bundle / "packages" / edition, "linux-x64", edition)
        self.data = self.base / 'user data with spaces % and $'
        self.game = self.data / "Benno111/DFLauncherGames"
        self.saves = self.data / "Benno111/DorfplatformerTimetravel/save.dat"
        self.saves.parent.mkdir(parents=True)
        self.saves.write_bytes(b"player save")

    def test_application_menu_install_and_upgrade(self):
        destination = desktop.install(self.bundle, self.data)
        self.assertEqual(destination, desktop.app_home(self.data))
        self.assertTrue(os.access(destination / "df-launcher", os.X_OK))
        self.assertTrue((destination / "_internal/runtime.so").is_file())
        entry = desktop.desktop_path(self.data)
        self.assertIn("Categories=Game;", entry.read_text())
        self.assertIn("%%", entry.read_text())
        if shutil.which("desktop-file-validate"):
            subprocess.run(["desktop-file-validate", str(entry)], check=True)
        subprocess.run([str(destination / "df-launcher")], check=True)

        # Both editions install using only the adjacent, verified archives.
        with patch.object(packages, "download_changed", side_effect=AssertionError("network requested")):
            for edition in ("full", "lite"):
                final = packages.install_bundled(destination / "packages" / edition, self.game / edition, edition)
                self.assertEqual((final / "platformer").read_bytes(), edition.encode())
                self.assertTrue(os.access(final / "platformer", os.X_OK))
                self.assertEqual(packages.current_build(self.game / edition), final)
        (self.bundle / "_internal/runtime.so").write_bytes(b"new runtime")
        desktop.install(self.bundle, self.data)
        self.assertEqual((destination / "_internal/runtime.so").read_bytes(), b"new runtime")
        self.assertTrue(entry.exists())
        desktop.uninstall(self.data)
        self.assertFalse(destination.exists())
        self.assertFalse(entry.exists())
        self.assertTrue((self.game / "full/versions/610/platformer").exists())
        self.assertEqual(self.saves.read_bytes(), b"player save")

    def test_corrupt_bundle_fails_without_network_or_switch(self):
        directory = self.bundle / "packages/full"
        root = self.game / "full"
        final = packages.install_bundled(directory, root, "full")
        old_pointer = packages.current_build(root)
        index = packages.bundled_index(directory, "full")
        archive = directory / index["packages"][0]["name"]
        data = bytearray(archive.read_bytes())
        data[0] ^= 1
        archive.write_bytes(data)
        with patch.object(packages, "download_changed", side_effect=AssertionError("network requested")):
            with self.assertRaises(ValueError):
                packages.install_bundled(directory, root, "full")
        self.assertEqual(packages.current_build(root), old_pointer)
        self.assertEqual((final / "platformer").read_bytes(), b"full")
        with self.assertRaises(ValueError):
            packages.install_bundled(directory, self.game / "lite", "lite")

    def test_install_failure_rolls_back_existing_application(self):
        destination = desktop.install(self.bundle, self.data)
        (self.bundle / "_internal/runtime.so").write_bytes(b"replacement")
        with patch.object(desktop, "register", side_effect=OSError("cannot write menu entry")):
            with self.assertRaises(OSError):
                desktop.install(self.bundle, self.data)
        self.assertEqual((destination / "_internal/runtime.so").read_bytes(), b"test runtime")
        self.assertTrue(desktop.desktop_path(self.data).is_file())


if __name__ == "__main__":
    unittest.main()
