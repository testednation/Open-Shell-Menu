<a href="#"><img src="/Src/Setup/OpenShell.ico" width="80" align="left"/></a>

# UltraShell

**Zero-Dependency C17/C++20 Open-Shell Reimplementation — with Direct Local NTFS `$MFT` Instant Search, Classic/XP/Win7/Win11 Start Menus & Pure-C Taskbar Plugins**

*Clean-room C17/C++20 fork & reimplementation of [Open-Shell](https://github.com/Open-Shell/Open-Shell-Menu) (originally [Classic Shell](http://www.classicshell.net) by Ivo Beltchev), replacing Visual C++ ATL, NuGet `nlohmann.json`, and Windows Search (`WSearch`) with pure stock Win32 APIs and direct local NTFS `$MFT` + USN Journal indexing.*

---

## Highlights

- **Direct Local NTFS `$MFT` + USN Journal Instant Search** (JAM UltraSearch & Voidtools Everything architecture):
  - Pure C17 raw boot-sector & fragmented `$MFT` data-run parser (`src/mft/mft_parser.c`), 512-byte USA sector fixups, `$STANDARD_INFORMATION`/`$FILE_NAME`/`$DATA`, plus `FSCTL_ENUM_USN_DATA` & real-time `FSCTL_READ_USN_JOURNAL`.
  - Everything/UltraSearch query syntax: `AND`, `|` `OR`, `!` NOT, `"quotes"`, `*`/`?` wildcards, `ext:`, `size:>`, `size:<`, `size:lo..hi`, `file:`, `folder:`, `prog:`, `path:`, and MRU frequency ranking.
  - LocalSystem **`UltraShellMftSvc.exe`** serving sub-millisecond queries over `\\.\pipe\UltraShellMftSearch` to unprivileged Start Menu sessions.
  - **Benchmark**: 100,000 MFT records indexed in **~49 ms**, searched in **~2.0 ms** (3.82 MB string arena).
- **5 Native Pure-Win32 Start Menu Styles**:
  - **Classic 1-Column** (Win95/2000), **Classic 2-Column** (Vista), **Windows XP Luna**, **Windows 7 Aero**, and **Windows 11 Fluent** (Dark & Light, top MFT search pill, 6×3 Pinned grid, `All apps >`, Recommended section).
  - Authentic Open-Shell `SkinDescription.txt` loader compatible with upstream `Src/Skins/*`.
- **Extensible Pure-C Taskbar Plugin SDK (`Plugins\*.dll`)**:
  - Single-symbol C ABI ([`include/openshell/taskbar_plugin.h`](include/openshell/taskbar_plugin.h)) + live taskbar plugin dock.
  - Ships with **`UltraShellPlugin_SysMon.dll`** (live CPU/RAM sparkline) and **`UltraShellPlugin_QuickSearch.dll`** (live `HH:MM:SS` clock + MFT quick-search pill).
- **Zero External Dependencies & Windows XP SP3 (`5.01`) Verified**:
  - Every Win64 (`x86_64`) and Win32 XP SP3 (`i686`, subsystem `5.01`) binary is PE-audited via [`scripts/build_mingw.sh`](scripts/build_mingw.sh) for zero non-Windows DLLs and zero Vista+ static API imports.
  - Unified x64 + x86 **Inno Setup 6** installer script ([`installer/UltraShell.iss`](installer/UltraShell.iss)).

---

## Verified Zero-Dependency & Windows XP SP3 PE Audit

| Binary | Role | Verified PE DLL Imports | WinXP SP3 (`5.01`) |
| --- | --- | --- | --- |
| **`UltraShellMenu.exe`** | Start Menu (Classic / XP Luna / Win7 / Win11), Start Button, Plugin Dock, Settings | `advapi32.dll`, `comctl32.dll`, `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `shell32.dll`, `user32.dll`, `ultrashellhook.dll` | Verified (`5.01`) |
| **`UltraShellMftSvc.exe`** | LocalSystem NTFS `$MFT`/USN Service + Named Pipe IPC | `advapi32.dll`, `kernel32.dll`, `msvcrt.dll` | Verified (`5.01`) |
| **`UltraShellSearch.exe`** | Standalone Everything/UltraSearch CLI | `kernel32.dll`, `msvcrt.dll` | Verified (`5.01`) |
| **`UltraShellHook.dll`** | Win-key interceptor, taskbar styling, Explorer Backspace-Up | `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`Plugins\UltraShellPlugin_SysMon.dll`** | Live CPU/RAM Sparkline Taskbar Plugin | `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`Plugins\UltraShellPlugin_QuickSearch.dll`** | Seconds Clock & MFT Quick-Search Taskbar Plugin | `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |

---

## Building, Testing & Packaging

```bash
# Linux native build & automated unit + 100k MFT benchmark tests:
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux
./build-linux/ultrashell_tests

# Cross-compile Win64 & Win32-XP-SP3 + Taskbar Plugins + PE Import Audit:
./scripts/build_mingw.sh

# Package Unified Windows Installer (on Windows with Inno Setup 6):
iscc installer\UltraShell.iss
```

## Quick Start (Windows)

```powershell
# Optional (recommended): install the LocalSystem MFT Service once as Administrator
UltraShellMftSvc.exe --install

# Launch UltraShell Start Menu, Start Button & Taskbar Plugin Dock:
UltraShellMenu.exe

# Open Settings (switch between Classic, XP Luna, Win7 Aero, Win11 Fluent, MFT & Plugins):
UltraShellMenu.exe -settings

# CLI MFT Search:
UltraShellSearch.exe --service "ext:pdf size:>1mb !temp"
UltraShellSearch.exe --all-ntfs "notepad*.exe"
```

Licensed under the MIT License (preserving original Classic Shell / Open-Shell copyright and license).
