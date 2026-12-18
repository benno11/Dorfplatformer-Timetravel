# DFPKG 1 — incremental packages

From game version 3.0.0, desktop builds publish their ordinary installer/ZIP and a `df-package-index.json` (target-specific filename for a manual draft release). Each package is a concatenation of independent zlib-compressed files, grouped into SFX, music, images, code, menus, or other data. Large categories are split into multiple archives. The filename includes the target, edition, category and SHA-256 of the entire archive. The JSON index binds the version/build, platform/architecture, edition, package hashes/lengths and each file's name, uncompressed SHA-256, compressed-frame SHA-256, size, mode, compressed byte offset and length. The compressed-frame hash is an optional backward-compatible v1 field.

The updater retains verified complete .dfpkg archives in `<installation root>/packages/`, with adjacent .dfpkg.json metadata. It reuses identical archives by SHA-256 and copies hash-matched compressed frames from older archives to reconstruct changed packages; only missing ranges are downloaded. The completed archive is verified against its SHA-256 before extraction. Every decoded frame is hash-verified. Removed files are omitted from the new version. Version selection is changed atomically after reconstruction; user saves and the previous version are never rewritten.

Both launchers expose **Clean package cache**. This removes managed package archives and metadata for the selected installation (not game versions or saves) under the same exclusive lock as updates. An empty cache intentionally causes the next update to download the entire new package payload. Older installations without a retained cache likewise require an initial full package download. Windows full-installer installs and legacy ZIPs do not initially contain DFPKG archives. Cache files are retained across updates until cleanup.

If the CDN ignores Range, the updater downloads and verifies only affected archives. If an index is missing/unsupported or the old game predates 3.0.0, the full installer remains available. Corrupt or inconsistent packages abort rather than silently switching versions.

The format is used by the Windows sandbox updater, Windows WinUI launcher, and Linux launcher for Full and Lite x64 desktop builds (Windows also supports x86). Android/iOS still use their platform app packages. The Windows root bootstrapper is not replaced by a game-content delta; changes to the bootstrapper/uninstaller require a full installer. The Linux launcher is a separate downloadable archive, using Python and Tkinter.

Local smoke test:
`python3 -m unittest discover -s comp -p test_df_packages.py`

Manual cleanup: `python3 comp/df_packages.py clear-cache --root /path/to/installation` (or `df-package-updater.exe` on Windows).
