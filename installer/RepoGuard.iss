#ifndef Payload
  #error Specify /DPayload with the staged RepoGuard files
#endif
#ifndef ArtifactDir
  #error Specify /DArtifactDir with the release output directory
#endif
#ifndef Version
  #define Version "1.0.4"
#endif
#ifndef SetupName
  #define SetupName "RepoGuard-v" + Version + "-Setup-x64"
#endif
#ifdef InstallerTest
  #define Product "RepoGuard Installer Test"
  #define PackageId "RepoGuardInstallerTest-5C37F162-8027-4003-9193-5301B78E7E81"
#else
  #define Product "RepoGuard"
  #define PackageId "RepoGuard-9F3F9902-E165-42A5-ABAF-34397B88C31F"
#endif

[Setup]
AppId={#PackageId}
AppName={#Product}
AppPublisher=RepoGuard contributors
AppVersion={#Version}
VersionInfoVersion={#Version}
DefaultDirName={localappdata}\Programs\{#Product}
DefaultGroupName={#Product}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
SetupArchitecture=x64
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0.22000
WizardStyle=modern
UninstallDisplayIcon={app}\RepoGuard.exe
Uninstallable=yes
#ifndef InstallerTest
AppMutex=Local\RepoGuard.Application
#endif
RestartApplications=no
UsePreviousTasks=no
Compression=lzma2
SolidCompression=yes
OutputDir={#ArtifactDir}
OutputBaseFilename={#SetupName}
LicenseFile={#Payload}\LICENSE

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "czech"; MessagesFile: "compiler:Languages\Czech.isl"

[CustomMessages]
english.StartAtLogin=Start RepoGuard at Windows sign-in
czech.StartAtLogin=Spouštět RepoGuard při přihlášení do Windows
english.PurgeData=Also remove RepoGuard settings, baselines, launch history and the saved GitHub token?
czech.PurgeData=Odstranit také nastavení, výchozí stavy, historii spouštění a uložený token GitHubu?
english.PurgeError=RepoGuard could not remove all user data. Close RepoGuard and try again.
czech.PurgeError=RepoGuard nemohl odstranit všechna svá uživatelská data. Ukončete RepoGuard a zkuste to znovu.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
#ifndef InstallerTest
Name: "login"; Description: "{cm:StartAtLogin}"; Flags: unchecked
#endif

[Files]
Source: "{#Payload}\RepoGuard.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Payload}\rules.tsv"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Payload}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Payload}\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Payload}\README.cs.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Payload}\THIRD-PARTY-NOTICES.txt"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#Product}"; Filename: "{app}\RepoGuard.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\{#Product}"; Filename: "{app}\RepoGuard.exe"; WorkingDir: "{app}"; Tasks: desktopicon

#ifndef InstallerTest
[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "RepoGuard"; ValueData: """{app}\RepoGuard.exe"" --tray"; Tasks: login

[Run]
Filename: "{app}\RepoGuard.exe"; Description: "{cm:LaunchProgram,RepoGuard}"; Flags: nowait postinstall skipifsilent

[Code]
const
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';

procedure CurUninstallStepChanged(Step: TUninstallStep);
var
  Value, App: String;
  Code: Integer;
begin
  if Step <> usUninstall then
    Exit;
  App := ExpandConstant('{app}\RepoGuard.exe');
  if RegQueryStringValue(HKCU, RunKey, 'RepoGuard', Value) then
    if CompareText(Value, '"' + App + '" --tray') = 0 then
      RegDeleteValue(HKCU, RunKey, 'RepoGuard');
  if not UninstallSilent then
    if MsgBox(CustomMessage('PurgeData'), mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      if not Exec(App, '--remove-data', '', SW_HIDE, ewWaitUntilTerminated, Code) or (Code <> 0) then
        MsgBox(CustomMessage('PurgeError'), mbError, MB_OK);
end;
#endif
