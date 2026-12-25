#!/usr/bin/env python3
"""DFPKG v1: deterministic, content-addressed, independently compressed file frames."""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import sys
import tempfile
import urllib.error
import urllib.request
import zipfile
import zlib

REPO = "benno11/Dorfplatformer-Timetravel"
PREFIX = f"https://github.com/{REPO}/releases/download/"
INDEX = "df-package-index.json"
CATEGORIES = ("sfx", "music", "images", "code", "menus", "data")
HASH = re.compile(r"[0-9a-f]{64}")
BUILD = re.compile(r"[0-9]+")
CACHE_NAME = re.compile(r"(?:windows-x64|windows-x86|linux-x64)-(?:full|lite)-(?:sfx|music|images|code|menus|data)-[0-9a-f]{64}\.dfpkg")
LIMIT = 512 * 1024 * 1024


class Unavailable(Exception):
    """No compatible package index: caller may use the complete installer."""


def supported(version):
    match = re.match(r"^(\d+)\.(\d+)\.(\d+)(?:[-+ ].*)?$", str(version))
    return bool(match and tuple(map(int, match.groups())) >= (3, 0, 0))


def digest(data):
    return hashlib.sha256(data).hexdigest()


def file_hash(path):
    with path.open("rb") as stream:
        sha = hashlib.sha256()
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(chunk)
        return sha.hexdigest()


def json_bytes(value):
    return (json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=True) + "\n").encode()


def safe_path(name):
    if not isinstance(name, str) or not name or "\\" in name or ":" in name or any(ord(c) < 32 for c in name):
        raise ValueError("Invalid package path")
    path = PurePosixPath(name)
    if not path.parts or path.is_absolute() or path.as_posix() != name or any(
        p in ("", ".", "..") or p.endswith((" ", ".")) or
        p.split(".")[0].upper() in {"CON", "PRN", "AUX", "NUL", *(f"COM{i}" for i in range(1, 10)), *(f"LPT{i}" for i in range(1, 10))}
        for p in path.parts
    ):
        raise ValueError(f"Unsafe package path: {name}")
    return path


def category(name):
    p = PurePosixPath(name.lower())
    parts = set(p.parts[:-1])
    if not p.parts or p.parts[0] != "assets":
        return "code"
    if parts & {"sfx", "sounds", "sound", "soundeffects", "sound_effects"} or p.stem.startswith(("sfx_", "sound_")):
        return "sfx"
    if parts & {"music", "musics", "songs", "soundtrack", "bgm"} or p.stem.startswith(("music_", "bgm_")):
        return "music"
    if parts & {"menus", "menu", "menuscript", "menu_scripts", "menuscripts"} or p.suffix in {".menu", ".menuscript"}:
        return "menus"
    if p.suffix in {".png", ".jpg", ".jpeg", ".webp", ".bmp", ".gif", ".svg", ".ico", ".dds", ".ktx", ".tga"}:
        return "images"
    if p.suffix in {".wav", ".ogg", ".mp3", ".flac", ".m4a", ".opus", ".aac"}:
        return "sfx" if p.suffix == ".wav" else "music"
    if p.suffix in {".dll", ".exe", ".so", ".dylib", ".lua", ".py", ".sh", ".glsl", ".vert", ".frag"}:
        return "code"
    return "data"


def create(source, output, target, edition):
    config = json.loads((source / "assets/config.json").read_text(encoding="utf-8-sig"))
    if not supported(config["version"]):
        print("Package format not enabled before 3.0.0.")
        return
    output.mkdir(parents=True, exist_ok=True)
    groups = {c: [] for c in CATEGORIES}
    for path in sorted(source.rglob("*")):
        if path.is_symlink():
            raise ValueError(f"Symlink in build: {path}")
        if path.is_file():
            name = path.relative_to(source).as_posix()
            safe_path(name)
            groups[category(name)].append((name, path))
    packages = []
    for group, paths in groups.items():
        stream = None
        entries = []
        def finish():
            nonlocal stream, entries
            if stream is None:
                return
            location = Path(stream.name)
            size = stream.tell()
            stream.close()
            sha = file_hash(location)
            name = f"{target}-{edition}-{group}-{sha}.dfpkg"
            location.replace(output / name)
            packages.append(dict(category=group, name=name, sha256=sha, size=size, files=entries))
            stream = None
            entries = []
        try:
            for name, path in paths:
                data = path.read_bytes()
                if len(data) > LIMIT:
                    raise ValueError(f"File too large for package v1: {name}")
                frame = zlib.compress(data, 6)
                if stream is not None and stream.tell() + len(frame) > LIMIT:
                    finish()
                if stream is None:
                    stream = tempfile.NamedTemporaryFile(dir=output, delete=False)
                mode = 0o755 if name in {"platformer", "sheet_config", "Linux-Start.sh"} or path.stat().st_mode & stat.S_IXUSR else 0o644
                if target.startswith("windows"):
                    mode = 0o644
                entries.append(dict(path=name, sha256=digest(data), size=len(data),
                                    offset=stream.tell(), length=len(frame), mode=mode, frame_sha256=digest(frame)))
                stream.write(frame)
            finish()
        finally:
            if stream is not None:
                stream.close()
                Path(stream.name).unlink(missing_ok=True)
    manifest = dict(format="DFPKG", schema=1, version=str(config["version"]), version_id=str(config["version_id"]),
                    target=target, edition=edition, packages=packages)
    validate(manifest, target, edition, manifest["version_id"])
    (output / INDEX).write_bytes(json_bytes(manifest))
    print(f"Built {len(packages)} content-addressed packages ({sum(p['size'] for p in packages):,} bytes).")


