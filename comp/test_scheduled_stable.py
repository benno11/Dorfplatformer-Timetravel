import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("scheduled", Path(__file__).with_name("publish-scheduled-stable.py"))
scheduled = importlib.util.module_from_spec(spec)
spec.loader.exec_module(scheduled)


class ScheduledReleaseTest(unittest.TestCase):
    def release(self):
        return {"tag_name": scheduled.TAG, "assets": [
            {"name": name, "size": 1, "digest": "sha256:" + "a" * 64}
            for name in sorted(scheduled.expected_assets())
        ]}

    def test_complete_source(self):
        self.assertEqual(len(scheduled.verify_release(self.release(), scheduled.COMMIT)), 21)

    def test_missing_platform(self):
        release = self.release()
        release["assets"].pop()
        with self.assertRaises(ValueError):
            scheduled.verify_release(release, scheduled.COMMIT)

    def test_wrong_commit(self):
        with self.assertRaises(ValueError):
            scheduled.verify_release(self.release(), "wrong")


if __name__ == "__main__":
    unittest.main()
