; Vicarius Inno Setup 6 Installer Script

#define MyAppName "Vicarius"
#define MyAppVersion "1.0.0"
#define MyAppPublisher "Vicarius"
#define MyAppExeName "Vicarius.exe"

[Setup]
AppId={{8E3F6B4A-2D9C-4B7A-9F1E-4C8A2D5E7B10}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
PrivilegesRequiredOverridesAllowed=dialog
OutputDir=..\dist
OutputBaseFilename=Vicarius-Setup-v{#MyAppVersion}
SetupIconFile=..\assets\vicarius.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
AppMutex=Vicarius_SingleInstance_Mutex
CloseApplications=force
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
DisableProgramGroupPage=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "startup"; Description: "Launch {#MyAppName} automatically at Windows startup"; GroupDescription: "Startup:"

[Files]
Source: "..\build\{#MyAppExeName}"; DestDir: "{app}"; Flags: ignoreversion
#if FileExists("..\README.md")
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion
#endif
Source: "..\assets\fonts\OFL.txt"; DestDir: "{app}"; DestName: "Agdasima-OFL-License.txt"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "{#MyAppName}"; ValueData: """{app}\{#MyAppExeName}"" --minimized"; Flags: uninsdeletevalue; Tasks: startup

[UninstallRun]
Filename: "{sys}\reg.exe"; Parameters: "delete ""HKCU\Software\Microsoft\Windows\CurrentVersion\Run"" /v ""{#MyAppName}"" /f"; Flags: runhidden; RunOnceId: "RemoveVicariusStartup"

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent
