#!/usr/bin/env python3
"""Check the iOS package asset list on any build host before starting CI."""
from pathlib import Path
import re
import sys

def validate(root):
    manifest = root / "cmake/IosRequiredBundleEntries.cmake"
    entries = re.findall(r'"([^"]+)"', manifest.read_text(encoding="utf-8"))
    listed = set(entries)
    menus = {p.relative_to(root).as_posix()
             for p in (root / "assets/menus").glob("*.menu")}
    errors = []
    missing = sorted(p for p in listed if not (root / p).is_file())
    unlisted = sorted(menus - listed)
    duplicates = sorted({p for p in listed if entries.count(p) > 1})
    if missing:
        errors.append("Required iOS source assets are missing: " + ", ".join(missing))
    if unlisted:
        errors.append("iOS menu requirements are incomplete: " + ", ".join(unlisted))
    if duplicates:
        errors.append("Duplicate iOS requirements: " + ", ".join(duplicates))
    return errors

if __name__ == "__main__":
    root = Path(__file__).resolve().parents[1]
    errors = validate(root)
    if errors:
        print("\n".join(errors), file=sys.stderr)
        sys.exit(1)
    print("iOS asset requirements match the source tree.")
