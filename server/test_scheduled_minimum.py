import tempfile
import unittest
from pathlib import Path

from game_server import Store, MINIMUM_500_AT, apply_minimum_500, ApiError


class ScheduledMinimumTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.store = Store(Path(self.temp.name) / "game.sqlite3")

    def minimum(self):
        with self.store.connect() as db:
            return db.execute("SELECT minimum_build FROM client_version_policy WHERE id=1").fetchone()[0]

    def test_not_early(self):
        self.assertFalse(apply_minimum_500(self.store, MINIMUM_500_AT - 1, lambda: True))
        self.assertEqual(self.minimum(), 239)

    def test_waits_until_stable_available(self):
        self.assertFalse(apply_minimum_500(self.store, MINIMUM_500_AT, lambda: False))
        self.assertEqual(self.minimum(), 239)
        self.assertTrue(apply_minimum_500(self.store, MINIMUM_500_AT + 30, lambda: True))
        self.assertEqual(self.minimum(), 500)
        self.store.check_client_version("DF-New/3.0.0 (build/500)")
        with self.assertRaises(ApiError) as error:
            self.store.check_client_version("DF-New/3.0.0 (build/499)")
        self.assertEqual(error.exception.status, 426)

    def test_idempotent_after_manual_override(self):
        self.assertTrue(apply_minimum_500(self.store, MINIMUM_500_AT, lambda: True))
        with self.store.connect() as db:
            db.execute("UPDATE client_version_policy SET minimum_build=499 WHERE id=1")
        self.assertTrue(apply_minimum_500(self.store, MINIMUM_500_AT + 60, lambda: False))
        self.assertEqual(self.minimum(), 499)

    def test_preserve_higher_operator_minimum(self):
        with self.store.connect() as db:
            db.execute("UPDATE client_version_policy SET minimum_build=501 WHERE id=1")
        self.assertTrue(apply_minimum_500(self.store, MINIMUM_500_AT, lambda: False))
        self.assertEqual(self.minimum(), 501)


if __name__ == "__main__":
    unittest.main()
