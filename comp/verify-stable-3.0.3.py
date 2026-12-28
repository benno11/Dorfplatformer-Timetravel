#!/usr/bin/env python3
"""Verify every stable 3.0.3 package before making its draft release public."""
import hashlib, json, os, re, subprocess, tempfile
from pathlib import Path
def gh(*args):
    return subprocess.check_output(['gh', *args], text=True)
repo = os.environ['GITHUB_REPOSITORY']
tag = os.environ['SOURCE_RELEASE']
build = int(os.environ['EXPECTED_BUILD_ID'])
assert re.fullmatch(r'draft-release-stable-3\.0\.3-\d+', tag), 'Wrong release tag'
release = json.loads(gh('api', '--paginate', f'repos/{repo}/releases?per_page=100', '--jq', f'.[] | select(.tag_name == "{tag}")'))
assert release['target_commitish'] == os.environ['EXPECTED_SOURCE_COMMIT'], 'Release commit mismatch'
assert release['name'] == '3.0.3', 'Release version mismatch'
assets = {x['name']: x for x in release['assets']}
required = {'platformer-ios-device.ipa', 'platformer-ios-device.ipsw',
            'platformer-ios-device-manifest.json', 'platformer-ios-device-sha256.txt',
            'df-launcher-linux-x64.tar.gz', 'df-launcher-panel-x64-setup.exe',
            'df-launcher-panel-x86-setup.exe'}
indexes = {}
pins = []
for edition in ('full', 'lite'):
    suffix = '-lite' if edition == 'lite' else ''
    for target, filename in (
        ('windows-x64', f'platformer-x64-windows{suffix}-installer.exe'),
        ('windows-x86', f'platformer-x86-windows{suffix}-installer.exe'),
        ('linux-x64', f'platformer-x64-linux{suffix}.zip')):
        index = f'df-package-index-{target}-{edition}.json'
        indexes[index] = (target, edition)
        required.update((filename, index))
        pins.append(f'stable-{target}-{edition}')
    prefix = 'platformer-android-lite-' if edition == 'lite' else ''
    required.update(f'{prefix}app-{abi}-release.apk' for abi in ('arm64-v8a','armeabi-v7a','x86_64','x86'))
    pins.append(f'stable-android-universal-{edition}')
pins.append('stable-ios-arm64-full')
missing = required - set(assets)
assert not missing, f'Missing release assets: {sorted(missing)}'
for name in required:
    asset = assets[name]
    assert asset['size'] > 0 and re.fullmatch(r'sha256:[0-9a-f]{64}', asset.get('digest') or ''), f'Unverified release asset: {name}'
with tempfile.TemporaryDirectory() as work:
    gh('release', 'download', tag, '--repo', repo, '--pattern', 'df-package-index-*.json', '--pattern', 'platformer-ios-device-manifest.json', '--dir', work)
    for name, (target, edition) in indexes.items():
        data = (Path(work) / name).read_bytes()
        assert len(data) == assets[name]['size'] and 'sha256:'+hashlib.sha256(data).hexdigest() == assets[name]['digest']
        index = json.loads(data)
        assert (index['version'], int(index['version_id']), index['target'], index['edition']) == ('3.0.3', build, target, edition)
        for package in index['packages']:
            archive = assets[package['name']]
            assert archive['size'] == package['size'] and archive['digest'] == 'sha256:'+package['sha256']
    name = 'platformer-ios-device-manifest.json'
    data = (Path(work) / name).read_bytes()
    assert len(data) == assets[name]['size'] and 'sha256:'+hashlib.sha256(data).hexdigest() == assets[name]['digest']
    ios = json.loads(data)
    assert ios['sdk'] == 'iphoneos' and ios['device_artifact'] is True
    assert ios['bundle_short_version'] == '3.0.3' and int(ios['bundle_version']) == build
    for extension in ('ipa', 'ipsw'):
        asset = assets[f'platformer-ios-device.{extension}']
        assert asset['size'] == ios[extension]['size_bytes'] and asset['digest'] == 'sha256:'+ios[extension]['sha256']
# Never move a channel back from a more recent stable build.
for pin in pins:
    with tempfile.TemporaryDirectory() as work:
        gh('release', 'download', pin, '--repo', repo, '--pattern', 'update-manifest.json', '--dir', work)
        manifest = json.loads((Path(work)/'update-manifest.json').read_text())
        assert int(manifest['version_id']) <= build, f'Newer stable build on {pin}'
if release['draft'] or release['prerelease']:
    gh('release', 'edit', tag, '--repo', repo, '--draft=false', '--prerelease=false', '--latest')
commit = json.loads(gh('api', f'repos/{repo}/commits/{tag}'))['sha']
assert commit == os.environ['EXPECTED_SOURCE_COMMIT'], 'Published tag commit mismatch'
print('Complete source release and all desktop package identities verified.')
