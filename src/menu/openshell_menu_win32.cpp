/*
 * Open-Shell Zero-Dependency Reimplementation
 * OpenShellMenu.exe — Native Win32 Start Menu, Start Button, Settings UI & MFT Search Host
 *
 * Pure C++20 + stock Win32 APIs (zero ATL, zero WTL, zero MFC, zero third-party libs).
 * Integrates direct local NTFS $MFT instant search (via OpenShellMftSvc Named Pipe,
 * direct elevated raw $MFT / USN read, or fast FindFirstFileExW fallback).
 */
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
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
#include "openshell/search_query.hpp"
#include "openshell/settings.hpp"
#include "openshell/skin.hpp"

namespace {

constexpr const wchar_t* kMutexName      = L"Local\\OpenShellZero_SingleInstance";
constexpr const wchar_t* kHostClass      = L"OpenShellZero_Host";
constexpr const wchar_t* kMenuClass      = L"OpenShellZero_Menu";
constexpr const wchar_t* kStartBtnClass  = L"OpenShellZero_StartBtn";
constexpr const wchar_t* kSettingsClass  = L"OpenShellZero_Settings";

constexpr UINT WM_APP_TRAY       = WM_APP + 10;
constexpr UINT WM_APP_CMD        = WM_APP + 11;
constexpr UINT WM_APP_INDEX_DONE = WM_APP + 12;

constexpr WPARAM CMD_OPEN     = 1;
constexpr WPARAM CMD_TOGGLE   = 2;
constexpr WPARAM CMD_SETTINGS = 3;
constexpr WPARAM CMD_RELOAD   = 4;
constexpr WPARAM CMD_EXIT     = 5;

constexpr int IDC_SEARCH_EDIT = 1001;
constexpr UINT_PTR TIMER_STARTBTN_SYNC = 1;
constexpr UINT_PTR TIMER_SEARCH_DEBOUNCE = 2;

/* Settings dialog control IDs */
constexpr int ID_SET_STYLE       = 2001;
constexpr int ID_SET_SKIN        = 2002;
constexpr int ID_SET_SEARCHMODE  = 2003;
constexpr int ID_SET_MATCHPATH   = 2004;
constexpr int ID_SET_HIDDEN      = 2005;
constexpr int ID_SET_STARTBTN    = 2006;
constexpr int ID_SET_WINKEY      = 2007;
constexpr int ID_SET_TASKBAR     = 2008;
constexpr int ID_SET_BACKSPACE   = 2009;
constexpr int ID_SET_REINDEX     = 2010;
constexpr int ID_SET_INSTALLSVC  = 2011;
constexpr int ID_SET_OK          = 2012;
constexpr int ID_SET_CANCEL      = 2013;
constexpr int ID_SET_STATUS      = 2014;

/* Dynamic power/DWM function pointers (keeps XP SP3 -> Win11 compatibility) */
using PFN_SetSuspendState = BOOLEAN (WINAPI*)(BOOLEAN, BOOLEAN, BOOLEAN);
using PFN_DwmSetWindowAttribute = HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD);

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

/* Visual row in the left pane (either Program, Folder, All Programs toggle, or Search Hit) */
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
};

struct AppState {
    HINSTANCE hInst = nullptr;
    HWND hwnd_host = nullptr;
    HWND hwnd_menu = nullptr;
    HWND hwnd_search = nullptr;
    HWND hwnd_startbtn = nullptr;
    HWND hwnd_settings = nullptr;
    UINT wm_toggle = 0;

    openshell::OpenShellSettings settings;
    openshell::SkinDefinition    skin;
    openshell::RankStore         ranks;
    std::string                  settings_path;
    std::string                  ranks_path;

    openshell::MenuEntry              programs_root;
    std::vector<openshell::MenuEntry> right_places;
    std::vector<openshell::MenuEntry> power_actions;

    /* Local in-process MFT/FS index (used when OpenShellMftSvc pipe is unavailable) */
    openshell::MftIndex local_index;
    std::string         active_search_backend = "Initializing...";
    volatile LONG       indexing_active = 0;
    bool                service_available = false;

    /* Interactive menu state */
    bool showing_all_programs = false;
    std::string search_query;
    std::string search_status_line;
    std::vector<openshell::SearchHit> search_hits;
    std::vector<LeftRow> left_rows;
    int scroll_offset = 0;
    int hover_left = -1;
    int selected_left = 0;
    int hover_right = -1;
    bool hover_shutdown = false;
    bool hover_shutdown_arrow = false;
    bool startbtn_hover = false;
    bool startbtn_pressed = false;

    /* Layout rects (client coordinates of hwnd_menu) */
    int menu_w = 460;
    int menu_h = 540;
    RECT rc_left{};
    RECT rc_right{};
    RECT rc_search_box{};
    RECT rc_status{};
    RECT rc_shutdown_main{};
    RECT rc_shutdown_arrow{};

    /* GDI fonts */
    HFONT font_main = nullptr;
    HFONT font_bold = nullptr;
    HFONT font_small = nullptr;
    HBRUSH brush_search = nullptr;

    NOTIFYICONDATAW nid{};
    WNDPROC orig_search_proc = nullptr;
};

AppState g_app;

void rebuild_fonts() {
    if (g_app.font_main) DeleteObject(g_app.font_main);
    if (g_app.font_bold) DeleteObject(g_app.font_bold);
    if (g_app.font_small) DeleteObject(g_app.font_small);
    if (g_app.brush_search) DeleteObject(g_app.brush_search);

    std::wstring face = utf8_to_wide(g_app.skin.main_font.family);
    if (face.empty()) face = L"Segoe UI";
    int pt = g_app.skin.main_font.size_pt > 0 ? g_app.skin.main_font.size_pt : 9;
    HDC hdc = GetDC(nullptr);
    int dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
    if (hdc) ReleaseDC(nullptr, hdc);

    int h_main = -MulDiv(pt, dpi, 72);
    int h_small = -MulDiv(std::max(7, pt - 1), dpi, 72);

    g_app.font_main = CreateFontW(h_main, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face.c_str());
    g_app.font_bold = CreateFontW(h_main, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face.c_str());
    g_app.font_small = CreateFontW(h_small, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face.c_str());
    g_app.brush_search = CreateSolidBrush(rgb_to_colorref(g_app.skin.search_bg));
}

