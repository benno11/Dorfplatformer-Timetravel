#!/usr/bin/env python3
"""Manually pin a published main build without republishing its packages."""
import base64
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import plistlib
import re
import subprocess
import tempfile
import zipfile

REPO = 'benno11/Dorfplatformer-Timetravel'


def gh(*args):
    return subprocess.check_output(['gh', *args], text=True)


def validated_build_id(value):
    if type(value) is not int and not (isinstance(value, str) and value.isascii() and value.isdecimal()):
        raise ValueError(f'Invalid build ID: {value!r}')
    build = int(value)
    if not 1 <= build <= 2100000000:
        raise ValueError(f'Build ID out of range: {build}')
    return build


def resolve_build_id(config, release_number, release):
    """Use the actual published device build, not the release tag number."""
    asset = next((a for a in release['assets'] if a['name'] == 'platformer-ios-device.ipa'), None)
    if asset is None:
        # Without iOS, use the same checked-in override as the build script.
        return validated_build_id(config.get('build_id_overrides', {}).get(config.get('version'), release_number))
    with tempfile.TemporaryDirectory() as directory:
        gh('release', 'download', release['tag_name'], '--repo', REPO,
           '--pattern', asset['name'], '--dir', directory)
        ipa = Path(directory) / asset['name']
        if (ipa.stat().st_size != asset['size'] or
                'sha256:' + hashlib.sha256(ipa.read_bytes()).hexdigest() != asset.get('digest')):
            raise ValueError('Published iOS package size or digest does not match')
        with zipfile.ZipFile(ipa) as archive:
            names = [name for name in archive.namelist()
                     if name.startswith('Payload/') and name.count('/') == 2 and name.endswith('.app/Info.plist')]
            if len(names) != 1:
                raise ValueError('Expected exactly one iOS device app bundle')
            info = plistlib.loads(archive.read(names[0]))
        if info.get('CFBundleIdentifier') != 'com.benno111.dorfplatformertimetravel':
            raise ValueError('Unexpected iOS bundle identifier')
        return validated_build_id(info['CFBundleVersion'])


def stable_document(document, config, sandbox_version, build, packages, source):
    """Keep other channel settings and publish only packages present in this build."""
    urls = {}
    manifests = {}
    for (target, edition), platforms in packages.items():
        if edition == 'full':
            for platform, architectures in platforms.items():
                urls.setdefault(platform, {}).update(architectures)
        platform, architecture = target.split('-')
        manifests.setdefault(edition, {}).setdefault(platform, {})[architecture] = (
            f'https://github.com/{REPO}/releases/download/stable-{target}-{edition}/update-manifest.json')
    if not urls:
        raise ValueError('Stable publication requires full-edition packages.')
    document.update(version=config['version'], version_id=build, sandbox_version=sandbox_version,
                    channel='stable', installer_urls=urls,
                    notes=f'Manually selected stable release: {source}.')
    document.pop('installer_url', None)
    if urls.get('windows', {}).get('x64'):
        document['installer_url'] = urls['windows']['x64']
    document.setdefault('channels', {})['stable'] = {'manifest_urls': manifests,
        'version': config['version'], 'version_id': build,
        'source_release_url': f'https://github.com/{REPO}/releases/tag/{source}'}
    return document


def update_stable_api(config, sandbox_version, build, packages, source):
    endpoint = 'repos/Benno111/Dorfplatformer-API/contents/update-manifest.json'
    current = json.loads(gh('api', endpoint))
    document = json.loads(base64.b64decode(current['content']))
    document = stable_document(document, config, sandbox_version, build, packages, source)
    payload = {'message': f'Update stable to {source}', 'sha': current['sha'],
               'content': base64.b64encode((json.dumps(document, indent=2)+'\n').encode()).decode()}
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / 'request.json'
        path.write_text(json.dumps(payload))
        gh('api', '--method', 'PUT', endpoint, '--input', str(path))
    saved = json.loads(gh('api', endpoint))
    if json.loads(base64.b64decode(saved['content'])) != document:
        raise RuntimeError('Stable API manifest verification failed')


