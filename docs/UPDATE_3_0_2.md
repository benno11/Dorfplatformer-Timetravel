# Update 3.0.2 — development plan

Target stable release: **December 30, 2026**. This branch is for development and validation; the existing 3.0.1 stable channel remains unchanged until promotion.

## Initial changes

- Native SDL3 Wayland preference on Wayland sessions, with X11 support and fallback. Both backends are required in Linux packages. Explicit SDL_VIDEO_DRIVER overrides remain supported; SDL_VIDEODRIVER is accepted for older launch scripts.
- Transactional level parsing and initialization: separate candidate map, metadata and object storage; publish only after validation. Reject size, allocation, index, dimension and coordinate violations, malformed input, and excessively nested JSON.
- Limits: 32 MiB source, 4 MiB JSON, 4,194,304 grid cells, 4,096 tiles per axis, 200,000 objects, and finite object coordinates within the supported range. These are conservative working limits, not a proof of absence of memory corruption.
- Failed level loads stop gameplay initialization/restarts/transitions, show a specific error, and return to level selection without autosaving partially initialized data.

## Before stable promotion

- Pass memory-policy and malformed-input tests, including the AddressSanitizer and UndefinedBehaviorSanitizer run in CI.
- Build and verify all supported platforms; exercise known-good bundled levels and saved progress.
- Smoke-test native Wayland and X11 on actual Linux sessions, including window creation, input, fullscreen and restart.
- Manually verify error UI and recovery after local, cached, downloaded and corrupt level failures.
- Publish manifests and stable release only after verification.