void load_active_skin() {
    /* Try Skins\<name>\SkinDescription.txt next to exe, then Src\Skins\<name>\SkinDescription.txt */
    wchar_t exe_dir[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe_dir, MAX_PATH);
    std::string base = wide_to_utf8(exe_dir);
    size_t slash = base.find_last_of("\\/");
    if (slash != std::string::npos) base.resize(slash);

    std::vector<std::string> candidates = {
        base + "\\" + g_app.settings.skins_dir + "\\" + g_app.settings.skin_name + "\\SkinDescription.txt",
        base + "\\Skins\\" + g_app.settings.skin_name + "\\SkinDescription.txt",
        base + "\\Src\\Skins\\" + g_app.settings.skin_name + "\\SkinDescription.txt",
        base + "\\..\\Src\\Skins\\" + g_app.settings.skin_name + "\\SkinDescription.txt"
    };

    bool loaded = false;
    for (const auto& p : candidates) {
        if (openshell::skin_load_from_file(p, g_app.skin)) {
            loaded = true;
            break;
        }
    }
    if (!loaded) {
        g_app.skin = openshell::skin_builtin_preset(g_app.settings.skin_name);
    }
    rebuild_fonts();
}

void compute_layout() {
    bool two_col = (g_app.settings.menu_style != openshell::MenuStyle::Classic1);
    g_app.menu_w = two_col ? 470 : 280;
    g_app.menu_h = (g_app.settings.menu_style == openshell::MenuStyle::Classic1) ? 460 : 540;

    int pad = 10;
    int left_w = two_col ? 286 : (g_app.menu_w - pad * 2);
    int search_h = g_app.settings.search_enabled ? 28 : 0;
    int status_h = g_app.settings.search_enabled ? 20 : 0;

    g_app.rc_left = { pad, pad, pad + left_w, g_app.menu_h - pad - search_h - status_h - 6 };
    g_app.rc_status = { pad, g_app.rc_left.bottom + 2, pad + left_w, g_app.rc_left.bottom + 2 + status_h };
    g_app.rc_search_box = { pad, g_app.menu_h - pad - search_h, pad + left_w, g_app.menu_h - pad };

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
            g_app.left_rows.push_back(row);
            if (ch.expanded) {
                append_tree_rows(ch, indent + 1);
            }
        } else {
            row.kind = LeftRow::Kind::Program;
            g_app.left_rows.push_back(row);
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
        append_tree_rows(g_app.programs_root, 0);
        g_app.selected_left = g_app.left_rows.empty() ? -1 : 0;
        return;
    }

    /* Default Start Menu view: Pinned + top-level programs + All Programs button */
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
            LeftRow r;
            r.kind = LeftRow::Kind::Program;
            r.label = ch.label;
            r.target = ch.target_path;
            g_app.left_rows.push_back(std::move(r));
            added++;
        }
    }
    /* If top-level has few shortcuts, pull first programs from subfolders */
    if (added < limit) {
        for (auto& ch : g_app.programs_root.children) {
            if (ch.kind == openshell::MenuItemKind::Folder) {
                for (auto& sub : ch.children) {
                    if (sub.kind == openshell::MenuItemKind::Program && added < limit) {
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

/* Background MFT indexer thread (runs when OpenShellMftSvc is not running) */
DWORD WINAPI local_indexer_thread(LPVOID) {
    InterlockedExchange(&g_app.indexing_active, 1);

    /* Step 1: check if OpenShellMftSvc is already serving over Named Pipe */
    if (g_app.settings.search_mode == openshell::SearchMode::Auto ||
        g_app.settings.search_mode == openshell::SearchMode::ServicePipe) {
        if (openshell::ipc_win32_client_ping(400)) {
            g_app.service_available = true;
            g_app.active_search_backend = "MFT Service (Named Pipe)";
            InterlockedExchange(&g_app.indexing_active, 0);
            if (g_app.hwnd_host) PostMessageW(g_app.hwnd_host, WM_APP_INDEX_DONE, 0, 0);
            return 0;
        }
    }
    g_app.service_available = false;

    /* Step 2: attempt direct local raw $MFT / USN volume read (works immediately when elevated) */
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
        /* Step 3: unprivileged fast directory walk fallback (Start Menu + User Profile + Program Files) */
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
            g_app.search_status_line = "Instant MFT Search ready via OpenShellMftSvc";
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

    /* Always include instant built-in Windows Admin & Control Panel tools */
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

        auto res = openshell::execute_mft_search(g_app.local_index, q, opts, &g_app.ranks);
        g_app.search_hits = std::move(res.hits);
        elapsed_us = res.elapsed_us;
        total_matches = res.total_matches;
    }

    /* Merge built-in tools to the top */
    for (auto& b : builtins) {
        g_app.search_hits.push_back(std::move(b));
    }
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
    if (verb == "power:lock") {
        LockWorkStation();
        return;
    }
    if (verb == "power:signout") {
        ExitWindowsEx(EWX_LOGOFF, 0);
        return;
    }
    if (verb == "power:sleep" || verb == "power:hibernate") {
        HMODULE hPowr = LoadLibraryW(L"powrprof.dll");
        if (hPowr) {
            auto pfn = reinterpret_cast<PFN_SetSuspendState>(
                reinterpret_cast<void*>(GetProcAddress(hPowr, "SetSuspendState")));
            if (pfn) pfn(verb == "power:hibernate" ? TRUE : FALSE, FALSE, FALSE);
            FreeLibrary(hPowr);
        }
        return;
    }

    /* Acquire SE_SHUTDOWN_NAME for Shutdown / Restart */
    HANDLE hTok = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hTok)) {
        TOKEN_PRIVILEGES tp{};
        if (LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &tp.Privileges[0].Luid)) {
            tp.PrivilegeCount = 1;
            tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            AdjustTokenPrivileges(hTok, FALSE, &tp, 0, nullptr, nullptr);
        }
        CloseHandle(hTok);
    }
    if (verb == "power:restart") {
        ExitWindowsEx(EWX_REBOOT, SHTDN_REASON_MAJOR_OTHER);
    } else {
        ExitWindowsEx(EWX_POWEROFF, SHTDN_REASON_MAJOR_OTHER);
    }
}

void open_settings_window();

void launch_target(const std::string& target, bool run_as_admin = false, bool open_parent = false) {
    if (target.empty()) return;
    if (g_app.hwnd_menu) ShowWindow(g_app.hwnd_menu, SW_HIDE);

    if (target == "openshell:settings") {
        open_settings_window();
        return;
    }
    if (target == "openshell:run") {
        /* Open native Windows Run dialog via Shell COM/rundll32 fallback */
        ShellExecuteW(nullptr, L"open", L"explorer.exe", L"shell:::{2559a1f3-21d7-11d4-bdaf-00c04f60b9f0}", nullptr, SW_SHOWNORMAL);
        return;
    }
    if (target.rfind("power:", 0) == 0) {
        execute_power_action(target);
        return;
    }

    g_app.ranks.record_launch(target);
    g_app.ranks.save_ini(g_app.ranks_path);

    if (open_parent) {
        std::wstring arg = L"/select,\"" + utf8_to_wide(target) + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
        return;
    }

    /* Split command + args if it starts with "control.exe " */
    std::wstring wtarget = utf8_to_wide(target);
    std::wstring wargs;
    if (target.rfind("control.exe ", 0) == 0) {
        wtarget = L"control.exe";
        wargs = utf8_to_wide(target.substr(12));
    }

    ShellExecuteW(
        nullptr,
        run_as_admin ? L"runas" : L"open",
        wtarget.c_str(),
        wargs.empty() ? nullptr : wargs.c_str(),
        nullptr,
        SW_SHOWNORMAL);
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
        } else {
            GlobalFree(hg);
        }
    }
    CloseClipboard();
}

