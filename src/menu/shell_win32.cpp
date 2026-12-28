/*
 * UltraShell Zero-Dependency Reimplementation
 * Independent Watermark-Free Desktop Shell, Pinned Taskbar & Drag-to-Create Widgets
 *
 * Pure Win32 GDI + stock APIs (kernel32, user32, gdi32, shell32, advapi32).
 * Dynamic LoadLibraryW("comdlg32.dll") for file pickers -> 100% WinXP SP3 (5.01) safe.
 *
 * Features:
 *  1. Independent Desktop Canvas (UltraShell_DesktopCanvas):
 *     - Renders its own watermark-free wallpaper (Gradient, Solid, or custom .bmp via GDI)
 *     - Always bottom-most (HWND_BOTTOM), covering Windows desktop & activation/test watermarks
 *     - Click-and-drag rubber-band selection box anywhere on desktop -> Widget Picker popup
 *       spawns any of 8 floating widgets at the exact dragged rectangle
 *     - Drag-and-drop any file/app onto desktop -> instant AppLauncher floating widget
 *     - Right-click desktop menu for wallpaper presets, custom .bmp, widget creation, dashboard
 *  2. Independent Full-Width UltraShell Taskbar (UltraShell_Taskbar):
 *     - Start Button / Orb + Pinned Apps strip (left-click launch, right-click Unpin/Move/Admin)
 *     - [+] Browse-to-Pin button (dynamic comdlg32.dll) + WM_DROPFILES drag-and-drop pinning
 *     - Live running window buttons (activate, minimize, pin, close, TrustedInstaller force-close)
 *     - Hosts all loaded C17 taskbar plugin DLLs ([DECK], [1][2][3][4], RSS, SysMon, QuickSearch)
 *     - SHAppBarMessage work-area reservation so maximized windows never overlap the taskbar
 *  3. Reversible Per-User Shell Registration (HKCU\...\Winlogon\Shell)
 */
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef UNICODE
#  define UNICODE
#endif
#ifndef _UNICODE
#  define _UNICODE
#endif

#include "shell_win32.hpp"
#include "dashboard_win32.hpp"
#include "openshell/dashboard.hpp"
#include "openshell/process_killer.hpp"
#include "openshell/icon_cache_win32.hpp"
#include "openshell/omni_win32.hpp"

#include <windowsx.h>
#include <shellapi.h>
#include <commdlg.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace openshell {

namespace {

constexpr const wchar_t* kDesktopClass = L"UltraShell_DesktopCanvas";
constexpr const wchar_t* kTaskbarClass = L"UltraShell_Taskbar";
constexpr int kTaskbarHeight = 44;
constexpr UINT WM_ULTRASHELL_APPBAR = WM_APP + 142;

/* Context menu IDs */
constexpr UINT IDM_DT_WIDGET_BASE      = 5100; /* +0..7 create widget on active desktop */
constexpr UINT IDM_DT_WIDGET_ALL_BASE  = 5120; /* +0..7 create widget pinned to ALL desktops */
constexpr UINT IDM_DT_WALL_PRESET_BASE = 5200; /* +0..6 built-in gradient presets */
constexpr UINT IDM_DT_WALL_BROWSE_BMP  = 5220;
constexpr UINT IDM_DT_PIN_APP          = 5221;
constexpr UINT IDM_DT_DASHBOARD        = 5222;
constexpr UINT IDM_DT_TOGGLE_WIDGETS   = 5223;
constexpr UINT IDM_DT_POWERTOYS        = 5225;
constexpr UINT IDM_DT_SETTINGS         = 5224;

constexpr UINT IDM_TB_PIN_LAUNCH       = 5301;
constexpr UINT IDM_TB_PIN_ADMIN        = 5302;
constexpr UINT IDM_TB_PIN_LEFT         = 5303;
constexpr UINT IDM_TB_PIN_RIGHT        = 5304;
constexpr UINT IDM_TB_PIN_REMOVE       = 5305;
constexpr UINT IDM_TB_PIN_BROWSE       = 5306;
constexpr UINT IDM_TB_TOGGLE_LABELS     = 5310; /* coddec/Classic-Shell#49: toggle button labels */
constexpr UINT IDM_TB_TOGGLE_LOCK       = 5320; /* Lock/Unlock taskbar */
constexpr UINT IDM_TB_SZ_COMPACT        = 5321; /* Compact (32 px) */
constexpr UINT IDM_TB_SZ_NORMAL         = 5322; /* Normal (44 px) */
constexpr UINT IDM_TB_SZ_LARGE          = 5323; /* Large (56 px) */
constexpr UINT IDM_TB_SZ_DOUBLE         = 5324; /* Double-Row (72 px) */
constexpr UINT IDM_TB_SZ_TRIPLE         = 5325; /* Triple-Row (96 px) */

constexpr UINT IDM_TB_WIN_ACTIVATE     = 5401;
constexpr UINT IDM_TB_WIN_PIN          = 5402;
constexpr UINT IDM_TB_WIN_CLOSE        = 5403;
constexpr UINT IDM_TB_WIN_FORCE_CLOSE  = 5404;

struct WallPreset {
    const wchar_t* name;
    uint32_t       c1;
    uint32_t       c2;
};

static const WallPreset kWallPresets[7] = {
    { L"Midnight Obsidian (Default)", 0x0B192CU, 0x050A14U },
    { L"Deep Ocean Cyan",             0x082F49U, 0x03101CU },
    { L"Emerald Matrix",              0x064E3BU, 0x021712U },
    { L"Aurora Indigo",               0x1E1B4BU, 0x09071AU },
    { L"Crimson Dusk",                0x4C0519U, 0x16050AU },
    { L"Carbon Slate",                0x1F2937U, 0x0B0F17U },
    { L"Royal Cobalt",                0x172554U, 0x060C22U }
};

inline COLORREF rgb_c(uint32_t rgb) {
    return RGB((rgb >> 16) & 0xFFU, (rgb >> 8) & 0xFFU, rgb & 0xFFU);
}

std::wstring utf8_w(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

std::string w_utf8(const wchar_t* ws) {
    if (!ws || !*ws) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws, -1, &out[0], n, nullptr, nullptr);
    return out;
}

std::string lower_ascii(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string basename_of(const std::string& p) {
    size_t pos = p.find_last_of("\\/");
    return (pos == std::string::npos) ? p : p.substr(pos + 1);
}

std::string friendly_app_label(const std::string& target) {
    std::string base = basename_of(target);
    std::string low = lower_ascii(base);
    if (low == "explorer.exe") return "Explorer";
    if (low == "cmd.exe")      return "Terminal";
    if (low == "powershell.exe" || low == "pwsh.exe") return "PowerShell";
    if (low == "notepad.exe")  return "Notepad";
    if (low == "taskmgr.exe")  return "TaskMgr";
    if (low == "control.exe")  return "Control";
    if (low == "calc.exe")     return "Calc";
    if (low == "mspaint.exe")  return "Paint";
    if (low == "regedit.exe")  return "RegEdit";

    size_t dot = base.find_last_of('.');
    if (dot != std::string::npos && dot > 0) base.resize(dot);
    if (!base.empty() && base[0] >= 'a' && base[0] <= 'z') {
        base[0] = static_cast<char>(base[0] - 'a' + 'A');
    }
    return base.empty() ? "App" : base;
}

std::string app_monogram(const std::string& target) {
    std::string lbl = friendly_app_label(target);
    std::string low = lower_ascii(basename_of(target));
    if (low == "explorer.exe") return "EXP";
    if (low == "cmd.exe")      return "CMD";
    if (low == "notepad.exe")  return "NOT";
    if (low == "taskmgr.exe")  return "TSK";
    if (low == "control.exe")  return "CTL";
    std::string m;
    for (char c : lbl) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            m.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
            if (m.size() == 3) break;
        }
    }
    return m.empty() ? "APP" : m;
}

COLORREF app_badge_color(const std::string& target) {
    static const COLORREF kPal[8] = {
        RGB(14, 165, 233), /* Sky */
        RGB(16, 185, 129), /* Emerald */
        RGB(99, 102, 241), /* Indigo */
        RGB(245, 158, 11), /* Amber */
        RGB(236, 72, 153), /* Pink */
        RGB(6, 182, 212),  /* Cyan */
        RGB(139, 92, 246), /* Violet */
        RGB(249, 115, 22)  /* Orange */
    };
    uint32_t h = 2166136261U;
    for (char c : lower_ascii(basename_of(target))) {
        h ^= static_cast<uint8_t>(c);
        h *= 16777619U;
    }
    return kPal[h % 8U];
}

/* Dynamic comdlg32.dll file picker (zero static comdlg32 import -> XP SP3 safe) */
std::string browse_file_dialog(HWND owner, const wchar_t* title, const wchar_t* filter) {
    HMODULE hComDlg = LoadLibraryW(L"comdlg32.dll");
    if (!hComDlg) return {};
    typedef BOOL (WINAPI *PFN_GetOpenFileNameW)(LPOPENFILENAMEW);
    auto fn = reinterpret_cast<PFN_GetOpenFileNameW>(
        reinterpret_cast<void*>(GetProcAddress(hComDlg, "GetOpenFileNameW")));
    std::string result;
    if (fn) {
        wchar_t buf[MAX_PATH] = {};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = owner;
        ofn.lpstrFilter = filter;
        ofn.lpstrFile = buf;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrTitle = title;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
        if (fn(&ofn)) {
            result = w_utf8(buf);
        }
    }
    FreeLibrary(hComDlg);
    return result;
}

void fill_rect_c(HDC hdc, const RECT& r, COLORREF c) {
    HBRUSH br = CreateSolidBrush(c);
    FillRect(hdc, &r, br);
    DeleteObject(br);
}

void draw_round_box(HDC hdc, const RECT& r, COLORREF fill, COLORREF border, int rad = 8) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, pen);
    RoundRect(hdc, r.left, r.top, r.right, r.bottom, rad, rad);
    SelectObject(hdc, op);
    SelectObject(hdc, ob);
    DeleteObject(pen);
    DeleteObject(br);
}

/* Pure GDI vertical dual-color gradient (zero msimg32.dll dependency) */
void fill_vgradient(HDC hdc, const RECT& r, COLORREF c1, COLORREF c2) {
    int h = r.bottom - r.top;
    if (h <= 0) return;
    int r1 = GetRValue(c1), g1 = GetGValue(c1), b1 = GetBValue(c1);
    int r2 = GetRValue(c2), g2 = GetGValue(c2), b2 = GetBValue(c2);
    int steps = std::min(h, 192);
    for (int i = 0; i < steps; ++i) {
        int y0 = r.top + (i * h) / steps;
        int y1 = r.top + ((i + 1) * h) / steps;
        if (y1 <= y0) y1 = y0 + 1;
        int rr = r1 + ((r2 - r1) * i) / std::max(1, steps - 1);
        int gg = g1 + ((g2 - g1) * i) / std::max(1, steps - 1);
        int bb = b1 + ((b2 - b1) * i) / std::max(1, steps - 1);
        RECT band = { r.left, y0, r.right, y1 };
        SetBkColor(hdc, RGB(rr, gg, bb));
        ExtTextOutW(hdc, 0, 0, ETO_OPAQUE, &band, nullptr, 0, nullptr);
    }
}

