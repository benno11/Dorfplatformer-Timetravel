"""Exercise the Linux launcher's actual staged manifest selector."""
import importlib.util
from pathlib import Path
import tempfile
import sys
import types
import unittest
from unittest.mock import patch

launcher_dir = Path(__file__).resolve().parents[1] / 'launcher-linux'
spec = importlib.util.spec_from_file_location('desktop_launcher', launcher_dir / 'launcher.py')
launcher = importlib.util.module_from_spec(spec)
# Loading a module by filename does not add its directory to sys.path.
# Match the real launcher's sibling imports without modifying the test process
# search path permanently.
with patch.object(sys, 'path', [str(launcher_dir), *sys.path]):
    # The launcher only needs Tk for its window, not for update selection.
    try:
        import tkinter
    except ImportError:
        tkinter = types.ModuleType('tkinter')
        tkinter.Tk = object
        tkinter.filedialog = tkinter.messagebox = tkinter.ttk = types.SimpleNamespace()
        with patch.dict(sys.modules, {'tkinter': tkinter}):
            spec.loader.exec_module(launcher)
    else:
        spec.loader.exec_module(launcher)


class StagedRolloutTests(unittest.TestCase):
    def test_candidate_selection(self):
        candidate = dict(version='3.0.1', version_id=1797701292, channel='stable', edition='full',
                         source_release='draft-main-570', installer_urls={'linux': {'x64': 'candidate.zip'}})
        rollout = dict(schema=1, percentage=5, source_release='draft-main-570', candidates={'full': candidate})
        stable = dict(version='3.0.0', version_id=500, channels={'stable': {'rollout': rollout}})
        self.assertIs(launcher.staged_candidate(stable, 'full', 0), candidate)
        self.assertIs(launcher.staged_candidate(stable, 'full', 499), candidate)
        for bucket in (-1, 500, 9999, 10000):
            self.assertIsNone(launcher.staged_candidate(stable, 'full', bucket))
        self.assertIsNone(launcher.staged_candidate(stable, 'lite', 0))
        rollout['percentage'] = 25
        self.assertIs(launcher.staged_candidate(stable, 'full', 2499), candidate)
        self.assertIsNone(launcher.staged_candidate(stable, 'full', 2500))
        rollout['percentage'] = 0
        self.assertIsNone(launcher.staged_candidate(stable, 'full', 0))

    def test_cohort_persists(self):
        with tempfile.TemporaryDirectory() as directory, patch.object(launcher, 'DATA', Path(directory)):
            with patch.object(launcher.secrets, 'randbelow', return_value=499):
                self.assertEqual(launcher.rollout_bucket('full'), 499)
            with patch.object(launcher.secrets, 'randbelow', return_value=9999):
                self.assertEqual(launcher.rollout_bucket('full'), 499)
                self.assertEqual(launcher.rollout_bucket('lite'), 9999)


if __name__ == '__main__':
    unittest.main()
