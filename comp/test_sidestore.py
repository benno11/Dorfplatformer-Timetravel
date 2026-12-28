import importlib.util
import json
from pathlib import Path
import plistlib
import tempfile
import unittest
import zipfile

spec = importlib.util.spec_from_file_location('source', Path(__file__).with_name('sidestore-source.py'))
source = importlib.util.module_from_spec(spec); spec.loader.exec_module(source)

class SourceTests(unittest.TestCase):
    def test_real_plist_formats_and_public_download(self):
        for fmt in (plistlib.FMT_XML, plistlib.FMT_BINARY):
            with self.subTest(fmt=fmt), tempfile.TemporaryDirectory() as directory:
                root = Path(directory); ipa = root / 'game.ipa'
                info = dict(CFBundleIdentifier='com.benno111.dorfplatformertimetravel',
                            CFBundleDisplayName='Dorfplatformer Timetravel', CFBundleVersion='420',
                            CFBundleShortVersionString='3.0.0 Alpha 4 Bugfix 1', MinimumOSVersion='15.0')
                with zipfile.ZipFile(ipa, 'w') as archive:
                    archive.writestr('Payload/platformer.app/Info.plist', plistlib.dumps(info, fmt=fmt))
                result = source.generate(ipa, f'https://github.com/{source.REPO}/releases/download/sidestore-build-420/platformer.ipa', '2026-11-18T12:00:00Z', root / 'site')
                version = result['apps'][0]['versions'][0]
                self.assertEqual(version['buildVersion'], '420')
                self.assertEqual(version['size'], ipa.stat().st_size)
                self.assertEqual(len(version['sha256']), 64)
                self.assertEqual(json.loads((root/'site/source.json').read_text()), result)
                self.assertIn('sidestore://source?', (root/'site/index.html').read_text())
                with self.assertRaises(ValueError):
                    source.generate(ipa, 'https://github.com/private/draft', '', root/'invalid')

publisher_spec = importlib.util.spec_from_file_location('publisher', Path(__file__).with_name('publish-sidestore.py'))
publisher = importlib.util.module_from_spec(publisher_spec); publisher_spec.loader.exec_module(publisher)

class Channels(unittest.TestCase):
    def test_sources_are_distinct_but_update_same_app(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory); ipa = root / 'game.ipa'
            with zipfile.ZipFile(ipa, 'w') as archive:
                archive.writestr('Payload/platformer.app/Info.plist', plistlib.dumps(dict(
                    CFBundleIdentifier='com.benno111.dorfplatformertimetravel', CFBundleVersion='450',
                    CFBundleShortVersionString='3.0.0', MinimumOSVersion='15.0')))
            sources = [source.generate(ipa, 'https://github.com/' + source.REPO + '/releases/download/sidestore-build-450/platformer.ipa',
                                       '2026-11-19T00:00:00Z', root / channel, channel)
                       for channel in ('nightly', 'prerelease')]
            self.assertNotEqual(sources[0]['identifier'], sources[1]['identifier'])
            self.assertEqual(sources[0]['apps'][0]['bundleIdentifier'], sources[1]['apps'][0]['bundleIdentifier'])
            self.assertTrue(sources[1]['sourceURL'].endswith('/prerelease/source.json'))
            source.landing(root, ['nightly', 'prerelease'])
            self.assertEqual(json.loads((root / 'source.json').read_text()), sources[0])
            self.assertIn('/prerelease/source.json', (root / 'index.html').read_text())

    def test_platform_success_and_weekly_cutoff(self):
        import datetime as dt
        cutoff = dt.datetime(2026, 11, 17, tzinfo=dt.timezone.utc)
        def run(build):
            return dict(id=build, run_number=build, event='push', head_repository={'full_name': publisher.REPO})
        runs = [run(n) for n in (416, 417, 418, 419, 420)]
        def jobs(run):
            n = run['run_number']
            return [dict(name='iOS Package (iphoneos)', conclusion='failure' if n == 420 else 'success',
                         completed_at='2026-11-16T23:00:00Z' if n <= 418 else '2026-11-18T00:00:00Z')]
        nightly, prerelease = publisher.select_runs(runs, jobs, cutoff)
        self.assertEqual(nightly['run_number'], 419)
        self.assertEqual(prerelease['run_number'], 418)
        nightly, bootstrap = publisher.select_runs(runs, jobs, cutoff - dt.timedelta(days=7))
        self.assertEqual(bootstrap['run_number'], 417)
        self.assertEqual(publisher.boundary(cutoff + dt.timedelta(days=6)), cutoff)


