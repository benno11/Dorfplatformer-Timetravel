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

# The operator published draft-main-572 as stable 3.0.0 instead of the
# scheduled draft-main-569. Its real bundle build is 500. The legacy stable
# API document identifies 572 but omits iOS. Only bridge this exact release;
# subsequent stable releases must continue to use their normal updater pins.
STABLE_300_RELEASE = 'draft-main-572'
STABLE_300_COMMIT = 'dd0f292cfbf137ac4f56787b5c9a3c407def3622'
STABLE_300_VERSION = '3.0.0'
STABLE_300_BUILD = 500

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
    # The source and mirror are identified by workflow run, not the
    # (possibly explicitly overridden or repeated) game build ID.
    source_tag = run.get('source_release', f"draft-main-{run['run_number']}")
    tag = f"sidestore-build-{run['run_number']}"
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        gh('release', 'download', source_tag, '--repo', REPO,
           '--pattern', 'platformer-ios-device.ipa', '--pattern', 'platformer-ios-device-manifest.json', '--dir', directory)
        ipa = root / 'platformer-ios-device.ipa'
        # Build the feed in staging; no public output is written until the
        # exact IPA and mirror have been verified.
        staging = root / 'source'
        source = module.generate(ipa, f'https://github.com/{REPO}/releases/download/{tag}/platformer.ipa',
                                 run.get('ios_completed_at') or run['updated_at'], staging, channel)
        version = source['apps'][0]['versions'][0]
        manifest = json.loads((root / 'platformer-ios-device-manifest.json').read_text())
        if manifest['ipa']['sha256'] != version['sha256'] or manifest['ipa']['size_bytes'] != version['size']:
            raise ValueError('IPA does not match its build manifest')
        build = version['buildVersion']
        expected = run.get('build_id')
        if expected is not None and build != str(expected):
            # A legacy manual pin might contain the release tag number rather
            # than the actual version; only tolerate that known schema.
            if source_tag != f'draft-main-{expected}':
                raise ValueError('IPA build does not match the selected manual build ID')
            print(f'::warning::Manual pin {expected} contains actual IPA build {build}')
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
        import shutil
        shutil.copytree(staging, output, dirs_exist_ok=True)
        print(f'{channel}: verified iOS build {build} (workflow run {run["run_number"]})')

def updater_package(manifest):
    """Resolve the exact immutable iOS package chosen by the game updater."""
    if manifest.get('target') != 'ios-arm64' or manifest.get('edition') != 'full':
        raise ValueError('Updater manifest is not for the full iOS device build')
    try:
        url = manifest['installer_urls']['ios']['arm64']
    except (KeyError, TypeError) as error:
        raise ValueError('Updater manifest has no iOS device package') from error
    pattern = (r'https://github\.com/' + re.escape(REPO)
               + r'/releases/download/(draft-main-\d+|draft-release-stable-\d+\.\d+\.\d+-\d+|build-\d+-\d+-ios-arm64-full)/platformer-ios-device\.ipa')
    match = re.fullmatch(pattern, url, re.IGNORECASE) if isinstance(url, str) else None
    if not match:
        raise ValueError('Updater package must be a build-specific public device IPA')
    tag = match[1]
    stable_branch = re.fullmatch(r'draft-release-stable-(\d+\.\d+\.\d+)-\d+', tag, re.IGNORECASE)
    if stable_branch and (manifest.get('channel') != 'stable' or
                          manifest.get('version') != stable_branch[1] or
                          manifest.get('source_release') != tag):
        raise ValueError('Stable release branch metadata does not match the selected IPA')
    return tag, url


def verify_updater_asset(ipa, release, manifest, commit):
    tag, url = updater_package(manifest)
    if release.get('draft') or commit != manifest.get('commit'):
        raise ValueError('Updater package release is private or points to a different commit')
    if (manifest.get('require_stable_release') or tag.lower().startswith('draft-release-stable-')) and (
            release.get('draft') is not False or release.get('prerelease') is not False
            or not release.get('published_at')):
        raise ValueError('Selected stable release is not publicly published as stable')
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


def read_stable_rollout_plan():
    path = Path(__file__).with_name('stable-release-plan.json')
    return json.loads(path.read_text()) if path.is_file() else None