struct RunningWindow {
    HWND        hwnd = nullptr;
    std::string title;
    std::string exe_name;
    bool        is_active = false;
};

enum TbHitKind {
    TBH_NONE = 0,
    TBH_START,
    TBH_PINNED_APP,
    TBH_ADD_PIN,
    TBH_POWERTOYS,
    TBH_RUNNING_WIN,
    TBH_PLUGIN_AREA,
    TBH_CLOCK
};

struct TbHit {
    RECT        rc{};
    TbHitKind   kind = TBH_NONE;
    int         index = 0;
    HWND        target_hwnd = nullptr;
    std::string target_path;
};

struct ShellState {
    HINSTANCE          hInst = nullptr;
    HWND               hwnd_host = nullptr;
    HWND               hwnd_desktop = nullptr;
    HWND               hwnd_taskbar = nullptr;
    ShellHostCallbacks cb{};
    bool               appbar_registered = false;

    /* Cached wallpaper bitmap (pure GDI) */
    HBITMAP            hbm_wall = nullptr;
    std::string        hbm_wall_path;
    int                hbm_wall_w = 0;
    int                hbm_wall_h = 0;

    /* Desktop drag-to-create widget state */
    bool               dragging = false;
    POINT              drag_start{};
    POINT              drag_cur{};
    bool               demo_drag = false;
    RECT               demo_drag_rc{};

    /* Taskbar state */
    std::vector<RunningWindow> running_windows;
    std::vector<TbHit>         tb_hits;
    int                        tb_hover_hit = -1;
    RECT                       plugin_dock_rc{};
    int                        plugin_hover_idx = -1;
    bool                       is_resizing_tb = false;
    int                        tb_resize_start_x = 0;
    int                        tb_resize_start_y = 0;
    int                        tb_resize_start_size = 0;

    /* Cached GDI fonts */
    HFONT f_title = nullptr;
    HFONT f_bold  = nullptr;
    HFONT f_main  = nullptr;
    HFONT f_small = nullptr;
    HFONT f_glyph = nullptr;
};

ShellState g_shell;

uint32_t host_active_desktop() {
    return g_shell.cb.get_active_desktop ? g_shell.cb.get_active_desktop(g_shell.cb.ctx) : 0;
}

std::string host_desktop_label(uint32_t idx) {
    static const char* kNames[4] = { "Main", "Work", "Media", "Focus" };
    if (g_shell.cb.get_desktop_name) {
        std::string n = g_shell.cb.get_desktop_name(g_shell.cb.ctx, idx);
        if (!n.empty() && n.rfind("Desktop ", 0) != 0) return n;
    }
    if (idx < 4) return kNames[idx];
    char buf[24];
    std::snprintf(buf, sizeof(buf), "Desk %u", idx + 1);
    return buf;
}

void reload_wallpaper_bitmap_if_needed() {
    if (!g_shell.cb.settings) return;
    const auto& s = *g_shell.cb.settings;
    if (s.desktop_wall_mode != BackgroundMode::ImageBmp || s.desktop_wall_bmp.empty()) {
        if (g_shell.hbm_wall) {
            DeleteObject(g_shell.hbm_wall);
            g_shell.hbm_wall = nullptr;
            g_shell.hbm_wall_path.clear();
        }
        return;
    }
    if (g_shell.hbm_wall && g_shell.hbm_wall_path == s.desktop_wall_bmp) return;

    if (g_shell.hbm_wall) {
        DeleteObject(g_shell.hbm_wall);
        g_shell.hbm_wall = nullptr;
    }
    g_shell.hbm_wall_path = s.desktop_wall_bmp;
    g_shell.hbm_wall = reinterpret_cast<HBITMAP>(LoadImageW(
        nullptr, utf8_w(s.desktop_wall_bmp).c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE));
    if (g_shell.hbm_wall) {
        BITMAP bm{};
        GetObjectW(g_shell.hbm_wall, sizeof(bm), &bm);
        g_shell.hbm_wall_w = bm.bmWidth;
        g_shell.hbm_wall_h = bm.bmHeight;
    }
}

int get_shell_dpi() {
    /* Dynamic GetDpiForSystem on Win10+, seamless GetDeviceCaps fallback on XP SP3 -> Win8.1 */
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (hUser) {
        typedef UINT (WINAPI *PFN_GetDpiForSystem)();
        auto fn = reinterpret_cast<PFN_GetDpiForSystem>(
            reinterpret_cast<void*>(GetProcAddress(hUser, "GetDpiForSystem")));
        if (fn) {
            UINT d = fn();
            if (d >= 96 && d <= 480) return static_cast<int>(d);
        }
    }
    HDC hdc = GetDC(nullptr);
    int dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
    if (hdc) ReleaseDC(nullptr, hdc);
    return (dpi >= 96 && dpi <= 480) ? dpi : 96;
}

using openshell::scaled_taskbar_height;

bool is_over_taskbar_resize_border(HWND hwnd, POINT pt) {
    if (!g_shell.cb.settings || g_shell.cb.settings->taskbar_locked) return false;
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    TaskbarEdge edge = g_shell.cb.settings->taskbar_edge;
    if (edge == TaskbarEdge::Bottom) {
        return (pt.y >= 0 && pt.y <= 6);
    } else if (edge == TaskbarEdge::Top) {
        return (pt.y >= h - 6 && pt.y <= h);
    } else if (edge == TaskbarEdge::Left) {
        return (pt.x >= w - 6 && pt.x <= w);
    } else if (edge == TaskbarEdge::Right) {
        return (pt.x >= 0 && pt.x <= 6);
    }
    return false;
}

/* Upstream Open-Shell #2590: detect exclusive/borderless fullscreen windows so taskbar doesn't cover bottom */
bool is_foreground_fullscreen() {
    HWND fg = GetForegroundWindow();
    if (!fg || !IsWindow(fg) || !IsWindowVisible(fg)) return false;
    if (fg == g_shell.hwnd_desktop || fg == g_shell.hwnd_taskbar || fg == g_shell.hwnd_host) return false;

    wchar_t cls[128] = {};
    GetClassNameW(fg, cls, 128);
    std::string cls8 = w_utf8(cls);
    if (is_protected_window_class(cls8)) return false;

    RECT wr{};
    if (!GetWindowRect(fg, &wr)) return false;
    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    return (wr.left <= 0 && wr.top <= 0 && wr.right >= sw && wr.bottom >= sh);
}

void register_appbar(bool enable) {
    if (!g_shell.hwnd_taskbar || !IsWindow(g_shell.hwnd_taskbar)) return;
    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int tbh = scaled_taskbar_height();

    if (enable && !g_shell.appbar_registered) {
        APPBARDATA abd{};
        abd.cbSize = sizeof(abd);
        abd.hWnd = g_shell.hwnd_taskbar;
        abd.uCallbackMessage = WM_ULTRASHELL_APPBAR;
        SHAppBarMessage(ABM_NEW, &abd);

        abd.uEdge = ABE_BOTTOM;
        abd.rc.left = 0;
        abd.rc.top = sh - tbh;
        abd.rc.right = sw;
        abd.rc.bottom = sh;
        SHAppBarMessage(ABM_QUERYPOS, &abd);
        abd.rc.top = abd.rc.bottom - tbh;
        SHAppBarMessage(ABM_SETPOS, &abd);
        g_shell.appbar_registered = true;
    } else if (!enable && g_shell.appbar_registered) {
        APPBARDATA abd{};
        abd.cbSize = sizeof(abd);
        abd.hWnd = g_shell.hwnd_taskbar;
        SHAppBarMessage(ABM_REMOVE, &abd);
        g_shell.appbar_registered = false;
    }
}

/* ============================================================================
 * PART 1: INDEPENDENT WATERMARK-FREE DESKTOP CANVAS & DRAG-TO-CREATE WIDGETS
 * ============================================================================ */

