; Open-Shell Zero-Dependency C/C++ Unified Installer (Inno Setup 6)
; Bundles x64 (Windows 7-11) and x86 (Windows XP SP3 - Windows 11) binaries,
; OpenShellMftSvc LocalSystem NTFS $MFT Service, built-in C17 Taskbar Plugin DLLs,
; and upstream Open-Shell skin assets.

#define MyAppName      "Open-Shell Zero"
#define MyAppVersion   "5.0.0"
#define MyAppPublisher "testednation / Open-Shell Zero"
#define MyAppURL       "https://github.com/testednation/Open-Shell-Menu"
#define MyAppExeName   "OpenShellMenu.exe"

[Setup]
AppId={{8D4F5B21-7C39-4E8B-9F12-0A5E6C9D8B31}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
DefaultDirName={autopf}\OpenShellZero
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
LicenseFile=..\LICENSE
OutputDir=..\dist
OutputBaseFilename=OpenShellZero-{#MyAppVersion}-Setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible x86compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=5.1sp3
PrivilegesRequired=admin

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Components]
Name: "core";    Description: "Open-Shell Start Menu (Classic, XP Luna, Win7 Aero, Win11 Fluent) + MFT CLI"; Types: full compact custom; Flags: fixed
Name: "mftsvc";  Description: "Local NTFS $MFT & USN Instant Search Service (LocalSystem, Everything-style)"; Types: full
Name: "plugins"; Description: "Taskbar Plugins (Live CPU/RAM Sparkline + Seconds Clock & MFT Quick Search)"; Types: full
Name: "skins";   Description: "Classic & Aero Skin Assets (Src\Skins)"; Types: full

[Tasks]
Name: "autostart"; Description: "Start Open-Shell automatically when Windows starts"; GroupDescription: "Startup:"
Name: "desktopicon"; Description: "Create a desktop shortcut for Open-Shell Settings"; GroupDescription: "Shortcuts:"; Flags: unchecked

[Files]
; --- 64-bit Windows binaries ---
Source: "..\build-win64\OpenShellMenu.exe";     DestDir: "{app}"; Components: core; Check: Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win64\OpenShellHook.dll";     DestDir: "{app}"; Components: core; Check: Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win64\OpenShellSearch.exe";   DestDir: "{app}"; Components: core; Check: Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win64\OpenShellMftSvc.exe";   DestDir: "{app}"; Components: mftsvc; Check: Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win64\Plugins\OpenShellPlugin_SysMon.dll";      DestDir: "{app}\Plugins"; Components: plugins; Check: Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win64\Plugins\OpenShellPlugin_QuickSearch.dll"; DestDir: "{app}\Plugins"; Components: plugins; Check: Is64BitInstallMode; Flags: ignoreversion

; --- 32-bit Windows (XP SP3 -> Win11 x86) binaries ---
Source: "..\build-win32\OpenShellMenu.exe";     DestDir: "{app}"; Components: core; Check: not Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win32\OpenShellHook.dll";     DestDir: "{app}"; Components: core; Check: not Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win32\OpenShellSearch.exe";   DestDir: "{app}"; Components: core; Check: not Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win32\OpenShellMftSvc.exe";   DestDir: "{app}"; Components: mftsvc; Check: not Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win32\Plugins\OpenShellPlugin_SysMon.dll";      DestDir: "{app}\Plugins"; Components: plugins; Check: not Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win32\Plugins\OpenShellPlugin_QuickSearch.dll"; DestDir: "{app}\Plugins"; Components: plugins; Check: not Is64BitInstallMode; Flags: ignoreversion

; --- Authentic Open-Shell Skins ---
Source: "..\Src\Skins\*"; DestDir: "{app}\Skins"; Components: skins; Flags: ignoreversion recursesubdirs createallsubdirs

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "OpenShellZero"; ValueData: """{app}\{#MyAppExeName}"""; Tasks: autostart; Flags: uninsdeletevalue

[Icons]
Name: "{group}\Open-Shell Start Menu"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\Open-Shell Settings";   Filename: "{app}\{#MyAppExeName}"; Parameters: "-settings"
Name: "{group}\Uninstall {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Open-Shell Settings"; Filename: "{app}\{#MyAppExeName}"; Parameters: "-settings"; Tasks: desktopicon

[Run]
Filename: "{app}\OpenShellMftSvc.exe"; Parameters: "--install"; Components: mftsvc; Flags: runhidden waituntilterminated; StatusMsg: "Installing and starting NTFS $MFT Search Service..."
Filename: "{app}\{#MyAppExeName}"; Description: "Launch Open-Shell Start Menu now"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{app}\{#MyAppExeName}"; Parameters: "-exit"; Flags: runhidden; RunOnceId: "StopOpenShellMenu"
Filename: "{app}\OpenShellMftSvc.exe"; Parameters: "--uninstall"; Flags: runhidden waituntilterminated; RunOnceId: "UninstallMftSvc"
