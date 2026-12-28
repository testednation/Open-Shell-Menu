/*
 * UltraShell Zero-Dependency Reimplementation
 * UltraShellMenu.exe — Native Win32 Start Menu (Classic1, Classic2, WinXP Luna,
 * Win7 Aero, Win8 Metro Start Screen, Win11 Fluent), Custom Backgrounds, Live RSS,
 * Virtual Desktops (XP SP3 -> Win11), Start Button, Taskbar Plugin Dock & MFT Search Host
 *
 * Pure C++20 + stock Win32 APIs (zero ATL, zero WTL, zero MFC, zero third-party libs).
 * Compatible from Windows XP SP3 (x86) through Windows 11 24H2+ (x64).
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

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "openshell/hook_api.h"
#include "openshell/ipc_protocol.hpp"
#include "openshell/menu_model.hpp"
#include "openshell/mft_index.hpp"
#include "openshell/plugin_host.hpp"
#include "openshell/rss_feed.hpp"
#include "openshell/search_query.hpp"
#include "openshell/settings.hpp"
#include "openshell/skin.hpp"
#include "openshell/virtual_desktops.hpp"
#include "openshell/process_killer.hpp"
#include "openshell/lnk_resolver.hpp"
#include "openshell/config_pack.hpp"
#include "openshell/omni_win32.hpp"
#include "openshell/icon_cache_win32.hpp"
#include "openshell/power_engine.hpp"
#include "openshell/power_win32.hpp"
#include "openshell/startmenux.hpp"
#include "dashboard_win32.hpp"
#include "shell_win32.hpp"
#include "powertoys_win32.hpp"

namespace {

constexpr const wchar_t* kMutexName      = L"Local\\UltraShell_SingleInstance";
constexpr const wchar_t* kHostClass      = L"UltraShell_Host";
constexpr const wchar_t* kMenuClass      = L"UltraShell_Menu";
constexpr const wchar_t* kStartBtnClass  = L"UltraShell_StartBtn";
constexpr const wchar_t* kPluginDockCls  = L"UltraShell_PluginDock";
constexpr const wchar_t* kSettingsClass  = L"UltraShell_Settings";

constexpr UINT WM_APP_TRAY       = WM_APP + 10;
constexpr UINT WM_APP_CMD        = WM_APP + 11;
constexpr UINT WM_APP_INDEX_DONE = WM_APP + 12;
constexpr UINT WM_APP_RSS_DONE   = WM_APP + 13;

constexpr WPARAM CMD_OPEN      = 1;
constexpr WPARAM CMD_TOGGLE    = 2;
constexpr WPARAM CMD_SETTINGS  = 3;
constexpr WPARAM CMD_RELOAD    = 4;
constexpr WPARAM CMD_EXIT      = 5;
constexpr WPARAM CMD_DASHBOARD = 6;
constexpr WPARAM CMD_WIDGETS   = 7;
constexpr WPARAM CMD_SHELL     = 8;
constexpr WPARAM CMD_POWERTOYS = 9;

constexpr int IDC_SEARCH_EDIT = 1001;
constexpr UINT_PTR TIMER_STARTBTN_SYNC   = 1;
constexpr UINT_PTR TIMER_SEARCH_DEBOUNCE = 2;
constexpr UINT_PTR TIMER_PLUGIN_TICK     = 3;
constexpr UINT_PTR TIMER_RSS_ROTATE      = 4;

/* Settings dialog control IDs */
constexpr int ID_SET_STYLE       = 2001;
constexpr int ID_SET_SKIN        = 2002;
constexpr int ID_SET_BGMODE      = 2003;
constexpr int ID_SET_BGPRESET    = 2004;
constexpr int ID_SET_BGBROWSE    = 2005;
constexpr int ID_SET_SEARCHMODE  = 2006;
constexpr int ID_SET_RSSURL      = 2007;
constexpr int ID_SET_VDCOUNT     = 2008;
constexpr int ID_SET_MATCHPATH   = 2009;
constexpr int ID_SET_STARTBTN    = 2010;
constexpr int ID_SET_WINKEY      = 2011;
constexpr int ID_SET_PLUGINS     = 2012;
constexpr int ID_SET_RSSENABLE   = 2013;
constexpr int ID_SET_VDENABLE    = 2014;
constexpr int ID_SET_BACKSPACE   = 2015;
constexpr int ID_SET_WIN11CENTER = 2016;
constexpr int ID_SET_REINDEX     = 2017;
constexpr int ID_SET_INSTALLSVC  = 2018;
constexpr int ID_SET_REFRESHRSS  = 2019;
constexpr int ID_SET_RELOADPLUG  = 2020;
constexpr int ID_SET_OK          = 2021;
constexpr int ID_SET_CANCEL      = 2022;
constexpr int ID_SET_STATUS      = 2023;
constexpr int ID_SET_OPENDECK    = 2024;
constexpr int ID_SET_DASHWIDGETS = 2025;
constexpr int ID_SET_DOUBLEESC   = 2026;
constexpr int ID_SET_DOUBLEESCTI = 2027;
constexpr int ID_SET_INDEPSHELL  = 2028;
constexpr int ID_SET_INDEPTB     = 2029;
constexpr int ID_SET_DRAGWIDGET  = 2030;
constexpr int ID_SET_POWERTOYS   = 2031;
constexpr int ID_SET_PTHOTKEYS   = 2032;
constexpr int ID_SET_OPENPT      = 2033;
constexpr int ID_SET_DARKSETTINGS= 2034;
constexpr int ID_SET_CLEARRECENT = 2035;
constexpr int ID_SET_MOUSEUP     = 2036;
constexpr int ID_SET_TBLABELS    = 2037;
constexpr int ID_SET_TBLOCK      = 2038;
constexpr int ID_SET_SMX_VGROUPS = 2039;
constexpr int ID_SET_SMX_ONECLICK= 2040;
constexpr int ID_SET_SMX_FULLSCREEN= 2041;
constexpr int ID_SET_SMX_25PLACES= 2042;

using PFN_SetSuspendState = BOOLEAN (WINAPI*)(BOOLEAN, BOOLEAN, BOOLEAN);
using PFN_DwmSetWindowAttribute = HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
using PFN_GetDpiForSystemMenu = UINT (WINAPI*)();

inline int get_menu_dpi() {
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (hUser) {
        auto pDpi = reinterpret_cast<PFN_GetDpiForSystemMenu>(
            reinterpret_cast<void*>(GetProcAddress(hUser, "GetDpiForSystem")));
        if (pDpi) {
            UINT d = pDpi();
            if (d >= 72 && d <= 480) return static_cast<int>(d);
        }
    }
    HDC hdc = GetDC(nullptr);
    int d = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
    if (hdc) ReleaseDC(nullptr, hdc);
    return d > 0 ? d : 96;
}

/* Minimal OPENFILENAMEW subset for dynamic comdlg32.dll LoadLibraryW (zero static comdlg32 import!) */
struct DynOpenFileNameW {
    DWORD         lStructSize;
    HWND          hwndOwner;
    HINSTANCE     hInstance;
    LPCWSTR       lpstrFilter;
    LPWSTR        lpstrCustomFilter;
    DWORD         nMaxCustFilter;
    DWORD         nFilterIndex;
    LPWSTR        lpstrFile;
    DWORD         nMaxFile;
    LPWSTR        lpstrFileTitle;
    DWORD         nMaxFileTitle;
    LPCWSTR       lpstrInitialDir;
    LPCWSTR       lpstrTitle;
    DWORD         Flags;
    WORD          nFileOffset;
    WORD          nFileExtension;
    LPCWSTR       lpstrDefExt;
    LPARAM        lCustData;
    void*         lpfnHook;
    LPCWSTR       lpTemplateName;
    void*         pvReserved;
    DWORD         dwReserved;
    DWORD         FlagsEx;
};
using PFN_GetOpenFileNameW = BOOL (WINAPI*)(DynOpenFileNameW*);

struct BgPresetDef {
    const char* name;
    const wchar_t* label;
    uint32_t c1;
    uint32_t c2;
};

static const BgPresetDef kBgPresets[] = {
    {"MetroTeal",     L"Metro Teal (Win8)",      0x004D60U, 0x002430U},
    {"Win8Purple",    L"Metro Purple (Win8)",    0x3B1D60U, 0x1D0E34U},
    {"MidnightOcean", L"Midnight Ocean",         0x102542U, 0x091322U},
    {"EmeraldNight",  L"Emerald Night",          0x0B4F3AU, 0x05261CU},
    {"SunsetSlate",   L"Sunset Slate",           0x4A2545U, 0x1B1D36U},
    {"ObsidianDark",  L"Obsidian Charcoal",      0x202226U, 0x121316U},
    {"XpLunaBlue",    L"Windows XP Luna Blue",   0x1C5AB5U, 0x0E3678U}
};

inline COLORREF rgb_to_colorref(uint32_t rgb) {
    return RGB((rgb >> 16) & 0xFFU, (rgb >> 8) & 0xFFU, rgb & 0xFFU);
}

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

std::string wide_to_utf8(const wchar_t* ws) {
    if (!ws || !*ws) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws, -1, &out[0], n, nullptr, nullptr);
    return out;
}

std::string get_exe_directory() {
    wchar_t exe_dir[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe_dir, MAX_PATH);
    std::string base = wide_to_utf8(exe_dir);
    size_t slash = base.find_last_of("\\/");
    if (slash != std::string::npos) base.resize(slash);
    return base;
}

std::string format_size_short(uint64_t sz, bool is_dir) {
    if (is_dir) return "Folder";
    char buf[32];
    if (sz >= (1024ULL * 1024ULL * 1024ULL)) {
        std::snprintf(buf, sizeof(buf), "%.1f GB", static_cast<double>(sz) / (1024.0 * 1024.0 * 1024.0));
    } else if (sz >= (1024ULL * 1024ULL)) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(sz) / (1024.0 * 1024.0));
    } else if (sz >= 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.0f KB", static_cast<double>(sz) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(sz));
    }
    return buf;
}

/* Pure GDI vertical gradient fill (zero msimg32.dll dependency -> XP SP3 safe!) */
void fill_vgradient(HDC hdc, const RECT& r, COLORREF top_c, COLORREF bot_c) {
    int h = r.bottom - r.top;
    if (h <= 0 || r.right <= r.left) return;
    int r0 = GetRValue(top_c), g0 = GetGValue(top_c), b0 = GetBValue(top_c);
    int r1 = GetRValue(bot_c), g1 = GetGValue(bot_c), b1 = GetBValue(bot_c);
    for (int y = 0; y < h; ++y) {
        int cr = r0 + ((r1 - r0) * y) / h;
        int cg = g0 + ((g1 - g0) * y) / h;
        int cb = b0 + ((b1 - b0) * y) / h;
        HBRUSH br = CreateSolidBrush(RGB(cr, cg, cb));
        RECT strip = { r.left, r.top + y, r.right, r.top + y + 1 };
        FillRect(hdc, &strip, br);
        DeleteObject(br);
    }
}

struct LeftRow {
    enum class Kind : uint8_t {
        Program,
        Folder,
        AllProgramsToggle,
        BackToggle,
        SearchResult,
        CategoryHeader
    };
    Kind kind = Kind::Program;
    std::string label;
    std::string subtitle;
    std::string target;
    uint64_t    file_size = 0;
    bool        is_dir = false;
    int         indent = 0;
    openshell::MenuEntry* folder_ref = nullptr;
    openshell::VirtualGroup vgroup = openshell::VirtualGroup::Other;
    bool        is_vg_header = false;
    bool        is_folded = false;
};

struct GridTile {
    std::string label;
    std::string subtitle;
    std::string target;
    bool        is_dir = false;
    uint32_t    accent_rgb = 0x0078D7U;
    RECT        rc{};
};

struct AppState {
    HINSTANCE hInst = nullptr;
    HWND hwnd_host = nullptr;
    HWND hwnd_menu = nullptr;
    HWND hwnd_search = nullptr;
    HWND hwnd_startbtn = nullptr;
    HWND hwnd_plugindock = nullptr;
    HWND hwnd_settings = nullptr;
    UINT wm_toggle = 0;
    UINT wm_force_close = 0;
    UINT wm_taskbar_created = 0;
    HBRUSH brush_dark_bg = nullptr;
    HBRUSH brush_dark_edit = nullptr;

    openshell::OpenShellSettings settings;
    openshell::SkinDefinition    skin;
    openshell::RankStore         ranks;
    openshell::FileActivityLog   activity_log;
    std::string                  settings_path;
    std::string                  ranks_path;
    std::string                  rss_cache_path;

    openshell::MenuEntry              programs_root;
    std::vector<openshell::MenuEntry> right_places;
    std::vector<openshell::MenuEntry> power_actions;

    /* Start Menu X Engine (Virtual Groups, 1-Click Launch, Power Timer) */
    openshell::VirtualGroupManager virtual_groups;
    openshell::SmxOneClickStore    one_click_store;
    openshell::SmxPowerTimer       power_timer;
    std::string                    smx_ini_path;

    struct SmxTabRect {
        openshell::VirtualGroup group = openshell::VirtualGroup::All;
        RECT rc{};
    };
    std::vector<SmxTabRect> smx_tab_rects;
    RECT rc_smx_expand_btn{};
    RECT rc_smx_timer_badge{};

    /* Custom Background Bitmap Cache */
    HBITMAP     bg_bitmap = nullptr;
    std::string bg_bitmap_loaded_path;

    /* Virtual Desktops Manager (XP SP3 -> Win11) */
    openshell::VirtualDesktopManager desktop_mgr;

    /* Live RSS Feeds State */
    openshell::Mutex              rss_mtx;
    std::vector<openshell::RssItem> rss_items;
    size_t                        rss_display_idx = 0;
    volatile LONG                 rss_fetching = 0;

    /* Taskbar plugins */
    openshell::TaskbarPluginManager plugin_mgr;
    int  plugin_hover_idx = -1;
    int  dock_width = 0;

    /* Local in-process MFT/FS index */
    openshell::MftIndex local_index;
    std::string         active_search_backend = "Initializing...";
    volatile LONG       indexing_active = 0;
    bool                service_available = false;
    uint64_t            cached_svc_files = 0;
    uint64_t            cached_svc_dirs = 0;

    /* Interactive menu state */
    bool showing_all_programs = false;
    std::string search_query;
    std::string search_status_line;
    std::vector<openshell::SearchHit> search_hits;
    std::vector<LeftRow> left_rows;
    std::vector<GridTile> grid_tiles;
    std::vector<GridTile> rec_tiles;
    int scroll_offset = 0;
    int hover_left = -1;
    int selected_left = 0;
    int hover_right = -1;
    int hover_grid = -1;
    int hover_rec = -1;
    bool hover_allapps = false;
    bool hover_metro_rss = false;
    bool hover_metro_mft = false;
    int  hover_metro_vd = -1;
    bool hover_shutdown = false;
    bool hover_shutdown_arrow = false;
    bool hover_xp_logoff = false;
    bool startbtn_hover = false;
    bool startbtn_pressed = false;

    /* Layout rects (client coords of hwnd_menu) */
    int menu_w = 470;
    int menu_h = 540;
    RECT rc_header{};
    RECT rc_footer{};
    RECT rc_left{};
    RECT rc_right{};
    RECT rc_search_box{};
    RECT rc_status{};
    RECT rc_shutdown_main{};
    RECT rc_shutdown_arrow{};
    RECT rc_xp_logoff{};
    RECT rc_allapps_btn{};
    RECT rc_metro_rss{};
    RECT rc_metro_vd{};
    RECT rc_metro_mft{};
    std::vector<RECT> rc_metro_vd_cells;

    /* GDI fonts */
    HFONT font_main = nullptr;
    HFONT font_bold = nullptr;
    HFONT font_title = nullptr;
    HFONT font_metro_big = nullptr;
    HFONT font_small = nullptr;
    HBRUSH brush_search = nullptr;

    NOTIFYICONDATAW nid{};
    WNDPROC orig_search_proc = nullptr;
};

AppState g_app;

void open_settings_window();
void position_and_show_menu(const char* initial_search = nullptr);
void launch_target(const std::string& target, bool run_as_admin = false, bool open_parent = false);
void sync_plugin_dock_position();
void trigger_rss_refresh();

/* --- Custom Background Loader & Renderer --- */

void reload_background_bitmap() {
    std::string want_path;
    if (g_app.settings.bg_mode == openshell::BackgroundMode::ImageBmp) {
        want_path = g_app.settings.bg_image_path;
    } else if (g_app.settings.bg_mode == openshell::BackgroundMode::DesktopWallpaper) {
        wchar_t wp[MAX_PATH] = {};
        if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, wp, 0) && wp[0]) {
            want_path = wide_to_utf8(wp);
        }
    }

    if (want_path == g_app.bg_bitmap_loaded_path) return;
    if (g_app.bg_bitmap) {
        DeleteObject(g_app.bg_bitmap);
        g_app.bg_bitmap = nullptr;
    }
    g_app.bg_bitmap_loaded_path = want_path;
    if (!want_path.empty()) {
        std::wstring w = utf8_to_wide(want_path);
        g_app.bg_bitmap = static_cast<HBITMAP>(
            LoadImageW(nullptr, w.c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE));
    }
}

