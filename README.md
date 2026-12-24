<a href="#"><img src="/Src/Setup/OpenShell.ico" width="80" align="left"/></a>

# UltraShell

**Zero-Dependency C17/C++20 Open-Shell Reimplementation — with Direct Local NTFS `$MFT` Instant Search, Classic/XP/Win7/Win8 Metro/Win11 Start Menus, Custom Backgrounds, RSS Feeds, Virtual Desktops & Pure-C Taskbar Plugins**

*Clean-room C17/C++20 fork & reimplementation of [Open-Shell](https://github.com/Open-Shell/Open-Shell-Menu) (originally [Classic Shell](http://www.classicshell.net) by Ivo Beltchev), replacing Visual C++ ATL, NuGet `nlohmann.json`, and Windows Search (`WSearch`) with pure stock Win32 APIs and direct local NTFS `$MFT` + USN Journal indexing.*

---

## Highlights (v5.3.0)

- **Double-ESC Force Close with TrustedInstaller Privileges** (`src/core/process_killer.cpp` + `UltraShellHook.dll` + `UltraShellMftSvc.exe`):
  - Tap **`Esc` twice rapidly** (within 350 ms, configurable) to force-terminate hung foreground windows/processes through a 4-tier escalation pipeline: `StandardTerminate` → `SeDebugPrivilege` → **`NT SERVICE\TrustedInstaller` token impersonation** → **`UltraShellMftSvc` LocalSystem IPC broker**.
  - Built-in critical OS & shell safety guardrails prevent terminating `System`, `csrss.exe`, `lsass.exe`, `winlogon.exe`, `wininit.exe`, `services.exe`, `dwm.exe`, `explorer.exe`, or UltraShell itself; also available via CLI (`UltraShellSearch.exe --kill-pid <pid>`).
- **Tesla / OpenDeck-Style Dashboard (`UltraShellMenu.exe -dashboard`)**:
  - Automotive dark telemetry cluster (large digital clock, date, uptime, live CPU/RAM meters + 36-sample sparkline), Tesla media & master volume deck (`|<`, `>||`, `>|`, `V-`, `MUTE`, `V+`), local NTFS `$MFT` search launcher, **4×3 interactive OpenDeck programmable action pads**, live RSS news card, and virtual desktop switcher bar.
- **Per-Desktop Floating Widgets (`UltraShellMenu.exe -widgets`)**:
  - Draggable, interactive borderless desktop widgets (**Clock & Telemetry**, **OpenDeck Action Pads**, **Live RSS Feed**, **NTFS `$MFT` Search**, **Media Controls**, **Virtual Desktops Pager**, **Sticky Notes**) assigned independently per Virtual Desktop (`Desktop 1..9`) or pinned across all desktops (`ALL`).
  - Automatically hide/show per-desktop widget layouts whenever you switch virtual desktops, persisted in zero-dependency INI (`dashboard.ini`).
- **Direct Local NTFS `$MFT` + USN Journal Instant Search** (JAM UltraSearch & Voidtools Everything architecture):
  - Pure C17 raw boot-sector & fragmented `$MFT` data-run parser (`src/mft/mft_parser.c`), 512-byte USA sector fixups, `$STANDARD_INFORMATION`/`$FILE_NAME`/`$DATA`, plus `FSCTL_ENUM_USN_DATA` & real-time `FSCTL_READ_USN_JOURNAL`.
  - Everything/UltraSearch query syntax: `AND`, `|` `OR`, `!` NOT, `"quotes"`, `*`/`?` wildcards, `ext:`, `size:>`, `size:<`, `size:lo..hi`, `file:`, `folder:`, `prog:`, `path:`, and MRU frequency ranking.
  - LocalSystem **`UltraShellMftSvc.exe`** serving sub-millisecond queries over `\\.\pipe\UltraShellMftSearch` to unprivileged Start Menu sessions.
  - **Benchmark**: 100,000 MFT records indexed in **25.6 ms** (MSVC x64) / **~49 ms** (Linux), searched in **0.62 ms** (3.82 MB string arena).
- **6 Native Pure-Win32 Start Menu Styles + Custom Backgrounds**:
  - **Classic 1-Column**, **Classic 2-Column**, **Windows XP Luna**, **Windows 7 Aero**, **Windows 8 / 8.1 Metro Start Screen** (vibrant 4×3 tiles + Live RSS + Virtual Desktops + MFT tiles), and **Windows 11 Fluent** (Dark & Light).
  - Switch between **Skin Default**, **Solid Color**, **Dual-Color Gradient** (7 presets), **Custom `.bmp` Image**, or **Desktop Wallpaper Mirror**.
- **Built-in Pure-C++20 RSS 2.0 / Atom 1.0 News Engine & Cross-Windows Virtual Desktops (XP SP3 → Win11)**:
  - Zero-dependency XML/CDATA/HTML-entity parser (`src/core/rss_feed.cpp`) with dynamic `winhttp.dll` fetching + pure Win32 window-group virtual desktops (`src/core/virtual_desktops.cpp`) with guaranteed `restore_all_windows()` cleanup on exit.
- **Extensible Pure-C Taskbar Plugin SDK (`Plugins\*.dll`)**:
  - Ships with **5 built-in zero-dep C17 plugins**: `UltraShellPlugin_Dashboard.dll`, `UltraShellPlugin_Desktops.dll`, `UltraShellPlugin_RssTicker.dll`, `UltraShellPlugin_SysMon.dll`, and `UltraShellPlugin_QuickSearch.dll`.
- **Zero External Dependencies & Windows XP SP3 (`5.01`) Verified**:
  - All 9 Win64 (`x86_64`) and Win32 XP SP3 (`i686`, subsystem `5.01`) binaries are PE-audited via [`scripts/build_mingw.sh`](scripts/build_mingw.sh) for zero non-Windows DLLs and zero Vista+ static API imports.

---

## Verified Zero-Dependency & Windows XP SP3 PE Audit

| Binary | Role | Verified PE DLL Imports | WinXP SP3 (`5.01`) |
| --- | --- | --- | --- |
| **`UltraShellMenu.exe`** | Start Menu (6 styles), OpenDeck Dashboard, Per-Desktop Widgets, Backgrounds, RSS, Virtual Desktops & Plugin Dock | `advapi32.dll`, `comctl32.dll`, `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `shell32.dll`, `user32.dll`, `ultrashellhook.dll` | Verified (`5.01`) |
| **`UltraShellMftSvc.exe`** | LocalSystem NTFS `$MFT`/USN Service + Named Pipe IPC | `advapi32.dll`, `kernel32.dll`, `msvcrt.dll` | Verified (`5.01`) |
| **`UltraShellSearch.exe`** | Standalone Everything/UltraSearch CLI | `kernel32.dll`, `msvcrt.dll` | Verified (`5.01`) |
| **`UltraShellHook.dll`** | Win-key interceptor, taskbar styling, Explorer Backspace-Up | `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`Plugins\UltraShellPlugin_Dashboard.dll`** | Tesla / OpenDeck Dashboard & Per-Desktop Widgets Toggle Pill | `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`Plugins\UltraShellPlugin_Desktops.dll`** | Interactive Virtual Desktops `[1][2][3][4]` Taskbar Pager | `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`Plugins\UltraShellPlugin_RssTicker.dll`** | Live Rotating RSS/Atom Headline Ticker Plugin | `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`Plugins\UltraShellPlugin_SysMon.dll`** | Live CPU/RAM Sparkline Taskbar Plugin | `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`Plugins\UltraShellPlugin_QuickSearch.dll`** | Seconds Clock & MFT Quick-Search Taskbar Plugin | `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |

---

## Building, Testing & Packaging

```bash
# Linux native build & automated unit + 100k MFT benchmark tests:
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

# Launch UltraShell Start Menu, Start Button, Per-Desktop Widgets & Taskbar Plugin Dock:
UltraShellMenu.exe

# Open Tesla / OpenDeck Dashboard directly (or jump to Desktop 2's widgets):
UltraShellMenu.exe -dashboard
UltraShellMenu.exe -widgets -desktop 2

# Open Settings:
UltraShellMenu.exe -settings

# CLI MFT Search:
UltraShellSearch.exe --service "ext:pdf size:>1mb !temp"
```

Licensed under the MIT License (preserving original Classic Shell / Open-Shell copyright and license).
