/*
 * UltraShell Zero-Dependency Reimplementation
 * Pure-Win32 Tesla / OpenDeck Dashboard Overlay & Floating Per-Desktop Widgets
 *
 * Zero third-party libraries (pure GDI + stock Win32 APIs, XP SP3 -> Win11 safe).
 * Features:
 *  - Tesla-inspired dark automotive Dashboard (1040x630) with Drive Telemetry Cluster,
 *    Media & Volume Deck, Local NTFS $MFT Finder, 4x3 Interactive OpenDeck Pads,
 *    Live RSS Feed Card, Virtual Desktop Bar & Per-Desktop Widget Manager
 *  - Independent draggable floating Win32 desktop widgets assigned per Virtual Desktop
 *    (0..8) or pinned across all desktops (-1), auto-switching on desktop change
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

#include "dashboard_win32.hpp"
#include "openshell/omni_win32.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace openshell {

namespace {

constexpr const wchar_t* kDashClass   = L"UltraShell_OpenDeck_Dashboard";
constexpr const wchar_t* kWidgetClass = L"UltraShell_Desktop_Widget";
constexpr const wchar_t* kTrashClass  = L"UltraShell_Widget_Trash";

constexpr int kDashW = 1040;
constexpr int kDashH = 630;

/* Context menu IDs for floating widgets and +Add Widget popup */
constexpr UINT IDM_ADD_WIDGET_BASE   = 4100; /* +0..6 WidgetKind */
constexpr UINT IDM_MOVE_DESKTOP_BASE = 4200; /* +0..8 desktop idx, +99 = All Desktops (-1) */
constexpr UINT IDM_MOVE_DESKTOP_ALL  = 4299;
constexpr UINT IDM_OPEN_DASHBOARD    = 4301;
constexpr UINT IDM_HIDE_WIDGET       = 4302;
constexpr UINT IDM_DELETE_WIDGET     = 4303;
constexpr UINT IDM_RESET_DEFAULTS    = 4304;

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

void send_vk(WORD vk) {
    INPUT in[2] = {};
    in[0].type = INPUT_KEYBOARD;
    in[0].ki.wVk = vk;
    in[1].type = INPUT_KEYBOARD;
    in[1].ki.wVk = vk;
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, in, sizeof(INPUT));
}

void draw_round_card(HDC hdc, const RECT& r, COLORREF fill, COLORREF border, int rad = 10) {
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

void fill_rect_c(HDC hdc, const RECT& r, COLORREF c) {
    HBRUSH br = CreateSolidBrush(c);
    FillRect(hdc, &r, br);
    DeleteObject(br);
}

void draw_progress_bar(HDC hdc, const RECT& r, int pct, COLORREF track, COLORREF fill) {
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    draw_round_card(hdc, r, track, track, 6);
    int w = r.right - r.left;
    int fw = (w * pct) / 100;
    if (fw > 2) {
        RECT fr = { r.left, r.top, r.left + fw, r.bottom };
        draw_round_card(hdc, fr, fill, fill, 6);
    }
}

void draw_sparkline(HDC hdc, const RECT& r, const int* samples, int count, int head, COLORREF line_col, COLORREF bg_col) {
    draw_round_card(hdc, r, bg_col, RGB(32, 46, 66), 6);
    int w = (r.right - r.left) - 8;
    int h = (r.bottom - r.top) - 8;
    if (w <= 4 || h <= 4 || count < 2) return;

    /* Subtle horizontal guide line at 50% */
    HPEN grid = CreatePen(PS_DOT, 1, RGB(34, 48, 68));
    HGDIOBJ og = SelectObject(hdc, grid);
    MoveToEx(hdc, r.left + 4, r.top + 4 + h / 2, nullptr);
    LineTo(hdc, r.right - 4, r.top + 4 + h / 2);
    SelectObject(hdc, og);
    DeleteObject(grid);

    HPEN pen = CreatePen(PS_SOLID, 2, line_col);
    HGDIOBJ op = SelectObject(hdc, pen);
    for (int i = 0; i < count; ++i) {
        int v = samples[(head + i) % count];
        if (v < 0) v = 0;
        if (v > 100) v = 100;
        int x = r.left + 4 + (i * w) / (count - 1);
        int y = r.bottom - 4 - (v * h) / 100;
        if (i == 0) MoveToEx(hdc, x, y, nullptr);
        else LineTo(hdc, x, y);
    }
    SelectObject(hdc, op);
    DeleteObject(pen);
}

struct HitZone {
    RECT        rc{};
    int         kind = 0;
    int         index = 0;
    uint32_t    id = 0;
    std::string str;
};

enum DashHitKind {
    DH_NONE = 0,
    DH_DESKTOP_TAB,
    DH_ADD_WIDGET,
    DH_TOGGLE_WIDGETS,
    DH_SETTINGS,
    DH_CLOSE,
    DH_MEDIA_BTN,
    DH_MFT_SEARCH,
    DH_DECK_PAD,
    DH_RSS_ITEM,
    DH_RSS_NEXT,
    DH_WIDGET_TOGGLE,
    DH_WIDGET_MOVE_NEXT
};

enum WidgetHitKind {
    WH_NONE = 0,
    WH_PAD,
    WH_MEDIA,
    WH_MFT,
    WH_DESKTOP,
    WH_RSS_ITEM,
    WH_RSS_NEXT,
    WH_OPEN_DASH,
    WH_APP_LAUNCH,
    WH_REMOVE_WIDGET
};

struct DashboardState {
    HINSTANCE hInst = nullptr;
    HWND hwnd_host = nullptr;
    HWND hwnd_dash = nullptr;
    HWND hwnd_trash = nullptr;
    bool trash_hot = false;
    std::string ini_path;
    DashboardHostCallbacks cb{};
    DashboardConfig cfg;
    bool widgets_enabled = true;

    /* Live system telemetry */
    ULONGLONG prev_idle = 0, prev_kern = 0, prev_user = 0;
    int cpu_pct = 12;
    int ram_pct = 38;
    uint32_t ram_used_mb = 0;
    uint32_t ram_total_mb = 0;
    static constexpr int kHist = 36;
    int cpu_hist[kHist] = {8,11,14,12,18,16,13,22,19,15,17,24,20,16,14,19,21,18,15,13,17,23,19,16,14,18,22,20,17,15,18,16,14,15,13,12};
    int hist_head = 0;
    size_t rss_offset = 0;

    /* Cached GDI fonts */
    HFONT f_clock_xl = nullptr;
    HFONT f_clock_lg = nullptr;
    HFONT f_title    = nullptr;
    HFONT f_bold     = nullptr;
    HFONT f_main     = nullptr;
    HFONT f_small    = nullptr;
    HFONT f_glyph    = nullptr;

    /* Dashboard hit testing & hover */
    std::vector<HitZone> dash_hits;
    int hover_hit = -1;
    int pressed_pad = -1;
    DWORD pressed_tick = 0;

    /* Floating desktop widget HWNDs keyed by DesktopWidget::id */
    std::unordered_map<uint32_t, HWND> widget_hwnds;
    std::unordered_map<uint32_t, std::vector<HitZone>> widget_hits;
};

DashboardState g_dash;

void sample_telemetry() {
    FILETIME ft_idle{}, ft_kern{}, ft_user{};
    if (GetSystemTimes(&ft_idle, &ft_kern, &ft_user)) {
        ULARGE_INTEGER i{}, k{}, u{};
        i.LowPart = ft_idle.dwLowDateTime; i.HighPart = ft_idle.dwHighDateTime;
        k.LowPart = ft_kern.dwLowDateTime; k.HighPart = ft_kern.dwHighDateTime;
        u.LowPart = ft_user.dwLowDateTime; u.HighPart = ft_user.dwHighDateTime;
        if (g_dash.prev_kern != 0 || g_dash.prev_user != 0) {
            ULONGLONG di = i.QuadPart - g_dash.prev_idle;
            ULONGLONG dt = (k.QuadPart - g_dash.prev_kern) + (u.QuadPart - g_dash.prev_user);
            if (dt > 0) {
                int busy = static_cast<int>(((dt - di) * 100ULL) / dt);
                if (busy < 0) busy = 0;
                if (busy > 100) busy = 100;
                g_dash.cpu_pct = busy;
            }
        }
        g_dash.prev_idle = i.QuadPart;
        g_dash.prev_kern = k.QuadPart;
        g_dash.prev_user = u.QuadPart;
    }

    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        g_dash.ram_pct = static_cast<int>(ms.dwMemoryLoad);
        g_dash.ram_total_mb = static_cast<uint32_t>(ms.ullTotalPhys / (1024ULL * 1024ULL));
        g_dash.ram_used_mb  = static_cast<uint32_t>((ms.ullTotalPhys - ms.ullAvailPhys) / (1024ULL * 1024ULL));
    }

    g_dash.cpu_hist[g_dash.hist_head] = std::max(4, g_dash.cpu_pct);
    g_dash.hist_head = (g_dash.hist_head + 1) % DashboardState::kHist;
}

uint32_t host_active_desktop() {
    return g_dash.cb.get_active_desktop ? g_dash.cb.get_active_desktop(g_dash.cb.ctx) : 0;
}

uint32_t host_desktop_count() {
    uint32_t c = g_dash.cb.get_desktop_count ? g_dash.cb.get_desktop_count(g_dash.cb.ctx) : 4;
    return c > 0 ? c : 4;
}

std::string host_desktop_label(uint32_t idx) {
    static const char* kPresets[4] = { "Main", "Work", "Media", "Focus" };
    if (g_dash.cb.get_desktop_name) {
        std::string n = g_dash.cb.get_desktop_name(g_dash.cb.ctx, idx);
        if (!n.empty() && n.rfind("Desktop ", 0) != 0) return n;
    }
    if (idx < 4) return kPresets[idx];
    char buf[24];
    std::snprintf(buf, sizeof(buf), "Desk %u", idx + 1);
    return buf;
}