class ManualPrerelease(unittest.TestCase):
    def test_current_week_pin_overrides_weekly_choice(self):
        import datetime as dt
        cutoff = dt.datetime(2026, 11, 17, tzinfo=dt.timezone.utc)
        run = dict(run_number=429, head_sha='chosen')
        pin = dict(pin_mode='manual', snapshot_date='2026-11-17', version_id=429,
                   source_release='draft-main-429', commit='chosen')
        self.assertEqual(publisher.manual_selection(pin, [run], cutoff), run)
        self.assertIsNone(publisher.manual_selection({**pin, 'snapshot_date':'2026-11-10'}, [run], cutoff))
        with self.assertRaises(ValueError):
            publisher.manual_selection(pin, [{**run, 'head_sha':'other'}], cutoff)


class ReleaseSelectionRegression(unittest.TestCase):
    def test_manual_pin_supports_overridden_build_id(self):
        import datetime as dt
        cutoff = dt.datetime(2026, 12, 8, tzinfo=dt.timezone.utc)
        pin = dict(pin_mode='manual', snapshot_date='2026-12-08', version_id=498,
                   source_release='draft-main-498', commit='rc1')
        old = dict(id=1, run_number=498, head_sha='old')
        actual = dict(id=2, run_number=504, head_sha='rc1')
        self.assertEqual(publisher.manual_selection(pin, [old, actual], cutoff),
                         {**actual, 'build_id': 498, 'source_release': 'draft-main-498'})

    def test_skips_successful_job_without_release_assets(self):
        import datetime as dt
        cutoff = dt.datetime(2026, 12, 8, tzinfo=dt.timezone.utc)
        def run(n):
            return dict(id=n, run_number=n, event='push', head_repository={'full_name': publisher.REPO})
        def jobs(r):
            return [dict(name='iOS Package (iphoneos)', conclusion='success', completed_at='2026-12-07T00:00:00Z')]
        nightly, weekly = publisher.select_runs([run(504), run(497)], jobs, cutoff,
                                                package_available=lambda r: r['run_number'] == 497)
        self.assertEqual(nightly['run_number'], 497)
        self.assertEqual(weekly['run_number'], 497)

    def test_automatic_nightly_uses_real_build_id_not_workflow_number(self):
        import hashlib
        from unittest.mock import patch
        run = dict(run_number=571, head_sha='a'*40, updated_at='2026-12-19T13:00:00Z')
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            fixture = root / 'fixture.ipa'
            with zipfile.ZipFile(fixture, 'w') as archive:
                archive.writestr('Payload/game.app/Info.plist', plistlib.dumps(dict(
                    CFBundleIdentifier='com.benno111.dorfplatformertimetravel', CFBundleVersion='500',
                    CFBundleShortVersionString='3.0.0', MinimumOSVersion='15.0')))
            data = fixture.read_bytes()
            def gh(*args):
                if args[:2] == ('release', 'download'):
                    self.assertEqual(args[2], 'draft-main-571')
                    folder = Path(args[args.index('--dir')+1])
                    (folder / 'platformer-ios-device.ipa').write_bytes(data)
                    (folder / 'platformer-ios-device-manifest.json').write_text(json.dumps({
                        'ipa':{'sha256':hashlib.sha256(data).hexdigest(),'size_bytes':len(data)}}))
                return ''
            with patch.object(publisher, 'release_info', return_value=None), \
                 patch.object(publisher, 'gh', side_effect=gh) as commands:
                publisher.publish_ipa(run, source, root/'feed', 'nightly')
            version = json.loads((root/'feed/source.json').read_text())['apps'][0]['versions'][0]
            self.assertEqual(version['buildVersion'], '500')
            self.assertIn('/sidestore-build-571/', version['downloadURL'])
            self.assertTrue(any(call.args[:3] == ('release','edit','sidestore-build-571') for call in commands.call_args_list))

    def test_release_assets_must_exist_and_match_commit(self):
        from unittest.mock import patch
        run = dict(run_number=504, build_id=498, source_release='draft-main-498', head_sha='a'*40)
        assets = [dict(name='platformer-ios-device.ipa'), dict(name='platformer-ios-device-manifest.json')]
        with patch.object(publisher, 'release_info', return_value=None):
            self.assertFalse(publisher.release_has_ipa(run))
        with patch.object(publisher, 'release_info', return_value=dict(assets=assets[:1], targetCommitish='a'*40)):
            self.assertFalse(publisher.release_has_ipa(run))
        with patch.object(publisher, 'release_info', return_value=dict(assets=assets, targetCommitish='b'*40)):
            self.assertFalse(publisher.release_has_ipa(run))
        with patch.object(publisher, 'release_info', return_value=dict(assets=assets, targetCommitish='a'*40)):
            self.assertTrue(publisher.release_has_ipa(run))


