<a href="#"><img src="/Src/Setup/OpenShell.ico" width="80" align="left"/></a>

# Open-Shell Zero-Dependency C/C++ Reimplementation (+ Local NTFS `$MFT` Search)

A clean-room, **zero-dependency C17/C++20** reimplementation of **Open-Shell** (*originally [Classic Shell](http://www.classicshell.net) by Ivo Beltchev* & *[Open-Shell/Open-Shell-Menu](https://github.com/Open-Shell/Open-Shell-Menu)*) with an integrated **direct local NTFS `$MFT` + USN Journal instant search engine** modeled after **JAM UltraSearch** and **Voidtools Everything**.

---

## Why This Fork?

Upstream Open-Shell depends on **Visual C++ ATL** (`atlbase.h`, `atlwin.h`, `atldbcli.h`), **`nlohmann.json`** NuGet packages, **Windows Search (`WSearch`) / OLEDB**, WiX, and HTML Help Workshop.

This reimplementation removes **100% of external dependencies** and replaces slow Windows Search indexing with direct local NTFS `$MFT` parsing:

| Component | Upstream Open-Shell | This Zero-Dependency Reimplementation |
| --- | --- | --- |
| **Language & Runtime** | C++ + Microsoft ATL + NuGet `nlohmann.json` | Pure **C17 / C++20** + stock Win32 APIs only (static CRT, zero external DLLs) |
| **File & Program Search** | Windows Search Service (`WSearch`) via ATL OLEDB (`atldbcli.h`) | Direct local **NTFS `$MFT` raw volume parser** + **`FSCTL_ENUM_USN_DATA`** + live **USN Journal** updates + unprivileged fallback |
| **Standard-User MFT Access** | N/A | Lightweight LocalSystem **`OpenShellMftSvc.exe`** serving sub-ms queries over `\\.\pipe\OpenShellMftSearch` (Everything Service model) |
| **Start Menu UI & Settings** | ATL/WTL dialog & window classes | Pure Win32 GDI + dynamic `dwmapi.dll` (`Classic1`, `Classic2`, `Win7` styles, native Settings window) |
| **Skin Engine** | ATL skin loader | Zero-dependency **`SkinDescription.txt`** parser (reads upstream `Src/Skins/*` directly + built-in presets) |
| **Build Toolchain** | Visual Studio 2022 + ATL + WiX | **CMake + Ninja** with **MinGW-w64 (Win64 & Win32)**, **MSVC**, and **Linux GCC/Clang** (for offline MFT & unit tests) |

---

## Direct Local NTFS `$MFT` & USN Search Engine

Modeled after **JAM UltraSearch** (direct raw `$MFT` reading) and **Voidtools Everything** (`FSCTL_ENUM_USN_DATA` + real-time USN Journal + LocalSystem IPC service):

1. **Pure C17 Raw `$MFT` Parser (`src/mft/mft_parser.c`)**:
   - Reads the NTFS Volume Boot Record (`NTFS    ` BPB) to compute cluster size, MFT starting LCN, and signed negative power-of-2 MFT record size (`-10` → 1024 bytes).
   - Reads MFT Record `#0` (`$MFT`) and decodes its non-resident `$DATA` (`0x80`) **mapping pairs (data runs)** — including fragmented `$MFT` files with positive and negative LCN deltas.
   - Streams aligned 2–4 MiB chunks sequentially, applies **USA (Update Sequence Array) 512-byte sector fixups**, and extracts `$STANDARD_INFORMATION` (`0x10`), `$FILE_NAME` (`0x30`, preferring Win32/POSIX over DOS 8.3 aliases while preserving hard links), and resident/non-resident 64-bit `$DATA` logical file sizes.
   - Also supports offline dumped `$MFT` files (`--mft-file`) and raw NTFS partition images (`--volume-image`) on both Windows and Linux.
2. **Compact In-Memory Index & Live USN Updater (`src/mft/mft_index.cpp`)**:
   - Flat `IndexRecord` array + contiguous UTF-8 original/lowercase string arenas + open-addressed FRN hash table (no per-file heap allocations).
   - On-demand full path reconstruction via parent FRN chains with cycle protection.
   - Real-time `FSCTL_READ_USN_JOURNAL` polling (`CREATE`, `DELETE`, `RENAME_NEW_NAME`) plus optional binary `.osdb` snapshot persistence.
   - **Benchmark**: 100,000 MFT records indexed in **~51 ms**, searched in **~2.0 ms** using **3.8 MB** string arena.
3. **Everything / UltraSearch Query Syntax (`src/mft/search_query.cpp`)**:
   - Multi-term space-separated `AND` (case-insensitive)
   - `|` `OR` operator, `!` exclusion/NOT (`!temp`, `!ext:obj`, `!path:\node_modules\`)
   - `"quoted phrases"`
   - Fast non-backtracking `*` and `?` wildcards
   - Filters: `ext:exe;dll;pdf`, `size:>10mb`, `size:<500kb`, `size:1mb..50mb`, `file:`, `folder:` / `dir:`, `prog:`, `path:\Windows\System32`
   - Relevance ranking: exact/stem/prefix/word-boundary scoring, Start Menu program boost, and persistent MRU launch frequency (`RankStore`).

---

## Built Binaries & Verified Zero-Dependency PE Import Audit

Every Windows binary compiled via `scripts/build_mingw.sh` (both **x64** and **x86**) is audited with `objdump -p` to guarantee **zero non-Windows DLL dependencies** (no `libgcc`, `libstdc++`, `libwinpthread`, `atl*`, `vcruntime*`, or `msvcp*`):

| Binary | Role | Verified PE DLL Imports |
| --- | --- | --- |
| **`OpenShellMenu.exe`** | Native Win32 Start Menu (`Classic1` / `Classic2` / `Win7`), Start Button overlay, Settings UI, and live MFT search host | `advapi32.dll`, `comctl32.dll`, `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `shell32.dll`, `user32.dll`, `openshellhook.dll` |
| **`OpenShellMftSvc.exe`** | LocalSystem Windows Service & `--console` daemon for direct `$MFT`/USN indexing + `\\.\pipe\OpenShellMftSearch` IPC | `advapi32.dll`, `kernel32.dll`, `msvcrt.dll` |
| **`OpenShellSearch.exe`** | Standalone Everything/UltraSearch-style CLI (`--drive`, `--all-ntfs`, `--usn`, `--service`, `--mft-file`, `--volume-image`) | `kernel32.dll`, `msvcrt.dll` |
| **`OpenShellHook.dll`** | Pure Win32 `WH_KEYBOARD_LL` Win-key interceptor, taskbar glass/acrylic helper, and Classic Explorer Backspace-Up hook | `kernel32.dll`, `msvcrt.dll`, `user32.dll` |

---

## Building & Testing

### Linux Native Build & Automated Test Suite
```bash
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux
./build-linux/openshell_tests
```

### Cross-Compile Windows x64 & x86 (with Automated PE Import Audit)
```bash
./scripts/build_mingw.sh
```

### Windows MSVC Build
```powershell
cmake -S . -B build-msvc -A x64
cmake --build build-msvc --config Release
.\build-msvc\Release\openshell_tests.exe
```

---

## Usage (Windows)

```powershell
# Optional (recommended): install the LocalSystem MFT Service once as Administrator
# so unprivileged Start Menu searches read the live NTFS $MFT instantaneously:
OpenShellMftSvc.exe --install

# Launch the Start Menu & Start Button overlay:
OpenShellMenu.exe

# Open Settings dialog directly:
OpenShellMenu.exe -settings

# Search from the command line (via service or direct elevated raw $MFT):
OpenShellSearch.exe --service "ext:pdf size:>1mb !temp"
OpenShellSearch.exe --all-ntfs "notepad*.exe"
OpenShellSearch.exe --mft-file C:\dump\$MFT "ext:docx"
```

---

## Repository Layout

- [`include/openshell/`](include/openshell/) — Public C17/C++20 headers (`mft_parser.h`, `mft_index.hpp`, `search_query.hpp`, `ipc_protocol.hpp`, `settings.hpp`, `skin.hpp`, `menu_model.hpp`, `hook_api.h`, `os_sync.hpp`)
- [`src/mft/`](src/mft/) — Raw NTFS `$MFT` parser, in-memory index, USN updater, Everything/UltraSearch query engine, binary IPC
- [`src/core/`](src/core/) — Settings INI engine, Open-Shell `SkinDescription.txt` parser, Start Menu tree & system catalog
- [`src/menu/`](src/menu/) — Native Win32 `OpenShellMenu.exe`
- [`src/service/`](src/service/) — LocalSystem `OpenShellMftSvc.exe`
- [`src/hook/`](src/hook/) — `OpenShellHook.dll`
- [`src/cli/`](src/cli/) — Cross-platform `OpenShellSearch` CLI
- [`tests/`](tests/) — Automated unit tests, synthetic fragmented NTFS image generator, and 100k-record benchmark
- [`Src/Skins/`](Src/Skins/) — Original upstream Open-Shell skin assets (`Win7Aero7`, `ClassicSkin`, `WinXP`, `Metro7`, `Midnight7`, `FullGlass`, etc.)

Licensed under the MIT License (preserving original Classic Shell / Open-Shell copyright and license).
