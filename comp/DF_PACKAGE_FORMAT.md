# DFPKG 1 — incremental packages

From game version 3.0.0, desktop builds publish their ordinary installer/ZIP and a `df-package-index.json` (target-specific filename for a manual draft release). Each package is a concatenation of independent zlib-compressed files, grouped into SFX, music, images, code, menus, or other data. Large categories are split into multiple archives. The filename includes the target, edition, category and SHA-256 of the entire archive. The JSON index binds the version/build, platform/architecture, edition, package hashes/lengths and each file's name, uncompressed SHA-256, size, mode, compressed byte offset and length.

The updater hashes the local files, copies verified unchanged content into a new version folder and requests only contiguous ranges of changed file frames. If the CDN ignores Range, it downloads and verifies only the affected archives. Removed files are omitted from the new version. Every decoded frame is hash-verified. Version selection is changed atomically after reconstruction; user saves and the previous version are never rewritten. If an index is missing/unsupported or the old game predates 3.0.0, the full installer remains available. Corrupt or inconsistent packages abort rather than silently switching versions.

The format is used by the Windows sandbox updater, Windows WinUI launcher, and Linux launcher for Full and Lite x64 desktop builds (Windows also supports x86). Android/iOS still use their platform app packages. The Windows root bootstrapper is not replaced by a game-content delta; changes to the bootstrapper/uninstaller require a full installer. The Linux launcher is a separate downloadable archive, using Python and Tkinter.

Local smoke test:
`python3 -m unittest discover -s comp -p test_df_packages.py`
