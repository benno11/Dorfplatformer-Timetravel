import datetime as dt
import importlib.util
from pathlib import Path
import unittest
import sys
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('channels', Path(__file__).with_name('update-channels.py'))
c = importlib.util.module_from_spec(spec)
spec.loader.exec_module(c)

class ChannelsTest(unittest.TestCase):
    def test_effective_build_id_is_used_in_manifest(self):
        import tempfile
        with tempfile.TemporaryDirectory() as directory:
            package = Path(directory) / 'device.ipa'
            package.write_bytes(b'ipa')
            with patch.dict(c.os.environ, GITHUB_RUN_NUMBER='506', GITHUB_SHA='commit'), \
                 patch.object(c, 'read_build_config', return_value={'version':'3.0.0 RC2', 'version_id':499}), \
                 patch.object(c, 'release'), patch.object(c, 'gh'), \
                 patch.object(c, 'read_manifest', return_value={'version_id':505}), \
                 patch.object(c, 'upload_manifest') as upload:
                c.publish('ios-arm64', 'full', package)
            self.assertEqual(upload.call_count, 2)
            manifest = upload.call_args.args[1]
            self.assertEqual(manifest['version_id'], 499)
            self.assertEqual(manifest['workflow_run_number'], 506)

    def test_nightly_accepts_corrected_lower_build_id(self):
        import tempfile
        with tempfile.TemporaryDirectory() as directory:
            package = Path(directory) / 'device.ipa'
            package.write_bytes(b'ipa')
            previous = {'version': '3.0.0', 'version_id': 568, 'workflow_run_number': 568}
            with patch.dict(c.os.environ, GITHUB_RUN_NUMBER='571', GITHUB_RUN_ATTEMPT='1', GITHUB_SHA='commit'), \
                 patch.object(c, 'read_build_config', return_value={'version':'3.0.0', 'version_id':500}), \
                 patch.object(c, 'release'), patch.object(c, 'gh'), \
                 patch.object(c, 'read_manifest', return_value=previous), \
                 patch.object(c, 'upload_manifest') as upload:
                c.publish('ios-arm64', 'full', package)
            self.assertEqual(upload.call_count, 2)
            tag, manifest = upload.call_args.args
            self.assertEqual(tag, 'nightly-ios-arm64-full')
            self.assertEqual(manifest['version_id'], 500)
            self.assertEqual(manifest['workflow_run_number'], 571)

    def test_workflow_attempt_order_and_legacy_urls(self):
        manifest = {'version_id':500, 'installer_urls':{'linux':{'x64':
                    'https://github.com/benno11/Dorfplatformer-Timetravel/releases/download/build-570-3-linux-x64-full/game.zip'}}}
        self.assertEqual(c.workflow_order(manifest), (570, 3))
        self.assertLess(c.workflow_order({'version_id':568, 'workflow_run_number':568}),
                        c.workflow_order(manifest))
        self.assertGreater(c.workflow_order({'version_id':500, 'workflow_run_number':571, 'workflow_run_attempt':2}),
                           c.workflow_order({'version_id':568, 'workflow_run_number':571, 'workflow_run_attempt':1}))

    def test_prerelease_uses_workflow_order_not_biggest_build_id(self):
        import json
        old = 'build-568-1-linux-x64-full'
        corrected = 'build-571-1-linux-x64-full'
        releases = [dict(tag_name=tag, draft=False, assets=[{'name':'update-manifest.json'}]) for tag in (old, corrected)]
        manifests = {
            old: dict(version_id=568, workflow_run_number=568, built_at='2026-12-19T13:00:00+00:00', commit='old'),
            corrected: dict(version_id=500, workflow_run_number=571, built_at='2026-12-20T13:00:00+00:00', commit='corrected')
        }
        with patch.object(c, 'gh', return_value=json.dumps([releases])), \
             patch.object(c, 'read_manifest', side_effect=lambda tag: manifests[tag]), \
             patch.object(c, 'release'), patch.object(c, 'upload_manifest') as upload:
            c.promote(dt.datetime(2026, 12, 22, tzinfo=c.UTC))
        self.assertEqual(upload.call_args.args[1]['version_id'], 500)

    def test_development_build_advances_nightly_only(self):
        import tempfile
        with tempfile.TemporaryDirectory() as directory:
            package = Path(directory) / 'device.ipa'
            package.write_bytes(b'ipa')
            with patch.dict(c.os.environ, GITHUB_RUN_NUMBER='620', GITHUB_RUN_ATTEMPT='1',
                            GITHUB_SHA='dev-commit', GITHUB_REF_NAME='agent/update-3.1.0-alpha1'), \
                 patch.object(c, 'read_build_config', return_value={'version':'3.1.0 Alpha 1', 'version_id':1798300000}), \
                 patch.object(c, 'release') as release, patch.object(c, 'gh'), \
                 patch.object(c, 'read_manifest', return_value={'workflow_run_number':619, 'source_branch':'main'}), \
                 patch.object(c, 'upload_manifest') as upload:
                c.publish('ios-arm64', 'full', package)
            self.assertEqual([call.args[0] for call in upload.call_args_list],
                             ['build-620-1-ios-arm64-full', 'nightly-ios-arm64-full'])
            self.assertEqual(upload.call_args.args[1]['source_branch'], 'agent/update-3.1.0-alpha1')
            self.assertEqual(upload.call_args.args[1]['commit'], 'dev-commit')
            self.assertEqual(release.call_args.args, ('nightly-ios-arm64-full', 'dev-commit'))

    def test_weekly_snapshot_does_not_promote_development_branch(self):
        import json
        manifests = {
            'build-615-1-linux-x64-full': dict(version_id=615, workflow_run_number=615,
                built_at='2026-12-19T13:00:00+00:00', commit='legacy'),
            'build-616-1-linux-x64-full': dict(version_id=616, workflow_run_number=616,
                built_at='2026-12-20T13:00:00+00:00', commit='main', source_branch='main'),
            'build-617-1-linux-x64-full': dict(version_id=617, workflow_run_number=617,
                built_at='2026-12-20T14:00:00+00:00', commit='alpha',
                source_branch='agent/update-3.1.0-alpha1'),
        }
        releases = [dict(tag_name=tag, draft=False, assets=[{'name':'update-manifest.json'}])
                    for tag in manifests]
        with patch.object(c, 'gh', return_value=json.dumps([releases])), \
             patch.object(c, 'read_manifest', side_effect=lambda tag: manifests[tag]), \
             patch.object(c, 'release'), patch.object(c, 'upload_manifest') as upload:
            c.promote(dt.datetime(2026, 12, 22, tzinfo=c.UTC))
        self.assertEqual(upload.call_args.args[1]['commit'], 'main')

    def test_weekly_anchor(self):
        self.assertIsNone(c.boundary(c.ANCHOR - dt.timedelta(seconds=1)))
        for days, expected in [(0, 0), (6, 0), (7, 7), (13, 7), (14, 14)]:
            self.assertEqual(c.boundary(c.ANCHOR + dt.timedelta(days=days)), c.ANCHOR + dt.timedelta(days=expected))

    def test_pin_excludes_future_and_incomplete_builds(self):
        releases = [dict(tag_name=f'build-{n}-1-linux-x64-full', draft=False,
                         assets=[{'name': 'update-manifest.json'}] if n != 3 else []) for n in (1, 2, 3)]
        manifests = {
            releases[0]['tag_name']: dict(version_id=1, built_at='2026-11-09T23:59:00+00:00', commit='old'),
            releases[1]['tag_name']: dict(version_id=2, built_at='2026-11-10T00:01:00+00:00', commit='new')}
        import json
        with patch.object(c, 'gh', return_value=json.dumps([releases])), \
             patch.object(c, 'read_manifest', side_effect=lambda tag: manifests[tag]), \
             patch.object(c, 'release') as create, patch.object(c, 'upload_manifest') as upload:
            c.promote(dt.datetime(2026, 11, 14, tzinfo=c.UTC))
        self.assertEqual(upload.call_count, 2)
        self.assertEqual(upload.call_args.args[1]['version_id'], 1)
        self.assertEqual(upload.call_args.args[1]['snapshot_date'], '2026-11-10')
        self.assertEqual(create.call_args.args, ('prerelease-linux-x64-full', 'old'))

    def test_older_build_cannot_replace_newer_nightly(self):
        import tempfile
        with tempfile.TemporaryDirectory() as directory:
            package = Path(directory) / 'installer.exe'
            package.write_bytes(b'package')
            with patch.dict(c.os.environ, GITHUB_RUN_NUMBER='12', GITHUB_RUN_ATTEMPT='2', GITHUB_SHA='commit'), \
                 patch.object(c, 'release'), patch.object(c, 'gh'), \
                 patch.object(c, 'read_manifest', return_value={'version_id': 13}), \
                 patch.object(c, 'upload_manifest') as upload:
                c.publish('windows-x86', 'lite', package)
            upload.assert_called_once()
            tag, manifest = upload.call_args.args
            self.assertEqual(tag, 'build-12-2-windows-x86-lite')
            self.assertEqual(manifest['edition'], 'lite')
            self.assertEqual(set(manifest['installer_urls']), {'windows'})
            self.assertEqual(set(manifest['installer_urls']['windows']), {'x86'})
            self.assertIn('/build-12-2-windows-x86-lite/', manifest['installer_urls']['windows']['x86'])

    def test_failed_package_upload_does_not_advance_channel(self):
        import tempfile
        with tempfile.TemporaryDirectory() as directory:
            package = Path(directory) / 'installer.exe'
            package.write_bytes(b'package')
            with patch.dict(c.os.environ, GITHUB_RUN_NUMBER='12', GITHUB_SHA='commit'), \
                 patch.object(c, 'release'), \
                 patch.object(c, 'gh', side_effect=c.subprocess.CalledProcessError(1, 'gh')), \
                 patch.object(c, 'upload_manifest') as upload:
                with self.assertRaises(c.subprocess.CalledProcessError):
                    c.publish('windows-x64', 'full', package)
            upload.assert_not_called()

    def android_packages(self, directory, edition):
        prefix = 'platformer-android-lite-' if edition == 'lite' else ''
        packages = []
        for abi in ('arm64-v8a', 'armeabi-v7a', 'x86_64', 'x86'):
            for mode in ('debug', 'release'):
                package = Path(directory) / f'{prefix}app-{abi}-{mode}.apk'
                package.write_bytes(b'apk')
                packages.append(package)
        return packages

    def test_android_full_and_lite_publish_all_release_abis(self):
        import tempfile
        for edition in ('full', 'lite'):
            with self.subTest(edition=edition), tempfile.TemporaryDirectory() as directory:
                packages = self.android_packages(directory, edition)
                with patch.dict(c.os.environ, GITHUB_RUN_NUMBER='400', GITHUB_SHA='commit'), \
                     patch.object(c, 'release'), patch.object(c, 'gh') as gh, \
                     patch.object(c, 'read_manifest', return_value={}), \
                     patch.object(c, 'upload_manifest') as upload:
                    c.publish('android-universal', edition, packages)
                urls = upload.call_args.args[1]['installer_urls']['android']
                self.assertEqual(set(urls), {'arm64', 'arm', 'x64', 'x86'})
                self.assertTrue(all(url.endswith('-release.apk') for url in urls.values()))
                self.assertEqual(sum(str(arg).endswith('.apk') for arg in gh.call_args.args), 4)
                self.assertFalse(any(str(arg).endswith('-debug.apk') for arg in gh.call_args.args))

    def test_invalid_android_packages_do_not_change_releases(self):
        import tempfile
        with tempfile.TemporaryDirectory() as directory:
            packages = self.android_packages(directory, 'lite')
            for invalid in (packages[:2], packages + [packages[1]]):
                with patch.object(c, 'release') as release:
                    with self.assertRaises(ValueError):
                        c.publish('android-universal', 'lite', invalid)
                    release.assert_not_called()
            with self.assertRaises(ValueError):
                c.package_map('android-universal', 'full', packages)

    def test_cli_accepts_multiple_apks(self):
        import subprocess
        result = subprocess.run([sys.executable, str(Path(c.__file__)), 'publish',
                                 '--target', 'android-universal', '--edition', 'lite',
                                 '--package', 'missing-arm64.apk', 'missing-arm.apk'],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)
        self.assertIn('Provide existing package files', result.stderr)
        self.assertNotIn('unrecognized arguments', result.stderr)

    def test_existing_weekly_pin_is_reused(self):
        import json
        release = dict(tag_name='prerelease-2026-11-10-linux-x64-full', draft=False,
                       assets=[{'name': 'update-manifest.json'}])
        manifest = dict(version_id=10, commit='pinned')
        with patch.object(c, 'gh', return_value=json.dumps([[release]])), \
             patch.object(c, 'read_manifest', return_value=manifest), \
             patch.object(c, 'release'), patch.object(c, 'upload_manifest') as upload:
            c.promote(c.ANCHOR)
        upload.assert_called_once_with('prerelease-linux-x64-full', manifest)

if __name__ == '__main__':
    unittest.main()