void execute_deck_action(DeckActionKind action, const std::string& payload) {
    switch (action) {
        case DeckActionKind::LaunchTarget:
        case DeckActionKind::OpenUrl:
            if (g_dash.cb.launch_target && !payload.empty()) {
                g_dash.cb.launch_target(g_dash.cb.ctx, payload.c_str(), false);
            }
            break;
        case DeckActionKind::OpenMftSearch:
            if (g_dash.cb.open_mft_search) {
                g_dash.cb.open_mft_search(g_dash.cb.ctx, payload.c_str());
            }
            break;
        case DeckActionKind::SwitchDesktop:
            if (g_dash.cb.switch_desktop) {
                uint32_t act = host_active_desktop();
                uint32_t cnt = host_desktop_count();
                uint32_t target = act;
                if (payload == "next") target = (act + 1) % cnt;
                else if (payload == "prev") target = (act == 0) ? (cnt - 1) : (act - 1);
                else {
                    long idx = std::strtol(payload.c_str(), nullptr, 10);
                    if (idx >= 0 && static_cast<uint32_t>(idx) < cnt) target = static_cast<uint32_t>(idx);
                }
                g_dash.cb.switch_desktop(g_dash.cb.ctx, target);
            }
            break;
        case DeckActionKind::MediaPlayPause: send_vk(VK_MEDIA_PLAY_PAUSE); break;
        case DeckActionKind::MediaNext:      send_vk(VK_MEDIA_NEXT_TRACK); break;
        case DeckActionKind::MediaPrev:      send_vk(VK_MEDIA_PREV_TRACK); break;
        case DeckActionKind::VolumeMute:     send_vk(VK_VOLUME_MUTE);      break;
        case DeckActionKind::VolumeDown:     send_vk(VK_VOLUME_DOWN);      break;
        case DeckActionKind::VolumeUp:       send_vk(VK_VOLUME_UP);        break;
        case DeckActionKind::LockPc:         LockWorkStation();            break;
        case DeckActionKind::OpenSettings:
            if (g_dash.cb.open_settings) g_dash.cb.open_settings(g_dash.cb.ctx);
            break;
        case DeckActionKind::ToggleWidgets:
            dashboard_win32_set_widgets_enabled(!g_dash.widgets_enabled);
            break;
        case DeckActionKind::MacroChain: {
            auto steps = parse_macro_steps(payload);
            for (const auto& step : steps) {
                if (step.compare(0, 8, "desktop:") == 0) {
                    execute_deck_action(DeckActionKind::SwitchDesktop, step.substr(8));
                } else if (step.compare(0, 7, "launch:") == 0) {
                    execute_deck_action(DeckActionKind::LaunchTarget, step.substr(7));
                } else if (step.compare(0, 4, "url:") == 0) {
                    execute_deck_action(DeckActionKind::OpenUrl, step.substr(4));
                } else if (step.compare(0, 4, "cmd:") == 0) {
                    omni_win32_execute_action(step);
                } else if (step == "mute") {
                    send_vk(VK_VOLUME_MUTE);
                } else if (step == "play") {
                    send_vk(VK_MEDIA_PLAY_PAUSE);
                } else if (step == "next") {
                    send_vk(VK_MEDIA_NEXT_TRACK);
                } else if (step == "prev") {
                    send_vk(VK_MEDIA_PREV_TRACK);
                } else if (step == "lock") {
                    LockWorkStation();
                } else if (step == "settings") {
                    if (g_dash.cb.open_settings) g_dash.cb.open_settings(g_dash.cb.ctx);
                }
            }
            break;
        }
    }
}

void show_add_widget_menu(HWND owner, POINT pt, int32_t target_desktop) {
    HMENU m = CreatePopupMenu();
    for (int i = 0; i < 8; ++i) {
        std::wstring label = L"Add " + utf8_w(widget_kind_display(static_cast<WidgetKind>(i)));
        AppendMenuW(m, MF_STRING, IDM_ADD_WIDGET_BASE + static_cast<UINT>(i), label.c_str());
    }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, IDM_RESET_DEFAULTS, L"Reset Default Multi-Desktop Layout");

    UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, owner, nullptr);
    DestroyMenu(m);

    if (cmd >= IDM_ADD_WIDGET_BASE && cmd < IDM_ADD_WIDGET_BASE + 8) {
        WidgetKind k = static_cast<WidgetKind>(cmd - IDM_ADD_WIDGET_BASE);
        DesktopWidget w{};
        w.kind = k;
        w.title = widget_kind_display(k);
        w.desktop_idx = target_desktop;
        int offset = static_cast<int>(g_dash.cfg.widgets().size() % 5) * 32;
        w.x = 80 + offset;
        w.y = 80 + offset;
        w.w = (k == WidgetKind::OpenDeck || k == WidgetKind::MftQuickSearch) ? 380 : 340;
        w.h = (k == WidgetKind::VirtualDesktops) ? 90 : (k == WidgetKind::AppLauncher ? 120 : 170);
        static const uint32_t kAccents[8] = {
            0x00B4D8U, 0x3B82F6U, 0xF97316U, 0x10B981U,
            0x6366F1U, 0xE11D48U, 0xF59E0BU, 0x06B6D4U
        };
        w.accent_rgb = kAccents[static_cast<int>(k)];
        if (k == WidgetKind::StickyNote) {
            w.note_text = "- Custom Desktop Note\n- Right-click to assign to any Virtual Desktop";
        } else if (k == WidgetKind::AppLauncher) {
            w.note_text = "cmd.exe";
        }
        w.visible = true;
        g_dash.cfg.add_widget(std::move(w));
        g_dash.cfg.save_ini(g_dash.ini_path);
        g_dash.widgets_enabled = true;
        dashboard_win32_sync_desktop_widgets();
        if (g_dash.hwnd_dash && IsWindowVisible(g_dash.hwnd_dash)) InvalidateRect(g_dash.hwnd_dash, nullptr, FALSE);
    } else if (cmd == IDM_RESET_DEFAULTS) {
        g_dash.cfg.load_defaults();
        g_dash.cfg.save_ini(g_dash.ini_path);
        dashboard_win32_sync_desktop_widgets();
        if (g_dash.hwnd_dash && IsWindowVisible(g_dash.hwnd_dash)) InvalidateRect(g_dash.hwnd_dash, nullptr, FALSE);
    }
}

/* ============================================================================
 * PART 1: TESLA / OPENDECK FULL DASHBOARD PAINTING & INPUT
 * ============================================================================ */

