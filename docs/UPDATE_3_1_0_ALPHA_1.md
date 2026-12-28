# Update 3.1.0 Alpha 1 — development

## Advanced audio settings
Settings → Audio → Advanced Audio Settings stages quality presets separately from live volume controls. Apply reloads the audio backend in the current game session, accepts only supported preset values, and persists the applied profile. Leaving the menu without applying discards the draft. Reset to Defaults stages the default profile rather than reloading immediately.

SDL3_mixer (Windows, Linux, macOS and iOS): selectable requested sample rate, PCM depth, mono/stereo, device buffer frames and maximum simultaneous effects. SDL and the OS may negotiate different physical-device formats and buffer sizes. Apply reports the current negotiated audio device format. Higher rates cannot restore information absent from the source audio. Android keeps its existing MediaPlayer streaming backend: the simultaneous sound-effect limit is adjustable; the system manages PCM output format and buffer size.

The reload shuts down existing tracks and waits for pending asset work, reopens the existing backend, restores volumes, pause/background policy, looping and menu/level music. In-flight effects stop and music can restart from its beginning. Failed opens restore the preceding settings; if rollback also fails, audio is unavailable and the game remains usable. Unsuccessful quality requests are not saved.

Defaults match the previous requested 44.1 kHz, 16-bit stereo configuration; a 2048-frame buffer is now explicitly requested, with 32 simultaneous effects on native audio and 8 on Android. Stored invalid presets fall back to their defaults.

## Experimental deadline-based partial frames (feature ID 8)

In Settings → General → A/B Experiments, set **Deadline-based partial frames** to Force On and restart. It is off by default (0% automatic allocation), and the global experiment disable and Force Off override work as usual.

Each ordinary gameplay frame starts with a cleared world target and a work deadline derived from Render FPS. Unlimited uses a 60 FPS work budget without capping the normal render scheduler. Up to 2 ms (one eighth of the interval) is reserved for final composition and essential touch controls. At a missed checkpoint, remaining optional background, tile, object, character, water, particle and HUD work is skipped. Existing queued work is presented once instead of waiting for all scene details; the next frame starts fresh. Missing visuals do not change collision, physics or input. Menus, transitions, replays and debug rendering retain their full path. The touch controls remain available with a plain skin on truncated frames.

This is a cooperative CPU submission budget, not a way to interrupt GPU work already submitted to SDL. A long indivisible draw/upload, GPU/compositor stall or VSync can still delay presentation. Missing objects or HUD details and visual flicker are expected when time runs out. Disable the experiment for the normal complete-frame path.

## Slim menu background layers

A Slim menu script can declare `background_menu <provider>` to display a prepared
render-only menu from its frontend context. Quick Launch declares `background_menu title`;
the full title screen is drawn underneath its slide-up sheet, using the same assets,
layout and live parallax as the interactive title. The background layer updates at
10 Hz and never receives input, focus, hover/press sounds or its own event loop.
The title stays prepared in memory and becomes visible again when returning to
Quick Launch or closing the sheet. Navigating into any other menu drops the title
controls immediately and restores the normal title scenery; only a menu that
explicitly selects a registered provider can display that layer. Background labels
are composited into the canvas rather than drawn over the foreground at native resolution.

Stable 3.0.3 update manifests remain unchanged.
