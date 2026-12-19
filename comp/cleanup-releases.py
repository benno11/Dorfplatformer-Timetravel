#!/usr/bin/env python3
"""Remove old unreferenced drafts and nightly package releases; never delete tags."""
import argparse
import datetime as dt
import json
from pathlib import Path
import re
import subprocess
from urllib.parse import unquote
from urllib.request import Request, urlopen

REPO = "benno11/Dorfplatformer-Timetravel"
UTC = dt.timezone.utc
DEFAULT_MIN_AGE_HOURS = 6
SIDESTORE_BUILD = re.compile(r"sidestore-build-\d+")
PLATFORM_SNAPSHOT = re.compile(r"prerelease-(\d{4}-\d{2}-\d{2})-(?:windows-x(?:64|86)|linux-x64|android-universal|ios-arm64)-(?:full|lite)")
BUILD = re.compile(r"build-\d+-\d+-(?:windows-x(?:64|86)|linux-x64|android-universal|ios-arm64)-(?:full|lite)")
PROTECTED_PREFIX = ("stable-", "prerelease-", "nightly-", "sidestore-")
PUBLISHERS = {"Build Game", "Weekly prerelease snapshot", "Update prerelease",
              "Update stable", "Publish SideStore source", "Scheduled build 400", "Scheduled stable build 500"}
ASSET_NAMES = {"update-manifest.json", "selection.json", "source.json"}


def gh(*args):
    return subprocess.check_output(["gh", *args], text=True)


def api(path):
    return json.loads(gh("api", path))


def pages(path):
    return json.loads(gh("api", "--paginate", "--slurp", path))


def timestamp(value):
    return dt.datetime.fromisoformat(value.replace("Z", "+00:00"))


def last_change(release):
    # Unknown timestamps are not evidence that a release is old enough.
    dates = [release["created_at"]]
    if release.get("published_at"):
        dates.append(release["published_at"])
    for asset in release.get("assets", []):
        dates.append(asset["updated_at"])
    return max(timestamp(value) for value in dates)


def candidate(release, *, include_old_snapshots=False, now=None):
    tag = release["tag_name"].lower()
    # Legacy SideStore mirrors are generated platform builds, not channel pins.
    if SIDESTORE_BUILD.fullmatch(tag):
        return release["draft"] or release["prerelease"]
    snapshot = PLATFORM_SNAPSHOT.fullmatch(tag)
    if snapshot and include_old_snapshots:
        today = (now or dt.datetime.now(UTC)).date()
        weekly_boundary = today - dt.timedelta(days=(today.weekday() - 1) % 7)
        # Keep this week's snapshot, even if it is more than six hours old.
        return dt.date.fromisoformat(snapshot[1]) < weekly_boundary and (release["draft"] or release["prerelease"])
    if tag.startswith(PROTECTED_PREFIX):
        return False
    # Published draft-main-N releases are real releases, not drafts.
    return release["draft"] or (release["prerelease"] and BUILD.fullmatch(tag) is not None)


def references(value):
    if isinstance(value, dict):
        for key, item in value.items():
            if key == "source_release" and isinstance(item, str):
                yield item.lower()
            if key == "run_number" and type(item) is int and item > 0:
                # Legacy SideStore selection.json uses the workflow run number.
                yield f"draft-main-{item}"
                yield f"sidestore-build-{item}"
            if key == "build_id" and type(item) is int and item > 0:
                yield f"sidestore-build-{item}"
            yield from references(item)
    elif isinstance(value, list):
        for item in value:
            yield from references(item)
    elif isinstance(value, str):
        decoded = unquote(value)
        pattern = rf"https://github\.com/{re.escape(REPO)}/releases/(?:download|tag)/([^/\s?#\"'<>]+)"
        for match in re.finditer(pattern, decoded, re.IGNORECASE):
            yield match[1].lower().rstrip(").,;")
        for match in re.finditer(r"\b(?:draft-main-\d+|sidestore-build-\d+|build-\d+-\d+-(?:windows-x(?:64|86)|linux-x64|android-universal|ios-arm64)-(?:full|lite))\b", decoded, re.IGNORECASE):
            yield match[0].lower()


def read_asset(asset):
    return json.loads(gh("api", f"repos/{REPO}/releases/assets/{int(asset['id'])}",
                         "-H", "Accept: application/octet-stream"))


