# Dependency packs

The separate [dependency packs repository](https://github.com/Benno111/Dorfplatformer-timetravel-dependencie-packs)
builds and publishes native dependencies, without compiling game code or using signing keys.
Windows x86/x64, Linux x64 (glibc 2.31), iOS ARM64 (iOS 15+), and all four Android ABIs
use the same pack for Full and Lite.

- `comp/dependency-pack-lock.json` pins the dependency recipes, vcpkg commits, Android
  ABI set and iOS deployment target. Windows and iOS use the vcpkg commit from successful build 619.
- A pack tag is derived from platform, recipe, relevant compatibility/triplet files, and
  compiler/SDK identity. Android additionally uses the Git tree identity of its precompiled SDL prefix.
  Editing game source or changing a game version alone does not invalidate a dependency pack.
- The producer uploads a checksum manifest and archive to an immutable release tag in the pack repository.
  The game restores a matching archive only after validating identity, size, SHA-256, and entry paths.
- Packages are extracted to vcpkg's ABI-indexed binary cache, so vcpkg can relocate and validate the
  compiled package for the actual compiler and build options. It compiles only missing or incompatible
  packages. Windows' existing bundled SDL3_mixer remains a precompiled dependency.
- Linux also restores the checksum-verified Autoconf, Python and CMake installation built inside
  Ubuntu 20.04. It still runs the original glibc and NX checks. Android restores all four existing
  SDL-family precompiled prefixes to a separate directory and always rebuilds the actual game library.
- A missing release or temporary manifest download failure falls back to normal dependency installation
  (the checked-in Android binaries remain the offline fallback). A mismatched/corrupt pack is rejected.
  GitHub Actions also caches successful local fallback compiled packages under the same dependency key.

## Updating dependencies

1. Modify the dependency lock or required compatibility recipes, not game version.
2. Commit the changes to the game repository.
3. In the dependency repository's **Build dependency packs** workflow, run a manual build with the
   full game commit SHA (or use the default pinned recipe). Only missing matching tags are published.
4. Build the game normally. Full and Lite restore the packs automatically.

No stable or nightly game release is created by the dependency producer.