void position_and_show_menu() {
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

        if (tb_w > tb_h) {
            /* Horizontal taskbar (top or bottom) */
            if (rc_tb.top <= mi.rcMonitor.top + 8) {
                y = rc_tb.bottom; /* Top taskbar */
            } else {
                y = rc_tb.top - g_app.menu_h; /* Bottom taskbar */
            }
            HWND sb = OpenShellHook_FindStartButton(tb);
            RECT rc_sb{};
            if (sb && GetWindowRect(sb, &rc_sb)) {
                x = rc_sb.left;
            }
        } else {
            /* Vertical taskbar (left or right) */
            y = mi.rcWork.top;
            if (rc_tb.left <= mi.rcMonitor.left + 8) {
                x = rc_tb.right;
            } else {
                x = rc_tb.left - g_app.menu_w;
            }
        }

        if (x + g_app.menu_w > mi.rcMonitor.right) x = mi.rcMonitor.right - g_app.menu_w;
        if (x < mi.rcMonitor.left) x = mi.rcMonitor.left;
        if (y + g_app.menu_h > mi.rcMonitor.bottom) y = mi.rcMonitor.bottom - g_app.menu_h;
        if (y < mi.rcMonitor.top) y = mi.rcMonitor.top;

        SetWindowPos(g_app.hwnd_menu, HWND_TOPMOST, x, y, g_app.menu_w, g_app.menu_h, SWP_SHOWWINDOW);
    } else {
        SetWindowPos(g_app.hwnd_menu, HWND_TOPMOST, 12, 120, g_app.menu_w, g_app.menu_h, SWP_SHOWWINDOW);
    }

    if (g_app.hwnd_search) {
        MoveWindow(g_app.hwnd_search,
            g_app.rc_search_box.left + 4,
            g_app.rc_search_box.top + 4,
            (g_app.rc_search_box.right - g_app.rc_search_box.left) - 8,
            (g_app.rc_search_box.bottom - g_app.rc_search_box.top) - 8,
            TRUE);
        ShowWindow(g_app.hwnd_search, g_app.settings.search_enabled ? SW_SHOW : SW_HIDE);
        SetWindowTextW(g_app.hwnd_search, L"");
    }

    g_app.showing_all_programs = false;
    run_live_search("");

    SetForegroundWindow(g_app.hwnd_menu);
    if (g_app.hwnd_search && g_app.settings.search_enabled) {
        SetFocus(g_app.hwnd_search);
    }
    InvalidateRect(g_app.hwnd_menu, nullptr, TRUE);
}

void toggle_menu() {
    if (!g_app.hwnd_menu) return;
    if (IsWindowVisible(g_app.hwnd_menu)) {
        ShowWindow(g_app.hwnd_menu, SW_HIDE);
    } else {
        position_and_show_menu();
    }
}

void activate_left_row(int idx, bool run_as_admin = false, bool open_parent = false) {
    if (idx < 0 || idx >= static_cast<int>(g_app.left_rows.size())) return;
    LeftRow row = g_app.left_rows[static_cast<size_t>(idx)];
    if (row.kind == LeftRow::Kind::CategoryHeader) return;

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
    if (row.kind == LeftRow::Kind::Folder && row.folder_ref) {
        row.folder_ref->expanded = !row.folder_ref->expanded;
        rebuild_left_rows();
        InvalidateRect(g_app.hwnd_menu, nullptr, FALSE);
        return;
    }
    launch_target(row.target, run_as_admin, open_parent);
}

