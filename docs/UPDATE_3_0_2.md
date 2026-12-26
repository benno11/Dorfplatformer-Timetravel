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

## Object handling and optional jump-cancellation fix

- Rebuild ordered object-type indices and stable layer rendering order only when the object list changes, not when objects move. Reuse platform collision and delta scratch storage; skip platform rider searches if the group is stationary. Compact all parallel object-state arrays in one stable pass after pickups/enemy removals, remapping active bumper impacts and end-sign references.
- Isolated local CPU benchmark (10,000 objects, 500 frames, median of five runs): stable render-order rebuild plus six type scans 65.7 → 0.28 µs/tick using cached indices; removing 500 objects by repeated vector erase 10.93 → 0.056 ms with stable compaction. These measurements exclude the rest of rendering, physics and cache rebuilds on actual object-list changes; they are not FPS results.
- Controls → **Fix Jump Cancellation** defaults off to preserve existing techniques. When enabled, jump release and short-hop gravity apply only to an input-initiated ascent, not springs, bumpers, knockback, coin-box hops or other external launches. Normal short jumps, swimming, buffered jumps and the deliberate tile-12 press-to-cancel action remain available. Track ascent origin across saves/replays and clear it on external impulses or when the ascent ends.
- The setting is persisted per player, available on all platforms and in Lite; this is a compatibility fix, not a 3.1.0 level experiment. No level version is changed by the option.

## Hardware graphics acceleration and GPU selection

- Choose an available accelerated SDL renderer for each OS (Direct3D, Metal, OpenGL/ES or Vulkan); require usable render targets, reject known software-backed adapters before trying other hardware backends, and report software rendering clearly if no accelerated renderer starts. Existing SDL renderer overrides remain supported.
- Display Settings reports the active renderer and GPU name when exposed by the driver. **Select Graphics GPU** is shown when selectable adapters are detected or the previously saved adapter is missing. Choices are saved on Apply and Restart, not while browsing; a missing adapter or failed renderer falls back safely.
- Vulkan-capable systems offer individually identified physical GPUs using device UUIDs when supported; the actual SDL Vulkan physical-device handle must match the requested adapter. Linux also offers Mesa PCI adapter preferences for compatible OpenGL drivers (including older Intel/AMD chips); respects an external DRI_PRIME override. When exact adapter selection is not exposed by the renderer, Windows and macOS offer supported GPU preferences rather than pretending to force an adapter. macOS exact Metal selection requires the SDL Metal external-device property; mobile devices normally remain automatic.
- Linux sandbox access to standard Vulkan/GLVND runtime files and specifically identified NVIDIA device nodes enables GPU acceleration without widening user-file access or altering existing data-execution protections.

## Slim FPS counter and boss teleport recovery

- The FPS counter is now a shared Slim UI panel on the title screen, scripted menus and gameplay, independent of HUD A/B experiments. It follows UI scale, edge padding, menu padding and available screen space; the gameplay panel avoids the pause control and shares the existing reduced-resolution blur. If only the counter needs a gameplay blur, refresh it at 10 Hz so the diagnostic does not require full-frame blur every render.
- Display Settings exposes the FPS counter without requiring a debugger, with update, render, or both metrics during gameplay. Menus show actual render FPS only. Existing debug/flat visibility settings remain readable and the new mode defaults to both. F6 toggles the gameplay counter for the current level.
- World 4 damage teleports and World 7 attack relocations use the current locked camera viewport (including camera exclusions), the full boss hitbox and tile/boss-barrier collisions. Random destinations in the preferred region are followed by a bounded search of the visible area. Never commit an invalid or off-screen destination; if there is no legal point, cancel the teleport. World 4 also rechecks the stationary flash position when the viewport or geometry changes.

## Unified menu frosted-glass buttons

- Replace the old generic button atlas/nine-grid in the unified menu experiment with a shared native rounded glass control. The button composites the scene blur only inside its rounded shape, overlays a flat translucent dark tint, and keeps text/icons and the focus outline crisp. Focused, destructive and disabled states retain distinct treatment; no layout or input hitboxes change.
- Apply the new surface to title tiles, scripted menus, sliders and scrollbars, quit/rating dialogs, the pause menu and editor controls. Slim gameplay touch controls that use the shared unified renderer inherit it; the original non-unified menu design is unchanged.
- Reuse one cached scene blur per screen (two contiguous reduced-resolution passes for the unified menu/editor button backdrop); no per-button render targets, atlas loading, or GPU readbacks. Fall back to a more opaque uniform rounded tint if blur is unavailable.

## Background-free unified interface

- Render the unified button material with one flat color and opacity per interaction state, without gradients. Keep the rounded scene-blur mask, crisp outlines and icons.
- Remove menu, dialog, editor sidebar and notification panel surfaces, together with the unified full-screen overlay dimming and background blur. Reuse an unmodified scene snapshot where a dialog must redraw its parent; only controls sample the frosted texture. Retain the original menu background artwork and legacy menu treatment outside the experiment.
- Slim gameplay HUD, intro labels and FPS counter have no panel backing; gauge and scroll tracks retain a thin outline and actual progress fill. The FPS counter no longer triggers a blur capture.

## Linux offline launcher and desktop installation

- Include the matching Full and Lite game build's complete DFPKG indexes and package archives beside the launcher, with no duplicate legacy ZIPs. Both editions can be installed from the bundle offline through the existing hash-verified, staged package installer.
- Deliver a portable x64 Python/Tk launcher runtime built against the same glibc 2.31 baseline as the game. Install per-user through `install.sh` with a standard application-menu entry and game icon; uninstall the launcher without touching games, caches in their installation directories, or save data. The game still uses native system graphics/audio/display drivers.
- Keep stable/pre-release/nightly online update verification separate from the bundled build selection. Never silently change the selected channel or downgrade an existing game.

## Before stable promotion

- Pass memory-policy and malformed-input tests, including the AddressSanitizer and UndefinedBehaviorSanitizer run in CI.
- Build and verify all supported platforms; exercise known-good bundled levels and saved progress.
- Smoke-test native Wayland and X11 on actual Linux sessions, including window creation, input, fullscreen and restart.
- Manually verify error UI and recovery after local, cached, downloaded and corrupt level failures.
- Publish manifests and stable release only after verification.
