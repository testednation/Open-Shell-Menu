; UltraShell Zero-Dependency C/C++ Unified Installer (Inno Setup 6)
; Bundles x64 (Windows 7-11) and x86 (Windows XP SP3 - Windows 11) binaries,
; UltraShellMftSvc LocalSystem NTFS $MFT Service, built-in C17 Taskbar Plugin DLLs,
; and upstream Open-Shell skin assets.

#define MyAppName      "UltraShell"
#define MyAppVersion   "6.1.0"
#define MyAppPublisher "testednation / UltraShell"
#define MyAppURL       "https://github.com/testednation/Open-Shell-Menu"
#define MyAppExeName   "UltraShellMenu.exe"

[Setup]
AppId={{8D4F5B21-7C39-4E8B-9F12-0A5E6C9D8B31}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
DefaultDirName={autopf}\UltraShell
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
LicenseFile=..\LICENSE
OutputDir=..\dist
OutputBaseFilename=UltraShell-{#MyAppVersion}-Setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible x86compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=6.1sp1
PrivilegesRequired=admin
; Open-Shell #138: Allow Per-User ("Install for me only") non-admin installation
PrivilegesRequiredOverridesAllowed=dialog

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Components]
Name: "core";    Description: "UltraShell v6.0 Omni (Command Palette, Storage Radar, Rescue Suite, PowerToys, Independent Shell, 13 Widgets & MFT)"; Types: full compact custom; Flags: fixed
Name: "mftsvc";  Description: "Local NTFS $MFT & USN Instant Search Service (LocalSystem, requires Admin)"; Types: full
Name: "plugins"; Description: "Taskbar Plugins (OpenDeck Launcher, Virtual Desktops Pager, Live RSS Ticker, SysMon & QuickSearch)"; Types: full
Name: "skins";   Description: "Classic & Aero Skin Assets (Src\Skins)"; Types: full

[Tasks]
Name: "autostart"; Description: "Start UltraShell automatically when Windows starts"; GroupDescription: "Startup:"
Name: "desktopicon"; Description: "Create a desktop shortcut for UltraShell Settings"; GroupDescription: "Shortcuts:"; Flags: unchecked

[Files]
; --- 64-bit Windows binaries ---
Source: "..\build-win64\UltraShellMenu.exe";     DestDir: "{app}"; Components: core; Check: Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win64\UltraShellHook.dll";     DestDir: "{app}"; Components: core; Check: Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win64\UltraShellSearch.exe";   DestDir: "{app}"; Components: core; Check: Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win64\UltraShellMftSvc.exe";   DestDir: "{app}"; Components: mftsvc; Check: Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win64\Plugins\UltraShellPlugin_SysMon.dll";      DestDir: "{app}\Plugins"; Components: plugins; Check: Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win64\Plugins\UltraShellPlugin_QuickSearch.dll"; DestDir: "{app}\Plugins"; Components: plugins; Check: Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win64\Plugins\UltraShellPlugin_Desktops.dll";    DestDir: "{app}\Plugins"; Components: plugins; Check: Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win64\Plugins\UltraShellPlugin_RssTicker.dll";   DestDir: "{app}\Plugins"; Components: plugins; Check: Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win64\Plugins\UltraShellPlugin_Dashboard.dll";   DestDir: "{app}\Plugins"; Components: plugins; Check: Is64BitInstallMode; Flags: ignoreversion

; --- 32-bit Windows (XP SP3 -> Win11 x86) binaries ---
Source: "..\build-win32\UltraShellMenu.exe";     DestDir: "{app}"; Components: core; Check: not Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win32\UltraShellHook.dll";     DestDir: "{app}"; Components: core; Check: not Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win32\UltraShellSearch.exe";   DestDir: "{app}"; Components: core; Check: not Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win32\UltraShellMftSvc.exe";   DestDir: "{app}"; Components: mftsvc; Check: not Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win32\Plugins\UltraShellPlugin_SysMon.dll";      DestDir: "{app}\Plugins"; Components: plugins; Check: not Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win32\Plugins\UltraShellPlugin_QuickSearch.dll"; DestDir: "{app}\Plugins"; Components: plugins; Check: not Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win32\Plugins\UltraShellPlugin_Desktops.dll";    DestDir: "{app}\Plugins"; Components: plugins; Check: not Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win32\Plugins\UltraShellPlugin_RssTicker.dll";   DestDir: "{app}\Plugins"; Components: plugins; Check: not Is64BitInstallMode; Flags: ignoreversion
Source: "..\build-win32\Plugins\UltraShellPlugin_Dashboard.dll";   DestDir: "{app}\Plugins"; Components: plugins; Check: not Is64BitInstallMode; Flags: ignoreversion

; --- Authentic Open-Shell Skins ---
Source: "..\Src\Skins\*"; DestDir: "{app}\Skins"; Components: skins; Flags: ignoreversion recursesubdirs createallsubdirs

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "UltraShell"; ValueData: """{app}\{#MyAppExeName}"""; Tasks: autostart; Flags: uninsdeletevalue

[Icons]
Name: "{group}\UltraShell Start Menu";             Filename: "{app}\{#MyAppExeName}"
Name: "{group}\UltraShell Omni Launcher";          Filename: "{app}\{#MyAppExeName}"; Parameters: "-palette"
Name: "{group}\UltraShell XP Power & Firmware";    Filename: "{app}\{#MyAppExeName}"; Parameters: "-powerdialog"
Name: "{group}\UltraShell Storage Radar ($MFT)";   Filename: "{app}\{#MyAppExeName}"; Parameters: "-storage"
Name: "{group}\UltraShell Independent Shell Mode"; Filename: "{app}\{#MyAppExeName}"; Parameters: "-shell"
Name: "{group}\UltraShell PowerToys Suite";        Filename: "{app}\{#MyAppExeName}"; Parameters: "-powertoys"
Name: "{group}\UltraShell OpenDeck Dashboard";     Filename: "{app}\{#MyAppExeName}"; Parameters: "-dashboard"
Name: "{group}\UltraShell Settings";               Filename: "{app}\{#MyAppExeName}"; Parameters: "-settings"
Name: "{group}\Uninstall {#MyAppName}";            Filename: "{uninstallexe}"
Name: "{autodesktop}\UltraShell Settings"; Filename: "{app}\{#MyAppExeName}"; Parameters: "-settings"; Tasks: desktopicon

[Run]
Filename: "{app}\UltraShellMftSvc.exe"; Parameters: "--install"; Components: mftsvc; Check: IsAdminInstallMode; Flags: runhidden waituntilterminated; StatusMsg: "Installing and starting UltraShell NTFS $MFT Search Service..."
Filename: "{app}\{#MyAppExeName}"; Description: "Launch UltraShell Start Menu now"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{app}\{#MyAppExeName}"; Parameters: "-exit"; Flags: runhidden; RunOnceId: "StopUltraShellMenu"
Filename: "{app}\UltraShellMftSvc.exe"; Parameters: "--uninstall"; Check: IsAdminInstallMode; Flags: runhidden waituntilterminated; RunOnceId: "UninstallUltraShellMftSvc"