/* Subclassed search box proc: forwards Up/Down/Enter/Esc directly to Start Menu */
LRESULT CALLBACK search_edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_KEYDOWN) {
        if (wp == VK_ESCAPE) {
            if (!g_app.search_query.empty()) {
                SetWindowTextW(hwnd, L"");
                run_live_search("");
            } else {
                ShowWindow(g_app.hwnd_menu, SW_HIDE);
            }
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
                /* Direct Run command fallback (like Classic Start Menu Run box) */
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
    DWORD flags = SHGFI_ICON | SHGFI_SMALLICON;
    DWORD attrs = is_dir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    if (path.empty() || path.find(':') == std::string::npos || path.rfind("shell:", 0) == 0 || path.rfind("openshell:", 0) == 0) {
        flags |= SHGFI_USEFILEATTRIBUTES;
    }
    if (SHGetFileInfoW(wp.c_str(), attrs, &sfi, sizeof(sfi), flags) && sfi.hIcon) {
        DrawIconEx(hdc, x, y, sfi.hIcon, sz, sz, 0, nullptr, DI_NORMAL);
        DestroyIcon(sfi.hIcon);
    }
}

void paint_menu_window(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);

    RECT rc{};
    GetClientRect(hwnd, &rc);
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HGDIOBJ old_bmp = SelectObject(mem, bmp);

    const auto& sk = g_app.skin;
    HBRUSH br_frame = CreateSolidBrush(rgb_to_colorref(sk.main2_bg));
    FillRect(mem, &rc, br_frame);
    DeleteObject(br_frame);

    /* Outer border */
    HPEN pen_border = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.frame_border));
    HGDIOBJ old_pen = SelectObject(mem, pen_border);
    HGDIOBJ old_br = SelectObject(mem, GetStockObject(NULL_BRUSH));
    Rectangle(mem, 0, 0, rc.right, rc.bottom);
    SelectObject(mem, old_br);
    SelectObject(mem, old_pen);
    DeleteObject(pen_border);

    /* Left pane background */
    HBRUSH br_left = CreateSolidBrush(rgb_to_colorref(sk.main_bg));
    FillRect(mem, &g_app.rc_left, br_left);
    DeleteObject(br_left);

    SetBkMode(mem, TRANSPARENT);

    /* Draw left rows */
    int row_h = g_app.search_query.empty() ? 28 : 38;
    int visible_rows = (g_app.rc_left.bottom - g_app.rc_left.top) / row_h;
    int max_scroll = std::max(0, static_cast<int>(g_app.left_rows.size()) - visible_rows);
    if (g_app.scroll_offset > max_scroll) g_app.scroll_offset = max_scroll;
    if (g_app.scroll_offset < 0) g_app.scroll_offset = 0;

    HRGN clip_left = CreateRectRgnIndirect(&g_app.rc_left);
    SelectClipRgn(mem, clip_left);

    for (int i = g_app.scroll_offset; i < static_cast<int>(g_app.left_rows.size()); ++i) {
        int y = g_app.rc_left.top + (i - g_app.scroll_offset) * row_h;
        if (y >= g_app.rc_left.bottom) break;

        const auto& row = g_app.left_rows[static_cast<size_t>(i)];
        RECT r_item = { g_app.rc_left.left + 2, y + 1, g_app.rc_left.right - 2, y + row_h - 1 };

        if (row.kind == LeftRow::Kind::CategoryHeader) {
            SelectObject(mem, g_app.font_bold);
            SetTextColor(mem, rgb_to_colorref(sk.selection_border));
            std::wstring w = utf8_to_wide(row.label);
            RECT rt = { r_item.left + 8, r_item.top + 8, r_item.right - 6, r_item.bottom };
            DrawTextW(mem, w.c_str(), -1, &rt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            continue;
        }

        bool is_sel = (i == g_app.selected_left || i == g_app.hover_left);
        if (is_sel) {
            HBRUSH bsel = CreateSolidBrush(rgb_to_colorref(sk.selection_bg));
            FillRect(mem, &r_item, bsel);
            DeleteObject(bsel);
            HPEN psel = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.selection_border));
            HGDIOBJ op = SelectObject(mem, psel);
            HGDIOBJ ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
            Rectangle(mem, r_item.left, r_item.top, r_item.right, r_item.bottom);
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(psel);
        }

        int x_off = r_item.left + 8 + row.indent * 14;
        if (row.kind == LeftRow::Kind::Program || row.kind == LeftRow::Kind::Folder || row.kind == LeftRow::Kind::SearchResult) {
            draw_file_icon(mem, row.target, row.is_dir, x_off, r_item.top + (row_h - 16) / 2, 16);
            x_off += 22;
        }

        SetTextColor(mem, rgb_to_colorref(is_sel ? sk.main_text_selected : sk.main_text));
        SelectObject(mem, (row.kind == LeftRow::Kind::AllProgramsToggle || row.kind == LeftRow::Kind::BackToggle)
            ? g_app.font_bold : g_app.font_main);

        std::wstring wlabel = utf8_to_wide(row.label);
        if (row.kind == LeftRow::Kind::SearchResult && !row.subtitle.empty()) {
            RECT r1 = { x_off, r_item.top + 2, r_item.right - 6, r_item.top + 19 };
            DrawTextW(mem, wlabel.c_str(), -1, &r1, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
            SelectObject(mem, g_app.font_small);
            SetTextColor(mem, RGB(110, 120, 132));
            std::wstring wsub = utf8_to_wide(row.subtitle);
            RECT r2 = { x_off, r_item.top + 19, r_item.right - 6, r_item.bottom - 1 };
            DrawTextW(mem, wsub.c_str(), -1, &r2, DT_LEFT | DT_SINGLELINE | DT_PATH_ELLIPSIS);
        } else {
            RECT rt = { x_off, r_item.top, r_item.right - 6, r_item.bottom };
            DrawTextW(mem, wlabel.c_str(), -1, &rt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }

    SelectClipRgn(mem, nullptr);
    DeleteObject(clip_left);

    /* Status line above search box */
    if (g_app.settings.search_enabled) {
        SelectObject(mem, g_app.font_small);
        SetTextColor(mem, rgb_to_colorref(sk.main2_text));
        std::wstring ws = utf8_to_wide(g_app.search_status_line);
        DrawTextW(mem, ws.c_str(), -1, &g_app.rc_status, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        /* Search box border */
        HBRUSH bsb = CreateSolidBrush(rgb_to_colorref(sk.search_bg));
        FillRect(mem, &g_app.rc_search_box, bsb);
        DeleteObject(bsb);
        HPEN psb = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.selection_border));
        HGDIOBJ op = SelectObject(mem, psb);
        HGDIOBJ ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
        Rectangle(mem, g_app.rc_search_box.left, g_app.rc_search_box.top,
                  g_app.rc_search_box.right, g_app.rc_search_box.bottom);
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(psb);
    }

    /* Right pane (Win7 & Classic2 styles) */
    if (g_app.rc_right.right > g_app.rc_right.left) {
        int ry = g_app.rc_right.top;
        /* User name header */
        wchar_t uname[128] = {};
        DWORD ulen = 127;
        if (GetUserNameW(uname, &ulen)) {
            SelectObject(mem, g_app.font_bold);
            SetTextColor(mem, rgb_to_colorref(sk.main2_text));
            RECT ru = { g_app.rc_right.left + 8, ry, g_app.rc_right.right - 6, ry + 26 };
            DrawTextW(mem, uname, -1, &ru, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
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
            } else {
                SetTextColor(mem, rgb_to_colorref(sk.main2_text));
            }
            SelectObject(mem, g_app.font_main);
            std::wstring wl = utf8_to_wide(item.label);
            RECT rt = { ri.left + 10, ri.top, ri.right - 6, ri.bottom };
            DrawTextW(mem, wl.c_str(), -1, &rt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            ry += 26;
        }

        /* Split Shutdown button */
        auto draw_btn = [&](const RECT& r, const wchar_t* txt, bool hot) {
            HBRUSH b = CreateSolidBrush(rgb_to_colorref(hot ? sk.selection_bg : sk.shutdown_bg));
            FillRect(mem, &r, b);
            DeleteObject(b);
            HPEN p = CreatePen(PS_SOLID, 1, rgb_to_colorref(sk.frame_border));
            HGDIOBJ op = SelectObject(mem, p);
            HGDIOBJ ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
            Rectangle(mem, r.left, r.top, r.right, r.bottom);
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(p);
            SelectObject(mem, g_app.font_main);
            SetTextColor(mem, rgb_to_colorref(hot ? sk.main_text_selected : sk.shutdown_text));
            RECT rt = r;
            DrawTextW(mem, txt, -1, &rt, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        };
        std::wstring sd_lbl = utf8_to_wide(openshell::shutdown_action_name(g_app.settings.default_shutdown));
        draw_btn(g_app.rc_shutdown_main, sd_lbl.c_str(), g_app.hover_shutdown);
        draw_btn(g_app.rc_shutdown_arrow, L"\x25BE", g_app.hover_shutdown_arrow);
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
    int row_h = g_app.search_query.empty() ? 28 : 38;
    int idx = g_app.scroll_offset + (y - g_app.rc_left.top) / row_h;
    if (idx < 0 || idx >= static_cast<int>(g_app.left_rows.size())) return -1;
    return idx;
}

int hit_test_right(int x, int y) {
    POINT pt{x, y};
    if (!PtInRect(&g_app.rc_right, pt)) return -1;
    int ry = g_app.rc_right.top + 30;
    for (size_t i = 0; i < g_app.right_places.size(); ++i) {
        if (g_app.right_places[i].kind == openshell::MenuItemKind::Separator) {
            ry += 9;
            continue;
        }
        if (y >= ry && y < ry + 26) return static_cast<int>(i);
        ry += 26;
    }
    return -1;
}

void show_power_popup(HWND hwnd) {
    HMENU hMenu = CreatePopupMenu();
    for (size_t i = 0; i < g_app.power_actions.size(); ++i) {
        AppendMenuW(hMenu, MF_STRING, 4000 + i, utf8_to_wide(g_app.power_actions[i].label).c_str());
    }
    POINT pt{ g_app.rc_shutdown_arrow.left, g_app.rc_shutdown_arrow.top };
    ClientToScreen(hwnd, &pt);
    UINT cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(hMenu);
    if (cmd >= 4000 && cmd < 4000 + g_app.power_actions.size()) {
        launch_target(g_app.power_actions[cmd - 4000].target_path);
    }
}

void show_row_context_menu(HWND hwnd, int idx, POINT screen_pt) {
    if (idx < 0 || idx >= static_cast<int>(g_app.left_rows.size())) return;
    const auto& row = g_app.left_rows[static_cast<size_t>(idx)];
    if (row.target.empty()) return;

    HMENU hm = CreatePopupMenu();
    AppendMenuW(hm, MF_STRING, 5001, L"Open");
    AppendMenuW(hm, MF_STRING, 5002, L"Open Containing Folder");
    AppendMenuW(hm, MF_STRING, 5003, L"Run as Administrator");
    AppendMenuW(hm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hm, MF_STRING, 5004, L"Copy Full Path");

    UINT cmd = TrackPopupMenu(hm, TPM_RETURNCMD, screen_pt.x, screen_pt.y, 0, hwnd, nullptr);
    DestroyMenu(hm);
    if (cmd == 5001) launch_target(row.target, false, false);
    else if (cmd == 5002) launch_target(row.target, false, true);
    else if (cmd == 5003) launch_target(row.target, true, false);
    else if (cmd == 5004) copy_text_to_clipboard(row.target);
}

LRESULT CALLBACK menu_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_app.hwnd_search = CreateWindowExW(
                0, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                14, 500, 260, 22, hwnd, reinterpret_cast<HMENU>(IDC_SEARCH_EDIT), g_app.hInst, nullptr);
            SendMessageW(g_app.hwnd_search, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_main), TRUE);
            SendMessageW(g_app.hwnd_search, EM_SETCUEBANNER, TRUE,
                reinterpret_cast<LPARAM>(L"Search local NTFS $MFT (e.g. *.pdf, size:>10mb)..."));
            g_app.orig_search_proc = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(g_app.hwnd_search, GWLP_WNDPROC,
                    reinterpret_cast<LONG_PTR>(search_edit_subclass_proc)));

            /* Optional rounded corners on Windows 11 via dynamic dwmapi.dll */
            HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
            if (hDwm) {
                auto pfn = reinterpret_cast<PFN_DwmSetWindowAttribute>(
                    reinterpret_cast<void*>(GetProcAddress(hDwm, "DwmSetWindowAttribute")));
                if (pfn) {
                    DWORD pref = 2; /* DWMWCP_ROUND */
                    pfn(hwnd, 33, &pref, sizeof(pref));
                }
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
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            POINT pt{x, y};
            int nl = hit_test_left(x, y);
            int nr = hit_test_right(x, y);
            bool hs = PtInRect(&g_app.rc_shutdown_main, pt) != FALSE;
            bool ha = PtInRect(&g_app.rc_shutdown_arrow, pt) != FALSE;
            if (nl != g_app.hover_left || nr != g_app.hover_right ||
                hs != g_app.hover_shutdown || ha != g_app.hover_shutdown_arrow) {
                g_app.hover_left = nl;
                if (nl >= 0 && g_app.left_rows[static_cast<size_t>(nl)].kind != LeftRow::Kind::CategoryHeader) {
                    g_app.selected_left = nl;
                }
                g_app.hover_right = nr;
                g_app.hover_shutdown = hs;
                g_app.hover_shutdown_arrow = ha;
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
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            POINT pt{x, y};
            int li = hit_test_left(x, y);
            if (li >= 0) {
                activate_left_row(li);
                return 0;
            }
            int ri = hit_test_right(x, y);
            if (ri >= 0 && ri < static_cast<int>(g_app.right_places.size())) {
                launch_target(g_app.right_places[static_cast<size_t>(ri)].target_path);
                return 0;
            }
            if (PtInRect(&g_app.rc_shutdown_main, pt)) {
                std::string act = "power:";
                std::string nm = openshell::shutdown_action_name(g_app.settings.default_shutdown);
                for (char& c : nm) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
                launch_target(act + nm);
                return 0;
            }
            if (PtInRect(&g_app.rc_shutdown_arrow, pt)) {
                show_power_popup(hwnd);
                return 0;
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            int li = hit_test_left(x, y);
            if (li >= 0) {
                POINT spt{x, y};
                ClientToScreen(hwnd, &spt);
                show_row_context_menu(hwnd, li, spt);
            }
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) {
                ShowWindow(hwnd, SW_HIDE);
            }
            return 0;
        case WM_PAINT:
            paint_menu_window(hwnd);
            return 0;
        case WM_ERASEBKGND:
            return 1;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* --- Custom Start Button Overlay & Context Menu --- */

void show_startbtn_context_menu(HWND hwnd) {
    HMENU hm = CreatePopupMenu();
    AppendMenuW(hm, MF_STRING, 6001, L"Open-Shell Settings...");
    AppendMenuW(hm, MF_STRING, 6002, L"Re-index Local NTFS $MFT");
    AppendMenuW(hm, MF_STRING, 6003, L"Reload Programs & Skin");
    AppendMenuW(hm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hm, MF_STRING, 6004, L"File Explorer");
    AppendMenuW(hm, MF_STRING, 6005, L"Task Manager");
    AppendMenuW(hm, MF_STRING, 6006, L"Command Prompt");
    AppendMenuW(hm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hm, MF_STRING, 6007, L"Exit Open-Shell");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    UINT cmd = TrackPopupMenu(hm, TPM_RETURNCMD | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(hm);

    if (cmd == 6001) open_settings_window();
    else if (cmd == 6002) {
        if (g_app.service_available) openshell::ipc_win32_client_rescan();
        else trigger_background_index();
    } else if (cmd == 6003) {
        g_app.programs_root = openshell::load_win32_start_menu_programs();
        load_active_skin();
    } else if (cmd == 6004) launch_target("explorer.exe");
    else if (cmd == 6005) launch_target("taskmgr.exe");
    else if (cmd == 6006) launch_target("cmd.exe");
    else if (cmd == 6007) PostQuitMessage(0);
}

void sync_start_button_position() {
    if (!g_app.hwnd_startbtn) return;
    if (!g_app.settings.replace_start_button) {
        ShowWindow(g_app.hwnd_startbtn, SW_HIDE);
        return;
    }
    HWND tb = OpenShellHook_FindPrimaryTaskbar();
    HWND sb = OpenShellHook_FindStartButton(tb);
    RECT rc{};
    if (sb && GetWindowRect(sb, &rc) && (rc.right - rc.left) >= 24 && (rc.bottom - rc.top) >= 24) {
        SetWindowPos(g_app.hwnd_startbtn, HWND_TOPMOST,
            rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
            SWP_NOACTIVATE | SWP_SHOWWINDOW);
    } else if (tb && GetWindowRect(tb, &rc)) {
        int sz = std::min<int>(44, static_cast<int>(rc.bottom - rc.top));
        SetWindowPos(g_app.hwnd_startbtn, HWND_TOPMOST,
            rc.left, rc.top, sz, sz, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
}

LRESULT CALLBACK startbtn_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            COLORREF bg = g_app.startbtn_pressed ? RGB(0, 90, 170)
                        : (g_app.startbtn_hover ? RGB(25, 118, 210) : RGB(24, 34, 46));
            HBRUSH br = CreateSolidBrush(bg);
            FillRect(hdc, &rc, br);
            DeleteObject(br);

            /* Draw crisp classic 4-pane orb emblem */
            int cx = (rc.right - rc.left) / 2;
            int cy = (rc.bottom - rc.top) / 2;
            int r = std::min(cx, cy) - 5;
            if (r < 6) r = 6;
            HPEN pen = CreatePen(PS_SOLID, 2, RGB(120, 195, 255));
            HBRUSH orb = CreateSolidBrush(g_app.startbtn_hover ? RGB(48, 150, 240) : RGB(18, 102, 184));
            HGDIOBJ op = SelectObject(hdc, pen);
            HGDIOBJ ob = SelectObject(hdc, orb);
            Ellipse(hdc, cx - r, cy - r, cx + r, cy + r);
            SelectObject(hdc, ob);
            SelectObject(hdc, op);
            DeleteObject(pen);
            DeleteObject(orb);

            int q = std::max(3, r / 3);
            RECT q1{ cx - q - 1, cy - q - 1, cx - 1, cy - 1 };
            RECT q2{ cx + 1, cy - q - 1, cx + q + 1, cy - 1 };
            RECT q3{ cx - q - 1, cy + 1, cx - 1, cy + q + 1 };
            RECT q4{ cx + 1, cy + 1, cx + q + 1, cy + q + 1 };
            HBRUSH bw = CreateSolidBrush(RGB(245, 250, 255));
            FillRect(hdc, &q1, bw); FillRect(hdc, &q2, bw);
            FillRect(hdc, &q3, bw); FillRect(hdc, &q4, bw);
            DeleteObject(bw);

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
            g_app.startbtn_hover = false;
            g_app.startbtn_pressed = false;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDOWN:
            g_app.startbtn_pressed = true;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP:
            g_app.startbtn_pressed = false;
            InvalidateRect(hwnd, nullptr, FALSE);
            toggle_menu();
            return 0;
        case WM_RBUTTONUP:
            show_startbtn_context_menu(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* --- Native Pure-Win32 Settings Window (Zero ATL/WTL) --- */

LRESULT CALLBACK settings_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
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
                    x, y, w, 22, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_app.hInst, nullptr);
                SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_main), TRUE);
                SendMessageW(c, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
                return c;
            };

            add_label(L"Start Menu Style:", 16, 18, 130, 20);
            HWND c_style = add_combo(ID_SET_STYLE, 155, 14, 240, 140);
            SendMessageW(c_style, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Classic 1-Column (Win95/2000)"));
            SendMessageW(c_style, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Classic 2-Column (WinXP/Vista)"));
            SendMessageW(c_style, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Windows 7 Style (Recommended)"));
            SendMessageW(c_style, CB_SETCURSEL, static_cast<WPARAM>(g_app.settings.menu_style), 0);

            add_label(L"Skin Preset:", 16, 50, 130, 20);
            HWND c_skin = add_combo(ID_SET_SKIN, 155, 46, 240, 160);
            const wchar_t* skins[] = { L"Win7Aero7", L"ClassicSkin", L"WinXP", L"Metro7", L"Midnight7", L"FullGlass" };
            int skin_sel = 0;
            for (int i = 0; i < 6; ++i) {
                SendMessageW(c_skin, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(skins[i]));
                if (utf8_to_wide(g_app.settings.skin_name) == skins[i]) skin_sel = i;
            }
            SendMessageW(c_skin, CB_SETCURSEL, static_cast<WPARAM>(skin_sel), 0);

            add_label(L"NTFS Search Mode:", 16, 82, 130, 20);
            HWND c_mode = add_combo(ID_SET_SEARCHMODE, 155, 78, 240, 160);
            SendMessageW(c_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Auto (Service -> Raw $MFT -> USN -> FS)"));
            SendMessageW(c_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Direct Raw NTFS $MFT (UltraSearch style)"));
            SendMessageW(c_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"NTFS USN Enum (Everything style)"));
            SendMessageW(c_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"OpenShellMftSvc Named Pipe"));
            SendMessageW(c_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Unprivileged Filesystem Walk"));
            SendMessageW(c_mode, CB_SETCURSEL, static_cast<WPARAM>(g_app.settings.search_mode), 0);

            add_check(ID_SET_MATCHPATH, L"Match query against full file path", 16, 118, 370, g_app.settings.search_match_path);
            add_check(ID_SET_HIDDEN,    L"Include Hidden + System files in search", 16, 144, 370, g_app.settings.search_include_hidden_system);
            add_check(ID_SET_STARTBTN,  L"Show Open-Shell Start Button overlay", 16, 170, 370, g_app.settings.replace_start_button);
            add_check(ID_SET_WINKEY,    L"Intercept Windows key to open Open-Shell", 16, 196, 370, g_app.settings.intercept_win_key);
            add_check(ID_SET_TASKBAR,   L"Apply translucent taskbar glass styling", 16, 222, 370, g_app.settings.customize_taskbar);
            add_check(ID_SET_BACKSPACE, L"Classic Explorer: Backspace navigates Up", 16, 248, 370, g_app.settings.explorer_backspace_up);

            auto st = g_app.local_index.stats();
            char sline[180];
            std::snprintf(sline, sizeof(sline), "MFT Status: %s (%llu files, %llu dirs)",
                g_app.active_search_backend.c_str(),
                static_cast<unsigned long long>(st.alive_files),
                static_cast<unsigned long long>(st.alive_dirs));
            HWND lbl_st = CreateWindowW(L"STATIC", utf8_to_wide(sline).c_str(),
                WS_CHILD | WS_VISIBLE, 16, 282, 380, 22, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_STATUS)), g_app.hInst, nullptr);
            SendMessageW(lbl_st, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_small), TRUE);

            HWND b_reidx = CreateWindowW(L"BUTTON", L"Re-index MFT Now", WS_CHILD | WS_VISIBLE,
                16, 310, 140, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_REINDEX)), g_app.hInst, nullptr);
            HWND b_svc = CreateWindowW(L"BUTTON", L"Install MFT Service (Admin)", WS_CHILD | WS_VISIBLE,
                164, 310, 185, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_INSTALLSVC)), g_app.hInst, nullptr);
            HWND b_ok = CreateWindowW(L"BUTTON", L"Save & Apply", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                205, 356, 95, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_OK)), g_app.hInst, nullptr);
            HWND b_can = CreateWindowW(L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE,
                308, 356, 86, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SET_CANCEL)), g_app.hInst, nullptr);
            SendMessageW(b_reidx, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_main), TRUE);
            SendMessageW(b_svc, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_main), TRUE);
            SendMessageW(b_ok, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_main), TRUE);
            SendMessageW(b_can, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font_main), TRUE);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == ID_SET_REINDEX) {
                if (g_app.service_available) openshell::ipc_win32_client_rescan();
                else trigger_background_index();
                SetDlgItemTextW(hwnd, ID_SET_STATUS, L"MFT Status: Rescanning local NTFS volumes...");
                return 0;
            }
            if (id == ID_SET_INSTALLSVC) {
                wchar_t exe[MAX_PATH] = {};
                GetModuleFileNameW(nullptr, exe, MAX_PATH);
                std::wstring dir = exe;
                size_t sl = dir.find_last_of(L"\\/");
                if (sl != std::wstring::npos) dir.resize(sl + 1);
                std::wstring svc_exe = dir + L"OpenShellMftSvc.exe";
                ShellExecuteW(hwnd, L"runas", svc_exe.c_str(), L"--install", nullptr, SW_SHOWNORMAL);
                return 0;
            }
            if (id == ID_SET_OK) {
                int s_idx = static_cast<int>(SendDlgItemMessageW(hwnd, ID_SET_STYLE, CB_GETCURSEL, 0, 0));
                if (s_idx >= 0 && s_idx <= 2) g_app.settings.menu_style = static_cast<openshell::MenuStyle>(s_idx);

                wchar_t skin_buf[128] = {};
                int sk_idx = static_cast<int>(SendDlgItemMessageW(hwnd, ID_SET_SKIN, CB_GETCURSEL, 0, 0));
                if (sk_idx >= 0) {
                    SendDlgItemMessageW(hwnd, ID_SET_SKIN, CB_GETLBTEXT, static_cast<WPARAM>(sk_idx), reinterpret_cast<LPARAM>(skin_buf));
                    g_app.settings.skin_name = wide_to_utf8(skin_buf);
                }

                int m_idx = static_cast<int>(SendDlgItemMessageW(hwnd, ID_SET_SEARCHMODE, CB_GETCURSEL, 0, 0));
                if (m_idx >= 0 && m_idx <= 4) g_app.settings.search_mode = static_cast<openshell::SearchMode>(m_idx);

                g_app.settings.search_match_path = (IsDlgButtonChecked(hwnd, ID_SET_MATCHPATH) == BST_CHECKED);
                g_app.settings.search_include_hidden_system = (IsDlgButtonChecked(hwnd, ID_SET_HIDDEN) == BST_CHECKED);
                g_app.settings.replace_start_button = (IsDlgButtonChecked(hwnd, ID_SET_STARTBTN) == BST_CHECKED);
                g_app.settings.intercept_win_key = (IsDlgButtonChecked(hwnd, ID_SET_WINKEY) == BST_CHECKED);
                g_app.settings.customize_taskbar = (IsDlgButtonChecked(hwnd, ID_SET_TASKBAR) == BST_CHECKED);
                g_app.settings.explorer_backspace_up = (IsDlgButtonChecked(hwnd, ID_SET_BACKSPACE) == BST_CHECKED);

                openshell::settings_save_ini(g_app.settings_path, g_app.settings);
                load_active_skin();
                OpenShellHook_UpdateOptions(g_app.settings.intercept_win_key, g_app.settings.explorer_backspace_up);
                OpenShellHook_ApplyTaskbarStyle(OpenShellHook_FindPrimaryTaskbar(),
                    g_app.settings.customize_taskbar, g_app.settings.taskbar_opacity, g_app.settings.taskbar_color_rgb);
                sync_start_button_position();
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == ID_SET_CANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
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
        WS_EX_DLGMODALFRAME, kSettingsClass, L"Open-Shell Settings (Zero-Dependency + NTFS MFT)",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 424, 430,
        nullptr, nullptr, g_app.hInst, nullptr);
}