def validate(index, target, edition, expected_id):
    if index.get("format") != "DFPKG" or index.get("schema") != 1:
        raise Unavailable("Unsupported package format")
    if not supported(index["version"]):
        raise Unavailable("Package format is only supported from 3.0.0")
    if index["target"] != target or index["edition"] != edition or not BUILD.fullmatch(str(index["version_id"])):
        raise ValueError("Package identity mismatch")
    if expected_id and str(index["version_id"]) != str(expected_id):
        raise ValueError("Package build ID mismatch")
    seen = set()
    names = set()
    for package in index["packages"]:
        group, sha, name = package["category"], package["sha256"], package["name"]
        if group not in CATEGORIES or not HASH.fullmatch(sha) or name != f"{target}-{edition}-{group}-{sha}.dfpkg" or name in names:
            raise ValueError("Invalid package name or hash")
        names.add(name)
        offset = 0
        for entry in package["files"]:
            path = safe_path(entry["path"]).as_posix().casefold()
            if path in seen or not HASH.fullmatch(entry["sha256"]):
                raise ValueError("Duplicate file or invalid hash")
            seen.add(path)
            if "frame_sha256" in entry and not HASH.fullmatch(entry["frame_sha256"]):
                raise ValueError("Invalid compressed frame hash")
            if (entry["offset"] != offset or type(entry["length"]) is not int or
                not 0 < entry["length"] <= LIMIT + 1024 * 1024 or
                type(entry["size"]) is not int or not 0 <= entry["size"] <= LIMIT or entry["mode"] not in (0o644, 0o755)):
                raise ValueError("Invalid file frame")
            offset += entry["length"]
        if offset != package["size"] or offset <= 0 or offset > LIMIT + 1024 * 1024:
            raise ValueError("Invalid package size")
    required = {"assets/config.json", "platformer.exe", "platformer.dll"} if target.startswith("windows") else {"assets/config.json", "platformer"}
    if not required <= seen:
        raise ValueError("Missing essential game files")


def official(installer):
    if not installer.startswith(PREFIX):
        raise Unavailable("Not an official immutable package URL")
    relative = installer[len(PREFIX):]
    match = re.fullmatch(r"(build-\d+-\d+-(windows-x64|windows-x86|linux-x64)-(full|lite))/([^/]+)", relative)
    if match:
        tag, target, edition, filename = match.groups()
        index_name = INDEX
    else:
        draft = re.fullmatch(r"(draft-main-\d+)/platformer-(x64|x86)-(windows|linux)(-lite)?(-installer\.exe|\.zip)", relative)
        if not draft:
            raise Unavailable("Release predates the package index")
        tag, arch, os_name, lite, _ = draft.groups()
        target, edition = f"{os_name}-{arch}", "lite" if lite else "full"
        filename = relative.split("/")[-1]
        index_name = f"df-package-index-{target}-{edition}.json"
    os_name, arch = target.split("-")
    suffix = "-lite" if edition == "lite" else ""
    expected = f"platformer-{arch}-{os_name}{suffix}" + ("-installer.exe" if os_name == "windows" else ".zip")
    if filename != expected:
        raise ValueError("Wrong installer filename")
    return PREFIX + tag + "/", target, edition, index_name


class TLSRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if not newurl.startswith("https://"):
            raise ValueError("Insecure download redirect")
        return super().redirect_request(req, fp, code, msg, headers, newurl)


