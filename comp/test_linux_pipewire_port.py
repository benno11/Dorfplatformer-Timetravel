import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location("pipewire_port", Path(__file__).with_name("prepare-linux-pipewire.py"))
port = importlib.util.module_from_spec(spec)
spec.loader.exec_module(port)


class LinuxPipeWirePortTests(unittest.TestCase):
    def fixture(self, root, version=port.PIPEWIRE_VERSION, source=port.GITLAB_SOURCE):
        (root / "vcpkg.json").write_text(json.dumps({"version": version}))
        path = root / "portfile.cmake"
        path.write_text(source + "\n\nvcpkg_configure_meson(\n    OPTIONS\n        -Dsystemd-system-service=disabled\n        -Dalsa=disabled\n)\n")
        return path

    def test_exact_git_source_preserves_build_options_and_patch(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = self.fixture(root)
            port.prepare(root)
            result = path.read_text()
            self.assertIn("vcpkg_from_git(", result)
            self.assertIn("REF 3b2cb4fb037bf6033b87d3c87ee917b2f686d309", result)
            self.assertIn("URL https://github.com/PipeWire/pipewire.git", result)
            self.assertIn("PATCHES pipewire-c99-labels.patch", result)
            self.assertIn("-Dlibsystemd=disabled", result)
            self.assertIn("-Dsystemd-system-service=disabled", result)
            self.assertIn("-Dalsa=disabled", result)
            self.assertNotIn("vcpkg_from_gitlab(", result)
            self.assertNotIn("SKIP_SHA512", result)

    def test_dependency_changes_require_a_review(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for version, source in (
                    ("1.6.8", port.GITLAB_SOURCE),
                    (port.PIPEWIRE_VERSION, port.GITLAB_SOURCE.replace("HEAD_REF master", "HEAD_REF main"))):
                with self.subTest(version=version, source=source):
                    path = self.fixture(root, version, source)
                    original = path.read_text()
                    with self.assertRaises(ValueError):
                        port.prepare(root)
                    self.assertEqual(path.read_text(), original)

    def test_missing_systemd_setting_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = self.fixture(root)
            path.write_text(path.read_text().replace("-Dsystemd-system-service=disabled", ""))
            with self.assertRaises(ValueError):
                port.prepare(root)


if __name__ == "__main__":
    unittest.main()
