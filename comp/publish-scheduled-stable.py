#!/usr/bin/env python3
"""Publish exactly the scheduled, verified 3.0.0 build; never rebuild it."""
import base64
import datetime as dt
import importlib.util
import json
import re
import subprocess
from pathlib import Path

REPO = "benno11/Dorfplatformer-Timetravel"
TAG = "draft-main-569"
COMMIT = "0b3bbec1725760e623272330580b8f3a69d93b67"
BUILD = 500
START = dt.datetime(2026, 12, 21, 5, tzinfo=dt.timezone.utc)
END = dt.datetime(2026, 12, 22, 0, tzinfo=dt.timezone.utc)


def expected_assets():
    names = {"platformer-ios-device.ipa"}
    for edition in ("full", "lite"):
        suffix = "-lite" if edition == "lite" else ""
        for os_name, arch in (("windows", "x64"), ("windows", "x86"), ("linux", "x64")):
            extension = "-installer.exe" if os_name == "windows" else ".zip"
            names.add(f"platformer-{arch}-{os_name}{suffix}{extension}")
            names.add(f"df-package-index-{os_name}-{arch}-{edition}.json")
        prefix = "platformer-android-lite-" if edition == "lite" else ""
        for abi in ("arm64-v8a", "armeabi-v7a", "x86_64", "x86"):
            names.add(f"{prefix}app-{abi}-release.apk")
    return names


def verify_release(release, actual_commit):
    if release["tag_name"] != TAG or actual_commit != COMMIT:
        raise ValueError("Scheduled release or source commit does not match")
    assets = {asset["name"]: asset for asset in release["assets"]}
    for name in sorted(expected_assets()):
        asset = assets.get(name)
        if not asset or asset["size"] <= 0 or not re.fullmatch(r"sha256:[0-9a-fA-F]{64}", asset.get("digest") or ""):
            raise ValueError(f"Missing or unverified release asset: {name}")
    return assets


def main():
    now = dt.datetime.now(dt.timezone.utc)
    if not START <= now < END:
        raise RuntimeError("Not within the scheduled December 21, 2026 release window")
    spec = importlib.util.spec_from_file_location("pin", Path(__file__).with_name("pin-prerelease.py"))
    pin = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pin)
    gh = pin.gh
    pages = json.loads(gh("api", "--paginate", "--slurp", f"repos/{REPO}/releases?per_page=100"))
    release = next((r for page in pages for r in page if r["tag_name"] == TAG), None)
    if not release:
        raise ValueError(f"Scheduled draft {TAG} is missing")
    # Drafts may not have a Git tag yet. If it already exists, verify it;
    # otherwise verify the release's target before creating the tag.
    try:
        actual = json.loads(gh("api", f"repos/{REPO}/commits/{TAG}"))["sha"]
    except subprocess.CalledProcessError:
        if not release["draft"]:
            raise
        actual = json.loads(gh("api", f"repos/{REPO}/commits/{release['target_commitish']}"))["sha"]
    verify_release(release, actual)
    config = json.loads(base64.b64decode(json.loads(gh("api", f"repos/{REPO}/contents/assets/config.json?ref={COMMIT}"))["content"]))
    if config["version"] != "3.0.0" or pin.resolve_build_id(config, 569, release) != BUILD:
        raise ValueError("Published game is not 3.0.0 build 500")
    if release["draft"] or release["prerelease"]:
        gh("release", "edit", TAG, "--repo", REPO, "--draft=false", "--prerelease=false", "--latest")
    published = json.loads(gh("api", f"repos/{REPO}/releases/tags/{TAG}"))
    if published["draft"] or published["prerelease"]:
        raise RuntimeError("Release did not become stable")
    verify_release(published, json.loads(gh("api", f"repos/{REPO}/commits/{TAG}"))["sha"])
    print(f"Published {TAG} (build {BUILD}, commit {COMMIT}).")


if __name__ == "__main__":
    main()
