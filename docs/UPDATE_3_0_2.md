# Update 3.0.2 — development plan

Target stable release: **December 30, 2026**. This branch is for development and validation; the existing 3.0.1 stable channel remains unchanged until promotion.

## Initial changes

- Native SDL3 Wayland preference on Wayland sessions, with X11 support and fallback. Both backends are required in Linux packages. Explicit SDL_VIDEO_DRIVER overrides remain supported; SDL_VIDEODRIVER is accepted for older launch scripts.
- Transactional level parsing and initialization: separate candidate map, metadata and object storage; publish only after validation. Reject size, allocation, index, dimension and coordinate violations, malformed input, and excessively nested JSON.
- Limits: 32 MiB source, 4 MiB JSON, 4,194,304 grid cells, 4,096 tiles per axis, 200,000 objects, and finite object coordinates within the supported range. These are conservative working limits, not a proof of absence of memory corruption.
- Failed level loads stop gameplay initialization/restarts/transitions, show a specific error, and return to level selection without autosaving partially initialized data.

## Rendering optimization

- Scope SDL tile sampling and scale to the drawing pass instead of every tile; keep rotated frames, clipping, wrap order, and pixel snapping.
- Reuse the generated terrain atlas between level loads (rebuild after graphics reset or asset unload).
- Stable, linear-time object layer ordering with reusable index storage; single-threaded hitbox collection reuses the existing buffers.

Local CPU/synthetic measurements (not frame-rate measurements), three rounds at fixed workload:

| Workload | Before | After |
| --- | ---: | ---: |
| 240 normal tiles, one atlas, state writes | 960 | 4 |
| 240 mixed/rotated tiles, two atlases, state writes | 864 | 166 |
| 10,000 mixed-layer objects, median CPU | 302 µs | 23 µs |
| 920 debug viewport cells, median CPU | 311 µs | 1.24 µs |

Tile command capture matched the prior implementation for all eight combinations of clip, viewport, and mixed frames. Real SDL software-renderer pixel tests run with the full Linux build; end-to-end performance still requires device profiling.

## x86 / AMD64 data-execution protection

- Verify CPU/OS NX support and actual stack, heap and writable static-data mappings before startup. Refuse startup if the required protection cannot be verified.
- Windows x86 forces permanent DEP, requests disabled ATL thunk emulation, and enables DEP at restricted child creation. Windows x64 uses mandatory DEP. The broker verifies protection before reading the matching executable/DLL.
- Linux x86/x64 disables READ_IMPLIES_EXEC, locks the personality, and rejects new writable/executable mappings via a thread-synchronized seccomp filter (mmap/mmap2, mprotect, pkey_mprotect and executable SysV shared-memory attachment). Ordinary RX mappings and deliberate W-to-RX transitions remain available for graphics drivers.
- Android x86/x64 and Intel macOS verify native data mappings using OS facilities; their platform runtime retains responsibility for legitimate JIT/code mappings. No process-wide dynamic-code prohibition is imposed on ART or Windows/macOS graphics runtimes.
- Scoped level input buffers, including local, HTTP and JNI reads, are checked across their complete address range before parsing. Unexpected executable/unverifiable data pages are treated as a level memory error.
- ELF outputs explicitly request a non-executable stack and separate executable code segments on x86/x64. CI rejects PE images without NX_COMPAT, executable PE data sections, and ELF executable stacks or writable/executable load segments. Android audits every packaged x86/x64 native library, and requires both game ABIs.

This is defense in depth, not a proof against arbitrary native-code execution or all memory corruption. Native executable modules and legitimate dynamic code still need executable pages. Linux W^X blocks simultaneous writable/executable mappings, but does not prohibit deliberate W-to-RX transitions; platform graphics and real Android devices must be tested before promotion.

## Level-scoped gameplay experiments (target 3.1.0)

- Level Editor → Level Config → **Use in-development features** defaults off. Enabling it requires game version 3.1.0 and saves the level as DFLVL5 with the explicit opt-in and required version. The current development builds can load these files; older builds cannot silently interpret them as ordinary levels.
- Existing levels and newly created levels with the setting off retain DFLVL4 and their previous compatibility. Changing the format backs up the source on save and invalidates level verification. Disabling the setting returns the current experimental format to DFLVL4; no experimental-only gameplay objects exist yet.
- Gate every new experimental mechanic, editor palette entry, and runtime object behavior on `LevelAllowsInDevelopmentFeatures(meta)` (the loaded level's metadata). Never use player-wide A/B assignments for gameplay rules. For future mechanics, block downgrade while experimental-only objects/tiles remain and reject those IDs on ordinary levels.
- The parser rejects unsupported versions, duplicate/mismatched opt-in metadata, and experimental markers on ordinary/legacy payloads without exposing partially loaded data. The game itself remains 3.0.2; the 3.1.0 target is centralized in LevelLoader.h. On promotion, retain the ability to load existing 3.1.0 levels when introducing a subsequent experimental format.
- Online level text retains the format and metadata through existing upload/download; server compatibility continues to use the compiled build ID, not the semantic target version. A compatible build is required to play an experimental level.

## Before stable promotion

- Pass memory-policy and malformed-input tests, including the AddressSanitizer and UndefinedBehaviorSanitizer run in CI.
- Build and verify all supported platforms; exercise known-good bundled levels and saved progress.
- Smoke-test native Wayland and X11 on actual Linux sessions, including window creation, input, fullscreen and restart.
- Manually verify error UI and recovery after local, cached, downloaded and corrupt level failures.
- Publish manifests and stable release only after verification.
