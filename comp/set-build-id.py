#!/usr/bin/env python3
"""Update the app build id in assets/config.json.

Usage:
  python3 build/set-build-id.py <build_number>
"""

from __future__ import annotations

import datetime as dt
import json
import os
import sys
from pathlib import Path


def resolve_config_path() -> Path:
    script_dir = Path(__file__).resolve().parent
    project_root = script_dir.parent
    candidate = project_root / "assets" / "config.json"
    if candidate.exists():
        return candidate

    candidate = script_dir / "assets" / "config.json"
    if candidate.exists():
        return candidate

    raise FileNotFoundError("Could not find assets/config.json from the project root.")


def main() -> int:
    if len(sys.argv) < 2:
        print("Usage: python3 build/set-build-id.py <build_number>", file=sys.stderr)
        return 2

    config_path = resolve_config_path()
    with config_path.open("r", encoding="utf-8") as fh:
        data = json.load(fh)

    timestamp_mode = data.get("build_id_mode") == "utc_timestamp"
    timestamp = os.environ.get("BUILD_TIMESTAMP") or str(int(dt.datetime.now(dt.timezone.utc).timestamp()))
    override = os.environ.get("BUILD_ID_OVERRIDE")
    if timestamp_mode and override and override != timestamp:
        print("Timestamp-mode builds must use the shared UTC build timestamp.", file=sys.stderr)
        return 2
    raw_id = timestamp if timestamp_mode else override or data.get("build_id_overrides", {}).get(
        data.get("version"), sys.argv[1])
    try:
        if type(raw_id) is not int and not (isinstance(raw_id, str) and raw_id.isascii() and raw_id.isdecimal()):
            raise ValueError
        build_id = int(raw_id)
        if not 1 <= build_id <= 2100000000:
            raise ValueError
    except ValueError:
        print(f"Invalid build id: {raw_id!r}; expected an integer from 1 to 2100000000", file=sys.stderr)
        return 2

    data["version_id"] = build_id
    if timestamp_mode:
        data["build_timestamp"] = dt.datetime.fromtimestamp(build_id, dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    branch = os.environ.get("GITHUB_REF_NAME", "")
    data["build_channel"] = branch if branch in ("nightly", "prerelease") else "stable"
    if branch in ("nightly", "prerelease"):
        data["update_channel"] = branch
    data["update_edition"] = "lite" if os.environ.get("PLATFORMER_LITE_EDITION") in ("ON", "1", "true") else "full"
    with config_path.open("w", encoding="utf-8") as fh:
        json.dump(data, fh, indent=2)
        fh.write("\n")

    print(f"Updated {config_path} with version_id={build_id}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
