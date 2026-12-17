#ifndef PanelArch
  #define PanelArch "x64"
#endif
#ifndef PanelBuildId
  #error "PanelBuildId (YYYYMMDDHHmm UTC) must match the published launcher."
#endif
#ifndef PanelVersion
  #error "PanelVersion (YYYY.MM.DD.HHmm) must match the published launcher."
#endif
[Setup]
AppId={{4C4EA40C-4477-44A1-8C45-FFCD7FFB892B}
AppName=Dorfplatformer Timetravel Launcher
AppVersion={#PanelBuildId}
VersionInfoVersion={#PanelVersion}
VersionInfoProductTextVersion={#PanelBuildId}
AppPublisher=Benno111
DefaultDirName={localappdata}\Programs\Dorfplatformer Timetravel Launcher
DefaultGroupName=Dorfplatformer Timetravel Launcher
UsePreviousGroup=no
SetupIconFile=..\icon.ico
PrivilegesRequired=lowest
CloseApplications=yes
RestartApplications=no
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
[InstallDelete]
; Remove only the previous default shortcut; retain the existing AppId and install.
Type: files; Name: "{userprograms}\Dorfplatformer Launcher Configuration\Dorfplatformer Launcher Configuration.lnk"
Type: dirifempty; Name: "{userprograms}\Dorfplatformer Launcher Configuration"
[Icons]
Name: "{group}\Dorfplatformer Timetravel Launcher"; Filename: "{app}\DFLauncherPanel.exe"; WorkingDir: "{app}"; IconFilename: "{app}\launcher.ico"
[Run]
Filename: "{app}\DFLauncherPanel.exe"; Description: "Open Dorfplatformer Timetravel Launcher"; Flags: nowait postinstall skipifsilent; Check: not IsLauncherSelfUpdate
Filename: "{app}\DFLauncherPanel.exe"; WorkingDir: "{app}"; Flags: nowait skipifdoesntexist runasoriginaluser; Check: IsLauncherSelfUpdate

[Code]
function IsLauncherSelfUpdate: Boolean;
begin
  Result := ExpandConstant('{param:LAUNCHERSELFUPDATE|0}') = '1';
end;

function InitializeSetup: Boolean;
var
  Attempts: Integer;
begin
  Result := True;
  if not IsLauncherSelfUpdate then Exit;
  { The panel starts Setup then closes. Never replace files until it exits. }
  Attempts := 0;
  while CheckForMutexes('Local\DFLauncherPanelRunning') and (Attempts < 300) do
  begin
    Sleep(100);
    Attempts := Attempts + 1;
  end;
  if CheckForMutexes('Local\DFLauncherPanelRunning') then
  begin
    MsgBox('Close all launcher windows, then try the launcher update again.', mbError, MB_OK);
    Result := False;
  end;
end;