OPENER = urllib.request.build_opener(TLSRedirect())


def request(url, headers=None):
    if not url.startswith("https://"):
        raise ValueError("Downloads require HTTPS")
    return OPENER.open(urllib.request.Request(url, headers={"User-Agent": "DorfplatformerLauncher/3.0",
                       "Accept-Encoding": "identity", **(headers or {})}), timeout=90)


def read_json(url):
    with request(url) as response:
        return json.load(response)


def resolve(installer, expected_id):
    base, target, edition, index_name = official(installer)
    try:
        index = read_json(base + index_name)
    except urllib.error.HTTPError as error:
        if error.code in (404, 410):
            raise Unavailable("No incremental packages for this release") from error
        raise
    validate(index, target, edition, expected_id)
    return index, base


def read_exact(stream, size):
    data = stream.read(size)
    if len(data) != size:
        raise ValueError("Truncated package download")
    return data


def matches(path, entry):
    try:
        return (path.is_file() and not path.is_symlink() and path.stat().st_size == entry["size"]
                and file_hash(path) == entry["sha256"])
    except OSError:
        return False


def write_frame(stage, entry, frame):
    decoder = zlib.decompressobj()
    data = decoder.decompress(frame, entry["size"] + 1)
    if len(data) != entry["size"] or not decoder.eof or decoder.unused_data or decoder.unconsumed_tail or digest(data) != entry["sha256"]:
        raise ValueError(f"Corrupt frame: {entry['path']}")
    dest = stage / safe_path(entry["path"])
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(data)
    dest.chmod(entry["mode"])


def is_link(path):
    """Reject directory symlinks and Windows junction/reparse points."""
    try:
        info = path.lstat()
        return path.is_symlink() or bool(getattr(info, "st_file_attributes", 0) & 0x400)
    except FileNotFoundError:
        return False


def cache_directory(root, create=False):
    cache = root / "packages"
    if is_link(cache) or (cache.exists() and not cache.is_dir()):
        raise ValueError("Package cache must be a regular directory")
    if create:
        cache.mkdir(exist_ok=True)
    return cache


def acquire_lock(root):
    lock = root / ".df-package-update.lock"
    try:
        lock.mkdir()
    except FileExistsError as error:
        raise ValueError("Another package operation is running (or left a stale lock).") from error
    return lock


def clear_cache(root):
    """Remove only managed archives and their metadata, never game files or saves."""
    root = root.resolve()
    if not root.is_dir():
        return 0
    lock = acquire_lock(root)
    removed = 0
    try:
        cache = cache_directory(root)
        if not cache.is_dir():
            return 0
        for path in cache.iterdir():
            if (CACHE_NAME.fullmatch(path.name.removesuffix(".json")) or
                    re.fullmatch(r"\.incoming-package-[A-Za-z0-9_]+", path.name)):
                if path.is_file() or path.is_symlink():
                    if not is_link(path) and path.is_file():
                        removed += path.stat().st_size
                    path.unlink()
        return removed
    finally:
        lock.rmdir()


def cached_frames(cache):
    """Map compressed frame identities to locations in retained packages.

    Metadata is only an optimization: never trust it without hashing the
    retrieved frame against the server's target frame identity.
    """
    lookup = {}
    for metadata in sorted(cache.glob("*.dfpkg.json")):
        archive = metadata.with_suffix("")
        if (not CACHE_NAME.fullmatch(archive.name) or is_link(metadata) or
                is_link(archive) or not archive.is_file()):
            continue
        try:
            package = json.loads(metadata.read_text(encoding="utf-8"))
            size = archive.stat().st_size
            if package["name"] != archive.name or package["size"] != size:
                continue
            for entry in package["files"]:
                offset, length = entry["offset"], entry["length"]
                sha = entry.get("frame_sha256", "")
                if (isinstance(sha, str) and HASH.fullmatch(sha) and
                        type(offset) is int and type(length) is int and
                        0 <= offset < size and 0 < length <= LIMIT + 1024 * 1024 and offset + length <= size):
                    lookup.setdefault((sha, length), []).append((archive, offset))
        except (OSError, ValueError, TypeError, KeyError, AttributeError):
            # Missing/corrupt cache metadata must not prevent a remote download.
            continue
    return lookup