/* --- Hidden Host Window (Tray Icon + Single-Instance IPC + Hook Target) --- */

LRESULT CALLBACK host_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g_app.wm_toggle && g_app.wm_toggle != 0) {
        toggle_menu();
        return 0;
    }
    switch (msg) {
        case WM_APP_CMD:
            if (wp == CMD_OPEN) position_and_show_menu();
            else if (wp == CMD_TOGGLE) toggle_menu();
            else if (wp == CMD_SETTINGS) open_settings_window();
            else if (wp == CMD_RELOAD) {
                g_app.programs_root = openshell::load_win32_start_menu_programs();
                load_active_skin();
            } else if (wp == CMD_EXIT) PostQuitMessage(0);
            return 0;
        case WM_APP_INDEX_DONE:
            if (g_app.hwnd_menu && IsWindowVisible(g_app.hwnd_menu)) {
                run_live_search(g_app.search_query);
            }
            return 0;
        case WM_APP_TRAY:
            if (lp == WM_LBUTTONUP) {
                toggle_menu();
            } else if (lp == WM_RBUTTONUP) {
                show_startbtn_context_menu(hwnd);
            }
            return 0;
        case WM_TIMER:
            if (wp == TIMER_STARTBTN_SYNC) {
                sync_start_button_position();
            }
            return 0;
        case WM_DESTROY:
            Shell_NotifyIconW(NIM_DELETE, &g_app.nid);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR lpCmdLine, int) {
    g_app.hInst = hInstance;

    /* Parse CLI arguments (compatible with Open-Shell StartMenu.exe flags) */
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(lpCmdLine ? lpCmdLine : L"", &argc);
    WPARAM forward_cmd = 0;
    bool open_on_start = false;
    bool open_settings_on_start = false;
    bool no_start_btn = false;

    for (int i = 0; i < argc; ++i) {
        if (_wcsicmp(argv[i], L"-open") == 0)     { forward_cmd = CMD_OPEN; open_on_start = true; }
        else if (_wcsicmp(argv[i], L"-toggle") == 0) { forward_cmd = CMD_TOGGLE; open_on_start = true; }
        else if (_wcsicmp(argv[i], L"-settings") == 0) { forward_cmd = CMD_SETTINGS; open_settings_on_start = true; }
        else if (_wcsicmp(argv[i], L"-reload") == 0) { forward_cmd = CMD_RELOAD; }
        else if (_wcsicmp(argv[i], L"-exit") == 0) { forward_cmd = CMD_EXIT; }
        else if (_wcsicmp(argv[i], L"-nostartbutton") == 0) { no_start_btn = true; }
    }
    if (argv) LocalFree(argv);

    /* Single-instance check */
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, kMutexName);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(kHostClass, nullptr);
        if (existing) {
            PostMessageW(existing, WM_APP_CMD, forward_cmd ? forward_cmd : CMD_TOGGLE, 0);
        }
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }
    if (forward_cmd == CMD_EXIT) {
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES };
    InitCommonControlsEx(&icc);

    /* Load settings, MRU ranks, skin, and Windows Start Menu program tree */
    g_app.settings_path = openshell::settings_default_path_win32();
    g_app.ranks_path = g_app.settings_path + ".ranks";
    openshell::settings_load_ini(g_app.settings_path, g_app.settings);
    if (no_start_btn) g_app.settings.replace_start_button = false;
    g_app.ranks.load_ini(g_app.ranks_path);

    load_active_skin();
    g_app.programs_root = openshell::load_win32_start_menu_programs();
    g_app.right_places = openshell::build_default_system_places(g_app.settings);
    g_app.power_actions = openshell::build_power_actions();
    g_app.wm_toggle = RegisterWindowMessageW(OS_WM_TOGGLE_MENU_NAMEW);

    /* Register pure-Win32 window classes */
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);

    wc.lpfnWndProc = host_wnd_proc;
    wc.lpszClassName = kHostClass;
    RegisterClassExW(&wc);

    wc.lpfnWndProc = menu_wnd_proc;
    wc.lpszClassName = kMenuClass;
    wc.style = CS_DROPSHADOW;
    RegisterClassExW(&wc);

    wc.lpfnWndProc = startbtn_wnd_proc;
    wc.lpszClassName = kStartBtnClass;
    wc.style = 0;
    RegisterClassExW(&wc);

    wc.lpfnWndProc = settings_wnd_proc;
    wc.lpszClassName = kSettingsClass;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    RegisterClassExW(&wc);

    /* Create host window + tray icon */
    g_app.hwnd_host = CreateWindowExW(0, kHostClass, L"OpenShellZeroHost", 0, 0, 0, 0, 0,
        nullptr, nullptr, hInstance, nullptr);

    g_app.nid.cbSize = sizeof(g_app.nid);
    g_app.nid.hWnd = g_app.hwnd_host;
    g_app.nid.uID = 1;
    g_app.nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_app.nid.uCallbackMessage = WM_APP_TRAY;
    g_app.nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy(g_app.nid.szTip, L"Open-Shell (Zero-Dep + NTFS MFT Search)");
    Shell_NotifyIconW(NIM_ADD, &g_app.nid);

    /* Create Start Menu popup window */
    compute_layout();
    g_app.hwnd_menu = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kMenuClass, L"Open-Shell Start Menu",
        WS_POPUP,
        0, 0, g_app.menu_w, g_app.menu_h,
        g_app.hwnd_host, nullptr, hInstance, nullptr);

    /* Create Start Button overlay */
    g_app.hwnd_startbtn = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kStartBtnClass, L"Start",
        WS_POPUP,
        0, 0, 44, 40,
        g_app.hwnd_host, nullptr, hInstance, nullptr);
    sync_start_button_position();
    SetTimer(g_app.hwnd_host, TIMER_STARTBTN_SYNC, 1500, nullptr);

    /* Install global Win-key & Classic Explorer Backspace hook via OpenShellHook.dll */
    OpenShellHook_Install(g_app.hwnd_host, g_app.settings.intercept_win_key, g_app.settings.explorer_backspace_up);
    if (g_app.settings.customize_taskbar) {
        OpenShellHook_ApplyTaskbarStyle(OpenShellHook_FindPrimaryTaskbar(),
            true, g_app.settings.taskbar_opacity, g_app.settings.taskbar_color_rgb);
    }

    /* Kick off background MFT search initialization */
    trigger_background_index();

    if (open_settings_on_start) open_settings_window();
    else if (open_on_start) position_and_show_menu();

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (g_app.hwnd_settings && IsDialogMessageW(g_app.hwnd_settings, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    OpenShellHook_Uninstall();
    if (g_app.font_main) DeleteObject(g_app.font_main);
    if (g_app.font_bold) DeleteObject(g_app.font_bold);
    if (g_app.font_small) DeleteObject(g_app.font_small);
    if (g_app.brush_search) DeleteObject(g_app.brush_search);
    if (hMutex) CloseHandle(hMutex);
    return 0;
}

#endif /* _WIN32 */