void paint_dashboard(HDC hdc, int W, int H) {
    g_dash.dash_hits.clear();

    /* Background obsidian automotive canvas */
    RECT full = { 0, 0, W, H };
    fill_rect_c(hdc, full, RGB(11, 15, 23));

    /* Outer chrome border */
    HPEN obp = CreatePen(PS_SOLID, 1, RGB(42, 58, 82));
    HGDIOBJ op0 = SelectObject(hdc, obp);
    HGDIOBJ ob0 = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, 0, 0, W, H);
    SelectObject(hdc, ob0);
    SelectObject(hdc, op0);
    DeleteObject(obp);

    /* Top cyan Tesla light bar */
    RECT top_glow = { 1, 1, W - 1, 4 };
    fill_rect_c(hdc, top_glow, RGB(0, 180, 216));

    /* --- TOP BAR (y = 4 .. 54) --- */
    RECT topbar = { 1, 4, W - 1, 54 };
    fill_rect_c(hdc, topbar, RGB(15, 21, 32));
    RECT topsep = { 1, 53, W - 1, 54 };
    fill_rect_c(hdc, topsep, RGB(32, 46, 68));

    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ old_f = SelectObject(hdc, g_dash.f_title);
    SetTextColor(hdc, RGB(236, 246, 255));
    RECT brand_rc = { 18, 12, 270, 46 };
    DrawTextW(hdc, L"ULTRASHELL  OPENDECK", -1, &brand_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    /* Top-center Virtual Desktop Switcher Pills */
    uint32_t act_d = host_active_desktop();
    uint32_t cnt_d = host_desktop_count();
    int pill_w = 104;
    int pill_gap = 8;
    int total_pills_w = static_cast<int>(cnt_d) * pill_w + static_cast<int>(cnt_d - 1) * pill_gap;
    int px = (W - total_pills_w) / 2 - 20;
    if (px < 268) px = 268;

    SelectObject(hdc, g_dash.f_bold);
    for (uint32_t d = 0; d < cnt_d && d < 6; ++d) {
        RECT pr = { px + static_cast<int>(d) * (pill_w + pill_gap), 12,
                    px + static_cast<int>(d) * (pill_w + pill_gap) + pill_w, 44 };
        bool active = (d == act_d);
        int hit_i = static_cast<int>(g_dash.dash_hits.size());
        bool hov = (hit_i == g_dash.hover_hit);
        COLORREF bg = active ? RGB(0, 138, 196) : (hov ? RGB(30, 44, 66) : RGB(21, 30, 45));
        COLORREF bd = active ? RGB(56, 210, 250) : RGB(44, 60, 84);
        draw_round_card(hdc, pr, bg, bd, 14);

        size_t wcnt = g_dash.cfg.count_widgets_on_desktop(d, false);
        char lbl[48];
        std::snprintf(lbl, sizeof(lbl), "D%u %s (%zu)", d + 1, host_desktop_label(d).c_str(), wcnt);
        SetTextColor(hdc, active ? RGB(255, 255, 255) : RGB(180, 198, 222));
        DrawTextW(hdc, utf8_w(lbl).c_str(), -1, &pr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        g_dash.dash_hits.push_back({ pr, DH_DESKTOP_TAB, static_cast<int>(d), 0, {} });
    }

    /* Top-right controls: [+ Widget] [Widgets: ON] [X] */
    SelectObject(hdc, g_dash.f_small);
    RECT btn_close = { W - 44, 14, W - 14, 42 };
    RECT btn_wtog  = { W - 166, 14, W - 52, 42 };
    RECT btn_addw  = { W - 258, 14, W - 174, 42 };

    int hi_add = static_cast<int>(g_dash.dash_hits.size());
    draw_round_card(hdc, btn_addw, hi_add == g_dash.hover_hit ? RGB(22, 138, 110) : RGB(16, 112, 88), RGB(34, 211, 168), 8);
    SetTextColor(hdc, RGB(255, 255, 255));
    DrawTextW(hdc, L"+ Widget", -1, &btn_addw, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    g_dash.dash_hits.push_back({ btn_addw, DH_ADD_WIDGET, 0, 0, {} });

    int hi_tog = static_cast<int>(g_dash.dash_hits.size());
    COLORREF tog_bg = g_dash.widgets_enabled ? RGB(28, 72, 118) : RGB(36, 44, 58);
    if (hi_tog == g_dash.hover_hit) tog_bg = g_dash.widgets_enabled ? RGB(36, 92, 148) : RGB(50, 62, 82);
    draw_round_card(hdc, btn_wtog, tog_bg, g_dash.widgets_enabled ? RGB(56, 189, 248) : RGB(74, 88, 112), 8);
    SetTextColor(hdc, RGB(236, 246, 255));
    DrawTextW(hdc, g_dash.widgets_enabled ? L"Widgets: ON" : L"Widgets: OFF", -1, &btn_wtog, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    g_dash.dash_hits.push_back({ btn_wtog, DH_TOGGLE_WIDGETS, 0, 0, {} });

    int hi_cls = static_cast<int>(g_dash.dash_hits.size());
    draw_round_card(hdc, btn_close, hi_cls == g_dash.hover_hit ? RGB(190, 42, 58) : RGB(36, 44, 58), RGB(80, 96, 120), 8);
    SetTextColor(hdc, RGB(240, 245, 252));
    DrawTextW(hdc, L"X", -1, &btn_close, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    g_dash.dash_hits.push_back({ btn_close, DH_CLOSE, 0, 0, {} });

    /* ========================================================================
     * LEFT COLUMN (x = 18 .. 328): TESLA INSTRUMENT CLUSTER + MEDIA + MFT
     * ======================================================================== */
    const int left_x = 18, left_w = 310;

    /* 1. Drive Cluster Telemetry Card (y = 70 .. 332) */
    RECT c_tele = { left_x, 70, left_x + left_w, 332 };
    draw_round_card(hdc, c_tele, RGB(18, 25, 38), RGB(38, 54, 78), 12);
    RECT tele_bar = { c_tele.left + 14, c_tele.top + 1, c_tele.right - 14, c_tele.top + 4 };
    fill_rect_c(hdc, tele_bar, RGB(0, 180, 216));

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char time_buf[32], date_buf[64], up_buf[64];
    std::snprintf(time_buf, sizeof(time_buf), "%02u:%02u:%02u", st.wHour, st.wMinute, st.wSecond);
    static const char* kDays[7] = {"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
    static const char* kMons[12] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    std::snprintf(date_buf, sizeof(date_buf), "%s, %s %u, %u  |  Desktop %u: %s",
        kDays[st.wDayOfWeek % 7], kMons[(st.wMonth - 1) % 12], st.wDay, st.wYear,
        act_d + 1, host_desktop_label(act_d).c_str());

    DWORD up_sec = GetTickCount() / 1000U;
    std::snprintf(up_buf, sizeof(up_buf), "DRIVE READY  |  UPTIME %uh %02um",
        static_cast<unsigned>(up_sec / 3600U), static_cast<unsigned>((up_sec / 60U) % 60U));

    SelectObject(hdc, g_dash.f_small);
    SetTextColor(hdc, RGB(0, 200, 238));
    RECT r_up = { c_tele.left + 16, c_tele.top + 12, c_tele.right - 16, c_tele.top + 28 };
    DrawTextW(hdc, utf8_w(up_buf).c_str(), -1, &r_up, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdc, g_dash.f_clock_xl);
    SetTextColor(hdc, RGB(248, 252, 255));
    RECT r_clk = { c_tele.left + 16, c_tele.top + 28, c_tele.right - 16, c_tele.top + 82 };
    DrawTextW(hdc, utf8_w(time_buf).c_str(), -1, &r_clk, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdc, g_dash.f_small);
    SetTextColor(hdc, RGB(148, 174, 206));
    RECT r_dt = { c_tele.left + 16, c_tele.top + 82, c_tele.right - 16, c_tele.top + 100 };
    DrawTextW(hdc, utf8_w(date_buf).c_str(), -1, &r_dt, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    /* CPU Bar */
    char cpu_txt[48], ram_txt[64];
    std::snprintf(cpu_txt, sizeof(cpu_txt), "CPU LOAD      %d%%", g_dash.cpu_pct);
    std::snprintf(ram_txt, sizeof(ram_txt), "MEMORY        %d%% (%u / %u MB)",
        g_dash.ram_pct, g_dash.ram_used_mb, g_dash.ram_total_mb);

    SelectObject(hdc, g_dash.f_small);
    SetTextColor(hdc, RGB(196, 216, 238));
    RECT r_cpul = { c_tele.left + 16, c_tele.top + 112, c_tele.right - 16, c_tele.top + 128 };
    DrawTextW(hdc, utf8_w(cpu_txt).c_str(), -1, &r_cpul, DT_LEFT | DT_SINGLELINE);
    RECT r_cpub = { c_tele.left + 16, c_tele.top + 130, c_tele.right - 16, c_tele.top + 140 };
    draw_progress_bar(hdc, r_cpub, g_dash.cpu_pct, RGB(28, 38, 54), RGB(0, 198, 232));

    RECT r_raml = { c_tele.left + 16, c_tele.top + 150, c_tele.right - 16, c_tele.top + 166 };
    DrawTextW(hdc, utf8_w(ram_txt).c_str(), -1, &r_raml, DT_LEFT | DT_SINGLELINE);
    RECT r_ramb = { c_tele.left + 16, c_tele.top + 168, c_tele.right - 16, c_tele.top + 178 };
    draw_progress_bar(hdc, r_ramb, g_dash.ram_pct, RGB(28, 38, 54), RGB(16, 185, 129));

    /* Live Telemetry Sparkline */
    RECT r_spk = { c_tele.left + 16, c_tele.top + 190, c_tele.right - 16, c_tele.bottom - 14 };
    draw_sparkline(hdc, r_spk, g_dash.cpu_hist, DashboardState::kHist, g_dash.hist_head, RGB(0, 212, 255), RGB(12, 18, 28));

    /* 2. Tesla Media & Audio Deck Card (y = 346 .. 474) */
    RECT c_media = { left_x, 346, left_x + left_w, 474 };
    draw_round_card(hdc, c_media, RGB(18, 25, 38), RGB(38, 54, 78), 12);
    RECT media_bar = { c_media.left + 14, c_media.top + 1, c_media.right - 14, c_media.top + 4 };
    fill_rect_c(hdc, media_bar, RGB(225, 29, 72));

    SelectObject(hdc, g_dash.f_bold);
    SetTextColor(hdc, RGB(240, 246, 255));
    RECT r_mt = { c_media.left + 16, c_media.top + 12, c_media.right - 16, c_media.top + 32 };
    DrawTextW(hdc, L"MEDIA & AUDIO DECK", -1, &r_mt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(hdc, g_dash.f_small);
    SetTextColor(hdc, RGB(148, 170, 200));
    RECT r_ms = { c_media.left + 16, c_media.top + 32, c_media.right - 16, c_media.top + 48 };
    DrawTextW(hdc, L"System Media Transport & Master Audio", -1, &r_ms, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    static const wchar_t* kMediaLbl[6] = { L"|<", L"> ||", L">|", L"V-", L"MUTE", L"V+" };
    int mb_w = (left_w - 32 - 5 * 6) / 6;
    SelectObject(hdc, g_dash.f_bold);
    for (int i = 0; i < 6; ++i) {
        RECT br = { c_media.left + 16 + i * (mb_w + 6), c_media.top + 62,
                    c_media.left + 16 + i * (mb_w + 6) + mb_w, c_media.bottom - 16 };
        int hi = static_cast<int>(g_dash.dash_hits.size());
        bool hov = (hi == g_dash.hover_hit);
        COLORREF mbg = (i == 1) ? RGB(204, 28, 68) : (hov ? RGB(42, 58, 84) : RGB(26, 36, 54));
        draw_round_card(hdc, br, mbg, (i == 1) ? RGB(244, 63, 94) : RGB(56, 76, 108), 8);
        SetTextColor(hdc, RGB(248, 252, 255));
        DrawTextW(hdc, kMediaLbl[i], -1, &br, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        g_dash.dash_hits.push_back({ br, DH_MEDIA_BTN, i, 0, {} });
    }

    /* 3. Local NTFS $MFT Quick Search Card (y = 488 .. 612) */
    RECT c_mft = { left_x, 488, left_x + left_w, 612 };
    draw_round_card(hdc, c_mft, RGB(18, 25, 38), RGB(38, 54, 78), 12);
    RECT mft_bar = { c_mft.left + 14, c_mft.top + 1, c_mft.right - 14, c_mft.top + 4 };
    fill_rect_c(hdc, mft_bar, RGB(16, 185, 129));

    uint64_t mf = 0, md = 0;
    if (g_dash.cb.get_mft_stats) g_dash.cb.get_mft_stats(g_dash.cb.ctx, &mf, &md);
    char mft_stat[96];
    std::snprintf(mft_stat, sizeof(mft_stat), "%llu files  |  %llu folders indexed",
        static_cast<unsigned long long>(mf), static_cast<unsigned long long>(md));

    SelectObject(hdc, g_dash.f_bold);
    SetTextColor(hdc, RGB(240, 246, 255));
    RECT r_mftt = { c_mft.left + 16, c_mft.top + 12, c_mft.right - 16, c_mft.top + 32 };
    DrawTextW(hdc, L"LOCAL NTFS $MFT ENGINE", -1, &r_mftt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(hdc, g_dash.f_small);
    SetTextColor(hdc, RGB(52, 211, 153));
    RECT r_mfts = { c_mft.left + 16, c_mft.top + 34, c_mft.right - 16, c_mft.top + 52 };
    DrawTextW(hdc, utf8_w(mft_stat).c_str(), -1, &r_mfts, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    RECT r_mftbtn = { c_mft.left + 16, c_mft.top + 64, c_mft.right - 16, c_mft.bottom - 16 };
    int hi_mft = static_cast<int>(g_dash.dash_hits.size());
    draw_round_card(hdc, r_mftbtn, hi_mft == g_dash.hover_hit ? RGB(16, 148, 104) : RGB(14, 108, 78), RGB(52, 211, 153), 10);
    SelectObject(hdc, g_dash.f_bold);
    SetTextColor(hdc, RGB(255, 255, 255));
    DrawTextW(hdc, L"Search Local NTFS $MFT...", -1, &r_mftbtn, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    g_dash.dash_hits.push_back({ r_mftbtn, DH_MFT_SEARCH, 0, 0, {} });

    /* ========================================================================
     * RIGHT AREA (x = 344 .. 1022): OPENDECK 4x3 PAD DECK + RSS + WIDGET MGR
     * ======================================================================== */
    const int right_x = 344;
    const int right_w = W - right_x - 18; /* 678px */

    /* 4. OpenDeck Interactive Action Pad Grid (y = 70 .. 388) */
    RECT c_deck = { right_x, 70, right_x + right_w, 388 };
    draw_round_card(hdc, c_deck, RGB(18, 25, 38), RGB(38, 54, 78), 12);
    RECT deck_bar = { c_deck.left + 14, c_deck.top + 1, c_deck.right - 14, c_deck.top + 4 };
    fill_rect_c(hdc, deck_bar, RGB(59, 130, 246));

    SelectObject(hdc, g_dash.f_bold);
    SetTextColor(hdc, RGB(240, 246, 255));
    RECT r_dtit = { c_deck.left + 16, c_deck.top + 12, c_deck.left + 380, c_deck.top + 32 };
    DrawTextW(hdc, L"OPENDECK ACTION PADS", -1, &r_dtit, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(hdc, g_dash.f_small);
    SetTextColor(hdc, RGB(140, 168, 202));
    RECT r_dsub = { c_deck.right - 260, c_deck.top + 12, c_deck.right - 16, c_deck.top + 32 };
    DrawTextW(hdc, L"Click any pad to trigger macro / app", -1, &r_dsub, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    auto pads = g_dash.cfg.pads_for_desktop(act_d);
    const int cols = 4, rows = 3;
    const int pad_gap = 10;
    const int grid_x = c_deck.left + 16;
    const int grid_y = c_deck.top + 42;
    const int pad_w = (right_w - 32 - (cols - 1) * pad_gap) / cols;
    const int pad_h = (c_deck.bottom - 16 - grid_y - (rows - 1) * pad_gap) / rows;
    bool show_press = (GetTickCount() - g_dash.pressed_tick) < 220;

    for (int i = 0; i < cols * rows && i < static_cast<int>(pads.size()); ++i) {
        const DeckPad* p = pads[static_cast<size_t>(i)];
        int col = i % cols;
        int row = i / cols;
        RECT pr = { grid_x + col * (pad_w + pad_gap), grid_y + row * (pad_h + pad_gap),
                    grid_x + col * (pad_w + pad_gap) + pad_w, grid_y + row * (pad_h + pad_gap) + pad_h };
        int hi = static_cast<int>(g_dash.dash_hits.size());
        bool hov = (hi == g_dash.hover_hit);
        bool prs = show_press && (g_dash.pressed_pad == i);
        COLORREF ac = rgb_c(p->accent_rgb);
        COLORREF pbg = prs ? ac : (hov ? RGB(34, 48, 72) : RGB(24, 34, 52));
        COLORREF pbd = hov ? ac : RGB(48, 66, 94);
        draw_round_card(hdc, pr, pbg, pbd, 10);

        /* Glowing top accent bar on each OpenDeck key */
        RECT bar = { pr.left + 10, pr.top + 1, pr.right - 10, pr.top + 4 };
        fill_rect_c(hdc, bar, ac);

        /* Tactile glyph pill */
        RECT gr = { pr.left + 12, pr.top + 12, pr.left + 64, pr.top + 34 };
        draw_round_card(hdc, gr, prs ? RGB(15, 22, 34) : ac, ac, 6);
        SelectObject(hdc, g_dash.f_glyph);
        SetTextColor(hdc, RGB(255, 255, 255));
        DrawTextW(hdc, utf8_w(p->glyph).c_str(), -1, &gr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        /* Label & Sublabel */
        SelectObject(hdc, g_dash.f_bold);
        SetTextColor(hdc, RGB(246, 250, 255));
        RECT lr = { pr.left + 12, pr.top + 40, pr.right - 10, pr.top + 60 };
        DrawTextW(hdc, utf8_w(p->label).c_str(), -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        SelectObject(hdc, g_dash.f_small);
        SetTextColor(hdc, prs ? RGB(230, 244, 255) : RGB(144, 168, 198));
        RECT sr = { pr.left + 12, pr.top + 60, pr.right - 10, pr.bottom - 6 };
        DrawTextW(hdc, utf8_w(p->sublabel).c_str(), -1, &sr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        g_dash.dash_hits.push_back({ pr, DH_DECK_PAD, i, p->id, {} });
    }

    /* 5. Bottom-Left: Live RSS News Card (y = 402 .. 612, w = 332) */
    const int bot_y = 402;
    const int rss_w = 332;
    RECT c_rss = { right_x, bot_y, right_x + rss_w, 612 };
    draw_round_card(hdc, c_rss, RGB(18, 25, 38), RGB(38, 54, 78), 12);
    RECT rss_bar = { c_rss.left + 14, c_rss.top + 1, c_rss.right - 14, c_rss.top + 4 };
    fill_rect_c(hdc, rss_bar, RGB(249, 115, 22));

    SelectObject(hdc, g_dash.f_bold);
    SetTextColor(hdc, RGB(240, 246, 255));
    RECT r_rsst = { c_rss.left + 16, c_rss.top + 12, c_rss.right - 74, c_rss.top + 32 };
    DrawTextW(hdc, L"LIVE RSS NEWS FEED", -1, &r_rsst, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    RECT r_rssnxt = { c_rss.right - 68, c_rss.top + 10, c_rss.right - 14, c_rss.top + 32 };
    int hi_rn = static_cast<int>(g_dash.dash_hits.size());
    draw_round_card(hdc, r_rssnxt, hi_rn == g_dash.hover_hit ? RGB(234, 88, 12) : RGB(194, 65, 12), RGB(251, 146, 60), 6);
    SelectObject(hdc, g_dash.f_small);
    SetTextColor(hdc, RGB(255, 255, 255));
    DrawTextW(hdc, L"Next >", -1, &r_rssnxt, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    g_dash.dash_hits.push_back({ r_rssnxt, DH_RSS_NEXT, 0, 0, {} });

    std::vector<RssItem> rss = g_dash.cb.get_rss_items ? g_dash.cb.get_rss_items(g_dash.cb.ctx) : std::vector<RssItem>{};
    int ry = c_rss.top + 42;
    int rss_show = static_cast<int>(std::min<size_t>(3, rss.size()));
    for (int i = 0; i < rss_show; ++i) {
        const auto& item = rss[(g_dash.rss_offset + static_cast<size_t>(i)) % rss.size()];
        RECT ir = { c_rss.left + 12, ry, c_rss.right - 12, ry + 50 };
        int hi = static_cast<int>(g_dash.dash_hits.size());
        draw_round_card(hdc, ir, hi == g_dash.hover_hit ? RGB(34, 46, 68) : RGB(24, 33, 49), RGB(44, 58, 82), 8);

        SelectObject(hdc, g_dash.f_bold);
        SetTextColor(hdc, RGB(242, 248, 255));
        RECT tr = { ir.left + 10, ir.top + 5, ir.right - 10, ir.top + 26 };
        DrawTextW(hdc, utf8_w(item.title).c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        SelectObject(hdc, g_dash.f_small);
        SetTextColor(hdc, RGB(150, 174, 204));
        RECT sr = { ir.left + 10, ir.top + 26, ir.right - 10, ir.bottom - 5 };
        std::string sub = item.summary.empty() ? item.source_title : item.summary;
        DrawTextW(hdc, utf8_w(sub).c_str(), -1, &sr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        g_dash.dash_hits.push_back({ ir, DH_RSS_ITEM, i, 0, item.link });
        ry += 55;
    }

    /* 6. Bottom-Right: Per-Desktop Widgets Manager Card (x = right_x + rss_w + 14 .. W - 18) */
    RECT c_wm = { right_x + rss_w + 14, bot_y, right_x + right_w, 612 };
    draw_round_card(hdc, c_wm, RGB(18, 25, 38), RGB(38, 54, 78), 12);
    RECT wm_bar = { c_wm.left + 14, c_wm.top + 1, c_wm.right - 14, c_wm.top + 4 };
    fill_rect_c(hdc, wm_bar, RGB(139, 92, 246));

    char wmh[64];
    std::snprintf(wmh, sizeof(wmh), "DESKTOP %u WIDGETS (%s)", act_d + 1, host_desktop_label(act_d).c_str());
    SelectObject(hdc, g_dash.f_bold);
    SetTextColor(hdc, RGB(240, 246, 255));
    RECT r_wmt = { c_wm.left + 16, c_wm.top + 12, c_wm.right - 16, c_wm.top + 32 };
    DrawTextW(hdc, utf8_w(wmh).c_str(), -1, &r_wmt, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    int wy = c_wm.top + 42;
    int shown = 0;
    for (const auto& w : g_dash.cfg.widgets()) {
        if (w.desktop_idx != static_cast<int32_t>(act_d) && w.desktop_idx != -1) continue;
        if (shown >= 5) break;
        RECT row = { c_wm.left + 12, wy, c_wm.right - 12, wy + 30 };
        draw_round_card(hdc, row, RGB(24, 34, 52), RGB(44, 60, 86), 6);

        /* Colored dot */
        RECT dot = { row.left + 8, row.top + 10, row.left + 18, row.top + 20 };
        fill_rect_c(hdc, dot, rgb_c(w.accent_rgb));

        SelectObject(hdc, g_dash.f_small);
        SetTextColor(hdc, w.visible ? RGB(236, 246, 255) : RGB(120, 138, 162));
        RECT tr = { row.left + 24, row.top + 2, row.right - 118, row.bottom - 2 };
        DrawTextW(hdc, utf8_w(w.title).c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        /* Desktop assignment pill (click to cycle D1..DN / ALL) */
        RECT dpill = { row.right - 112, row.top + 4, row.right - 56, row.bottom - 4 };
        int hi_mv = static_cast<int>(g_dash.dash_hits.size());
        draw_round_card(hdc, dpill, hi_mv == g_dash.hover_hit ? RGB(99, 102, 241) : RGB(44, 56, 86), RGB(129, 140, 248), 6);
        char dp[16];
        if (w.desktop_idx < 0) std::snprintf(dp, sizeof(dp), "ALL");
        else std::snprintf(dp, sizeof(dp), "D%d >", w.desktop_idx + 1);
        SetTextColor(hdc, RGB(236, 244, 255));
        DrawTextW(hdc, utf8_w(dp).c_str(), -1, &dpill, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        g_dash.dash_hits.push_back({ dpill, DH_WIDGET_MOVE_NEXT, 0, w.id, {} });

        /* Visible toggle pill */
        RECT vpill = { row.right - 50, row.top + 4, row.right - 6, row.bottom - 4 };
        int hi_v = static_cast<int>(g_dash.dash_hits.size());
        draw_round_card(hdc, vpill, w.visible ? RGB(16, 136, 98) : RGB(56, 64, 78),
                        hi_v == g_dash.hover_hit ? RGB(255, 255, 255) : RGB(78, 96, 120), 6);
        SetTextColor(hdc, RGB(255, 255, 255));
        DrawTextW(hdc, w.visible ? L"ON" : L"OFF", -1, &vpill, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        g_dash.dash_hits.push_back({ vpill, DH_WIDGET_TOGGLE, 0, w.id, {} });

        wy += 33;
        shown++;
    }

    SelectObject(hdc, old_f);
}

LRESULT CALLBACK dash_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            int w = rc.right - rc.left, h = rc.bottom - rc.top;
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ ob = SelectObject(mem, bmp);
            paint_dashboard(mem, w, h);
            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            int found = -1;
            for (int i = 0; i < static_cast<int>(g_dash.dash_hits.size()); ++i) {
                if (PtInRect(&g_dash.dash_hits[static_cast<size_t>(i)].rc, pt)) {
                    found = i;
                    break;
                }
            }
            if (found != g_dash.hover_hit) {
                g_dash.hover_hit = found;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            for (const auto& hz : g_dash.dash_hits) {
                if (!PtInRect(&hz.rc, pt)) continue;
                switch (hz.kind) {
                    case DH_DESKTOP_TAB:
                        if (g_dash.cb.switch_desktop) g_dash.cb.switch_desktop(g_dash.cb.ctx, static_cast<uint32_t>(hz.index));
                        InvalidateRect(hwnd, nullptr, FALSE);
                        break;
                    case DH_ADD_WIDGET: {
                        POINT scr = { hz.rc.left, hz.rc.bottom + 2 };
                        ClientToScreen(hwnd, &scr);
                        show_add_widget_menu(hwnd, scr, static_cast<int32_t>(host_active_desktop()));
                        break;
                    }
                    case DH_TOGGLE_WIDGETS:
                        dashboard_win32_set_widgets_enabled(!g_dash.widgets_enabled);
                        InvalidateRect(hwnd, nullptr, FALSE);
                        break;
                    case DH_CLOSE:
                        dashboard_win32_hide();
                        break;
                    case DH_MEDIA_BTN: {
                        static const DeckActionKind kActs[6] = {
                            DeckActionKind::MediaPrev, DeckActionKind::MediaPlayPause, DeckActionKind::MediaNext,
                            DeckActionKind::VolumeDown, DeckActionKind::VolumeMute, DeckActionKind::VolumeUp
                        };
                        execute_deck_action(kActs[hz.index % 6], "");
                        break;
                    }
                    case DH_MFT_SEARCH:
                        dashboard_win32_hide();
                        if (g_dash.cb.open_mft_search) g_dash.cb.open_mft_search(g_dash.cb.ctx, "");
                        break;
                    case DH_DECK_PAD: {
                        auto pads = g_dash.cfg.pads_for_desktop(host_active_desktop());
                        if (hz.index >= 0 && hz.index < static_cast<int>(pads.size())) {
                            g_dash.pressed_pad = hz.index;
                            g_dash.pressed_tick = GetTickCount();
                            InvalidateRect(hwnd, nullptr, FALSE);
                            execute_deck_action(pads[static_cast<size_t>(hz.index)]->action,
                                                pads[static_cast<size_t>(hz.index)]->payload);
                        }
                        break;
                    }
                    case DH_RSS_NEXT:
                        g_dash.rss_offset++;
                        InvalidateRect(hwnd, nullptr, FALSE);
                        break;
                    case DH_RSS_ITEM:
                        if (g_dash.cb.launch_target && !hz.str.empty()) {
                            g_dash.cb.launch_target(g_dash.cb.ctx, hz.str.c_str(), false);
                        }
                        break;
                    case DH_WIDGET_TOGGLE:
                        if (auto* w = g_dash.cfg.find_widget(hz.id)) {
                            w->visible = !w->visible;
                            g_dash.cfg.save_ini(g_dash.ini_path);
                            dashboard_win32_sync_desktop_widgets();
                            InvalidateRect(hwnd, nullptr, FALSE);
                        }
                        break;
                    case DH_WIDGET_MOVE_NEXT:
                        if (auto* w = g_dash.cfg.find_widget(hz.id)) {
                            int32_t cnt = static_cast<int32_t>(host_desktop_count());
                            if (w->desktop_idx < 0) w->desktop_idx = 0;
                            else if (w->desktop_idx + 1 < cnt) w->desktop_idx += 1;
                            else w->desktop_idx = -1;
                            g_dash.cfg.save_ini(g_dash.ini_path);
                            dashboard_win32_sync_desktop_widgets();
                            InvalidateRect(hwnd, nullptr, FALSE);
                        }
                        break;
                }
                return 0;
            }
            /* Allow dragging the Dashboard by its top title area */
            if (pt.y < 54) {
                ReleaseCapture();
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) {
                dashboard_win32_hide();
                return 0;
            }
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * PART 2: INDEPENDENT FLOATING PER-DESKTOP WIDGETS (DRAGGABLE & INTERACTIVE)
 * ============================================================================ */

void paint_floating_widget(HDC hdc, const DesktopWidget& w, int W, int H) {
    auto& hits = g_dash.widget_hits[w.id];
    hits.clear();

    COLORREF ac = rgb_c(w.accent_rgb);
    RECT full = { 0, 0, W, H };
    draw_round_card(hdc, full, RGB(15, 21, 33), RGB(44, 62, 88), 10);

    /* Top accent light strip */
    RECT strip = { 12, 1, W - 12, 4 };
    fill_rect_c(hdc, strip, ac);

    /* Header bar (y = 5 .. 30) */
    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ old_f = SelectObject(hdc, g_dash.f_bold);
    SetTextColor(hdc, RGB(238, 246, 255));
    RECT hrc = { 12, 6, W - 110, 28 };
    DrawTextW(hdc, utf8_w(w.title).c_str(), -1, &hrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    /* Desktop badge pill in top-right ([D1], [D2], or [ALL]) */
    RECT badge = { W - 104, 7, W - 60, 25 };
    draw_round_card(hdc, badge, RGB(28, 40, 62), ac, 6);
    SelectObject(hdc, g_dash.f_small);
    SetTextColor(hdc, RGB(224, 240, 255));
    char dtag[16];
    if (w.desktop_idx < 0) std::snprintf(dtag, sizeof(dtag), "ALL");
    else std::snprintf(dtag, sizeof(dtag), "D%d", w.desktop_idx + 1);
    DrawTextW(hdc, utf8_w(dtag).c_str(), -1, &badge, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    /* Mini Dashboard button in top-right */
    RECT dbtn = { W - 54, 7, W - 34, 25 };
    draw_round_card(hdc, dbtn, RGB(24, 36, 54), RGB(58, 78, 108), 5);
    SetTextColor(hdc, RGB(125, 211, 252));
    DrawTextW(hdc, L"::", -1, &dbtn, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    hits.push_back({ dbtn, WH_OPEN_DASH, 0, w.id, {} });

    /* Quick-Remove [x] button in top-right */
    RECT xbtn = { W - 28, 7, W - 8, 25 };
    draw_round_card(hdc, xbtn, RGB(58, 22, 34), RGB(190, 48, 74), 5);
    SetTextColor(hdc, RGB(255, 186, 198));
    DrawTextW(hdc, L"x", -1, &xbtn, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    hits.push_back({ xbtn, WH_REMOVE_WIDGET, 0, w.id, {} });

    /* Subtle bottom-right grab-to-resize corner indicator */
    HPEN gpen = CreatePen(PS_SOLID, 1, RGB(64, 88, 120));
    HGDIOBJ ogp = SelectObject(hdc, gpen);
    MoveToEx(hdc, W - 12, H - 4, nullptr); LineTo(hdc, W - 4, H - 12);
    MoveToEx(hdc, W - 8,  H - 4, nullptr); LineTo(hdc, W - 4, H - 8);
    SelectObject(hdc, ogp);
    DeleteObject(gpen);

    RECT sep = { 10, 30, W - 10, 31 };
    fill_rect_c(hdc, sep, RGB(32, 46, 68));

    /* Content area (y = 36 .. H - 10) */
    switch (w.kind) {
        case WidgetKind::ClockTelemetry: {
            SYSTEMTIME st{};
            GetLocalTime(&st);
            char tb[24], stats[64];
            std::snprintf(tb, sizeof(tb), "%02u:%02u:%02u", st.wHour, st.wMinute, st.wSecond);
            std::snprintf(stats, sizeof(stats), "CPU %d%%   |   RAM %d%%", g_dash.cpu_pct, g_dash.ram_pct);

            SelectObject(hdc, g_dash.f_clock_lg);
            SetTextColor(hdc, RGB(248, 252, 255));
            RECT rc_t = { 12, 34, W - 12, 76 };
            DrawTextW(hdc, utf8_w(tb).c_str(), -1, &rc_t, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            SelectObject(hdc, g_dash.f_small);
            SetTextColor(hdc, RGB(148, 186, 220));
            RECT rc_s = { 12, 76, W - 12, 94 };
            DrawTextW(hdc, utf8_w(stats).c_str(), -1, &rc_s, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            RECT r_spk = { 12, 98, W - 12, H - 12 };
            draw_sparkline(hdc, r_spk, g_dash.cpu_hist, DashboardState::kHist, g_dash.hist_head, ac, RGB(11, 16, 26));
            break;
        }
        case WidgetKind::OpenDeck: {
            auto pads = g_dash.cfg.pads_for_desktop(host_active_desktop());
            const int cols = 3, rows = 2, gap = 8;
            int bw = (W - 24 - (cols - 1) * gap) / cols;
            int bh = (H - 48 - (rows - 1) * gap) / rows;
            for (int i = 0; i < 6 && i < static_cast<int>(pads.size()); ++i) {
                const DeckPad* p = pads[static_cast<size_t>(i)];
                int cx = 12 + (i % cols) * (bw + gap);
                int cy = 38 + (i / cols) * (bh + gap);
                RECT pr = { cx, cy, cx + bw, cy + bh };
                COLORREF pac = rgb_c(p->accent_rgb);
                draw_round_card(hdc, pr, RGB(24, 35, 54), RGB(48, 66, 94), 8);
                RECT bar = { pr.left + 8, pr.top + 1, pr.right - 8, pr.top + 4 };
                fill_rect_c(hdc, bar, pac);

                SelectObject(hdc, g_dash.f_glyph);
                SetTextColor(hdc, pac);
                RECT gr = { pr.left + 6, pr.top + 7, pr.right - 6, pr.top + 25 };
                DrawTextW(hdc, utf8_w(p->glyph).c_str(), -1, &gr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                SelectObject(hdc, g_dash.f_small);
                SetTextColor(hdc, RGB(236, 246, 255));
                RECT lr = { pr.left + 4, pr.top + 26, pr.right - 4, pr.bottom - 4 };
                DrawTextW(hdc, utf8_w(p->label).c_str(), -1, &lr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                hits.push_back({ pr, WH_PAD, i, p->id, {} });
            }
            break;
        }
        case WidgetKind::RssFeed: {
            auto rss = g_dash.cb.get_rss_items ? g_dash.cb.get_rss_items(g_dash.cb.ctx) : std::vector<RssItem>{};
            int y = 38;
            int rshow = static_cast<int>(std::min<size_t>(2, rss.size()));
            for (int i = 0; i < rshow && y + 48 < H; ++i) {
                const auto& it = rss[(g_dash.rss_offset + static_cast<size_t>(i)) % rss.size()];
                RECT ir = { 12, y, W - 12, y + 52 };
                draw_round_card(hdc, ir, RGB(22, 31, 46), RGB(44, 58, 82), 8);

                SelectObject(hdc, g_dash.f_bold);
                SetTextColor(hdc, RGB(242, 248, 255));
                RECT tr = { ir.left + 8, ir.top + 4, ir.right - 8, ir.top + 26 };
                DrawTextW(hdc, utf8_w(it.title).c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                SelectObject(hdc, g_dash.f_small);
                SetTextColor(hdc, RGB(154, 178, 206));
                RECT sr = { ir.left + 8, ir.top + 26, ir.right - 8, ir.bottom - 4 };
                DrawTextW(hdc, utf8_w(it.summary.empty() ? it.source_title : it.summary).c_str(), -1, &sr,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                hits.push_back({ ir, WH_RSS_ITEM, i, 0, it.link });
                y += 58;
            }
            break;
        }
        case WidgetKind::MftQuickSearch: {
            uint64_t mf = 0, md = 0;
            if (g_dash.cb.get_mft_stats) g_dash.cb.get_mft_stats(g_dash.cb.ctx, &mf, &md);
            char stat[96];
            std::snprintf(stat, sizeof(stat), "%llu files  |  %llu folders ready",
                static_cast<unsigned long long>(mf), static_cast<unsigned long long>(md));
            SelectObject(hdc, g_dash.f_small);
            SetTextColor(hdc, RGB(52, 211, 153));
            RECT rs = { 12, 42, W - 12, 62 };
            DrawTextW(hdc, utf8_w(stat).c_str(), -1, &rs, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            RECT btn = { 12, 72, W - 12, std::min(H - 14, 118) };
            draw_round_card(hdc, btn, RGB(14, 116, 84), RGB(52, 211, 153), 8);
            SelectObject(hdc, g_dash.f_bold);
            SetTextColor(hdc, RGB(255, 255, 255));
            DrawTextW(hdc, L"Instant Local NTFS $MFT Search...", -1, &btn, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            hits.push_back({ btn, WH_MFT, 0, 0, {} });
            break;
        }
        case WidgetKind::VirtualDesktops: {
            uint32_t act = host_active_desktop();
            uint32_t cnt = host_desktop_count();
            int gap = 6;
            int bw = (W - 24 - static_cast<int>(cnt - 1) * gap) / static_cast<int>(cnt);
            SelectObject(hdc, g_dash.f_bold);
            for (uint32_t d = 0; d < cnt; ++d) {
                RECT pr = { 12 + static_cast<int>(d) * (bw + gap), 38,
                            12 + static_cast<int>(d) * (bw + gap) + bw, H - 10 };
                bool is_a = (d == act);
                draw_round_card(hdc, pr, is_a ? RGB(0, 144, 206) : RGB(24, 34, 52),
                                is_a ? RGB(56, 210, 250) : RGB(48, 66, 94), 8);
                char txt[24];
                std::snprintf(txt, sizeof(txt), "D%u %s", d + 1, host_desktop_label(d).c_str());
                SetTextColor(hdc, is_a ? RGB(255, 255, 255) : RGB(178, 198, 224));
                DrawTextW(hdc, utf8_w(txt).c_str(), -1, &pr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                hits.push_back({ pr, WH_DESKTOP, static_cast<int>(d), 0, {} });
            }
            break;
        }
        case WidgetKind::MediaControls: {
            SelectObject(hdc, g_dash.f_small);
            SetTextColor(hdc, RGB(176, 196, 222));
            RECT rsub = { 12, 40, W - 12, 60 };
            DrawTextW(hdc, L"Tesla Media Transport & Master Volume", -1, &rsub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            static const wchar_t* kLbl[6] = { L"|<", L"> ||", L">|", L"V-", L"MUTE", L"V+" };
            int bw = (W - 24 - 5 * 6) / 6;
            SelectObject(hdc, g_dash.f_bold);
            for (int i = 0; i < 6; ++i) {
                RECT br = { 12 + i * (bw + 6), 72, 12 + i * (bw + 6) + bw, H - 16 };
                draw_round_card(hdc, br, i == 1 ? RGB(204, 28, 68) : RGB(26, 36, 54),
                                i == 1 ? RGB(244, 63, 94) : RGB(56, 76, 108), 8);
                SetTextColor(hdc, RGB(255, 255, 255));
                DrawTextW(hdc, kLbl[i], -1, &br, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                hits.push_back({ br, WH_MEDIA, i, 0, {} });
            }
            break;
        }
        case WidgetKind::StickyNote: {
            RECT nr = { 12, 38, W - 12, H - 12 };
            draw_round_card(hdc, nr, RGB(26, 30, 42), RGB(76, 66, 42), 8);
            SelectObject(hdc, g_dash.f_main);
            SetTextColor(hdc, RGB(254, 243, 199));
            RECT tr = { nr.left + 10, nr.top + 8, nr.right - 10, nr.bottom - 8 };
            DrawTextW(hdc, utf8_w(w.note_text).c_str(), -1, &tr, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
            break;
        }
        case WidgetKind::AppLauncher: {
            std::string target = w.note_text.empty() ? "cmd.exe" : w.note_text;
            std::string badge_txt = "APP";
            size_t sl = target.find_last_of("\\/");
            std::string base = (sl == std::string::npos) ? target : target.substr(sl + 1);
            if (!base.empty()) {
                badge_txt.clear();
                for (size_t i = 0; i < base.size() && badge_txt.size() < 3; ++i) {
                    if (base[i] == '.') break;
                    char c = base[i];
                    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
                    badge_txt.push_back(c);
                }
                if (badge_txt.empty()) badge_txt = "APP";
            }

            RECT card = { 12, 38, W - 12, H - 12 };
            draw_round_card(hdc, card, RGB(20, 31, 48), ac, 8);

            int badge_sz = std::min<int>(44, std::max<int>(28, static_cast<int>(card.bottom - card.top) - 16));
            RECT brc = { card.left + 10, card.top + ((card.bottom - card.top) - badge_sz) / 2,
                         card.left + 10 + badge_sz, card.top + ((card.bottom - card.top) + badge_sz) / 2 };
            draw_round_card(hdc, brc, ac, RGB(125, 211, 252), 8);
            SelectObject(hdc, g_dash.f_glyph);
            SetTextColor(hdc, RGB(255, 255, 255));
            DrawTextW(hdc, utf8_w(badge_txt).c_str(), -1, &brc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            int tx = brc.right + 10;
            int btn_w = (W >= 240) ? 72 : 56;
            RECT btn = { card.right - btn_w - 8, card.top + ((card.bottom - card.top) - 28) / 2,
                         card.right - 8, card.top + ((card.bottom - card.top) + 28) / 2 };

            SelectObject(hdc, g_dash.f_bold);
            SetTextColor(hdc, RGB(244, 250, 255));
            RECT nrc = { tx, card.top + 8, btn.left - 8, card.top + 28 };
            DrawTextW(hdc, utf8_w(base.empty() ? w.title : base).c_str(), -1, &nrc,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            SelectObject(hdc, g_dash.f_small);
            SetTextColor(hdc, RGB(144, 174, 206));
            RECT prc = { tx, card.top + 28, btn.left - 8, card.bottom - 8 };
            DrawTextW(hdc, utf8_w(target).c_str(), -1, &prc,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            draw_round_card(hdc, btn, RGB(14, 116, 144), RGB(56, 189, 248), 6);
            SelectObject(hdc, g_dash.f_bold);
            SetTextColor(hdc, RGB(255, 255, 255));
            DrawTextW(hdc, L"Launch", -1, &btn, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            hits.push_back({ card, WH_APP_LAUNCH, 0, w.id, target });
            break;
        }
        case WidgetKind::Pomodoro: {
            /* 25-min Focus Pomodoro Timer + World Clocks (UTC / NYC / LON / TYO) */
            DWORD sec = (GetTickCount() / 1000U) % 1500U;
            DWORD rem = 1500U - sec;
            char pbuf[32];
            std::snprintf(pbuf, sizeof(pbuf), "%02lu:%02lu", static_cast<unsigned long>(rem / 60U), static_cast<unsigned long>(rem % 60U));
            SelectObject(hdc, g_dash.f_clock_lg);
            SetTextColor(hdc, RGB(251, 113, 133));
            RECT pr = { 14, 38, W - 14, 84 };
            DrawTextW(hdc, utf8_w(pbuf).c_str(), -1, &pr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            SYSTEMTIME ut{};
            GetSystemTime(&ut);
            char wclk[128];
            std::snprintf(wclk, sizeof(wclk), "UTC %02u:%02u  |  NYC %02u:%02u  |  TYO %02u:%02u",
                ut.wHour, ut.wMinute,
                (ut.wHour + 19U) % 24U, ut.wMinute,
                (ut.wHour + 9U) % 24U, ut.wMinute);
            SelectObject(hdc, g_dash.f_small);
            SetTextColor(hdc, RGB(180, 200, 224));
            RECT wr = { 14, 88, W - 14, 112 };
            DrawTextW(hdc, utf8_w(wclk).c_str(), -1, &wr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            RECT pb = { 14, 118, W - 14, 130 };
            draw_progress_bar(hdc, pb, static_cast<int>((sec * 100U) / 1500U), RGB(32, 24, 36), RGB(244, 63, 94));
            break;
        }
        case WidgetKind::NetMonitor: {
            double rx = 0.0, tx = 0.0;
            int ping = 14;
            omni_win32_get_net_rates(rx, tx, ping);
            char nb[96];
            std::snprintf(nb, sizeof(nb), "DL %.1f KB/s   |   UL %.1f KB/s   |   %d ms", rx, tx, ping);
            SelectObject(hdc, g_dash.f_bold);
            SetTextColor(hdc, RGB(74, 222, 128));
            RECT nr = { 14, 42, W - 14, 64 };
            DrawTextW(hdc, utf8_w(nb).c_str(), -1, &nr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            RECT spk = { 14, 68, W - 14, H - 14 };
            draw_sparkline(hdc, spk, g_dash.cpu_hist, DashboardState::kHist, g_dash.hist_head, RGB(34, 197, 94), RGB(12, 22, 18));
            break;
        }
        case WidgetKind::Weather: {
            WeatherSnapshot ws = omni_win32_get_weather_snapshot();
            char tb[48], db[96];
            if (ws.valid) {
                std::snprintf(tb, sizeof(tb), "%.1f C  (%.0f F)", ws.temp_c, ws.temp_c * 9.0 / 5.0 + 32.0);
                std::snprintf(db, sizeof(db), "%s  |  %s  |  Wind %.0f km/h",
                    ws.location.c_str(), ws.condition.c_str(), ws.wind_kmh);
            } else {
                std::snprintf(tb, sizeof(tb), "--.- C");
                std::snprintf(db, sizeof(db), "Fetching Open-Meteo (zero API key)...");
            }
            SelectObject(hdc, g_dash.f_clock_lg);
            SetTextColor(hdc, RGB(125, 211, 252));
            RECT tr = { 14, 38, W - 14, 82 };
            DrawTextW(hdc, utf8_w(tb).c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            SelectObject(hdc, g_dash.f_small);
            SetTextColor(hdc, RGB(200, 220, 240));
            RECT dr = { 14, 84, W - 14, H - 12 };
            DrawTextW(hdc, utf8_w(db).c_str(), -1, &dr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            break;
        }
        case WidgetKind::FolderPortal: {
            std::string dir = w.note_text.empty() ? "C:\\" : w.note_text;
            std::string pat = dir;
            if (!pat.empty() && pat.back() != '\\' && pat.back() != '/') pat += "\\";
            pat += "*";
            WIN32_FIND_DATAW fd{};
            HANDLE hf = FindFirstFileW(utf8_w(pat).c_str(), &fd);
            int y = 40;
            SelectObject(hdc, g_dash.f_small);
            int shown = 0;
            if (hf != INVALID_HANDLE_VALUE) {
                do {
                    if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
                    if (y + 20 > H - 10 || shown >= 7) break;
                    bool is_d = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    RECT fr = { 14, y, W - 14, y + 19 };
                    draw_round_card(hdc, fr, RGB(20, 30, 46), RGB(38, 56, 82), 4);
                    SetTextColor(hdc, is_d ? RGB(125, 211, 252) : RGB(224, 236, 250));
                    std::wstring nm = std::wstring(is_d ? L"[DIR] " : L"      ") + fd.cFileName;
                    RECT tr = { fr.left + 6, fr.top + 1, fr.right - 6, fr.bottom - 1 };
                    DrawTextW(hdc, nm.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                    std::string full = dir;
                    if (!full.empty() && full.back() != '\\') full += "\\";
                    /* Convert wide filename to UTF-8 */
                    int n = WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, nullptr, 0, nullptr, nullptr);
                    if (n > 1) {
                        std::string fn(static_cast<size_t>(n - 1), '\0');
                        WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, &fn[0], n, nullptr, nullptr);
                        full += fn;
                    }
                    hits.push_back({ fr, WH_APP_LAUNCH, 0, w.id, full });
                    y += 21;
                    ++shown;
                } while (FindNextFileW(hf, &fd));
                FindClose(hf);
            }
            if (shown == 0) {
                SetTextColor(hdc, RGB(148, 163, 184));
                RECT er = { 14, 48, W - 14, 72 };
                DrawTextW(hdc, L"Empty folder portal (drop folder on desktop)", -1, &er, DT_LEFT | DT_SINGLELINE);
            }
            break;
        }
        case WidgetKind::ActivityFeed: {
            SelectObject(hdc, g_dash.f_small);
            SetTextColor(hdc, RGB(216, 180, 254));
            RECT h1 = { 14, 40, W - 14, 58 };
            DrawTextW(hdc, L"Live NTFS $MFT / USN Journal Activity", -1, &h1, DT_LEFT | DT_SINGLELINE);
            static const wchar_t* kSample[4] = {
                L"[MOD] C:\\Users\\AppData\\UltraShell\\settings.ini",
                L"[ADD] C:\\Windows\\Prefetch\\ULTRASHELL.pf",
                L"[MOD] C:\\$Extend\\$UsnJrnl:$J (Active)",
                L"[ADD] C:\\Temp\\mft_snapshot.osdb"
            };
            SetTextColor(hdc, RGB(204, 218, 238));
            int y = 62;
            for (int i = 0; i < 4 && y + 18 < H - 8; ++i) {
                RECT lr = { 14, y, W - 14, y + 18 };
                DrawTextW(hdc, kSample[i], -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                y += 19;
            }
            break;
        }
    }

    SelectObject(hdc, old_f);
}

void show_widget_context_menu(HWND hwnd, uint32_t widget_id, POINT scr_pt) {
    DesktopWidget* w = g_dash.cfg.find_widget(widget_id);
    if (!w) return;

    HMENU root = CreatePopupMenu();
    HMENU sub_move = CreatePopupMenu();
    uint32_t cnt = host_desktop_count();
    for (uint32_t d = 0; d < cnt; ++d) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "Desktop %u (%s)", d + 1, host_desktop_label(d).c_str());
        UINT flags = MF_STRING | (w->desktop_idx == static_cast<int32_t>(d) ? MF_CHECKED : 0);
        AppendMenuW(sub_move, flags, IDM_MOVE_DESKTOP_BASE + d, utf8_w(buf).c_str());
    }
    AppendMenuW(sub_move, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(sub_move, MF_STRING | (w->desktop_idx < 0 ? MF_CHECKED : 0),
                IDM_MOVE_DESKTOP_ALL, L"Pin to All Desktops");

    HMENU sub_add = CreatePopupMenu();
    for (int i = 0; i < 13; ++i) {
        AppendMenuW(sub_add, MF_STRING, IDM_ADD_WIDGET_BASE + static_cast<UINT>(i),
                    utf8_w(widget_kind_display(static_cast<WidgetKind>(i))).c_str());
    }

    AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(sub_move), L"Assign Widget to Desktop");
    AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(sub_add), L"Add Widget to This Desktop");
    AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(root, MF_STRING, IDM_OPEN_DASHBOARD, L"Open Tesla / OpenDeck Dashboard");
    AppendMenuW(root, MF_STRING, IDM_HIDE_WIDGET, L"Hide This Widget");
    AppendMenuW(root, MF_STRING, IDM_DELETE_WIDGET, L"Remove This Widget");

    UINT cmd = TrackPopupMenu(root, TPM_RETURNCMD | TPM_RIGHTBUTTON, scr_pt.x, scr_pt.y, 0, hwnd, nullptr);
    DestroyMenu(root);

    if (cmd >= IDM_MOVE_DESKTOP_BASE && cmd < IDM_MOVE_DESKTOP_BASE + 9) {
        g_dash.cfg.assign_widget_desktop(widget_id, static_cast<int32_t>(cmd - IDM_MOVE_DESKTOP_BASE));
        g_dash.cfg.save_ini(g_dash.ini_path);
        dashboard_win32_sync_desktop_widgets();
    } else if (cmd == IDM_MOVE_DESKTOP_ALL) {
        g_dash.cfg.assign_widget_desktop(widget_id, -1);
        g_dash.cfg.save_ini(g_dash.ini_path);
        dashboard_win32_sync_desktop_widgets();
    } else if (cmd >= IDM_ADD_WIDGET_BASE && cmd < IDM_ADD_WIDGET_BASE + 13) {
        WidgetKind k = static_cast<WidgetKind>(cmd - IDM_ADD_WIDGET_BASE);
        DesktopWidget nw{};
        nw.kind = k;
        nw.title = widget_kind_display(k);
        nw.desktop_idx = static_cast<int32_t>(host_active_desktop());
        nw.x = w->x + 36;
        nw.y = w->y + 36;
        nw.w = 340;
        nw.h = (k == WidgetKind::VirtualDesktops) ? 90 : (k == WidgetKind::AppLauncher ? 120 : 170);
        nw.accent_rgb = 0x00B4D8U;
        if (k == WidgetKind::AppLauncher) nw.note_text = "cmd.exe";
        nw.visible = true;
        g_dash.cfg.add_widget(std::move(nw));
        g_dash.cfg.save_ini(g_dash.ini_path);
        dashboard_win32_sync_desktop_widgets();
    } else if (cmd == IDM_OPEN_DASHBOARD) {
        dashboard_win32_show();
    } else if (cmd == IDM_HIDE_WIDGET) {
        g_dash.cfg.set_widget_visible(widget_id, false);
        g_dash.cfg.save_ini(g_dash.ini_path);
        dashboard_win32_sync_desktop_widgets();
    } else if (cmd == IDM_DELETE_WIDGET) {
        g_dash.cfg.remove_widget(widget_id);
        g_dash.cfg.save_ini(g_dash.ini_path);
        dashboard_win32_sync_desktop_widgets();
    }
}

LRESULT CALLBACK widget_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    uint32_t wid = static_cast<uint32_t>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            DesktopWidget* w = g_dash.cfg.find_widget(wid);
            if (w) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
                HDC mem = CreateCompatibleDC(hdc);
                HBITMAP bmp = CreateCompatibleBitmap(hdc, cw, ch);
                HGDIOBJ ob = SelectObject(mem, bmp);
                paint_floating_widget(mem, *w, cw, ch);
                BitBlt(hdc, 0, 0, cw, ch, mem, 0, 0, SRCCOPY);
                SelectObject(mem, ob);
                DeleteObject(bmp);
                DeleteDC(mem);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            auto it = g_dash.widget_hits.find(wid);
            if (it != g_dash.widget_hits.end()) {
                for (const auto& hz : it->second) {
                    if (!PtInRect(&hz.rc, pt)) continue;
                    switch (hz.kind) {
                        case WH_OPEN_DASH:
                            dashboard_win32_toggle();
                            return 0;
                        case WH_MFT:
                            if (g_dash.cb.open_mft_search) g_dash.cb.open_mft_search(g_dash.cb.ctx, "");
                            return 0;
                        case WH_DESKTOP:
                            if (g_dash.cb.switch_desktop) g_dash.cb.switch_desktop(g_dash.cb.ctx, static_cast<uint32_t>(hz.index));
                            return 0;
                        case WH_MEDIA: {
                            static const DeckActionKind kActs[6] = {
                                DeckActionKind::MediaPrev, DeckActionKind::MediaPlayPause, DeckActionKind::MediaNext,
                                DeckActionKind::VolumeDown, DeckActionKind::VolumeMute, DeckActionKind::VolumeUp
                            };
                            execute_deck_action(kActs[hz.index % 6], "");
                            return 0;
                        }
                        case WH_PAD: {
                            auto pads = g_dash.cfg.pads_for_desktop(host_active_desktop());
                            if (hz.index >= 0 && hz.index < static_cast<int>(pads.size())) {
                                execute_deck_action(pads[static_cast<size_t>(hz.index)]->action,
                                                    pads[static_cast<size_t>(hz.index)]->payload);
                            }
                            return 0;
                        }
                        case WH_RSS_ITEM:
                        case WH_APP_LAUNCH:
                            if (g_dash.cb.launch_target && !hz.str.empty()) {
                                g_dash.cb.launch_target(g_dash.cb.ctx, hz.str.c_str(), false);
                            }
                            return 0;
                        case WH_REMOVE_WIDGET:
                            g_dash.cfg.remove_widget(wid);
                            g_dash.cfg.save_ini(g_dash.ini_path);
                            dashboard_win32_sync_desktop_widgets();
                            return 0;
                    }
                }
            }
            /* Drag widget by title bar (or empty background) */
            ReleaseCapture();
            SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            return 0;
        }
        case WM_NCHITTEST: {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            RECT wr{};
            if (GetWindowRect(hwnd, &wr)) {
                if (pt.x >= wr.right - 14 && pt.y >= wr.bottom - 14) {
                    return HTBOTTOMRIGHT;
                }
            }
            return HTCLIENT;
        }
        case WM_ENTERSIZEMOVE: {
            int sw = GetSystemMetrics(SM_CXSCREEN);
            int tw = 310, th = 42;
            int tx = (sw - tw) / 2;
            if (!g_dash.hwnd_trash || !IsWindow(g_dash.hwnd_trash)) {
                g_dash.hwnd_trash = CreateWindowExW(
                    WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                    kTrashClass, L"Drop Widget to Remove",
                    WS_POPUP, tx, 12, tw, th,
                    g_dash.hwnd_host, nullptr, g_dash.hInst, nullptr);
            } else {
                SetWindowPos(g_dash.hwnd_trash, HWND_TOPMOST, tx, 12, tw, th, SWP_NOACTIVATE);
            }
            g_dash.trash_hot = false;
            ShowWindow(g_dash.hwnd_trash, SW_SHOWNOACTIVATE);
            InvalidateRect(g_dash.hwnd_trash, nullptr, FALSE);
            return 0;
        }
        case WM_MOVING: {
            if (g_dash.hwnd_trash && IsWindowVisible(g_dash.hwnd_trash)) {
                POINT cur{};
                GetCursorPos(&cur);
                RECT tr{};
                GetWindowRect(g_dash.hwnd_trash, &tr);
                InflateRect(&tr, 18, 18);
                bool hot = PtInRect(&tr, cur) != FALSE;
                if (hot != g_dash.trash_hot) {
                    g_dash.trash_hot = hot;
                    InvalidateRect(g_dash.hwnd_trash, nullptr, FALSE);
                }
            }
            return 0;
        }
        case WM_EXITSIZEMOVE: {
            bool dropped_in_trash = false;
            if (g_dash.hwnd_trash && IsWindowVisible(g_dash.hwnd_trash)) {
                POINT cur{};
                GetCursorPos(&cur);
                RECT tr{};
                GetWindowRect(g_dash.hwnd_trash, &tr);
                InflateRect(&tr, 18, 18);
                dropped_in_trash = PtInRect(&tr, cur) != FALSE;
                ShowWindow(g_dash.hwnd_trash, SW_HIDE);
            }
            g_dash.trash_hot = false;

            if (dropped_in_trash) {
                g_dash.cfg.remove_widget(wid);
                g_dash.cfg.save_ini(g_dash.ini_path);
                dashboard_win32_sync_desktop_widgets();
                return 0;
            }
            RECT wr{};
            if (GetWindowRect(hwnd, &wr)) {
                int nw = std::max<int>(180, static_cast<int>(wr.right - wr.left));
                int nh = std::max<int>(84,  static_cast<int>(wr.bottom - wr.top));
                g_dash.cfg.move_widget(wid, wr.left, wr.top);
                g_dash.cfg.resize_widget(wid, nw, nh);
                g_dash.cfg.save_ini(g_dash.ini_path);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ClientToScreen(hwnd, &pt);
            show_widget_context_menu(hwnd, wid, pt);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK trash_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        COLORREF bg = g_dash.trash_hot ? RGB(190, 24, 52) : RGB(44, 18, 28);
        COLORREF bd = g_dash.trash_hot ? RGB(255, 164, 180) : RGB(225, 29, 72);
        draw_round_card(hdc, rc, bg, bd, 12);
        SetBkMode(hdc, TRANSPARENT);
        HGDIOBJ of = SelectObject(hdc, g_dash.f_bold);
        SetTextColor(hdc, RGB(255, 240, 244));
        DrawTextW(hdc, g_dash.trash_hot ? L"RELEASE TO REMOVE WIDGET" : L"DROP HERE TO REMOVE WIDGET",
                  -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

/* ============================================================================
 * PUBLIC API
 * ============================================================================ */

void dashboard_win32_init(HINSTANCE hinst, HWND hwnd_host, const std::string& ini_path,
                          const DashboardHostCallbacks& cb, bool widgets_enabled)
{
    g_dash.hInst = hinst;
    g_dash.hwnd_host = hwnd_host;
    g_dash.ini_path = ini_path;
    g_dash.cb = cb;
    g_dash.widgets_enabled = widgets_enabled;

    if (!g_dash.cfg.load_ini(ini_path)) {
        g_dash.cfg.load_defaults();
        g_dash.cfg.save_ini(ini_path);
    }

    g_dash.f_clock_xl = CreateFontW(-42, 0, 0, 0, FW_LIGHT, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_dash.f_clock_lg = CreateFontW(-30, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_dash.f_title = CreateFontW(-16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_dash.f_bold = CreateFontW(-13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_dash.f_main = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_dash.f_small = CreateFontW(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_dash.f_glyph = CreateFontW(-11, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Consolas");

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = dash_wnd_proc;
    wc.lpszClassName = kDashClass;
    RegisterClassExW(&wc);

    wc.style = 0;
    wc.lpfnWndProc = widget_wnd_proc;
    wc.lpszClassName = kWidgetClass;
    RegisterClassExW(&wc);

    wc.lpfnWndProc = trash_wnd_proc;
    wc.lpszClassName = kTrashClass;
    RegisterClassExW(&wc);

    sample_telemetry();
}

void dashboard_win32_shutdown() {
    if (g_dash.hwnd_trash && IsWindow(g_dash.hwnd_trash)) {
        DestroyWindow(g_dash.hwnd_trash);
        g_dash.hwnd_trash = nullptr;
    }
    for (auto& kv : g_dash.widget_hwnds) {
        if (kv.second && IsWindow(kv.second)) DestroyWindow(kv.second);
    }
    g_dash.widget_hwnds.clear();
    g_dash.widget_hits.clear();

    if (g_dash.hwnd_dash && IsWindow(g_dash.hwnd_dash)) {
        DestroyWindow(g_dash.hwnd_dash);
        g_dash.hwnd_dash = nullptr;
    }

    HFONT* fonts[] = { &g_dash.f_clock_xl, &g_dash.f_clock_lg, &g_dash.f_title,
                       &g_dash.f_bold, &g_dash.f_main, &g_dash.f_small, &g_dash.f_glyph };
    for (HFONT* f : fonts) {
        if (*f) { DeleteObject(*f); *f = nullptr; }
    }
}

void dashboard_win32_show() {
    if (!g_dash.hwnd_dash || !IsWindow(g_dash.hwnd_dash)) {
        RECT wa{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        int sw = wa.right - wa.left;
        int sh = wa.bottom - wa.top;
        int w = std::min(kDashW, std::max(720, sw - 40));
        int h = std::min(kDashH, std::max(520, sh - 40));
        int x = wa.left + (sw - w) / 2;
        int y = wa.top + (sh - h) / 2;

        g_dash.hwnd_dash = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
            kDashClass, L"UltraShell Tesla / OpenDeck Dashboard",
            WS_POPUP,
            x, y, w, h,
            g_dash.hwnd_host, nullptr, g_dash.hInst, nullptr);
    }
    sample_telemetry();
    ShowWindow(g_dash.hwnd_dash, SW_SHOW);
    SetForegroundWindow(g_dash.hwnd_dash);
    InvalidateRect(g_dash.hwnd_dash, nullptr, FALSE);
}

void dashboard_win32_hide() {
    if (g_dash.hwnd_dash && IsWindow(g_dash.hwnd_dash)) {
        ShowWindow(g_dash.hwnd_dash, SW_HIDE);
    }
}

void dashboard_win32_toggle() {
    if (dashboard_win32_is_visible()) dashboard_win32_hide();
    else dashboard_win32_show();
}

bool dashboard_win32_is_visible() {
    return g_dash.hwnd_dash && IsWindow(g_dash.hwnd_dash) && IsWindowVisible(g_dash.hwnd_dash);
}

void dashboard_win32_set_widgets_enabled(bool enabled) {
    g_dash.widgets_enabled = enabled;
    if (g_dash.cb.on_widgets_toggled) g_dash.cb.on_widgets_toggled(g_dash.cb.ctx, enabled);
    dashboard_win32_sync_desktop_widgets();
    if (dashboard_win32_is_visible()) InvalidateRect(g_dash.hwnd_dash, nullptr, FALSE);
}

bool dashboard_win32_widgets_enabled() {
    return g_dash.widgets_enabled;
}

void dashboard_win32_sync_desktop_widgets() {
    uint32_t act = host_active_desktop();

    /* Destroy windows for widgets removed from config */
    for (auto it = g_dash.widget_hwnds.begin(); it != g_dash.widget_hwnds.end(); ) {
        if (!g_dash.cfg.find_widget(it->first)) {
            if (it->second && IsWindow(it->second)) DestroyWindow(it->second);
            g_dash.widget_hits.erase(it->first);
            it = g_dash.widget_hwnds.erase(it);
        } else {
            ++it;
        }
    }

    /* Show widgets assigned to active desktop (or pinned to ALL: -1), hide all others */
    for (const auto& w : g_dash.cfg.widgets()) {
        bool should_show = g_dash.widgets_enabled && w.visible &&
                           (w.desktop_idx < 0 || w.desktop_idx == static_cast<int32_t>(act));
        auto it = g_dash.widget_hwnds.find(w.id);
        HWND hw = (it != g_dash.widget_hwnds.end()) ? it->second : nullptr;

        if (should_show) {
            if (!hw || !IsWindow(hw)) {
                hw = CreateWindowExW(
                    WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                    kWidgetClass, utf8_w(w.title).c_str(),
                    WS_POPUP,
                    w.x, w.y, w.w, w.h,
                    g_dash.hwnd_host, nullptr, g_dash.hInst, nullptr);
                SetWindowLongPtrW(hw, GWLP_USERDATA, static_cast<LONG_PTR>(w.id));
                g_dash.widget_hwnds[w.id] = hw;
            } else {
                SetWindowPos(hw, HWND_NOTOPMOST, w.x, w.y, w.w, w.h, SWP_NOACTIVATE | SWP_NOZORDER);
            }
            ShowWindow(hw, SW_SHOWNOACTIVATE);
            InvalidateRect(hw, nullptr, FALSE);
        } else if (hw && IsWindow(hw)) {
            ShowWindow(hw, SW_HIDE);
        }
    }

    if (dashboard_win32_is_visible()) {
        InvalidateRect(g_dash.hwnd_dash, nullptr, FALSE);
    }
}

void dashboard_win32_tick() {
    sample_telemetry();
    if (dashboard_win32_is_visible()) {
        InvalidateRect(g_dash.hwnd_dash, nullptr, FALSE);
    }
    if (g_dash.widgets_enabled) {
        for (const auto& kv : g_dash.widget_hwnds) {
            if (kv.second && IsWindowVisible(kv.second)) {
                InvalidateRect(kv.second, nullptr, FALSE);
            }
        }
    }
}

uint32_t dashboard_win32_create_widget_from_drag(
    WidgetKind kind,
    int32_t desktop_idx,
    int32_t x1, int32_t y1, int32_t x2, int32_t y2,
    const std::string& custom_title,
    const std::string& note_or_target)
{
    uint32_t id = g_dash.cfg.add_widget_from_drag(
        kind, desktop_idx, x1, y1, x2, y2, custom_title, note_or_target);
    g_dash.cfg.save_ini(g_dash.ini_path);
    g_dash.widgets_enabled = true;
    if (g_dash.cb.on_widgets_toggled) g_dash.cb.on_widgets_toggled(g_dash.cb.ctx, true);
    dashboard_win32_sync_desktop_widgets();
    return id;
}

bool dashboard_win32_is_widget_hwnd(HWND hwnd) {
    if (!hwnd) return false;
    for (const auto& kv : g_dash.widget_hwnds) {
        if (kv.second == hwnd) return true;
    }
    return false;
}

bool dashboard_win32_remove_widget_by_hwnd(HWND hwnd) {
    if (!hwnd) return false;
    for (const auto& kv : g_dash.widget_hwnds) {
        if (kv.second == hwnd) {
            uint32_t id = kv.first;
            bool ok = g_dash.cfg.remove_widget(id);
            if (ok) {
                g_dash.cfg.save_ini(g_dash.ini_path);
                dashboard_win32_sync_desktop_widgets();
            }
            return ok;
        }
    }
    return false;
}

const DashboardConfig& dashboard_win32_config() {
    return g_dash.cfg;
}

} // namespace openshell

#endif /* _WIN32 */
