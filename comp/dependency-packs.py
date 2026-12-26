#!/usr/bin/env python3
"""Build and restore portable, content-checked native dependency packs."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import posixpath
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen
import zipfile

ROOT = Path(__file__).resolve().parents[1]
PACK_DIR = ".ci/dependency-packs"
ARCHIVE = "dependency-pack.zip"
MANIFEST = "dependency-pack.json"
MAX_ARCHIVE = 2_000_000_000  # GitHub release asset limit is 2 GiB.
MAX_EXTRACTED = 8_000_000_000
MAX_FILES = 100_000


def load_lock(root=ROOT):
    return json.loads((root / "comp/dependency-pack-lock.json").read_text())


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def command(*args, cwd=ROOT):
    return subprocess.check_output(args, cwd=cwd, text=True).strip()


def toolchain(target, recipe):
    if recipe["toolchain"] == "msvc":
        # Set by msvc-dev-cmd before resolving the pack on both runners.
        version = os.environ.get("VCToolsVersion")
        sdk = os.environ.get("WindowsSDKVersion", "").rstrip("\\/")
        if not version or not sdk:
            raise ValueError("Initialize the MSVC developer environment before resolving dependencies")
        return f"msvc-{version.strip()}-sdk-{sdk}"
    if target == "ios-arm64":
        return command("xcodebuild", "-version") + "\nSDK " + command("xcrun", "--sdk", "iphoneos", "--show-sdk-version")
    return recipe["toolchain"]


def identity(target, root=ROOT, fingerprint=None):
    lock = load_lock(root)
    recipe = lock["targets"][target]
    fingerprint = fingerprint if fingerprint is not None else toolchain(target, recipe)
    files = set(recipe.get("recipe_files", []))
    for pattern in recipe.get("recipe_globs", []):
        files.update(p.relative_to(root).as_posix() for p in root.glob(pattern) if p.is_file())
    material = {"schema": lock["schema"], "target": target, "recipe": recipe, "toolchain": fingerprint,
                "files": {p: digest(root / p) for p in sorted(files)}}
    if recipe.get("source_tree"):
        # Git tree identity includes all existing precompiled libraries and headers,
        # without hashing gigabytes of unchanged files on each game build.
        material["source_tree"] = command("git", "rev-parse", "HEAD:" + recipe["source_tree"], cwd=root)
    key = hashlib.sha256(json.dumps(material, sort_keys=True, separators=(",", ":")).encode()).hexdigest()
    return {"schema": lock["schema"], "target": target, "key": key,
            "tag": f"pack-v{lock['schema']}-{target}-{key[:24]}", "toolchain": fingerprint,
            "recipe": recipe, "repository": lock["repository"]}


def valid_name(target, name, recipe):
    p = PurePosixPath(name)
    if not name or "\\" in name or ":" in name or p.is_absolute() or any(
            part in ("", ".", "..") for part in name.split("/")):
        return False
    if target == "android-universal":
        parts = p.parts
        return (len(parts) >= 4 and parts[0] == "android-install"
                and parts[1] in recipe["abis"] and parts[2] in recipe["components"])
    if target == "linux-x64" and name == "linux-tools.tar.gz":
        return True
    # vcpkg filesystem binary cache uses ABI-named zip files, not install paths.
    return bool(re.fullmatch(r"cache/[0-9a-f]{2}/[0-9a-f]{64}\.zip", name)
                and p.parts[1] == p.name[:2])


def check_tools(path):
    """Reject path-traversal and special files before root extracts Linux tools."""
    count = total = 0
    with tarfile.open(path, "r:gz") as archive:
        for member in archive:
            count += 1
            total += member.size
            if count > MAX_FILES or total > MAX_EXTRACTED:
                raise ValueError("Linux tool archive is too large")
            name = member.name.rstrip("/")
            normal = posixpath.normpath(name)
            if (name.startswith("/") or normal != name or
                    not (normal == "df-build-tools" or normal.startswith("df-build-tools/"))):
                raise ValueError(f"Invalid Linux tool path: {member.name}")
            if member.issym() or member.islnk():
                link = member.linkname
                dest = posixpath.normpath(posixpath.join(posixpath.dirname(name), link) if member.issym() else link)
                if link.startswith("/") or not (dest == "df-build-tools" or dest.startswith("df-build-tools/")):
                    raise ValueError(f"Unsafe Linux tool link: {member.name}")
            elif not member.isfile() and not member.isdir():
                raise ValueError(f"Unexpected Linux tool entry: {member.name}")


def validate_members(info, archive):
    entries = archive.infolist()
    names = [entry.filename for entry in entries]
    if (not entries or len(entries) > MAX_FILES or len(names) != len(set(names))
            or sum(entry.file_size for entry in entries) > MAX_EXTRACTED):
        raise ValueError("Invalid dependency pack size or duplicate entries")
    for entry in entries:
        mode = entry.external_attr >> 16
        if entry.is_dir() or stat.S_ISLNK(mode) or not valid_name(info["target"], entry.filename, info["recipe"]):
            raise ValueError(f"Unexpected dependency pack member: {entry.filename}")
    if info["target"] == "android-universal":
        for abi in info["recipe"]["abis"]:
            for component in info["recipe"]["components"]:
                prefix = f"android-install/{abi}/{component}/"
                if not any(n.startswith(prefix) and n.endswith((".a", ".so")) for n in names):
                    raise ValueError(f"Missing Android dependency libraries for {abi}/{component}")
    else:
        if not any(n.startswith("cache/") for n in names):
            raise ValueError("No compiled vcpkg packages in dependency pack")
        if info["target"] == "linux-x64" and "linux-tools.tar.gz" not in names:
            raise ValueError("Missing compiled Linux build tool archive")
    return entries


def collect(info, root):
    base = root / PACK_DIR
    if info["target"] == "android-universal":
        source = root / info["recipe"]["source_tree"]
        for abi in info["recipe"]["abis"]:
            for component in info["recipe"]["components"]:
                for path in sorted((source / abi / component).rglob("*")):
                    if path.is_file():
                        # Only follow symlinks resolving inside the selected prefix.
                        if not str(path.resolve()).startswith(str(source.resolve()) + os.sep):
                            raise ValueError(f"Dependency points outside Android prefix: {path}")
                        yield path, "android-install/" + path.relative_to(source).as_posix()
    else:
        for path in sorted((base / "cache").glob("*/*.zip")):
            name = path.relative_to(base).as_posix()
            if valid_name(info["target"], name, info["recipe"]):
                yield path, name
        if info["target"] == "linux-x64":
            tools = base / "linux-tools.tar.gz"
            check_tools(tools)
            yield tools, tools.name


def build_pack(info, output, root=ROOT):
    output.mkdir(parents=True, exist_ok=True)
    pack = output / ARCHIVE
    compression = zipfile.ZIP_DEFLATED if info["target"] == "android-universal" else zipfile.ZIP_STORED
    with zipfile.ZipFile(pack, "w", compression=compression, compresslevel=4, allowZip64=True) as archive:
        for path, name in collect(info, root):
            # zipfile.write follows regular in-prefix symlinks; no link metadata is restored.
            archive.write(path, name)
    with zipfile.ZipFile(pack) as archive:
        validate_members(info, archive)
    if pack.stat().st_size > MAX_ARCHIVE:
        raise ValueError("Dependency pack exceeds the release asset size limit")
    manifest = {k: info[k] for k in ("schema", "target", "tag", "key", "toolchain")}
    manifest.update(archive=ARCHIVE, size=pack.stat().st_size, sha256=digest(pack),
                    game_commit=command("git", "rev-parse", "HEAD", cwd=root))
    (output / MANIFEST).write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Prepared {info['tag']}: {pack.stat().st_size / 1024**2:.1f} MiB")


def verify_manifest(info, manifest):
    for key in ("schema", "target", "tag", "key", "toolchain"):
        if manifest.get(key) != info[key]:
            raise ValueError(f"Dependency pack {key} mismatch")
    if (manifest.get("archive") != ARCHIVE or type(manifest.get("size")) is not int
            or not 0 < manifest["size"] <= MAX_ARCHIVE
            or not re.fullmatch(r"[a-f0-9]{64}", str(manifest.get("sha256", "")))
            or not re.fullmatch(r"[a-f0-9]{40}", str(manifest.get("game_commit", "")))):
        raise ValueError("Invalid dependency pack manifest")


def apply_pack(info, manifest, pack, destination):
    verify_manifest(info, manifest)
    if pack.stat().st_size != manifest["size"] or digest(pack) != manifest["sha256"]:
        raise ValueError("Dependency pack checksum or size mismatch")
    destination.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination) as tmp:
        stage = Path(tmp)
        with zipfile.ZipFile(pack) as archive:
            for entry in validate_members(info, archive):
                path = stage / entry.filename
                path.parent.mkdir(parents=True, exist_ok=True)
                with archive.open(entry) as source, path.open("wb") as out:
                    shutil.copyfileobj(source, out)
        tools = stage / "linux-tools.tar.gz"
        if tools.is_file():
            check_tools(tools)
        if info["target"] == "android-universal":
            # Never overwrite the checked-in fallback or partially restore a prefix.
            prefix = destination / "android-install"
            if prefix.exists():
                shutil.rmtree(prefix)
            os.replace(stage / "android-install", prefix)
        else:
            for path in sorted(stage.rglob("*")):
                if path.is_file():
                    target = destination / path.relative_to(stage)
                    target.parent.mkdir(parents=True, exist_ok=True)
                    target.parent.resolve().relative_to(destination.resolve())
                    os.replace(path, target)
    print(f"Restored verified dependency pack {info['tag']}")


def request(url):
    return urlopen(Request(url, headers={"User-Agent": "Dorfplatformer-dependency-packs"}), timeout=120)


def restore(info, root=ROOT):
    destination = root / PACK_DIR
    (destination / "cache").mkdir(parents=True, exist_ok=True)
    base = f"https://github.com/{info['repository']}/releases/download/{info['tag']}/"
    try:
        with request(base + MANIFEST) as source:
            data = source.read(65537)
        if len(data) > 65536:
            raise ValueError("Dependency manifest too large")
        manifest = json.loads(data)
    except (HTTPError, URLError, TimeoutError) as error:
        # A first build or transient network failure can still compile dependencies.
        print(f"::notice::Dependency pack unavailable ({error}); using normal dependency fallback")
        return False
    verify_manifest(info, manifest)
    with tempfile.TemporaryDirectory(dir=destination) as tmp:
        pack = Path(tmp) / ARCHIVE
        with request(base + ARCHIVE) as source, pack.open("wb") as output:
            remaining = manifest["size"]
            while remaining:
                chunk = source.read(min(1024 * 1024, remaining))
                if not chunk:
                    raise ValueError("Truncated dependency pack")
                output.write(chunk)
                remaining -= len(chunk)
            if source.read(1):
                raise ValueError("Dependency pack is larger than its manifest")
        apply_pack(info, manifest, pack, destination)
    return True


def install(target, root=ROOT, overlay_ports=None):
    recipe = load_lock(root)["targets"][target]
    if recipe["kind"] != "vcpkg":
        raise ValueError("Android dependencies are already compiled")
    vcpkg_root = root / ".ci/vcpkg"
    if command("git", "-c", f"safe.directory={vcpkg_root}", "rev-parse", "HEAD", cwd=vcpkg_root) != recipe["vcpkg"]:
        raise ValueError("vcpkg checkout does not match the dependency lock")
    cache = root / PACK_DIR / "cache"
    cache.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, VCPKG_ROOT=str(vcpkg_root),
               VCPKG_DEFAULT_BINARY_CACHE=str(cache), VCPKG_BINARY_SOURCES="clear;default,readwrite")
    exe = vcpkg_root / ("vcpkg.exe" if os.name == "nt" else "vcpkg")
    args = [str(exe), "install", *recipe["packages"], "--triplet", recipe["triplet"],
            "--vcpkg-root", str(vcpkg_root)]
    if target == "ios-arm64":
        env["PLATFORMER_IOS_DEPLOYMENT_TARGET"] = recipe["deployment_target"]
        args += ["--overlay-triplets", str(root / "cmake/vcpkg-triplets")]
    if target == "linux-x64":
        if not overlay_ports:
            raise ValueError("Linux compatibility overlay required")
        args += ["--clean-after-build", "--overlay-ports", str(overlay_ports)]
    subprocess.run(args, cwd=root, env=env, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["info", "restore", "pack", "install", "verify-tools"])
    parser.add_argument("--target", choices=load_lock()["targets"])
    parser.add_argument("--output", type=Path)
    parser.add_argument("--overlay-ports", type=Path)
    parser.add_argument("--tools", type=Path)
    args = parser.parse_args()
    if args.action == "verify-tools":
        check_tools(args.tools)
        return
    if not args.target:
        parser.error("--target required")
    if args.action == "install":
        install(args.target, overlay_ports=args.overlay_ports)
        return
    info = identity(args.target)
    if args.action == "info":
        print(f"tag={info['tag']}\nkey={info['key']}\nvcpkg_ref={info['recipe'].get('vcpkg', '')}")
    elif args.action == "restore":
        restore(info)
    else:
        build_pack(info, args.output or ROOT / "pack-output")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, subprocess.CalledProcessError, zipfile.BadZipFile) as error:
        print(f"Dependency pack error: {error}", file=sys.stderr)
        sys.exit(1)