def cached_frame(lookup, entry):
    for archive, offset in lookup.get((entry.get("frame_sha256"), entry["length"]), ()):
        try:
            with archive.open("rb") as stream:
                stream.seek(offset)
                data = read_exact(stream, entry["length"])
            if digest(data) == entry["frame_sha256"]:
                return data
        except (OSError, ValueError):
            pass
    return None


def download_changed(package, missing, stream, base, open_request=request):
    """Fill missing compressed ranges in a staged package archive.

    A CDN ignoring Range may deliver the complete archive; replace the staged
    content with it and validate the full hash before publishing it locally.
    """
    url = base + package["name"]
    runs = []
    for entry in missing:
        if runs and runs[-1][-1]["offset"] + runs[-1][-1]["length"] == entry["offset"]:
            runs[-1].append(entry)
        else:
            runs.append([entry])
    transferred = 0
    for run in runs:
        first = run[0]["offset"]
        last = run[-1]["offset"] + run[-1]["length"] - 1
        with open_request(url, {"Range": f"bytes={first}-{last}"}) as response:
            if response.status == 206:
                if response.headers.get("Content-Range") != f"bytes {first}-{last}/{package['size']}":
                    raise ValueError("Invalid package range")
                stream.seek(first)
                for entry in run:
                    frame = read_exact(response, entry["length"])
                    if entry.get("frame_sha256") and digest(frame) != entry["frame_sha256"]:
                        raise ValueError("Compressed frame hash mismatch")
                    stream.write(frame)
                if response.read(1):
                    raise ValueError("Oversized package range")
                transferred += last - first + 1
            elif response.status == 200:
                stream.seek(0)
                stream.truncate()
                sha = hashlib.sha256()
                left = package["size"]
                while left:
                    chunk = read_exact(response, min(left, 1024 * 1024))
                    stream.write(chunk)
                    sha.update(chunk)
                    left -= len(chunk)
                if response.read(1) or sha.hexdigest() != package["sha256"]:
                    raise ValueError("Package hash mismatch")
                return transferred + package["size"]
            else:
                raise ValueError("Unexpected package response")
    return transferred


def ensure_package(package, cache, lookup, base, progress, open_request, local_dir=None):
    """Return a verified complete archive, reconstructing it with cached frames."""
    archive = cache / package["name"]
    if is_link(archive):
        raise ValueError("Linked package cache files are not supported")
    if archive.is_file() and archive.stat().st_size == package["size"] and file_hash(archive) == package["sha256"]:
        progress(f"{package['category']}: retained package is up to date")
        return archive, 0
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(dir=cache, prefix=".incoming-package-", delete=False) as stream:
            temporary = Path(stream.name)
            if local_dir is not None:
                source = local_dir / package["name"]
                if is_link(source) or not source.is_file() or source.stat().st_size != package["size"]:
                    raise ValueError(f"Missing or invalid bundled package: {package['name']}")
                progress(f"{package['category']}: copying bundled package")
                with source.open("rb") as bundled:
                    left = package["size"]
                    while left:
                        chunk = read_exact(bundled, min(left, 1024 * 1024))
                        stream.write(chunk)
                        left -= len(chunk)
                    if bundled.read(1):
                        raise ValueError("Oversized bundled package")
                transferred = 0
            else:
                missing = []
                for entry in package["files"]:
                    frame = cached_frame(lookup, entry)
                    if frame is None:
                        missing.append(entry)
                    else:
                        stream.seek(entry["offset"])
                        stream.write(frame)
                progress(f"{package['category']}: {len(missing)} of {len(package['files'])} file frames need downloading")
                transferred = download_changed(package, missing, stream, base, open_request) if missing else 0
            stream.flush()
            os.fsync(stream.fileno())
        if temporary.stat().st_size != package["size"] or file_hash(temporary) != package["sha256"]:
            raise ValueError("Complete package hash mismatch")
        os.replace(temporary, archive)
        return archive, transferred
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def unpack_package(package, archive, stage):
    """Verify every file and retain its exact compressed-frame identity."""
    entries = []
    with archive.open("rb") as stream:
        for entry in package["files"]:
            stream.seek(entry["offset"])
            frame = read_exact(stream, entry["length"])
            frame_hash = digest(frame)
            if entry.get("frame_sha256", frame_hash) != frame_hash:
                raise ValueError("Compressed frame hash mismatch")
            write_frame(stage, entry, frame)
            entries.append(dict(entry, frame_sha256=frame_hash))
    # Older indexes lack compressed hashes; deriving them here also makes
    # their retained packages useful for future indexed updates.
    metadata = archive.with_suffix(".dfpkg.json")
    atomic_text(metadata, json_bytes(dict(package, files=entries)).decode("utf-8"))