void paint_custom_background(HDC hdc, const RECT& rc, COLORREF fallback_solid) {
    auto mode = g_app.settings.bg_mode;
    if ((mode == openshell::BackgroundMode::ImageBmp || mode == openshell::BackgroundMode::DesktopWallpaper) &&
        g_app.bg_bitmap) {
        BITMAP bm{};
        if (GetObjectW(g_app.bg_bitmap, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight > 0) {
            HDC bdc = CreateCompatibleDC(hdc);
            HGDIOBJ old = SelectObject(bdc, g_app.bg_bitmap);
            SetStretchBltMode(hdc, HALFTONE);
            StretchBlt(hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                       bdc, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
            SelectObject(bdc, old);
            DeleteDC(bdc);
            return;
        }
    }
    if (mode == openshell::BackgroundMode::Gradient ||
        (mode == openshell::BackgroundMode::DesktopWallpaper && !g_app.bg_bitmap)) {
        fill_vgradient(hdc, rc,
            rgb_to_colorref(g_app.settings.bg_color1_rgb),
            rgb_to_colorref(g_app.settings.bg_color2_rgb));
        return;
    }
    if (mode == openshell::BackgroundMode::SolidColor) {
        HBRUSH br = CreateSolidBrush(rgb_to_colorref(g_app.settings.bg_color1_rgb));
        FillRect(hdc, &rc, br);
        DeleteObject(br);
        return;
    }
    HBRUSH br = CreateSolidBrush(fallback_solid);
    FillRect(hdc, &rc, br);
    DeleteObject(br);
}

/* --- RSS Feed Background Fetcher --- */

DWORD WINAPI rss_fetch_thread(LPVOID) {
    InterlockedExchange(&g_app.rss_fetching, 1);
    auto fetched = openshell::rss_win32_fetch_all(g_app.settings.rss_feeds, 8);
    if (!fetched.empty()) {
        {
            openshell::ScopedLock lk(g_app.rss_mtx);
            g_app.rss_items = std::move(fetched);
            g_app.rss_display_idx = 0;
        }
        openshell::rss_save_cache(g_app.rss_cache_path, g_app.rss_items);
    }
    InterlockedExchange(&g_app.rss_fetching, 0);
    if (g_app.hwnd_host) PostMessageW(g_app.hwnd_host, WM_APP_RSS_DONE, 0, 0);
    return 0;
}

void ensure_rss_fallback_items() {
    openshell::ScopedLock lk(g_app.rss_mtx);
    if (!g_app.rss_items.empty()) return;
    openshell::rss_load_cache(g_app.rss_cache_path, g_app.rss_items);
    if (g_app.rss_items.empty()) {
        g_app.rss_items.push_back({
            "UltraShell v5.2: Tesla / OpenDeck Dashboard & Per-Desktop Widgets",
            "https://github.com/testednation/Open-Shell-Menu/releases",
            "Automotive telemetry cluster, programmable OpenDeck pads & independent desktop widgets.",
            "Live Ready", "UltraShell Feed"
        });
        g_app.rss_items.push_back({
            "Direct NTFS $MFT Engine: 100,000 Files Indexed in 25.6 ms",
            "https://github.com/testednation/Open-Shell-Menu",
            "Zero third-party libraries; sub-millisecond search over Named Pipe IPC.",
            "Benchmark", "UltraShell MFT"
        });
        g_app.rss_items.push_back({
            "5 Pure-C17 Taskbar Plugins Verified for Windows XP SP3 -> Win11",
            "https://github.com/testednation/Open-Shell-Menu",
            "OpenDeck, Virtual Desktops, RSS Ticker, SysMon Sparkline & MFT QuickSearch.",
            "PE Audited", "UltraShell SDK"
        });
    }
}

void trigger_rss_refresh() {
    if (!g_app.settings.rss_enabled || g_app.settings.rss_feeds.empty()) return;
    if (InterlockedCompareExchange(&g_app.rss_fetching, 0, 0) != 0) return;
    HANDLE h = CreateThread(nullptr, 0, rss_fetch_thread, nullptr, 0, nullptr);
    if (h) CloseHandle(h);
}

/* --- Taskbar Plugin Host Callbacks (Pure C ABI) --- */

void OS_TASKBAR_PLUGIN_CALL host_cb_repaint(void*) {
    if (g_app.hwnd_plugindock && IsWindowVisible(g_app.hwnd_plugindock)) {
        InvalidateRect(g_app.hwnd_plugindock, nullptr, FALSE);
    }
    openshell::shell_win32_repaint();
}

void OS_TASKBAR_PLUGIN_CALL host_cb_open_menu(void*, const char* initial_search) {
    position_and_show_menu(initial_search);
}

void OS_TASKBAR_PLUGIN_CALL host_cb_launch(void*, const char* target, bool run_as_admin) {
    if (target && *target) launch_target(target, run_as_admin, false);
}

void OS_TASKBAR_PLUGIN_CALL host_cb_mft_stats(void*, uint64_t* out_files, uint64_t* out_dirs) {
    if (g_app.service_available && (g_app.cached_svc_files > 0 || g_app.cached_svc_dirs > 0)) {
        if (out_files) *out_files = g_app.cached_svc_files;
        if (out_dirs)  *out_dirs  = g_app.cached_svc_dirs;
        return;
    }
    auto st = g_app.local_index.stats();
    if (out_files) *out_files = st.alive_files;
    if (out_dirs)  *out_dirs  = st.alive_dirs;
}

void OS_TASKBAR_PLUGIN_CALL host_cb_open_settings(void*) {
    open_settings_window();
}

void OS_TASKBAR_PLUGIN_CALL host_cb_get_desktop_info(void*, uint32_t* out_active, uint32_t* out_count) {
    if (out_active) *out_active = g_app.desktop_mgr.active_desktop();
    if (out_count)  *out_count  = g_app.desktop_mgr.desktop_count();
}

void OS_TASKBAR_PLUGIN_CALL host_cb_switch_desktop(void*, uint32_t desktop_idx) {
    if (!g_app.settings.virtual_desktops_enabled) return;
    if (g_app.settings.virtual_desktop_win10_native) {
        if (desktop_idx > g_app.desktop_mgr.active_desktop()) openshell::VirtualDesktopManager::win10_native_switch_next();
        else if (desktop_idx < g_app.desktop_mgr.active_desktop()) openshell::VirtualDesktopManager::win10_native_switch_prev();
    }
    g_app.desktop_mgr.switch_to(desktop_idx);
    openshell::dashboard_win32_sync_desktop_widgets();
    openshell::shell_win32_repaint();
    if (g_app.hwnd_menu && IsWindowVisible(g_app.hwnd_menu)) InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
    if (g_app.hwnd_plugindock && IsWindowVisible(g_app.hwnd_plugindock)) InvalidateRect(g_app.hwnd_plugindock, nullptr, FALSE);
}

void OS_TASKBAR_PLUGIN_CALL host_cb_toggle_dashboard(void*) {
    openshell::dashboard_win32_toggle();
}

void OS_TASKBAR_PLUGIN_CALL host_cb_toggle_desktop_widgets(void*) {
    openshell::dashboard_win32_set_widgets_enabled(!openshell::dashboard_win32_widgets_enabled());
}

bool OS_TASKBAR_PLUGIN_CALL host_cb_get_rss_headline(
    void*, uint32_t index, char* out_title, size_t title_cap,
    char* out_link, size_t link_cap, uint32_t* out_total)
{
    openshell::ScopedLock lk(g_app.rss_mtx);
    if (out_total) *out_total = static_cast<uint32_t>(g_app.rss_items.size());
    if (g_app.rss_items.empty()) return false;
    const auto& it = g_app.rss_items[index % g_app.rss_items.size()];
    if (out_title && title_cap > 0) {
        std::snprintf(out_title, title_cap, "%s", it.title.c_str());
    }
    if (out_link && link_cap > 0) {
        std::snprintf(out_link, link_cap, "%s", it.link.c_str());
    }
    return true;
}

void reload_taskbar_plugins() {
    g_app.plugin_mgr.unload_all();
    if (!g_app.settings.taskbar_plugins_enabled) {
        sync_plugin_dock_position();
        return;
    }

    os_taskbar_host_api_v1_t host{};
    host.api_version            = OS_TASKBAR_PLUGIN_API_VERSION;
    host.host_ctx               = &g_app;
    host.request_repaint        = host_cb_repaint;
    host.open_start_menu        = host_cb_open_menu;
    host.launch_target          = host_cb_launch;
    host.get_mft_stats          = host_cb_mft_stats;
    host.open_settings          = host_cb_open_settings;
    host.get_desktop_info       = host_cb_get_desktop_info;
    host.switch_desktop         = host_cb_switch_desktop;
    host.get_rss_headline       = host_cb_get_rss_headline;
    host.toggle_dashboard       = host_cb_toggle_dashboard;
    host.toggle_desktop_widgets = host_cb_toggle_desktop_widgets;
    g_app.plugin_mgr.set_host_api(host);

    std::string base = get_exe_directory();
    size_t loaded = g_app.plugin_mgr.load_directory(
        base + "\\" + g_app.settings.plugins_dir, g_app.settings.disabled_plugins);
    if (loaded == 0) {
        g_app.plugin_mgr.load_directory(base, g_app.settings.disabled_plugins);
    }
    sync_plugin_dock_position();
}

void rebuild_fonts() {
    if (g_app.font_main) DeleteObject(g_app.font_main);
    if (g_app.font_bold) DeleteObject(g_app.font_bold);
    if (g_app.font_title) DeleteObject(g_app.font_title);
    if (g_app.font_metro_big) DeleteObject(g_app.font_metro_big);
    if (g_app.font_small) DeleteObject(g_app.font_small);
    if (g_app.brush_search) DeleteObject(g_app.brush_search);

    std::wstring face = utf8_to_wide(g_app.skin.main_font.family);
    if (face.empty()) face = L"Segoe UI";
    if (g_app.settings.menu_style == openshell::MenuStyle::WinXP) face = L"Tahoma";
    int pt = g_app.skin.main_font.size_pt > 0 ? g_app.skin.main_font.size_pt : 9;
    HDC hdc = GetDC(nullptr);
    int dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
    if (hdc) ReleaseDC(nullptr, hdc);

    int h_main  = -MulDiv(pt, dpi, 72);
    int h_title = -MulDiv(pt + 3, dpi, 72);
    int h_metro = -MulDiv(24, dpi, 72);
    int h_small = -MulDiv(std::max(7, pt - 1), dpi, 72);

    g_app.font_main = CreateFontW(h_main, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face.c_str());
    g_app.font_bold = CreateFontW(h_main, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face.c_str());
    g_app.font_title = CreateFontW(h_title, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face.c_str());
    g_app.font_metro_big = CreateFontW(h_metro, 0, 0, 0, FW_LIGHT, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face.c_str());
    g_app.font_small = CreateFontW(h_small, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face.c_str());
    g_app.brush_search = CreateSolidBrush(rgb_to_colorref(g_app.skin.search_bg));
}

void load_active_skin() {
    std::string base = get_exe_directory();
    std::string sk_name = g_app.settings.skin_name;
    if (g_app.settings.menu_style == openshell::MenuStyle::WinXP && sk_name == "Win7Aero7") {
        sk_name = "WinXP";
    } else if (g_app.settings.menu_style == openshell::MenuStyle::Win8Metro && sk_name == "Win7Aero7") {
        sk_name = "Win8Metro";
    } else if (g_app.settings.menu_style == openshell::MenuStyle::Win11 && sk_name == "Win7Aero7") {
        sk_name = "Win11Dark";
    }

    std::vector<std::string> candidates = {
        base + "\\" + g_app.settings.skins_dir + "\\" + sk_name + "\\SkinDescription.txt",
        base + "\\Skins\\" + sk_name + "\\SkinDescription.txt",
        base + "\\Src\\Skins\\" + sk_name + "\\SkinDescription.txt",
        base + "\\..\\Src\\Skins\\" + sk_name + "\\SkinDescription.txt"
    };

    bool loaded = false;
    for (const auto& p : candidates) {
        if (openshell::skin_load_from_file(p, g_app.skin)) {
            loaded = true;
            break;
        }
    }
    if (!loaded) {
        g_app.skin = openshell::skin_builtin_preset(sk_name);
    }
    reload_background_bitmap();
    rebuild_fonts();
}

void compute_layout() {
    auto style = g_app.settings.menu_style;
    g_app.rc_header = {};
    g_app.rc_footer = {};
    g_app.rc_xp_logoff = {};
    g_app.rc_allapps_btn = {};
    g_app.rc_metro_rss = {};
    g_app.rc_metro_vd = {};
    g_app.rc_metro_mft = {};
    g_app.rc_metro_vd_cells.clear();

    if (style == openshell::MenuStyle::Win8Metro) {
        g_app.menu_w = 820;
        g_app.menu_h = 540;
        const int pad = 26;
        g_app.rc_header      = { pad, 14, g_app.menu_w - pad, 66 };
        g_app.rc_search_box  = { 180, 24, 540, 54 };
        g_app.rc_status      = { 180, 56, 540, 74 };
        g_app.rc_left        = { pad, 86, 514, g_app.menu_h - 52 };
        g_app.rc_right       = { 532, 86, g_app.menu_w - pad, g_app.menu_h - 52 };
        g_app.rc_metro_rss   = { 532, 86, g_app.menu_w - pad, 242 };
        g_app.rc_metro_vd    = { 532, 254, g_app.menu_w - pad, 366 };
        g_app.rc_metro_mft   = { 532, 378, g_app.menu_w - pad, 466 };
        g_app.rc_allapps_btn = { pad, g_app.menu_h - 42, pad + 132, g_app.menu_h - 14 };
        g_app.rc_shutdown_main  = { g_app.menu_w - pad - 44, 22, g_app.menu_w - pad, 54 };
        g_app.rc_shutdown_arrow = g_app.rc_shutdown_main;

        uint32_t dcnt = g_app.desktop_mgr.desktop_count();
        int inner_w = (g_app.rc_metro_vd.right - g_app.rc_metro_vd.left) - 20;
        int cw = dcnt ? (inner_w / static_cast<int>(dcnt)) : inner_w;
        for (uint32_t i = 0; i < dcnt; ++i) {
            RECT cr = {
                g_app.rc_metro_vd.left + 10 + static_cast<int>(i) * cw + 3,
                g_app.rc_metro_vd.top + 48,
                g_app.rc_metro_vd.left + 10 + static_cast<int>(i + 1) * cw - 3,
                g_app.rc_metro_vd.bottom - 14
            };
            g_app.rc_metro_vd_cells.push_back(cr);
        }
        return;
    }

    if (style == openshell::MenuStyle::Win11) {
        g_app.menu_w = 590;
        g_app.menu_h = 610;
        const int pad = 22;
        const int footer_h = 54;
        g_app.rc_search_box  = { pad, 20, g_app.menu_w - pad, 54 };
        g_app.rc_status      = { pad + 4, 56, g_app.menu_w - pad, 74 };
        g_app.rc_left        = { pad, 78, g_app.menu_w - pad, g_app.menu_h - footer_h - 8 };
        g_app.rc_right       = { 0, 0, 0, 0 };
        g_app.rc_footer      = { 1, g_app.menu_h - footer_h, g_app.menu_w - 1, g_app.menu_h - 1 };
        g_app.rc_allapps_btn = { g_app.menu_w - pad - 92, 80, g_app.menu_w - pad, 104 };
        g_app.rc_shutdown_main  = { g_app.menu_w - pad - 36, g_app.menu_h - footer_h + 11, g_app.menu_w - pad, g_app.menu_h - 11 };
        g_app.rc_shutdown_arrow = g_app.rc_shutdown_main;
        return;
    }

    if (style == openshell::MenuStyle::WinXP) {
        g_app.menu_w = 430;
        g_app.menu_h = 530;
        const int header_h = 56;
        const int footer_h = 44;
        const int search_h = g_app.settings.search_enabled ? 26 : 0;
        const int status_h = g_app.settings.search_enabled ? 18 : 0;
        const int body_top = header_h + 2;
        const int body_bot = g_app.menu_h - footer_h;
        const int left_w = 238;

        g_app.rc_header = { 1, 1, g_app.menu_w - 1, header_h };
        g_app.rc_footer = { 1, body_bot, g_app.menu_w - 1, g_app.menu_h - 1 };
        g_app.rc_left   = { 4, body_top, 4 + left_w, body_bot - search_h - status_h - 4 };
        g_app.rc_status = { 6, g_app.rc_left.bottom + 1, 4 + left_w, g_app.rc_left.bottom + 1 + status_h };
        g_app.rc_search_box = { 6, body_bot - search_h - 3, 4 + left_w - 2, body_bot - 3 };
        g_app.rc_right  = { 4 + left_w + 2, body_top, g_app.menu_w - 4, body_bot - 2 };
        g_app.rc_xp_logoff     = { g_app.menu_w - 240, body_bot + 8, g_app.menu_w - 146, body_bot + 36 };
        g_app.rc_shutdown_main = { g_app.menu_w - 140, body_bot + 8, g_app.menu_w - 10, body_bot + 36 };
        g_app.rc_shutdown_arrow = g_app.rc_shutdown_main;
        return;
    }

    /* Classic1, Classic2, Win7 */
    bool two_col = (style != openshell::MenuStyle::Classic1);
    g_app.menu_w = two_col ? 470 : 280;
    g_app.menu_h = (style == openshell::MenuStyle::Classic1) ? 460 : 540;

    int pad = 10;
    int left_w = two_col ? 286 : (g_app.menu_w - pad * 2);

    /* Start Menu X Fullscreen / Multi-Column View */
    if (g_app.settings.start_menu_x_fullscreen) {
        int sw = GetSystemMetrics(SM_CXSCREEN);
        int sh = GetSystemMetrics(SM_CYSCREEN);
        int tbh = openshell::scaled_taskbar_height();
        g_app.menu_w = std::min(1080, sw - 32);
        g_app.menu_h = std::min(780, sh - tbh - 24);
        left_w = two_col ? (g_app.menu_w - pad - 260) : (g_app.menu_w - pad * 2);
    }

    int search_h = g_app.settings.search_enabled ? 28 : 0;
    int status_h = g_app.settings.search_enabled ? 20 : 0;
    int timer_h = g_app.power_timer.is_active() ? 24 : 0;

    g_app.rc_left = { pad, pad, pad + left_w, g_app.menu_h - pad - search_h - status_h - timer_h - 6 };
    g_app.rc_status = { pad, g_app.rc_left.bottom + 2, pad + left_w, g_app.rc_left.bottom + 2 + status_h };
    if (g_app.power_timer.is_active()) {
        g_app.rc_smx_timer_badge = { pad, g_app.rc_status.bottom + 2, pad + left_w, g_app.rc_status.bottom + 2 + timer_h };
        g_app.rc_search_box = { pad, g_app.rc_smx_timer_badge.bottom + 2, pad + left_w, g_app.menu_h - pad };
    } else {
        g_app.rc_smx_timer_badge = {};
        g_app.rc_search_box = { pad, g_app.menu_h - pad - search_h, pad + left_w, g_app.menu_h - pad };
    }
    g_app.rc_smx_expand_btn = { g_app.menu_w - 32, 6, g_app.menu_w - 8, 30 };

    if (two_col) {
        int rx = pad + left_w + 10;
        int rw = g_app.menu_w - rx - pad;
        g_app.rc_right = { rx, pad, rx + rw, g_app.menu_h - pad - 34 };
        g_app.rc_shutdown_main = { rx, g_app.menu_h - pad - 28, rx + rw - 24, g_app.menu_h - pad };
        g_app.rc_shutdown_arrow = { rx + rw - 24, g_app.menu_h - pad - 28, rx + rw, g_app.menu_h - pad };
    } else {
        g_app.rc_right = { 0, 0, 0, 0 };
        g_app.rc_shutdown_main = { 0, 0, 0, 0 };
        g_app.rc_shutdown_arrow = { 0, 0, 0, 0 };
    }
}

std::vector<std::pair<std::string, std::string>> collect_featured_apps(size_t max_count) {
    std::vector<std::pair<std::string, std::string>> items;
    for (const auto& p : g_app.settings.pinned_items) {
        if (items.size() >= max_count) break;
        size_t sl = p.find_last_of("\\/");
        items.push_back({ (sl == std::string::npos) ? p : p.substr(sl + 1), p });
    }
    auto collect_from = [&](const openshell::MenuEntry& folder, auto& self) -> void {
        for (const auto& ch : folder.children) {
            if (items.size() >= max_count) return;
            if (ch.kind == openshell::MenuItemKind::Program) {
                items.push_back({ ch.label, ch.target_path });
            } else if (ch.kind == openshell::MenuItemKind::Folder) {
                self(ch, self);
            }
        }
    };
    collect_from(g_app.programs_root, collect_from);

    const std::pair<const char*, const char*> defaults[] = {
        {"Desktop", "shell:Desktop"},      {"File Explorer", "explorer.exe"},
        {"Command Prompt", "cmd.exe"},     {"PowerShell", "powershell.exe"},
        {"Notepad", "notepad.exe"},        {"Task Manager", "taskmgr.exe"},
        {"Calculator", "calc.exe"},        {"Control Panel", "control.exe"},
        {"Registry Editor", "regedit.exe"},{"Device Manager", "devmgmt.msc"},
        {"Services", "services.msc"},      {"UltraShell Settings", "openshell:settings"}
    };
    for (const auto& d : defaults) {
        if (items.size() >= max_count) break;
        bool exists = false;
        for (const auto& it : items) if (it.first == d.first) { exists = true; break; }
        if (!exists) items.push_back({ d.first, d.second });
    }
    return items;
}

void rebuild_grid_tiles() {
    g_app.grid_tiles.clear();
    g_app.rec_tiles.clear();

    if (g_app.settings.menu_style == openshell::MenuStyle::Win8Metro) {
        /* Authentic Windows 8 Metro vibrant flat tile colors */
        static const uint32_t kMetroPalette[] = {
            0x0078D7U, 0x008A00U, 0xD24726U, 0x5133ABU,
            0x008299U, 0xAC193DU, 0x2672ECU, 0x094AB2U,
            0x00A300U, 0x8C0095U, 0xDC572EU, 0x2E8DEFU
        };
        auto items = collect_featured_apps(12);
        const int cols = 4;
        const int gap = 8;
        const int area_w = g_app.rc_left.right - g_app.rc_left.left;
        const int tile_w = (area_w - gap * (cols - 1)) / cols;
        const int tile_h = 114;
        for (size_t i = 0; i < items.size() && i < 12; ++i) {
            int r = static_cast<int>(i) / cols;
            int c = static_cast<int>(i) % cols;
            GridTile t;
            t.label = items[i].first;
            t.target = items[i].second;
            t.accent_rgb = kMetroPalette[i % 12];
            t.rc = {
                g_app.rc_left.left + c * (tile_w + gap),
                g_app.rc_left.top + r * (tile_h + gap),
                g_app.rc_left.left + c * (tile_w + gap) + tile_w,
                g_app.rc_left.top + r * (tile_h + gap) + tile_h
            };
            g_app.grid_tiles.push_back(std::move(t));
        }
        return;
    }

    if (g_app.settings.menu_style == openshell::MenuStyle::Win11) {
        auto items = collect_featured_apps(18);
        const int cols = 6;
        const int grid_top = g_app.rc_left.top + 32;
        const int cell_w = (g_app.rc_left.right - g_app.rc_left.left) / cols;
        const int cell_h = 84;
        for (size_t i = 0; i < items.size() && i < 18; ++i) {
            int r = static_cast<int>(i) / cols;
            int c = static_cast<int>(i) % cols;
            GridTile t;
            t.label = items[i].first;
            t.target = items[i].second;
            t.rc = {
                g_app.rc_left.left + c * cell_w + 3,
                grid_top + r * cell_h + 2,
                g_app.rc_left.left + (c + 1) * cell_w - 3,
                grid_top + (r + 1) * cell_h - 2
            };
            g_app.grid_tiles.push_back(std::move(t));
        }

        const int rec_top = grid_top + 3 * cell_h + 30;
        const int rec_w = (g_app.rc_left.right - g_app.rc_left.left) / 2;
        const int rec_h = 42;
        struct RecDef { const char* lbl; const char* sub; const char* target; bool dir; };
        const RecDef recs[] = {
            {"Documents",           "Personal folder",      "shell:Personal",         true},
            {"Downloads",           "Recent downloads",     "shell:Downloads",        true},
            {"This PC",             "Local NTFS volumes",   "shell:MyComputerFolder", true},
            {"Control Panel",       "Classic system tools", "control.exe",            false},
            {"Run Command...",      "Launch path or app",   "openshell:run",          false},
            {"UltraShell Settings", "Style, BG, RSS & VD",  "openshell:settings",     false}
        };
        for (int i = 0; i < 6; ++i) {
            int r = i / 2;
            int c = i % 2;
            GridTile t;
            t.label = recs[i].lbl;
            t.subtitle = recs[i].sub;
            t.target = recs[i].target;
            t.is_dir = recs[i].dir;
            t.rc = {
                g_app.rc_left.left + c * rec_w + 4,
                rec_top + r * rec_h + 2,
                g_app.rc_left.left + (c + 1) * rec_w - 4,
                rec_top + (r + 1) * rec_h - 2
            };
            g_app.rec_tiles.push_back(std::move(t));
        }
    }
}

void append_tree_rows(openshell::MenuEntry& folder, int indent) {
    for (auto& ch : folder.children) {
        LeftRow row;
        row.indent = indent;
        row.label = ch.label;
        row.target = ch.target_path;
        if (ch.kind == openshell::MenuItemKind::Folder) {
            row.kind = LeftRow::Kind::Folder;
            row.is_dir = true;
            row.folder_ref = &ch;
            if (g_app.settings.start_menu_x_one_click_launch) {
                std::vector<std::string> cands;
                for (const auto& sub : ch.children) {
                    if (sub.kind == openshell::MenuItemKind::Program) cands.push_back(sub.target_path);
                }
                std::string primary = g_app.one_click_store.get_primary_target(ch.label, cands);
                if (!primary.empty()) {
                    row.target = primary;
                    size_t sl = primary.find_last_of("\\/");
                    std::string pname = (sl == std::string::npos) ? primary : primary.substr(sl + 1);
                    row.subtitle = "[1-Click: " + pname + "]";
                }
            }
            g_app.left_rows.push_back(row);
            if (ch.expanded) append_tree_rows(ch, indent + 1);
        } else {
            row.kind = LeftRow::Kind::Program;
            g_app.left_rows.push_back(row);
        }
    }
}

void rebuild_smx_virtual_group_rows() {
    struct SmxProgItem {
        std::string label;
        std::string target;
        std::string subtitle;
        bool is_folder = false;
        openshell::MenuEntry* folder_ref = nullptr;
        openshell::VirtualGroup group = openshell::VirtualGroup::Other;
    };

    std::vector<SmxProgItem> buckets[static_cast<size_t>(openshell::VirtualGroup::Count)];

    for (auto& ch : g_app.programs_root.children) {
        if (ch.kind == openshell::MenuItemKind::Program) {
            SmxProgItem it;
            it.label = ch.label;
            it.target = ch.target_path;
            it.is_folder = false;
            it.group = openshell::classify_program(ch.label, ch.target_path);
            buckets[static_cast<size_t>(it.group)].push_back(std::move(it));
        } else if (ch.kind == openshell::MenuItemKind::Folder) {
            SmxProgItem it;
            it.label = ch.label;
            it.is_folder = true;
            it.folder_ref = &ch;
            std::vector<std::string> cands;
            for (const auto& sub : ch.children) {
                if (sub.kind == openshell::MenuItemKind::Program) {
                    cands.push_back(sub.target_path);
                }
            }
            std::string primary = g_app.one_click_store.get_primary_target(ch.label, cands);
            it.target = primary;
            if (!primary.empty()) {
                size_t sl = primary.find_last_of("\\/");
                std::string pname = (sl == std::string::npos) ? primary : primary.substr(sl + 1);
                it.subtitle = "[1-Click: " + pname + "]";
            }
            it.group = openshell::classify_program(ch.label, primary);
            if (it.group == openshell::VirtualGroup::Other && !cands.empty()) {
                it.group = openshell::classify_program(cands[0], cands[0]);
            }
            buckets[static_cast<size_t>(it.group)].push_back(std::move(it));
        }
    }

    openshell::VirtualGroup active_tab = g_app.virtual_groups.active_tab();

    if (active_tab != openshell::VirtualGroup::All) {
        size_t b_idx = static_cast<size_t>(active_tab);
        if (b_idx < static_cast<size_t>(openshell::VirtualGroup::Count)) {
            for (const auto& it : buckets[b_idx]) {
                LeftRow lr;
                lr.label = it.label;
                lr.target = it.target;
                lr.subtitle = it.subtitle;
                lr.indent = 0;
                lr.vgroup = it.group;
                if (it.is_folder) {
                    lr.kind = LeftRow::Kind::Folder;
                    lr.is_dir = true;
                    lr.folder_ref = it.folder_ref;
                    g_app.left_rows.push_back(lr);
                    if (it.folder_ref && it.folder_ref->expanded) {
                        append_tree_rows(*it.folder_ref, 1);
                    }
                } else {
                    lr.kind = LeftRow::Kind::Program;
                    g_app.left_rows.push_back(std::move(lr));
                }
            }
        }
    } else {
        for (size_t g = 1; g < static_cast<size_t>(openshell::VirtualGroup::Count); ++g) {
            if (buckets[g].empty()) continue;
            openshell::VirtualGroup vg = static_cast<openshell::VirtualGroup>(g);
            bool folded = g_app.virtual_groups.is_group_folded(vg);
            LeftRow hdr;
            hdr.kind = LeftRow::Kind::CategoryHeader;
            hdr.vgroup = vg;
            hdr.is_vg_header = true;
            hdr.is_folded = folded;
            std::string prefix = folded ? "> " : "v ";
            hdr.label = prefix + std::string(openshell::virtual_group_display_name(vg)) + " (" + std::to_string(buckets[g].size()) + ")";
            g_app.left_rows.push_back(std::move(hdr));

            if (!folded) {
                for (const auto& it : buckets[g]) {
                    LeftRow lr;
                    lr.label = it.label;
                    lr.target = it.target;
                    lr.subtitle = it.subtitle;
                    lr.indent = 1;
                    lr.vgroup = it.group;
                    if (it.is_folder) {
                        lr.kind = LeftRow::Kind::Folder;
                        lr.is_dir = true;
                        lr.folder_ref = it.folder_ref;
                        g_app.left_rows.push_back(lr);
                        if (it.folder_ref && it.folder_ref->expanded) {
                            append_tree_rows(*it.folder_ref, 2);
                        }
                    } else {
                        lr.kind = LeftRow::Kind::Program;
                        g_app.left_rows.push_back(std::move(lr));
                    }
                }
            }
        }
    }
}

void rebuild_left_rows() {
    g_app.left_rows.clear();
    g_app.scroll_offset = 0;

    if (!g_app.search_query.empty()) {
        openshell::SearchCategory last_cat = static_cast<openshell::SearchCategory>(0);
        for (const auto& h : g_app.search_hits) {
            if (h.category != last_cat) {
                last_cat = h.category;
                LeftRow hdr;
                hdr.kind = LeftRow::Kind::CategoryHeader;
                switch (h.category) {
                    case openshell::SearchCategory::Program:      hdr.label = "Programs"; break;
                    case openshell::SearchCategory::ControlPanel: hdr.label = "Control Panel & Tools"; break;
                    case openshell::SearchCategory::Folder:       hdr.label = "Folders (Local MFT)"; break;
                    default:                                      hdr.label = "Files (Local MFT)"; break;
                }
                g_app.left_rows.push_back(std::move(hdr));
            }
            LeftRow r;
            r.kind = LeftRow::Kind::SearchResult;
            r.label = h.name;
            r.target = h.full_path;
            r.file_size = h.file_size;
            r.is_dir = h.is_directory;
            r.subtitle = h.full_path + "  [" + format_size_short(h.file_size, h.is_directory) + "]";
            g_app.left_rows.push_back(std::move(r));
        }
        g_app.selected_left = g_app.left_rows.size() > 1 ? 1 : -1;
        return;
    }

    if (g_app.showing_all_programs) {
        LeftRow back;
        back.kind = LeftRow::Kind::BackToggle;
        back.label = "< Back";
        g_app.left_rows.push_back(std::move(back));
        if (g_app.settings.start_menu_x_virtual_groups) {
            rebuild_smx_virtual_group_rows();
        } else {
            append_tree_rows(g_app.programs_root, 0);
        }
        g_app.selected_left = g_app.left_rows.empty() ? -1 : 0;
        return;
    }

    if (g_app.settings.menu_style == openshell::MenuStyle::Win11 ||
        g_app.settings.menu_style == openshell::MenuStyle::Win8Metro) {
        rebuild_grid_tiles();
        g_app.selected_left = -1;
        return;
    }

    for (const auto& p : g_app.settings.pinned_items) {
        LeftRow r;
        r.kind = LeftRow::Kind::Program;
        size_t sl = p.find_last_of("\\/");
        r.label = (sl == std::string::npos) ? p : p.substr(sl + 1);
        r.target = p;
        g_app.left_rows.push_back(std::move(r));
    }

    int added = 0;
    const int limit = static_cast<int>(g_app.settings.max_recent_programs > 0 ? g_app.settings.max_recent_programs : 10);
    for (auto& ch : g_app.programs_root.children) {
        if (ch.kind == openshell::MenuItemKind::Program && added < limit) {
            /* Open-Shell #2513: exclude blacklisted frequently used items */
            if (g_app.ranks.is_blacklisted(ch.target_path) || (!ch.label.empty() && g_app.ranks.is_blacklisted(ch.label))) continue;
            LeftRow r;
            r.kind = LeftRow::Kind::Program;
            r.label = ch.label;
            r.target = ch.target_path;
            g_app.left_rows.push_back(std::move(r));
            added++;
        }
    }
    if (added < limit) {
        for (auto& ch : g_app.programs_root.children) {
            if (ch.kind == openshell::MenuItemKind::Folder) {
                for (auto& sub : ch.children) {
                    if (sub.kind == openshell::MenuItemKind::Program && added < limit) {
                        /* Open-Shell #2513: exclude blacklisted frequently used items */
                        if (g_app.ranks.is_blacklisted(sub.target_path) || (!sub.label.empty() && g_app.ranks.is_blacklisted(sub.label))) continue;
                        LeftRow r;
                        r.kind = LeftRow::Kind::Program;
                        r.label = sub.label;
                        r.target = sub.target_path;
                        g_app.left_rows.push_back(std::move(r));
                        added++;
                    }
                }
            }
            if (added >= limit) break;
        }
    }

    LeftRow allp;
    allp.kind = LeftRow::Kind::AllProgramsToggle;
    allp.label = "All Programs  >";
    g_app.left_rows.push_back(std::move(allp));
    g_app.selected_left = g_app.left_rows.empty() ? -1 : 0;
}

DWORD WINAPI local_indexer_thread(LPVOID) {
    InterlockedExchange(&g_app.indexing_active, 1);

    if (g_app.settings.search_mode == openshell::SearchMode::Auto ||
        g_app.settings.search_mode == openshell::SearchMode::ServicePipe) {
        openshell::IpcStatsResponse sr;
        if (openshell::ipc_win32_client_stats(sr, 400)) {
            g_app.service_available = true;
            g_app.cached_svc_files = sr.stats.alive_files;
            g_app.cached_svc_dirs  = sr.stats.alive_dirs;
            g_app.active_search_backend = "MFT Service (Named Pipe)";
            InterlockedExchange(&g_app.indexing_active, 0);
            if (g_app.hwnd_host) PostMessageW(g_app.hwnd_host, WM_APP_INDEX_DONE, 0, 0);
            return 0;
        }
    }
    g_app.service_available = false;

    g_app.local_index.clear();
    size_t indexed_vols = 0;
    if (g_app.settings.search_mode != openshell::SearchMode::FilesystemWalk &&
        g_app.settings.search_mode != openshell::SearchMode::ServicePipe) {
        bool prefer_raw = (g_app.settings.search_mode != openshell::SearchMode::UsnEnumOnly);
        indexed_vols = g_app.local_index.index_all_win32_ntfs_drives(prefer_raw);
    }

    if (indexed_vols > 0) {
        g_app.active_search_backend = (g_app.settings.search_mode == openshell::SearchMode::UsnEnumOnly)
            ? "Local NTFS USN" : "Local NTFS $MFT";
    } else {
        g_app.active_search_backend = "Local Filesystem (install MFT Service for full NTFS)";
        const int csidls[] = {
            CSIDL_COMMON_PROGRAMS, CSIDL_PROGRAMS,
            CSIDL_DESKTOPDIRECTORY, CSIDL_PERSONAL,
            CSIDL_PROGRAM_FILES
        };
        for (int id : csidls) {
            wchar_t wp[MAX_PATH] = {};
            if (SUCCEEDED(SHGetFolderPathW(nullptr, id, nullptr, 0, wp))) {
                std::string p = wide_to_utf8(wp);
                char drv = (!p.empty() && p.size() >= 2 && p[1] == ':') ? p[0] : 'C';
                g_app.local_index.load_from_directory_walk(drv, p, 35000);
            }
        }
    }

    InterlockedExchange(&g_app.indexing_active, 0);
    if (g_app.hwnd_host) PostMessageW(g_app.hwnd_host, WM_APP_INDEX_DONE, 0, 0);
    return 0;
}

void trigger_background_index() {
    if (InterlockedCompareExchange(&g_app.indexing_active, 0, 0) != 0) return;
    HANDLE h = CreateThread(nullptr, 0, local_indexer_thread, nullptr, 0, nullptr);
    if (h) CloseHandle(h);
}

void run_live_search(const std::string& q) {
    g_app.search_query = q;
    g_app.search_hits.clear();

    if (q.empty()) {
        auto st = g_app.local_index.stats();
        if (g_app.service_available) {
            char buf[128];
            std::snprintf(buf, sizeof(buf), "Instant MFT ready (%llu entries via UltraShellMftSvc)",
                static_cast<unsigned long long>(g_app.cached_svc_files + g_app.cached_svc_dirs));
            g_app.search_status_line = buf;
        } else if (InterlockedCompareExchange(&g_app.indexing_active, 0, 0)) {
            g_app.search_status_line = "Indexing local NTFS $MFT...";
        } else {
            char buf[128];
            std::snprintf(buf, sizeof(buf), "%llu indexed (%s)",
                static_cast<unsigned long long>(st.alive_files + st.alive_dirs),
                g_app.active_search_backend.c_str());
            g_app.search_status_line = buf;
        }
        rebuild_left_rows();
        if (g_app.hwnd_menu) InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
        return;
    }

    auto builtins = openshell::search_builtin_tools(q);
    uint64_t elapsed_us = 0;
    uint64_t total_matches = 0;
    std::string backend = g_app.active_search_backend;

    bool used_service = false;
    if (g_app.settings.search_mode == openshell::SearchMode::Auto ||
        g_app.settings.search_mode == openshell::SearchMode::ServicePipe) {
        openshell::IpcSearchRequest req;
        req.query = q;
        req.max_results = g_app.settings.max_search_results;
        req.flags = (g_app.settings.search_match_path ? 1U : 0U) |
                    (g_app.settings.search_include_hidden_system ? 2U : 0U) |
                    (g_app.settings.search_boost_programs ? 4U : 0U);
        openshell::IpcSearchResponse resp;
        if (openshell::ipc_win32_client_search(req, resp, 600) && resp.status == openshell::IpcStatus::Ok) {
            g_app.service_available = true;
            g_app.cached_svc_files = resp.indexed_files;
            g_app.cached_svc_dirs  = resp.indexed_dirs;
            g_app.search_hits = std::move(resp.hits);
            elapsed_us = resp.elapsed_us;
            total_matches = resp.total_matches;
            backend = "MFT Service";
            used_service = true;
        }
    }

    if (!used_service) {
        openshell::SearchOptions opts;
        opts.max_results = g_app.settings.max_search_results;
        opts.match_path_always = g_app.settings.search_match_path;
        opts.include_hidden_system = g_app.settings.search_include_hidden_system;
        opts.boost_programs = g_app.settings.search_boost_programs;
        if (!g_app.settings.included_folders.empty()) {
            size_t p = 0;
            const std::string& inc = g_app.settings.included_folders;
            while (p < inc.size()) {
                size_t semi = inc.find(';', p);
                std::string tok = (semi == std::string::npos) ? inc.substr(p) : inc.substr(p, semi - p);
                while (!tok.empty() && (tok.front() == ' ' || tok.front() == '\t')) tok.erase(tok.begin());
                while (!tok.empty() && (tok.back() == ' ' || tok.back() == '\t')) tok.pop_back();
                if (!tok.empty()) opts.included_folders.push_back(std::move(tok));
                if (semi == std::string::npos) break;
                p = semi + 1;
            }
        }

        auto res = openshell::execute_mft_search(g_app.local_index, q, opts, &g_app.ranks);
        g_app.search_hits = std::move(res.hits);
        elapsed_us = res.elapsed_us;
        total_matches = res.total_matches;
    }

    for (auto& b : builtins) g_app.search_hits.push_back(std::move(b));
    std::sort(g_app.search_hits.begin(), g_app.search_hits.end(),
        [](const openshell::SearchHit& a, const openshell::SearchHit& b) {
            if (a.category != b.category) return static_cast<uint8_t>(a.category) < static_cast<uint8_t>(b.category);
            return a.score > b.score;
        });

    char sbuf[160];
    std::snprintf(sbuf, sizeof(sbuf), "%llu matches in %.2f ms  [%s]",
        static_cast<unsigned long long>(total_matches + builtins.size()),
        static_cast<double>(elapsed_us) / 1000.0,
        backend.c_str());
    g_app.search_status_line = sbuf;

    rebuild_left_rows();
    if (g_app.hwnd_menu) InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
}

void execute_power_action(const std::string& verb) {
    if (verb == "power:dialog") {
        openshell::power_win32_show_dialog(false, false);
        return;
    }
    if (verb == "power:timer_cancel") {
        g_app.power_timer.cancel_timer();
        compute_layout();
        if (g_app.hwnd_menu) InvalidateRect(g_app.hwnd_menu, nullptr, TRUE);
        return;
    }
    if (verb == "power:timer_shutdown_15m") {
        g_app.power_timer.start_timer("power:shutdown", 15 * 60, "Shutdown");
        compute_layout();
        if (g_app.hwnd_menu) InvalidateRect(g_app.hwnd_menu, nullptr, TRUE);
        return;
    }
    if (verb == "power:timer_shutdown_30m") {
        g_app.power_timer.start_timer("power:shutdown", 30 * 60, "Shutdown");
        compute_layout();
        if (g_app.hwnd_menu) InvalidateRect(g_app.hwnd_menu, nullptr, TRUE);
        return;
    }
    if (verb == "power:timer_shutdown_1h") {
        g_app.power_timer.start_timer("power:shutdown", 60 * 60, "Shutdown");
        compute_layout();
        if (g_app.hwnd_menu) InvalidateRect(g_app.hwnd_menu, nullptr, TRUE);
        return;
    }
    if (verb == "power:timer_shutdown_2h") {
        g_app.power_timer.start_timer("power:shutdown", 120 * 60, "Shutdown");
        compute_layout();
        if (g_app.hwnd_menu) InvalidateRect(g_app.hwnd_menu, nullptr, TRUE);
        return;
    }
    if (verb == "power:timer_sleep_30m") {
        g_app.power_timer.start_timer("power:sleep", 30 * 60, "Sleep");
        compute_layout();
        if (g_app.hwnd_menu) InvalidateRect(g_app.hwnd_menu, nullptr, TRUE);
        return;
    }
    if (verb == "power:timer_sleep_1h") {
        g_app.power_timer.start_timer("power:sleep", 60 * 60, "Sleep");
        compute_layout();
        if (g_app.hwnd_menu) InvalidateRect(g_app.hwnd_menu, nullptr, TRUE);
        return;
    }
    openshell::execute_power_verb_win32(verb);
}

void launch_target(const std::string& target, bool run_as_admin, bool open_parent) {
    if (target.empty()) return;
    if (g_app.hwnd_menu) ShowWindow(g_app.hwnd_menu, SW_HIDE);

    if (target == "openshell:settings") { open_settings_window(); return; }
    if (target == "openshell:run") {
        ShellExecuteW(nullptr, L"open", L"explorer.exe", L"shell:::{2559a1f3-21d7-11d4-bdaf-00c04f60b9f0}", nullptr, SW_SHOWNORMAL);
        return;
    }
    if (target.rfind("power:", 0) == 0) { execute_power_action(target); return; }

    g_app.ranks.record_launch(target);
    g_app.ranks.save_ini(g_app.ranks_path);

    if (open_parent) {
        std::wstring arg = L"/select,\"" + utf8_to_wide(target) + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
        return;
    }

    std::wstring wtarget = utf8_to_wide(target);
    std::wstring wargs;
    if (target.rfind("control.exe ", 0) == 0) {
        wtarget = L"control.exe";
        wargs = utf8_to_wide(target.substr(12));
    }
    ShellExecuteW(nullptr, run_as_admin ? L"runas" : L"open",
        wtarget.c_str(), wargs.empty() ? nullptr : wargs.c_str(), nullptr, SW_SHOWNORMAL);
}

void copy_text_to_clipboard(const std::string& text) {
    std::wstring w = utf8_to_wide(text);
    if (!OpenClipboard(g_app.hwnd_host)) return;
    EmptyClipboard();
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
    if (hg) {
        void* p = GlobalLock(hg);
        if (p) {
            std::memcpy(p, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(hg);
            SetClipboardData(CF_UNICODETEXT, hg);
        } else GlobalFree(hg);
    }
    CloseClipboard();
}

void position_and_show_menu(const char* initial_search) {
    if (!g_app.hwnd_menu) return;
    compute_layout();

    HWND tb = OpenShellHook_FindPrimaryTaskbar();
    RECT rc_tb{};
    if (tb && GetWindowRect(tb, &rc_tb)) {
        HMONITOR mon = MonitorFromWindow(tb, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(mon, &mi);

        int x = mi.rcWork.left;
        int y = mi.rcWork.bottom - g_app.menu_h;
        int tb_h = rc_tb.bottom - rc_tb.top;
        int tb_w = rc_tb.right - rc_tb.left;

        if (g_app.settings.menu_style == openshell::MenuStyle::Win8Metro) {
            x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - g_app.menu_w) / 2;
            y = mi.rcWork.top  + ((mi.rcWork.bottom - mi.rcWork.top) - g_app.menu_h) / 2;
        } else if (tb_w > tb_h) {
            bool is11 = (g_app.settings.menu_style == openshell::MenuStyle::Win11);
            y = (rc_tb.top <= mi.rcMonitor.top + 8) ? (rc_tb.bottom + (is11 ? 10 : 0))
                                                    : (rc_tb.top - g_app.menu_h - (is11 ? 10 : 0));
            if (is11 && g_app.settings.win11_center_menu) {
                x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - g_app.menu_w) / 2;
            } else {
                HWND sb = OpenShellHook_FindStartButton(tb);
                RECT rc_sb{};
                if (sb && GetWindowRect(sb, &rc_sb)) x = rc_sb.left;
            }
        } else {
            y = mi.rcWork.top;
            x = (rc_tb.left <= mi.rcMonitor.left + 8) ? rc_tb.right : (rc_tb.left - g_app.menu_w);
        }

        if (x + g_app.menu_w > mi.rcMonitor.right) x = mi.rcMonitor.right - g_app.menu_w;
        if (x < mi.rcMonitor.left) x = mi.rcMonitor.left;
        if (y + g_app.menu_h > mi.rcMonitor.bottom) y = mi.rcMonitor.bottom - g_app.menu_h;
        if (y < mi.rcMonitor.top) y = mi.rcMonitor.top;

        SetWindowPos(g_app.hwnd_menu, HWND_TOPMOST, x, y, g_app.menu_w, g_app.menu_h, SWP_SHOWWINDOW);
    } else {
        SetWindowPos(g_app.hwnd_menu, HWND_TOPMOST, 16, 70, g_app.menu_w, g_app.menu_h, SWP_SHOWWINDOW);
    }

    if (g_app.hwnd_search) {
        int pad_in = (g_app.settings.menu_style == openshell::MenuStyle::Win11 ||
                      g_app.settings.menu_style == openshell::MenuStyle::Win8Metro) ? 8 : 4;
        MoveWindow(g_app.hwnd_search,
            g_app.rc_search_box.left + pad_in,
            g_app.rc_search_box.top + 5,
            (g_app.rc_search_box.right - g_app.rc_search_box.left) - pad_in * 2,
            (g_app.rc_search_box.bottom - g_app.rc_search_box.top) - 9,
            TRUE);
        ShowWindow(g_app.hwnd_search, g_app.settings.search_enabled ? SW_SHOW : SW_HIDE);
        std::wstring init_w = initial_search ? utf8_to_wide(initial_search) : L"";
        SetWindowTextW(g_app.hwnd_search, init_w.c_str());
    }

    g_app.showing_all_programs = false;
    run_live_search(initial_search ? std::string(initial_search) : std::string());

    SetForegroundWindow(g_app.hwnd_menu);
    if (g_app.hwnd_search && g_app.settings.search_enabled) SetFocus(g_app.hwnd_search);
    InvalidateRect(g_app.hwnd_menu, nullptr, TRUE);
}

void toggle_menu() {
    if (!g_app.hwnd_menu) return;
    if (IsWindowVisible(g_app.hwnd_menu)) ShowWindow(g_app.hwnd_menu, SW_HIDE);
    else position_and_show_menu();
}

void activate_left_row(int idx, bool run_as_admin = false, bool open_parent = false) {
    if (idx < 0 || idx >= static_cast<int>(g_app.left_rows.size())) return;
    LeftRow row = g_app.left_rows[static_cast<size_t>(idx)];
    if (row.kind == LeftRow::Kind::CategoryHeader) {
        if (row.is_vg_header) {
            g_app.virtual_groups.toggle_group_folded(row.vgroup);
            g_app.virtual_groups.save_ini(g_app.smx_ini_path);
            rebuild_left_rows();
            InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
        }
        return;
    }

    if (row.kind == LeftRow::Kind::AllProgramsToggle) {
        g_app.showing_all_programs = true;
        rebuild_left_rows();
        InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
        return;
    }
    if (row.kind == LeftRow::Kind::BackToggle) {
        g_app.showing_all_programs = false;
        rebuild_left_rows();
        InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
        return;
    }
    if (row.kind == LeftRow::Kind::Folder) {
        if (g_app.settings.start_menu_x_one_click_launch && !row.target.empty() && !open_parent) {
            launch_target(row.target, run_as_admin, false);
            return;
        }
        if (row.folder_ref) {
            row.folder_ref->expanded = !row.folder_ref->expanded;
            rebuild_left_rows();
            InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
            return;
        }
    }
    launch_target(row.target, run_as_admin, open_parent);
}

bool activate_accelerator_item(wchar_t key_char) {
    if (!key_char) return false;
    char target = static_cast<char>(towlower(key_char));
    if (!target) return false;

    /* 1. Pass 1: Explicit '&<target>' accelerator mnemonic in left rows */
    for (size_t i = 0; i < g_app.left_rows.size(); ++i) {
        const auto& r = g_app.left_rows[i];
        if (r.kind == LeftRow::Kind::CategoryHeader) continue;
        if (openshell::extract_menu_accelerator(r.label) == target) {
            activate_left_row(static_cast<int>(i));
            return true;
        }
    }

    /* 2. Pass 1: Explicit '&<target>' accelerator mnemonic in right places */
    for (size_t i = 0; i < g_app.right_places.size(); ++i) {
        const auto& p = g_app.right_places[i];
        if (p.kind == openshell::MenuItemKind::Separator) continue;
        if (openshell::extract_menu_accelerator(p.label) == target) {
            launch_target(p.target_path);
            return true;
        }
    }

    /* 3. Pass 2: Fallback to first alphanumeric character of label in left rows */
    for (size_t i = 0; i < g_app.left_rows.size(); ++i) {
        const auto& r = g_app.left_rows[i];
        if (r.kind == LeftRow::Kind::CategoryHeader || r.label.empty()) continue;
        for (char ch : r.label) {
            if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) {
                char first = (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch + ('a' - 'A')) : ch;
                if (first == target) {
                    activate_left_row(static_cast<int>(i));
                    return true;
                }
                break;
            }
        }
    }

    /* 4. Pass 2: Fallback to first alphanumeric character of label in right places */
    for (size_t i = 0; i < g_app.right_places.size(); ++i) {
        const auto& p = g_app.right_places[i];
        if (p.kind == openshell::MenuItemKind::Separator || p.label.empty()) continue;
        for (char ch : p.label) {
            if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) {
                char first = (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch + ('a' - 'A')) : ch;
                if (first == target) {
                    launch_target(p.target_path);
                    return true;
                }
                break;
            }
        }
    }

    return false;
}

