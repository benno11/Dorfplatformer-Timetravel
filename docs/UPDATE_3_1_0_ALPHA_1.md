# Update 3.1.0 Alpha 1 — development

## Advanced audio settings
Settings → Audio → Advanced Audio Settings stages quality presets separately from live volume controls. Apply reloads the audio backend in the current game session, accepts only supported preset values, and persists the applied profile. Leaving the menu without applying discards the draft. Reset to Defaults stages the default profile rather than reloading immediately.

SDL3_mixer (Windows, Linux, macOS and iOS): selectable requested sample rate, PCM depth, mono/stereo, device buffer frames and maximum simultaneous effects. SDL and the OS may negotiate different physical-device formats and buffer sizes. Apply reports the current negotiated audio device format. Higher rates cannot restore information absent from the source audio. Android keeps its existing MediaPlayer streaming backend: the simultaneous sound-effect limit is adjustable; the system manages PCM output format and buffer size.

The reload shuts down existing tracks and waits for pending asset work, reopens the existing backend, restores volumes, pause/background policy, looping and menu/level music. In-flight effects stop and music can restart from its beginning. Failed opens restore the preceding settings; if rollback also fails, audio is unavailable and the game remains usable. Unsuccessful quality requests are not saved.

Defaults match the previous requested 44.1 kHz, 16-bit stereo configuration; a 2048-frame buffer is now explicitly requested, with 32 simultaneous effects on native audio and 8 on Android. Stored invalid presets fall back to their defaults.

Stable 3.0.2 update manifests remain unchanged.
