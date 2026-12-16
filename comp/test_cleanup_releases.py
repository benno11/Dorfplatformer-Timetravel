import datetime as dt
import importlib.util
from pathlib import Path
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("cleanup", Path(__file__).with_name("cleanup-releases.py"))
c = importlib.util.module_from_spec(spec)
spec.loader.exec_module(c)
NOW = dt.datetime(2026, 12, 15, tzinfo=dt.timezone.utc)
OLD = "2026-12-01T00:00:00Z"
RECENT = "2026-12-14T12:00:00Z"

def release(id, tag, *, draft=False, pre=True, date=OLD, assets=(), body=""):
    return dict(id=id, tag_name=tag, draft=draft, prerelease=pre,
                created_at=date, published_at=None if draft else date,
                assets=list(assets), body=body)

class CleanupTest(unittest.TestCase):
    def test_only_obsolete_unreferenced_releases(self):
        releases = [
            release(1, "draft-main-400", draft=True),
            release(2, "draft-main-401", draft=True),
            release(3, "draft-main-535", draft=True, date=RECENT),
            release(4, "build-401-1-windows-x64-full"),
            release(5, "build-402-1-windows-x64-full"),
            release(6, "nightly-windows-x64-full"),
            release(7, "prerelease-2026-12-08-windows-x64-full"),
            release(8, "draft-main-239", pre=False),
            release(9, "v3.0.0", pre=False),
            release(10, "build-403-1-windows-x64-full"),
            release(11, "draft-main-401", draft=True),
        ]
        docs = [{"source_release": "draft-main-400"},
                {"installer_url": "https://github.com/BENNO11/Dorfplatformer-Timetravel/releases/download/build-402-1-windows-x64-full/file.exe"}]
        with patch.object(c, "read_asset", return_value={}):
            result = c.plan(releases, docs, NOW, 48)
        self.assertEqual({r["id"] for r in result}, {2, 4, 10, 11})

    def test_historical_and_transitive_references(self):
        a = dict(name="update-manifest.json", id=10, updated_at=OLD)
        b = dict(name="update-manifest.json", id=11, updated_at=OLD)
        s = dict(name="selection.json", id=12, updated_at=OLD)
        releases = [release(1, "prerelease-2026-12-08-ios-arm64-full", assets=[a]),
                    release(2, "build-500-1-ios-arm64-full", assets=[b]),
                    release(3, "draft-main-498", draft=True),
                    release(4, "sidestore-prerelease-2026-12-08", assets=[s]),
                    release(5, "draft-main-497", draft=True)]
        documents = {10: {"source_release": "build-500-1-ios-arm64-full"},
                     11: {"source_release": "draft-main-498"},
                     12: {"run_number": 497}}
        with patch.object(c, "read_asset", side_effect=lambda a: documents[a["id"]]):
            self.assertEqual(c.plan(releases, [], NOW, 48), [])

    def test_recently_uploaded_asset_is_protected(self):
        a = dict(name="file.zip", id=1, updated_at=RECENT)
        self.assertEqual(c.plan([release(1, "draft-main-1", draft=True, assets=[a])], [], NOW, 48), [])

    def test_unreadable_manifest_aborts(self):
        a = dict(name="update-manifest.json", id=1, updated_at=OLD)
        with patch.object(c, "read_asset", side_effect=ValueError("broken manifest")):
            with self.assertRaises(ValueError):
                c.plan([release(1, "nightly-ios-arm64-full", assets=[a])], [], NOW, 48)

    def test_nightly_pattern_is_strict(self):
        self.assertFalse(c.candidate(release(1, "build-1-1-custom-full")))
        self.assertFalse(c.candidate(release(2, "build-1-1-ios-arm64-full", pre=False)))
        self.assertTrue(c.candidate(release(3, "sidestore-build-499")))
        self.assertFalse(c.candidate(release(5, "sidestore-build-499", pre=False)))
        self.assertFalse(c.candidate(release(4, "prerelease-ios-arm64-full", draft=True)))

    def test_six_hour_cutoff(self):
        self.assertEqual(c.DEFAULT_MIN_AGE_HOURS, 6)
        releases = [release(1, "draft-main-1", draft=True, date="2026-12-14T18:00:00Z"),
                    release(2, "build-2-1-ios-arm64-full", date="2026-12-14T18:00:01Z"),
                    release(3, "sidestore-build-3", date="2026-12-14T17:59:59Z")]
        self.assertEqual({r["id"] for r in c.plan(releases, [], NOW, c.DEFAULT_MIN_AGE_HOURS)}, {1, 3})

    def test_legacy_ios_mirror_references(self):
        a = dict(name="selection.json", id=21, updated_at=OLD)
        releases = [release(1, "sidestore-build-497"),
                    release(2, "sidestore-build-498"),
                    release(3, "sidestore-build-499"),
                    release(4, "sidestore-prerelease-2026-12-08", assets=[a])]
        with patch.object(c, "read_asset", return_value={"run_number": 497, "build_id": 498}):
            self.assertEqual([r["id"] for r in c.plan(releases, [], NOW, 6)], [3])

    def test_optional_old_platform_snapshots(self):
        a = dict(name="update-manifest.json", id=31, updated_at=OLD)
        releases = [release(1, "prerelease-2026-12-08-windows-x64-full", assets=[a]),
                    release(2, "build-500-1-windows-x64-full"),
                    release(3, "prerelease-2026-12-15-windows-x64-full"),
                    release(4, "prerelease-windows-x64-full"),
                    release(5, "nightly-windows-x64-full")]
        with patch.object(c, "read_asset", return_value={"source_release": "build-500-1-windows-x64-full"}):
            self.assertEqual(c.plan(releases, [], NOW, 6), [])
            self.assertEqual({r["id"] for r in c.plan(releases, [], NOW, 6, include_old_snapshots=True)}, {1, 2})
            self.assertEqual(c.plan(releases, [{"source_release":"prerelease-2026-12-08-windows-x64-full"}], NOW, 6, include_old_snapshots=True), [])

    def test_external_references_include_deployed_stable_sidestore(self):
        with patch.object(c, "public_json", return_value={}) as read:
            c.external_references()
        self.assertIn("https://benno11.github.io/Dorfplatformer-Timetravel/stable/source.json",
                      [call.args[0] for call in read.call_args_list])

if __name__ == "__main__":
    unittest.main()