LRESULT CALLBACK search_edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SYSCHAR) {
        /* Open-Shell #2605: Menu accelerator mnemonic dispatch while search box is focused */
        if (activate_accelerator_item(static_cast<wchar_t>(wp))) {
            return 0;
        }
    }
    if (msg == WM_SYSKEYDOWN && (wp == 'M' || wp == 'm')) {
        /* Open-Shell #2605: Handle Alt+M directly if received in search edit */
        if (activate_accelerator_item(L'm')) {
            return 0;
        }
    }
    if (msg == WM_KEYDOWN) {
        if (wp == VK_ESCAPE) {
            if (!g_app.search_query.empty()) {
                SetWindowTextW(hwnd, L"");
                run_live_search("");
            } else ShowWindow(g_app.hwnd_menu, SW_HIDE);
            return 0;
        }
        if (wp == VK_DOWN || wp == VK_UP) {
            int dir = (wp == VK_DOWN) ? 1 : -1;
            int n = static_cast<int>(g_app.left_rows.size());
            if (n > 0) {
                int cur = g_app.selected_left;
                for (int step = 0; step < n; ++step) {
                    cur = (cur + dir + n) % n;
                    if (g_app.left_rows[static_cast<size_t>(cur)].kind != LeftRow::Kind::CategoryHeader) {
                        g_app.selected_left = cur;
                        break;
                    }
                }
                InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
            }
            return 0;
        }
        if (wp == VK_RETURN) {
            bool admin = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            bool parent = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (g_app.selected_left >= 0 && g_app.selected_left < static_cast<int>(g_app.left_rows.size())) {
                activate_left_row(g_app.selected_left, admin, parent);
            } else if (!g_app.search_query.empty()) {
                launch_target(g_app.search_query, admin, false);
            }
            return 0;
        }
    }
    return CallWindowProcW(g_app.orig_search_proc, hwnd, msg, wp, lp);
}

void draw_file_icon(HDC hdc, const std::string& path, bool is_dir, int x, int y, int sz) {
    SHFILEINFOW sfi{};
    std::wstring wp = utf8_to_wide(path);
    DWORD flags = SHGFI_ICON | (sz >= 28 ? SHGFI_LARGEICON : SHGFI_SMALLICON);
    DWORD attrs = is_dir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    if (path.empty() || path.find(':') == std::string::npos || path.rfind("shell:", 0) == 0 || path.rfind("openshell:", 0) == 0) {
        flags |= SHGFI_USEFILEATTRIBUTES;
    }
    if (SHGetFileInfoW(wp.c_str(), attrs, &sfi, sizeof(sfi), flags) && sfi.hIcon) {
        DrawIconEx(hdc, x, y, sfi.hIcon, sz, sz, 0, nullptr, DI_NORMAL);
        DestroyIcon(sfi.hIcon);
    }
}