def main():
    channel = os.environ.get('UPDATE_CHANNEL', 'prerelease')
    if channel not in ('prerelease', 'stable'):
        raise ValueError('Select prerelease or stable.')
    source = os.environ['SOURCE_RELEASE']
    match = re.fullmatch(r'draft-main-(\d+)', source)
    if not match:
        raise ValueError('Select a draft-main-N build release.')
    release = json.loads(gh('api', f'repos/{REPO}/releases/tags/{source}'))
    if release['draft']:
        raise ValueError('Publish the source release before selecting it.')
    commit = json.loads(gh('api', f'repos/{REPO}/commits/{source}'))['sha']
    config = json.loads(base64.b64decode(json.loads(gh('api', f'repos/{REPO}/contents/assets/config.json?ref={commit}'))['content']))
    sandbox = json.loads(gh('api', f'repos/{REPO}/contents/src/SandboxVersion.h?ref={commit}'))
    sandbox_version = re.search(r'version\[\] = "([^"]+)"', base64.b64decode(sandbox['content']).decode()).group(1)
    assets = {a['name']: a['browser_download_url'] for a in release['assets']}
    packages = {}
    for edition in ('full', 'lite'):
        suffix = '-lite' if edition == 'lite' else ''
        for target, filename in [('windows-x64', f'platformer-x64-windows{suffix}-installer.exe'),
                                 ('windows-x86', f'platformer-x86-windows{suffix}-installer.exe'),
                                 ('linux-x64', f'platformer-x64-linux{suffix}.zip')]:
            if filename in assets:
                platform, arch = target.split('-')
                packages[(target, edition)] = {platform: {arch: assets[filename]}}
        prefix = 'platformer-android-lite-' if edition == 'lite' else ''
        android = {arch: assets[prefix + f'app-{abi}-release.apk'] for arch, abi in
                   [('arm64', 'arm64-v8a'), ('arm', 'armeabi-v7a'), ('x64', 'x86_64'), ('x86', 'x86')]
                   if prefix + f'app-{abi}-release.apk' in assets}
        if android:
            packages[('android-universal', edition)] = {'android': android}
    if 'platformer-ios-device.ipa' in assets:
        packages[('ios-arm64', 'full')] = {'ios': {'arm64': assets['platformer-ios-device.ipa']}}
    if not packages:
        raise ValueError('No supported packages in the source release.')
    build_id = resolve_build_id(config, int(match[1]), release)
    expected_build = os.environ.get('EXPECTED_BUILD_ID')
    expected_commit = os.environ.get('EXPECTED_SOURCE_COMMIT')
    if expected_build and build_id != validated_build_id(expected_build):
        raise ValueError(f'Expected build {expected_build}, found {build_id}')
    if expected_commit and commit != expected_commit:
        raise ValueError('Selected release source commit does not match the rollout plan')
    print(f'Selected {source}: package build ID {build_id}')
    deferred = os.environ.get('DEFER_STABLE_API') == '1'
    api_only = os.environ.get('STABLE_API_ONLY') == '1'
    if api_only and (channel != 'stable' or deferred):
        raise ValueError('API-only publication requires the stable channel')
    if channel == 'stable':
        if not any(edition == 'full' for target, edition in packages):
            raise ValueError('Stable publication requires full-edition packages.')
        if not deferred:
            gh('api', 'repos/Benno111/Dorfplatformer-API/contents/update-manifest.json')
    if api_only:
        for (target, edition) in packages:
            tag = f'stable-{target}-{edition}'
            pinned = json.loads(gh('api', f'repos/{REPO}/releases/tags/{tag}'))
            asset = next(a for a in pinned['assets'] if a['name'] == 'update-manifest.json')
            manifest = json.loads(gh('api', asset['url'], '-H', 'Accept: application/octet-stream'))
            if (manifest.get('source_release') != source or manifest.get('commit') != commit or
                    manifest.get('version_id') != build_id or manifest.get('channel') != 'stable'):
                raise ValueError(f'Stable pin not verified: {tag}')
        update_stable_api(config, sandbox_version, build_id, packages, source)
        return
    now = dt.datetime.now(dt.timezone.utc)
    anchor = dt.datetime(2026, 11, 10, tzinfo=dt.timezone.utc)
    if now < anchor:
        raise ValueError('The prerelease schedule has not started.')
    snapshot = str((anchor + dt.timedelta(weeks=(now-anchor).days//7)).date())
    existing = set(gh('api', '--paginate', f'repos/{REPO}/releases?per_page=100', '--jq', '.[].tag_name').splitlines())
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / 'update-manifest.json'
        for (target, edition), urls in packages.items():
            manifest = dict(version=config['version'], sandbox_version=sandbox_version, version_id=build_id, channel=channel,
                            target=target, edition=edition, commit=commit, source_release=source,
                            source_release_url=release['html_url'], built_at=release['published_at'],
                            snapshot_date=snapshot, pinned_at=now.isoformat(), pin_mode='manual',
                            installer_urls=urls, notes=f'Manually selected {channel}: {source}.')
            path.write_text(json.dumps(manifest, indent=2) + '\n')
            tags = (f'prerelease-{snapshot}-{target}-{edition}', f'prerelease-{target}-{edition}') if channel == 'prerelease' else (f'stable-{target}-{edition}',)
            for tag in tags:
                if tag not in existing:
                    gh('release', 'create', tag, '--repo', REPO, '--target', commit, '--prerelease',
                       '--title', tag, '--notes', f'Manually pinned to {source}.', '--latest=false')
                gh('release', 'upload', tag, str(path), '--repo', REPO, '--clobber')
                saved = json.loads(gh('api', f'repos/{REPO}/releases/tags/{tag}'))
                asset = next(a for a in saved['assets'] if a['name'] == path.name)
                actual = json.loads(gh('api', asset['url'], '-H', 'Accept: application/octet-stream'))
                if actual != manifest:
                    raise RuntimeError(f'Manifest verification failed: {tag}')
                print(f'Pinned and verified {tag} -> {source}')
        if channel == 'stable' and not deferred:
            update_stable_api(config, sandbox_version, build_id, packages, source)


if __name__ == '__main__':
    main()
