#!/usr/bin/env python3
"""Publish a verified, independent launcher update feed after both architectures succeed."""
import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

REPO = "benno11/Dorfplatformer-Timetravel"
TAG = "launcher-updates"
MANIFEST = "launcher-update.json"
ARCHES = ("x86", "x64")
ASSET = re.compile(r"df-launcher-panel-x(?:86|64)-(\d{12})-setup\.exe")

def valid_id(value):
    if not isinstance(value, str) or not re.fullmatch(r"[0-9]{12}", value):
        return False
    try:
        datetime.datetime.strptime(value, "%Y%m%d%H%M")
        return True
    except ValueError:
        return False

def stage(build_id, source, output):
    if not valid_id(build_id):
        raise ValueError("Invalid launcher build ID")
    packages = {}
    files = []
    for arch in ARCHES:
        original = source / f"df-launcher-panel-{arch}-setup.exe"
        name = f"df-launcher-panel-{arch}-{build_id}-setup.exe"
        dest = output / name
        shutil.copyfile(original, dest)
        size = dest.stat().st_size
        if not size:
            raise ValueError(f"{name} is empty")
        with dest.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        packages[arch] = {"asset": name, "size": size, "sha256": digest}
        files.append(dest)
    manifest = output / MANIFEST
    manifest.write_text(json.dumps({"schema_version": 1, "build_id": build_id, "packages": packages}, indent=2) + "\n")
    return manifest, files

def gh(*args, check=True):
    result = subprocess.run(["gh", "release", *args, "--repo", REPO], text=True, capture_output=True)
    if check and result.returncode:
        raise RuntimeError(result.stderr.strip() or f"gh release {args[0]} failed")
    return result

def publish(build_id, source):
    if not valid_id(build_id):
        raise ValueError("Invalid launcher build ID")
    with tempfile.TemporaryDirectory() as tmp:
        output = Path(tmp)
        manifest, files = stage(build_id, source, output)
        view = gh("view", TAG, "--json", "assets", check=False)
        if view.returncode:
            if not any(marker in view.stderr.lower() for marker in ("release not found", "http 404")):
                raise RuntimeError(view.stderr)
            gh("create", TAG, "--target", os.environ["GITHUB_SHA"], "--prerelease", "--latest=false",
               "--title", "Dorfplatformer Timetravel Launcher updates",
               "--notes", "Independent automatic launcher updates. Does not change the game update channels.")
            assets = []
        else:
            assets = json.loads(view.stdout)["assets"]
        old_id = None
        if any(a["name"] == MANIFEST for a in assets):
            previous = output / "previous"
            previous.mkdir()
            gh("download", TAG, "--pattern", MANIFEST, "--dir", str(previous))
            old_id = json.loads((previous / MANIFEST).read_text())["build_id"]
            if not valid_id(old_id):
                raise ValueError("Invalid current launcher feed")
            if build_id <= old_id:
                print(f"Skipping {build_id}: feed already points to {old_id}")
                return
        # Build-qualified assets never overwrite the installation a client is
        # currently downloading. Publish the pointer only after both uploads.
        gh("upload", TAG, *map(str, files), "--clobber")
        gh("upload", TAG, str(manifest), "--clobber")
        print(f"Published launcher build {build_id}")
        # Keep the previous build for clients which already read its manifest.
        for asset in assets:
            name = asset["name"]
            match = ASSET.fullmatch(name)
            if match and match.group(1) not in (build_id, old_id):
                result = gh("delete-asset", TAG, name, "--yes", check=False)
                if result.returncode:
                    print(f"Could not remove obsolete launcher asset: {name}", file=sys.stderr)

if __name__ == "__main__":
    publish(sys.argv[1], Path(sys.argv[2]))