void draw_left_list(HDC mem) {
    const auto& sk = g_app.skin;
    const bool is_xp = (g_app.settings.menu_style == openshell::MenuStyle::WinXP);
    const bool is_metro = (g_app.settings.menu_style == openshell::MenuStyle::Win8Metro);

    HBRUSH br_left = CreateSolidBrush(is_xp ? RGB(255, 255, 255)
        : (is_metro ? RGB(10, 42, 54) : rgb_to_colorref(sk.main_bg)));
    FillRect(mem, &g_app.rc_left, br_left);
    DeleteObject(br_left);

    int top_y = g_app.rc_left.top;
    g_app.smx_tab_rects.clear();

    if (g_app.showing_all_programs && g_app.settings.start_menu_x_virtual_groups) {
        static const openshell::VirtualGroup kTabs[] = {
            openshell::VirtualGroup::All,
            openshell::VirtualGroup::Office,
            openshell::VirtualGroup::Graphics,
            openshell::VirtualGroup::Internet,
            openshell::VirtualGroup::Media,
            openshell::VirtualGroup::System,
            openshell::VirtualGroup::Development,
            openshell::VirtualGroup::Utilities,
            openshell::VirtualGroup::Games
        };
        static const wchar_t* kTabLabels[] = {
            L"All", L"Office", L"Gfx", L"Net", L"Media", L"Sys", L"Dev", L"Util", L"Games"
        };
        const int num_tabs = 9;
        int total_w = g_app.rc_left.right - g_app.rc_left.left - 4;
        int tab_w = total_w / num_tabs;

        SelectObject(mem, g_app.font_small);
        for (int t = 0; t < num_tabs; ++t) {
            RECT trc = {
                g_app.rc_left.left + 2 + t * tab_w,
                g_app.rc_left.top + 2,
                (t == num_tabs - 1) ? (g_app.rc_left.right - 2) : (g_app.rc_left.left + 2 + (t + 1) * tab_w - 2),
                g_app.rc_left.top + 24
            };
            AppState::SmxTabRect strec;
            strec.group = kTabs[t];
            strec.rc = trc;
            g_app.smx_tab_rects.push_back(strec);

            bool is_active = (g_app.virtual_groups.active_tab() == kTabs[t]);
            COLORREF tab_bg = is_active ? RGB(0, 120, 215) : (is_xp ? RGB(235, 238, 245) : RGB(36, 46, 62));
            COLORREF tab_fg = is_active ? RGB(255, 255, 255) : (is_xp ? RGB(30, 30, 30) : RGB(200, 215, 235));

            HBRUSH tb_br = CreateSolidBrush(tab_bg);
            FillRect(mem, &trc, tb_br);
            DeleteObject(tb_br);

            HPEN tb_pn = CreatePen(PS_SOLID, 1, is_active ? RGB(90, 180, 255) : RGB(60, 75, 100));
            HGDIOBJ op = SelectObject(mem, tb_pn), ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
            Rectangle(mem, trc.left, trc.top, trc.right, trc.bottom);
            SelectObject(mem, ob); SelectObject(mem, op);
            DeleteObject(tb_pn);

            SetTextColor(mem, tab_fg);
            DrawTextW(mem, kTabLabels[t], -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }

        top_y += 28;
    }

    int row_h = g_app.search_query.empty() ? 28 : 38;
    int visible_rows = (g_app.rc_left.bottom - top_y) / row_h;
    int max_scroll = std::max(0, static_cast<int>(g_app.left_rows.size()) - visible_rows);
    if (g_app.scroll_offset > max_scroll) g_app.scroll_offset = max_scroll;
    if (g_app.scroll_offset < 0) g_app.scroll_offset = 0;

    RECT rc_clip = { g_app.rc_left.left, top_y, g_app.rc_left.right, g_app.rc_left.bottom };
    HRGN clip_left = CreateRectRgnIndirect(&rc_clip);
    SelectClipRgn(mem, clip_left);

    for (int i = g_app.scroll_offset; i < static_cast<int>(g_app.left_rows.size()); ++i) {
        int y = top_y + (i - g_app.scroll_offset) * row_h;
        if (y >= g_app.rc_left.bottom) break;

        const auto& row = g_app.left_rows[static_cast<size_t>(i)];
        RECT r_item = { g_app.rc_left.left + 2, y + 1, g_app.rc_left.right - 2, y + row_h - 1 };

        if (row.kind == LeftRow::Kind::CategoryHeader) {
            SelectObject(mem, g_app.font_bold);
            SetTextColor(mem, is_metro ? RGB(92, 225, 255) : (row.is_vg_header ? RGB(56, 189, 248) : rgb_to_colorref(sk.selection_border)));
            std::wstring w = utf8_to_wide(row.label);
            RECT rt = { r_item.left + 8, r_item.top + (row.is_vg_header ? 4 : 8), r_item.right - 6, r_item.bottom };
            DrawTextW(mem, w.c_str(), -1, &rt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            continue;
        }

        bool is_sel = (i == g_app.selected_left || i == g_app.hover_left);
        if (is_sel) {
            COLORREF sel_bg = is_xp ? RGB(49, 106, 197) : rgb_to_colorref(sk.selection_bg);
            COLORREF sel_bd = is_xp ? RGB(49, 106, 197) : rgb_to_colorref(sk.selection_border);
            HBRUSH bsel = CreateSolidBrush(sel_bg);
            FillRect(mem, &r_item, bsel);
            DeleteObject(bsel);
            HPEN psel = CreatePen(PS_SOLID, 1, sel_bd);
            HGDIOBJ op = SelectObject(mem, psel);
            HGDIOBJ ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
            Rectangle(mem, r_item.left, r_item.top, r_item.right, r_item.bottom);
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(psel);
        }

        int x_off = r_item.left + 8 + row.indent * 14;
        if (row.kind == LeftRow::Kind::AllProgramsToggle && is_xp) {
            HBRUSH grn = CreateSolidBrush(RGB(56, 168, 62));
            HPEN gp = CreatePen(PS_SOLID, 1, RGB(28, 118, 36));
            HGDIOBJ op = SelectObject(mem, gp), ob = SelectObject(mem, grn);
            Ellipse(mem, x_off, r_item.top + 5, x_off + 16, r_item.top + 21);
            SelectObject(mem, ob); SelectObject(mem, op);
            DeleteObject(grn); DeleteObject(gp);
            x_off += 22;
        } else if (row.kind == LeftRow::Kind::Program || row.kind == LeftRow::Kind::Folder || row.kind == LeftRow::Kind::SearchResult) {
            draw_file_icon(mem, row.target, row.is_dir, x_off, r_item.top + (row_h - 16) / 2, 16);
            x_off += 22;
        }

        COLORREF txt_c = is_xp ? (is_sel ? RGB(255, 255, 255) : RGB(20, 20, 20))
                               : (is_metro ? RGB(255, 255, 255) : rgb_to_colorref(is_sel ? sk.main_text_selected : sk.main_text));
        SetTextColor(mem, txt_c);
        SelectObject(mem, (row.kind == LeftRow::Kind::AllProgramsToggle || row.kind == LeftRow::Kind::BackToggle)
            ? g_app.font_bold : g_app.font_main);

        std::wstring wlabel = utf8_to_wide(row.label);
        if (!row.subtitle.empty()) {
            RECT r1 = { x_off, r_item.top + 2, r_item.right - 24, r_item.top + 19 };
            DrawTextW(mem, wlabel.c_str(), -1, &r1, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            SelectObject(mem, g_app.font_small);
            SetTextColor(mem, is_sel ? RGB(215, 232, 250) : (row.kind == LeftRow::Kind::Folder ? RGB(72, 185, 255) : RGB(145, 165, 180)));
            std::wstring wsub = utf8_to_wide(row.subtitle);
            RECT r2 = { x_off, r_item.top + 19, r_item.right - 24, r_item.bottom - 1 };
            DrawTextW(mem, wsub.c_str(), -1, &r2, DT_LEFT | DT_SINGLELINE | DT_PATH_ELLIPSIS | DT_NOPREFIX);
        } else {
            RECT rt = { x_off, r_item.top, r_item.right - 24, r_item.bottom };
            DrawTextW(mem, wlabel.c_str(), -1, &rt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }

        if (row.kind == LeftRow::Kind::Folder) {
            SelectObject(mem, g_app.font_small);
            SetTextColor(mem, is_sel ? RGB(255, 255, 255) : RGB(160, 175, 195));
            RECT r_chev = { r_item.right - 20, r_item.top, r_item.right - 4, r_item.bottom };
            const wchar_t* chev = (row.folder_ref && row.folder_ref->expanded) ? L"v" : L">";
            DrawTextW(mem, chev, -1, &r_chev, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    }

    SelectClipRgn(mem, nullptr);
    DeleteObject(clip_left);
}

/* --- Windows 8 / 8.1 Metro Start Screen Renderer (Vibrant Tiles + Live RSS + Virtual Desktops) --- */

void paint_win8_metro_menu(HDC mem, const RECT& rc) {
    if (g_app.settings.bg_mode == openshell::BackgroundMode::SkinDefault) {
        fill_vgradient(mem, rc, RGB(0, 77, 96), RGB(0, 38, 52));
    } else {
        paint_custom_background(mem, rc, RGB(0, 77, 96));
    }

    HPEN bp = CreatePen(PS_SOLID, 1, RGB(0, 148, 178));
    HGDIOBJ op = SelectObject(mem, bp), ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
    Rectangle(mem, 0, 0, rc.right, rc.bottom);
    SelectObject(mem, ob); SelectObject(mem, op);
    DeleteObject(bp);

    SetBkMode(mem, TRANSPARENT);

    /* Top Metro "Start" Title */
    SelectObject(mem, g_app.font_metro_big);
    SetTextColor(mem, RGB(255, 255, 255));
    RECT rtitle = { g_app.rc_header.left, g_app.rc_header.top, 170, g_app.rc_header.bottom };
    DrawTextW(mem, L"Start", -1, &rtitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    /* Center MFT Search Box */
    HBRUSH sbg = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(mem, &g_app.rc_search_box, sbg);
    DeleteObject(sbg);
    SelectObject(mem, g_app.font_small);
    SetTextColor(mem, RGB(180, 232, 245));
    std::wstring wst = utf8_to_wide(g_app.search_status_line);
    DrawTextW(mem, wst.c_str(), -1, &g_app.rc_status, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    /* User name + Power button on top right */
    wchar_t uname[128] = L"User";
    DWORD ulen = 127;
    GetUserNameW(uname, &ulen);
    SelectObject(mem, g_app.font_title);
    SetTextColor(mem, RGB(255, 255, 255));
    RECT ru = { 550, 18, g_app.rc_shutdown_main.left - 12, 56 };
    DrawTextW(mem, uname, -1, &ru, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    HBRUSH pbr = CreateSolidBrush(g_app.hover_shutdown ? RGB(0, 158, 194) : RGB(0, 110, 138));
    FillRect(mem, &g_app.rc_shutdown_main, pbr);
    DeleteObject(pbr);
    SelectObject(mem, g_app.font_bold);
    SetTextColor(mem, RGB(255, 255, 255));
    RECT rpw = g_app.rc_shutdown_main;
    DrawTextW(mem, L"Pwr", -1, &rpw, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    /* Left Area: Live MFT Search / All Apps OR Colorful Windows 8 Metro Tile Grid */
    if (!g_app.search_query.empty() || g_app.showing_all_programs) {
        draw_left_list(mem);
    } else {
        for (size_t i = 0; i < g_app.grid_tiles.size(); ++i) {
            const auto& t = g_app.grid_tiles[i];
            bool hot = (static_cast<int>(i) == g_app.hover_grid);
            HBRUSH tb = CreateSolidBrush(rgb_to_colorref(t.accent_rgb));
            FillRect(mem, &t.rc, tb);
            DeleteObject(tb);

            if (hot) {
                HPEN hp = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
                op = SelectObject(mem, hp); ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
                Rectangle(mem, t.rc.left, t.rc.top, t.rc.right, t.rc.bottom);
                SelectObject(mem, ob); SelectObject(mem, op);
                DeleteObject(hp);
            }

            int ix = (t.rc.left + t.rc.right) / 2 - 16;
            int iy = t.rc.top + 26;
            draw_file_icon(mem, t.target, t.is_dir, ix, iy, 32);

            SelectObject(mem, g_app.font_small);
            SetTextColor(mem, RGB(255, 255, 255));
            RECT rl = { t.rc.left + 8, t.rc.bottom - 26, t.rc.right - 6, t.rc.bottom - 4 };
            std::wstring wl = utf8_to_wide(t.label);
            DrawTextW(mem, wl.c_str(), -1, &rl, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
    }

    /* Right Live Tile 1: Live RSS News Feed Tile */
    {
        HBRUSH rb = CreateSolidBrush(g_app.hover_metro_rss ? RGB(230, 86, 44) : RGB(210, 71, 38));
        FillRect(mem, &g_app.rc_metro_rss, rb);
        DeleteObject(rb);
        if (g_app.hover_metro_rss) {
            HPEN hp = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
            op = SelectObject(mem, hp); ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
            Rectangle(mem, g_app.rc_metro_rss.left, g_app.rc_metro_rss.top, g_app.rc_metro_rss.right, g_app.rc_metro_rss.bottom);
            SelectObject(mem, ob); SelectObject(mem, op);
            DeleteObject(hp);
        }

        std::string r_title = "RSS News Ready";
        std::string r_sub   = "Add RSS/Atom URLs in UltraShell Settings";
        std::string r_src   = "RSS LIVE TILE";
        {
            openshell::ScopedLock lk(g_app.rss_mtx);
            if (!g_app.rss_items.empty()) {
                const auto& it = g_app.rss_items[g_app.rss_display_idx % g_app.rss_items.size()];
                r_title = it.title;
                r_sub   = it.summary.empty() ? it.link : it.summary;
                if (!it.source_title.empty()) r_src = "RSS  |  " + it.source_title;
            }
        }
        SelectObject(mem, g_app.font_small);
        SetTextColor(mem, RGB(255, 224, 206));
        RECT rhd = { g_app.rc_metro_rss.left + 12, g_app.rc_metro_rss.top + 8, g_app.rc_metro_rss.right - 10, g_app.rc_metro_rss.top + 26 };
        std::wstring ws_src = utf8_to_wide(r_src);
        DrawTextW(mem, ws_src.c_str(), -1, &rhd, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        SelectObject(mem, g_app.font_bold);
        SetTextColor(mem, RGB(255, 255, 255));
        RECT rti = { g_app.rc_metro_rss.left + 12, g_app.rc_metro_rss.top + 30, g_app.rc_metro_rss.right - 12, g_app.rc_metro_rss.top + 92 };
        std::wstring ws_ti = utf8_to_wide(r_title);
        DrawTextW(mem, ws_ti.c_str(), -1, &rti, DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);

        SelectObject(mem, g_app.font_small);
        SetTextColor(mem, RGB(250, 232, 225));
        RECT rsm = { g_app.rc_metro_rss.left + 12, g_app.rc_metro_rss.top + 96, g_app.rc_metro_rss.right - 12, g_app.rc_metro_rss.bottom - 8 };
        std::wstring ws_sm = utf8_to_wide(r_sub);
        DrawTextW(mem, ws_sm.c_str(), -1, &rsm, DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);
    }

    /* Right Live Tile 2: Interactive Virtual Desktops Tile */
    {
        HBRUSH vb = CreateSolidBrush(RGB(81, 51, 171));
        FillRect(mem, &g_app.rc_metro_vd, vb);
        DeleteObject(vb);

        char vhdr[64];
        std::snprintf(vhdr, sizeof(vhdr), "VIRTUAL DESKTOPS  (Active: Desktop %u)",
                      g_app.desktop_mgr.active_desktop() + 1);
        SelectObject(mem, g_app.font_small);
        SetTextColor(mem, RGB(224, 212, 255));
        RECT rvh = { g_app.rc_metro_vd.left + 12, g_app.rc_metro_vd.top + 10, g_app.rc_metro_vd.right - 10, g_app.rc_metro_vd.top + 32 };
        DrawTextW(mem, utf8_to_wide(vhdr).c_str(), -1, &rvh, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);

        for (size_t i = 0; i < g_app.rc_metro_vd_cells.size(); ++i) {
            const RECT& cr = g_app.rc_metro_vd_cells[i];
            bool act = (i == g_app.desktop_mgr.active_desktop());
            bool hot = (static_cast<int>(i) == g_app.hover_metro_vd);
            HBRUSH cb = CreateSolidBrush(act ? RGB(0, 168, 232) : (hot ? RGB(116, 84, 214) : RGB(62, 38, 136)));
            FillRect(mem, &cr, cb);
            DeleteObject(cb);
            if (act || hot) {
                HPEN cp = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
                op = SelectObject(mem, cp); ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
                Rectangle(mem, cr.left, cr.top, cr.right, cr.bottom);
                SelectObject(mem, ob); SelectObject(mem, op);
                DeleteObject(cp);
            }
            SelectObject(mem, g_app.font_bold);
            SetTextColor(mem, RGB(255, 255, 255));
            wchar_t lbl[16];
            std::swprintf(lbl, 16, L"D%u", static_cast<unsigned>(i + 1));
            RECT rt = cr;
            DrawTextW(mem, lbl, -1, &rt, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }

    /* Right Live Tile 3: Local NTFS $MFT Instant Search Status Tile */
    {
        HBRUSH mb = CreateSolidBrush(g_app.hover_metro_mft ? RGB(0, 158, 24) : RGB(0, 138, 0));
        FillRect(mem, &g_app.rc_metro_mft, mb);
        DeleteObject(mb);

        uint64_t mf = 0, md = 0;
        host_cb_mft_stats(nullptr, &mf, &md);
        SelectObject(mem, g_app.font_small);
        SetTextColor(mem, RGB(205, 250, 210));
        RECT rm1 = { g_app.rc_metro_mft.left + 12, g_app.rc_metro_mft.top + 8, g_app.rc_metro_mft.right - 10, g_app.rc_metro_mft.top + 26 };
        DrawTextW(mem, L"LOCAL NTFS $MFT INDEX", -1, &rm1, DT_LEFT | DT_SINGLELINE);

        SelectObject(mem, g_app.font_title);
        SetTextColor(mem, RGB(255, 255, 255));
        char mline[64];
        std::snprintf(mline, sizeof(mline), "%llu items indexed", static_cast<unsigned long long>(mf + md));
        RECT rm2 = { g_app.rc_metro_mft.left + 12, g_app.rc_metro_mft.top + 30, g_app.rc_metro_mft.right - 10, g_app.rc_metro_mft.top + 60 };
        DrawTextW(mem, utf8_to_wide(mline).c_str(), -1, &rm2, DT_LEFT | DT_SINGLELINE);

        SelectObject(mem, g_app.font_small);
        SetTextColor(mem, RGB(225, 252, 228));
        RECT rm3 = { g_app.rc_metro_mft.left + 12, g_app.rc_metro_mft.bottom - 24, g_app.rc_metro_mft.right - 10, g_app.rc_metro_mft.bottom - 4 };
        DrawTextW(mem, utf8_to_wide(g_app.active_search_backend).c_str(), -1, &rm3, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }

    /* Bottom All Apps toggle button */
    HBRUSH ab = CreateSolidBrush(g_app.hover_allapps ? RGB(0, 148, 178) : RGB(0, 102, 128));
    FillRect(mem, &g_app.rc_allapps_btn, ab);
    DeleteObject(ab);
    SelectObject(mem, g_app.font_bold);
    SetTextColor(mem, RGB(255, 255, 255));
    RECT ra = g_app.rc_allapps_btn;
    DrawTextW(mem, g_app.showing_all_programs ? L"< Back to Tiles" : L"All apps  >", -1, &ra, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

void paint_win11_menu(HDC mem, const RECT& rc) {
    const auto& sk = g_app.skin;
    paint_custom_background(mem, rc, rgb_to_colorref(sk.main_bg));

    HPEN bpen = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.frame_border));
    HGDIOBJ op = SelectObject(mem, bpen), ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
    Rectangle(mem, 0, 0, rc.right, rc.bottom);
    SelectObject(mem, ob); SelectObject(mem, op);
    DeleteObject(bpen);

    SetBkMode(mem, TRANSPARENT);

    HBRUSH sbg = CreateSolidBrush(rgb_to_colorref(sk.search_bg));
    HPEN spen = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.selection_border));
    op = SelectObject(mem, spen); ob = SelectObject(mem, sbg);
    RoundRect(mem, g_app.rc_search_box.left, g_app.rc_search_box.top,
              g_app.rc_search_box.right, g_app.rc_search_box.bottom, 16, 16);
    SelectObject(mem, ob); SelectObject(mem, op);
    DeleteObject(sbg); DeleteObject(spen);

    SelectObject(mem, g_app.font_small);
    SetTextColor(mem, rgb_to_colorref(sk.main2_text));
    std::wstring ws = utf8_to_wide(g_app.search_status_line);
    DrawTextW(mem, ws.c_str(), -1, &g_app.rc_status, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    if (!g_app.search_query.empty() || g_app.showing_all_programs) {
        draw_left_list(mem);
    } else {
        SelectObject(mem, g_app.font_bold);
        SetTextColor(mem, rgb_to_colorref(sk.main_text));
        RECT rh = { g_app.rc_left.left + 4, g_app.rc_left.top + 4, g_app.rc_left.left + 200, g_app.rc_left.top + 26 };
        DrawTextW(mem, L"Pinned", -1, &rh, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        HBRUSH ab = CreateSolidBrush(rgb_to_colorref(g_app.hover_allapps ? sk.selection_bg : sk.shutdown_bg));
        HPEN ap = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.frame_border));
        op = SelectObject(mem, ap); ob = SelectObject(mem, ab);
        RoundRect(mem, g_app.rc_allapps_btn.left, g_app.rc_allapps_btn.top,
                  g_app.rc_allapps_btn.right, g_app.rc_allapps_btn.bottom, 8, 8);
        SelectObject(mem, ob); SelectObject(mem, op);
        DeleteObject(ab); DeleteObject(ap);
        SelectObject(mem, g_app.font_small);
        SetTextColor(mem, rgb_to_colorref(sk.main_text));
        RECT ra = g_app.rc_allapps_btn;
        DrawTextW(mem, L"All apps  >", -1, &ra, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        for (size_t i = 0; i < g_app.grid_tiles.size(); ++i) {
            const auto& t = g_app.grid_tiles[i];
            bool hot = (static_cast<int>(i) == g_app.hover_grid);
            if (hot) {
                HBRUSH hb = CreateSolidBrush(rgb_to_colorref(sk.selection_bg));
                HPEN hp = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.selection_border));
                op = SelectObject(mem, hp); ob = SelectObject(mem, hb);
                RoundRect(mem, t.rc.left, t.rc.top, t.rc.right, t.rc.bottom, 8, 8);
                SelectObject(mem, ob); SelectObject(mem, op);
                DeleteObject(hb); DeleteObject(hp);
            }
            int ix = (t.rc.left + t.rc.right) / 2 - 16;
            int iy = t.rc.top + 10;
            draw_file_icon(mem, t.target, t.is_dir, ix, iy, 32);

            SelectObject(mem, g_app.font_small);
            SetTextColor(mem, rgb_to_colorref(hot ? sk.main_text_selected : sk.main_text));
            RECT rl = { t.rc.left + 3, t.rc.top + 48, t.rc.right - 3, t.rc.bottom - 4 };
            std::wstring wl = utf8_to_wide(t.label);
            DrawTextW(mem, wl.c_str(), -1, &rl, DT_CENTER | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);
        }

        int rec_hdr_y = g_app.rc_left.top + 32 + 3 * 84 + 6;
        SelectObject(mem, g_app.font_bold);
        SetTextColor(mem, rgb_to_colorref(sk.main_text));
        RECT rrh = { g_app.rc_left.left + 4, rec_hdr_y, g_app.rc_left.left + 260, rec_hdr_y + 22 };
        DrawTextW(mem, L"Recommended & Quick Access", -1, &rrh, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        for (size_t i = 0; i < g_app.rec_tiles.size(); ++i) {
            const auto& t = g_app.rec_tiles[i];
            bool hot = (static_cast<int>(i) == g_app.hover_rec);
            if (hot) {
                HBRUSH hb = CreateSolidBrush(rgb_to_colorref(sk.selection_bg));
                HPEN hp = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.selection_border));
                op = SelectObject(mem, hp); ob = SelectObject(mem, hb);
                RoundRect(mem, t.rc.left, t.rc.top, t.rc.right, t.rc.bottom, 6, 6);
                SelectObject(mem, ob); SelectObject(mem, op);
                DeleteObject(hb); DeleteObject(hp);
            }
            draw_file_icon(mem, t.target, t.is_dir, t.rc.left + 8, t.rc.top + 10, 20);
            SelectObject(mem, g_app.font_main);
            SetTextColor(mem, rgb_to_colorref(sk.main_text));
            RECT rt1 = { t.rc.left + 36, t.rc.top + 3, t.rc.right - 6, t.rc.top + 21 };
            std::wstring wl = utf8_to_wide(t.label);
            DrawTextW(mem, wl.c_str(), -1, &rt1, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            SelectObject(mem, g_app.font_small);
            SetTextColor(mem, RGB(130, 140, 154));
            RECT rt2 = { t.rc.left + 36, t.rc.top + 20, t.rc.right - 6, t.rc.bottom - 2 };
            std::wstring ws2 = utf8_to_wide(t.subtitle);
            DrawTextW(mem, ws2.c_str(), -1, &rt2, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
    }

    HBRUSH fbg = CreateSolidBrush(rgb_to_colorref(sk.main2_bg));
    FillRect(mem, &g_app.rc_footer, fbg);
    DeleteObject(fbg);
    HPEN fsep = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.separator_color));
    op = SelectObject(mem, fsep);
    MoveToEx(mem, g_app.rc_footer.left, g_app.rc_footer.top, nullptr);
    LineTo(mem, g_app.rc_footer.right, g_app.rc_footer.top);
    SelectObject(mem, op);
    DeleteObject(fsep);

    int ax = g_app.rc_footer.left + 22;
    int ay = g_app.rc_footer.top + 11;
    HBRUSH avb = CreateSolidBrush(rgb_to_colorref(sk.selection_border));
    HGDIOBJ ob2 = SelectObject(mem, avb);
    Ellipse(mem, ax, ay, ax + 30, ay + 30);
    SelectObject(mem, ob2);
    DeleteObject(avb);

    wchar_t uname[128] = L"User";
    DWORD ulen = 127;
    GetUserNameW(uname, &ulen);
    SelectObject(mem, g_app.font_main);
    SetTextColor(mem, rgb_to_colorref(sk.main2_text));
    RECT run = { ax + 40, g_app.rc_footer.top, g_app.rc_footer.left + 300, g_app.rc_footer.bottom };
    DrawTextW(mem, uname, -1, &run, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    HBRUSH pb = CreateSolidBrush(rgb_to_colorref(g_app.hover_shutdown ? sk.selection_bg : sk.shutdown_bg));
    HPEN pp = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.frame_border));
    op = SelectObject(mem, pp); ob = SelectObject(mem, pb);
    RoundRect(mem, g_app.rc_shutdown_main.left, g_app.rc_shutdown_main.top,
              g_app.rc_shutdown_main.right, g_app.rc_shutdown_main.bottom, 8, 8);
    SelectObject(mem, ob); SelectObject(mem, op);
    DeleteObject(pb); DeleteObject(pp);
    SelectObject(mem, g_app.font_bold);
    SetTextColor(mem, rgb_to_colorref(sk.shutdown_text));
    RECT rpw = g_app.rc_shutdown_main;
    DrawTextW(mem, L"Pwr", -1, &rpw, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

void paint_winxp_menu(HDC mem, const RECT& rc) {
    HBRUSH frame = CreateSolidBrush(RGB(28, 90, 181));
    FillRect(mem, &rc, frame);
    DeleteObject(frame);

    fill_vgradient(mem, g_app.rc_header, RGB(24, 96, 206), RGB(66, 142, 240));
    RECT orange_bar = { 1, g_app.rc_header.bottom, rc.right - 1, g_app.rc_header.bottom + 2 };
    HBRUSH ob_br = CreateSolidBrush(RGB(238, 146, 38));
    FillRect(mem, &orange_bar, ob_br);
    DeleteObject(ob_br);

    RECT av = { 10, 8, 50, 48 };
    HBRUSH av_bg = CreateSolidBrush(RGB(220, 236, 255));
    FillRect(mem, &av, av_bg);
    DeleteObject(av_bg);
    HPEN av_pen = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
    HGDIOBJ op = SelectObject(mem, av_pen), ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
    Rectangle(mem, av.left, av.top, av.right, av.bottom);
    SelectObject(mem, ob); SelectObject(mem, op);
    DeleteObject(av_pen);

    SetBkMode(mem, TRANSPARENT);
    wchar_t uname[128] = L"Administrator";
    DWORD ulen = 127;
    GetUserNameW(uname, &ulen);
    SelectObject(mem, g_app.font_title);
    RECT r_sh = { 61, 9, rc.right - 10, 51 };
    SetTextColor(mem, RGB(12, 46, 110));
    DrawTextW(mem, uname, -1, &r_sh, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    RECT r_nm = { 60, 8, rc.right - 10, 50 };
    SetTextColor(mem, RGB(255, 255, 255));
    DrawTextW(mem, uname, -1, &r_nm, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    RECT left_bg_full = { 4, g_app.rc_left.top, g_app.rc_left.right, g_app.rc_footer.top };
    HBRUSH wbr = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(mem, &left_bg_full, wbr);
    DeleteObject(wbr);
    draw_left_list(mem);

    if (g_app.settings.search_enabled) {
        SelectObject(mem, g_app.font_small);
        SetTextColor(mem, RGB(70, 95, 130));
        std::wstring ws = utf8_to_wide(g_app.search_status_line);
        DrawTextW(mem, ws.c_str(), -1, &g_app.rc_status, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        HPEN sp = CreatePen(PS_SOLID, 1, RGB(127, 157, 185));
        op = SelectObject(mem, sp); ob = SelectObject(mem, GetStockObject(WHITE_BRUSH));
        Rectangle(mem, g_app.rc_search_box.left, g_app.rc_search_box.top,
                  g_app.rc_search_box.right, g_app.rc_search_box.bottom);
        SelectObject(mem, ob); SelectObject(mem, op);
        DeleteObject(sp);
    }

    HBRUSH rbg = CreateSolidBrush(RGB(211, 229, 250));
    FillRect(mem, &g_app.rc_right, rbg);
    DeleteObject(rbg);

    int ry = g_app.rc_right.top + 6;
    for (size_t i = 0; i < g_app.right_places.size(); ++i) {
        const auto& item = g_app.right_places[i];
        if (item.kind == openshell::MenuItemKind::Separator) {
            HPEN psep = CreatePen(PS_SOLID, 1, RGB(154, 188, 232));
            op = SelectObject(mem, psep);
            MoveToEx(mem, g_app.rc_right.left + 8, ry + 4, nullptr);
            LineTo(mem, g_app.rc_right.right - 8, ry + 4);
            SelectObject(mem, op);
            DeleteObject(psep);
            ry += 9;
            continue;
        }
        RECT ri = { g_app.rc_right.left + 2, ry, g_app.rc_right.right - 2, ry + 25 };
        bool hot = (static_cast<int>(i) == g_app.hover_right);
        if (hot) {
            HBRUSH b = CreateSolidBrush(RGB(49, 106, 197));
            FillRect(mem, &ri, b);
            DeleteObject(b);
            SetTextColor(mem, RGB(255, 255, 255));
        } else SetTextColor(mem, RGB(10, 36, 106));
        SelectObject(mem, i < 5 ? g_app.font_bold : g_app.font_main);
        std::wstring wl = utf8_to_wide(item.label);
        RECT rt = { ri.left + 10, ri.top, ri.right - 6, ri.bottom };
        DrawTextW(mem, wl.c_str(), -1, &rt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        ry += 25;
    }

    fill_vgradient(mem, g_app.rc_footer, RGB(64, 138, 236), RGB(24, 92, 198));
    auto draw_xp_footer_btn = [&](const RECT& r, openshell::PowerIconKind icon_kind, const wchar_t* txt, bool hot) {
        if (hot) {
            HBRUSH hb = CreateSolidBrush(RGB(45, 118, 224));
            FillRect(mem, &r, hb);
            DeleteObject(hb);
        }
        RECT bdg = { r.left + 3, r.top + 3, r.left + 25, r.bottom - 3 };
        openshell::draw_xp_power_icon_win32(mem, bdg, icon_kind, hot);

        SelectObject(mem, g_app.font_main);
        SetTextColor(mem, RGB(255, 255, 255));
        RECT rt = { bdg.right + 6, r.top, r.right - 2, r.bottom };
        DrawTextW(mem, txt, -1, &rt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    };
    draw_xp_footer_btn(g_app.rc_xp_logoff, openshell::PowerIconKind::LogOffGoldKey, L"Log Off", g_app.hover_xp_logoff);
    draw_xp_footer_btn(g_app.rc_shutdown_main, openshell::PowerIconKind::TurnOffRed, L"Turn Off", g_app.hover_shutdown);
}

void paint_menu_window(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);

    RECT rc{};
    GetClientRect(hwnd, &rc);
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HGDIOBJ old_bmp = SelectObject(mem, bmp);

    if (g_app.settings.menu_style == openshell::MenuStyle::Win8Metro) {
        paint_win8_metro_menu(mem, rc);
    } else if (g_app.settings.menu_style == openshell::MenuStyle::Win11) {
        paint_win11_menu(mem, rc);
    } else if (g_app.settings.menu_style == openshell::MenuStyle::WinXP) {
        paint_winxp_menu(mem, rc);
    } else {
        const auto& sk = g_app.skin;
        paint_custom_background(mem, rc, rgb_to_colorref(sk.main2_bg));

        HPEN pen_border = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.frame_border));
        HGDIOBJ old_pen = SelectObject(mem, pen_border), old_br = SelectObject(mem, GetStockObject(NULL_BRUSH));
        Rectangle(mem, 0, 0, rc.right, rc.bottom);
        SelectObject(mem, old_br); SelectObject(mem, old_pen);
        DeleteObject(pen_border);

        SetBkMode(mem, TRANSPARENT);
        draw_left_list(mem);

        if (g_app.settings.search_enabled) {
            SelectObject(mem, g_app.font_small);
            SetTextColor(mem, rgb_to_colorref(sk.main2_text));
            std::wstring ws = utf8_to_wide(g_app.search_status_line);
            DrawTextW(mem, ws.c_str(), -1, &g_app.rc_status, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            HBRUSH bsb = CreateSolidBrush(rgb_to_colorref(sk.search_bg));
            FillRect(mem, &g_app.rc_search_box, bsb);
            DeleteObject(bsb);
            HPEN psb = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.selection_border));
            HGDIOBJ op = SelectObject(mem, psb), ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
            Rectangle(mem, g_app.rc_search_box.left, g_app.rc_search_box.top,
                      g_app.rc_search_box.right, g_app.rc_search_box.bottom);
            SelectObject(mem, ob); SelectObject(mem, op);
            DeleteObject(psb);
        }

        if (g_app.rc_right.right > g_app.rc_right.left) {
            int ry = g_app.rc_right.top;
            wchar_t uname[128] = {};
            DWORD ulen = 127;
            if (GetUserNameW(uname, &ulen)) {
                SelectObject(mem, g_app.font_bold);
                SetTextColor(mem, rgb_to_colorref(sk.main2_text));
                RECT ru = { g_app.rc_right.left + 8, ry, g_app.rc_right.right - 6, ry + 26 };
                DrawTextW(mem, uname, -1, &ru, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                ry += 30;
            }

            for (size_t i = 0; i < g_app.right_places.size(); ++i) {
                const auto& item = g_app.right_places[i];
                if (item.kind == openshell::MenuItemKind::Separator) {
                    HPEN psep = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.frame_border));
                    HGDIOBJ op = SelectObject(mem, psep);
                    MoveToEx(mem, g_app.rc_right.left + 6, ry + 4, nullptr);
                    LineTo(mem, g_app.rc_right.right - 6, ry + 4);
                    SelectObject(mem, op);
                    DeleteObject(psep);
                    ry += 9;
                    continue;
                }
                RECT ri = { g_app.rc_right.left, ry, g_app.rc_right.right, ry + 26 };
                if (static_cast<int>(i) == g_app.hover_right) {
                    HBRUSH b = CreateSolidBrush(rgb_to_colorref(sk.selection_bg));
                    FillRect(mem, &ri, b);
                    DeleteObject(b);
                    SetTextColor(mem, rgb_to_colorref(sk.main_text_selected));
                } else SetTextColor(mem, rgb_to_colorref(sk.main2_text));
                SelectObject(mem, g_app.font_main);
                std::wstring wl = utf8_to_wide(item.label);
                RECT rt = { ri.left + 10, ri.top, ri.right - 6, ri.bottom };
                DrawTextW(mem, wl.c_str(), -1, &rt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                ry += 26;
            }

            auto draw_btn = [&](const RECT& r, const wchar_t* txt, bool hot, bool draw_arrow) {
                HBRUSH b = CreateSolidBrush(rgb_to_colorref(hot ? sk.selection_bg : sk.shutdown_bg));
                FillRect(mem, &r, b);
                DeleteObject(b);
                HPEN p = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.frame_border));
                HGDIOBJ op = SelectObject(mem, p), ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
                Rectangle(mem, r.left, r.top, r.right, r.bottom);
                SelectObject(mem, ob); SelectObject(mem, op);
                DeleteObject(p);
                COLORREF fg = rgb_to_colorref(hot ? sk.main_text_selected : sk.shutdown_text);
                if (draw_arrow) {
                    int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
                    POINT tri[3] = { { cx - 4, cy - 2 }, { cx + 4, cy - 2 }, { cx, cy + 3 } };
                    HBRUSH ab = CreateSolidBrush(fg);
                    HPEN ap = CreatePen(PS_SOLID, 1, fg);
                    HGDIOBJ op2 = SelectObject(mem, ap), ob2 = SelectObject(mem, ab);
                    Polygon(mem, tri, 3);
                    SelectObject(mem, ob2); SelectObject(mem, op2);
                    DeleteObject(ab); DeleteObject(ap);
                } else {
                    SelectObject(mem, g_app.font_main);
                    SetTextColor(mem, fg);
                    RECT rt = r;
                    DrawTextW(mem, txt, -1, &rt, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }
            };
            std::wstring sd_lbl = utf8_to_wide(openshell::shutdown_action_name(g_app.settings.default_shutdown));
            draw_btn(g_app.rc_shutdown_main, sd_lbl.c_str(), g_app.hover_shutdown, false);
            draw_btn(g_app.rc_shutdown_arrow, L"", g_app.hover_shutdown_arrow, true);
        }
    }

    /* Draw Start Menu X Expand / Restore Fullscreen Button */
    {
        HBRUSH bb = CreateSolidBrush(RGB(32, 44, 62));
        FillRect(mem, &g_app.rc_smx_expand_btn, bb);
        DeleteObject(bb);
        HPEN pb = CreatePen(PS_SOLID, 1, RGB(70, 95, 130));
        HGDIOBJ op = SelectObject(mem, pb), ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
        Rectangle(mem, g_app.rc_smx_expand_btn.left, g_app.rc_smx_expand_btn.top,
                  g_app.rc_smx_expand_btn.right, g_app.rc_smx_expand_btn.bottom);
        SelectObject(mem, ob); SelectObject(mem, op);
        DeleteObject(pb);

        SelectObject(mem, g_app.font_small);
        SetTextColor(mem, RGB(225, 240, 255));
        const wchar_t* exp_txt = g_app.settings.start_menu_x_fullscreen ? L"[-]" : L"[+]";
        RECT rt = g_app.rc_smx_expand_btn;
        DrawTextW(mem, exp_txt, -1, &rt, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    /* Draw Start Menu X Power Timer Badge if active */
    if (g_app.power_timer.is_active() && g_app.rc_smx_timer_badge.bottom > g_app.rc_smx_timer_badge.top) {
        HBRUSH tb_br = CreateSolidBrush(RGB(180, 42, 30));
        FillRect(mem, &g_app.rc_smx_timer_badge, tb_br);
        DeleteObject(tb_br);
        HPEN tb_pen = CreatePen(PS_SOLID, 1, RGB(245, 95, 75));
        HGDIOBJ op = SelectObject(mem, tb_pen), ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
        Rectangle(mem, g_app.rc_smx_timer_badge.left, g_app.rc_smx_timer_badge.top,
                  g_app.rc_smx_timer_badge.right, g_app.rc_smx_timer_badge.bottom);
        SelectObject(mem, ob); SelectObject(mem, op);
        DeleteObject(tb_pen);

        SelectObject(mem, g_app.font_bold);
        SetTextColor(mem, RGB(255, 255, 255));
        std::string tmsg = "Timer: " + g_app.power_timer.label() + " in " + g_app.power_timer.formatted_time() + "  [Cancel X]";
        std::wstring wtmsg = utf8_to_wide(tmsg);
        RECT rt = g_app.rc_smx_timer_badge;
        rt.left += 8; rt.right -= 8;
        DrawTextW(mem, wtmsg.c_str(), -1, &rt, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

int hit_test_left(int x, int y) {
    POINT pt{x, y};
    if (!PtInRect(&g_app.rc_left, pt)) return -1;
    int top_y = g_app.rc_left.top;
    if (g_app.showing_all_programs && g_app.settings.start_menu_x_virtual_groups) {
        if (y < g_app.rc_left.top + 26) return -1;
        top_y += 28;
    }
    int row_h = g_app.search_query.empty() ? 28 : 38;
    int idx = g_app.scroll_offset + (y - top_y) / row_h;
    if (idx < 0 || idx >= static_cast<int>(g_app.left_rows.size())) return -1;
    return idx;
}

int hit_test_right(int x, int y) {
    POINT pt{x, y};
    if (g_app.settings.menu_style == openshell::MenuStyle::Win8Metro ||
        g_app.settings.menu_style == openshell::MenuStyle::Win11) return -1;
    if (!PtInRect(&g_app.rc_right, pt)) return -1;
    bool is_xp = (g_app.settings.menu_style == openshell::MenuStyle::WinXP);
    int ry = g_app.rc_right.top + (is_xp ? 6 : 30);
    int rh = is_xp ? 25 : 26;
    for (size_t i = 0; i < g_app.right_places.size(); ++i) {
        if (g_app.right_places[i].kind == openshell::MenuItemKind::Separator) { ry += 9; continue; }
        if (y >= ry && y < ry + rh) return static_cast<int>(i);
        ry += rh;
    }
    return -1;
}

void show_power_popup(HWND hwnd) {
    POINT pt{ g_app.rc_shutdown_arrow.left, g_app.rc_shutdown_arrow.top };
    ClientToScreen(hwnd, &pt);
    openshell::power_win32_show_flyout(pt.x, pt.y);
}

void clear_recent_items() {
    g_app.ranks.clear();
    g_app.ranks.save_ini(g_app.ranks_path);
    rebuild_left_rows();
    if (g_app.hwnd_menu) InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
}

void show_row_context_menu(HWND hwnd, int idx, POINT screen_pt) {
    if (idx < 0 || idx >= static_cast<int>(g_app.left_rows.size())) return;
    const auto& row = g_app.left_rows[static_cast<size_t>(idx)];
    if (row.target.empty()) return;

    bool pinned = openshell::shell_win32_is_app_pinned(row.target);
    std::string resolved_target = openshell::resolve_shortcut_or_self(row.target);
    bool is_lnk_resolved = (!resolved_target.empty() && resolved_target != row.target);

    HMENU hm = CreatePopupMenu();
    AppendMenuW(hm, MF_STRING, 5001, L"Open");
    AppendMenuW(hm, MF_STRING, 5002, L"Open Containing Folder");
    if (is_lnk_resolved) {
        AppendMenuW(hm, MF_STRING, 5006, L"Open Target Program Location (.lnk)");
    }
    AppendMenuW(hm, MF_STRING, 5003, L"Run as Administrator");
    AppendMenuW(hm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hm, MF_STRING, 5005, pinned ? L"Unpin from UltraShell Taskbar" : L"Pin to UltraShell Taskbar");
    AppendMenuW(hm, MF_STRING, 5004, L"Copy Full Path");
    AppendMenuW(hm, MF_SEPARATOR, 0, nullptr);
    if (row.kind == LeftRow::Kind::Folder || row.is_dir) {
        if (g_app.one_click_store.has_primary_target(row.label)) {
            AppendMenuW(hm, MF_STRING, 5009, L"Clear One-Click Launch Default");
        }
    } else {
        AppendMenuW(hm, MF_STRING, 5010, L"Set as Folder One-Click Launch Default");
    }
    AppendMenuW(hm, MF_STRING, 5008, L"Remove from this list (Blacklist)");
    AppendMenuW(hm, MF_STRING, 5007, L"Clear Recent Items List");

    UINT cmd = TrackPopupMenu(hm, TPM_RETURNCMD, screen_pt.x, screen_pt.y, 0, hwnd, nullptr);
    DestroyMenu(hm);
    if (cmd == 5001) launch_target(row.target, false, false);
    else if (cmd == 5002) launch_target(row.target, false, true);
    else if (cmd == 5006) launch_target(resolved_target, false, true);
    else if (cmd == 5003) launch_target(row.target, true, false);
    else if (cmd == 5004) copy_text_to_clipboard(row.target);
    else if (cmd == 5005) {
        if (pinned) openshell::shell_win32_unpin_app(row.target);
        else openshell::shell_win32_pin_app(row.target);
    } else if (cmd == 5009) {
        g_app.one_click_store.clear_primary_target(row.label);
        g_app.one_click_store.save_ini(g_app.smx_ini_path);
        rebuild_left_rows();
        if (g_app.hwnd_menu) InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
    } else if (cmd == 5010) {
        size_t sl = row.target.find_last_of("\\/");
        std::string folder_name = (sl != std::string::npos) ? row.target.substr(0, sl) : row.label;
        size_t psl = folder_name.find_last_of("\\/");
        if (psl != std::string::npos) folder_name = folder_name.substr(psl + 1);
        g_app.one_click_store.set_primary_target(folder_name, row.target);
        g_app.one_click_store.save_ini(g_app.smx_ini_path);
        rebuild_left_rows();
        if (g_app.hwnd_menu) InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
    } else if (cmd == 5008) {
        /* Open-Shell #2513: Blacklist program from frequently used / recent list */
        g_app.ranks.blacklist(row.target);
        if (!row.label.empty()) g_app.ranks.blacklist(row.label);
        g_app.ranks.save_ini(g_app.ranks_path);
        rebuild_left_rows();
        if (g_app.hwnd_menu) InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
    } else if (cmd == 5007) {
        clear_recent_items();
    }
}

LRESULT CALLBACK menu_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_app.hwnd_search = CreateWindowExW(
                0, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                14, 500, 260, 22, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SEARCH_EDIT)), g_app.hInst, nullptr);
            SendMessageW(g_app.hwnd_search, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_main), TRUE);
            SendMessageW(g_app.hwnd_search, EM_SETCUEBANNER, TRUE,
                reinterpret_cast<LPARAM>(L"Search local NTFS $MFT (e.g. *.pdf, size:>10mb)..."));
            g_app.orig_search_proc = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(g_app.hwnd_search, GWLP_WNDPROC,
                    reinterpret_cast<LONG_PTR>(search_edit_subclass_proc)));

            HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
            if (hDwm) {
                auto pfn = reinterpret_cast<PFN_DwmSetWindowAttribute>(
                    reinterpret_cast<void*>(GetProcAddress(hDwm, "DwmSetWindowAttribute")));
                if (pfn) { DWORD pref = 2; pfn(hwnd, 33, &pref, sizeof(pref)); }
                FreeLibrary(hDwm);
            }
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            HDC ehdc = reinterpret_cast<HDC>(wp);
            SetTextColor(ehdc, rgb_to_colorref(g_app.skin.search_text));
            SetBkColor(ehdc, rgb_to_colorref(g_app.skin.search_bg));
            return reinterpret_cast<LRESULT>(g_app.brush_search);
        }
        case WM_COMMAND:
            if (LOWORD(wp) == IDC_SEARCH_EDIT && HIWORD(wp) == EN_CHANGE) {
                SetTimer(hwnd, TIMER_SEARCH_DEBOUNCE, 35, nullptr);
            }
            return 0;
        case WM_TIMER:
            if (wp == TIMER_SEARCH_DEBOUNCE) {
                KillTimer(hwnd, TIMER_SEARCH_DEBOUNCE);
                wchar_t buf[512] = {};
                GetWindowTextW(g_app.hwnd_search, buf, 511);
                run_live_search(wide_to_utf8(buf));
            }
            return 0;
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt{x, y};

            bool is_grid = ((g_app.settings.menu_style == openshell::MenuStyle::Win11 ||
                             g_app.settings.menu_style == openshell::MenuStyle::Win8Metro) &&
                             g_app.search_query.empty() && !g_app.showing_all_programs);
            int ng = -1, nrec = -1, nvd = -1;
            bool nall = PtInRect(&g_app.rc_allapps_btn, pt) != FALSE;
            bool nrss = false, nmft = false;
            if (is_grid) {
                for (size_t i = 0; i < g_app.grid_tiles.size(); ++i) {
                    if (PtInRect(&g_app.grid_tiles[i].rc, pt)) { ng = static_cast<int>(i); break; }
                }
                for (size_t i = 0; i < g_app.rec_tiles.size(); ++i) {
                    if (PtInRect(&g_app.rec_tiles[i].rc, pt)) { nrec = static_cast<int>(i); break; }
                }
            }
            if (g_app.settings.menu_style == openshell::MenuStyle::Win8Metro) {
                nrss = PtInRect(&g_app.rc_metro_rss, pt) != FALSE;
                nmft = PtInRect(&g_app.rc_metro_mft, pt) != FALSE;
                for (size_t i = 0; i < g_app.rc_metro_vd_cells.size(); ++i) {
                    if (PtInRect(&g_app.rc_metro_vd_cells[i], pt)) { nvd = static_cast<int>(i); break; }
                }
            }

            int nl = is_grid ? -1 : hit_test_left(x, y);
            int nr = hit_test_right(x, y);
            bool hs = PtInRect(&g_app.rc_shutdown_main, pt) != FALSE;
            bool ha = PtInRect(&g_app.rc_shutdown_arrow, pt) != FALSE;
            bool hl = PtInRect(&g_app.rc_xp_logoff, pt) != FALSE;

            if (nl != g_app.hover_left || nr != g_app.hover_right ||
                ng != g_app.hover_grid || nrec != g_app.hover_rec ||
                nall != g_app.hover_allapps || nrss != g_app.hover_metro_rss ||
                nmft != g_app.hover_metro_mft || nvd != g_app.hover_metro_vd ||
                hs != g_app.hover_shutdown || ha != g_app.hover_shutdown_arrow || hl != g_app.hover_xp_logoff) {
                g_app.hover_left = nl;
                if (nl >= 0 && g_app.left_rows[static_cast<size_t>(nl)].kind != LeftRow::Kind::CategoryHeader) {
                    g_app.selected_left = nl;
                }
                g_app.hover_right = nr;
                g_app.hover_grid = ng;
                g_app.hover_rec = nrec;
                g_app.hover_allapps = nall;
                g_app.hover_metro_rss = nrss;
                g_app.hover_metro_mft = nmft;
                g_app.hover_metro_vd = nvd;
                g_app.hover_shutdown = hs;
                g_app.hover_shutdown_arrow = ha;
                g_app.hover_xp_logoff = hl;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            g_app.scroll_offset -= (delta > 0 ? 3 : -3);
            if (g_app.scroll_offset < 0) g_app.scroll_offset = 0;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONUP: {
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt{x, y};

            /* Start Menu X Expand / Restore Fullscreen Button */
            if (PtInRect(&g_app.rc_smx_expand_btn, pt)) {
                g_app.settings.start_menu_x_fullscreen = !g_app.settings.start_menu_x_fullscreen;
                openshell::settings_save_ini(g_app.settings_path, g_app.settings);
                position_and_show_menu();
                return 0;
            }

            /* Start Menu X Power Timer Badge (Cancel timer on click) */
            if (g_app.power_timer.is_active() && PtInRect(&g_app.rc_smx_timer_badge, pt)) {
                g_app.power_timer.cancel_timer();
                compute_layout();
                InvalidateRect(hwnd, nullptr, TRUE);
                return 0;
            }

            /* Start Menu X Virtual Group Category Tab Click */
            if (g_app.showing_all_programs && g_app.settings.start_menu_x_virtual_groups) {
                for (const auto& tab : g_app.smx_tab_rects) {
                    if (PtInRect(&tab.rc, pt)) {
                        g_app.virtual_groups.set_active_tab(tab.group);
                        rebuild_left_rows();
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
            }

            if (g_app.settings.menu_style == openshell::MenuStyle::Win8Metro) {
                if (PtInRect(&g_app.rc_allapps_btn, pt)) {
                    g_app.showing_all_programs = !g_app.showing_all_programs;
                    rebuild_left_rows();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (PtInRect(&g_app.rc_shutdown_main, pt)) { show_power_popup(hwnd); return 0; }
                if (PtInRect(&g_app.rc_metro_rss, pt)) {
                    std::string link;
                    {
                        openshell::ScopedLock lk(g_app.rss_mtx);
                        if (!g_app.rss_items.empty()) {
                            link = g_app.rss_items[g_app.rss_display_idx % g_app.rss_items.size()].link;
                        }
                    }
                    if (!link.empty()) launch_target(link);
                    return 0;
                }
                if (PtInRect(&g_app.rc_metro_mft, pt)) {
                    if (g_app.hwnd_search) SetFocus(g_app.hwnd_search);
                    return 0;
                }
                for (size_t i = 0; i < g_app.rc_metro_vd_cells.size(); ++i) {
                    if (PtInRect(&g_app.rc_metro_vd_cells[i], pt)) {
                        host_cb_switch_desktop(nullptr, static_cast<uint32_t>(i));
                        return 0;
                    }
                }
                if (g_app.search_query.empty() && !g_app.showing_all_programs) {
                    for (const auto& t : g_app.grid_tiles) {
                        if (PtInRect(&t.rc, pt)) { launch_target(t.target); return 0; }
                    }
                    return 0;
                }
            }

            if (g_app.settings.menu_style == openshell::MenuStyle::Win11 &&
                g_app.search_query.empty() && !g_app.showing_all_programs) {
                if (PtInRect(&g_app.rc_allapps_btn, pt)) {
                    g_app.showing_all_programs = true;
                    rebuild_left_rows();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                for (const auto& t : g_app.grid_tiles) {
                    if (PtInRect(&t.rc, pt)) { launch_target(t.target); return 0; }
                }
                for (const auto& t : g_app.rec_tiles) {
                    if (PtInRect(&t.rc, pt)) { launch_target(t.target); return 0; }
                }
                if (PtInRect(&g_app.rc_shutdown_main, pt)) { show_power_popup(hwnd); return 0; }
                return 0;
            }

            int li = hit_test_left(x, y);
            if (li >= 0) {
                const auto& row = g_app.left_rows[static_cast<size_t>(li)];
                if (row.kind == LeftRow::Kind::Folder && x >= g_app.rc_left.right - 24) {
                    if (row.folder_ref) {
                        row.folder_ref->expanded = !row.folder_ref->expanded;
                        rebuild_left_rows();
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
                activate_left_row(li);
                return 0;
            }
            int ri = hit_test_right(x, y);
            if (ri >= 0 && ri < static_cast<int>(g_app.right_places.size())) {
                launch_target(g_app.right_places[static_cast<size_t>(ri)].target_path);
                return 0;
            }
            if (PtInRect(&g_app.rc_xp_logoff, pt)) { launch_target("power:signout"); return 0; }
            if (g_app.settings.menu_style == openshell::MenuStyle::WinXP && PtInRect(&g_app.rc_shutdown_main, pt)) {
                ShowWindow(hwnd, SW_HIDE);
                openshell::power_win32_show_dialog(false, false);
                return 0;
            }
            if (PtInRect(&g_app.rc_shutdown_main, pt)) {
                std::string act = "power:";
                std::string nm = openshell::shutdown_action_name(g_app.settings.default_shutdown);
                for (char& c : nm) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
                launch_target(act + nm);
                return 0;
            }
            if (PtInRect(&g_app.rc_shutdown_arrow, pt)) { show_power_popup(hwnd); return 0; }
            return 0;
        }
        case WM_RBUTTONUP: {
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt{x, y};
            if (g_app.settings.menu_style == openshell::MenuStyle::Win8Metro && PtInRect(&g_app.rc_metro_rss, pt)) {
                openshell::ScopedLock lk(g_app.rss_mtx);
                if (!g_app.rss_items.empty()) {
                    g_app.rss_display_idx = (g_app.rss_display_idx + 1) % g_app.rss_items.size();
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            int li = hit_test_left(x, y);
            if (li >= 0) {
                POINT spt{x, y};
                ClientToScreen(hwnd, &spt);
                show_row_context_menu(hwnd, li, spt);
            }
            return 0;
        }
        case WM_CHAR: {
            /* Open-Shell #907: Type-to-search from anywhere inside the Start Menu */
            wchar_t ch = static_cast<wchar_t>(wp);
            if (ch >= 32 && ch != 127 && g_app.hwnd_search && GetFocus() != g_app.hwnd_search) {
                SetFocus(g_app.hwnd_search);
                int len = GetWindowTextLengthW(g_app.hwnd_search);
                SendMessageW(g_app.hwnd_search, EM_SETSEL, static_cast<WPARAM>(len), static_cast<LPARAM>(len));
                wchar_t s[2] = { ch, L'\0' };
                SendMessageW(g_app.hwnd_search, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(s));
                return 0;
            }
            break;
        }
        case WM_SYSCHAR: {
            /* Open-Shell #2605: Menu accelerator mnemonic dispatch (Alt+letter) */
            wchar_t ch = static_cast<wchar_t>(wp);
            if (activate_accelerator_item(ch)) {
                return 0;
            }
            break;
        }
        case WM_SYSKEYDOWN: {
            /* Open-Shell #2605: Handle Alt+M directly if received in menu window */
            if (wp == 'M' || wp == 'm') {
                if (activate_accelerator_item(L'm')) {
                    return 0;
                }
            }
            break;
        }
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) ShowWindow(hwnd, SW_HIDE);
            return 0;
        case WM_PAINT:
            paint_menu_window(hwnd);
            return 0;
        case WM_ERASEBKGND:
            return 1;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* --- Taskbar Plugin Dock Window --- */

void sync_plugin_dock_position() {
    if (!g_app.hwnd_plugindock) return;
    if (openshell::shell_win32_is_taskbar_visible() ||
        !g_app.settings.taskbar_plugins_enabled || g_app.plugin_mgr.enabled_count() == 0) {
        ShowWindow(g_app.hwnd_plugindock, SW_HIDE);
        return;
    }
    HWND tb = OpenShellHook_FindPrimaryTaskbar();
    RECT rc_tb{};
    if (!tb || !GetWindowRect(tb, &rc_tb)) { ShowWindow(g_app.hwnd_plugindock, SW_HIDE); return; }
    int tb_h = rc_tb.bottom - rc_tb.top;
    int tb_w = rc_tb.right - rc_tb.left;
    if (tb_h < 24 || tb_w < 200) { ShowWindow(g_app.hwnd_plugindock, SW_HIDE); return; }

    int dpi = get_menu_dpi();
    int dock_w = g_app.plugin_mgr.layout(tb_h, dpi, (4 * dpi) / 96);
    g_app.dock_width = dock_w;

    int x = rc_tb.right - dock_w - (160 * dpi) / 96;
    HWND tray = FindWindowExW(tb, nullptr, L"TrayNotifyWnd", nullptr);
    RECT rc_tray{};
    if (tray && GetWindowRect(tray, &rc_tray) && rc_tray.left > rc_tb.left + dock_w + (80 * dpi) / 96) {
        x = rc_tray.left - dock_w - (6 * dpi) / 96;
    }
    if (x < rc_tb.left + (60 * dpi) / 96) x = rc_tb.left + (60 * dpi) / 96;

    SetWindowPos(g_app.hwnd_plugindock, HWND_TOPMOST, x, rc_tb.top, dock_w, tb_h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_app.hwnd_plugindock, nullptr, FALSE);
}

LRESULT CALLBACK plugindock_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);

            HBRUSH bg = CreateSolidBrush(RGB(20, 26, 34));
            FillRect(mem, &rc, bg);
            DeleteObject(bg);

            int dpi = get_menu_dpi();
            g_app.plugin_mgr.paint_all_win32(mem, dpi, g_app.plugin_hover_idx);

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_MOUSEMOVE: {
            int idx = g_app.plugin_mgr.hit_test(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (idx != g_app.plugin_hover_idx) {
                g_app.plugin_hover_idx = idx;
                TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            g_app.plugin_hover_idx = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP: g_app.plugin_mgr.dispatch_click(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), OS_PLUGIN_BTN_LEFT); return 0;
        case WM_RBUTTONUP: g_app.plugin_mgr.dispatch_click(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), OS_PLUGIN_BTN_RIGHT); return 0;
        case WM_MBUTTONUP: g_app.plugin_mgr.dispatch_click(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), OS_PLUGIN_BTN_MIDDLE); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* --- Custom Start Button Overlay & Context Menu (with Virtual Desktops Submenu) --- */

void sync_start_button_position();

void show_startbtn_context_menu(HWND hwnd) {
    HMENU hm = CreatePopupMenu();
    AppendMenuW(hm, MF_STRING, 6001, L"UltraShell Settings...");
    AppendMenuW(hm, MF_STRING, 6002, L"Re-index Local NTFS $MFT");
    AppendMenuW(hm, MF_STRING, 6003, L"Refresh RSS Feeds Now");
    AppendMenuW(hm, MF_STRING, 6004, L"Reload Programs, Skin && Plugins");

    if (g_app.settings.virtual_desktops_enabled) {
        HMENU hvd = CreatePopupMenu();
        uint32_t cnt = g_app.desktop_mgr.desktop_count();
        uint32_t act = g_app.desktop_mgr.active_desktop();
        for (uint32_t i = 0; i < cnt; ++i) {
            wchar_t lbl[48];
            std::swprintf(lbl, 48, L"Desktop %u%s", i + 1, (i == act) ? L"  (Active)" : L"");
            AppendMenuW(hvd, MF_STRING | (i == act ? MF_CHECKED : 0), 6100 + i, lbl);
        }
        AppendMenuW(hvd, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hvd, MF_STRING, 6190, L"Restore All Windows");
        AppendMenuW(hm, MF_POPUP, reinterpret_cast<UINT_PTR>(hvd), L"Virtual Desktops");
    }

    HMENU homni = CreatePopupMenu();
    AppendMenuW(homni, MF_STRING, 6201, L"Omni Command Palette (Alt+Space)");
    AppendMenuW(homni, MF_STRING, 6202, L"Storage Radar ($MFT Disk Treemap)");
    AppendMenuW(homni, MF_STRING, 6203, L"Duplicate File Finder (SHA-256)");
    AppendMenuW(homni, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(homni, MF_STRING, 6204, L"Clipboard History (Ctrl+Shift+V)");
    AppendMenuW(homni, MF_STRING, 6205, L"UltraKill Process Radar (Ctrl+Shift+K)");
    AppendMenuW(homni, MF_STRING, 6206, L"Snip, Annotate && Pin (Ctrl+Shift+S)");
    AppendMenuW(homni, MF_STRING, 6207, L"PowerRename Bulk Renamer");
    AppendMenuW(homni, MF_STRING, 6208, L"Windows Hosts File Editor");
    AppendMenuW(homni, MF_STRING, 6209, L"LAN Local Drop (UDP 47891)");
    AppendMenuW(homni, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(homni, MF_STRING, 6210, L"Quick Settings && Retro Presets");
    AppendMenuW(homni, MF_STRING, 6211, L"Task View Switcher (Ctrl+Shift+Tab)");
    AppendMenuW(homni, MF_STRING, 6212, L"Export Config Pack (.uspack)...");
    AppendMenuW(homni, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(homni, MF_STRING, 6213, L"XP Turn Off, Advanced Startup && Emergency Mobo Power...");
    AppendMenuW(hm, MF_POPUP, reinterpret_cast<UINT_PTR>(homni), L"UltraShell v6.1 Omni && Rescue");

    AppendMenuW(hm, MF_STRING, 6014, L"UltraShell PowerToys Suite (Ctrl+Shift+P)");
    AppendMenuW(hm, MF_STRING, 6015, L"Grab && Remove Window/Widget (Ctrl+Shift+X)");
    AppendMenuW(hm, MF_STRING, 6010, L"Open Tesla / OpenDeck Dashboard");
    AppendMenuW(hm, MF_STRING | (openshell::dashboard_win32_widgets_enabled() ? MF_CHECKED : 0),
                6011, L"Show Per-Desktop Widgets");
    AppendMenuW(hm, MF_STRING | (g_app.settings.independent_shell_mode ? MF_CHECKED : 0),
                6012, L"Independent Shell Mode (No Watermark)");
    AppendMenuW(hm, MF_STRING | (g_app.settings.independent_taskbar ? MF_CHECKED : 0),
                6013, L"UltraShell Pinned Taskbar");
    AppendMenuW(hm, MF_STRING | (g_app.settings.taskbar_button_labels ? MF_CHECKED : 0),
                6016, L"Show Taskbar Button Labels");

    AppendMenuW(hm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hm, MF_STRING, 6005, L"File Explorer");
    AppendMenuW(hm, MF_STRING, 6006, L"Task Manager");
    AppendMenuW(hm, MF_STRING, 6007, L"Command Prompt");
    AppendMenuW(hm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hm, MF_STRING, 6008, L"Exit UltraShell");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    UINT cmd = TrackPopupMenu(hm, TPM_RETURNCMD | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(hm);

    if (cmd == 6001) open_settings_window();
    else if (cmd == 6002) {
        if (g_app.service_available) openshell::ipc_win32_client_rescan();
        else trigger_background_index();
    } else if (cmd == 6003) trigger_rss_refresh();
    else if (cmd == 6004) {
        g_app.programs_root = openshell::load_win32_start_menu_programs();
        load_active_skin();
        reload_taskbar_plugins();
    } else if (cmd == 6201) openshell::omni_win32_toggle_palette();
    else if (cmd == 6202) openshell::omni_win32_show_storage_radar("");
    else if (cmd == 6203) openshell::omni_win32_show_dupe_finder();
    else if (cmd == 6204) openshell::omni_win32_show_clipboard();
    else if (cmd == 6205) openshell::omni_win32_show_ultrakill();
    else if (cmd == 6206) openshell::omni_win32_start_snip_annotate();
    else if (cmd == 6207) openshell::omni_win32_show_bulk_rename();
    else if (cmd == 6208) openshell::omni_win32_show_hosts_editor();
    else if (cmd == 6209) openshell::omni_win32_show_landrop();
    else if (cmd == 6210) openshell::omni_win32_show_quick_settings();
    else if (cmd == 6211) openshell::omni_win32_show_task_view();
    else if (cmd == 6212) openshell::omni_win32_execute_action("cmd:export");
    else if (cmd == 6213) openshell::power_win32_show_dialog(false, false);
    else if (cmd == 6014) {
        openshell::powertoys_win32_toggle_hub();
    } else if (cmd == 6015) {
        openshell::powertoys_win32_start_grab_remove();
    } else if (cmd == 6010) {
        openshell::dashboard_win32_toggle();
    } else if (cmd == 6011) {
        openshell::dashboard_win32_set_widgets_enabled(!openshell::dashboard_win32_widgets_enabled());
    } else if (cmd == 6012) {
        g_app.settings.independent_shell_mode = !g_app.settings.independent_shell_mode;
        openshell::settings_save_ini(g_app.settings_path, g_app.settings);
        openshell::shell_win32_apply_settings();
        sync_start_button_position();
        sync_plugin_dock_position();
    } else if (cmd == 6013) {
        g_app.settings.independent_taskbar = !g_app.settings.independent_taskbar;
        openshell::settings_save_ini(g_app.settings_path, g_app.settings);
        openshell::shell_win32_apply_settings();
        sync_start_button_position();
        sync_plugin_dock_position();
    } else if (cmd == 6016) {
        g_app.settings.taskbar_button_labels = !g_app.settings.taskbar_button_labels;
        openshell::settings_save_ini(g_app.settings_path, g_app.settings);
        openshell::shell_win32_repaint();
    } else if (cmd >= 6100 && cmd < 6110) {
        host_cb_switch_desktop(nullptr, cmd - 6100);
    } else if (cmd == 6190) {
        g_app.desktop_mgr.restore_all_windows();
    } else if (cmd == 6005) launch_target("explorer.exe");
    else if (cmd == 6006) launch_target("taskmgr.exe");
    else if (cmd == 6007) launch_target("cmd.exe");
    else if (cmd == 6008) PostQuitMessage(0);
}

void sync_start_button_position() {
    if (!g_app.hwnd_startbtn) return;
    if (openshell::shell_win32_is_taskbar_visible() || !g_app.settings.replace_start_button) {
        ShowWindow(g_app.hwnd_startbtn, SW_HIDE);
        return;
    }
    HWND tb = OpenShellHook_FindPrimaryTaskbar();
    HWND sb = OpenShellHook_FindStartButton(tb);
    RECT rc{};
    if (sb && GetWindowRect(sb, &rc) && (rc.right - rc.left) >= 24 && (rc.bottom - rc.top) >= 24) {
        SetWindowPos(g_app.hwnd_startbtn, HWND_TOPMOST, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    } else if (tb && GetWindowRect(tb, &rc)) {
        int dpi = get_menu_dpi();
        int max_btn = (48 * dpi) / 96;
        int sz = std::min<int>(max_btn, static_cast<int>(rc.bottom - rc.top));
        if (sz < 28) sz = 28;
        SetWindowPos(g_app.hwnd_startbtn, HWND_TOPMOST, rc.left, rc.top, sz, sz, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
}

LRESULT CALLBACK startbtn_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);

            if (g_app.settings.menu_style == openshell::MenuStyle::WinXP) {
                fill_vgradient(hdc, rc,
                    g_app.startbtn_hover ? RGB(92, 200, 92) : RGB(62, 168, 62),
                    g_app.startbtn_pressed ? RGB(30, 115, 30) : RGB(40, 138, 42));
                SetBkMode(hdc, TRANSPARENT);
                SelectObject(hdc, g_app.font_bold);
                SetTextColor(hdc, RGB(255, 255, 255));
                DrawTextW(hdc, L"start", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            } else {
                COLORREF bg = g_app.startbtn_pressed ? RGB(0, 90, 170)
                            : (g_app.startbtn_hover ? RGB(25, 118, 210) : RGB(24, 34, 46));
                HBRUSH br = CreateSolidBrush(bg);
                FillRect(hdc, &rc, br);
                DeleteObject(br);

                int cx = (rc.right - rc.left) / 2, cy = (rc.bottom - rc.top) / 2;
                int r = std::max(6, std::min(cx, cy) - 5);
                HPEN pen = CreatePen(PS_SOLID, 2, RGB(120, 195, 255));
                HBRUSH orb = CreateSolidBrush(g_app.startbtn_hover ? RGB(48, 150, 240) : RGB(18, 102, 184));
                HGDIOBJ op = SelectObject(hdc, pen), ob = SelectObject(hdc, orb);
                Ellipse(hdc, cx - r, cy - r, cx + r, cy + r);
                SelectObject(hdc, ob); SelectObject(hdc, op);
                DeleteObject(pen); DeleteObject(orb);

                int q = std::max(3, r / 3);
                RECT q1{ cx - q - 1, cy - q - 1, cx - 1, cy - 1 };
                RECT q2{ cx + 1, cy - q - 1, cx + q + 1, cy - 1 };
                RECT q3{ cx - q - 1, cy + 1, cx - 1, cy + q + 1 };
                RECT q4{ cx + 1, cy + 1, cx + q + 1, cy + q + 1 };
                HBRUSH bw = CreateSolidBrush(RGB(245, 250, 255));
                FillRect(hdc, &q1, bw); FillRect(hdc, &q2, bw);
                FillRect(hdc, &q3, bw); FillRect(hdc, &q4, bw);
                DeleteObject(bw);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (!g_app.startbtn_hover) {
                g_app.startbtn_hover = true;
                TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_MOUSELEAVE:
            g_app.startbtn_hover = false; g_app.startbtn_pressed = false;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDOWN:
            g_app.startbtn_pressed = true;
            InvalidateRect(hwnd, nullptr, FALSE);
            if (!g_app.settings.start_button_open_on_mouse_up) toggle_menu();
            return 0;
        case WM_LBUTTONUP:
            g_app.startbtn_pressed = false;
            InvalidateRect(hwnd, nullptr, FALSE);
            if (g_app.settings.start_button_open_on_mouse_up) toggle_menu();
            return 0;
        case WM_RBUTTONUP:   show_startbtn_context_menu(hwnd); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* --- Native Pure-Win32 Settings Window (6 Styles, Backgrounds, RSS, Virtual Desktops, MFT & Plugins) --- */

bool browse_bmp_file(HWND owner, std::string& out_path) {
    HMODULE hDlg = LoadLibraryW(L"comdlg32.dll");
    if (!hDlg) return false;
    auto pOpen = reinterpret_cast<PFN_GetOpenFileNameW>(
        reinterpret_cast<void*>(GetProcAddress(hDlg, "GetOpenFileNameW")));
    if (!pOpen) { FreeLibrary(hDlg); return false; }

    wchar_t file_buf[MAX_PATH] = {};
    DynOpenFileNameW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = owner;
    ofn.lpstrFilter = L"Bitmap Images (*.bmp)\0*.bmp\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile   = file_buf;
    ofn.nMaxFile    = MAX_PATH;
    ofn.lpstrTitle  = L"Select Background Image (.bmp)";
    ofn.Flags       = 0x00001000U | 0x00000800U; /* OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST */

    BOOL ok = pOpen(&ofn);
    FreeLibrary(hDlg);
    if (!ok) return false;
    out_path = wide_to_utf8(file_buf);
    return !out_path.empty();
}

LRESULT CALLBACK settings_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            if (!g_app.brush_dark_bg)   g_app.brush_dark_bg   = CreateSolidBrush(RGB(18, 24, 36));
            if (!g_app.brush_dark_edit) g_app.brush_dark_edit = CreateSolidBrush(RGB(28, 38, 56));
            if (g_app.settings.settings_dark_mode) {
                HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
                if (hDwm) {
                    auto pfn = reinterpret_cast<PFN_DwmSetWindowAttribute>(
                        reinterpret_cast<void*>(GetProcAddress(hDwm, "DwmSetWindowAttribute")));
                    if (pfn) {
                        BOOL dark = TRUE;
                        pfn(hwnd, 20, &dark, sizeof(dark)); /* DWMWA_USE_IMMERSIVE_DARK_MODE */
                        pfn(hwnd, 19, &dark, sizeof(dark)); /* Win10 1903 fallback */
                    }
                    FreeLibrary(hDwm);
                }
            }

            auto add_label = [&](const wchar_t* txt, int x, int y, int w, int h) {
                HWND c = CreateWindowW(L"STATIC", txt, WS_CHILD | WS_VISIBLE, x, y, w, h, hwnd, nullptr, g_app.hInst, nullptr);
                SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_main), TRUE);
            };
            auto add_combo = [&](int id, int x, int y, int w, int h) {
                HWND c = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                    x, y, w, h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_app.hInst, nullptr);
                SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_main), TRUE);
                return c;
            };
            auto add_check = [&](int id, const wchar_t* txt, int x, int y, int w, bool checked) {
                HWND c = CreateWindowW(L"BUTTON", txt, WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                    x, y, w, 20, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_app.hInst, nullptr);
                SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_main), TRUE);
                SendMessageW(c, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
                return c;
            };

            add_label(L"Start Menu Style:", 16, 16, 130, 20);
            HWND c_style = add_combo(ID_SET_STYLE, 152, 12, 270, 200);
            SendMessageW(c_style, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Classic 1-Column (Win95/2000)"));
            SendMessageW(c_style, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Classic 2-Column (Vista)"));
            SendMessageW(c_style, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Windows XP Luna Style"));
            SendMessageW(c_style, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Windows 7 Aero Style"));
            SendMessageW(c_style, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Windows 8 Metro Start Screen"));
            SendMessageW(c_style, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Windows 11 Fluent Style"));
            SendMessageW(c_style, CB_SETCURSEL, static_cast<WPARAM>(g_app.settings.menu_style), 0);

            add_label(L"Skin Preset:", 16, 46, 130, 20);
            HWND c_skin = add_combo(ID_SET_SKIN, 152, 42, 270, 200);
            const wchar_t* skins[] = { L"Win7Aero7", L"WinXP", L"Win8Metro", L"Win11Dark", L"Win11Light", L"ClassicSkin", L"Midnight7", L"FullGlass" };
            int skin_sel = 0;
            for (int i = 0; i < 8; ++i) {
                SendMessageW(c_skin, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(skins[i]));
                if (utf8_to_wide(g_app.settings.skin_name) == skins[i]) skin_sel = i;
            }
            SendMessageW(c_skin, CB_SETCURSEL, static_cast<WPARAM>(skin_sel), 0);

            add_label(L"Background Mode:", 16, 76, 130, 20);
            HWND c_bg = add_combo(ID_SET_BGMODE, 152, 72, 178, 160);
            SendMessageW(c_bg, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Skin Default"));
            SendMessageW(c_bg, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Solid Color"));
            SendMessageW(c_bg, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Color Gradient"));
            SendMessageW(c_bg, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Custom .bmp Image"));
            SendMessageW(c_bg, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Desktop Wallpaper"));
            SendMessageW(c_bg, CB_SETCURSEL, static_cast<WPARAM>(g_app.settings.bg_mode), 0);

            HWND b_bmp = CreateWindowW(L"BUTTON", L"Browse .bmp", WS_CHILD | WS_VISIBLE,
                336, 71, 86, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_BGBROWSE)), g_app.hInst, nullptr);
            SendMessageW(b_bmp, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_small), TRUE);

            add_label(L"BG Color Preset:", 16, 106, 130, 20);
            HWND c_bgp = add_combo(ID_SET_BGPRESET, 152, 102, 270, 180);
            int bgp_sel = 0;
            for (size_t i = 0; i < sizeof(kBgPresets) / sizeof(kBgPresets[0]); ++i) {
                SendMessageW(c_bgp, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(kBgPresets[i].label));
                if (g_app.settings.bg_preset_name == kBgPresets[i].name) bgp_sel = static_cast<int>(i);
            }
            SendMessageW(c_bgp, CB_SETCURSEL, static_cast<WPARAM>(bgp_sel), 0);

            add_label(L"NTFS Search Mode:", 16, 136, 130, 20);
            HWND c_mode = add_combo(ID_SET_SEARCHMODE, 152, 132, 270, 160);
            SendMessageW(c_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Auto (Service -> Raw $MFT -> USN -> FS)"));
            SendMessageW(c_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Direct Raw NTFS $MFT (UltraSearch)"));
            SendMessageW(c_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"NTFS USN Enum (Everything)"));
            SendMessageW(c_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"UltraShellMftSvc Named Pipe"));
            SendMessageW(c_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Unprivileged Filesystem Walk"));
            SendMessageW(c_mode, CB_SETCURSEL, static_cast<WPARAM>(g_app.settings.search_mode), 0);

            add_label(L"RSS Feed URL:", 16, 166, 130, 20);
            std::wstring rss0 = g_app.settings.rss_feeds.empty() ? L"" : utf8_to_wide(g_app.settings.rss_feeds[0]);
            HWND e_rss = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", rss0.c_str(),
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 152, 162, 270, 23, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_RSSURL)), g_app.hInst, nullptr);
            SendMessageW(e_rss, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_small), TRUE);

            add_label(L"Virtual Desktops:", 16, 194, 130, 20);
            HWND c_vd = add_combo(ID_SET_VDCOUNT, 152, 190, 120, 160);
            for (int n = 1; n <= 9; ++n) {
                wchar_t lb[24];
                std::swprintf(lb, 24, L"%d Desktop%s", n, n > 1 ? L"s" : L"");
                SendMessageW(c_vd, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(lb));
            }
            SendMessageW(c_vd, CB_SETCURSEL, static_cast<WPARAM>(std::max<uint32_t>(1, g_app.settings.virtual_desktop_count) - 1), 0);

            HWND b_deck = CreateWindowW(L"BUTTON", L"OpenDeck Dashboard", WS_CHILD | WS_VISIBLE,
                280, 190, 142, 23, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_OPENDECK)), g_app.hInst, nullptr);
            SendMessageW(b_deck, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_small), TRUE);

            add_check(ID_SET_STARTBTN,     L"Custom Start Button",         16, 224, 195, g_app.settings.replace_start_button);
            add_check(ID_SET_WINKEY,       L"Intercept Windows Key",      220, 224, 200, g_app.settings.intercept_win_key);
            add_check(ID_SET_PLUGINS,      L"Taskbar Plugins Dock",        16, 246, 195, g_app.settings.taskbar_plugins_enabled);
            add_check(ID_SET_RSSENABLE,    L"Enable Live RSS Feeds",      220, 246, 200, g_app.settings.rss_enabled);
            add_check(ID_SET_VDENABLE,     L"Enable Virtual Desktops",     16, 268, 195, g_app.settings.virtual_desktops_enabled);
            add_check(ID_SET_MATCHPATH,    L"Match Full File Path",       220, 268, 200, g_app.settings.search_match_path);
            add_check(ID_SET_BACKSPACE,    L"Explorer Backspace Up",       16, 290, 195, g_app.settings.explorer_backspace_up);
            add_check(ID_SET_WIN11CENTER,  L"Center Win11 Menu",          220, 290, 200, g_app.settings.win11_center_menu);
            add_check(ID_SET_DOUBLEESC,    L"Double-ESC Force Close",      16, 312, 195, g_app.settings.double_esc_force_close);
            add_check(ID_SET_DOUBLEESCTI,  L"TrustedInstaller Escalation",220, 312, 200, g_app.settings.double_esc_trusted_installer);
            add_check(ID_SET_INDEPSHELL,   L"Independent Shell (No Marks)",16, 334, 200, g_app.settings.independent_shell_mode);
            add_check(ID_SET_INDEPTB,      L"UltraShell Pinned Taskbar",  220, 334, 200, g_app.settings.independent_taskbar);
            add_check(ID_SET_DRAGWIDGET,   L"Drag Desktop to Make Widget", 16, 356, 200, g_app.settings.drag_to_create_widget);
            add_check(ID_SET_DASHWIDGETS,  L"Per-Desktop Widgets",        220, 356, 200, g_app.settings.dashboard_widgets_enabled);
            add_check(ID_SET_POWERTOYS,    L"PowerToys Suite (Grab/Zones)",16, 378, 200, g_app.settings.powertoys_enabled);
            add_check(ID_SET_PTHOTKEYS,    L"PowerToys Global Hotkeys",   220, 378, 200, g_app.settings.powertoys_hotkeys);
            add_check(ID_SET_DARKSETTINGS, L"Dark Mode Settings UI",       16, 400, 200, g_app.settings.settings_dark_mode);
            add_check(ID_SET_MOUSEUP,      L"Open Start on Mouse-Up",     220, 400, 200, g_app.settings.start_button_open_on_mouse_up);
            add_check(ID_SET_TBLABELS,     L"Taskbar Button Labels",       16, 422, 200, g_app.settings.taskbar_button_labels);
            add_check(ID_SET_TBLOCK,       L"Lock Taskbar Resizing",      220, 422, 200, g_app.settings.taskbar_locked);
            add_check(ID_SET_SMX_VGROUPS,  L"SMX Virtual Groups",          16, 444, 200, g_app.settings.start_menu_x_virtual_groups);
            add_check(ID_SET_SMX_ONECLICK, L"SMX One-Click Launch",       220, 444, 200, g_app.settings.start_menu_x_one_click_launch);
            add_check(ID_SET_SMX_FULLSCREEN, L"SMX Fullscreen Layout",     16, 466, 200, g_app.settings.start_menu_x_fullscreen);
            add_check(ID_SET_SMX_25PLACES, L"SMX 25 Quick Places",        220, 466, 200, g_app.settings.start_menu_x_25_places);

            auto st = g_app.local_index.stats();
            char sline[260];
            std::snprintf(sline, sizeof(sline), "MFT: %llu | Plugins: %zu | Desktops: %u | Widgets: %zu | Pinned: %zu",
                static_cast<unsigned long long>(st.alive_files + st.alive_dirs),
                g_app.plugin_mgr.plugins().size(),
                g_app.desktop_mgr.desktop_count(),
                openshell::dashboard_win32_config().widgets().size(),
                g_app.settings.taskbar_pinned_apps.size());
            HWND lbl_st = CreateWindowW(L"STATIC", utf8_to_wide(sline).c_str(),
                WS_CHILD | WS_VISIBLE, 16, 492, 410, 20, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_STATUS)), g_app.hInst, nullptr);
            SendMessageW(lbl_st, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_small), TRUE);

            HWND b1 = CreateWindowW(L"BUTTON", L"Re-index MFT", WS_CHILD | WS_VISIBLE, 16, 518, 96, 26, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_REINDEX)), g_app.hInst, nullptr);
            HWND b2 = CreateWindowW(L"BUTTON", L"Install MFT Svc", WS_CHILD | WS_VISIBLE, 118, 518, 102, 26, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_INSTALLSVC)), g_app.hInst, nullptr);
            HWND b3 = CreateWindowW(L"BUTTON", L"Refresh RSS", WS_CHILD | WS_VISIBLE, 226, 518, 94, 26, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_REFRESHRSS)), g_app.hInst, nullptr);
            HWND b4 = CreateWindowW(L"BUTTON", L"Reload Plugins", WS_CHILD | WS_VISIBLE, 326, 518, 96, 26, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_RELOADPLUG)), g_app.hInst, nullptr);

            HWND b_pt = CreateWindowW(L"BUTTON", L"PowerToys Hub", WS_CHILD | WS_VISIBLE, 16, 554, 104, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_OPENPT)), g_app.hInst, nullptr);
            HWND b_cr = CreateWindowW(L"BUTTON", L"Clear Recent", WS_CHILD | WS_VISIBLE, 126, 554, 90, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_CLEARRECENT)), g_app.hInst, nullptr);
            HWND b_ok = CreateWindowW(L"BUTTON", L"Save && Apply", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 224, 554, 104, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_OK)), g_app.hInst, nullptr);
            HWND b_cn = CreateWindowW(L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE, 334, 554, 88, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_CANCEL)), g_app.hInst, nullptr);

            for (HWND b : {b1, b2, b3, b4, b_pt, b_cr, b_ok, b_cn}) {
                SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_small), TRUE);
            }
            return 0;
        }
        case WM_ERASEBKGND: {
            if (g_app.settings.settings_dark_mode && g_app.brush_dark_bg) {
                HDC hdc = reinterpret_cast<HDC>(wp);
                RECT rc{};
                GetClientRect(hwnd, &rc);
                FillRect(hdc, &rc, g_app.brush_dark_bg);
                RECT bar{ 0, 0, rc.right, 3 };
                HBRUSH acc = CreateSolidBrush(RGB(56, 189, 248));
                FillRect(hdc, &bar, acc);
                DeleteObject(acc);
                return 1;
            }
            break;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            if (g_app.settings.settings_dark_mode && g_app.brush_dark_bg) {
                HDC hdc = reinterpret_cast<HDC>(wp);
                HWND ctrl = reinterpret_cast<HWND>(lp);
                int cid = ctrl ? GetDlgCtrlID(ctrl) : 0;
                SetTextColor(hdc, (cid == ID_SET_STATUS) ? RGB(105, 208, 255) : RGB(232, 240, 252));
                SetBkColor(hdc, RGB(18, 24, 36));
                return reinterpret_cast<LRESULT>(g_app.brush_dark_bg);
            }
            break;
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            if (g_app.settings.settings_dark_mode && g_app.brush_dark_edit) {
                HDC hdc = reinterpret_cast<HDC>(wp);
                SetTextColor(hdc, RGB(236, 244, 255));
                SetBkColor(hdc, RGB(28, 38, 56));
                return reinterpret_cast<LRESULT>(g_app.brush_dark_edit);
            }
            break;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == ID_SET_DARKSETTINGS) {
                g_app.settings.settings_dark_mode = (IsDlgButtonChecked(hwnd, ID_SET_DARKSETTINGS) == BST_CHECKED);
                RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
                return 0;
            }
            if (id == ID_SET_CLEARRECENT) {
                clear_recent_items();
                SetDlgItemTextW(hwnd, ID_SET_STATUS, L"Cleared recent items & launch frequency history.");
                return 0;
            }
            if (id == ID_SET_OPENDECK) {
                openshell::dashboard_win32_show();
                return 0;
            }
            if (id == ID_SET_OPENPT) {
                openshell::powertoys_win32_show_hub();
                return 0;
            }
            if (id == ID_SET_BGBROWSE) {
                std::string picked;
                if (browse_bmp_file(hwnd, picked)) {
                    g_app.settings.bg_image_path = picked;
                    SendDlgItemMessageW(hwnd, ID_SET_BGMODE, CB_SETCURSEL, static_cast<WPARAM>(openshell::BackgroundMode::ImageBmp), 0);
                    SetDlgItemTextW(hwnd, ID_SET_STATUS, utf8_to_wide("Selected background: " + picked).c_str());
                }
                return 0;
            }
            if (id == ID_SET_REINDEX) {
                if (g_app.service_available) openshell::ipc_win32_client_rescan();
                else trigger_background_index();
                SetDlgItemTextW(hwnd, ID_SET_STATUS, L"Rescanning local NTFS $MFT volumes...");
                return 0;
            }
            if (id == ID_SET_INSTALLSVC) {
                std::wstring svc_exe = utf8_to_wide(get_exe_directory() + "\\UltraShellMftSvc.exe");
                ShellExecuteW(hwnd, L"runas", svc_exe.c_str(), L"--install", nullptr, SW_SHOWNORMAL);
                return 0;
            }
            if (id == ID_SET_REFRESHRSS) {
                wchar_t rbuf[512] = {};
                GetDlgItemTextW(hwnd, ID_SET_RSSURL, rbuf, 511);
                std::string u = wide_to_utf8(rbuf);
                if (!u.empty()) {
                    if (g_app.settings.rss_feeds.empty()) g_app.settings.rss_feeds.push_back(u);
                    else g_app.settings.rss_feeds[0] = u;
                }
                trigger_rss_refresh();
                SetDlgItemTextW(hwnd, ID_SET_STATUS, L"Refreshing RSS/Atom feeds...");
                return 0;
            }
            if (id == ID_SET_RELOADPLUG) {
                reload_taskbar_plugins();
                char buf[128];
                std::snprintf(buf, sizeof(buf), "Reloaded taskbar plugins (%zu active).", g_app.plugin_mgr.enabled_count());
                SetDlgItemTextW(hwnd, ID_SET_STATUS, utf8_to_wide(buf).c_str());
                return 0;
            }
            if (id == ID_SET_OK) {
                int s_idx = static_cast<int>(SendDlgItemMessageW(hwnd, ID_SET_STYLE, CB_GETCURSEL, 0, 0));
                if (s_idx >= 0 && s_idx <= 5) g_app.settings.menu_style = static_cast<openshell::MenuStyle>(s_idx);

                wchar_t skin_buf[128] = {};
                int sk_idx = static_cast<int>(SendDlgItemMessageW(hwnd, ID_SET_SKIN, CB_GETCURSEL, 0, 0));
                if (sk_idx >= 0) {
                    SendDlgItemMessageW(hwnd, ID_SET_SKIN, CB_GETLBTEXT, static_cast<WPARAM>(sk_idx), reinterpret_cast<LPARAM>(skin_buf));
                    g_app.settings.skin_name = wide_to_utf8(skin_buf);
                }

                int bg_idx = static_cast<int>(SendDlgItemMessageW(hwnd, ID_SET_BGMODE, CB_GETCURSEL, 0, 0));
                if (bg_idx >= 0 && bg_idx <= 4) g_app.settings.bg_mode = static_cast<openshell::BackgroundMode>(bg_idx);

                int bgp_idx = static_cast<int>(SendDlgItemMessageW(hwnd, ID_SET_BGPRESET, CB_GETCURSEL, 0, 0));
                if (bgp_idx >= 0 && static_cast<size_t>(bgp_idx) < sizeof(kBgPresets) / sizeof(kBgPresets[0])) {
                    g_app.settings.bg_preset_name = kBgPresets[bgp_idx].name;
                    g_app.settings.bg_color1_rgb  = kBgPresets[bgp_idx].c1;
                    g_app.settings.bg_color2_rgb  = kBgPresets[bgp_idx].c2;
                }

                int m_idx = static_cast<int>(SendDlgItemMessageW(hwnd, ID_SET_SEARCHMODE, CB_GETCURSEL, 0, 0));
                if (m_idx >= 0 && m_idx <= 4) g_app.settings.search_mode = static_cast<openshell::SearchMode>(m_idx);

                wchar_t rbuf[512] = {};
                GetDlgItemTextW(hwnd, ID_SET_RSSURL, rbuf, 511);
                std::string rurl = wide_to_utf8(rbuf);
                if (!rurl.empty()) {
                    if (g_app.settings.rss_feeds.empty()) g_app.settings.rss_feeds.push_back(rurl);
                    else g_app.settings.rss_feeds[0] = rurl;
                }

                int vd_idx = static_cast<int>(SendDlgItemMessageW(hwnd, ID_SET_VDCOUNT, CB_GETCURSEL, 0, 0));
                if (vd_idx >= 0 && vd_idx < 9) {
                    uint32_t new_cnt = static_cast<uint32_t>(vd_idx + 1);
                    if (new_cnt != g_app.settings.virtual_desktop_count) {
                        g_app.settings.virtual_desktop_count = new_cnt;
                        g_app.desktop_mgr.init(new_cnt);
                    }
                }

                g_app.settings.replace_start_button    = (IsDlgButtonChecked(hwnd, ID_SET_STARTBTN) == BST_CHECKED);
                g_app.settings.intercept_win_key       = (IsDlgButtonChecked(hwnd, ID_SET_WINKEY) == BST_CHECKED);
                g_app.settings.taskbar_plugins_enabled = (IsDlgButtonChecked(hwnd, ID_SET_PLUGINS) == BST_CHECKED);
                g_app.settings.rss_enabled             = (IsDlgButtonChecked(hwnd, ID_SET_RSSENABLE) == BST_CHECKED);
                g_app.settings.virtual_desktops_enabled= (IsDlgButtonChecked(hwnd, ID_SET_VDENABLE) == BST_CHECKED);
                g_app.settings.search_match_path       = (IsDlgButtonChecked(hwnd, ID_SET_MATCHPATH) == BST_CHECKED);
                g_app.settings.explorer_backspace_up   = (IsDlgButtonChecked(hwnd, ID_SET_BACKSPACE) == BST_CHECKED);
                g_app.settings.win11_center_menu       = (IsDlgButtonChecked(hwnd, ID_SET_WIN11CENTER) == BST_CHECKED);
                g_app.settings.dashboard_widgets_enabled = (IsDlgButtonChecked(hwnd, ID_SET_DASHWIDGETS) == BST_CHECKED);
                g_app.settings.double_esc_force_close  = (IsDlgButtonChecked(hwnd, ID_SET_DOUBLEESC) == BST_CHECKED);
                g_app.settings.double_esc_trusted_installer = (IsDlgButtonChecked(hwnd, ID_SET_DOUBLEESCTI) == BST_CHECKED);
                g_app.settings.independent_shell_mode  = (IsDlgButtonChecked(hwnd, ID_SET_INDEPSHELL) == BST_CHECKED);
                g_app.settings.independent_taskbar     = (IsDlgButtonChecked(hwnd, ID_SET_INDEPTB) == BST_CHECKED);
                g_app.settings.drag_to_create_widget   = (IsDlgButtonChecked(hwnd, ID_SET_DRAGWIDGET) == BST_CHECKED);
                g_app.settings.powertoys_enabled       = (IsDlgButtonChecked(hwnd, ID_SET_POWERTOYS) == BST_CHECKED);
                g_app.settings.powertoys_hotkeys       = (IsDlgButtonChecked(hwnd, ID_SET_PTHOTKEYS) == BST_CHECKED);
                g_app.settings.settings_dark_mode      = (IsDlgButtonChecked(hwnd, ID_SET_DARKSETTINGS) == BST_CHECKED);
                g_app.settings.start_button_open_on_mouse_up = (IsDlgButtonChecked(hwnd, ID_SET_MOUSEUP) == BST_CHECKED);
                g_app.settings.taskbar_button_labels   = (IsDlgButtonChecked(hwnd, ID_SET_TBLABELS) == BST_CHECKED);
                g_app.settings.taskbar_locked          = (IsDlgButtonChecked(hwnd, ID_SET_TBLOCK) == BST_CHECKED);
                g_app.settings.start_menu_x_virtual_groups = (IsDlgButtonChecked(hwnd, ID_SET_SMX_VGROUPS) == BST_CHECKED);
                g_app.settings.start_menu_x_one_click_launch = (IsDlgButtonChecked(hwnd, ID_SET_SMX_ONECLICK) == BST_CHECKED);
                g_app.settings.start_menu_x_fullscreen = (IsDlgButtonChecked(hwnd, ID_SET_SMX_FULLSCREEN) == BST_CHECKED);
                g_app.settings.start_menu_x_25_places  = (IsDlgButtonChecked(hwnd, ID_SET_SMX_25PLACES) == BST_CHECKED);

                openshell::settings_save_ini(g_app.settings_path, g_app.settings);
                g_app.right_places = openshell::build_default_system_places(g_app.settings);
                load_active_skin();
                OpenShellHook_UpdateOptions(g_app.settings.intercept_win_key, g_app.settings.explorer_backspace_up);
                OpenShellHook_SetDoubleEscForceClose(g_app.settings.double_esc_force_close, g_app.settings.double_esc_window_ms);
                openshell::shell_win32_apply_settings();
                openshell::powertoys_win32_sync_hotkeys();
                sync_start_button_position();
                reload_taskbar_plugins();
                openshell::dashboard_win32_set_widgets_enabled(g_app.settings.dashboard_widgets_enabled);
                if (g_app.settings.rss_enabled) trigger_rss_refresh();
                InvalidateRect(g_app.hwnd_startbtn, nullptr, TRUE);
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == ID_SET_CANCEL) { DestroyWindow(hwnd); return 0; }
            break;
        }
        case WM_DESTROY:
            g_app.hwnd_settings = nullptr;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void open_settings_window() {
    if (g_app.hwnd_settings && IsWindow(g_app.hwnd_settings)) {
        SetForegroundWindow(g_app.hwnd_settings);
        return;
    }
    g_app.hwnd_settings = CreateWindowExW(
        WS_EX_DLGMODALFRAME, kSettingsClass, L"UltraShell v6.2 Omni Settings (Dark UI + Start Menu X + PowerToys + Shell + MFT)",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 452, 640,
        nullptr, nullptr, g_app.hInst, nullptr);
}

/* --- Double-ESC Force Close Handler (Standard -> SeDebug -> TrustedInstaller / Service Broker) --- */

void handle_double_esc_force_close() {
    if (!g_app.settings.double_esc_force_close) return;

    /* If UltraShell's own overlay is open, dismiss it cleanly instead of killing a background app */
    if (openshell::omni_win32_dismiss_if_open()) return;
    if (openshell::powertoys_win32_is_overlay_visible()) {
        openshell::powertoys_win32_close_overlay();
        return;
    }
    if (openshell::powertoys_win32_is_hub_visible()) {
        openshell::powertoys_win32_hide_hub();
        return;
    }
    if (g_app.hwnd_menu && IsWindowVisible(g_app.hwnd_menu)) {
        ShowWindow(g_app.hwnd_menu, SW_HIDE);
        return;
    }
    if (openshell::dashboard_win32_is_visible()) {
        openshell::dashboard_win32_hide();
        return;
    }
    HWND fg = GetForegroundWindow();
    if (g_app.hwnd_settings && fg == g_app.hwnd_settings) {
        DestroyWindow(g_app.hwnd_settings);
        return;
    }

    auto res = openshell::force_close_window_win32(
        fg, g_app.settings.double_esc_trusted_installer, true);

    /* Surface concise status in tray tooltip/balloon */
    NOTIFYICONDATAW tip = g_app.nid;
    tip.uFlags = NIF_INFO;
    tip.dwInfoFlags = res.success ? NIIF_INFO : NIIF_WARNING;
    wcsncpy(tip.szInfoTitle, L"UltraShell Double-ESC Force Close", 63);
    tip.szInfoTitle[63] = L'\0';
    std::wstring info = utf8_to_wide(res.detail);
    wcsncpy(tip.szInfo, info.c_str(), 255);
    tip.szInfo[255] = L'\0';
    Shell_NotifyIconW(NIM_MODIFY, &tip);
}

/* --- Hidden Host Window --- */

LRESULT CALLBACK host_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g_app.wm_toggle && g_app.wm_toggle != 0) { toggle_menu(); return 0; }
    if (msg == g_app.wm_force_close && g_app.wm_force_close != 0) { handle_double_esc_force_close(); return 0; }
    if (msg == g_app.wm_taskbar_created && g_app.wm_taskbar_created != 0) {
        /* Open-Shell #2571: Automatic recovery when explorer.exe restarts */
        Shell_NotifyIconW(NIM_ADD, &g_app.nid);
        if (g_app.settings.customize_taskbar) {
            OpenShellHook_ApplyTaskbarStyle(OpenShellHook_FindPrimaryTaskbar(),
                true, g_app.settings.taskbar_opacity, g_app.settings.taskbar_color_rgb);
        }
        openshell::shell_win32_apply_settings();
        sync_start_button_position();
        sync_plugin_dock_position();
        return 0;
    }
    if (msg == 0x031D /* WM_CLIPBOARDUPDATE */) {
        openshell::omni_win32_handle_clipboard_update();
        return 0;
    }
    switch (msg) {
        case WM_HOTKEY:
            if (openshell::omni_win32_handle_hotkey(static_cast<int>(wp))) return 0;
            if (openshell::powertoys_win32_handle_hotkey(static_cast<int>(wp))) return 0;
            break;
        case WM_APP_CMD:
            if (wp == CMD_OPEN) position_and_show_menu();
            else if (wp == CMD_TOGGLE) toggle_menu();
            else if (wp == CMD_SETTINGS) open_settings_window();
            else if (wp == CMD_DASHBOARD) openshell::dashboard_win32_toggle();
            else if (wp == CMD_WIDGETS) openshell::dashboard_win32_set_widgets_enabled(!openshell::dashboard_win32_widgets_enabled());
            else if (wp == CMD_POWERTOYS) openshell::powertoys_win32_toggle_hub();
            else if (wp == CMD_SHELL) {
                g_app.settings.independent_shell_mode = !g_app.settings.independent_shell_mode;
                openshell::shell_win32_apply_settings();
                sync_start_button_position();
                sync_plugin_dock_position();
            } else if (wp == CMD_RELOAD) {
                g_app.programs_root = openshell::load_win32_start_menu_programs();
                load_active_skin();
                reload_taskbar_plugins();
            } else if (wp == CMD_EXIT) PostQuitMessage(0);
            return 0;
        case WM_APP_INDEX_DONE:
            if (g_app.hwnd_menu && IsWindowVisible(g_app.hwnd_menu)) run_live_search(g_app.search_query);
            return 0;
        case WM_APP_RSS_DONE:
            if (g_app.hwnd_menu && IsWindowVisible(g_app.hwnd_menu)) InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
            if (g_app.hwnd_plugindock && IsWindowVisible(g_app.hwnd_plugindock)) InvalidateRect(g_app.hwnd_plugindock, nullptr, FALSE);
            openshell::dashboard_win32_tick();
            openshell::shell_win32_repaint();
            return 0;
        case WM_APP_TRAY:
            if (lp == WM_LBUTTONUP) toggle_menu();
            else if (lp == WM_RBUTTONUP) show_startbtn_context_menu(hwnd);
            return 0;
        case WM_TIMER:
            if (wp == TIMER_STARTBTN_SYNC) {
                sync_start_button_position();
                sync_plugin_dock_position();
            } else if (wp == TIMER_PLUGIN_TICK) {
                if (g_app.power_timer.is_active()) {
                    std::string exp_verb;
                    if (g_app.power_timer.tick_one_second(exp_verb)) {
                        g_app.power_timer.cancel_timer();
                        compute_layout();
                        execute_power_action(exp_verb);
                    }
                    if (g_app.hwnd_menu && IsWindowVisible(g_app.hwnd_menu)) {
                        InvalidateRect(g_app.hwnd_menu, &g_app.rc_smx_timer_badge, FALSE);
                    }
                }
                g_app.plugin_mgr.tick_all();
                openshell::dashboard_win32_tick();
                openshell::shell_win32_tick();
                openshell::omni_win32_tick();
            } else if (wp == TIMER_RSS_ROTATE) {
                openshell::ScopedLock lk(g_app.rss_mtx);
                if (g_app.rss_items.size() > 1) {
                    g_app.rss_display_idx = (g_app.rss_display_idx + 1) % g_app.rss_items.size();
                    if (g_app.hwnd_menu && IsWindowVisible(g_app.hwnd_menu) &&
                        g_app.settings.menu_style == openshell::MenuStyle::Win8Metro) {
                        InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
                    }
                }
            }
            return 0;
        case WM_DESTROY:
            openshell::power_win32_shutdown();
            openshell::omni_win32_shutdown();
            openshell::powertoys_win32_shutdown();
            openshell::shell_win32_shutdown();
            openshell::dashboard_win32_shutdown();
            g_app.desktop_mgr.restore_all_windows();
            Shell_NotifyIconW(NIM_DELETE, &g_app.nid);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* Dashboard Host Callback Adapters */
uint32_t dash_cb_active_desktop(void*) { return g_app.desktop_mgr.active_desktop(); }
uint32_t dash_cb_desktop_count(void*)  { return g_app.desktop_mgr.desktop_count(); }
std::string dash_cb_desktop_name(void*, uint32_t idx) { return g_app.desktop_mgr.desktop_name(idx); }
void dash_cb_switch_desktop(void*, uint32_t idx) { host_cb_switch_desktop(nullptr, idx); }
void dash_cb_open_mft(void*, const char* q) { position_and_show_menu(q); }
void dash_cb_launch(void*, const char* t, bool a) { if (t && *t) launch_target(t, a, false); }
void dash_cb_settings(void*) { open_settings_window(); }
void dash_cb_mft_stats(void*, uint64_t* f, uint64_t* d) { host_cb_mft_stats(nullptr, f, d); }
std::vector<openshell::RssItem> dash_cb_rss_items(void*) {
    openshell::ScopedLock lk(g_app.rss_mtx);
    return g_app.rss_items;
}
void dash_cb_widgets_toggled(void*, bool enabled) {
    g_app.settings.dashboard_widgets_enabled = enabled;
    openshell::settings_save_ini(g_app.settings_path, g_app.settings);
}

/* Independent Shell & Pinned Taskbar Host Callback Adapters */
void shell_cb_save_settings(void*) { openshell::settings_save_ini(g_app.settings_path, g_app.settings); }
void shell_cb_toggle_menu(void*) { toggle_menu(); }
void shell_cb_open_start_ctx(void*, int, int) { show_startbtn_context_menu(g_app.hwnd_host); }
void shell_cb_toggle_dashboard(void*) { openshell::dashboard_win32_toggle(); }
void shell_cb_toggle_widgets(void*) {
    openshell::dashboard_win32_set_widgets_enabled(!openshell::dashboard_win32_widgets_enabled());
}
void shell_cb_toggle_powertoys(void*) { openshell::powertoys_win32_toggle_hub(); }
void shell_cb_force_close(void*, HWND target) {
    openshell::force_close_window_win32(target, g_app.settings.double_esc_trusted_installer, true);
}

/* PowerToys Host Callback Adapters */
void pt_cb_pin_taskbar(void*, const char* target) {
    if (target && *target) openshell::shell_win32_pin_app(target);
}
void pt_cb_notify(void*, const char* title, const char* body) {
    NOTIFYICONDATAW tip = g_app.nid;
    tip.uFlags = NIF_INFO;
    tip.dwInfoFlags = NIIF_INFO;
    std::wstring wt = utf8_to_wide(title ? title : "UltraShell PowerToys");
    std::wstring wb = utf8_to_wide(body ? body : "");
    wcsncpy(tip.szInfoTitle, wt.c_str(), 63); tip.szInfoTitle[63] = L'\0';
    wcsncpy(tip.szInfo, wb.c_str(), 255); tip.szInfo[255] = L'\0';
    Shell_NotifyIconW(NIM_MODIFY, &tip);
}
bool pt_cb_remove_widget(void*, HWND w) {
    return openshell::dashboard_win32_remove_widget_by_hwnd(w);
}

/* Omni v6.0 Host Callback Adapters */
void omni_cb_apply_preset(void*, openshell::WorkspacePreset preset) {
    openshell::apply_workspace_preset(g_app.settings, preset);
    openshell::settings_save_ini(g_app.settings_path, g_app.settings);
    load_active_skin();
    openshell::shell_win32_apply_settings();
    openshell::dashboard_win32_set_widgets_enabled(g_app.settings.dashboard_widgets_enabled);
    sync_start_button_position();
    pt_cb_notify(nullptr, "UltraShell Workspace Mode",
        (std::string("Activated ") + openshell::workspace_preset_name(preset) + " preset.").c_str());
}
void omni_cb_reload_all(void*) {
    openshell::settings_load_ini(g_app.settings_path, g_app.settings);
    load_active_skin();
    openshell::shell_win32_apply_settings();
    reload_taskbar_plugins();
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR lpCmdLine, int) {
    g_app.hInst = hInstance;

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(lpCmdLine ? lpCmdLine : L"", &argc);
    WPARAM forward_cmd = 0;
    bool show_help = false;
    bool open_on_start = false;
    bool open_settings_on_start = false;
    bool open_dashboard_on_start = false;
    bool open_powertoys_on_start = false;
    bool start_grab_on_start = false;
    bool start_color_on_start = false;
    bool start_zones_on_start = false;
    bool start_ruler_on_start = false;
    bool open_palette_on_start = false;
    std::string palette_initial_q;
    bool open_storage_on_start = false;
    bool open_dupes_on_start = false;
    bool open_clip_on_start = false;
    bool open_kill_on_start = false;
    bool start_snip_on_start = false;
    bool open_rename_on_start = false;
    bool open_hosts_on_start = false;
    bool open_landrop_on_start = false;
    bool open_quickset_on_start = false;
    bool open_taskview_on_start = false;
    bool open_powerdlg_on_start = false;
    bool open_powerfly_on_start = false;
    bool arm_emerg_on_start = false;
    bool cli_uefi_now = false;
    bool cli_safemode_now = false;
    bool cli_emerg_off = false;
    bool cli_emerg_reboot = false;
    bool cli_confirm_emerg = false;
    bool cli_skip_flush = false;
    std::string preset_on_start;
    bool show_widgets_on_start = false;
    bool force_shell_mode = false;
    bool force_taskbar_mode = false;
    bool demo_drag_hud = false;
    bool install_user_shell = false;
    bool restore_explorer_shell = false;
    bool no_start_btn = false;
    int  initial_desktop = -1;

    for (int i = 0; i < argc; ++i) {
        if (_wcsicmp(argv[i], L"-help") == 0 || _wcsicmp(argv[i], L"--help") == 0 ||
            _wcsicmp(argv[i], L"/?") == 0 || _wcsicmp(argv[i], L"-h") == 0) { show_help = true; }
        else if (_wcsicmp(argv[i], L"-open") == 0)      { forward_cmd = CMD_OPEN; open_on_start = true; }
        else if (_wcsicmp(argv[i], L"-toggle") == 0)    { forward_cmd = CMD_TOGGLE; open_on_start = true; }
        else if (_wcsicmp(argv[i], L"-settings") == 0)  { forward_cmd = CMD_SETTINGS; open_settings_on_start = true; }
        else if (_wcsicmp(argv[i], L"-dashboard") == 0) { forward_cmd = CMD_DASHBOARD; open_dashboard_on_start = true; }
        else if (_wcsicmp(argv[i], L"-powertoys") == 0) { forward_cmd = CMD_POWERTOYS; open_powertoys_on_start = true; }
        else if (_wcsicmp(argv[i], L"-grab") == 0)      { start_grab_on_start = true; }
        else if (_wcsicmp(argv[i], L"-colorpicker") == 0) { start_color_on_start = true; }
        else if (_wcsicmp(argv[i], L"-fancyzones") == 0)  { start_zones_on_start = true; }
        else if (_wcsicmp(argv[i], L"-ruler") == 0)       { start_ruler_on_start = true; }
        else if (_wcsicmp(argv[i], L"-palette") == 0)     { open_palette_on_start = true; }
        else if (_wcsicmp(argv[i], L"-palette-q") == 0 && i + 1 < argc) {
            open_palette_on_start = true;
            palette_initial_q = wide_to_utf8(argv[++i]);
        }
        else if (_wcsicmp(argv[i], L"-storage") == 0)       { open_storage_on_start = true; }
        else if (_wcsicmp(argv[i], L"-dupes") == 0)         { open_dupes_on_start = true; }
        else if (_wcsicmp(argv[i], L"-clipboard") == 0)     { open_clip_on_start = true; }
        else if (_wcsicmp(argv[i], L"-ultrakill") == 0)     { open_kill_on_start = true; }
        else if (_wcsicmp(argv[i], L"-snip") == 0)          { start_snip_on_start = true; }
        else if (_wcsicmp(argv[i], L"-rename") == 0)        { open_rename_on_start = true; }
        else if (_wcsicmp(argv[i], L"-hosts") == 0)         { open_hosts_on_start = true; }
        else if (_wcsicmp(argv[i], L"-landrop") == 0)       { open_landrop_on_start = true; }
        else if (_wcsicmp(argv[i], L"-quicksettings") == 0) { open_quickset_on_start = true; }
        else if (_wcsicmp(argv[i], L"-taskview") == 0)      { open_taskview_on_start = true; }
        else if (_wcsicmp(argv[i], L"-powerdialog") == 0 || _wcsicmp(argv[i], L"-advanced-startup") == 0) {
            open_powerdlg_on_start = true;
        }
        else if (_wcsicmp(argv[i], L"-powerdialog-armed") == 0) {
            open_powerdlg_on_start = true;
            arm_emerg_on_start = true;
        }
        else if (_wcsicmp(argv[i], L"-powermenu") == 0)       { open_powerfly_on_start = true; }
        else if (_wcsicmp(argv[i], L"-uefi") == 0)            { cli_uefi_now = true; }
        else if (_wcsicmp(argv[i], L"-safemode") == 0)        { cli_safemode_now = true; }
        else if (_wcsicmp(argv[i], L"-emergency-off") == 0)   { cli_emerg_off = true; }
        else if (_wcsicmp(argv[i], L"-emergency-reboot") == 0){ cli_emerg_reboot = true; }
        else if (_wcsicmp(argv[i], L"--confirm-emergency") == 0){ cli_confirm_emerg = true; }
        else if (_wcsicmp(argv[i], L"--no-flush") == 0)       { cli_skip_flush = true; }
        else if (_wcsicmp(argv[i], L"-preset") == 0 && i + 1 < argc) {
            preset_on_start = wide_to_utf8(argv[++i]);
        }
        else if (_wcsicmp(argv[i], L"-widgets") == 0)   { forward_cmd = CMD_WIDGETS; show_widgets_on_start = true; }
        else if (_wcsicmp(argv[i], L"-shell") == 0)     { forward_cmd = CMD_SHELL; force_shell_mode = true; show_widgets_on_start = true; }
        else if (_wcsicmp(argv[i], L"-taskbar") == 0)   { force_taskbar_mode = true; }
        else if (_wcsicmp(argv[i], L"-demo-drag") == 0) { demo_drag_hud = true; }
        else if (_wcsicmp(argv[i], L"-install-shell") == 0)    { install_user_shell = true; }
        else if (_wcsicmp(argv[i], L"-restore-explorer") == 0) { restore_explorer_shell = true; }
        else if (_wcsicmp(argv[i], L"-desktop") == 0 && i + 1 < argc) {
            initial_desktop = _wtoi(argv[++i]) - 1;
        }
        else if (_wcsicmp(argv[i], L"-reload") == 0)    { forward_cmd = CMD_RELOAD; }
        else if (_wcsicmp(argv[i], L"-exit") == 0)      { forward_cmd = CMD_EXIT; }
        else if (_wcsicmp(argv[i], L"-nostartbutton") == 0) { no_start_btn = true; }
    }
    if (argv) LocalFree(argv);

    if (show_help) {
        /* Open-Shell #1681 / #438: Complete command-line reference */
        MessageBoxW(nullptr,
            L"UltraShell v6.1 Omni Command-Line Reference\n"
            L"Zero-Dependency C17/C++20 Shell, XP Power Suite, $MFT Superpowers & PowerToys\n\n"
            L"  -open / -toggle     Open or toggle the Start Menu\n"
            L"  -powerdialog        Open XP Turn Off, Advanced Startup & Direct Mobo Power Dialog\n"
            L"  -powermenu          Open Glossy XP-Icon Power Menu Flyout\n"
            L"  -uefi / -safemode   Reboot straight to UEFI/BIOS or Safe Mode\n"
            L"  -emergency-off --confirm-emergency     Direct Kernel HAL / ACPI S5 Cut\n"
            L"  -emergency-reboot --confirm-emergency  Direct Kernel HAL / FADT 0xCF9 Reset\n"
            L"  -palette            Open Omni Command Palette (Alt+Space)\n"
            L"  -storage / -dupes   Open $MFT Disk Space Treemap or SHA-256 Duplicate Finder\n"
            L"  -clipboard / -ultrakill / -snip / -rename / -hosts / -landrop\n"
            L"  -quicksettings / -taskview / -preset <mode>\n"
            L"  -settings / -dashboard / -widgets / -desktop <1-9>\n"
            L"  -shell / -taskbar / -powertoys / -grab / -colorpicker / -fancyzones / -ruler\n"
            L"  -install-shell / -restore-explorer / -reload / -exit / -help",
            L"UltraShell v6.1 Omni Help", MB_ICONINFORMATION | MB_OK);
        return 0;
    }

    if (cli_uefi_now) {
        openshell::execute_power_verb_win32("power:adv_uefi");
        return 0;
    }
    if (cli_safemode_now) {
        openshell::execute_power_verb_win32("power:adv_safemode");
        return 0;
    }
    if (cli_emerg_off || cli_emerg_reboot) {
        if (!cli_confirm_emerg) {
            MessageBoxW(nullptr,
                L"Emergency Direct Motherboard Power requires explicit --confirm-emergency flag (or use -powerdialog and check ARM).",
                L"UltraShell Emergency Power Safety Lock", MB_ICONWARNING | MB_OK);
            return 1;
        }
        uint8_t fl = openshell::OS_EMERG_FLAG_ALLOW_SVC_IPC |
                     (cli_skip_flush ? openshell::OS_EMERG_FLAG_SKIP_DISK_FLUSH : 0U);
        auto act = cli_emerg_reboot
            ? openshell::EmergencyPowerAction::HardResetMobo
            : openshell::EmergencyPowerAction::PowerOffAcpiS5;
        auto res = openshell::execute_emergency_motherboard_power_win32(act, fl);
        return res.success ? 0 : 1;
    }

    if (install_user_shell) {
        wchar_t self_path[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, self_path, MAX_PATH);
        bool ok = openshell::shell_win32_register_user_shell(wide_to_utf8(self_path));
        MessageBoxW(nullptr,
            ok ? L"UltraShell registered as your per-user Windows Shell (HKCU\\...\\Winlogon\\Shell).\nRun with -restore-explorer anytime to restore explorer.exe."
               : L"Failed to update per-user Winlogon Shell registry key.",
            L"UltraShell Independent Shell", ok ? MB_ICONINFORMATION : MB_ICONERROR);
        return ok ? 0 : 1;
    }
    if (restore_explorer_shell) {
        bool ok = openshell::shell_win32_restore_explorer_shell();
        MessageBoxW(nullptr,
            ok ? L"Restored default Windows Explorer shell (removed HKCU Winlogon\\Shell override)."
               : L"Failed to restore default Windows Explorer shell.",
            L"UltraShell Independent Shell", ok ? MB_ICONINFORMATION : MB_ICONERROR);
        return ok ? 0 : 1;
    }

    HANDLE hMutex = CreateMutexW(nullptr, TRUE, kMutexName);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(kHostClass, nullptr);
        if (existing) PostMessageW(existing, WM_APP_CMD, forward_cmd ? forward_cmd : CMD_TOGGLE, 0);
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }
    if (forward_cmd == CMD_EXIT) {
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES };
    InitCommonControlsEx(&icc);

    g_app.settings_path = openshell::settings_default_path_win32();
    g_app.ranks_path = g_app.settings_path + ".ranks";
    g_app.rss_cache_path = g_app.settings_path + ".rss";
    g_app.smx_ini_path = g_app.settings_path + ".smx";
    openshell::settings_load_ini(g_app.settings_path, g_app.settings);
    if (!preset_on_start.empty()) {
        openshell::WorkspacePreset wp{};
        if (openshell::workspace_preset_from_str(preset_on_start, wp)) {
            openshell::apply_workspace_preset(g_app.settings, wp);
        }
    }
    if (no_start_btn) g_app.settings.replace_start_button = false;
    if (force_shell_mode) {
        g_app.settings.independent_shell_mode = true;
        g_app.settings.independent_taskbar    = true;
    }
    if (force_taskbar_mode) {
        g_app.settings.independent_taskbar = true;
    }
    bool single_window_preview = (open_on_start || open_settings_on_start || open_dashboard_on_start ||
                                  open_powertoys_on_start || start_zones_on_start || start_color_on_start ||
                                  start_grab_on_start || start_ruler_on_start || open_palette_on_start ||
                                  open_storage_on_start || open_dupes_on_start || open_clip_on_start ||
                                  open_kill_on_start || start_snip_on_start || open_rename_on_start ||
                                  open_hosts_on_start || open_landrop_on_start || open_quickset_on_start ||
                                  open_taskview_on_start || open_powerdlg_on_start || open_powerfly_on_start);
    if (!force_shell_mode && !force_taskbar_mode && single_window_preview) {
        g_app.settings.independent_shell_mode = false;
        g_app.settings.independent_taskbar    = false;
    }
    g_app.ranks.load_ini(g_app.ranks_path);
    g_app.virtual_groups.load_ini(g_app.smx_ini_path);
    g_app.one_click_store.load_ini(g_app.smx_ini_path);
    g_app.desktop_mgr.init(g_app.settings.virtual_desktop_count);
    if (initial_desktop >= 0 && static_cast<uint32_t>(initial_desktop) < g_app.desktop_mgr.desktop_count()) {
        g_app.desktop_mgr.switch_to(static_cast<uint32_t>(initial_desktop));
    }
    ensure_rss_fallback_items();

    load_active_skin();
    g_app.programs_root = openshell::load_win32_start_menu_programs();
    g_app.right_places = openshell::build_default_system_places(g_app.settings);
    g_app.power_actions = openshell::build_power_actions();
    g_app.wm_toggle = RegisterWindowMessageW(OS_WM_TOGGLE_MENU_NAMEW);
    g_app.wm_force_close = RegisterWindowMessageW(OS_WM_FORCE_CLOSE_NAMEW);
    g_app.wm_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);

    wc.lpfnWndProc = host_wnd_proc;        wc.lpszClassName = kHostClass;     RegisterClassExW(&wc);
    wc.lpfnWndProc = menu_wnd_proc;        wc.lpszClassName = kMenuClass;     wc.style = CS_DROPSHADOW; RegisterClassExW(&wc);
    wc.lpfnWndProc = startbtn_wnd_proc;    wc.lpszClassName = kStartBtnClass; wc.style = 0; RegisterClassExW(&wc);
    wc.lpfnWndProc = plugindock_wnd_proc;  wc.lpszClassName = kPluginDockCls; wc.style = 0; RegisterClassExW(&wc);
    wc.lpfnWndProc = settings_wnd_proc;    wc.lpszClassName = kSettingsClass; wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1); RegisterClassExW(&wc);

    g_app.hwnd_host = CreateWindowExW(0, kHostClass, L"UltraShellHost", 0, 0, 0, 0, 0, nullptr, nullptr, hInstance, nullptr);

    g_app.nid.cbSize = sizeof(g_app.nid);
    g_app.nid.hWnd = g_app.hwnd_host;
    g_app.nid.uID = 1;
    g_app.nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_app.nid.uCallbackMessage = WM_APP_TRAY;
    g_app.nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy(g_app.nid.szTip, L"UltraShell v6.0 Omni (Palette + Treemap + Rescue + PowerToys + MFT)");
    Shell_NotifyIconW(NIM_ADD, &g_app.nid);

    /* Initialize Tesla / OpenDeck Dashboard & Per-Desktop Widgets subsystem */
    openshell::DashboardHostCallbacks dcb{};
    dcb.ctx                = &g_app;
    dcb.get_active_desktop = dash_cb_active_desktop;
    dcb.get_desktop_count  = dash_cb_desktop_count;
    dcb.get_desktop_name   = dash_cb_desktop_name;
    dcb.switch_desktop     = dash_cb_switch_desktop;
    dcb.open_mft_search    = dash_cb_open_mft;
    dcb.launch_target      = dash_cb_launch;
    dcb.open_settings      = dash_cb_settings;
    dcb.get_mft_stats      = dash_cb_mft_stats;
    dcb.get_rss_items      = dash_cb_rss_items;
    dcb.on_widgets_toggled = dash_cb_widgets_toggled;
    std::string dash_ini = g_app.settings_path + ".dashboard";
    bool widgets_on = show_widgets_on_start ||
        (g_app.settings.dashboard_widgets_enabled && !single_window_preview);
    openshell::dashboard_win32_init(hInstance, g_app.hwnd_host, dash_ini, dcb, widgets_on);

    /* Initialize Independent Watermark-Free Desktop Shell & Pinned Taskbar subsystem */
    openshell::ShellHostCallbacks scb{};
    scb.ctx                = &g_app;
    scb.settings           = &g_app.settings;
    scb.plugin_mgr         = &g_app.plugin_mgr;
    scb.save_settings      = shell_cb_save_settings;
    scb.toggle_menu        = shell_cb_toggle_menu;
    scb.open_start_context = shell_cb_open_start_ctx;
    scb.launch_target      = dash_cb_launch;
    scb.open_settings      = dash_cb_settings;
    scb.toggle_dashboard   = shell_cb_toggle_dashboard;
    scb.toggle_widgets     = shell_cb_toggle_widgets;
    scb.toggle_powertoys   = shell_cb_toggle_powertoys;
    scb.get_active_desktop = dash_cb_active_desktop;
    scb.get_desktop_count  = dash_cb_desktop_count;
    scb.get_desktop_name   = dash_cb_desktop_name;
    scb.switch_desktop     = dash_cb_switch_desktop;
    scb.force_close_hwnd   = shell_cb_force_close;
    openshell::shell_win32_init(hInstance, g_app.hwnd_host, scb);

    /* Initialize UltraShell PowerToys Suite */
    openshell::PowerToysHostCallbacks ptcb{};
    ptcb.ctx                = &g_app;
    ptcb.settings           = &g_app.settings;
    ptcb.save_settings      = shell_cb_save_settings;
    ptcb.pin_to_taskbar     = pt_cb_pin_taskbar;
    ptcb.force_close_hwnd   = shell_cb_force_close;
    ptcb.show_notification  = pt_cb_notify;
    ptcb.remove_widget_hwnd = pt_cb_remove_widget;
    openshell::powertoys_win32_init(hInstance, g_app.hwnd_host, ptcb);

    /* Initialize UltraShell v6.0 Omni Launcher, Storage Treemap, Rescue Suite & Quick Settings */
    openshell::OmniHostCallbacks omcb{};
    omcb.ctx                = &g_app;
    omcb.settings           = &g_app.settings;
    omcb.mft_index          = &g_app.local_index;
    omcb.ranks              = &g_app.ranks;
    omcb.activity_log       = &g_app.activity_log;
    omcb.settings_path      = g_app.settings_path;
    omcb.save_settings      = shell_cb_save_settings;
    omcb.apply_preset       = omni_cb_apply_preset;
    omcb.launch_target      = dash_cb_launch;
    omcb.open_settings      = dash_cb_settings;
    omcb.open_dashboard     = shell_cb_toggle_dashboard;
    omcb.open_powertoys     = shell_cb_toggle_powertoys;
    omcb.reload_all         = omni_cb_reload_all;
    omcb.notify             = pt_cb_notify;
    omcb.get_active_desktop = dash_cb_active_desktop;
    omcb.get_desktop_count  = dash_cb_desktop_count;
    omcb.get_desktop_name   = dash_cb_desktop_name;
    omcb.switch_desktop     = dash_cb_switch_desktop;
    openshell::omni_win32_init(hInstance, g_app.hwnd_host, omcb);

    /* Initialize XP Power Icons, Power Flyout & Direct Motherboard Emergency Dialog */
    openshell::PowerUiCallbacks pwcb{};
    pwcb.ctx = &g_app;
    pwcb.on_power_verb = [](void*, const char* verb) {
        if (verb && *verb) launch_target(verb, false, false);
    };
    openshell::power_win32_init(hInstance, g_app.hwnd_host, pwcb);

    compute_layout();
    g_app.hwnd_menu = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kMenuClass, L"UltraShell Start Menu",
        WS_POPUP, 0, 0, g_app.menu_w, g_app.menu_h, g_app.hwnd_host, nullptr, hInstance, nullptr);
    g_app.hwnd_startbtn = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kStartBtnClass, L"Start",
        WS_POPUP, 0, 0, 44, 40, g_app.hwnd_host, nullptr, hInstance, nullptr);
    g_app.hwnd_plugindock = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kPluginDockCls, L"UltraShellPluginDock",
        WS_POPUP, 0, 0, 240, 40, g_app.hwnd_host, nullptr, hInstance, nullptr);

    reload_taskbar_plugins();
    openshell::shell_win32_apply_settings();
    if (demo_drag_hud) {
        openshell::shell_win32_set_demo_drag_rect(true, 818, 175, 1228, 395);
    }
    sync_start_button_position();
    sync_plugin_dock_position();
    SetTimer(g_app.hwnd_host, TIMER_STARTBTN_SYNC, 1500, nullptr);
    SetTimer(g_app.hwnd_host, TIMER_PLUGIN_TICK, 1000, nullptr);
    SetTimer(g_app.hwnd_host, TIMER_RSS_ROTATE, 8000, nullptr);

    OpenShellHook_Install(g_app.hwnd_host, g_app.settings.intercept_win_key, g_app.settings.explorer_backspace_up);
    OpenShellHook_SetDoubleEscForceClose(g_app.settings.double_esc_force_close, g_app.settings.double_esc_window_ms);
    if (g_app.settings.customize_taskbar) {
        OpenShellHook_ApplyTaskbarStyle(OpenShellHook_FindPrimaryTaskbar(),
            true, g_app.settings.taskbar_opacity, g_app.settings.taskbar_color_rgb);
    }

    trigger_background_index();
    if (g_app.settings.rss_enabled) trigger_rss_refresh();

    if (widgets_on) openshell::dashboard_win32_sync_desktop_widgets();
    if (open_powerdlg_on_start) openshell::power_win32_show_dialog(false, arm_emerg_on_start);
    else if (open_powerfly_on_start) openshell::power_win32_show_flyout(460, 560);
    else if (open_palette_on_start) openshell::omni_win32_toggle_palette(palette_initial_q.empty() ? nullptr : palette_initial_q.c_str());
    else if (open_storage_on_start) openshell::omni_win32_show_storage_radar("");
    else if (open_dupes_on_start) openshell::omni_win32_show_dupe_finder();
    else if (open_clip_on_start) openshell::omni_win32_show_clipboard();
    else if (open_kill_on_start) openshell::omni_win32_show_ultrakill();
    else if (start_snip_on_start) openshell::omni_win32_start_snip_annotate();
    else if (open_rename_on_start) openshell::omni_win32_show_bulk_rename();
    else if (open_hosts_on_start) openshell::omni_win32_show_hosts_editor();
    else if (open_landrop_on_start) openshell::omni_win32_show_landrop();
    else if (open_quickset_on_start) openshell::omni_win32_show_quick_settings();
    else if (open_taskview_on_start) openshell::omni_win32_show_task_view();
    else if (open_powertoys_on_start) openshell::powertoys_win32_show_hub();
    else if (start_grab_on_start) openshell::powertoys_win32_start_grab_remove();
    else if (start_color_on_start) openshell::powertoys_win32_start_color_picker();
    else if (start_zones_on_start) openshell::powertoys_win32_start_fancyzones();
    else if (start_ruler_on_start) openshell::powertoys_win32_start_ruler();
    else if (open_dashboard_on_start) openshell::dashboard_win32_show();
    else if (open_settings_on_start) open_settings_window();
    else if (open_on_start) position_and_show_menu();

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (g_app.hwnd_settings && IsDialogMessageW(g_app.hwnd_settings, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    openshell::power_win32_shutdown();
    openshell::omni_win32_shutdown();
    openshell::powertoys_win32_shutdown();
    openshell::shell_win32_shutdown();
    openshell::dashboard_win32_shutdown();
    g_app.desktop_mgr.restore_all_windows();
    g_app.plugin_mgr.unload_all();
    OpenShellHook_Uninstall();
    if (g_app.bg_bitmap) DeleteObject(g_app.bg_bitmap);
    if (g_app.font_main) DeleteObject(g_app.font_main);
    if (g_app.font_bold) DeleteObject(g_app.font_bold);
    if (g_app.font_title) DeleteObject(g_app.font_title);
    if (g_app.font_metro_big) DeleteObject(g_app.font_metro_big);
    if (g_app.font_small) DeleteObject(g_app.font_small);
    if (g_app.brush_search) DeleteObject(g_app.brush_search);
    if (g_app.brush_dark_bg) DeleteObject(g_app.brush_dark_bg);
    if (g_app.brush_dark_edit) DeleteObject(g_app.brush_dark_edit);
    if (hMutex) CloseHandle(hMutex);
    return 0;
}

#endif /* _WIN32 */
