#ifndef PanelArch
  #define PanelArch "x64"
#endif
#ifndef PanelVersion
  #define PanelVersion "3.0.0.499"
#endif
[Setup]
AppId={{4C4EA40C-4477-44A1-8C45-FFCD7FFB892B}
AppName=Dorfplatformer Launcher Configuration
AppVersion={#PanelVersion}
AppPublisher=Benno111
DefaultDirName={localappdata}\Programs\Dorfplatformer Launcher Configuration
DefaultGroupName=Dorfplatformer Launcher Configuration
PrivilegesRequired=lowest
MinVersion=10.0.17763
#if PanelArch == "x64"
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#endif
UninstallDisplayIcon={app}\DFLauncherPanel.exe
OutputDir=..\dist\launcher-panel\installer
OutputBaseFilename=df-launcher-panel-{#PanelArch}-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
[Files]
Source: "..\dist\launcher-panel\publish\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
[Icons]
Name: "{group}\Dorfplatformer Launcher Configuration"; Filename: "{app}\DFLauncherPanel.exe"; WorkingDir: "{app}"
[Run]
Filename: "{app}\DFLauncherPanel.exe"; Description: "Open launcher configuration"; Flags: nowait postinstall skipifsilent
