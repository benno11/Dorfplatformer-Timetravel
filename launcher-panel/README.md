# Dorfplatformer Timetravel Launcher (WinUI 3)

An independent, per-user Windows application for Full and Lite, with a separate
Start menu entry, installer and uninstaller. It manages game installations while
keeping the native df-launcher.exe bootstrapper. Windows 10 1809 or later is
required; x64 and x86 packages are built separately. The application window,
executable and installer reuse the game's icon.ico. Existing installations and
preferences are preserved by keeping the original installer AppId, executable
filename and settings location.

- Detects each edition using its existing Inno Setup uninstall registration and
  standard installation directories. Browse to a custom versioned installation
  if detection fails. Versioned installations contain df-launcher.exe and
  versions/<build>/platformer.exe.
- Lists numeric installed build IDs with labels and changes current_version.txt
  atomically. Launching delegates to the original launcher using --version-id.
- Reads/writes the same per-edition SDL roaming preference update-channel.txt
  as the game updater. The native picker and tray remain unchanged.
- Missing installations are handled without installing or deleting game files.
  Only numeric version directories are supported by this first panel version.

Use the Build Dorfplatformer Timetravel Launcher Actions workflow to obtain a
standalone installer without building the game. The regular game CI also
attaches both installers to the game draft release. Uninstalling the panel
removes its own program, not the games or their preferences.

Local development on Windows:
```powershell
dotnet run --project launcher-panel-tests/LauncherPanel.Tests.csproj
msbuild launcher-panel/LauncherPanel.csproj /restore /t:Publish /p:Configuration=Release /p:Platform=x64 /p:RuntimeIdentifier=win-x64
```

The WinUI application is unpackaged and self-contained, including .NET and
Windows App SDK runtime files. Build CI uses the existing Inno Setup tooling.

## RC2 installation manager

The native df-launcher.exe is now a UI-free bootstrapper. It launches the
configured build, or the latest installed build if the default is missing.
Explicit --version-id requests fail if the build is missing. Legacy --tray
shortcuts still work, but the normal launcher no longer starts the tray.

The WinUI application can check each edition's stable/prerelease/nightly
manifest, download a matching official Windows x86/x64 installer, verify its
published GitHub SHA-256 digest and size, install it without starting the
game, select a default and remove individual older numeric builds. Stable Lite
is only offered if its own official manifest is published. Use the edition's
registered uninstaller for the last version. Install and removal operations
require both games and any tray/updater processes to be closed. Existing
install roots are reused; fresh installs use the standard per-user location.
The current Inno application IDs support one registered installation per edition.

The save override is per edition. Selecting a parent creates a dedicated
DorfplatformerTimetravel or DorfplatformerTimetravelLite child directory.
No existing saves are migrated or removed. The Windows sandbox broker reads
the override and keeps its AppContainer and path checks; the game's regular
per-edition preferences remain accessible. Older game binaries that predate
RC2 will not honor this override.

## Channel availability validation

Select the edition, channel and architecture, then use **Validate and save channel**. The launcher checks the official manifest, matching platform and edition, published release, installer identity, size and SHA-256 metadata before saving the setting. Check for updates and Install / update use the same validation. Missing channels are reported separately from invalid metadata and temporary connectivity problems; failed validation never overwrites the previously saved channel. The check is bounded to 25 seconds and does not download the installer. Actual downloads still verify their size and SHA-256.