def stable_rollout_ready(plan, now, stable=None):
    """Keep the stable subscription empty until the planned release is live."""
    if plan is None:
        return True
    due = dt.datetime.fromisoformat(plan['publish_at'].replace('Z', '+00:00'))
    if now < due:
        return False
    if stable is None:
        return True
    planned_build = int(plan['version_id'])
    actual = int(stable.get('version_id', 0))
    if actual < planned_build:
        return False
    if actual == planned_build:
        expected = f"https://github.com/{REPO}/releases/tag/{plan['source_release']}"
        metadata = stable.get('channels', {}).get('stable', {})
        return (int(metadata.get('version_id', 0)) == planned_build and
                metadata.get('source_release_url', '').lower() == expected.lower())
    # Future stable versions are selected normally from the deployed API.
    return True


def selected_stable_300(stable):
    # The public stable API must still select the exact operator-approved
    # release. Never infer a different release from the latest workflow.
    base = f'https://github.com/{REPO}/releases'
    installer = f'{base}/download/{STABLE_300_RELEASE}/platformer-x64-windows-installer.exe'
    ipa_url = f'{base}/download/{STABLE_300_RELEASE}/platformer-ios-device.ipa'
    metadata = stable.get('channels', {}).get('stable', {})
    if (stable.get('channel') != 'stable' or stable.get('version') != STABLE_300_VERSION
            or str(stable.get('version_id')) not in (str(STABLE_300_BUILD), '572')
            or str(stable.get('installer_url', '')).lower() != installer.lower()
            or metadata.get('source_release_url', f'{base}/tag/{STABLE_300_RELEASE}').lower()
                != f'{base}/tag/{STABLE_300_RELEASE}'.lower()):
        return None
    ios = stable.get('installer_urls', {}).get('ios', {}).get('arm64')
    if ios and ios.lower() != ipa_url.lower():
        raise ValueError('Stable API points to a different iOS package')
    # publish_updater verifies the release commit, public stable status,
    # asset SHA-256, size and the IPA bundle's exact version/build.
    return dict(channel='stable', target='ios-arm64', edition='full',
                source_release=STABLE_300_RELEASE, commit=STABLE_300_COMMIT,
                version=STABLE_300_VERSION, version_id=STABLE_300_BUILD,
                built_at='2026-12-21T06:07:21Z', require_stable_release=True,
                installer_urls={'ios': {'arm64': ipa_url}})


def read_updater_manifest(channel):
    if channel not in CHANNELS:
        raise ValueError('Unknown updater channel')
    plan = None
    if channel == 'stable':
        plan = read_stable_rollout_plan()
        now = dt.datetime.now(dt.timezone.utc)
        if not stable_rollout_ready(plan, now):
            return None
        stable = read_stable_manifest()
        selected = selected_stable_300(stable)
        if selected is not None:
            return selected
        if not stable_rollout_ready(plan, now, stable):
            return None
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
        # The API document and platform pins can become visible at different
        # times. During this rollout, keep the feed empty and retry instead of
        # advertising a mismatched release or blocking nightly publication.
        if plan is not None and int(stable['version_id']) == int(plan['version_id']):
            print('::warning::Stable publication is still propagating; keeping the stable source empty.')
            return None
        raise ValueError('Stable API and iOS platform manifest disagree; retry after promotion')
    if channel == 'stable' and plan is not None and int(stable['version_id']) == int(plan['version_id']):
        if (manifest.get('commit') != plan['commit'] or
                manifest.get('source_release') != plan['source_release']):
            print('::warning::Stable release does not match the rollout plan; keeping the stable source empty.')
            return None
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
        if (manifest.get('require_stable_release') or source_tag.lower().startswith('draft-release-stable-')) and version['version'] != manifest['version']:
            raise ValueError('Selected stable IPA contains a different app version')
        if check_updater_build(manifest, source_tag, version['buildVersion'], channel):
            print(f"::warning::{channel} updater reports release/workflow number {manifest['version_id']}; "
                  f"the exact published IPA contains build {version['buildVersion']}. Using its real bundle version.")
        print(f"{channel}: verified updater IPA build {version['buildVersion']} from {source_tag}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', required=True)
    parser.add_argument('--selection-mode', choices=['updater', 'automatic'], default='updater',
                        help='Follow updater manifests or use legacy workflow-based prerelease selection')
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
    _, candidate = select_runs(runs, jobs, cutoff, package_available=release_has_ipa)
    spec = importlib.util.spec_from_file_location('sidestore', Path(__file__).with_name('sidestore-source.py'))
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
    output = Path(args.output)
    publish_updater(module, output / 'stable', 'stable')
    # Nightly always follows the latest successful per-platform updater pin,
    # including development-branch packages (even in legacy prerelease mode).
    publish_updater(module, output / 'nightly', 'nightly')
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
