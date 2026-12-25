<a href="#"><img src="/Src/Setup/OpenShell.ico" width="80" align="left"/></a>

# UltraShell

**Zero-Dependency C17/C++20 Open-Shell Reimplementation — with Direct Local NTFS `$MFT` Instant Search, Classic/XP/Win7/Win8 Metro/Win11 Start Menus, Custom Backgrounds, RSS Feeds, Virtual Desktops & Pure-C Taskbar Plugins**

*Clean-room C17/C++20 fork & reimplementation of [Open-Shell](https://github.com/Open-Shell/Open-Shell-Menu) (originally [Classic Shell](http://www.classicshell.net) by Ivo Beltchev), replacing Visual C++ ATL, NuGet `nlohmann.json`, and Windows Search (`WSearch`) with pure stock Win32 APIs and direct local NTFS `$MFT` + USN Journal indexing.*

![UltraShell v5.6.0 Dark Mode Settings UI](screenshots/ultrashell_v56_dark_settings.png)
![UltraShell v5.5.0 PowerToys Suite Hub](screenshots/ultrashell_v55_powertoys_hub.png)
![UltraShell v5.4.0 Independent Watermark-Free Shell, Pinned Taskbar & Drag-to-Create Widgets](screenshots/ultrashell_v54_independent_shell.png)

---

## Highlights (v5.6.0)

- **12+ Upstream Open-Shell Community Issues Resolved**:
  - **Dark Mode Settings UI (`#2560`)**: Obsidian dark Settings window with dynamic `dwmapi.dll` `DWMWA_USE_IMMERSIVE_DARK_MODE` title bar and live Dark/Light toggle (`SettingsDarkMode=1`).
  - **High-DPI 2K/4K Scaling (`#2593`)**: Dynamic `GetDpiForSystem` (XP `GetDeviceCaps` fallback) scaling for the Custom Start Button, Independent Taskbar, and Taskbar Plugin Dock.
  - **Fullscreen Game Auto-Hide (`#2590`)**: Independent Taskbar automatically drops to `HWND_BOTTOM` behind exclusive & borderless fullscreen apps/games (`TaskbarFullscreenHide=1`).
  - **Automatic Explorer Restart Recovery (`#2571`)**: Handles `RegisterWindowMessageW(L"TaskbarCreated")` to automatically restore tray icon, taskbar styling, and shell overlays if `explorer.exe` restarts.
  - **Pure-C++20 MS-SHLLINK `.lnk` Target Resolver (`#2564`)** (`src/core/lnk_resolver.cpp`): Zero-COM binary shortcut parser powering *"Open Target Program Location (.lnk)"* right-click action.
  - **Zero `Win+Shift` / `Shift+Win` Hotkey Leakage (`#2569`)**: Hardened modifier combination tracking in `UltraShellHook.dll`.
  - **Clear Recent Items (`#2116`)**, **Type-to-Search Anywhere (`#907`)**, **Custom `IncludedFolders` Search Filtering (`#123`)**, **Built-in God Mode (`#1975`)**, **Complete `-help`/`--help`/`/?` CLI Reference (`#1681`/`#438`)**, **Configurable Start Button Mouse-Up vs Mouse-Down (`#2572`)**, and **Per-User Non-Admin Installer Mode (`#138`)**.
- **Daily Upstream Issue Watcher, Auto-Fixer & Patch Releaser** ([`scripts/upstream_issue_ledger.json`](scripts/upstream_issue_ledger.json), [`.github/workflows/zero-dep-build.yml`](.github/workflows/zero-dep-build.yml)):
  - Runs daily at **9:00 AM (America/Vancouver)** via Antigravity scheduled automation (zero external LLM API keys required), scanning `Open-Shell/Open-Shell-Menu`, `coddec/Classic-Shell`, and local `testednation/Open-Shell-Menu` issues.
  - Implements actionable fixes cleanly in zero-dependency C17/C++20, verifies native Linux unit tests + MinGW Win64/Win32-XP-SP3 (`5.01`) PE import audits, commits & pushes to `zero-dep-mft-reimpl`, cuts a new tagged GitHub Release (`v5.6.x`) via Actions, and records every resolved issue in `scripts/upstream_issue_ledger.json`.
- **Grab & Remove (`Ctrl+Shift+X` / `-grab`) + Widget Grab-to-Trash** (`src/menu/powertoys_win32.cpp`, `src/menu/dashboard_win32.cpp`):
  - Target any application window or floating desktop widget on screen: **Left-Drag** grabs and moves any window live (even borderless/off-screen titlebars), **Right-Click** opens quick actions (Snap with FancyZones, Always-On-Top, Pin to Taskbar, Close, Force Remove), and **Shift+Click / `Del`** removes the widget or force-terminates the target window via 4-tier TrustedInstaller escalation with OS safety guardrails.
  - Every floating desktop widget includes a **1-click `[x]` remove button**, a **bottom-right grab-to-resize grip**, and a live red **Drag-to-Trash Drop Zone** at top-center while dragging.
- **Built-in Zero-Dependency PowerToys Suite (`Ctrl+Shift+P` / `-powertoys` / Taskbar `[PT]`)** (`src/core/powertoys.cpp`, `src/menu/powertoys_win32.cpp`):
  - **Color Picker (`Ctrl+Shift+C`)**: Live 8× pixel magnifier loupe sampling any screen pixel to `#HEX`, `rgb()`, `hsl()`, clipboard copy, and clickable swatch history.
  - **FancyZones Window Snapper (`Ctrl+Shift+Z`)**: 5 pure-C++20 work-area layouts (**2-Column Focus**, **3-Column Ultrawide**, **Priority Grid 60/40**, **2×2 Quad**, **3×2 Studio**) with click or `1`–`6` key snapping.
  - **Always-On-Top (`Ctrl+Shift+T`)**: Instant `WS_EX_TOPMOST` pin toggle for the active window.
  - **Screen Ruler (`Ctrl+Shift+R`)**: Live pixel measurement overlay (`W × H px`, diagonal distance, angle, simplified aspect ratio) with copy to clipboard.
  - **Keep Awake** (`SetThreadExecutionState` system + display awake toggle) & **Clipboard Plain-Text Cleaner** (`Plain Trim`, `UPPERCASE`, `lowercase`, `Title Case`, `Remove Blank Lines`, `Single Line`).
- **Independent Shell Mode with Watermark-Free Wallpaper (`-shell`, `-install-shell`, `-restore-explorer`)** (`src/menu/shell_win32.cpp`):
  - Renders its own full-screen bottom-most desktop canvas (`UltraShell_DesktopCanvas`, `HWND_BOTTOM`) directly via pure GDI (Dual-Color Gradient with 7 presets, Solid color, or custom `.bmp` via `LoadImageW` + `StretchBlt`/`HALFTONE`) without relying on `explorer.exe` or Windows wallpaper APIs — completely covering Windows activation/test-mode watermarks.
  - Supports reversible per-user Windows Shell registration (`HKCU\Software\Microsoft\Windows NT\CurrentVersion\Winlogon\Shell`) via `UltraShellMenu.exe -install-shell` and instant rollback via `UltraShellMenu.exe -restore-explorer`.
- **Independent UltraShell Pinned Taskbar (`UltraShell_Taskbar`)**:
  - Full-width bottom taskbar with `SHAppBarMessage` work-area reservation, Start Orb / XP `start` button, **Pinned Apps Strip** (left-click launch, right-click Launch/Admin/Move Left/Move Right/Unpin, `[+]` dynamic `comdlg32.dll` file picker, `[PT]` PowerToys Hub pill, `WM_DROPFILES` drag-and-drop pinning, and Start Menu right-click *"Pin to UltraShell Taskbar"*), live running window buttons, and all **5 live C17 taskbar plugins** embedded directly.
- **Drag-to-Create Widgets (`WidgetKind::AppLauncher` + 7 Dashboard Widgets)**:
  - Click-and-drag a rubber-band rectangle anywhere on the Independent Desktop Canvas (with live glowing cyan dimension HUD) and release to spawn any of 8 floating widgets at that exact dragged `(x, y, w, h)` on the active Virtual Desktop (or pinned `ALL`), or drop any file/app onto the desktop to create an instant `AppLauncher` widget.
- **Double-ESC Force Close with TrustedInstaller Privileges** + **Tesla / OpenDeck Dashboard (`-dashboard`)** + **Direct Local NTFS `$MFT` + USN Journal Instant Search** + **6 Start Menu Styles** (Classic1/2, WinXP, Win7, Win8 Metro, Win11) + **Live RSS & Virtual Desktops**:
  - Zero external dependencies; all 9 Win64 (`x86_64`) and Win32 XP SP3 (`i686`, subsystem `5.01`) binaries are PE-audited via [`scripts/build_mingw.sh`](scripts/build_mingw.sh) for zero non-Windows DLLs and zero Vista+ static API imports.

---

## Verified Zero-Dependency & Windows XP SP3 PE Audit

| Binary | Role | Verified PE DLL Imports | WinXP SP3 (`5.01`) |
| --- | --- | --- | --- |
| **`UltraShellMenu.exe`** | PowerToys Suite, Independent Shell, Pinned Taskbar, Drag Widgets, Start Menu (6 styles), OpenDeck Dashboard, RSS & Virtual Desktops | `advapi32.dll`, `comctl32.dll`, `gdi32.dll`, `kernel32.dll`, `msvcrt.dll`, `shell32.dll`, `user32.dll`, `ultrashellhook.dll` | Verified (`5.01`) |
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

# Launch UltraShell PowerToys Suite or individual PowerToys directly:
UltraShellMenu.exe -powertoys      # Ctrl+Shift+P
UltraShellMenu.exe -grab           # Ctrl+Shift+X (Grab & Remove Window/Widget)
UltraShellMenu.exe -colorpicker    # Ctrl+Shift+C (Live 8x Color Loupe)
UltraShellMenu.exe -fancyzones     # Ctrl+Shift+Z (Window Snap Grid)
UltraShellMenu.exe -ruler          # Ctrl+Shift+R (Screen Pixel Ruler)

# Optional: register UltraShell as your per-user Windows shell (reversible anytime):
UltraShellMenu.exe -install-shell
UltraShellMenu.exe -restore-explorer

# CLI MFT Search & TrustedInstaller Force Close:
UltraShellSearch.exe --service "ext:pdf size:>1mb !temp"
UltraShellSearch.exe --kill-pid 1234
```

Licensed under the MIT License (preserving original Classic Shell / Open-Shell copyright and license).