void paint_drag_hud(HDC hdc, const RECT& r, uint32_t active_desk) {
    int left   = std::min(r.left, r.right);
    int top    = std::min(r.top, r.bottom);
    int right  = std::max(r.left, r.right);
    int bottom = std::max(r.top, r.bottom);
    int w = right - left;
    int h = bottom - top;
    if (w < 8 || h < 8) return;

    RECT box = { left, top, right, bottom };

    /* Subtle obsidian-cyan interior card */
    draw_round_box(hdc, box, RGB(12, 34, 56), RGB(56, 189, 248), 10);

    /* Crisp 2px glowing cyan outer border */
    HPEN outer_pen = CreatePen(PS_SOLID, 2, RGB(56, 189, 248));
    HGDIOBJ op = SelectObject(hdc, outer_pen);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    RoundRect(hdc, left, top, right, bottom, 10, 10);
    SelectObject(hdc, op);
    DeleteObject(outer_pen);

    /* Subtle inner dashed framing guide */
    if (w > 40 && h > 40) {
        HPEN dash_pen = CreatePen(PS_DOT, 1, RGB(14, 116, 144));
        op = SelectObject(hdc, dash_pen);
        SetBkMode(hdc, TRANSPARENT);
        Rectangle(hdc, left + 8, top + 8, right - 8, bottom - 8);
        SelectObject(hdc, op);
        DeleteObject(dash_pen);
    }
    SelectObject(hdc, ob);

    /* 4 bright corner resize handles */
    auto draw_handle = [&](int hx, int hy) {
        RECT hr = { hx - 4, hy - 4, hx + 4, hy + 4 };
        fill_rect_c(hdc, hr, RGB(125, 211, 252));
    };
    draw_handle(left, top);
    draw_handle(right, top);
    draw_handle(left, bottom);
    draw_handle(right, bottom);

    /* Centered HUD pill with live dimensions & instructions */
    int pill_w = std::min(w - 20, 290);
    int pill_h = 54;
    if (pill_w >= 120 && h >= 68) {
        int cx = left + w / 2;
        int cy = top + h / 2;
        RECT pr = { cx - pill_w / 2, cy - pill_h / 2, cx + pill_w / 2, cy + pill_h / 2 };
        draw_round_box(hdc, pr, RGB(10, 18, 30), RGB(56, 189, 248), 8);

        SetBkMode(hdc, TRANSPARENT);
        char line1[96];
        std::snprintf(line1, sizeof(line1), "DRAG WIDGET:  %d x %d px  |  D%u",
                      w, h, active_desk + 1);
        HGDIOBJ of = SelectObject(hdc, g_shell.f_bold);
        SetTextColor(hdc, RGB(125, 211, 252));
        RECT r1 = { pr.left + 8, pr.top + 6, pr.right - 8, pr.top + 27 };
        DrawTextW(hdc, utf8_w(line1).c_str(), -1, &r1, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        SelectObject(hdc, g_shell.f_small);
        SetTextColor(hdc, RGB(214, 232, 250));
        RECT r2 = { pr.left + 8, pr.top + 27, pr.right - 8, pr.bottom - 6 };
        DrawTextW(hdc, L"Release to pick widget (8 kinds or Pin ALL)", -1, &r2,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(hdc, of);
    }
}

void paint_desktop_canvas(HDC hdc, int W, int H) {
    RECT full = { 0, 0, W, H };
    BackgroundMode mode = BackgroundMode::Gradient;
    COLORREF c1 = rgb_c(0x0B192CU);
    COLORREF c2 = rgb_c(0x050A14U);
    if (g_shell.cb.settings) {
        mode = g_shell.cb.settings->desktop_wall_mode;
        c1   = rgb_c(g_shell.cb.settings->desktop_wall_c1);
        c2   = rgb_c(g_shell.cb.settings->desktop_wall_c2);
    }

    reload_wallpaper_bitmap_if_needed();

    bool drew_bmp = false;
    if (mode == BackgroundMode::ImageBmp && g_shell.hbm_wall && g_shell.hbm_wall_w > 0 && g_shell.hbm_wall_h > 0) {
        HDC bdc = CreateCompatibleDC(hdc);
        HGDIOBJ ob = SelectObject(bdc, g_shell.hbm_wall);
        SetStretchBltMode(hdc, HALFTONE);
        SetBrushOrgEx(hdc, 0, 0, nullptr);
        StretchBlt(hdc, 0, 0, W, H, bdc, 0, 0, g_shell.hbm_wall_w, g_shell.hbm_wall_h, SRCCOPY);
        SelectObject(bdc, ob);
        DeleteDC(bdc);
        drew_bmp = true;
    }

    if (!drew_bmp) {
        if (mode == BackgroundMode::SolidColor) {
            fill_rect_c(hdc, full, c1);
        } else {
            fill_vgradient(hdc, full, c1, c2);

            /* Subtle geometric architectural grid accents (clean, watermark-free modern wallpaper) */
            int lr = std::min(255, static_cast<int>(GetRValue(c1)) + 16);
            int lg = std::min(255, static_cast<int>(GetGValue(c1)) + 24);
            int lb = std::min(255, static_cast<int>(GetBValue(c1)) + 36);
            HPEN gpen = CreatePen(PS_SOLID, 1, RGB(lr, lg, lb));
            HGDIOBJ op = SelectObject(hdc, gpen);
            for (int x = 64; x < W; x += 64) {
                MoveToEx(hdc, x, 0, nullptr);
                LineTo(hdc, x, H);
            }
            for (int y = 64; y < H; y += 64) {
                MoveToEx(hdc, 0, y, nullptr);
                LineTo(hdc, W, y);
            }
            SelectObject(hdc, op);
            DeleteObject(gpen);

            /* Subtle top ambient accent line */
            RECT top_glow = { 0, 0, W, 3 };
            fill_rect_c(hdc, top_glow, RGB(0, 168, 224));
        }
    }

    /* v6.0 Zero-Dep Procedural Animated Desktop Wallpapers (Pure GDI) */
    if (g_shell.cb.settings && g_shell.cb.settings->procedural_wallpaper != ProceduralWallpaper::None) {
        uint32_t tick = GetTickCount() / 120U;
        ProceduralWallpaper pw = g_shell.cb.settings->procedural_wallpaper;
        if (pw == ProceduralWallpaper::Starfield) {
            for (int i = 0; i < 90; ++i) {
                uint32_t h = static_cast<uint32_t>(i * 2654435761U);
                int sx = static_cast<int>((h + tick * (1 + (i % 4))) % static_cast<uint32_t>(std::max(1, W)));
                int sy = static_cast<int>(((h >> 11) + i * 37) % static_cast<uint32_t>(std::max(1, H)));
                int sz = (i % 5 == 0) ? 3 : 2;
                RECT sr = { sx, sy, sx + sz, sy + sz };
                fill_rect_c(hdc, sr, (i % 3 == 0) ? RGB(147, 197, 253) : RGB(226, 232, 240));
            }
        } else if (pw == ProceduralWallpaper::MatrixRain) {
            SetBkMode(hdc, TRANSPARENT);
            HGDIOBJ ofm = SelectObject(hdc, g_shell.f_small);
            int cols = std::max(1, W / 26);
            for (int c = 0; c < cols; ++c) {
                int head = static_cast<int>(((c * 13 + tick * (1 + (c % 3))) * 18) % std::max(1, H));
                for (int k = 0; k < 6; ++k) {
                    int y = head - k * 18;
                    if (y < 0 || y > H - 16) continue;
                    SetTextColor(hdc, k == 0 ? RGB(187, 247, 208) : RGB(16, 185 - k * 24, 100 - k * 12));
                    wchar_t ch[2] = { static_cast<wchar_t>(L'0' + ((c + k + tick) % 10)), L'\0' };
                    RECT cr = { c * 26, y, c * 26 + 22, y + 18 };
                    DrawTextW(hdc, ch, 1, &cr, DT_CENTER | DT_SINGLELINE);
                }
            }
            SelectObject(hdc, ofm);
        } else if (pw == ProceduralWallpaper::AuroraWaves || pw == ProceduralWallpaper::AudioCpuWave) {
            COLORREF col1 = (pw == ProceduralWallpaper::AuroraWaves) ? RGB(34, 211, 238) : RGB(168, 85, 247);
            COLORREF col2 = (pw == ProceduralWallpaper::AuroraWaves) ? RGB(16, 185, 129) : RGB(56, 189, 248);
            for (int wv = 0; wv < 2; ++wv) {
                HPEN wp = CreatePen(PS_SOLID, 2, wv == 0 ? col1 : col2);
                HGDIOBJ opw = SelectObject(hdc, wp);
                int base_y = (H * (wv == 0 ? 35 : 55)) / 100;
                for (int x = 0; x <= W; x += 24) {
                    double ang = (static_cast<double>(x) * 0.008) + (static_cast<double>(tick) * 0.12) + wv * 1.7;
                    int y = base_y + static_cast<int>(std::sin(ang) * 44.0 + std::cos(ang * 0.6) * 22.0);
                    if (x == 0) MoveToEx(hdc, x, y, nullptr);
                    else LineTo(hdc, x, y);
                }
                SelectObject(hdc, opw);
                DeleteObject(wp);
            }
        }
    }

    /* Discrete top-right UltraShell Independent Shell badge (zero Windows watermark!) */
    uint32_t act = host_active_desktop();
    char badge_str[128];
    std::snprintf(badge_str, sizeof(badge_str),
                  "ULTRASHELL v6.0 OMNI SHELL  |  D%u: %s  |  Alt+Space Omni  |  Drag desktop to create widget",
                  act + 1, host_desktop_label(act).c_str());
    RECT badge_rc = { W - 560, 14, W - 18, 40 };
    draw_round_box(hdc, badge_rc, RGB(12, 20, 32), RGB(34, 54, 80), 12);
    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ of = SelectObject(hdc, g_shell.f_small);
    SetTextColor(hdc, RGB(166, 204, 236));
    DrawTextW(hdc, utf8_w(badge_str).c_str(), -1, &badge_rc,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(hdc, of);

    /* Active user drag rectangle OR demo drag rectangle */
    if (g_shell.dragging) {
        RECT dr = { g_shell.drag_start.x, g_shell.drag_start.y, g_shell.drag_cur.x, g_shell.drag_cur.y };
        paint_drag_hud(hdc, dr, act);
    } else if (g_shell.demo_drag) {
        paint_drag_hud(hdc, g_shell.demo_drag_rc, act);
    }
}

void show_drag_widget_picker(HWND hwnd, int x1, int y1, int x2, int y2, POINT menu_pt) {
    HMENU root = CreatePopupMenu();
    HMENU sub_all = CreatePopupMenu();

    uint32_t act = host_active_desktop();
    char hdr[64];
    std::snprintf(hdr, sizeof(hdr), "Create on Desktop %u (%s):", act + 1, host_desktop_label(act).c_str());
    AppendMenuW(root, MF_STRING | MF_DISABLED | MF_GRAYED, 0, utf8_w(hdr).c_str());
    AppendMenuW(root, MF_SEPARATOR, 0, nullptr);

    for (int i = 0; i < 13; ++i) {
        std::wstring lbl = utf8_w(widget_kind_display(static_cast<WidgetKind>(i)));
        AppendMenuW(root, MF_STRING, IDM_DT_WIDGET_BASE + static_cast<UINT>(i), lbl.c_str());
        AppendMenuW(sub_all, MF_STRING, IDM_DT_WIDGET_ALL_BASE + static_cast<UINT>(i), lbl.c_str());
    }
    AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(sub_all), L"Pin Widget to ALL Desktops");

    UINT cmd = TrackPopupMenu(root, TPM_RETURNCMD | TPM_RIGHTBUTTON, menu_pt.x, menu_pt.y, 0, hwnd, nullptr);
    DestroyMenu(root);

    int32_t target_desk = static_cast<int32_t>(act);
    WidgetKind kind = WidgetKind::ClockTelemetry;
    bool chosen = false;

    if (cmd >= IDM_DT_WIDGET_BASE && cmd < IDM_DT_WIDGET_BASE + 13) {
        kind = static_cast<WidgetKind>(cmd - IDM_DT_WIDGET_BASE);
        chosen = true;
    } else if (cmd >= IDM_DT_WIDGET_ALL_BASE && cmd < IDM_DT_WIDGET_ALL_BASE + 13) {
        kind = static_cast<WidgetKind>(cmd - IDM_DT_WIDGET_ALL_BASE);
        target_desk = -1;
        chosen = true;
    }

    if (chosen) {
        std::string custom_title;
        std::string target;
        if (kind == WidgetKind::AppLauncher) {
            target = browse_file_dialog(
                hwnd,
                L"Choose App or File for Launcher Widget",
                L"Apps & Files (*.exe;*.lnk;*.bat;*.cmd)\0*.exe;*.lnk;*.bat;*.cmd\0All Files (*.*)\0*.*\0");
            if (target.empty()) target = "cmd.exe";
            custom_title = friendly_app_label(target);
        } else if (kind == WidgetKind::FolderPortal) {
            target = "C:\\";
            custom_title = "Folder Portal (C:\\)";
        }
        dashboard_win32_create_widget_from_drag(kind, target_desk, x1, y1, x2, y2, custom_title, target);
    }
}

void show_desktop_context_menu(HWND hwnd, POINT pt) {
    HMENU root = CreatePopupMenu();
    HMENU sub_add = CreatePopupMenu();
    for (int i = 0; i < 13; ++i) {
        AppendMenuW(sub_add, MF_STRING, IDM_DT_WIDGET_BASE + static_cast<UINT>(i),
                    utf8_w(widget_kind_display(static_cast<WidgetKind>(i))).c_str());
    }

    HMENU sub_wall = CreatePopupMenu();
    for (int i = 0; i < 7; ++i) {
        AppendMenuW(sub_wall, MF_STRING, IDM_DT_WALL_PRESET_BASE + static_cast<UINT>(i), kWallPresets[i].name);
    }
    AppendMenuW(sub_wall, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(sub_wall, MF_STRING, IDM_DT_WALL_BROWSE_BMP, L"Browse Custom .bmp Wallpaper (Watermark-Free)...");

    AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(sub_add), L"Create Widget Here");
    AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(sub_wall), L"Independent Wallpaper (No Watermark)");
    AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(root, MF_STRING, IDM_DT_PIN_APP, L"Pin App to UltraShell Taskbar...");
    AppendMenuW(root, MF_STRING, IDM_DT_POWERTOYS, L"UltraShell PowerToys (Grab / Color / Zones / Ruler)...");
    AppendMenuW(root, MF_STRING, IDM_DT_DASHBOARD, L"Open Tesla / OpenDeck Dashboard");
    AppendMenuW(root, MF_STRING, IDM_DT_TOGGLE_WIDGETS, L"Toggle Floating Widgets");
    AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(root, MF_STRING, IDM_DT_SETTINGS, L"UltraShell Settings...");

    UINT cmd = TrackPopupMenu(root, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(root);

    if (cmd >= IDM_DT_WIDGET_BASE && cmd < IDM_DT_WIDGET_BASE + 13) {
        WidgetKind k = static_cast<WidgetKind>(cmd - IDM_DT_WIDGET_BASE);
        int w = (k == WidgetKind::OpenDeck) ? 380 : 320;
        int h = (k == WidgetKind::VirtualDesktops) ? 92 : (k == WidgetKind::AppLauncher ? 120 : 170);
        dashboard_win32_create_widget_from_drag(
            k, static_cast<int32_t>(host_active_desktop()),
            pt.x, pt.y, pt.x + w, pt.y + h);
    } else if (cmd >= IDM_DT_WALL_PRESET_BASE && cmd < IDM_DT_WALL_PRESET_BASE + 7) {
        if (g_shell.cb.settings) {
            int idx = static_cast<int>(cmd - IDM_DT_WALL_PRESET_BASE);
            g_shell.cb.settings->desktop_wall_mode = BackgroundMode::Gradient;
            g_shell.cb.settings->desktop_wall_c1   = kWallPresets[idx].c1;
            g_shell.cb.settings->desktop_wall_c2   = kWallPresets[idx].c2;
            if (g_shell.cb.save_settings) g_shell.cb.save_settings(g_shell.cb.ctx);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    } else if (cmd == IDM_DT_WALL_BROWSE_BMP) {
        std::string bmp = browse_file_dialog(
            hwnd, L"Select Watermark-Free Wallpaper (.bmp)",
            L"Bitmap Images (*.bmp)\0*.bmp\0All Files (*.*)\0*.*\0");
        if (!bmp.empty() && g_shell.cb.settings) {
            g_shell.cb.settings->desktop_wall_mode = BackgroundMode::ImageBmp;
            g_shell.cb.settings->desktop_wall_bmp  = bmp;
            if (g_shell.cb.save_settings) g_shell.cb.save_settings(g_shell.cb.ctx);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    } else if (cmd == IDM_DT_PIN_APP) {
        std::string app = browse_file_dialog(
            hwnd, L"Pin Application to UltraShell Taskbar",
            L"Applications (*.exe;*.lnk;*.bat;*.cmd)\0*.exe;*.lnk;*.bat;*.cmd\0All Files (*.*)\0*.*\0");
        if (!app.empty()) shell_win32_pin_app(app);
    } else if (cmd == IDM_DT_POWERTOYS) {
        if (g_shell.cb.toggle_powertoys) g_shell.cb.toggle_powertoys(g_shell.cb.ctx);
    } else if (cmd == IDM_DT_DASHBOARD) {
        if (g_shell.cb.toggle_dashboard) g_shell.cb.toggle_dashboard(g_shell.cb.ctx);
    } else if (cmd == IDM_DT_TOGGLE_WIDGETS) {
        if (g_shell.cb.toggle_widgets) g_shell.cb.toggle_widgets(g_shell.cb.ctx);
    } else if (cmd == IDM_DT_SETTINGS) {
        if (g_shell.cb.open_settings) g_shell.cb.open_settings(g_shell.cb.ctx);
    }
}

LRESULT CALLBACK desktop_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_WINDOWPOSCHANGING: {
            /* Keep independent desktop strictly at HWND_BOTTOM so widgets & apps stay on top */
            auto* wpos = reinterpret_cast<WINDOWPOS*>(lp);
            if (wpos) {
                wpos->hwndInsertAfter = HWND_BOTTOM;
                wpos->flags &= ~SWP_NOZORDER;
            }
            return 0;
        }
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            int w = rc.right - rc.left, h = rc.bottom - rc.top;
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ ob = SelectObject(mem, bmp);
            paint_desktop_canvas(mem, w, h);
            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            if (g_shell.cb.settings && g_shell.cb.settings->drag_to_create_widget) {
                g_shell.demo_drag = false;
                g_shell.dragging = true;
                g_shell.drag_start = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
                g_shell.drag_cur   = g_shell.drag_start;
                SetCapture(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (g_shell.dragging) {
                g_shell.drag_cur = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (g_shell.dragging) {
                g_shell.dragging = false;
                ReleaseCapture();
                POINT end_pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
                int dx = std::abs(end_pt.x - g_shell.drag_start.x);
                int dy = std::abs(end_pt.y - g_shell.drag_start.y);
                InvalidateRect(hwnd, nullptr, FALSE);

                if (dx >= 80 && dy >= 48) {
                    POINT scr1 = g_shell.drag_start;
                    POINT scr2 = end_pt;
                    ClientToScreen(hwnd, &scr1);
                    ClientToScreen(hwnd, &scr2);
                    show_drag_widget_picker(hwnd, scr1.x, scr1.y, scr2.x, scr2.y, scr2);
                }
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ClientToScreen(hwnd, &pt);
            show_desktop_context_menu(hwnd, pt);
            return 0;
        }
        case WM_DROPFILES: {
            HDROP hDrop = reinterpret_cast<HDROP>(wp);
            POINT dpt{};
            DragQueryPoint(hDrop, &dpt);
            ClientToScreen(hwnd, &dpt);
            UINT count = DragQueryFileW(hDrop, 0xFFFFFFFFU, nullptr, 0);
            for (UINT i = 0; i < count && i < 6; ++i) {
                wchar_t path[MAX_PATH] = {};
                if (DragQueryFileW(hDrop, i, path, MAX_PATH) > 0) {
                    std::string target = w_utf8(path);
                    int ox = dpt.x + static_cast<int>(i) * 28;
                    int oy = dpt.y + static_cast<int>(i) * 28;
                    dashboard_win32_create_widget_from_drag(
                        WidgetKind::AppLauncher,
                        static_cast<int32_t>(host_active_desktop()),
                        ox, oy, ox + 280, oy + 116,
                        friendly_app_label(target), target);
                }
            }
            DragFinish(hDrop);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * PART 2: INDEPENDENT FULL-WIDTH ULTRASHELL TASKBAR WITH PINNING & 5 PLUGINS
 * ============================================================================ */

BOOL CALLBACK enum_taskbar_windows_cb(HWND hwnd, LPARAM lp) {
    auto* list = reinterpret_cast<std::vector<RunningWindow>*>(lp);
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return TRUE;

    wchar_t cls[128] = {};
    GetClassNameW(hwnd, cls, 128);
    std::string cls8 = w_utf8(cls);
    if (is_protected_window_class(cls8)) return TRUE;
    if (dashboard_win32_is_widget_hwnd(hwnd)) return TRUE;

    wchar_t title[160] = {};
    int len = GetWindowTextW(hwnd, title, 160);
    if (len <= 0) return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    std::string exe = query_process_image_basename(static_cast<uint32_t>(pid));

    RunningWindow rw{};
    rw.hwnd = hwnd;
    rw.title = w_utf8(title);
    rw.exe_name = exe;
    rw.is_active = (hwnd == GetForegroundWindow());
    list->push_back(std::move(rw));
    return TRUE;
}

void refresh_running_windows() {
    g_shell.running_windows.clear();
    EnumWindows(enum_taskbar_windows_cb, reinterpret_cast<LPARAM>(&g_shell.running_windows));
}

bool is_pinned_app_running(const std::string& pinned_target) {
    std::string base = lower_ascii(basename_of(pinned_target));
    if (base.empty()) return false;
    for (const auto& rw : g_shell.running_windows) {
        if (lower_ascii(basename_of(rw.exe_name)) == base) return true;
    }
    return false;
}

void paint_taskbar(HDC hdc, int W, int H) {
    g_shell.tb_hits.clear();

    /* Dark sleek taskbar surface */
    RECT full = { 0, 0, W, H };
    fill_vgradient(hdc, full, RGB(15, 24, 38), RGB(9, 15, 25));

    /* Crisp top hairline highlight */
    RECT top_line = { 0, 0, W, 1 };
    fill_rect_c(hdc, top_line, RGB(38, 62, 92));

    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ old_f = SelectObject(hdc, g_shell.f_bold);

    int x = 8;

    /* 1. Start Button (XP green "start" pill OR UltraShell cyan Orb) */
    bool is_xp = (g_shell.cb.settings && g_shell.cb.settings->menu_style == MenuStyle::WinXP);
    int start_w = is_xp ? 94 : 42;
    RECT rc_start = { x, 5, x + start_w, H - 5 };
    int hi_start = static_cast<int>(g_shell.tb_hits.size());
    bool hov_start = (hi_start == g_shell.tb_hover_hit);
    if (is_xp) {
        draw_round_box(hdc, rc_start,
                       hov_start ? RGB(74, 178, 74) : RGB(56, 152, 56),
                       RGB(122, 212, 122), 14);
        SelectObject(hdc, g_shell.f_title);
        SetTextColor(hdc, RGB(255, 255, 255));
        DrawTextW(hdc, L"start", -1, &rc_start, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    } else {
        draw_round_box(hdc, rc_start,
                       hov_start ? RGB(14, 156, 224) : RGB(8, 124, 188),
                       RGB(56, 210, 250), 16);
        SelectObject(hdc, g_shell.f_title);
        SetTextColor(hdc, RGB(255, 255, 255));
        DrawTextW(hdc, L"U", -1, &rc_start, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    g_shell.tb_hits.push_back({ rc_start, TBH_START, 0, nullptr, {} });
    x += start_w + 8;

    /* Separator */
    RECT sep1 = { x, 9, x + 1, H - 9 };
    fill_rect_c(hdc, sep1, RGB(38, 56, 82));
    x += 8;

    /* Pre-calculate right-side reserved space: Clock (84px) + C17 Taskbar Plugins */
    int clock_w = 84;
    int right_edge = W - 8;
    RECT rc_clock = { right_edge - clock_w, 5, right_edge, H - 5 };
    right_edge = rc_clock.left - 8;

    int dpi = get_shell_dpi();
    int plugin_w = 0;
    if (g_shell.cb.plugin_mgr && g_shell.cb.plugin_mgr->enabled_count() > 0) {
        plugin_w = g_shell.cb.plugin_mgr->layout(H - 8, dpi, 4);
    }
    int max_plugin_w = std::max(0, W - x - clock_w - 280);
    if (plugin_w > max_plugin_w) plugin_w = max_plugin_w;
    g_shell.plugin_dock_rc = { right_edge - plugin_w, 4, right_edge, H - 4 };
    int middle_limit = (plugin_w > 0) ? (g_shell.plugin_dock_rc.left - 10) : (right_edge - 6);

    /* 2. Pinned Apps Strip */
    if (g_shell.cb.settings) {
        bool show_labels = g_shell.cb.settings->taskbar_button_labels;
        const auto& pins = g_shell.cb.settings->taskbar_pinned_apps;
        int pin_count = static_cast<int>(pins.size());
        int avail_pins = std::max(0, middle_limit - x - 78);
        int pin_w = show_labels ? 96 : std::max(28, H - 10);
        if (show_labels && pin_count > 0 && pin_count * (pin_w + 5) > avail_pins) {
            pin_w = std::max(60, (avail_pins / pin_count) - 5);
        }
        for (int i = 0; i < pin_count; ++i) {
            if (x + pin_w + (show_labels ? 72 : 36) > middle_limit) break;
            const std::string& target = pins[static_cast<size_t>(i)];
            RECT pr = { x, 5, x + pin_w, H - 5 };
            int hi = static_cast<int>(g_shell.tb_hits.size());
            bool hov = (hi == g_shell.tb_hover_hit);
            bool running = is_pinned_app_running(target);

            COLORREF bg = hov ? RGB(30, 48, 74) : (running ? RGB(22, 36, 56) : RGB(18, 28, 44));
            COLORREF bd = hov ? RGB(56, 189, 248) : (running ? RGB(52, 132, 184) : RGB(34, 50, 74));
            draw_round_box(hdc, pr, bg, bd, 7);

            /* Real native .exe/.ico icon (or colored monogram badge fallback) */
            int bsz = (!show_labels || pin_w >= 84) ? 24 : 20;
            RECT brc;
            if (!show_labels) {
                int bx = pr.left + (pin_w - bsz) / 2;
                int by = pr.top + ((H - 10) - bsz) / 2;
                brc = { bx, by, bx + bsz, by + bsz };
            } else {
                brc = { pr.left + 5, pr.top + (H - 10 - bsz) / 2, pr.left + 5 + bsz, pr.top + (H - 10 + bsz) / 2 };
            }
            bool drew_ico = g_shell.cb.settings && g_shell.cb.settings->real_icons_enabled &&
                icon_cache_draw_win32(hdc, target, brc.left + (bsz - 16) / 2, brc.top + (bsz - 16) / 2, 16);
            if (!drew_ico) {
                COLORREF bc = app_badge_color(target);
                draw_round_box(hdc, brc, bc, bc, 5);
                SelectObject(hdc, g_shell.f_glyph);
                SetTextColor(hdc, RGB(255, 255, 255));
                DrawTextW(hdc, utf8_w(app_monogram(target)).c_str(), -1, &brc,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }

            /* Friendly app name */
            if (show_labels) {
                SelectObject(hdc, g_shell.f_small);
                SetTextColor(hdc, RGB(234, 244, 255));
                RECT lrc = { brc.right + 4, pr.top + 3, pr.right - 4, pr.bottom - 6 };
                DrawTextW(hdc, utf8_w(friendly_app_label(target)).c_str(), -1, &lrc,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            }

            /* Bottom pinned/running indicator pill */
            int ind_pad = show_labels ? 12 : 6;
            RECT ind = { pr.left + ind_pad, pr.bottom - 3, pr.right - ind_pad, pr.bottom - 1 };
            fill_rect_c(hdc, ind, running ? RGB(56, 189, 248) : (hov ? RGB(125, 211, 252) : RGB(56, 78, 108)));

            g_shell.tb_hits.push_back({ pr, TBH_PINNED_APP, i, nullptr, target });
            x += pin_w + 5;
        }
    }

    /* 3. [+] Quick-Pin Button & [PT] PowerToys Launcher Pill */
    if (x + 30 <= middle_limit) {
        RECT rc_add = { x, 7, x + 28, H - 7 };
        int hi_add = static_cast<int>(g_shell.tb_hits.size());
        bool hov_add = (hi_add == g_shell.tb_hover_hit);
        draw_round_box(hdc, rc_add, hov_add ? RGB(14, 116, 144) : RGB(22, 34, 52),
                       hov_add ? RGB(56, 189, 248) : RGB(46, 66, 94), 7);
        SelectObject(hdc, g_shell.f_bold);
        SetTextColor(hdc, RGB(125, 211, 252));
        DrawTextW(hdc, L"+", -1, &rc_add, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        g_shell.tb_hits.push_back({ rc_add, TBH_ADD_PIN, 0, nullptr, {} });
        x += 33;
    }
    if (x + 38 <= middle_limit) {
        RECT rc_pt = { x, 7, x + 36, H - 7 };
        int hi_pt = static_cast<int>(g_shell.tb_hits.size());
        bool hov_pt = (hi_pt == g_shell.tb_hover_hit);
        draw_round_box(hdc, rc_pt, hov_pt ? RGB(139, 46, 194) : RGB(42, 24, 68),
                       hov_pt ? RGB(216, 180, 254) : RGB(139, 92, 246), 7);
        SelectObject(hdc, g_shell.f_glyph);
        SetTextColor(hdc, RGB(233, 213, 255));
        DrawTextW(hdc, L"PT", -1, &rc_pt, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        g_shell.tb_hits.push_back({ rc_pt, TBH_POWERTOYS, 0, nullptr, {} });
        x += 41;
    }

    /* 4. Live Running Window Buttons */
    if (!g_shell.running_windows.empty() && x + 36 < middle_limit) {
        RECT sep2 = { x, 9, x + 1, H - 9 };
        fill_rect_c(hdc, sep2, RGB(38, 56, 82));
        x += 8;

        bool show_labels = !g_shell.cb.settings || g_shell.cb.settings->taskbar_button_labels;
        int avail = middle_limit - x;
        int n = static_cast<int>(g_shell.running_windows.size());
        int bw = show_labels ? std::min(156, std::max(72, (avail - (n - 1) * 4) / std::max(1, n)))
                             : std::max(28, H - 12);
        for (int i = 0; i < n; ++i) {
            if (x + (show_labels ? 60 : bw) > middle_limit) break;
            int w_cur = std::min(bw, middle_limit - x);
            const auto& rw = g_shell.running_windows[static_cast<size_t>(i)];
            RECT wr = { x, 6, x + w_cur, H - 6 };
            int hi = static_cast<int>(g_shell.tb_hits.size());
            bool hov = (hi == g_shell.tb_hover_hit);
            draw_round_box(hdc, wr,
                           rw.is_active ? RGB(26, 56, 88) : (hov ? RGB(28, 42, 64) : RGB(19, 29, 44)),
                           rw.is_active ? RGB(56, 189, 248) : RGB(44, 62, 88), 6);
            if (show_labels) {
                SelectObject(hdc, g_shell.f_small);
                SetTextColor(hdc, rw.is_active ? RGB(255, 255, 255) : RGB(194, 214, 236));
                RECT tr = { wr.left + 8, wr.top + 2, wr.right - 8, wr.bottom - 4 };
                DrawTextW(hdc, utf8_w(rw.title).c_str(), -1, &tr,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            } else {
                /* Icon-only mode: draw application or window icon centered */
                int bsz = 20;
                int ix = wr.left + (w_cur - bsz) / 2;
                int iy = wr.top + ((H - 12) - bsz) / 2;
                bool drew_ico = g_shell.cb.settings && g_shell.cb.settings->real_icons_enabled &&
                    icon_cache_draw_win32(hdc, rw.exe_name, ix + (bsz - 16) / 2, iy + (bsz - 16) / 2, 16);
                if (!drew_ico && rw.hwnd && IsWindow(rw.hwnd)) {
                    HICON hIco = reinterpret_cast<HICON>(SendMessageW(rw.hwnd, WM_GETICON, ICON_SMALL, 0));
                    if (!hIco) hIco = reinterpret_cast<HICON>(GetClassLongPtrW(rw.hwnd, GCLP_HICONSM));
                    if (hIco) {
                        DrawIconEx(hdc, ix + (bsz - 16) / 2, iy + (bsz - 16) / 2, hIco, 16, 16, 0, nullptr, DI_NORMAL);
                        drew_ico = true;
                    }
                }
                if (!drew_ico) {
                    COLORREF bc = app_badge_color(rw.exe_name.empty() ? rw.title : rw.exe_name);
                    RECT brc = { ix, iy, ix + bsz, iy + bsz };
                    draw_round_box(hdc, brc, bc, bc, 4);
                    SelectObject(hdc, g_shell.f_glyph);
                    SetTextColor(hdc, RGB(255, 255, 255));
                    DrawTextW(hdc, utf8_w(app_monogram(rw.exe_name.empty() ? rw.title : rw.exe_name)).c_str(), -1, &brc,
                              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }
            }
            if (rw.is_active) {
                int ind_pad = show_labels ? 10 : 4;
                RECT bar = { wr.left + ind_pad, wr.bottom - 3, wr.right - ind_pad, wr.bottom - 1 };
                fill_rect_c(hdc, bar, RGB(56, 189, 248));
            }
            g_shell.tb_hits.push_back({ wr, TBH_RUNNING_WIN, i, rw.hwnd, rw.exe_name });
            x += w_cur + 4;
        }
    }

    /* 5. Embedded Live C17 Taskbar Plugin Dock (right side) */
    if (plugin_w > 0 && g_shell.cb.plugin_mgr) {
        RECT sep_p = { g_shell.plugin_dock_rc.left - 6, 9, g_shell.plugin_dock_rc.left - 5, H - 9 };
        fill_rect_c(hdc, sep_p, RGB(38, 56, 82));

        int saved = SaveDC(hdc);
        IntersectClipRect(hdc, g_shell.plugin_dock_rc.left, g_shell.plugin_dock_rc.top,
                          g_shell.plugin_dock_rc.right, g_shell.plugin_dock_rc.bottom);
        SetViewportOrgEx(hdc, g_shell.plugin_dock_rc.left, g_shell.plugin_dock_rc.top, nullptr);
        g_shell.cb.plugin_mgr->paint_all_win32(hdc, dpi, g_shell.plugin_hover_idx);
        RestoreDC(hdc, saved);

        g_shell.tb_hits.push_back({ g_shell.plugin_dock_rc, TBH_PLUGIN_AREA, 0, nullptr, {} });
    }

    /* 6. System Clock Pill (far right) */
    int hi_clk = static_cast<int>(g_shell.tb_hits.size());
    bool hov_clk = (hi_clk == g_shell.tb_hover_hit);
    draw_round_box(hdc, rc_clock, hov_clk ? RGB(28, 44, 68) : RGB(18, 28, 44),
                   hov_clk ? RGB(56, 189, 248) : RGB(38, 56, 82), 7);
    SYSTEMTIME st{};
    GetLocalTime(&st);
    static const char* kMon[12] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    char tbuf[16], dbuf[24];
    std::snprintf(tbuf, sizeof(tbuf), "%02u:%02u", st.wHour, st.wMinute);
    std::snprintf(dbuf, sizeof(dbuf), "%s %u", kMon[(st.wMonth - 1) % 12], st.wDay);

    SelectObject(hdc, g_shell.f_bold);
    SetTextColor(hdc, RGB(242, 248, 255));
    RECT r_tm = { rc_clock.left + 4, rc_clock.top + 2, rc_clock.right - 4, rc_clock.top + 19 };
    DrawTextW(hdc, utf8_w(tbuf).c_str(), -1, &r_tm, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(hdc, g_shell.f_small);
    SetTextColor(hdc, RGB(144, 174, 206));
    RECT r_dt = { rc_clock.left + 4, rc_clock.top + 17, rc_clock.right - 4, rc_clock.bottom - 2 };
    DrawTextW(hdc, utf8_w(dbuf).c_str(), -1, &r_dt, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    g_shell.tb_hits.push_back({ rc_clock, TBH_CLOCK, 0, nullptr, {} });

    SelectObject(hdc, old_f);
}

void show_pinned_context_menu(HWND hwnd, int pin_idx, const std::string& target, POINT scr_pt) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, IDM_TB_PIN_LAUNCH, L"Launch");
    AppendMenuW(m, MF_STRING, IDM_TB_PIN_ADMIN,  L"Run as Administrator");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (pin_idx <= 0 ? MF_GRAYED : 0), IDM_TB_PIN_LEFT, L"Move Left");
    int max_idx = g_shell.cb.settings ? static_cast<int>(g_shell.cb.settings->taskbar_pinned_apps.size()) - 1 : 0;
    AppendMenuW(m, MF_STRING | (pin_idx >= max_idx ? MF_GRAYED : 0), IDM_TB_PIN_RIGHT, L"Move Right");
    AppendMenuW(m, MF_STRING, IDM_TB_PIN_REMOVE, L"Unpin from UltraShell Taskbar");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, IDM_TB_PIN_BROWSE, L"Pin Another App (.exe)...");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | ((g_shell.cb.settings && g_shell.cb.settings->taskbar_button_labels) ? MF_CHECKED : 0),
                IDM_TB_TOGGLE_LABELS, L"Show Button Labels");
    AppendMenuW(m, MF_STRING | ((g_shell.cb.settings && g_shell.cb.settings->taskbar_locked) ? MF_CHECKED : 0),
                IDM_TB_TOGGLE_LOCK, L"Lock the Taskbar");

    HMENU hm = CreatePopupMenu();
    int cur_h = g_shell.cb.settings ? g_shell.cb.settings->taskbar_height : 44;
    AppendMenuW(hm, MF_STRING | (cur_h == 32 ? MF_CHECKED : 0), IDM_TB_SZ_COMPACT, L"Compact (32 px)");
    AppendMenuW(hm, MF_STRING | (cur_h == 44 ? MF_CHECKED : 0), IDM_TB_SZ_NORMAL,  L"Normal (44 px)");
    AppendMenuW(hm, MF_STRING | (cur_h == 56 ? MF_CHECKED : 0), IDM_TB_SZ_LARGE,   L"Large (56 px)");
    AppendMenuW(hm, MF_STRING | (cur_h == 72 ? MF_CHECKED : 0), IDM_TB_SZ_DOUBLE,  L"Double-Row (72 px)");
    AppendMenuW(hm, MF_STRING | (cur_h == 96 ? MF_CHECKED : 0), IDM_TB_SZ_TRIPLE,  L"Triple-Row (96 px)");
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(hm), L"Taskbar Height");

    UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, scr_pt.x, scr_pt.y, 0, hwnd, nullptr);
    DestroyMenu(m);

    if (cmd == IDM_TB_PIN_LAUNCH) {
        if (g_shell.cb.launch_target) g_shell.cb.launch_target(g_shell.cb.ctx, target.c_str(), false);
    } else if (cmd == IDM_TB_PIN_ADMIN) {
        if (g_shell.cb.launch_target) g_shell.cb.launch_target(g_shell.cb.ctx, target.c_str(), true);
    } else if (cmd == IDM_TB_PIN_LEFT && g_shell.cb.settings && pin_idx > 0 &&
               pin_idx < static_cast<int>(g_shell.cb.settings->taskbar_pinned_apps.size())) {
        std::swap(g_shell.cb.settings->taskbar_pinned_apps[static_cast<size_t>(pin_idx)],
                  g_shell.cb.settings->taskbar_pinned_apps[static_cast<size_t>(pin_idx - 1)]);
        if (g_shell.cb.save_settings) g_shell.cb.save_settings(g_shell.cb.ctx);
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (cmd == IDM_TB_PIN_RIGHT && g_shell.cb.settings && pin_idx >= 0 &&
               pin_idx + 1 < static_cast<int>(g_shell.cb.settings->taskbar_pinned_apps.size())) {
        std::swap(g_shell.cb.settings->taskbar_pinned_apps[static_cast<size_t>(pin_idx)],
                  g_shell.cb.settings->taskbar_pinned_apps[static_cast<size_t>(pin_idx + 1)]);
        if (g_shell.cb.save_settings) g_shell.cb.save_settings(g_shell.cb.ctx);
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (cmd == IDM_TB_PIN_REMOVE) {
        shell_win32_unpin_app(target);
    } else if (cmd == IDM_TB_PIN_BROWSE) {
        std::string app = browse_file_dialog(
            hwnd, L"Pin Application to UltraShell Taskbar",
            L"Applications (*.exe;*.lnk;*.bat;*.cmd)\0*.exe;*.lnk;*.bat;*.cmd\0All Files (*.*)\0*.*\0");
        if (!app.empty()) shell_win32_pin_app(app);
    } else if (cmd == IDM_TB_TOGGLE_LABELS && g_shell.cb.settings) {
        g_shell.cb.settings->taskbar_button_labels = !g_shell.cb.settings->taskbar_button_labels;
        if (g_shell.cb.save_settings) g_shell.cb.save_settings(g_shell.cb.ctx);
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (cmd == IDM_TB_TOGGLE_LOCK && g_shell.cb.settings) {
        g_shell.cb.settings->taskbar_locked = !g_shell.cb.settings->taskbar_locked;
        if (g_shell.cb.save_settings) g_shell.cb.save_settings(g_shell.cb.ctx);
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (cmd >= IDM_TB_SZ_COMPACT && cmd <= IDM_TB_SZ_TRIPLE && g_shell.cb.settings) {
        int sz = 44;
        if (cmd == IDM_TB_SZ_COMPACT) sz = 32;
        else if (cmd == IDM_TB_SZ_NORMAL) sz = 44;
        else if (cmd == IDM_TB_SZ_LARGE) sz = 56;
        else if (cmd == IDM_TB_SZ_DOUBLE) sz = 72;
        else if (cmd == IDM_TB_SZ_TRIPLE) sz = 96;
        g_shell.cb.settings->taskbar_height = sz;
        if (g_shell.cb.save_settings) g_shell.cb.save_settings(g_shell.cb.ctx);
        shell_win32_apply_settings();
    }
}

void show_running_win_context_menu(HWND hwnd, HWND target_hw, const std::string& exe_name, POINT scr_pt) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, IDM_TB_WIN_ACTIVATE, L"Bring to Front");
    if (!exe_name.empty()) {
        bool pinned = shell_win32_is_app_pinned(exe_name);
        AppendMenuW(m, MF_STRING, IDM_TB_WIN_PIN,
                    pinned ? L"Unpin from UltraShell Taskbar" : L"Pin to UltraShell Taskbar");
    }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, IDM_TB_WIN_CLOSE, L"Close Window");
    AppendMenuW(m, MF_STRING, IDM_TB_WIN_FORCE_CLOSE, L"Force Close (TrustedInstaller)");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | ((g_shell.cb.settings && g_shell.cb.settings->taskbar_button_labels) ? MF_CHECKED : 0),
                IDM_TB_TOGGLE_LABELS, L"Show Button Labels");
    AppendMenuW(m, MF_STRING | ((g_shell.cb.settings && g_shell.cb.settings->taskbar_locked) ? MF_CHECKED : 0),
                IDM_TB_TOGGLE_LOCK, L"Lock the Taskbar");

    HMENU hm = CreatePopupMenu();
    int cur_h = g_shell.cb.settings ? g_shell.cb.settings->taskbar_height : 44;
    AppendMenuW(hm, MF_STRING | (cur_h == 32 ? MF_CHECKED : 0), IDM_TB_SZ_COMPACT, L"Compact (32 px)");
    AppendMenuW(hm, MF_STRING | (cur_h == 44 ? MF_CHECKED : 0), IDM_TB_SZ_NORMAL,  L"Normal (44 px)");
    AppendMenuW(hm, MF_STRING | (cur_h == 56 ? MF_CHECKED : 0), IDM_TB_SZ_LARGE,   L"Large (56 px)");
    AppendMenuW(hm, MF_STRING | (cur_h == 72 ? MF_CHECKED : 0), IDM_TB_SZ_DOUBLE,  L"Double-Row (72 px)");
    AppendMenuW(hm, MF_STRING | (cur_h == 96 ? MF_CHECKED : 0), IDM_TB_SZ_TRIPLE,  L"Triple-Row (96 px)");
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(hm), L"Taskbar Height");

    UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, scr_pt.x, scr_pt.y, 0, hwnd, nullptr);
    DestroyMenu(m);

    if (cmd == IDM_TB_WIN_ACTIVATE && IsWindow(target_hw)) {
        if (IsIconic(target_hw)) ShowWindow(target_hw, SW_RESTORE);
        SetForegroundWindow(target_hw);
    } else if (cmd == IDM_TB_WIN_PIN && !exe_name.empty()) {
        if (shell_win32_is_app_pinned(exe_name)) shell_win32_unpin_app(exe_name);
        else shell_win32_pin_app(exe_name);
    } else if (cmd == IDM_TB_WIN_CLOSE && IsWindow(target_hw)) {
        PostMessageW(target_hw, WM_CLOSE, 0, 0);
    } else if (cmd == IDM_TB_WIN_FORCE_CLOSE && IsWindow(target_hw)) {
        if (g_shell.cb.force_close_hwnd) g_shell.cb.force_close_hwnd(g_shell.cb.ctx, target_hw);
    } else if (cmd == IDM_TB_TOGGLE_LABELS && g_shell.cb.settings) {
        g_shell.cb.settings->taskbar_button_labels = !g_shell.cb.settings->taskbar_button_labels;
        if (g_shell.cb.save_settings) g_shell.cb.save_settings(g_shell.cb.ctx);
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (cmd == IDM_TB_TOGGLE_LOCK && g_shell.cb.settings) {
        g_shell.cb.settings->taskbar_locked = !g_shell.cb.settings->taskbar_locked;
        if (g_shell.cb.save_settings) g_shell.cb.save_settings(g_shell.cb.ctx);
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (cmd >= IDM_TB_SZ_COMPACT && cmd <= IDM_TB_SZ_TRIPLE && g_shell.cb.settings) {
        int sz = 44;
        if (cmd == IDM_TB_SZ_COMPACT) sz = 32;
        else if (cmd == IDM_TB_SZ_NORMAL) sz = 44;
        else if (cmd == IDM_TB_SZ_LARGE) sz = 56;
        else if (cmd == IDM_TB_SZ_DOUBLE) sz = 72;
        else if (cmd == IDM_TB_SZ_TRIPLE) sz = 96;
        g_shell.cb.settings->taskbar_height = sz;
        if (g_shell.cb.save_settings) g_shell.cb.save_settings(g_shell.cb.ctx);
        shell_win32_apply_settings();
    }
}

LRESULT CALLBACK taskbar_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_SETCURSOR: {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            if (g_shell.is_resizing_tb || is_over_taskbar_resize_border(hwnd, pt)) {
                TaskbarEdge edge = g_shell.cb.settings ? g_shell.cb.settings->taskbar_edge : TaskbarEdge::Bottom;
                LPCWSTR cur = (edge == TaskbarEdge::Left || edge == TaskbarEdge::Right) ? IDC_SIZEWE : IDC_SIZENS;
                SetCursor(LoadCursorW(nullptr, cur));
                return TRUE;
            }
            break;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            int w = rc.right - rc.left, h = rc.bottom - rc.top;
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ ob = SelectObject(mem, bmp);
            paint_taskbar(mem, w, h);
            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            if (g_shell.is_resizing_tb && g_shell.cb.settings) {
                POINT scr = pt;
                ClientToScreen(hwnd, &scr);
                TaskbarEdge edge = g_shell.cb.settings->taskbar_edge;
                int delta = 0;
                if (edge == TaskbarEdge::Bottom) delta = g_shell.tb_resize_start_y - scr.y;
                else if (edge == TaskbarEdge::Top) delta = scr.y - g_shell.tb_resize_start_y;
                else if (edge == TaskbarEdge::Right) delta = g_shell.tb_resize_start_x - scr.x;
                else if (edge == TaskbarEdge::Left) delta = scr.x - g_shell.tb_resize_start_x;

                int new_px = g_shell.tb_resize_start_size + delta;
                int unscaled = MulDiv(new_px, 96, get_shell_dpi());
                if (unscaled < 28) unscaled = 28;
                if (unscaled > 240) unscaled = 240;

                if (unscaled != g_shell.cb.settings->taskbar_height) {
                    g_shell.cb.settings->taskbar_height = unscaled;
                    shell_win32_apply_settings();
                }
                return 0;
            }
            int found = -1;
            int phov = -1;
            for (int i = 0; i < static_cast<int>(g_shell.tb_hits.size()); ++i) {
                if (PtInRect(&g_shell.tb_hits[static_cast<size_t>(i)].rc, pt)) {
                    found = i;
                    if (g_shell.tb_hits[static_cast<size_t>(i)].kind == TBH_PLUGIN_AREA && g_shell.cb.plugin_mgr) {
                        phov = g_shell.cb.plugin_mgr->hit_test(
                            pt.x - g_shell.plugin_dock_rc.left,
                            pt.y - g_shell.plugin_dock_rc.top);
                    }
                    break;
                }
            }
            if (found != g_shell.tb_hover_hit || phov != g_shell.plugin_hover_idx) {
                g_shell.tb_hover_hit = found;
                g_shell.plugin_hover_idx = phov;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (g_shell.is_resizing_tb) {
                ReleaseCapture();
                g_shell.is_resizing_tb = false;
                if (g_shell.cb.save_settings) {
                    g_shell.cb.save_settings(g_shell.cb.ctx);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_LBUTTONDOWN: {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            if (is_over_taskbar_resize_border(hwnd, pt)) {
                SetCapture(hwnd);
                g_shell.is_resizing_tb = true;
                POINT scr = pt;
                ClientToScreen(hwnd, &scr);
                g_shell.tb_resize_start_x = scr.x;
                g_shell.tb_resize_start_y = scr.y;
                RECT rc{};
                GetClientRect(hwnd, &rc);
                TaskbarEdge edge = g_shell.cb.settings ? g_shell.cb.settings->taskbar_edge : TaskbarEdge::Bottom;
                g_shell.tb_resize_start_size = (edge == TaskbarEdge::Left || edge == TaskbarEdge::Right)
                    ? (rc.right - rc.left)
                    : (rc.bottom - rc.top);
                return 0;
            }
            for (const auto& hz : g_shell.tb_hits) {
                if (!PtInRect(&hz.rc, pt)) continue;
                switch (hz.kind) {
                    case TBH_START:
                        if (g_shell.cb.toggle_menu) g_shell.cb.toggle_menu(g_shell.cb.ctx);
                        return 0;
                    case TBH_PINNED_APP:
                        if (g_shell.cb.launch_target && !hz.target_path.empty()) {
                            g_shell.cb.launch_target(g_shell.cb.ctx, hz.target_path.c_str(), false);
                        }
                        return 0;
                    case TBH_ADD_PIN: {
                        std::string app = browse_file_dialog(
                            hwnd, L"Pin Application to UltraShell Taskbar",
                            L"Applications (*.exe;*.lnk;*.bat;*.cmd)\0*.exe;*.lnk;*.bat;*.cmd\0All Files (*.*)\0*.*\0");
                        if (!app.empty()) shell_win32_pin_app(app);
                        return 0;
                    }
                    case TBH_POWERTOYS:
                        if (g_shell.cb.toggle_powertoys) g_shell.cb.toggle_powertoys(g_shell.cb.ctx);
                        return 0;
                    case TBH_RUNNING_WIN:
                        if (hz.target_hwnd && IsWindow(hz.target_hwnd)) {
                            if (IsIconic(hz.target_hwnd)) {
                                ShowWindow(hz.target_hwnd, SW_RESTORE);
                                SetForegroundWindow(hz.target_hwnd);
                            } else if (GetForegroundWindow() == hz.target_hwnd) {
                                ShowWindow(hz.target_hwnd, SW_MINIMIZE);
                            } else {
                                SetForegroundWindow(hz.target_hwnd);
                            }
                            refresh_running_windows();
                            InvalidateRect(hwnd, nullptr, FALSE);
                        }
                        return 0;
                    case TBH_PLUGIN_AREA:
                        if (g_shell.cb.plugin_mgr) {
                            g_shell.cb.plugin_mgr->dispatch_click(
                                pt.x - g_shell.plugin_dock_rc.left,
                                pt.y - g_shell.plugin_dock_rc.top,
                                OS_PLUGIN_BTN_LEFT);
                            InvalidateRect(hwnd, nullptr, FALSE);
                        }
                        return 0;
                    case TBH_CLOCK:
                        omni_win32_show_quick_settings();
                        return 0;
                    default:
                        break;
                }
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            POINT scr = pt;
            ClientToScreen(hwnd, &scr);
            for (const auto& hz : g_shell.tb_hits) {
                if (!PtInRect(&hz.rc, pt)) continue;
                switch (hz.kind) {
                    case TBH_START:
                        if (g_shell.cb.open_start_context) g_shell.cb.open_start_context(g_shell.cb.ctx, scr.x, scr.y);
                        return 0;
                    case TBH_PINNED_APP:
                        show_pinned_context_menu(hwnd, hz.index, hz.target_path, scr);
                        return 0;
                    case TBH_RUNNING_WIN:
                        show_running_win_context_menu(hwnd, hz.target_hwnd, hz.target_path, scr);
                        return 0;
                    case TBH_PLUGIN_AREA:
                        if (g_shell.cb.plugin_mgr) {
                            g_shell.cb.plugin_mgr->dispatch_click(
                                pt.x - g_shell.plugin_dock_rc.left,
                                pt.y - g_shell.plugin_dock_rc.top,
                                OS_PLUGIN_BTN_RIGHT);
                            InvalidateRect(hwnd, nullptr, FALSE);
                        }
                        return 0;
                    case TBH_CLOCK:
                        if (g_shell.cb.open_settings) g_shell.cb.open_settings(g_shell.cb.ctx);
                        return 0;
                    default:
                        break;
                }
            }
            if (g_shell.cb.open_start_context) g_shell.cb.open_start_context(g_shell.cb.ctx, scr.x, scr.y);
            return 0;
        }
        case WM_DROPFILES: {
            HDROP hDrop = reinterpret_cast<HDROP>(wp);
            UINT count = DragQueryFileW(hDrop, 0xFFFFFFFFU, nullptr, 0);
            for (UINT i = 0; i < count; ++i) {
                wchar_t path[MAX_PATH] = {};
                if (DragQueryFileW(hDrop, i, path, MAX_PATH) > 0) {
                    shell_win32_pin_app(w_utf8(path));
                }
            }
            DragFinish(hDrop);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

int scaled_taskbar_height() {
    int tbh = (g_shell.cb.settings && g_shell.cb.settings->taskbar_height >= 28)
        ? g_shell.cb.settings->taskbar_height
        : kTaskbarHeight;
    if (tbh > 240) tbh = 240;
    return MulDiv(tbh, get_shell_dpi(), 96);
}

/* ============================================================================
 * PUBLIC API
 * ============================================================================ */

void shell_win32_init(HINSTANCE hinst, HWND hwnd_host, const ShellHostCallbacks& cb) {
    g_shell.hInst = hinst;
    g_shell.hwnd_host = hwnd_host;
    g_shell.cb = cb;

    g_shell.f_title = CreateFontW(-16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_shell.f_bold  = CreateFontW(-13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_shell.f_main  = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_shell.f_small = CreateFontW(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_shell.f_glyph = CreateFontW(-10, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Consolas");

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpfnWndProc = desktop_wnd_proc;
    wc.lpszClassName = kDesktopClass;
    RegisterClassExW(&wc);

    wc.lpfnWndProc = taskbar_wnd_proc;
    wc.lpszClassName = kTaskbarClass;
    RegisterClassExW(&wc);
}

void shell_win32_shutdown() {
    register_appbar(false);

    if (g_shell.hwnd_taskbar && IsWindow(g_shell.hwnd_taskbar)) {
        DestroyWindow(g_shell.hwnd_taskbar);
        g_shell.hwnd_taskbar = nullptr;
    }
    if (g_shell.hwnd_desktop && IsWindow(g_shell.hwnd_desktop)) {
        DestroyWindow(g_shell.hwnd_desktop);
        g_shell.hwnd_desktop = nullptr;
    }
    if (g_shell.hbm_wall) {
        DeleteObject(g_shell.hbm_wall);
        g_shell.hbm_wall = nullptr;
    }

    HFONT* fonts[] = { &g_shell.f_title, &g_shell.f_bold, &g_shell.f_main, &g_shell.f_small, &g_shell.f_glyph };
    for (HFONT* f : fonts) {
        if (*f) { DeleteObject(*f); *f = nullptr; }
    }
}

void shell_win32_apply_settings() {
    if (!g_shell.cb.settings) return;
    const auto& s = *g_shell.cb.settings;
    int vx = s.multi_monitor_shell ? GetSystemMetrics(SM_XVIRTUALSCREEN) : 0;
    int vy = s.multi_monitor_shell ? GetSystemMetrics(SM_YVIRTUALSCREEN) : 0;
    int vw = s.multi_monitor_shell ? GetSystemMetrics(SM_CXVIRTUALSCREEN) : GetSystemMetrics(SM_CXSCREEN);
    int vh = s.multi_monitor_shell ? GetSystemMetrics(SM_CYVIRTUALSCREEN) : GetSystemMetrics(SM_CYSCREEN);
    if (vw <= 0) vw = GetSystemMetrics(SM_CXSCREEN);
    if (vh <= 0) vh = GetSystemMetrics(SM_CYSCREEN);
    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);

    /* 1. Multi-Monitor Independent Watermark-Free Desktop Canvas */
    if (s.independent_shell_mode) {
        if (!g_shell.hwnd_desktop || !IsWindow(g_shell.hwnd_desktop)) {
            g_shell.hwnd_desktop = CreateWindowExW(
                WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                kDesktopClass, L"UltraShell Independent Desktop",
                WS_POPUP,
                vx, vy, vw, vh,
                nullptr, nullptr, g_shell.hInst, nullptr);
            DragAcceptFiles(g_shell.hwnd_desktop, TRUE);
        } else {
            SetWindowPos(g_shell.hwnd_desktop, HWND_BOTTOM, vx, vy, vw, vh, SWP_NOACTIVATE);
        }
        ShowWindow(g_shell.hwnd_desktop, SW_SHOWNOACTIVATE);
        SetWindowPos(g_shell.hwnd_desktop, HWND_BOTTOM, vx, vy, vw, vh, SWP_NOACTIVATE);
        InvalidateRect(g_shell.hwnd_desktop, nullptr, FALSE);
    } else if (g_shell.hwnd_desktop && IsWindow(g_shell.hwnd_desktop)) {
        ShowWindow(g_shell.hwnd_desktop, SW_HIDE);
    }

    /* 2. Independent UltraShell Taskbar (4-Edge Dock + Floating Island Mode + DPI-scaled #2593) */
    bool show_tb = s.independent_shell_mode || s.independent_taskbar;
    int tbh = scaled_taskbar_height();
    int tx = 0, ty = sh - tbh, tw = sw, th = tbh;
    if (s.taskbar_edge == TaskbarEdge::Top) {
        tx = 0; ty = 0; tw = sw; th = tbh;
    } else if (s.taskbar_edge == TaskbarEdge::Left) {
        tx = 0; ty = 0; tw = std::max(72, tbh + 24); th = sh;
    } else if (s.taskbar_edge == TaskbarEdge::Right) {
        tw = std::max(72, tbh + 24); tx = sw - tw; ty = 0; th = sh;
    }
    if (s.taskbar_island_mode && (s.taskbar_edge == TaskbarEdge::Bottom || s.taskbar_edge == TaskbarEdge::Top)) {
        int margin = std::max(40, sw / 14);
        tx = margin;
        tw = std::max(480, sw - margin * 2);
        ty = (s.taskbar_edge == TaskbarEdge::Top) ? 8 : (sh - tbh - 8);
    }

    if (show_tb) {
        if (!g_shell.hwnd_taskbar || !IsWindow(g_shell.hwnd_taskbar)) {
            g_shell.hwnd_taskbar = CreateWindowExW(
                WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                kTaskbarClass, L"UltraShell Pinned Taskbar",
                WS_POPUP,
                tx, ty, tw, th,
                g_shell.hwnd_host, nullptr, g_shell.hInst, nullptr);
            DragAcceptFiles(g_shell.hwnd_taskbar, TRUE);
        } else {
            SetWindowPos(g_shell.hwnd_taskbar, HWND_TOPMOST, tx, ty, tw, th, SWP_NOACTIVATE);
        }
        register_appbar(s.independent_shell_mode && !s.taskbar_autohide && !s.taskbar_island_mode);
        refresh_running_windows();
        ShowWindow(g_shell.hwnd_taskbar, SW_SHOWNOACTIVATE);
        InvalidateRect(g_shell.hwnd_taskbar, nullptr, FALSE);
    } else {
        register_appbar(false);
        if (g_shell.hwnd_taskbar && IsWindow(g_shell.hwnd_taskbar)) {
            ShowWindow(g_shell.hwnd_taskbar, SW_HIDE);
        }
    }
}

void shell_win32_tick() {
    if (g_shell.hwnd_taskbar && IsWindowVisible(g_shell.hwnd_taskbar)) {
        /* Fix #2590: automatically drop taskbar behind exclusive/borderless fullscreen windows */
        bool hide_fs = g_shell.cb.settings && g_shell.cb.settings->taskbar_fullscreen_hide && is_foreground_fullscreen();
        /* v6.0 Auto-hide edge reveal check */
        if (g_shell.cb.settings && g_shell.cb.settings->taskbar_autohide) {
            POINT cur{};
            GetCursorPos(&cur);
            int sh = GetSystemMetrics(SM_CYSCREEN);
            bool near_edge = (g_shell.cb.settings->taskbar_edge == TaskbarEdge::Top) ? (cur.y <= 48) : (cur.y >= sh - 52);
            if (!near_edge) hide_fs = true;
        }
        SetWindowPos(g_shell.hwnd_taskbar, hide_fs ? HWND_BOTTOM : HWND_TOPMOST,
                     0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        refresh_running_windows();
        InvalidateRect(g_shell.hwnd_taskbar, nullptr, FALSE);
    }
    if (g_shell.hwnd_desktop && IsWindowVisible(g_shell.hwnd_desktop)) {
        SetWindowPos(g_shell.hwnd_desktop, HWND_BOTTOM, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (g_shell.cb.settings && g_shell.cb.settings->procedural_wallpaper != ProceduralWallpaper::None) {
            InvalidateRect(g_shell.hwnd_desktop, nullptr, FALSE);
        }
    }
}

bool shell_win32_is_app_pinned(const std::string& target_utf8) {
    if (!g_shell.cb.settings || target_utf8.empty()) return false;
    std::string needle = lower_ascii(target_utf8);
    std::string needle_base = lower_ascii(basename_of(target_utf8));
    for (const auto& p : g_shell.cb.settings->taskbar_pinned_apps) {
        if (lower_ascii(p) == needle || lower_ascii(basename_of(p)) == needle_base) {
            return true;
        }
    }
    return false;
}

bool shell_win32_pin_app(const std::string& target_utf8) {
    if (!g_shell.cb.settings || target_utf8.empty()) return false;
    if (shell_win32_is_app_pinned(target_utf8)) return false;
    g_shell.cb.settings->taskbar_pinned_apps.push_back(target_utf8);
    if (g_shell.cb.save_settings) g_shell.cb.save_settings(g_shell.cb.ctx);
    if (g_shell.hwnd_taskbar && IsWindow(g_shell.hwnd_taskbar)) {
        InvalidateRect(g_shell.hwnd_taskbar, nullptr, FALSE);
    }
    return true;
}

bool shell_win32_unpin_app(const std::string& target_utf8) {
    if (!g_shell.cb.settings || target_utf8.empty()) return false;
    std::string needle = lower_ascii(target_utf8);
    std::string needle_base = lower_ascii(basename_of(target_utf8));
    auto& pins = g_shell.cb.settings->taskbar_pinned_apps;
    auto old_sz = pins.size();
    pins.erase(std::remove_if(pins.begin(), pins.end(), [&](const std::string& p) {
        return lower_ascii(p) == needle || lower_ascii(basename_of(p)) == needle_base;
    }), pins.end());
    if (pins.size() != old_sz) {
        if (g_shell.cb.save_settings) g_shell.cb.save_settings(g_shell.cb.ctx);
        if (g_shell.hwnd_taskbar && IsWindow(g_shell.hwnd_taskbar)) {
            InvalidateRect(g_shell.hwnd_taskbar, nullptr, FALSE);
        }
        return true;
    }
    return false;
}

void shell_win32_repaint() {
    if (g_shell.hwnd_desktop && IsWindowVisible(g_shell.hwnd_desktop)) {
        InvalidateRect(g_shell.hwnd_desktop, nullptr, FALSE);
    }
    if (g_shell.hwnd_taskbar && IsWindowVisible(g_shell.hwnd_taskbar)) {
        InvalidateRect(g_shell.hwnd_taskbar, nullptr, FALSE);
    }
}

bool shell_win32_is_shell_active() {
    return g_shell.hwnd_desktop && IsWindow(g_shell.hwnd_desktop) && IsWindowVisible(g_shell.hwnd_desktop);
}

bool shell_win32_is_taskbar_visible() {
    return g_shell.hwnd_taskbar && IsWindow(g_shell.hwnd_taskbar) && IsWindowVisible(g_shell.hwnd_taskbar);
}

HWND shell_win32_desktop_hwnd() {
    return g_shell.hwnd_desktop;
}

HWND shell_win32_taskbar_hwnd() {
    return g_shell.hwnd_taskbar;
}

void shell_win32_set_demo_drag_rect(bool enabled, int x1, int y1, int x2, int y2) {
    g_shell.demo_drag = enabled;
    g_shell.demo_drag_rc = { x1, y1, x2, y2 };
    if (g_shell.hwnd_desktop && IsWindow(g_shell.hwnd_desktop)) {
        InvalidateRect(g_shell.hwnd_desktop, nullptr, FALSE);
    }
}

bool shell_win32_register_user_shell(const std::string& exe_path_utf8) {
    if (exe_path_utf8.empty()) return false;
    HKEY hKey = nullptr;
    LONG rc = RegCreateKeyExW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
        0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr);
    if (rc != ERROR_SUCCESS || !hKey) return false;

    std::wstring cmd = L"\"" + utf8_w(exe_path_utf8) + L"\" -shell";
    DWORD cb = static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t));
    rc = RegSetValueExW(hKey, L"Shell", 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()), cb);
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS;
}

bool shell_win32_restore_explorer_shell() {
    HKEY hKey = nullptr;
    LONG rc = RegOpenKeyExW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
        0, KEY_SET_VALUE, &hKey);
    if (rc != ERROR_SUCCESS || !hKey) return true; /* Nothing overridden */
    rc = RegDeleteValueW(hKey, L"Shell");
    RegCloseKey(hKey);
    return (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND);
}

} // namespace openshell

#endif /* _WIN32 */
