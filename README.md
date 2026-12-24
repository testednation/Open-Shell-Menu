<a href="#"><img src="/Src/Setup/OpenShell.ico" width="80" align="left"/></a>

# Open-Shell Zero-Dependency C/C++ Reimplementation (+ Local NTFS `$MFT` Search, XP/Win7/Win11 Menus & Taskbar Plugins)

A clean-room, **zero-dependency C17/C++20** reimplementation of **Open-Shell** (*originally [Classic Shell](http://www.classicshell.net) by Ivo Beltchev* & *[Open-Shell/Open-Shell-Menu](https://github.com/Open-Shell/Open-Shell-Menu)*) featuring:
- **Direct local NTFS `$MFT` + live USN Journal instant search** (like **JAM UltraSearch** and **Voidtools Everything**)
- **5 Native Win32 Start Menu Styles**: **Classic 1-Column**, **Classic 2-Column**, **Windows XP Luna**, **Windows 7 Aero**, and **Windows 11 Fluent** (Dark & Light)
- **Extensible Pure-C Taskbar Plugin ABI (`Plugins\*.dll`)** with a live taskbar dock and two built-in zero-dependency C17 widgets (**CPU/RAM Sparkline** and **Seconds Clock + MFT Quick-Search Pill**)
- **Windows XP SP3 (`5.01`) through Windows 11 24H2+** support (32-bit x86 & 64-bit x64) with verified zero external DLL dependencies and a unified **Inno Setup 6** installer.

---

## Why This Fork?

Upstream Open-Shell depends on **Visual C++ ATL** (`atlbase.h`, `atlwin.h`, `atldbcli.h`), **`nlohmann.json`** NuGet packages, **Windows Search (`WSearch`) / OLEDB**, WiX, and HTML Help Workshop.

| Component | Upstream Open-Shell | This Zero-Dependency Reimplementation |
| --- | --- | --- |
| **Language & Runtime** | C++ + Microsoft ATL + NuGet `nlohmann.json` | Pure **C17 / C++20** + stock Win32 APIs only (static CRT, zero external DLLs) |
| **Start Menu Styles** | Classic1, Classic2, Win7 | **Classic1**, **Classic2**, **Windows XP Luna**, **Windows 7 Aero**, and **Windows 11 Fluent** (Dark & Light) |
| **File & Program Search** | Windows Search (`WSearch`) via ATL OLEDB | Direct local **NTFS `$MFT` raw volume parser** + **`FSCTL_ENUM_USN_DATA`** + live **USN Journal** + unprivileged fallback |
| **Standard-User MFT Access** | N/A | LocalSystem **`OpenShellMftSvc.exe`** serving sub-ms queries over `\\.\pipe\OpenShellMftSearch` |
| **Taskbar Plugins** | Not supported | Pure-C ABI (`include/openshell/taskbar_plugin.h`) + live taskbar dock + built-in **SysMon** & **QuickSearch/Clock** DLLs |
| **OS Compatibility** | Windows 7–11 | **Windows XP SP3 (subsystem 5.01 verified)** through **Windows 11 24H2+** (x86 & x64) |
| **Installer & Build** | Visual Studio 2022 + ATL + WiX | **CMake + Ninja** (MinGW-w64 / MSVC / Linux GCC) + unified **Inno Setup 6** (`installer/OpenShellZero.iss`) |

---

## Direct Local NTFS `$MFT` & USN Search Engine

1. **Pure C17 Raw `$MFT` Parser (`src/mft/mft_parser.c`)**:
   - Reads the NTFS Volume Boot Record (`NTFS    `), decodes MFT Record `#0` non-resident `$DATA` **data runs** (supporting arbitrary `$MFT` fragmentation and negative LCN deltas), streams aligned 2–4 MiB chunks, applies **USA 512-byte sector fixups**, and extracts `$STANDARD_INFORMATION`, `$FILE_NAME` (preferring Win32/POSIX over DOS 8.3 while keeping hard links), and 64-bit `$DATA` sizes.
   - Supports live `\\.\X:` raw volume reads, `FSCTL_ENUM_USN_DATA`, offline dumped `$MFT` files (`--mft-file`), and raw NTFS images (`--volume-image`).
2. **Compact In-Memory Index & Live USN Updater (`src/mft/mft_index.cpp`)**:
   - Flat `IndexRecord` array + contiguous UTF-8 string arenas + open-addressed FRN hash table + on-demand parent-FRN path reconstruction + live `FSCTL_READ_USN_JOURNAL` updates + `.osdb` snapshots.
   - **Benchmark**: 100,000 MFT records indexed in **~49 ms**, searched in **~2.0 ms** (3.82 MB arena).
3. **Everything / UltraSearch Query Syntax (`src/mft/search_query.cpp`)**:
   - `term1 term2` (AND), `a | b` (OR), `!exclude` (NOT), `"exact phrase"`, `*`/`?` wildcards, `ext:exe;dll;pdf`, `size:>10mb`, `size:1mb..50mb`, `file:`, `folder:`, `prog:`, `path:\Windows\System32`, plus persistent MRU ranking.

---

## Taskbar Plugin SDK (Pure C ABI)

Drop any `.dll` implementing `os_taskbar_plugin_get_v1` (from [`include/openshell/taskbar_plugin.h`](include/openshell/taskbar_plugin.h)) into the `Plugins\` folder next to `OpenShellMenu.exe`:

- **`Plugins\OpenShellPlugin_SysMon.dll`** ([`src/plugins/sysmon_plugin.c`](src/plugins/sysmon_plugin.c)) — Live CPU% & RAM% readout with rolling sparkline (left-click opens Task Manager; right-click opens Settings).
- **`Plugins\OpenShellPlugin_QuickSearch.dll`** ([`src/plugins/quicksearch_plugin.c`](src/plugins/quicksearch_plugin.c)) — Live `HH:MM:SS` seconds clock + indexed MFT count pill (left-click opens Start Menu focused on instant MFT search).

---

## Verified Zero-Dependency & Windows XP SP3 PE Audit

Every Win64 (`x86_64`) and Win32 XP SP3 (`i686`, subsystem `5.01`) binary built by [`scripts/build_mingw.sh`](scripts/build_mingw.sh) is automatically audited with `objdump -p` for zero external DLLs and zero Vista+ static API imports:

| Binary | Role | Verified PE DLL Imports | WinXP SP3 (`5.01`) |
| --- | --- | --- | --- |
| **`OpenShellMenu.exe`** | Start Menu (Classic / XP Luna / Win7 / Win11), Start Button, Plugin Dock, Settings | `advapi32.dll`, `comctl32.dll`, `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `shell32.dll`, `user32.dll`, `openshellhook.dll` | Verified (`5.01`) |
| **`OpenShellMftSvc.exe`** | LocalSystem NTFS `$MFT`/USN Service + Named Pipe IPC | `advapi32.dll`, `kernel32.dll`, `msvcrt.dll` | Verified (`5.01`) |
| **`OpenShellSearch.exe`** | Standalone Everything/UltraSearch CLI | `kernel32.dll`, `msvcrt.dll` | Verified (`5.01`) |
| **`OpenShellHook.dll`** | Win-key interceptor, taskbar styling, Explorer Backspace-Up | `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`Plugins\OpenShellPlugin_SysMon.dll`** | Live CPU/RAM Sparkline Taskbar Plugin | `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |
| **`Plugins\OpenShellPlugin_QuickSearch.dll`** | Seconds Clock & MFT Quick-Search Taskbar Plugin | `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `user32.dll` | Verified (`5.01`) |

---

## Building, Testing & Packaging

```bash
# Linux native build & automated unit + 100k MFT benchmark tests:
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux
./build-linux/openshell_tests

# Cross-compile Win64 & Win32-XP-SP3 + Taskbar Plugins + PE Import Audit:
./scripts/build_mingw.sh

# Package Unified Windows Installer (on Windows with Inno Setup 6):
iscc installer\OpenShellZero.iss
```

Licensed under the MIT License (preserving original Classic Shell / Open-Shell copyright and license).
