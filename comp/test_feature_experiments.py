import base64
import importlib.util
import json
from pathlib import Path
import unittest

spec=importlib.util.spec_from_file_location("feature_config",Path(__file__).with_name("set-feature-experiment.py"))
module=importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class FeatureConfigurationTests(unittest.TestCase):
    def setUp(self):
        self.initial={"schema":1,"features":[{"id":1,"percentage":100}]}

    def test_independent_updates(self):
        both=module.update_config(self.initial,2,20)
        self.assertEqual(module.checked_features(both),{1:100,2:20})
        self.assertEqual(module.checked_features(module.update_config(both,2,0)),{1:100,2:0})
        self.assertEqual(module.checked_features(module.update_config(both,2,100)),{1:100,2:100})
        self.assertEqual(module.checked_features(self.initial),{1:100})
        with self.assertRaises(ValueError):
            module.update_config(both,1,0)
        self.assertEqual(module.checked_features(module.update_config(both,1,100)),{1:100,2:20})

    def test_fractional_existing_rollout(self):
        initial={"schema":1,"features":[{"id":1,"percentage":6.75},{"id":3,"percentage":6.75}]}
        updated=module.update_config(initial,2,7)
        self.assertEqual(module.checked_features(updated),{1:100,2:7,3:6.75})

    def test_unified_menu_rollout_preserves_other_features(self):
        initial={"schema":1,"features":[{"id":1,"percentage":6.75},
                 {"id":2,"percentage":7},{"id":3,"percentage":7},{"id":4,"percentage":7}]}
        updated=module.update_config(initial,5,3)
        self.assertEqual(module.checked_features(updated),{1:100,2:7,3:7,4:7,5:3})

    def test_reject_invalid(self):
        for key,percent in [(0,5),(-1,5),(True,5),(2**31,5),(1,101),(1,-1),(1,True),(1,5.555)]:
            with self.subTest(key=key,percent=percent), self.assertRaises(ValueError):
                module.update_config(self.initial,key,percent)
        for config in [None,{"schema":2,"features":[]},{"schema":True,"features":[]},
                       {"schema":1,"features":[{"id":1,"percentage":5},{"id":1,"percentage":20}]},
                       {"schema":1,"features":[{"id":0,"percentage":5}]}]:
            with self.subTest(config=config), self.assertRaises(ValueError):
                module.checked_features(config)

    def test_optimistic_update_request(self):
        response={"sha":"old-blob","content":base64.b64encode(json.dumps(self.initial).encode()).decode()}
        request=module.prepare_request(response,"17","25")
        self.assertEqual(request["sha"],"old-blob")
        self.assertEqual(module.checked_features(json.loads(base64.b64decode(request["content"]))),{1:100,17:25})
        for key,percent in [("01","5"),("1","5.555"),("1","-1"),("1","101"),("1; echo bad","5")]:
            with self.assertRaises(ValueError):
                module.prepare_request(response,key,percent)


if __name__ == "__main__":
    unittest.main()
