<a href="#"><img src="/Src/Setup/OpenShell.ico" width="80" align="left"/></a>

# UltraShell

**Zero-Dependency C17/C++20 Open-Shell Reimplementation — with Direct Local NTFS `$MFT` Instant Search, Classic/XP/Win7/Win8 Metro/Win11 Start Menus, Custom Backgrounds, RSS Feeds, Virtual Desktops & Pure-C Taskbar Plugins**

*Clean-room C17/C++20 fork & reimplementation of [Open-Shell](https://github.com/Open-Shell/Open-Shell-Menu) (originally [Classic Shell](http://www.classicshell.net) by Ivo Beltchev), replacing Visual C++ ATL, NuGet `nlohmann.json`, and Windows Search (`WSearch`) with pure stock Win32 APIs and direct local NTFS `$MFT` + USN Journal indexing.*

![UltraShell v6.2.0 Start Menu X Fullscreen Layout & Quick Places](screenshots/ultrashell_v62_startmenux.png)
![UltraShell v6.2.0 Settings with Start Menu X & Resizable Taskbar Options](screenshots/ultrashell_v62_settings_smx.png)
![UltraShell v6.1.0 XP Turn Off Computer, Advanced Startup & Direct Motherboard Emergency Power](screenshots/ultrashell_v61_xp_power_dialog.png)
![UltraShell v6.1.0 Glossy XP-Icon Start Menu Power Flyout](screenshots/ultrashell_v61_xp_power_flyout.png)
![UltraShell v6.0.0 Storage Radar ($MFT Disk Treemap)](screenshots/ultrashell_v60_storage_treemap.png)
![UltraShell v6.0.0 Omni Command Palette (Alt+Space)](screenshots/ultrashell_v60_omni_palette.png)

## Highlights (v6.2.0 — Resizable Taskbar & Start Menu X Engine)

- **Interactive Drag-to-Resize Taskbar, Presets & Lock Toggle**:
  - Full interactive resizing on the UltraShell Taskbar border using mouse drag with `IDC_SIZENS` / `IDC_SIZEWE` cursor, allowing arbitrary taskbar heights from 28px up to 240px.
  - Context menu taskbar height presets: **Compact (32 px)**, **Normal (44 px)**, **Large (56 px)**, **Double-Row (72 px)**, and **Triple-Row (96 px)**.
  - "Lock the Taskbar" toggle (`IDM_TB_TOGGLE_LOCK` / `ID_SET_TBLOCK`) to lock taskbar height against accidental dragging.
  - Full INI persistence under `TaskbarHeight` and `TaskbarLocked`.
- **Start Menu X Signature Features ([startmenux.com](https://www.startmenux.com/index.html))**:
  - **Virtual Groups**: Classifies all applications into 9 functional categories (`Office`, `Graphics`, `Internet`, `Media`, `System`, `Development`, `Utilities`, `Games`, `Other`) without modifying disk directory structure. Includes 9 category filter chip buttons (`All`, `Off`, `Gfx`, `Net`, `Media`, `Sys`, `Dev`, `Util`, `Games`) and foldable/collapsible headers (`v Office (5)` / `> Office (5)`).
  - **One-Click Launch**: Folders remember and launch their primary program with a single click, while hovering or clicking the folder's chevron indicator expands folder contents. Context menu allows designating or clearing folder defaults.
  - **Timer-Based Power Management**: Delayed power timers (15m, 30m, 1h, 2h Shutdown; 30m, 1h Sleep) with live countdown badge (`Timer: Shutdown in 14:32 [Cancel X]`) and 1-click cancellation.
  - **Fullscreen / Multi-Column View**: Fullscreen expanded multi-column layout toggled via `[+]`/`[-]` button or settings.
  - **25 Quick System Folders**: Immediate access to 25 system folders & administrative hubs (Administrative Tools, Device Manager, God Mode, Disk Management, Event Viewer, Services, etc.).

## Highlights (v6.1.2 — Configurable Taskbar Button Labels / Icon-Only Mode & Frequent Programs Blacklist)

- **Configurable Taskbar Button Labels & Icon-Only Mode (coddec/Classic-Shell #49)**:
  - Resolves upstream issue `coddec/Classic-Shell#49` ("Setting to mess with task bar button labels"): adds configurable `TaskbarButtonLabels=0|1` (`taskbar_button_labels`), allowing users to toggle between full button labels and clean icon-only taskbar buttons.
  - When disabled (icon-only mode), pinned applications and running window buttons display as compact square icon buttons with live exe/window icons, fitting many more applications without clutter.
  - Toggleable directly from the taskbar context menu ("Show Button Labels"), Start Button context menu, and Settings UI checkbox (`ID_SET_TBLABELS`).
- **Blacklist Programs from Frequently Used / Recent List (Open-Shell #2513)**:
  - Resolves upstream issue `Open-Shell/Open-Shell-Menu#2513` ("Blacklisting of Programs Appearing as Frequently Used"): users can now right-click any program in the Start Menu and select **Remove from this list (Blacklist)**.
  - Backed by `RankStore::blacklist`, `unblacklist`, and `is_blacklisted` with persistent `[Blacklist]` section in `ranks.ini`, permanently preventing unwanted apps from appearing in the frequently used list.

## Highlights (v6.1.1 — Start Menu Alt+M Mnemonic Accelerator & Hybrid/Full Shutdown Options)

- **Start Menu Alt+M Mnemonic Accelerator & Explorer Table 251 Suppression (Open-Shell #2605)**:
  - Resolves upstream issue `#2605` where pressing Alt+M with the Start Menu open triggered Explorer's taskbar accelerator table 251 (`FVIRTKEY|FALT 'M' -> 419` "Minimize all"), minimizing all open windows instead of running the Start Menu item with accelerator `&M` (such as `&Monitors Off` or `&Music`).
  - `UltraShellHook.dll` low-level keyboard hook intercepts Alt+M when any Start Menu container window is visible, suppressing Explorer's table 251 minimization command and cleanly forwarding `WM_SYSCHAR` directly to the active menu window.
  - Adds pure C++20 menu mnemonic accelerator extraction and dispatch (`extract_menu_accelerator` / `find_entry_by_accelerator` / `activate_accelerator_item`) across Start Menu left rows, right places, and search boxes.
- **Fast Startup Hybrid Shutdown & Clean Cold Full Shutdown (Classic-Shell #32)**:
  - Resolves upstream issue `coddec/Classic-Shell#32` ("Additional Power button Options"): adds **Hybrid Shutdown (Fast Startup)** (`power:hybrid_shutdown`) and **Full Shutdown (Cold Boot)** (`power:full_shutdown`).
  - Hybrid Shutdown preserves Windows Fast Startup kernel hibernation (`InitiateShutdownW(SHUTDOWN_HYBRID | SHUTDOWN_POWEROFF)` / `shutdown.exe /s /hybrid /f /t 0`), while Full Shutdown cleanly cold-boots without Fast Startup hibernation (`ExitWindowsEx(EWX_POWEROFF | EWX_FORCEIFHUNG)` / `shutdown.exe /s /f /t 0`).
  - Added to `ShutdownAction` (`HybridShutdown`, `FullShutdown`), `build_power_actions()`, power flyout, and settings INI parser.

## Highlights (v6.1.0 — XP Power Icons, Advanced Startup & Direct Motherboard Emergency Power)

- **Windows XP Glossy Vector Power Icons, Power Flyout & Turn Off Dialog (`-powerdialog` / `-powermenu`)** (`src/menu/power_win32.cpp`):
  - Pure-GDI glossy Windows XP vector icons rendered cleanly at any DPI (zero PNG/DLL dependencies): **Amber Stand By Crescent Moon**, **Red Turn Off Power Button**, **Green Restart Circular Arrow**, **Teal Hydrated Restart (`-g`)**, **Indigo Hibernate**, **Gold Log Off Key**, **Blue Lock Padlock**, **WinRE Gear**, **UEFI/BIOS Chip**, **Safe Mode Shield**, and **Hazard Lightning Bolt**.
  - Upgrades the WinXP Start Menu footer (`Log Off` & `Turn Off`), replaces the plain Start Menu power popup with an owner-drawn **XP-Icon Power Menu Flyout**, and introduces the iconic **XP "Turn Off Computer" + Advanced Startup + Direct Motherboard Emergency Power Dialog**.
- **Advanced Startup & Firmware Boot Suite** (`src/core/power_engine.cpp`):
  - 1-click **WinRE Advanced Boot (`shutdown /r /o`)**, **UEFI / BIOS Firmware Setup (`shutdown /r /fw`)**, **Safe Mode (Minimal / Networking / Command Prompt)** (`bcdedit safeboot`), **F8 Boot Options Menu (`displaybootmenu`)**, **Clear Safe Mode / Restore Normal Boot**, and **Windows Memory Diagnostic (`mdsched.exe`)**.
  - Accessible from the XP Power Dialog, XP Power Flyout, Omni Command Palette (`> power`, `> uefi`, `> recovery`, `> safemode`, `> emergency`), and CLI flags (`-uefi`, `-safemode`, `-advanced-startup`).
- **Emergency Direct Motherboard Shutdown & Hard Reset (Kernel HAL / ACPI Hardware Bypass)** (`src/core/power_engine.cpp`, `src/service/mft_service_win32.cpp`):
  - Parses the live motherboard **ACPI FADT (`FACP`) hardware table** via dynamic `GetSystemFirmwareTable` to report exact `OEMID`, `PM1a_CNT_BLK` S5 port, and `RESET_REG` (`0xCF9` / `0x06`) hardware registers.
  - 4-tier direct hardware/kernel escalation protected by a **2-step Safety ARM switch** (+ optional **Zero-Flush Instant Cut** for frozen storage):
    1. `ntdll!NtSetSystemPowerState(PowerActionShutdownOff/Reset, POWER_ACTION_CRITICAL | POWER_ACTION_DISABLE_WAKES)` — direct critical ACPI.sys motherboard power cut bypassing Winlogon/apps/services.
    2. `ntdll!NtShutdownSystem(ShutdownPowerOff/Reboot)` — direct Kernel HAL (`HalReturnToFirmware` -> ACPI `PM1a_CNT` S5 / `FADT RESET_REG` / PCI `0xCF9` / KBC `0x64`).
    3. `UltraShellMftSvc.exe` LocalSystem Named-Pipe Broker (`IpcCommand::EmergencyPower`) for non-elevated sessions.
    4. `ExitWindowsEx(EWX_FORCE | EWX_FORCEIFHUNG)` fallback.

## Highlights (v6.0.0 — "UltraShell Omni")

All 20 Omni features engineered in pure zero-dependency C17/C++20 with full **Win64** & **Windows XP SP3 (`5.01`)** PE import compliance:

- **Pillar 1 — `$MFT` Superpowers** (`src/core/mft_superpowers.cpp`, `src/menu/omni_win32.cpp`):
  - **Omni Command Palette (`Alt+Space` / `-palette` / `-palette-q <q>`)**: Raycast-style instant launcher combining live `$MFT` search, recursive-descent math/hex calculator (`=sqrt(2026)`, `0xFF + 1`), unit converter (`64gb to mb`, `212 f to c`, length/mass), live `#HEX` color swatches, `>` quick shell commands, and `!gh`/`!yt`/`!g`/`!ddg`/`!w`/`!so` web bangs.
  - **Instant Disk Space Treemap — Storage Radar (`-storage`)**: WizTree-style proportional folder treemap computed in sub-millisecond time directly from `MftIndex` with click-to-drill-down and Largest Files sidebar.
  - **Duplicate File & Ghost-Bloat Finder (`-dupes`)**: Instant `$MFT` size-collision grouping + zero-dependency pure-C++20 SHA-256 verification.
  - **Live `$MFT` File-Activity Feed**: Thread-safe ring buffer + floating `ActivityFeed` desktop widget.
- **Pillar 2 — Independent Shell & Taskbar Next-Level** (`src/menu/shell_win32.cpp`, `src/menu/omni_win32.cpp`):
  - **Multi-Monitor Independent Desktop Canvas**: Spans full virtual screen (`SM_XVIRTUALSCREEN..SM_CYVIRTUALSCREEN`) with watermark-free rendering.
  - **4 Live Pure-GDI Procedural Animated Wallpapers**: `Starfield`, `MatrixRain`, `AuroraWaves`, and `AudioCpuWave` (zero DirectX/OpenGL dependencies).
  - **4-Edge Taskbar Dock (`Bottom`/`Top`/`Left`/`Right`) + Floating Island Mode + Auto-Hide Taskbar**.
  - **Built-in Quick Settings Flyout (`-quicksettings` / click Taskbar clock)**: Master Volume (`winmm.dll`), Night Light Gamma Warmth (`SetDeviceGammaRamp`), Power Plans, Live Network RX/TX (`iphlpapi.dll`), 8 1-Click Retro/Workspace Presets, and `.uspack` Backup/Restore.
  - **Pure-Win32 Task View & Virtual Desktops Switcher (`Ctrl+Shift+Tab` / `-taskview`)**: Live `PrintWindow` window thumbnails across all Virtual Desktops with `[x]` close.
- **Pillar 3 — PowerToys & System Rescue Suite** (`src/core/rescue_suite.cpp`, `src/menu/omni_win32.cpp`):
  - **Clipboard History Manager (`Ctrl+Shift+V` / `-clipboard`)**: 50-item persistent history, pin favorites, search, dynamic `AddClipboardFormatListener` + WinXP polling fallback.
  - **UltraKill Process Radar (`Ctrl+Shift+K` / `-ultrakill`)**: RAM-sorted live process monitor (`Toolhelp32` + dynamic `psapi.dll`), 4-tier TrustedInstaller Force Kill, dynamic `ntdll.dll` `NtSuspendProcess`/`NtResumeProcess`, and Priority control.
  - **Quick Screenshot + Annotate + Pin Region to Desktop (`Ctrl+Shift+S` / `-snip`)**: Drag screen region -> Arrow / Highlight / Redact / Copy / Pin floating snip (`UltraShell_PinnedSnip`).
  - **PowerRename Bulk File Renamer (`-rename`)**: Literal, wildcard `$1`, sequence counter, case transforms, and collision preview.
  - **Windows Hosts File Editor (`-hosts`)** & **LAN Local Drop (`-landrop`)**: CRC-32 framed packets over dynamic `ws2_32.dll` UDP 47891.
- **Pillar 4 — OpenDeck & Floating Widget Ecosystem** (`src/core/dashboard.cpp`, `src/menu/dashboard_win32.cpp`):
  - **Multi-Step `MacroChain` Pads** (`desktop:1;launch:cmd.exe;zone:0`) + **App-Aware `app_profile_exe` Auto-Switching Pads**.
  - **5 New Floating Widgets (13 total)**: `Pomodoro` + World Clocks, `NetMonitor`, `Weather` (zero-API-key Open-Meteo via dynamic `winhttp.dll`), `FolderPortal` ("Fences"-style directory box), and `ActivityFeed`.
- **Pillar 5 — Nostalgia & Power-User Polish** (`src/core/config_pack.cpp`, `src/menu/icon_cache_win32.cpp`):
  - **8 1-Click Retro Era & Workspace Presets (`-preset <name>`)**: `WorkMode`, `GamingMode`, `Win95Classic`, `WinXPLuna`, `Win7Aero`, `Win8Metro`, `Win11Fluent`, and `CyberpunkHUD`.
  - **Native `.exe`/`.ico` Bounded LRU Icon Cache (`SHGetFileInfoW`)**: Real native icons on Pinned Taskbar & Omni Command Palette.
  - **Zero-Dep PKZIP Store (`.uspack`) Config Backup & Restore** with IEEE CRC-32 verification.
- **Plus All v5.x Capabilities Included**:
  - **12+ Upstream Open-Shell Community Fixes** (Dark Mode Settings `#2560`, High-DPI `#2593`, Fullscreen Auto-Hide `#2590`, Explorer Restart Recovery `#2571`, Pure-C++20 `.lnk` Resolver `#2564`, Hotkey Hardening `#2569`, Clear Recent `#2116`, Type-to-Search `#907`, `IncludedFolders` `#123`, God Mode `#1975`, `-help` `#1681`/`#438`, Mouse-Up `#2572`, Per-User Installer `#138`), **PowerToys Suite (`-powertoys`, `-grab`, `-colorpicker`, `-fancyzones`, `-ruler`)**, **Double-ESC TrustedInstaller Force Close**, **Tesla / OpenDeck Dashboard (`-dashboard`)**, **6 Start Menu Styles**, **Live RSS & Virtual Desktops**, and **Daily Upstream Issue Watcher** (`scripts/upstream_issue_ledger.json`).

---

## Verified Zero-Dependency & Windows XP SP3 PE Audit

| Binary | Role | Verified PE DLL Imports | WinXP SP3 (`5.01`) |
| --- | --- | --- | --- |
| **`UltraShellMenu.exe`** | Omni Command Palette, Storage Radar, Rescue Suite, Quick Settings, Task View, PowerToys, Independent Shell, Pinned Taskbar, 13 Widgets, Start Menu (6 styles), OpenDeck Dashboard | `advapi32.dll`, `comctl32.dll`, `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `shell32.dll`, `user32.dll`, `ultrashellhook.dll` | Verified (`5.01`) |
| **`UltraShellMftSvc.exe`** | LocalSystem NTFS `$MFT`/USN Service + Named Pipe IPC + TrustedInstaller Force-Close Broker | `advapi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`UltraShellSearch.exe`** | Standalone Everything/UltraSearch CLI + `--kill-pid` | `advapi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`UltraShellHook.dll`** | Win-key interceptor, Double-ESC hook, taskbar styling, Explorer Backspace-Up | `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`Plugins\UltraShellPlugin_Dashboard.dll`** | Tesla / OpenDeck Dashboard & Per-Desktop Widgets Toggle Pill | `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`Plugins\UltraShellPlugin_Desktops.dll`** | Interactive Virtual Desktops `[1][2][3][4]` Taskbar Pager | `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`Plugins\UltraShellPlugin_RssTicker.dll`** | Live Rotating RSS/Atom Headline Ticker Plugin | `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`Plugins\UltraShellPlugin_SysMon.dll`** | Live CPU/RAM Sparkline Taskbar Plugin | `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`Plugins\UltraShellPlugin_QuickSearch.dll`** | Seconds Clock & MFT Quick-Search Taskbar Plugin | `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |

---

## Building, Testing & Packaging

```bash
# Linux native build & 20-suite automated tests + 100k MFT benchmark:
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux
./build-linux/ultrashell_tests

# Cross-compile Win64 & Win32-XP-SP3 + 5 Taskbar Plugins + PE Import Audit:
./scripts/build_mingw.sh

# Package Unified Windows Installer (on Windows with Inno Setup 6):
iscc installer\UltraShell.iss
```

## Quick Start (Windows)

```powershell
# Optional (recommended): install the LocalSystem MFT Service once as Administrator
UltraShellMftSvc.exe --install

# Launch Independent Watermark-Free Shell + Pinned Taskbar + 13 Floating Widgets:
UltraShellMenu.exe -shell

# v6.1 XP Power Icons, Advanced Startup & Direct Motherboard Emergency Power:
UltraShellMenu.exe -powerdialog    # Iconic XP Turn Off + Advanced Startup + Direct Mobo Power
UltraShellMenu.exe -powermenu      # Glossy XP-Icon Power Menu Flyout
UltraShellMenu.exe -uefi           # Reboot straight to Motherboard UEFI / BIOS Setup
UltraShellMenu.exe -safemode       # Reboot into Safe Mode (bcdedit safeboot minimal)
UltraShellMenu.exe -emergency-off --confirm-emergency     # Direct Kernel HAL / ACPI S5 Cut
UltraShellMenu.exe -emergency-reboot --confirm-emergency  # Direct Kernel HAL / FADT 0xCF9 Reset

# v6.0 Omni Command Palette, $MFT Tools & Rescue Suite:
UltraShellMenu.exe -palette        # Alt+Space (Raycast-style $MFT + Math + Units + Web Bangs)
UltraShellMenu.exe -storage        # Instant WizTree-style $MFT Disk Treemap
UltraShellMenu.exe -dupes          # $MFT Size-Collision + SHA-256 Duplicate Finder
UltraShellMenu.exe -quicksettings  # Volume, Night Light, Power Plans, 8 Presets, .uspack
UltraShellMenu.exe -taskview       # Ctrl+Shift+Tab (Live Virtual Desktop Thumbnails)
UltraShellMenu.exe -clipboard      # Ctrl+Shift+V (50-Item Persistent Clipboard History)
UltraShellMenu.exe -ultrakill      # Ctrl+Shift+K (4-Tier TrustedInstaller Process Radar)
UltraShellMenu.exe -snip           # Ctrl+Shift+S (Screenshot, Annotate & Pin to Desktop)
UltraShellMenu.exe -rename         # PowerRename Bulk File Renamer
UltraShellMenu.exe -hosts          # Windows Hosts File Editor
UltraShellMenu.exe -landrop        # Zero-Dep UDP LAN Local Drop
UltraShellMenu.exe -preset CyberpunkHUD  # 1-Click Era/Workspace Preset

# PowerToys Suite & Per-User Independent Shell Registration:
UltraShellMenu.exe -powertoys      # Ctrl+Shift+P (-grab / -colorpicker / -fancyzones / -ruler)
UltraShellMenu.exe -install-shell
UltraShellMenu.exe -restore-explorer

# CLI MFT Search & TrustedInstaller Force Close:
UltraShellSearch.exe --service "ext:pdf size:>1mb !temp"
UltraShellSearch.exe --kill-pid 1234
```

Licensed under the MIT License (preserving original Classic Shell / Open-Shell copyright and license).
