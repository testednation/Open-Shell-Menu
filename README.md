<a href="#"><img src="/Src/Setup/OpenShell.ico" width="80" align="left"/></a>

# UltraShell

**Zero-Dependency C17/C++20 Open-Shell Reimplementation — with Direct Local NTFS `$MFT` Instant Search, Classic/XP/Win7/Win8 Metro/Win11 Start Menus, Custom Backgrounds, RSS Feeds, Virtual Desktops & Pure-C Taskbar Plugins**

*Clean-room C17/C++20 fork & reimplementation of [Open-Shell](https://github.com/Open-Shell/Open-Shell-Menu) (originally [Classic Shell](http://www.classicshell.net) by Ivo Beltchev), replacing Visual C++ ATL, NuGet `nlohmann.json`, and Windows Search (`WSearch`) with pure stock Win32 APIs and direct local NTFS `$MFT` + USN Journal indexing.*

![UltraShell v5.4.0 Independent Watermark-Free Shell, Pinned Taskbar & Drag-to-Create Widgets](screenshots/ultrashell_v54_independent_shell.png)

---

## Highlights (v5.4.0)

- **Independent Shell Mode with Watermark-Free Wallpaper (`-shell`, `-install-shell`, `-restore-explorer`)** (`src/menu/shell_win32.cpp`):
  - Renders its own full-screen bottom-most desktop canvas (`UltraShell_DesktopCanvas`, `HWND_BOTTOM`) directly via pure GDI (Dual-Color Gradient with 7 presets, Solid color, or custom `.bmp` via `LoadImageW` + `StretchBlt`/`HALFTONE`) without relying on `explorer.exe` or Windows wallpaper APIs — completely covering Windows activation/test-mode watermarks.
  - Supports reversible per-user Windows Shell registration (`HKCU\Software\Microsoft\Windows NT\CurrentVersion\Winlogon\Shell`) via `UltraShellMenu.exe -install-shell` and instant rollback via `UltraShellMenu.exe -restore-explorer`.
- **Independent UltraShell Pinned Taskbar (`UltraShell_Taskbar`)**:
  - Full-width bottom taskbar with `SHAppBarMessage` work-area reservation, Start Orb / XP `start` button, **Pinned Apps Strip** (left-click launch, right-click Launch/Admin/Move Left/Move Right/Unpin, `[+]` dynamic `comdlg32.dll` file picker, `WM_DROPFILES` drag-and-drop pinning, and Start Menu right-click *"Pin to UltraShell Taskbar"*), live running window buttons, and all **5 live C17 taskbar plugins** embedded directly.
- **Drag-to-Create Widgets (`WidgetKind::AppLauncher` + 7 Dashboard Widgets)**:
  - Click-and-drag a rubber-band rectangle anywhere on the Independent Desktop Canvas (with live glowing cyan dimension HUD) and release to spawn any of 8 floating widgets at that exact dragged `(x, y, w, h)` on the active Virtual Desktop (or pinned `ALL`).
  - Drag-and-drop any `.exe`, `.lnk`, folder, or file onto the desktop to create an instant `AppLauncher` floating widget.
- **Double-ESC Force Close with TrustedInstaller Privileges** (`src/core/process_killer.cpp` + `UltraShellHook.dll` + `UltraShellMftSvc.exe`):
  - Tap **`Esc` twice rapidly** (within 350 ms, configurable) to force-terminate hung foreground windows/processes through a 4-tier escalation pipeline: `StandardTerminate` → `SeDebugPrivilege` → **`NT SERVICE\TrustedInstaller` token impersonation** → **`UltraShellMftSvc` LocalSystem IPC broker**.
  - Built-in critical OS & shell safety guardrails prevent terminating `System`, `csrss.exe`, `lsass.exe`, `winlogon.exe`, `wininit.exe`, `services.exe`, `dwm.exe`, `explorer.exe`, or UltraShell itself; also available via CLI (`UltraShellSearch.exe --kill-pid <pid>`).
- **Tesla / OpenDeck-Style Dashboard (`UltraShellMenu.exe -dashboard`) & Per-Desktop Floating Widgets (`-widgets`)**:
  - Automotive dark telemetry cluster, Tesla media & master volume deck, local NTFS `$MFT` search launcher, **4×3 interactive OpenDeck pads**, live RSS news card, and draggable per-desktop widgets persisted in zero-dependency INI.
- **Direct Local NTFS `$MFT` + USN Journal Instant Search** (JAM UltraSearch & Voidtools Everything architecture):
  - Pure C17 raw boot-sector & fragmented `$MFT` data-run parser (`src/mft/mft_parser.c`), 512-byte USA sector fixups, `$STANDARD_INFORMATION`/`$FILE_NAME`/`$DATA`, plus `FSCTL_ENUM_USN_DATA` & real-time `FSCTL_READ_USN_JOURNAL`.
  - Everything/UltraSearch query syntax: `AND`, `|` `OR`, `!` NOT, `"quotes"`, `*`/`?` wildcards, `ext:`, `size:>`, `size:<`, `size:lo..hi`, `file:`, `folder:`, `prog:`, `path:`, and MRU frequency ranking.
  - LocalSystem **`UltraShellMftSvc.exe`** serving sub-millisecond queries over `\\.\pipe\UltraShellMftSearch` to unprivileged Start Menu sessions.
  - **Benchmark**: 100,000 MFT records indexed in **25.6 ms** (MSVC x64) / **~49 ms** (Linux), searched in **0.62 ms** (3.82 MB string arena).
- **6 Native Pure-Win32 Start Menu Styles + Custom Backgrounds**:
  - **Classic 1-Column**, **Classic 2-Column**, **Windows XP Luna**, **Windows 7 Aero**, **Windows 8 / 8.1 Metro Start Screen**, and **Windows 11 Fluent** (Dark & Light).
- **Built-in Pure-C++20 RSS 2.0 / Atom 1.0 News Engine, Cross-Windows Virtual Desktops & 5 Pure-C Taskbar Plugins**:
  - Zero external dependencies; all 9 Win64 (`x86_64`) and Win32 XP SP3 (`i686`, subsystem `5.01`) binaries are PE-audited via [`scripts/build_mingw.sh`](scripts/build_mingw.sh) for zero non-Windows DLLs and zero Vista+ static API imports.

---

## Verified Zero-Dependency & Windows XP SP3 PE Audit

| Binary | Role | Verified PE DLL Imports | WinXP SP3 (`5.01`) |
| --- | --- | --- | --- |
| **`UltraShellMenu.exe`** | Independent Shell, Pinned Taskbar, Drag Widgets, Start Menu (6 styles), OpenDeck Dashboard, RSS & Virtual Desktops | `advapi32.dll`, `comctl32.dll`, `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `shell32.dll`, `user32.dll`, `ultrashellhook.dll` | Verified (`5.01`) |
| **`UltraShellMftSvc.exe`** | LocalSystem NTFS `$MFT`/USN Service + Named Pipe IPC + TrustedInstaller Force-Close Broker | `advapi32.dll`, `kernel32.dll`, `msvcrt.dll` | Verified (`5.01`) |
| **`UltraShellSearch.exe`** | Standalone Everything/UltraSearch CLI + `--kill-pid` | `kernel32.dll`, `msvcrt.dll` | Verified (`5.01`) |
| **`UltraShellHook.dll`** | Win-key interceptor, Double-ESC hook, taskbar styling, Explorer Backspace-Up | `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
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

# Launch Independent Watermark-Free Shell + Pinned Taskbar + Drag-to-Create Widgets:
UltraShellMenu.exe -shell

# Optional: register UltraShell as your per-user Windows shell (reversible anytime):
UltraShellMenu.exe -install-shell
UltraShellMenu.exe -restore-explorer

# Open Tesla / OpenDeck Dashboard or Settings:
UltraShellMenu.exe -dashboard
UltraShellMenu.exe -settings

# CLI MFT Search & TrustedInstaller Force Close:
UltraShellSearch.exe --service "ext:pdf size:>1mb !temp"
UltraShellSearch.exe --kill-pid 1234
```

Licensed under the MIT License (preserving original Classic Shell / Open-Shell copyright and license).
