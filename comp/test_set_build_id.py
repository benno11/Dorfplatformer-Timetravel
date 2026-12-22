import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


class BuildIdTest(unittest.TestCase):
    def run_stamp(self, version="3.0.0 RC1", override="", run_number="19", branch="main", lite="OFF", timestamp="1797670800", timestamp_mode=False):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "comp").mkdir()
            (root / "assets").mkdir()
            script = root / "comp" / "set-build-id.py"
            shutil.copyfile(Path(__file__).with_name(script.name), script)
            config = root / "assets" / "config.json"
            original = {"version": version, "version_id": 29, "build_id_overrides": {"3.0.0 RC1": 498, "3.0.0 RC2": 499, "3.0.0": 500}, "update_channel": "stable"}
            if timestamp_mode:
                original["build_id_mode"] = "utc_timestamp"
            config.write_text(json.dumps(original), encoding="utf-8")
            env = dict(os.environ, BUILD_ID_OVERRIDE=override, GITHUB_REF_NAME=branch, PLATFORMER_LITE_EDITION=lite, BUILD_TIMESTAMP=timestamp)
            result = subprocess.run([sys.executable, str(script), run_number], env=env, capture_output=True, text=True)
            return result, json.loads(config.read_text(encoding="utf-8")), original

    def test_rc1_default(self):
        result, config, _ = self.run_stamp()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(config["version_id"], 498)

    def test_explicit_override_wins(self):
        result, config, _ = self.run_stamp(override="501")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(config["version_id"], 501)

    def test_rc2_default_ignores_workflow_number(self):
        result, config, _ = self.run_stamp(version="3.0.0 RC2", run_number="506")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(config["version_id"], 499)

    def test_final_version_keeps_build_500(self):
        result, config, _ = self.run_stamp(version="3.0.0", run_number="548")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual((config["version"], config["version_id"]), ("3.0.0", 500))

    def test_final_version_build_500_for_both_editions(self):
        for lite in ("ON", "OFF"):
            with self.subTest(lite=lite):
                result, config, _ = self.run_stamp(version="3.0.0", run_number="569", lite=lite)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(config["version_id"], 500)
                self.assertEqual(config["update_edition"], "lite" if lite == "ON" else "full")

    def test_other_versions_use_workflow_number(self):
        result, config, _ = self.run_stamp(version="3.0.0 RC3", run_number="499")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(config["version_id"], 499)

    def test_timestamp_build_is_shared_across_editions(self):
        for lite in ("ON", "OFF"):
            result, config, _ = self.run_stamp(version="3.0.1", timestamp_mode=True, lite=lite)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(config["version_id"], 1797670800)
            self.assertTrue(config["build_timestamp"].endswith("Z"))

    def test_timestamp_build_rejects_mismatched_override(self):
        result, config, original = self.run_stamp(version="3.0.1", timestamp_mode=True, override="500")
        self.assertEqual(result.returncode, 2)
        self.assertEqual(config, original)

    def test_invalid_timestamp_is_rejected(self):
        result, config, original = self.run_stamp(version="3.0.1", timestamp_mode=True, timestamp="2100000001")
        self.assertEqual(result.returncode, 2)
        self.assertEqual(config, original)

    def test_invalid_override_does_not_modify_config(self):
        for value in ("0", "-1", "bad", "2100000001"):
            with self.subTest(value=value):
                result, config, original = self.run_stamp(override=value)
                self.assertEqual(result.returncode, 2)
                self.assertEqual(config, original)

    def test_nightly_display_stamp_keeps_release_version(self):
        for branch, expected in (("nightly", "nightly"), ("main", "stable"), ("prerelease", "prerelease")):
            with self.subTest(branch=branch):
                result, config, _ = self.run_stamp(version="3.0.1", branch=branch, timestamp_mode=True)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual((config["version"], config["version_id"], config["build_channel"]),
                                 ("3.0.1", 1797670800, expected))

    def test_channel_and_edition_preserved(self):
        result, config, _ = self.run_stamp(branch="prerelease", lite="ON")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual((config["version_id"], config["update_channel"], config["update_edition"]), (498, "prerelease", "lite"))


if __name__ == "__main__":
    unittest.main()
