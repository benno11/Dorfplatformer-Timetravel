#!/usr/bin/env python3
"""Publish SideStore sources from the game updater manifests."""
import argparse
import datetime as dt
import hashlib
import importlib.util
import json
import re
from pathlib import Path
import subprocess
import tempfile
from urllib.request import Request, urlopen

REPO = 'benno11/Dorfplatformer-Timetravel'
STABLE_MANIFEST_URL = 'https://benno111.github.io/Dorfplatformer-API/update-manifest.json'
CHANNELS = ('stable', 'prerelease', 'nightly')
ANCHOR = dt.datetime(2026, 11, 10, tzinfo=dt.timezone.utc)

def gh(*args):
    return subprocess.check_output(['gh', *args], text=True)

def api(path):
    return json.loads(gh('api', f'repos/{REPO}/{path}'))

def boundary(now):
    return ANCHOR + dt.timedelta(weeks=max(0, (now - ANCHOR).days // 7))

def select_runs(runs, jobs, cutoff, package_available=None):
    successful = []
    for run in sorted(runs, key=lambda r: r['run_number'], reverse=True):
        if (run['event'] not in ('push', 'workflow_dispatch') or
            run['head_repository']['full_name'].lower() != REPO.lower() or run['run_number'] < 417):
            continue
        device = [j for j in jobs(run) if j['name'] == 'iOS Package (iphoneos)' and j['conclusion'] == 'success']
        if device and (package_available is None or package_available(run)):
            successful.append({**run, 'ios_completed_at': device[-1]['completed_at']})
    if not successful:
        raise ValueError('No successful supported iOS device build is available')
    eligible = [r for r in successful if dt.datetime.fromisoformat(r['ios_completed_at'].replace('Z', '+00:00')) <= cutoff]
    # Bootstrap the first supported week without selecting a pre-codec IPA.
    return successful[0], max(eligible, key=lambda r: r['run_number']) if eligible else successful[-1]

def release_info(tag):
    result = subprocess.run(['gh', 'release', 'view', tag, '--repo', REPO, '--json', 'isDraft,assets,targetCommitish'], capture_output=True, text=True)
    if result.returncode:
        if 'release not found' in result.stderr.lower() or 'not found' in result.stderr.lower():
            return None
        raise RuntimeError(result.stderr)
    return json.loads(result.stdout)

def release_has_ipa(run):
    tag = run.get('source_release', f"draft-main-{run['run_number']}")
    info = release_info(tag)
    if not info:
        return False
    target = info.get('targetCommitish', '')
    # An explicit commit target must agree with the successful workflow.
    if len(target) == 40 and all(c in '0123456789abcdef' for c in target.lower()):
        if target.lower() != run['head_sha'].lower():
            return False
    names = {a['name'] for a in info['assets']}
    return {'platformer-ios-device.ipa', 'platformer-ios-device-manifest.json'} <= names


def manual_selection(manifest, runs, cutoff):
    if manifest.get('pin_mode') != 'manual' or manifest.get('snapshot_date') != str(cutoff.date()):
        return None
    build = int(manifest['version_id'])
    source = manifest.get('source_release', '')
    match = re.fullmatch(r'draft-main-(\d+)', source)
    if not match:
        raise ValueError('Invalid manual iOS prerelease source')
    # The release tag can contain a workflow number, while version_id is
    # the overridden bundle build ID. Match by source tag and commit.
    run = next((r for r in runs if r['run_number'] == int(match[1]) and r['head_sha'] == manifest['commit']), None)
    if run is None:
        matches = [r for r in runs if r['head_sha'] == manifest['commit']]
        if not matches:
            raise ValueError('Manual iOS prerelease workflow run was not found')
        run = max(matches, key=lambda r: r['run_number'])
    if run['run_number'] == build and source == f'draft-main-{build}':
        return run
    return {**run, 'build_id': build, 'source_release': source}

def read_manual_selection(runs, cutoff):
    tag = 'prerelease-ios-arm64-full'
    info = release_info(tag)
    if not info or not any(a['name'] == 'update-manifest.json' for a in info['assets']):
        return None
    with tempfile.TemporaryDirectory() as directory:
        gh('release', 'download', tag, '--repo', REPO, '--pattern', 'update-manifest.json', '--dir', directory)
        return manual_selection(json.loads((Path(directory) / 'update-manifest.json').read_text()), runs, cutoff)

def publish_ipa(run, module, output, channel):
    build = run.get('build_id', run['run_number'])
    source_tag = run.get('source_release', f'draft-main-{build}')
    tag = f'sidestore-build-{build}'
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        gh('release', 'download', source_tag, '--repo', REPO,
           '--pattern', 'platformer-ios-device.ipa', '--pattern', 'platformer-ios-device-manifest.json', '--dir', directory)
        ipa = root / 'platformer-ios-device.ipa'
        source = module.generate(ipa, f'https://github.com/{REPO}/releases/download/{tag}/platformer.ipa',
                                 run.get('ios_completed_at', run['updated_at']), output, channel)
        version = source['apps'][0]['versions'][0]
        manifest = json.loads((root / 'platformer-ios-device-manifest.json').read_text())
        if manifest['ipa']['sha256'] != version['sha256'] or manifest['ipa']['size_bytes'] != version['size']:
            raise ValueError('IPA does not match its build manifest')
        if version['buildVersion'] != str(build):
            raise ValueError('IPA build does not match the selected workflow run')
        existing = release_info(tag)
        if existing is None:
            gh('release', 'create', tag, '--repo', REPO, '--target', run['head_sha'], '--prerelease', '--draft',
               '--title', f'iOS SideStore build {build}', '--notes', 'Verified iOS device IPA. Re-sign with SideStore to install.')
            existing = {'isDraft': True, 'assets': []}
        asset = root / 'platformer.ipa'; ipa.rename(asset)
        if not any(a['name'] == 'platformer.ipa' for a in existing['assets']):
            gh('release', 'upload', tag, str(asset), '--repo', REPO)
        else:
            downloaded = root / 'existing'; downloaded.mkdir()
            gh('release', 'download', tag, '--repo', REPO, '--pattern', 'platformer.ipa', '--dir', str(downloaded))
            if hashlib.sha256((downloaded / 'platformer.ipa').read_bytes()).hexdigest() != version['sha256']:
                raise ValueError('Existing immutable SideStore IPA differs from the source IPA')
        if existing['isDraft']:
            gh('release', 'edit', tag, '--repo', REPO, '--draft=false')
        print(f'{channel}: verified iOS build {build}')

def updater_package(manifest):
    """Resolve the exact immutable iOS package chosen by the game updater."""
    if manifest.get('target') != 'ios-arm64' or manifest.get('edition') != 'full':
        raise ValueError('Updater manifest is not for the full iOS device build')
    try:
        url = manifest['installer_urls']['ios']['arm64']
    except (KeyError, TypeError) as error:
        raise ValueError('Updater manifest has no iOS device package') from error
    pattern = (r'https://github\.com/' + re.escape(REPO)
               + r'/releases/download/(draft-main-\d+|build-\d+-\d+-ios-arm64-full)/platformer-ios-device\.ipa')
    match = re.fullmatch(pattern, url, re.IGNORECASE) if isinstance(url, str) else None
    if not match:
        raise ValueError('Updater package must be a build-specific public device IPA')
    return match[1], url


def verify_updater_asset(ipa, release, manifest, commit):
    _, url = updater_package(manifest)
    if release.get('draft') or commit != manifest.get('commit'):
        raise ValueError('Updater package release is private or points to a different commit')
    asset = next((a for a in release['assets'] if a['name'] == ipa.name), None)
    if not asset or asset.get('browser_download_url', '').lower() != url.lower():
        raise ValueError('Updater package is missing from its release')
    digest = 'sha256:' + hashlib.sha256(ipa.read_bytes()).hexdigest()
    if asset.get('digest') != digest or asset.get('size') != ipa.stat().st_size:
        raise ValueError('Updater IPA does not match the published GitHub asset digest or size')


def check_updater_build(manifest, tag, actual, channel):
    """Recognize legacy tag-number manifests after the selected IPA is verified."""
    expected = str(manifest['version_id'])
    if actual == expected:
        return False
    legacy = re.fullmatch(r'build-(\d+)-\d+-ios-arm64-full', tag)
    if channel == 'nightly' and legacy and legacy[1] == expected:
        return True
    # Old manual promotions set version_id from draft-main-N, even when
    # the selected IPA had a build-ID override. Only tolerate that precise
    # legacy schema; other unexpected mismatches still fail.
    legacy = re.fullmatch(r'draft-main-(\d+)', tag)
    if (channel in ('stable', 'prerelease') and legacy and legacy[1] == expected
            and manifest.get('pin_mode') == 'manual' and manifest.get('source_release') == tag):
        return True
    raise ValueError(f'Updater build {expected} does not match IPA build {actual}')


def read_stable_manifest():
    # The game resolves stable using this deployed API document, not a stale
    # floating platform tag left behind by a previous stable promotion.
    request = Request(STABLE_MANIFEST_URL, headers={'User-Agent': 'Dorfplatformer-SideStore'})
    with urlopen(request, timeout=30) as response:
        return json.load(response)


def read_platform_manifest(channel):
    tag = f'{channel}-ios-arm64-full'
    with tempfile.TemporaryDirectory() as directory:
        gh('release', 'download', tag, '--repo', REPO, '--pattern', 'update-manifest.json', '--dir', directory)
        return json.loads((Path(directory) / 'update-manifest.json').read_text())


def read_updater_manifest(channel):
    if channel not in CHANNELS:
        raise ValueError('Unknown updater channel')
    if channel == 'stable':
        stable = read_stable_manifest()
        if stable.get('channel', 'stable') != 'stable':
            raise ValueError('Stable API returned a different channel')
        # A successfully read stable document without an iOS package is an
        # unavailable platform, not permission to use a prerelease or nightly.
        ios_url = stable.get('installer_urls', {}).get('ios', {}).get('arm64')
        if not ios_url:
            return None
    manifest = read_platform_manifest(channel)
    if manifest.get('channel', channel) != channel:
        raise ValueError(f'Unexpected updater channel for {channel}')
    _, url = updater_package(manifest)
    if channel == 'stable' and (url != ios_url or str(manifest['version_id']) != str(stable['version_id'])):
        raise ValueError('Stable API and iOS platform manifest disagree; retry after promotion')
    return manifest


def publish_updater(module, output, channel):
    manifest = read_updater_manifest(channel)
    if manifest is None:
        module.generate_unavailable(output, channel)
        print(f'{channel}: no iOS package in updater manifest')
        return
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        source_tag, url = updater_package(manifest)
        release = api(f'releases/tags/{source_tag}')
        commit = api(f'commits/{source_tag}')['sha']
        gh('release', 'download', source_tag, '--repo', REPO, '--pattern', 'platformer-ios-device.ipa', '--dir', directory)
        ipa = root / 'platformer-ios-device.ipa'
        verify_updater_asset(ipa, release, manifest, commit)
        # Reuse the updater's public build-specific URL: do not mirror an IPA
        # under a build number that could have been reused by another run.
        source = module.generate(ipa, url, manifest['built_at'], output, channel)
        version = source['apps'][0]['versions'][0]
        if check_updater_build(manifest, source_tag, version['buildVersion'], channel):
            print(f"::warning::{channel} updater reports release/workflow number {manifest['version_id']}; "
                  f"the exact published IPA contains build {version['buildVersion']}. Using its real bundle version.")
        print(f"{channel}: verified updater IPA build {version['buildVersion']} from {source_tag}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', required=True)
    parser.add_argument('--selection-mode', choices=['updater', 'automatic'], default='updater',
                        help='Follow updater manifests or use legacy workflow-based selection')
    args = parser.parse_args()
    if args.selection_mode == 'updater':
        spec = importlib.util.spec_from_file_location('sidestore', Path(__file__).with_name('sidestore-source.py'))
        module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
        output = Path(args.output)
        for channel in CHANNELS:
            publish_updater(module, output / channel, channel)
        module.landing(output, CHANNELS)
        return
    cutoff = boundary(dt.datetime.now(dt.timezone.utc))
    # Paginate so weeks with many builds cannot hide the weekly candidate.
    pages = json.loads(gh('api', '--paginate', '--slurp', f'repos/{REPO}/actions/workflows/android-build.yml/runs?branch=main&per_page=100'))
    runs = [run for page in pages for run in page['workflow_runs'] if run['run_number'] >= 417]
    jobs = lambda r: api(f"actions/runs/{r['id']}/jobs?per_page=100")['jobs']
    manual = read_manual_selection(runs, cutoff)
    if manual is not None:
        # A manually pinned release can be renamed and use an overridden build ID.
        # Preserve its real workflow identity while selecting the actual IPA.
        verified, _ = select_runs([manual], jobs, cutoff, package_available=release_has_ipa)
        runs = [verified if r['id'] == verified['id'] else r for r in runs]
    nightly, candidate = select_runs(runs, jobs, cutoff, package_available=release_has_ipa)
    spec = importlib.util.spec_from_file_location('sidestore', Path(__file__).with_name('sidestore-source.py'))
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
    output = Path(args.output)
    publish_updater(module, output / 'stable', 'stable')
    publish_ipa(nightly, module, output / 'nightly', 'nightly')
    if manual is not None:
        publish_ipa(verified, module, output / 'prerelease', 'prerelease')
        module.landing(output, CHANNELS)
        return
    # Persist the weekly choice publicly. Later successful builds cannot move it.
    tag = f'sidestore-prerelease-{cutoff.date()}'
    info = release_info(tag)
    with tempfile.TemporaryDirectory() as directory:
        pin = Path(directory) / 'selection.json'
        if info and any(a['name'] == pin.name for a in info['assets']):
            gh('release', 'download', tag, '--repo', REPO, '--pattern', pin.name, '--dir', directory)
            candidate = json.loads(pin.read_text())
        elif info is None:
            gh('release', 'create', tag, '--repo', REPO, '--target', candidate['head_sha'], '--prerelease', '--draft',
               '--title', f'SideStore prerelease {cutoff.date()}', '--notes', 'Immutable weekly iOS prerelease selection.')
        publish_ipa(candidate, module, output / 'prerelease', 'prerelease')
        if not pin.exists():
            pin.write_text(json.dumps(candidate) + '\n')
            gh('release', 'upload', tag, str(pin), '--repo', REPO)
        if info is None or info['isDraft']:
            gh('release', 'edit', tag, '--repo', REPO, '--draft=false')
    module.landing(output, CHANNELS)

if __name__ == '__main__':
    main()