class UpdaterSelection(unittest.TestCase):
    def manifest(self, tag='draft-main-498', build=498):
        return dict(version_id=build, commit='a'*40, target='ios-arm64', edition='full',
                    built_at='2026-12-08T22:00:00Z',
                    installer_urls={'ios': {'arm64': f'https://github.com/{publisher.REPO}/releases/download/{tag}/platformer-ios-device.ipa'}})

    def test_selects_exact_public_package_from_updater(self):
        manifest = self.manifest()
        self.assertEqual(publisher.updater_package(manifest), ('draft-main-498', manifest['installer_urls']['ios']['arm64']))
        self.assertEqual(publisher.updater_package(self.manifest('build-505-1-ios-arm64-full', 505))[0],
                         'build-505-1-ios-arm64-full')

    def test_stable_release_branch_uses_verified_version_and_exact_build(self):
        import hashlib
        from unittest.mock import patch
        tag = 'draft-release-stable-3.0.3-632'
        build = 1798501200
        manifest = {**self.manifest(tag, build), 'channel': 'stable',
                    'source_release': tag, 'version': '3.0.3'}
        self.assertEqual(publisher.updater_package(manifest)[0], tag)
        stable = dict(channel='stable', version='3.0.3', version_id=build, installer_urls=manifest['installer_urls'])
        with patch.object(publisher, 'read_stable_rollout_plan', return_value=None), \
                patch.object(publisher, 'read_stable_manifest', return_value=stable), \
                patch.object(publisher, 'read_platform_manifest', return_value=manifest):
            self.assertEqual(publisher.read_updater_manifest('stable'), manifest)
        with patch.object(publisher, 'read_stable_rollout_plan', return_value=None), \
                patch.object(publisher, 'read_stable_manifest', return_value={**stable, 'version_id':build-1}), \
                patch.object(publisher, 'read_platform_manifest', return_value=manifest):
            with self.assertRaisesRegex(ValueError, 'Stable API and iOS platform manifest disagree'):
                publisher.read_updater_manifest('stable')
        for bad in ({**manifest, 'channel': 'nightly'}, {**manifest, 'version': '3.1.0'},
                    {**manifest, 'source_release': 'draft-release-stable-3.0.3-633'}):
            with self.assertRaises(ValueError):
                publisher.updater_package(bad)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            fixture = root / 'fixture.ipa'
            with zipfile.ZipFile(fixture, 'w') as archive:
                archive.writestr('Payload/game.app/Info.plist', plistlib.dumps(dict(
                    CFBundleIdentifier='com.benno111.dorfplatformertimetravel',
                    CFBundleVersion=str(build), CFBundleShortVersionString='3.0.3',
                    MinimumOSVersion='15.0')))
            data = fixture.read_bytes()
            url = manifest['installer_urls']['ios']['arm64']
            asset = dict(name='platformer-ios-device.ipa', size=len(data),
                         digest='sha256:' + hashlib.sha256(data).hexdigest(),
                         browser_download_url=url)
            release = dict(draft=False, prerelease=False, published_at='2026-12-28T15:00:00Z',
                           assets=[asset])
            def download(*args):
                (Path(args[args.index('--dir')+1]) / asset['name']).write_bytes(data)
            with patch.object(publisher, 'read_updater_manifest', return_value=manifest), \
                    patch.object(publisher, 'api', side_effect=[release, dict(sha=manifest['commit'])]), \
                    patch.object(publisher, 'gh', side_effect=download):
                publisher.publish_updater(source, root/'feed', 'stable')
            version = json.loads((root/'feed/source.json').read_text())['apps'][0]['versions'][0]
            self.assertEqual(version['downloadURL'], url)
            self.assertEqual(version['version'], '3.0.3')
            self.assertEqual(version['buildVersion'], str(build))
            ipa = root / asset['name']
            ipa.write_bytes(data)
            for bad_release in ({**release, 'draft':True}, {**release, 'prerelease':True},
                                {**release, 'published_at':None}):
                with self.assertRaises(ValueError):
                    publisher.verify_updater_asset(ipa, bad_release, manifest, manifest['commit'])
            with self.assertRaises(ValueError):
                publisher.check_updater_build(manifest, tag, '632', 'stable')

    def test_rejects_mutable_channel_alias_and_non_device_assets(self):
        for tag in ('nightly-ios-arm64-full', 'prerelease-ios-arm64-full', '../evil'):
            with self.subTest(tag=tag), self.assertRaises(ValueError):
                publisher.updater_package(self.manifest(tag))
        for url in ('https://example.com/game.ipa',
                    f'https://github.com/{publisher.REPO}/releases/download/draft-main-498/platformer-ios-simulator.ipa'):
            manifest = self.manifest()
            manifest['installer_urls']['ios']['arm64'] = url
            with self.assertRaises(ValueError):
                publisher.updater_package(manifest)

    def test_checks_release_digest_size_commit_and_publication(self):
        import hashlib
        data = b'ipa'
        manifest = self.manifest()
        asset = dict(name='platformer-ios-device.ipa', size=len(data),
                     digest='sha256:' + hashlib.sha256(data).hexdigest(),
                     browser_download_url=manifest['installer_urls']['ios']['arm64'])
        release = dict(draft=False, assets=[asset])
        with tempfile.TemporaryDirectory() as directory:
            ipa = Path(directory) / asset['name']
            ipa.write_bytes(data)
            publisher.verify_updater_asset(ipa, release, manifest, 'a'*40)
            for bad_release, bad_commit in (({**release, 'draft': True}, 'a'*40),
                    ({**release, 'assets': [{**asset, 'size': 1}]}, 'a'*40),
                    ({**release, 'assets': [{**asset, 'digest': 'sha256:'+'0'*64}]}, 'a'*40),
                    (release, 'b'*40)):
                with self.assertRaises(ValueError):
                    publisher.verify_updater_asset(ipa, bad_release, manifest, bad_commit)

    def test_build_override_is_only_tolerated_for_legacy_nightly_metadata(self):
        self.assertFalse(publisher.check_updater_build(self.manifest(), 'draft-main-498', '498', 'prerelease'))
        with self.assertRaises(ValueError):
            publisher.check_updater_build(self.manifest(), 'draft-main-498', '499', 'prerelease')
        self.assertTrue(publisher.check_updater_build(self.manifest('build-505-1-ios-arm64-full', 505),
                                                     'build-505-1-ios-arm64-full', '498', 'nightly'))
        with self.assertRaises(ValueError):
            publisher.check_updater_build(self.manifest('build-505-1-ios-arm64-full', 505),
                                          'build-505-1-ios-arm64-full', '498', 'prerelease')

    def test_legacy_manual_prerelease_and_stable_tag_number(self):
        manifest = {**self.manifest('draft-main-535', 535),
                    'pin_mode': 'manual', 'source_release': 'draft-main-535'}
        for channel in ('stable', 'prerelease'):
            self.assertTrue(publisher.check_updater_build(manifest, 'draft-main-535', '499', channel))
        for bad in ({**manifest, 'pin_mode': 'automatic'}, {**manifest, 'source_release': 'draft-main-536'},
                    {**manifest, 'version_id': 534}):
            with self.assertRaises(ValueError):
                publisher.check_updater_build(bad, 'draft-main-535', '499', 'prerelease')

    def test_corrected_manual_pin_preserves_release_tag_and_real_build_id(self):
        import datetime as dt
        cutoff = dt.datetime(2026, 12, 15, tzinfo=dt.timezone.utc)
        run = dict(run_number=535, head_sha='chosen')
        manifest = dict(pin_mode='manual', snapshot_date='2026-12-15', version_id=499,
                        source_release='draft-main-535', commit='chosen')
        self.assertEqual(publisher.manual_selection(manifest, [run], cutoff),
                         {**run, 'build_id': 499, 'source_release': 'draft-main-535'})

    def test_prerelease_publication_uses_actual_verified_ipa_bundle_build(self):
        import hashlib
        from unittest.mock import patch
        manifest = {**self.manifest('draft-main-535', 535),
                    'pin_mode': 'manual', 'source_release': 'draft-main-535'}
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / 'feed'
            ipa = Path(directory) / 'fixture.ipa'
            with zipfile.ZipFile(ipa, 'w') as archive:
                archive.writestr('Payload/game.app/Info.plist', plistlib.dumps(dict(
                    CFBundleIdentifier='com.benno111.dorfplatformertimetravel', CFBundleVersion='499',
                    CFBundleShortVersionString='3.0.0', MinimumOSVersion='15.0')))
            data = ipa.read_bytes()
            url = manifest['installer_urls']['ios']['arm64']
            asset = dict(name='platformer-ios-device.ipa', size=len(data),
                         digest='sha256:' + hashlib.sha256(data).hexdigest(), browser_download_url=url)
            def download(*args):
                (Path(args[args.index('--dir')+1]) / asset['name']).write_bytes(data)
            with patch.object(publisher, 'read_updater_manifest', return_value=manifest), \
                    patch.object(publisher, 'api', side_effect=[dict(draft=False, assets=[asset]), dict(sha=manifest['commit'])]), \
                    patch.object(publisher, 'gh', side_effect=download):
                publisher.publish_updater(source, output, 'prerelease')
            version = json.loads((output / 'source.json').read_text())['apps'][0]['versions'][0]
            self.assertEqual(version['downloadURL'], url)
            self.assertEqual(version['buildVersion'], '499')


