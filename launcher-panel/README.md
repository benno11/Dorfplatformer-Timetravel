# Launcher configuration panel (WinUI 3)

An independent, per-user Windows application for Full and Lite, with separate
Start menu entry, installer and uninstaller. It does not replace df-launcher.exe,
copy game assets, modify saves, or install either game edition. Windows 10
1809 or later is required; x64 and x86 packages are built separately.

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

Use the Build launcher configuration panel Actions workflow to obtain a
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