def plan(releases, external_documents, now, min_age_hours=DEFAULT_MIN_AGE_HOURS, *, include_old_snapshots=False):
    cutoff = now - dt.timedelta(hours=min_age_hours)
    eligible = {r["id"]: r for r in releases
                if candidate(r, include_old_snapshots=include_old_snapshots, now=now) and last_change(r) <= cutoff}
    by_tag = {}
    for r in releases:
        by_tag.setdefault(r["tag_name"].lower(), []).append(r)
    retained = [r for r in releases if r["id"] not in eligible]
    for document in external_documents:
        for tag in references(document):
            retained.extend(by_tag.get(tag, []))
    # Follow references recursively from every retained release. An older
    # pinned release may in turn point to another package or source release.
    scanned = set()
    while retained:
        r = retained.pop()
        if r["id"] in scanned:
            continue
        scanned.add(r["id"])
        eligible.pop(r["id"], None)
        documents = [r.get("body") or ""]
        for asset in r.get("assets", []):
            name = asset["name"]
            if name in ASSET_NAMES or name.endswith("-manifest.json"):
                documents.append(read_asset(asset))
        for document in documents:
            for tag in references(document):
                retained.extend(by_tag.get(tag, []))
    return sorted(eligible.values(), key=lambda r: (r["created_at"], r["id"]))


def public_json(url):
    request = Request(url, headers={"User-Agent": "Dorfplatformer-release-cleanup"})
    with urlopen(request, timeout=30) as response:
        payload = response.read(4 * 1024 * 1024 + 1)
    if len(payload) > 4 * 1024 * 1024:
        raise ValueError(f"Unexpectedly large reference document: {url}")
    document = json.loads(payload)
    if not isinstance(document, dict):
        raise ValueError(f"Invalid reference document: {url}")
    return document


def external_references():
    # If any reference source cannot be read, abort rather than risk breaking
    # installations. Include both the API repository and its deployed version.
    documents = [public_json("https://raw.githubusercontent.com/Benno111/Dorfplatformer-API/main/update-manifest.json")]
    documents.append(public_json("https://benno111.github.io/Dorfplatformer-API/update-manifest.json"))
    for path in ("source.json", "stable/source.json", "nightly/source.json", "prerelease/source.json"):
        documents.append(public_json(f"https://benno11.github.io/Dorfplatformer-Timetravel/{path}"))
    for name in ("prerelease-plan.json", "stable-release-plan.json"):
        scheduled = Path(__file__).with_name(name)
        if scheduled.exists():
            documents.append(json.loads(scheduled.read_text()))
    return documents


def assert_idle():
    for status in ("queued", "in_progress", "waiting", "pending", "requested"):
        for page in pages(f"repos/{REPO}/actions/runs?status={status}&per_page=100"):
            for run in page["workflow_runs"]:
                if run["name"] in PUBLISHERS:
                    raise RuntimeError(f"Release publisher is active: {run['name']} (run {run['id']}). Retry later.")


def fingerprint(r):
    # Detect a newly published draft or asset upload after the initial scan.
    return (r["tag_name"], r["draft"], r["prerelease"], r["created_at"],
            r.get("published_at"), r.get("body"),
            sorted((a["id"], a["name"], a["updated_at"], a["size"])
                   for a in r.get("assets", [])))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apply", action="store_true", help="Actually delete eligible releases")
    parser.add_argument("--min-age-hours", type=int, default=DEFAULT_MIN_AGE_HOURS)
    parser.add_argument("--include-old-snapshots", action="store_true", help="Also consider previous weeks' platform snapshot releases")
    args = parser.parse_args()
    if args.min_age_hours < 6:
        parser.error("Use a minimum age of at least 6 hours.")
    if args.apply:
        assert_idle()
    releases = [r for page in pages(f"repos/{REPO}/releases?per_page=100") for r in page]
    selected = plan(releases, external_references(), dt.datetime.now(UTC), args.min_age_hours,
                    include_old_snapshots=args.include_old_snapshots)
    size = sum(a["size"] for r in selected for a in r.get("assets", []))
    print(f"{'DELETE' if args.apply else 'DRY RUN'}: {len(selected)} releases, {size / 1024**3:.2f} GiB of assets")
    for r in selected:
        # JSON encoding avoids control characters in arbitrary draft tag names.
        print(f"  release {r['id']}: {json.dumps(r['tag_name'])}")
    if not args.apply:
        return
    assert_idle()
    # Revalidate the entire release inventory and reference sources before
    # deleting anything. Abort if a publisher or operator changed the set.
    current = [r for page in pages(f"repos/{REPO}/releases?per_page=100") for r in page]
    current_plan = plan(current, external_references(), dt.datetime.now(UTC), args.min_age_hours,
                        include_old_snapshots=args.include_old_snapshots)
    fresh = {r["id"]: fingerprint(r) for r in current_plan}
    if any(fresh.get(r["id"]) != fingerprint(r) for r in selected):
        raise RuntimeError("Release or reference inventory changed; run cleanup again.")
    assert_idle()
    for r in selected:
        # Delete by immutable release ID: duplicate draft tags can exist.
        live = api(f"repos/{REPO}/releases/{int(r['id'])}")
        if fingerprint(live) != fingerprint(r):
            raise RuntimeError(f"Release {r['id']} changed; stopping cleanup.")
        gh("api", "--method", "DELETE", f"repos/{REPO}/releases/{int(r['id'])}")
        print(f"Deleted release {r['id']}")
    print("Cleanup completed; Git tags and channel manifests were preserved.")


if __name__ == "__main__":
    main()
