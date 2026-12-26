#!/usr/bin/env python3
"""Prepare the pinned PipeWire 1.6.7 port for the glibc 2.31 build."""
import json
from pathlib import Path
import sys

# The upstream 1.6.7 release commit is also present in the independent
# freedesktop.org mirror at chromium.googlesource.com/external/gitlab.freedesktop.org/pipewire/pipewire.
PIPEWIRE_VERSION = "1.6.7"
PIPEWIRE_COMMIT = "3b2cb4fb037bf6033b87d3c87ee917b2f686d309"

# Match the pinned vcpkg port exactly; a future dependency upgrade must
# explicitly review the source identity and GCC compatibility patch.
GITLAB_SOURCE = """vcpkg_from_gitlab(
    GITLAB_URL https://gitlab.freedesktop.org/
    OUT_SOURCE_PATH SOURCE_PATH
    REPO pipewire/pipewire
    REF "${VERSION}"
    SHA512 d13d9dd7f2f58ebced793a1fbe97101b3a476ae3f459a5bfcf6adc015b7cbd559e19f46933ec37acd55e26393cd4fed078b55f1d92e6b95defc7031b50a1e5ba
    HEAD_REF master
)"""

GIT_SOURCE = f"""vcpkg_from_git(
    OUT_SOURCE_PATH SOURCE_PATH
    URL https://github.com/PipeWire/pipewire.git
    REF {PIPEWIRE_COMMIT}
    PATCHES pipewire-c99-labels.patch
)"""


def prepare(port_dir: Path) -> None:
    version = json.loads((port_dir / "vcpkg.json").read_text())["version"]
    if version != PIPEWIRE_VERSION:
        raise ValueError(f"PipeWire port changed to {version}; review the pinned source and C17 patch")
    path = port_dir / "portfile.cmake"
    port = path.read_text()
    if not port.startswith(GITLAB_SOURCE + "\n"):
        raise ValueError("PipeWire source definition changed; review the pinned release commit")
    marker = "-Dsystemd-system-service=disabled"
    if port.count(marker) != 1:
        raise ValueError("PipeWire systemd options changed; review glibc compatibility")
    # vcpkg fetches the exact commit and validates its Git object identity.
    # Do not accept the changed archive hash or skip integrity verification.
    port = GIT_SOURCE + port[len(GITLAB_SOURCE):]
    port = port.replace(marker, "-Dlibsystemd=disabled\n        " + marker, 1)
    path.write_text(port)


if __name__ == "__main__":
    prepare(Path(sys.argv[1]))
