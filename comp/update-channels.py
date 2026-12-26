#!/usr/bin/env python3
"""Publish successful platform packages and promote immutable weekly snapshots."""
import argparse
import datetime as dt
import json
import os
import re
from pathlib import Path
import subprocess
import tempfile

REPO = 'benno11/Dorfplatformer-Timetravel'
UTC = dt.timezone.utc
ANCHOR = dt.datetime(2026, 11, 10, tzinfo=UTC)
TARGETS = ['windows-x64', 'windows-x86', 'linux-x64', 'android-universal', 'ios-arm64']


def gh(*args):
    return subprocess.check_output(['gh', *args], text=True)


def boundary(now):
    if now < ANCHOR:
        return None
    return ANCHOR + dt.timedelta(weeks=(now - ANCHOR).days // 7)


def release(tag, commit):
    try:
        return json.loads(gh('api', f'repos/{REPO}/releases/tags/{tag}'))
    except subprocess.CalledProcessError:
        gh('release', 'create', tag, '--repo', REPO, '--target', commit,
           '--prerelease', '--title', tag, '--notes', 'Automated update channel build.', '--latest=false')
        return json.loads(gh('api', f'repos/{REPO}/releases/tags/{tag}'))


def upload_manifest(tag, manifest):
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / 'update-manifest.json'
        path.write_text(json.dumps(manifest, indent=2) + '\n')
        gh('release', 'upload', tag, str(path), '--repo', REPO, '--clobber')


def read_manifest(tag):
    data = json.loads(gh('api', f'repos/{REPO}/releases/tags/{tag}'))
    asset = next(a for a in data['assets'] if a['name'] == 'update-manifest.json')
    return json.loads(gh('api', asset['url'], '-H', 'Accept: application/octet-stream'))


def package_map(target, edition, packages):
    """Validate all downloads before changing any release or channel."""
    if isinstance(packages, Path):
        packages = [packages]
    if not packages or any(not package.is_file() for package in packages):
        raise ValueError('Provide existing package files.')
    os_name, arch = target.split('-')
    if os_name != 'android':
        if len(packages) != 1:
            raise ValueError('Desktop and iOS targets require exactly one package.')
        return {arch: packages[0]}
    prefix = 'platformer-android-lite-' if edition == 'lite' else ''
    pattern = re.compile(re.escape(prefix) + r'app-(arm64-v8a|armeabi-v7a|x86_64|x86)-release\.apk')
    architectures = {'arm64-v8a': 'arm64', 'armeabi-v7a': 'arm', 'x86_64': 'x64', 'x86': 'x86'}
    result = {}
    for package in packages:
        if package.name.endswith('-debug.apk'):
            continue
        match = pattern.fullmatch(package.name)
        if not match:
            raise ValueError(f'Unexpected {edition} Android release package: {package.name}')
        arch = architectures[match[1]]
        if arch in result:
            raise ValueError(f'Duplicate Android architecture: {arch}')
        result[arch] = package
    if set(result) != set(architectures.values()):
        raise ValueError('Android publication requires release APKs for arm64, arm, x64 and x86.')
    return result


def workflow_order(manifest, tag=""):
    """Build IDs are release labels, not chronological workflow counters.

    Recover ordering from immutable asset tags for legacy manifests that lack
    workflow metadata. Never use a manually overridden version_id to rank
    modern builds.
    """
    if not tag:
        for architectures in manifest.get("installer_urls", {}).values():
            if isinstance(architectures, dict):
                for url in architectures.values():
                    match = re.search(r"/releases/download/(build-\d+-\d+-[^/]+)/", str(url))
                    if match:
                        tag = match[1]
                        break
    match = re.match(r"^build-(\d+)-(\d+)-", tag)
    run = int(manifest.get("workflow_run_number", match[1] if match else manifest.get("version_id", -1)))
    attempt = int(manifest.get("workflow_run_attempt", match[2] if match else 1))
    return run, attempt


def read_build_config():
    return json.loads(Path('assets/config.json').read_text())


def publish(target, edition, packages, package_dir=None):
    downloads = package_map(target, edition, packages)
    run = os.environ['GITHUB_RUN_NUMBER']
    commit = os.environ['GITHUB_SHA']
    key = f'{target}-{edition}'
    tag = f"build-{run}-{os.environ.get('GITHUB_RUN_ATTEMPT', '1')}-{key}"
    release(tag, commit)
    gh('release', 'upload', tag, *(str(package) for package in downloads.values()),
       '--repo', REPO, '--clobber')
    os_name, arch = target.split('-')
    config = read_build_config()
    build_id = int(config['version_id'])
    manifest = {'version': config['version'], 'version_id': build_id, 'workflow_run_number': int(run),
                'workflow_run_attempt': int(os.environ.get('GITHUB_RUN_ATTEMPT', '1')),
                'source_branch': os.environ.get('GITHUB_REF_NAME', ''),
                'sandbox_version': Path('src/SandboxVersion.h').read_text().split('version[] = "')[1].split('"')[0], 'commit': commit,
                'built_at': dt.datetime.now(UTC).isoformat(), 'target': target, 'edition': edition,
                'installer_urls': {os_name: {architecture: f'https://github.com/{REPO}/releases/download/{tag}/{package.name}'
                                           for architecture, package in downloads.items()}},
                'notes': f'{key}, build {build_id}'}
    if package_dir and (package_dir / 'df-package-index.json').is_file():
        from df_packages import validate
        index_path = package_dir / 'df-package-index.json'
        index = json.loads(index_path.read_text())
        validate(index, target, edition, build_id)
        assets = [package_dir / package['name'] for package in index['packages']]
        if any(not p.is_file() for p in assets):
            raise ValueError('Missing content-addressed package.')
        gh('release', 'upload', tag, *(str(p) for p in assets), str(index_path),
           '--repo', REPO, '--clobber')
        manifest['package_index'] = f'https://github.com/{REPO}/releases/download/{tag}/df-package-index.json'
        manifest['package_format'] = 1
    upload_manifest(tag, manifest)
    channel = f'nightly-{key}'
    release(channel, commit)
    try:
        previous = read_manifest(channel)
    except (subprocess.CalledProcessError, StopIteration):
        previous = {}
    if workflow_order(previous) <= workflow_order(manifest):
        upload_manifest(channel, manifest)
    else:
        print(f'Keeping newer workflow pin for {channel}: {workflow_order(previous)}')


def promote(now):
    plan_path = Path(__file__).with_name("prerelease-plan.json")
    if plan_path.exists():
        plan = json.loads(plan_path.read_text())
        due = dt.datetime.fromisoformat(plan["publish_at"])
        if boundary(now) == boundary(due):
            print("Reserved for scheduled release."); return
    cutoff = boundary(now)
    if cutoff is None:
        return
    pages = json.loads(gh('api', '--paginate', '--slurp', f'repos/{REPO}/releases?per_page=100'))
    releases = [r for page in pages for r in page if not r['draft']]
    for target in TARGETS:
        for edition in ('full', 'lite'):
            if target == 'ios-arm64' and edition == 'lite':
                continue
            key = f'{target}-{edition}'
            snapshot = f'prerelease-{cutoff.date()}-{key}'
            existing = next((r for r in releases if r['tag_name'] == snapshot and
                             any(a['name'] == 'update-manifest.json' for a in r['assets'])), None)
            if existing:
                manifest = read_manifest(snapshot)
            else:
                candidates = [r for r in releases if r['tag_name'].startswith('build-') and
                              r['tag_name'].endswith('-' + key)]
                manifests = [(r['tag_name'], read_manifest(r['tag_name'])) for r in candidates
                             if any(a['name'] == 'update-manifest.json' for a in r['assets'])]
                # Development-branch packages advance nightly only. Older
                # manifests have no source_branch and were published exclusively
                # from main/nightly under the previous workflow policy.
                manifests = [(tag, m) for tag, m in manifests
                             if m.get('source_branch', 'main') in ('main', 'nightly')
                             and dt.datetime.fromisoformat(m['built_at']) <= cutoff]
                if not manifests:
                    print(f'No successful build at {cutoff.isoformat()} for {key}; keeping previous pin.')
                    continue
                tag, manifest = max(manifests, key=lambda item: workflow_order(item[1], item[0]))
                manifest = {**manifest, 'snapshot_date': str(cutoff.date())}
                release(snapshot, manifest['commit'])
                upload_manifest(snapshot, manifest)
            channel = f'prerelease-{key}'
            release(channel, manifest['commit'])
            upload_manifest(channel, manifest)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices=['publish', 'promote'])
    parser.add_argument('--target', choices=TARGETS)
    parser.add_argument('--edition', choices=['full', 'lite'], default='full')
    parser.add_argument('--package', type=Path, nargs='+')
    parser.add_argument('--package-dir', type=Path)
    args = parser.parse_args()
    if args.mode == 'publish':
        if not args.target or not args.package:
            parser.error('publish needs --target and existing --package files')
        try:
            publish(args.target, args.edition, args.package, args.package_dir)
        except ValueError as error:
            parser.error(str(error))
    else:
        promote(dt.datetime.now(UTC))