class StableUpdaterSelection(unittest.TestCase):
    def stable_manifest(self):
        return dict(channel='stable', version_id=498, installer_urls={'ios': {'arm64':
            f'https://github.com/{publisher.REPO}/releases/download/draft-main-498/platformer-ios-device.ipa'}})

    def test_operator_selected_300_uses_verified_real_build_not_release_number(self):
        from unittest.mock import patch
        tag = publisher.STABLE_300_RELEASE
        base = f'https://github.com/{publisher.REPO}/releases'
        stable = dict(channel='stable', version='3.0.0', version_id=572,
                      installer_url=f'{base}/download/{tag}/platformer-x64-windows-installer.exe',
                      installer_urls={'windows': {'x64': f'{base}/download/{tag}/platformer-x64-windows-installer.exe'}})
        with patch.object(publisher, 'read_stable_rollout_plan', return_value=None), \
                patch.object(publisher, 'read_stable_manifest', return_value=stable), \
                patch.object(publisher, 'read_platform_manifest') as platform:
            manifest = publisher.read_updater_manifest('stable')
            self.assertEqual(publisher.updater_package(manifest)[0], tag)
            self.assertEqual(manifest['commit'], publisher.STABLE_300_COMMIT)
            self.assertEqual(manifest['version_id'], 500)
            self.assertTrue(manifest['require_stable_release'])
            platform.assert_not_called()
        stable['version_id'] = 500
        self.assertEqual(publisher.selected_stable_300(stable)['version_id'], 500)
        for bad in ({**stable, 'channel': 'nightly'}, {**stable, 'version': '3.0.1'},
                    {**stable, 'version_id': 501},
                    {**stable, 'installer_url': stable['installer_url'].replace(tag, 'draft-main-569')},
                    {**stable, 'channels': {'stable': {'source_release_url': f'{base}/tag/draft-main-569'}}}):
            self.assertIsNone(publisher.selected_stable_300(bad))
        with self.assertRaises(ValueError):
            publisher.selected_stable_300({**stable, 'installer_urls': {'ios': {'arm64': 'wrong'}}})

    def test_operator_selected_stable_requires_public_stable_release(self):
        import hashlib
        base = f'https://github.com/{publisher.REPO}/releases'
        tag = publisher.STABLE_300_RELEASE
        stable = dict(channel='stable', version='3.0.0', version_id=572,
                      installer_url=f'{base}/download/{tag}/platformer-x64-windows-installer.exe')
        manifest = publisher.selected_stable_300(stable)
        data = b'ipa'
        asset = dict(name='platformer-ios-device.ipa', size=len(data),
                     digest='sha256:' + hashlib.sha256(data).hexdigest(),
                     browser_download_url=manifest['installer_urls']['ios']['arm64'])
        release = dict(draft=False, prerelease=False, published_at='2026-12-21T06:07:21Z', assets=[asset])
        with tempfile.TemporaryDirectory() as directory:
            ipa = Path(directory) / asset['name']
            ipa.write_bytes(data)
            publisher.verify_updater_asset(ipa, release, manifest, publisher.STABLE_300_COMMIT)
            for bad in ({**release, 'draft': True}, {**release, 'prerelease': True},
                        {**release, 'published_at': None}):
                with self.assertRaises(ValueError):
                    publisher.verify_updater_asset(ipa, bad, manifest, publisher.STABLE_300_COMMIT)

    def test_scheduled_stable_is_empty_until_release_is_live(self):
        import datetime as dt
        plan = dict(publish_at='2026-12-21T05:00:00Z', version_id=500,
                    source_release='draft-main-569', commit='a'*40)
        due = dt.datetime(2026, 12, 21, 5, tzinfo=dt.timezone.utc)
        stable = dict(version_id=500, channels={'stable':{
            'version_id':500, 'source_release_url':f'https://github.com/{publisher.REPO}/releases/tag/draft-main-569'}})
        self.assertFalse(publisher.stable_rollout_ready(plan, due-dt.timedelta(seconds=1), stable))
        self.assertFalse(publisher.stable_rollout_ready(plan, due, dict(version_id=239)))
        self.assertFalse(publisher.stable_rollout_ready(plan, due, dict(version_id=500)))
        self.assertTrue(publisher.stable_rollout_ready(plan, due, stable))
        self.assertTrue(publisher.stable_rollout_ready(plan, due, dict(version_id=501)))

    def test_scheduled_stable_requires_matching_platform_release(self):
        from unittest.mock import patch
        import datetime as dt
        plan = dict(publish_at='2026-12-21T05:00:00Z', version_id=500,
                    source_release='draft-main-569', commit='a'*40)
        due = dt.datetime(2026, 12, 21, 5, tzinfo=dt.timezone.utc)
        platform = {**UpdaterSelection().manifest('draft-main-569', 500),
                    'source_release':'draft-main-569', 'channel':'stable'}
        stable = dict(channel='stable', version_id=500, installer_urls=platform['installer_urls'],
                      channels={'stable':{'version_id':500,
                        'source_release_url':f'https://github.com/{publisher.REPO}/releases/tag/draft-main-569'}})
        ready = publisher.stable_rollout_ready
        with patch.object(publisher, 'read_stable_rollout_plan', return_value=plan), \
             patch.object(publisher, 'stable_rollout_ready', side_effect=lambda p,n,s=None: ready(p,due,s)), \
             patch.object(publisher, 'read_stable_manifest', return_value=stable), \
             patch.object(publisher, 'read_platform_manifest', return_value=platform):
            self.assertEqual(publisher.read_updater_manifest('stable'), platform)
        with patch.object(publisher, 'read_stable_rollout_plan', return_value=plan), \
             patch.object(publisher, 'stable_rollout_ready', side_effect=lambda p,n,s=None: ready(p,due,s)), \
             patch.object(publisher, 'read_stable_manifest', return_value=stable), \
             patch.object(publisher, 'read_platform_manifest', return_value={**platform, 'commit':'b'*40}):
            self.assertIsNone(publisher.read_updater_manifest('stable'))

    def test_stable_without_ios_does_not_read_another_channel(self):
        from unittest.mock import patch
        stable = dict(channel='stable', version_id=239, installer_urls={'windows': {'x64': 'installer.exe'}})
        with patch.object(publisher, 'read_stable_rollout_plan', return_value=None), \
                patch.object(publisher, 'read_stable_manifest', return_value=stable), \
                patch.object(publisher, 'read_platform_manifest') as platform:
            self.assertIsNone(publisher.read_updater_manifest('stable'))
            platform.assert_not_called()

    def test_stable_platform_manifest_must_match_live_updater(self):
        from unittest.mock import patch
        stable = self.stable_manifest()
        platform = {**UpdaterSelection().manifest(), 'channel': 'stable'}
        with patch.object(publisher, 'read_stable_rollout_plan', return_value=None), \
                patch.object(publisher, 'read_stable_manifest', return_value=stable), \
                patch.object(publisher, 'read_platform_manifest', return_value=platform) as read:
            self.assertEqual(publisher.read_updater_manifest('stable'), platform)
            read.assert_called_once_with('stable')
        wrong = {**platform, 'version_id': 499}
        with patch.object(publisher, 'read_stable_rollout_plan', return_value=None), \
                patch.object(publisher, 'read_stable_manifest', return_value=stable), \
                patch.object(publisher, 'read_platform_manifest', return_value=wrong):
            with self.assertRaises(ValueError):
                publisher.read_updater_manifest('stable')

    def test_nightly_and_prerelease_use_only_their_own_manifest(self):
        from unittest.mock import patch
        for channel in ('nightly', 'prerelease'):
            platform = {**UpdaterSelection().manifest(), 'channel': channel}
            with patch.object(publisher, 'read_platform_manifest', return_value=platform) as read, \
                    patch.object(publisher, 'read_stable_manifest') as stable:
                self.assertEqual(publisher.read_updater_manifest(channel), platform)
                read.assert_called_once_with(channel)
                stable.assert_not_called()

    def test_stable_empty_source_is_valid_and_does_not_reuse_nightly(self):
        from unittest.mock import patch
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / 'stable'
            with patch.object(publisher, 'read_updater_manifest', return_value=None), \
                    patch.object(publisher, 'gh') as gh:
                publisher.publish_updater(source, output, 'stable')
                gh.assert_not_called()
            result = json.loads((output / 'source.json').read_text())
            self.assertEqual(result['apps'], [])
            self.assertTrue(result['sourceURL'].endswith('/stable/source.json'))
            self.assertIn('No stable iOS build', (output / 'index.html').read_text())

    def test_stable_source_points_to_the_exact_ipa(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            ipa = root / 'game.ipa'
            with zipfile.ZipFile(ipa, 'w') as archive:
                archive.writestr('Payload/platformer.app/Info.plist', plistlib.dumps(dict(
                    CFBundleIdentifier='com.benno111.dorfplatformertimetravel', CFBundleVersion='498',
                    CFBundleShortVersionString='3.0.0', MinimumOSVersion='15.0')))
            url = self.stable_manifest()['installer_urls']['ios']['arm64']
            feeds = {channel: source.generate(ipa, url, '2026-12-08T22:00:00Z', root / channel, channel)
                     for channel in ('stable', 'prerelease', 'nightly')}
            self.assertEqual(feeds['stable']['apps'][0]['versions'][0]['downloadURL'], url)
            self.assertEqual(len({feed['identifier'] for feed in feeds.values()}), 3)
            source.landing(root, list(feeds))
            self.assertIn('/stable/source.json', (root / 'index.html').read_text())
            self.assertEqual(json.loads((root / 'source.json').read_text()), feeds['nightly'])

    def test_legacy_prerelease_mode_still_uses_nightly_updater_pin(self):
        from unittest.mock import patch
        run = dict(id=620, run_number=620, head_sha='commit')
        with tempfile.TemporaryDirectory() as directory, \
                patch('sys.argv', ['publish-sidestore.py', '--output', directory,
                                   '--selection-mode', 'automatic']), \
                patch.object(publisher, 'gh', return_value=json.dumps([{'workflow_runs':[run]}])), \
                patch.object(publisher, 'read_manual_selection', return_value=run), \
                patch.object(publisher, 'select_runs', return_value=(run, run)), \
                patch.object(publisher, 'publish_updater', side_effect=lambda module, output, channel:
                             module.generate_unavailable(output, channel)) as publish, \
                patch.object(publisher, 'publish_ipa', side_effect=lambda run, module, output, channel:
                             module.generate_unavailable(output, channel)) as legacy:
            publisher.main()
            self.assertEqual([call.args[2] for call in publish.call_args_list], ['stable', 'nightly'])
            self.assertEqual(legacy.call_args.args[3], 'prerelease')
            self.assertTrue((Path(directory) / 'nightly/source.json').exists())

    def test_main_publishes_all_three_updater_channels(self):
        from unittest.mock import patch
        with tempfile.TemporaryDirectory() as directory, \
                patch('sys.argv', ['publish-sidestore.py', '--output', directory]), \
                patch.object(publisher, 'publish_updater', side_effect=lambda module, output, channel:
                             module.generate_unavailable(output, channel)) as publish:
            publisher.main()
            self.assertEqual([call.args[2] for call in publish.call_args_list],
                             ['stable', 'prerelease', 'nightly'])
            self.assertTrue((Path(directory) / 'stable/source.json').exists())


if __name__ == '__main__':
    unittest.main()
