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
                                    offset=stream.tell(), length=len(frame), mode=mode))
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


def download_changed(package, missing, stage, base, open_request=request):
    """Fetch contiguous changed frames using HTTP Range; a server without ranges
    may deliver a complete changed archive once, checked against its identity."""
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
                for entry in run:
                    write_frame(stage, entry, read_exact(response, entry["length"]))
                if response.read(1):
                    raise ValueError("Oversized package range")
                transferred += last - first + 1
            elif response.status == 200:
                with tempfile.TemporaryFile() as whole:
                    sha = hashlib.sha256()
                    left = package["size"]
                    while left:
                        chunk = read_exact(response, min(left, 1024 * 1024))
                        whole.write(chunk)
                        sha.update(chunk)
                        left -= len(chunk)
                    if response.read(1) or sha.hexdigest() != package["sha256"]:
                        raise ValueError("Package hash mismatch")
                    for entry in missing:
                        whole.seek(entry["offset"])
                        write_frame(stage, entry, read_exact(whole, entry["length"]))
                return transferred + package["size"]
            else:
                raise ValueError("Unexpected package response")
    return transferred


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


def install(index, base, root, source=None, progress=print, open_request=request):
    root = root.resolve()
    versions = root / "versions"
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
            raise ValueError("Refusing to downgrade the installed build")
    lock = root / ".df-package-update.lock"
    try:
        lock.mkdir()
    except FileExistsError as error:
        raise ValueError("Another package update is running (or left a stale lock).") from error
    stage = None
    try:
        if final.exists():
            if not all(matches(final / safe_path(e["path"]), e) for p in index["packages"] for e in p["files"]):
                raise ValueError("Destination build already exists but differs; uninstall that build first")
        else:
            stage = Path(tempfile.mkdtemp(prefix=".incoming-", dir=versions))
            reused = transferred = 0
            for package in index["packages"]:
                missing = []
                for entry in package["files"]:
                    name = safe_path(entry["path"])
                    existing = source / name if source else None
                    if existing and matches(existing, entry):
                        dest = stage / name
                        dest.parent.mkdir(parents=True, exist_ok=True)
                        shutil.copyfile(existing, dest)
                        dest.chmod(entry["mode"])
                        if not matches(dest, entry):
                            raise ValueError(f"Source changed while copying: {entry['path']}")
                        reused += entry["size"]
                    else:
                        missing.append(entry)
                progress(f"{package['category']}: {len(missing)} of {len(package['files'])} files need downloading")
                if missing:
                    transferred += download_changed(package, missing, stage, base, open_request)
            config = json.loads((stage / "assets/config.json").read_text(encoding="utf-8-sig"))
            if str(config["version_id"]) != new_id or str(config["version"]) != index["version"] or config.get("update_edition", index["edition"]) != index["edition"]:
                raise ValueError("Reconstructed game identity mismatch")
            stage.rename(final)
            stage = None
            progress(f"Reused {reused:,} bytes; downloaded {transferred:,} package bytes.")
        atomic_text(root / "current_version.txt", new_id + "\n")
        return final
    finally:
        if stage is not None:
            shutil.rmtree(stage, ignore_errors=True)
        lock.rmdir()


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
    try:
        args = parser.parse_args()
        if args.action == "create":
            create(args.source, args.out, args.target, args.edition)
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