def atomic_text(path, value):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False, mode="w", encoding="utf-8") as file:
        temporary = Path(file.name)
        file.write(value)
        file.flush()
        os.fsync(file.fileno())
    try:
        os.replace(temporary, path)
    finally:
        temporary.unlink(missing_ok=True)


def current_build(root):
    pointer = root / "current_version.txt"
    if not pointer.is_file():
        return None
    build = pointer.read_text(encoding="utf-8-sig").strip()
    if not BUILD.fullmatch(build):
        raise ValueError("Invalid installed build pointer")
    return root / "versions" / build


def is_build_id_correction(config, version, build_id):
    """Only these two published 3.0.0 CI builds were misnumbered.

    Keep the usual downgrade protection for all other versions and IDs.
    The target package still goes through official URL and SHA-256 verification.
    """
    return (str(config.get("version")) == "3.0.0" and
            str(config.get("version_id")) in ("567", "568") and
            str(version) == "3.0.0" and str(build_id) == "500")


def install(index, base, root, source=None, progress=print, open_request=request, local_dir=None):
    root = root.resolve()
    versions = root / "versions"
    if is_link(versions):
        raise ValueError("Installed versions must not be a linked directory")
    versions.mkdir(parents=True, exist_ok=True)
    source = source or current_build(root)
    new_id = str(index["version_id"])
    final = versions / new_id
    if source and source.is_dir():
        config = json.loads((source / "assets/config.json").read_text(encoding="utf-8-sig"))
        if not supported(config["version"]):
            raise Unavailable("Installed build predates 3.0.0")
        if config.get("update_edition", index["edition"]) != index["edition"]:
            raise ValueError("Cannot update a different edition")
        if int(config["version_id"]) > int(new_id):
            if not is_build_id_correction(config, index["version"], new_id):
                raise ValueError("Refusing to downgrade the installed build")
            progress("Correcting the previously misnumbered 3.0.0 build to build 500.")
    lock = acquire_lock(root)
    stage = None
    try:
        if final.exists():
            if not all(matches(final / safe_path(e["path"]), e) for p in index["packages"] for e in p["files"]):
                raise ValueError("Destination build already exists but differs; uninstall that build first")
        else:
            stage = Path(tempfile.mkdtemp(prefix=".incoming-", dir=versions))
            cache = cache_directory(root, create=True)
            lookup = cached_frames(cache) if local_dir is None else {}
            transferred = 0
            total = sum(package["size"] for package in index["packages"])
            for package in index["packages"]:
                archive, downloaded = ensure_package(package, cache, lookup, base, progress, open_request, local_dir)
                transferred += downloaded
                unpack_package(package, archive, stage)
            config = json.loads((stage / "assets/config.json").read_text(encoding="utf-8-sig"))
            if str(config["version_id"]) != new_id or str(config["version"]) != index["version"] or config.get("update_edition", index["edition"]) != index["edition"]:
                raise ValueError("Reconstructed game identity mismatch")
            stage.rename(final)
            stage = None
            progress(f"Package cache: {total:,} bytes for this build; downloaded {transferred:,} bytes. Packages retained in {cache}.")
        atomic_text(root / "current_version.txt", new_id + "\n")
        return final
    finally:
        if stage is not None:
            shutil.rmtree(stage, ignore_errors=True)
        lock.rmdir()


def bundled_index(directory, edition, verify=False):
    """Read an edition-specific index shipped with the Linux launcher."""
    directory = Path(directory)
    if is_link(directory) or is_link(directory / INDEX):
        raise ValueError("Linked bundle files are not supported")
    index = json.loads((directory / INDEX).read_text(encoding="utf-8-sig"))
    validate(index, "linux-x64", edition, "")
    if verify:
        for package in index["packages"]:
            archive = directory / package["name"]
            if (is_link(archive) or not archive.is_file() or
                archive.stat().st_size != package["size"] or file_hash(archive) != package["sha256"]):
                raise ValueError(f"Missing or corrupted bundled package: {package['name']}")
    return index


def install_bundled(directory, root, edition, progress=print):
    """Install from the adjacent package files without any network fallback."""
    index = bundled_index(directory, edition, verify=True)
    return install(index, "", root, progress=progress, local_dir=Path(directory))


def install_url(installer, root, expected_id="", source=None, progress=print):
    index, base = resolve(installer, expected_id)
    return install(index, base, root, source, progress)


