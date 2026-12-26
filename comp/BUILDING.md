# Production and test builds

Production builds exclude tests by default (`BUILD_TESTING=OFF`). Test target
registration lives in `cmake/Tests.cmake` and is included only when testing is
explicitly enabled. Desktop release CI also sets `BUILD_TESTING=OFF`.

Use CMake 3.21+ for these presets, with the usual SDL and other dependencies:

```sh
cmake --preset production
cmake --build --preset production --parallel
```

Production files go to `build/production`. Tests have an independent cache and
outputs in `build/tests`:

```sh
cmake --preset tests
cmake --build --preset tests --parallel
ctest --preset tests
```

`comp/build-local.sh` builds production; `comp/build-tests.sh` builds and runs
tests. For toolchains without preset support, configure separate directories
manually with `-DBUILD_TESTING=OFF` or `-DBUILD_TESTING=ON`. Pass any dependency
or toolchain settings to the configure command as usual.

When reusing an older build directory, explicitly set `-DBUILD_TESTING=OFF`:
CMake preserves existing cache values when defaults change. New production
preset directories start with testing disabled.

Linux release compatibility uses glibc **2.31** (Ubuntu 20.04 baseline), rather
than the moving `ubuntu-latest` runtime. The release workflow builds the game
and vcpkg dependencies inside `ubuntu:20.04`, with a separate dependency cache.
The GCC C++ runtimes are linked statically; glibc remains dynamically linked.
After optional BOLT optimization, `comp/check-linux-libc.py` rejects packaged
executables requiring newer glibc or a shared GCC C++ runtime. This supports
Ubuntu 20.04+, Debian 11+, and distributions with compatible glibc 2.31+ runtimes;
musl-based distributions such as Alpine need a glibc environment.

To reproduce the release compilation from a checkout with vcpkg in `.ci/vcpkg`:

```sh
docker run --rm -e PLATFORMER_LITE_EDITION=OFF -v "$PWD:$PWD" -w "$PWD" \
  ubuntu:20.04 bash comp/build-linux-compatible.sh
```

The compatibility container builds checksum-verified Autoconf 2.72 for modern
dependency configure scripts; Ubuntu 20.04’s system Autoconf 2.69 is too old.
Failed Linux CI jobs upload dependency configure/build logs as artifacts.

Python 3.12.12 is also built from checksum-verified source inside the same
container, because current Meson requires Python 3.10 or newer. Its SSL, SQLite,
and ctypes modules are checked before dependencies are built.
The container also uses checksum-verified Linux 6.12 UAPI headers for modern
syscall declarations. These are headers only and do not upgrade glibc.
D-Bus is built without its optional systemd at_console integration, which
requires newer glibc in current upstream systemd. D-Bus client support and
SDL audio/display/input backends remain enabled.

PipeWire is built without optional systemd journal integration. A small C17
compatibility patch adds empty statements after switch labels in its AVB
module, preserving all audio backends while supporting Ubuntu 20.04’s GCC 9.
The PipeWire 1.6.7 overlay fetches the verified upstream Git commit
`3b2cb4fb037bf6033b87d3c87ee917b2f686d309` from the official GitHub mirror
instead of the mutable GitLab-generated tarball. Integrity checking remains
mandatory; upgrading the pinned dependency requires reviewing the source and patch.

Linux CI pins vcpkg to `ba33ef1a2fb3c6519e819cd767bb8fd1677f1323`,
the dependency set validated with this toolchain. Update that pin only after
rebuilding both editions and checking their ELF runtime requirements.

## Precompiled dependency packs

Native builds restore the matching precompiled dependencies and Linux build tools from the separate dependency-packs repository. See [Dependency packs](DEPENDENCY_PACKS.md) for the version lock, producer workflow, compatibility checks and fallback behavior.

## Build ID overrides

The Build Game workflow stamps the same numeric `version_id` into every platform and edition before compiling or packaging. Timestamp-mode versions (3.0.1+) always use their shared UTC workflow creation timestamp in Unix epoch seconds (`BUILD_TIMESTAMP`); a different manual override is rejected. Locally the stamping script defaults to the current UTC time. For older versions, precedence is:

1. Optional `build_id_override` input when manually running Build Game (or the `BUILD_ID_OVERRIDE` environment variable when running the stamping script locally).
2. An exact version-name entry in `assets/config.json` under `build_id_overrides`.
3. The workflow run number supplied to `comp/set-build-id.py`.

`3.0.0 RC1` defaults to build ID **498**, RC2 to **499**, and final `3.0.0` to **500**. Valid IDs are integers from 1 through 2100000000. Workflow run numbers and release tag names are independent of game build IDs. Nightly pins and new weekly snapshots use workflow run/attempt order, not the greatest numerical game build ID. The desktop package updater permits the specific misnumbered 3.0.0 builds 567 and 568 to migrate to corrected build 500; other downgrades are still blocked.

Local example: `BUILD_ID_OVERRIDE=499 python3 comp/set-build-id.py 19`.

## Nightly publishing

Every successfully packaged platform/edition from a repository branch push or manual branch build advances its own nightly manifest if its workflow run/attempt is newer than the existing pin. This includes `develop`, `prerelease`, `nightly`, and `agent/**` builds, and manually built branches. Pull requests, forks, tags, failed builds and older workflow attempts cannot replace the nightly pin. The manifest records `source_branch`. Existing weekly prerelease snapshots continue to select only main/nightly source builds; manual stable and prerelease publication are unchanged.
