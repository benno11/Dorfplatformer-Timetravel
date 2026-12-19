import importlib.util
import hashlib
import plistlib
import tempfile
import zipfile
from unittest.mock import patch
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location('manual_channels', Path(__file__).with_name('pin-prerelease.py'))
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class ManualChannelTests(unittest.TestCase):
    def test_stable_preserves_other_channels_and_maps_editions(self):
        document = {'channels': {'prerelease': {'version_id': 429}, 'nightly': {'status': 'available'}},
                    'installer_url': 'old', 'installer_urls': {'ios': {'arm64': 'old'}}}
        packages = {('windows-x64', 'full'): {'windows': {'x64': 'full.exe'}},
                    ('windows-x64', 'lite'): {'windows': {'x64': 'lite.exe'}},
                    ('android-universal', 'full'): {'android': {'arm64': 'game.apk'}}}
        result = module.stable_document(document, {'version': '3.0'}, '2.0', 500, packages, 'draft-main-500')
        self.assertEqual(result['installer_url'], 'full.exe')
        self.assertEqual(result['installer_urls'], {'windows': {'x64': 'full.exe'}, 'android': {'arm64': 'game.apk'}})
        self.assertEqual(result['channels']['prerelease'], {'version_id': 429})
        self.assertEqual(result['channels']['nightly'], {'status': 'available'})
        self.assertEqual(result['channels']['stable']['manifest_urls']['lite']['windows']['x64'],
                         f'https://github.com/{module.REPO}/releases/download/stable-windows-x64-lite/update-manifest.json')
        self.assertEqual(result['version_id'], 500)

    def test_rollout_leaves_stable_and_other_channels_intact(self):
        packages = {('linux-x64', 'full'): {'linux': {'x64': 'old.zip'}}}
        stable = module.stable_document({'channels': {'nightly': {'status': 'available'}}},
            {'version': '3.0.0'}, '2', 500, packages, 'draft-main-569')
        new_packages = {('linux-x64', 'full'): {'linux': {'x64': 'new.zip'}},
                        ('windows-x86', 'lite'): {'windows': {'x86': 'new-lite.exe'}}}
        for percent in (5, 25, 99):
            staged = module.rollout_document(stable, {'version': '3.0.1'}, '2', 1797701292,
                new_packages, 'draft-main-570', percent)
            self.assertEqual(staged['version_id'], 500)
            self.assertEqual(staged['installer_urls']['linux']['x64'], 'old.zip')
            self.assertEqual(staged['channels']['nightly'], {'status': 'available'})
            rollout = staged['channels']['stable']['rollout']
            self.assertEqual(rollout['percentage'], percent)
            self.assertEqual(rollout['candidates']['lite']['installer_urls']['windows']['x86'], 'new-lite.exe')
        with self.assertRaises(ValueError):
            module.rollout_document(stable, {'version': '3.0.1'}, '2', 1797701292,
                new_packages, 'draft-main-571', 5)
        module.rollout_document(stable, {'version': '3.0.1'}, '2', 1797701292,
            new_packages, 'draft-main-570', 0)
        self.assertNotIn('rollout', stable['channels']['stable'])
        module.rollout_document(stable, {'version': '3.0.1'}, '2', 1797701292,
            new_packages, 'draft-main-570', 5)
        promoted = module.stable_document(stable, {'version': '3.0.1'}, '2', 1797701292, new_packages, 'draft-main-570')
        self.assertEqual(promoted['version_id'], 1797701292)
        self.assertNotIn('rollout', promoted['channels']['stable'])

    def test_no_stale_legacy_installer_for_mobile_only_release(self):
        result = module.stable_document({'installer_url': 'old'}, {'version': '3'}, '2', 500,
                    {('ios-arm64', 'full'): {'ios': {'arm64': 'game.ipa'}}}, 'draft-main-500')
        self.assertNotIn('installer_url', result)

    def test_lite_only_cannot_replace_full_stable_manifest(self):
        with self.assertRaises(ValueError):
            module.stable_document({}, {'version': '3'}, '2', 500,
                {('windows-x64', 'lite'): {'windows': {'x64': 'lite.exe'}}}, 'draft-main-500')


    def test_configured_override_is_used_when_no_ios_package_exists(self):
        config = {'version': '3.0.0 RC2', 'version_id': 499, 'build_id_overrides': {'3.0.0 RC2': 499}}
        self.assertEqual(module.resolve_build_id(config, 535, {'assets': []}), 499)
        self.assertEqual(module.resolve_build_id({'version': '3.0', 'version_id': 499}, 535, {'assets': []}), 535)

    def test_ios_package_build_is_authoritative_even_with_dispatch_override(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'fixture.ipa'
            with zipfile.ZipFile(path, 'w') as archive:
                archive.writestr('Payload/game.app/Info.plist', plistlib.dumps(dict(
                    CFBundleIdentifier='com.benno111.dorfplatformertimetravel', CFBundleVersion='499')))
            data = path.read_bytes()
            asset = dict(name='platformer-ios-device.ipa', size=len(data),
                         digest='sha256:' + hashlib.sha256(data).hexdigest())
            release = dict(tag_name='draft-main-535', assets=[asset])
            def download(*args):
                (Path(args[args.index('--dir')+1]) / asset['name']).write_bytes(data)
            with patch.object(module, 'gh', side_effect=download):
                self.assertEqual(module.resolve_build_id({'version':'3.0'}, 535, release), 499)
                with self.assertRaises(ValueError):
                    module.resolve_build_id({'version':'3.0'}, 535,
                                            {**release, 'assets': [{**asset, 'size': 1}]})


if __name__ == '__main__':
    unittest.main()
