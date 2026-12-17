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

## Independent launcher build number

The launcher's build ID is the UTC build date and time to the minute:
`YYYYMMDDHHmm` (for example, `202612170905`). It is generated once per CI
run, shared by x86 and x64, and displayed in the launcher, executable's
product version, installer and Windows Installed Apps. It is not the game's
version ID, and the game build ID override has no effect on the launcher.
The game's native UI-free bootstrapper still belongs to the game package.

Windows requires a four-part numeric file version, so the example above is
represented as `2026.12.17.0905` (the numeric revision may display as `905`).
Local MSBuild publishes generate a UTC ID automatically; CI supplies
`/p:LauncherBuildId=202612170905` to reproduce a particular minute.
When packaging a local publish with Inno Setup, pass both
`/DPanelBuildId=202612170905` and `/DPanelVersion=2026.12.17.0905` using the
actual ID of the published executable. Builds within the same UTC minute
intentionally share one ID.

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

## Updating the launcher itself

The header checks the separate launcher update feed at startup. Click
**Update launcher** to check again and confirm downloading a newer timestamped
build. The updater chooses the current launcher's process architecture (not
the selected game architecture), checks the official GitHub release metadata,
verifies the installer's byte size, SHA-256 and embedded build number, then
starts the standalone launcher installer. The launcher closes, Setup waits for
its running-process mutex, replaces only the launcher installation and opens
the updated launcher. It does not update, launch, or close either game edition.

Only the official installed launcher supports this operation. Development and
portable copies can still be updated by installing manually. Old versions
without this updater need one manual upgrade to a self-updater-enabled build.

The main-branch CI publishes the independent `launcher-updates` GitHub release
only when both x86 and x64 installers pass their build checks. The manifest is
uploaded after the build-qualified installer assets. A slower, older run
cannot move the feed backwards, and the previous build is retained for
downloads already in progress. This feed is independent of the game's Stable,
Prerelease and Nightly channels and never becomes the game's latest release.