def verify_release_asset(url):
    if not url.startswith(PREFIX):
        raise ValueError("Invalid release asset")
    tag, filename = url[len(PREFIX):].split("/")
    if not re.fullmatch(r"(?:draft-main-\d+|build-\d+-\d+-linux-x64-(?:full|lite))", tag):
        raise ValueError("Invalid release tag")
    release = read_json(f"https://api.github.com/repos/{REPO}/releases/tags/{tag}")
    if release["draft"]:
        raise ValueError("Release is still draft")
    asset = next((a for a in release["assets"] if a["name"] == filename and a["browser_download_url"].lower() == url.lower()), None)
    if not asset or not re.fullmatch(r"sha256:[0-9a-fA-F]{64}", asset.get("digest") or ""):
        raise ValueError("No verified release asset checksum")
    return asset


def install_linux_zip(url, root, expected_id, edition, progress=print):
    """Older releases use a complete verified ZIP; still stage side by side."""
    asset = verify_release_asset(url)
    versions = root / "versions"
    versions.mkdir(parents=True, exist_ok=True)
    if not BUILD.fullmatch(expected_id):
        raise ValueError("Invalid build ID")
    final = versions / expected_id
    if final.exists():
        raise ValueError("This build already exists")
    lock = root / ".df-package-update.lock"
    lock.mkdir()
    try:
        with tempfile.TemporaryDirectory(dir=versions, prefix=".incoming-") as work:
            work = Path(work)
            archive = work / "game.zip"
            progress("Downloading complete verified game archive…")
            sha = hashlib.sha256()
            with request(url) as response, archive.open("wb") as file:
                total = 0
                while chunk := response.read(1024 * 1024):
                    total += len(chunk)
                    if total > asset["size"]:
                        raise ValueError("Oversized ZIP")
                    file.write(chunk)
                    sha.update(chunk)
            if total != asset["size"] or "sha256:" + sha.hexdigest() != asset["digest"].lower():
                raise ValueError("ZIP checksum mismatch")
            stage = work / "game"
            stage.mkdir()
            with zipfile.ZipFile(archive) as zip_file:
                for item in zip_file.infolist():
                    name = safe_path(item.filename.rstrip("/"))
                    if stat.S_ISLNK(item.external_attr >> 16):
                        raise ValueError("Symlink in ZIP")
                    dest = stage / name
                    if item.is_dir():
                        dest.mkdir(parents=True, exist_ok=True)
                    else:
                        dest.parent.mkdir(parents=True, exist_ok=True)
                        with zip_file.open(item) as src, dest.open("xb") as dst:
                            shutil.copyfileobj(src, dst)
                        dest.chmod(0o755 if name.as_posix() in ("platformer", "sheet_config", "Linux-Start.sh") else 0o644)
            config = json.loads((stage / "assets/config.json").read_text(encoding="utf-8-sig"))
            if not (stage / "platformer").is_file() or str(config["version_id"]) != expected_id or config.get("update_edition", edition) != edition:
                raise ValueError("ZIP build identity mismatch")
            stage.rename(final)
        atomic_text(root / "current_version.txt", expected_id + "\n")
    finally:
        lock.rmdir()


def cli():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    pack = sub.add_parser("create")
    pack.add_argument("--source", type=Path, required=True)
    pack.add_argument("--out", type=Path, required=True)
    pack.add_argument("--target", choices=("linux-x64", "windows-x64", "windows-x86"), required=True)
    pack.add_argument("--edition", choices=("full", "lite"), required=True)
    update = sub.add_parser("install")
    update.add_argument("--installer-url", required=True)
    update.add_argument("--root", type=Path, required=True)
    update.add_argument("--expected-id", default="")
    clean = sub.add_parser("clear-cache", help="Remove retained packages; the next update downloads the full payload.")
    clean.add_argument("--root", type=Path, required=True)
    try:
        args = parser.parse_args()
        if args.action == "create":
            create(args.source, args.out, args.target, args.edition)
        elif args.action == "clear-cache":
            removed = clear_cache(args.root)
            print(f"Freed {removed:,} bytes. The next update will download all packages.", flush=True)
        else:
            install_url(args.installer_url, args.root, args.expected_id,
                        progress=lambda message: print(message, flush=True))
        return 0
    except Unavailable as error:
        print(str(error), file=sys.stderr, flush=True)
        return 3
    except Exception as error:
        print(f"Package operation failed: {error}", file=sys.stderr, flush=True)
        return 1


if __name__ == "__main__":
    sys.exit(cli())
