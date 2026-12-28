/*
 * UltraShell Zero-Dependency Reimplementation
 * Win32 PowerToys Suite UI:
 *  - Grab & Remove (Window/Widget Crosshair Grab-Move & Force-Remove with TrustedInstaller)
 *  - Color Picker (Live 8x Magnifier Loupe + #HEX / rgb() / hsl() + Palette History)
 *  - FancyZones Window Snapper (5 Presets + Visual Zone Grid + 1..6 Quick Snap)
 *  - Always-On-Top Pin (Toggle WS_EX_TOPMOST + Tracked List)
 *  - Screen Ruler (Live W x H, Diagonal, Angle & Aspect Ratio Overlay)
 *  - Keep Awake (SetThreadExecutionState System + Display Toggle)
 *  - Clipboard Plain-Text Sanitizer & Case Transformer
 *  - UltraShell PowerToys Command Hub (Ctrl+Shift+P)
 *
 * Pure Win32 GDI + stock APIs (XP SP3 5.01 -> Windows 11, zero third-party deps).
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

#include "powertoys_win32.hpp"
#include "dashboard_win32.hpp"
#include "openshell/process_killer.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_set>
#include <vector>

namespace openshell {

namespace {

constexpr const wchar_t* kHubClass     = L"UltraShell_PowerToys_Hub";
constexpr const wchar_t* kOverlayClass = L"UltraShell_PowerToys_Overlay";

constexpr int kHubW = 860;
constexpr int kHubH = 540;

constexpr UINT IDM_GRAB_FANCYZONES = 6401;
constexpr UINT IDM_GRAB_TOPMOST    = 6402;
constexpr UINT IDM_GRAB_PIN_TB     = 6403;
constexpr UINT IDM_GRAB_CLOSE      = 6404;
constexpr UINT IDM_GRAB_FORCE_KILL = 6405;
constexpr UINT IDM_GRAB_REMOVE_WDG = 6406;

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

void copy_utf8_clipboard(HWND owner, const std::string& text) {
    std::wstring w = utf8_w(text);
    if (!OpenClipboard(owner)) return;
    EmptyClipboard();
    size_t bytes = (w.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
        void* dst = GlobalLock(hMem);
        if (dst) {
            std::memcpy(dst, w.c_str(), bytes);
            GlobalUnlock(hMem);
            SetClipboardData(CF_UNICODETEXT, hMem);
        } else {
            GlobalFree(hMem);
        }
    }
    CloseClipboard();
}

std::string read_utf8_clipboard(HWND owner) {
    std::string res;
    if (!OpenClipboard(owner)) return res;
    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    if (hData) {
        const wchar_t* ptr = reinterpret_cast<const wchar_t*>(GlobalLock(hData));
        if (ptr) {
            res = w_utf8(ptr);
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();
    return res;
}

void fill_rect_c(HDC hdc, const RECT& r, COLORREF c) {
    HBRUSH br = CreateSolidBrush(c);
    FillRect(hdc, &r, br);
    DeleteObject(br);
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

enum class OverlayMode : uint8_t {
    None = 0,
    GrabRemove,
    ColorPicker,
    FancyZones,
    ScreenRuler
};

enum HubHitKind {
    HH_NONE = 0,
    HH_CLOSE,
    HH_TOOL_CARD,
    HH_SWATCH,
    HH_ZONE_PRESET,
    HH_TEXT_XFORM
};

struct HubHit {
    RECT        rc{};
    HubHitKind  kind = HH_NONE;
    int         index = 0;
    uint32_t    val = 0;
};

struct GrabTarget {
    HWND        hwnd = nullptr;
    RECT        rc{};
    uint32_t    pid = 0;
    std::string title;
    std::string exe_name;
    std::string class_name;
    bool        is_widget = false;
    bool        is_protected = false;
};

struct PowerToysState {
    HINSTANCE              hInst = nullptr;
    HWND                   hwnd_host = nullptr;
    HWND                   hwnd_hub = nullptr;
    HWND                   hwnd_overlay = nullptr;
    PowerToysHostCallbacks cb{};

    bool                   awake_enabled = false;
    bool                   hotkeys_registered = false;
    std::unordered_set<HWND> topmost_windows;
    ColorHistory           color_history{12};
    std::string            status_msg = "Ready  |  Use hotkeys Ctrl+Shift+P/X/C/Z/T/R or click any tool";

    /* Hub state */
    std::vector<HubHit>    hub_hits;
    int                    hub_hover = -1;

    /* Overlay state */
    OverlayMode            overlay_mode = OverlayMode::None;
    HBITMAP                screen_bmp = nullptr;
    HDC                    screen_dc = nullptr;
    int                    scr_w = 0;
    int                    scr_h = 0;
    POINT                  cur_pt{ 640, 380 };

    /* Grab & Remove state */
    GrabTarget             grab_hover{};
    bool                   grab_dragging = false;
    HWND                   grab_drag_hwnd = nullptr;
    POINT                  grab_drag_offset{};

    /* FancyZones state */
    HWND                   fz_target_hwnd = nullptr;
    std::vector<ZoneRect>  fz_zones;
    int                    fz_hover_zone = -1;
    std::vector<RECT>      fz_preset_btns;

    /* Screen Ruler state */
    bool                   ruler_dragging = false;
    POINT                  ruler_start{ 320, 220 };
    POINT                  ruler_end{ 740, 460 };
    bool                   ruler_has_box = false;

    /* Cached GDI fonts */
    HFONT f_title = nullptr;
    HFONT f_bold  = nullptr;
    HFONT f_main  = nullptr;
    HFONT f_small = nullptr;
    HFONT f_glyph = nullptr;
    HFONT f_big   = nullptr;
};

PowerToysState g_pt;

ZoneLayoutPreset active_fz_preset() {
    uint32_t idx = g_pt.cb.settings ? g_pt.cb.settings->fancyzones_layout_idx : 2;
    if (idx > 4) idx = 2;
    return static_cast<ZoneLayoutPreset>(idx);
}

void set_status(const std::string& msg) {
    g_pt.status_msg = msg;
    if (g_pt.hwnd_hub && IsWindowVisible(g_pt.hwnd_hub)) {
        InvalidateRect(g_pt.hwnd_hub, nullptr, FALSE);
    }
}

void notify_host(const char* title, const std::string& body) {
    set_status(body);
    if (g_pt.cb.show_notification) {
        g_pt.cb.show_notification(g_pt.cb.ctx, title, body.c_str());
    }
}

void free_screen_snapshot() {
    if (g_pt.screen_dc) {
        DeleteDC(g_pt.screen_dc);
        g_pt.screen_dc = nullptr;
    }
    if (g_pt.screen_bmp) {
        DeleteObject(g_pt.screen_bmp);
        g_pt.screen_bmp = nullptr;
    }
}

void capture_screen_snapshot() {
    free_screen_snapshot();
    g_pt.scr_w = GetSystemMetrics(SM_CXSCREEN);
    g_pt.scr_h = GetSystemMetrics(SM_CYSCREEN);
    HDC sdc = GetDC(nullptr);
    if (!sdc) return;
    g_pt.screen_dc = CreateCompatibleDC(sdc);
    g_pt.screen_bmp = CreateCompatibleBitmap(sdc, g_pt.scr_w, g_pt.scr_h);
    SelectObject(g_pt.screen_dc, g_pt.screen_bmp);
    BitBlt(g_pt.screen_dc, 0, 0, g_pt.scr_w, g_pt.scr_h, sdc, 0, 0, SRCCOPY);
    ReleaseDC(nullptr, sdc);
}

/* Z-order hit test for Grab & Remove (skips our overlay/hub, includes desktop widgets & normal apps) */
struct FindWinCtx {
    POINT      pt;
    GrabTarget found;
    bool       has_found = false;
};

BOOL CALLBACK find_target_under_cursor_cb(HWND hwnd, LPARAM lp) {
    auto* c = reinterpret_cast<FindWinCtx*>(lp);
    if (c->has_found) return FALSE;
    if (hwnd == g_pt.hwnd_overlay || hwnd == g_pt.hwnd_hub || hwnd == g_pt.hwnd_host) return TRUE;
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;

    RECT wr{};
    if (!GetWindowRect(hwnd, &wr)) return TRUE;
    if ((wr.right - wr.left) < 16 || (wr.bottom - wr.top) < 16) return TRUE;
    if (!PtInRect(&wr, c->pt)) return TRUE;

    wchar_t cls[128] = {};
    GetClassNameW(hwnd, cls, 128);
    std::string cls8 = w_utf8(cls);

    bool is_wdg = dashboard_win32_is_widget_hwnd(hwnd);
    if (!is_wdg) {
        /* Skip background desktop canvas & taskbar in grab-target scan */
        if (cls8 == "UltraShell_DesktopCanvas" || cls8 == "UltraShell_Taskbar" ||
            cls8 == "UltraShell_PowerToys_Overlay" || cls8 == "UltraShell_PowerToys_Hub" ||
            cls8 == "Progman" || cls8 == "WorkerW" || cls8 == "Shell_TrayWnd") {
            return TRUE;
        }
    }

    wchar_t title[160] = {};
    GetWindowTextW(hwnd, title, 160);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);

    c->found.hwnd = hwnd;
    c->found.rc = wr;
    c->found.pid = static_cast<uint32_t>(pid);
    c->found.title = w_utf8(title);
    c->found.class_name = cls8;
    c->found.exe_name = query_process_image_basename(c->found.pid);
    c->found.is_widget = is_wdg;
    c->found.is_protected = !is_wdg && (is_protected_window_class(cls8) || is_protected_process_name(c->found.exe_name));
    if (c->found.title.empty()) c->found.title = c->found.exe_name.empty() ? cls8 : c->found.exe_name;
    c->has_found = true;
    return FALSE;
}

void update_grab_target(POINT scr_pt) {
    FindWinCtx ctx{};
    ctx.pt = scr_pt;
    EnumWindows(find_target_under_cursor_cb, reinterpret_cast<LPARAM>(&ctx));
    g_pt.grab_hover = ctx.has_found ? ctx.found : GrabTarget{};
}

void recompute_fz_zones() {
    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int bottom = std::min<int>(wa.bottom, sh - 44);
    if (bottom < 200) bottom = sh - 44;
    g_pt.fz_zones = powertoys_compute_zones(active_fz_preset(), wa.left, wa.top, std::max<int>(wa.right, sw), bottom, 10);
}

void snap_window_to_zone(HWND target, const ZoneRect& z) {
    if (!target || !IsWindow(target)) return;
    if (IsZoomed(target) || IsIconic(target)) ShowWindow(target, SW_RESTORE);
    SetWindowPos(target, nullptr, z.left, z.top, z.right - z.left, z.bottom - z.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    SetForegroundWindow(target);
    char msg[128];
    std::snprintf(msg, sizeof(msg), "Snapped window to Zone %u (%s: %dx%d)",
                  z.index, z.label.c_str(), z.right - z.left, z.bottom - z.top);
    notify_host("UltraShell FancyZones", msg);
}

/* ============================================================================
 * PART 1: FULL-SCREEN OVERLAY RENDERING (GRAB & REMOVE / COLOR / ZONES / RULER)
 * ============================================================================ */

void paint_grab_remove_overlay(HDC hdc, int W, int H) {
    /* Draw captured desktop background */
    if (g_pt.screen_dc) {
        BitBlt(hdc, 0, 0, W, H, g_pt.screen_dc, 0, 0, SRCCOPY);
    } else {
        RECT full = { 0, 0, W, H };
        fill_rect_c(hdc, full, RGB(12, 18, 28));
    }

    /* Top instruction banner */
    RECT bar = { (W - 760) / 2, 12, (W + 760) / 2, 54 };
    draw_round_card(hdc, bar, RGB(14, 20, 32), RGB(244, 63, 94), 10);
    RECT glow = { bar.left + 12, bar.top + 1, bar.right - 12, bar.top + 4 };
    fill_rect_c(hdc, glow, RGB(244, 63, 94));

    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ of = SelectObject(hdc, g_pt.f_bold);
    SetTextColor(hdc, RGB(255, 228, 232));
    RECT r1 = { bar.left + 14, bar.top + 5, bar.right - 14, bar.top + 25 };
    DrawTextW(hdc, L"GRAB & REMOVE MODE  |  Target Any Window or Floating Widget", -1, &r1,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, g_pt.f_small);
    SetTextColor(hdc, RGB(196, 214, 236));
    RECT r2 = { bar.left + 14, bar.top + 25, bar.right - 14, bar.bottom - 5 };
    DrawTextW(hdc, L"Left-Drag: Grab & Move   |   Shift+Click / Del: Remove (TrustedInstaller)   |   Right-Click: Actions   |   Esc: Exit",
              -1, &r2, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    /* Highlight hovered target window or floating widget */
    if (g_pt.grab_hover.hwnd) {
        const RECT& tr = g_pt.grab_hover.rc;
        COLORREF frame_col = g_pt.grab_hover.is_protected
            ? RGB(245, 158, 11)
            : (g_pt.grab_dragging ? RGB(56, 189, 248) : RGB(244, 63, 94));

        HPEN pen = CreatePen(PS_SOLID, 3, frame_col);
        HGDIOBJ op = SelectObject(hdc, pen);
        HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, tr.left, tr.top, tr.right, tr.bottom);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(pen);

        /* Target metadata badge */
        char info[220];
        if (g_pt.grab_hover.is_widget) {
            std::snprintf(info, sizeof(info), "WIDGET: %s  |  Drag to Move  |  Shift+Click / Del to Remove",
                          g_pt.grab_hover.title.c_str());
        } else {
            std::snprintf(info, sizeof(info), "TARGET: %s (%s, PID %u)%s",
                          g_pt.grab_hover.title.c_str(),
                          g_pt.grab_hover.exe_name.c_str(),
                          g_pt.grab_hover.pid,
                          g_pt.grab_hover.is_protected ? " [PROTECTED]" : "");
        }
        int bx = std::max(12, std::min<int>(W - 452, tr.left));
        int by = (tr.top >= 40) ? (tr.top - 32) : (tr.top + 8);
        RECT br = { bx, by, bx + 440, by + 28 };
        draw_round_card(hdc, br, RGB(15, 22, 34), frame_col, 6);
        SelectObject(hdc, g_pt.f_bold);
        SetTextColor(hdc, RGB(250, 252, 255));
        RECT brt = { br.left + 10, br.top, br.right - 10, br.bottom };
        DrawTextW(hdc, utf8_w(info).c_str(), -1, &brt,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }

    SelectObject(hdc, of);
}

void paint_color_picker_overlay(HDC hdc, int W, int H) {
    if (g_pt.screen_dc) {
        BitBlt(hdc, 0, 0, W, H, g_pt.screen_dc, 0, 0, SRCCOPY);
    } else {
        RECT full = { 0, 0, W, H };
        fill_rect_c(hdc, full, RGB(12, 18, 28));
    }

    int px = std::max(0, std::min(W - 1, static_cast<int>(g_pt.cur_pt.x)));
    int py = std::max(0, std::min(H - 1, static_cast<int>(g_pt.cur_pt.y)));
    COLORREF sampled = g_pt.screen_dc ? GetPixel(g_pt.screen_dc, px, py) : RGB(56, 189, 248);
    if (sampled == CLR_INVALID) sampled = RGB(56, 189, 248);
    uint8_t r = GetRValue(sampled), g = GetGValue(sampled), b = GetBValue(sampled);
    auto fmt = powertoys_format_rgb(r, g, b);

    /* Position floating loupe card cleanly near cursor without clipping screen edge */
    const int card_w = 272, card_h = 154;
    int cx = (px + card_w + 28 < W) ? (px + 20) : (px - card_w - 20);
    int cy = (py + card_h + 28 < H) ? (py + 20) : (py - card_h - 20);
    RECT card = { cx, cy, cx + card_w, cy + card_h };
    draw_round_card(hdc, card, RGB(14, 20, 32), RGB(56, 189, 248), 10);

    /* 8x Zoom Loupe (13x13 pixels -> 104x104 px) */
    RECT loupe = { card.left + 10, card.top + 10, card.left + 114, card.top + 114 };
    if (g_pt.screen_dc) {
        SetStretchBltMode(hdc, COLORONCOLOR);
        StretchBlt(hdc, loupe.left, loupe.top, 104, 104, g_pt.screen_dc, px - 6, py - 6, 13, 13, SRCCOPY);
    } else {
        fill_rect_c(hdc, loupe, sampled);
    }
    HPEN lpen = CreatePen(PS_SOLID, 1, RGB(56, 189, 248));
    HGDIOBJ op = SelectObject(hdc, lpen);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, loupe.left, loupe.top, loupe.right, loupe.bottom);
    /* Center pixel crosshair square */
    HPEN cpen = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
    SelectObject(hdc, cpen);
    Rectangle(hdc, loupe.left + 48, loupe.top + 48, loupe.left + 56, loupe.top + 56);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(cpen);
    DeleteObject(lpen);

    /* Right side: color swatch + HEX / RGB / HSL readouts */
    RECT sw = { loupe.right + 10, card.top + 10, card.right - 10, card.top + 44 };
    draw_round_card(hdc, sw, sampled, RGB(220, 234, 248), 6);

    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ of = SelectObject(hdc, g_pt.f_bold);
    SetTextColor(hdc, RGB(246, 250, 255));
    RECT rh = { loupe.right + 10, card.top + 50, card.right - 10, card.top + 70 };
    DrawTextW(hdc, utf8_w(fmt.hex).c_str(), -1, &rh, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(hdc, g_pt.f_small);
    SetTextColor(hdc, RGB(170, 196, 224));
    RECT rr = { loupe.right + 10, card.top + 70, card.right - 10, card.top + 88 };
    DrawTextW(hdc, utf8_w(fmt.rgb).c_str(), -1, &rr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    RECT rl = { loupe.right + 10, card.top + 88, card.right - 10, card.top + 106 };
    DrawTextW(hdc, utf8_w(fmt.hsl).c_str(), -1, &rl, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    /* Footer hint */
    RECT ft = { card.left + 10, card.bottom - 30, card.right - 10, card.bottom - 8 };
    SetTextColor(hdc, RGB(125, 211, 252));
    DrawTextW(hdc, L"Click: Copy #HEX   |   R-Click: Copy RGB   |   Esc: Exit",
              -1, &ft, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, of);
}

void paint_fancyzones_overlay(HDC hdc, int W, int H) {
    /* Dark obsidian backdrop */
    RECT full = { 0, 0, W, H };
    fill_rect_c(hdc, full, RGB(9, 14, 24));

    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ of = SelectObject(hdc, g_pt.f_bold);

    /* Draw each FancyZone rectangle */
    for (size_t i = 0; i < g_pt.fz_zones.size(); ++i) {
        const auto& z = g_pt.fz_zones[i];
        bool hov = (static_cast<int>(i) == g_pt.fz_hover_zone);
        RECT zr = { z.left, z.top, z.right, z.bottom };
        COLORREF bg = hov ? RGB(16, 62, 102) : RGB(18, 28, 44);
        COLORREF bd = hov ? RGB(56, 210, 250) : RGB(46, 72, 106);
        draw_round_card(hdc, zr, bg, bd, 12);
        if (hov) {
            HPEN hp = CreatePen(PS_SOLID, 2, RGB(125, 211, 252));
            HGDIOBJ op = SelectObject(hdc, hp);
            HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
            RoundRect(hdc, zr.left, zr.top, zr.right, zr.bottom, 12, 12);
            SelectObject(hdc, ob);
            SelectObject(hdc, op);
            DeleteObject(hp);
        }

        int cx = (zr.left + zr.right) / 2;
        int cy = (zr.top + zr.bottom) / 2;

        /* Large zone number badge */
        RECT num_rc = { cx - 34, cy - 42, cx + 34, cy + 12 };
        draw_round_card(hdc, num_rc, hov ? RGB(14, 165, 233) : RGB(28, 44, 68), RGB(56, 189, 248), 14);
        SelectObject(hdc, g_pt.f_big);
        SetTextColor(hdc, RGB(255, 255, 255));
        wchar_t nb[16];
        std::swprintf(nb, 16, L"%u", z.index);
        DrawTextW(hdc, nb, -1, &num_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        /* Zone label & pixel dimensions */
        char meta[96];
        std::snprintf(meta, sizeof(meta), "%s  (%d x %d)", z.label.c_str(), z.right - z.left, z.bottom - z.top);
        SelectObject(hdc, g_pt.f_bold);
        SetTextColor(hdc, hov ? RGB(240, 250, 255) : RGB(178, 202, 228));
        RECT mrc = { zr.left + 12, cy + 20, zr.right - 12, cy + 44 };
        DrawTextW(hdc, utf8_w(meta).c_str(), -1, &mrc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    /* Top floating Preset Switcher bar */
    g_pt.fz_preset_btns.clear();
    RECT bar = { (W - 640) / 2, 16, (W + 640) / 2, 58 };
    draw_round_card(hdc, bar, RGB(12, 19, 32), RGB(56, 189, 248), 10);
    static const wchar_t* kNames[5] = { L"2-Col", L"3-Col", L"60/40", L"2x2 Quad", L"3x2 Studio" };
    int active_p = static_cast<int>(active_fz_preset());
    int bx = bar.left + 12;
    SelectObject(hdc, g_pt.f_small);
    SetTextColor(hdc, RGB(125, 211, 252));
    RECT lbl = { bx, bar.top, bx + 148, bar.bottom };
    DrawTextW(hdc, L"FANCYZONES (Click / 1-6):", -1, &lbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    bx += 154;
    for (int i = 0; i < 5; ++i) {
        RECT pr = { bx, bar.top + 8, bx + 86, bar.bottom - 8 };
        bool act = (i == active_p);
        draw_round_card(hdc, pr, act ? RGB(14, 140, 200) : RGB(24, 36, 54),
                        act ? RGB(125, 211, 252) : RGB(52, 72, 102), 6);
        SetTextColor(hdc, RGB(255, 255, 255));
        DrawTextW(hdc, kNames[i], -1, &pr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        g_pt.fz_preset_btns.push_back(pr);
        bx += 92;
    }

    SelectObject(hdc, of);
}

void paint_ruler_overlay(HDC hdc, int W, int H) {
    if (g_pt.screen_dc) {
        BitBlt(hdc, 0, 0, W, H, g_pt.screen_dc, 0, 0, SRCCOPY);
    } else {
        RECT full = { 0, 0, W, H };
        fill_rect_c(hdc, full, RGB(12, 18, 28));
    }

    /* Full-screen crosshair guides at cursor */
    HPEN cpen = CreatePen(PS_DOT, 1, RGB(52, 211, 153));
    HGDIOBJ op = SelectObject(hdc, cpen);
    SetBkMode(hdc, TRANSPARENT);
    MoveToEx(hdc, 0, g_pt.cur_pt.y, nullptr);
    LineTo(hdc, W, g_pt.cur_pt.y);
    MoveToEx(hdc, g_pt.cur_pt.x, 0, nullptr);
    LineTo(hdc, g_pt.cur_pt.x, H);
    SelectObject(hdc, op);
    DeleteObject(cpen);

    /* Active measurement box & diagonal vector */
    if (g_pt.ruler_dragging || g_pt.ruler_has_box) {
        int l = std::min(g_pt.ruler_start.x, g_pt.ruler_end.x);
        int t = std::min(g_pt.ruler_start.y, g_pt.ruler_end.y);
        int r = std::max(g_pt.ruler_start.x, g_pt.ruler_end.x);
        int b = std::max(g_pt.ruler_start.y, g_pt.ruler_end.y);
        auto m = powertoys_measure_ruler(g_pt.ruler_start.x, g_pt.ruler_start.y, g_pt.ruler_end.x, g_pt.ruler_end.y);

        HPEN box_p = CreatePen(PS_SOLID, 2, RGB(16, 185, 129));
        op = SelectObject(hdc, box_p);
        HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, l, t, r, b);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(box_p);

        HPEN diag_p = CreatePen(PS_SOLID, 2, RGB(56, 189, 248));
        op = SelectObject(hdc, diag_p);
        MoveToEx(hdc, g_pt.ruler_start.x, g_pt.ruler_start.y, nullptr);
        LineTo(hdc, g_pt.ruler_end.x, g_pt.ruler_end.y);
        SelectObject(hdc, op);
        DeleteObject(diag_p);

        int cx = (l + r) / 2;
        int cy = (t + b) / 2;
        RECT hud = { std::max(12, cx - 185), std::max(58, cy - 26), std::min(W - 12, cx + 185), std::min(H - 54, cy + 26) };
        draw_round_card(hdc, hud, RGB(12, 20, 32), RGB(16, 185, 129), 8);
        HGDIOBJ of = SelectObject(hdc, g_pt.f_bold);
        SetTextColor(hdc, RGB(110, 231, 183));
        RECT h1 = { hud.left + 8, hud.top + 4, hud.right - 8, hud.top + 26 };
        DrawTextW(hdc, utf8_w(m.summary).c_str(), -1, &h1, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        char h2s[80];
        std::snprintf(h2s, sizeof(h2s), "Angle %.1f deg   |   Release to Copy Dimensions   |   Esc: Exit", m.angle_deg);
        SelectObject(hdc, g_pt.f_small);
        SetTextColor(hdc, RGB(204, 224, 246));
        RECT h2 = { hud.left + 8, hud.top + 26, hud.right - 8, hud.bottom - 4 };
        DrawTextW(hdc, utf8_w(h2s).c_str(), -1, &h2, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of);
    } else {
        RECT bar = { (W - 440) / 2, 16, (W + 440) / 2, 50 };
        draw_round_card(hdc, bar, RGB(12, 20, 32), RGB(16, 185, 129), 8);
        HGDIOBJ of = SelectObject(hdc, g_pt.f_bold);
        SetTextColor(hdc, RGB(110, 231, 183));
        DrawTextW(hdc, L"SCREEN RULER  |  Click & Drag Anywhere to Measure  |  Esc: Exit",
                  -1, &bar, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of);
    }
}

void remove_grab_target(const GrabTarget& t) {
    if (!t.hwnd || !IsWindow(t.hwnd)) return;
    if (t.is_widget) {
        if (g_pt.cb.remove_widget_hwnd && g_pt.cb.remove_widget_hwnd(g_pt.cb.ctx, t.hwnd)) {
            notify_host("UltraShell Grab & Remove", "Removed floating widget: " + t.title);
        }
        return;
    }
    if (t.is_protected) {
        notify_host("UltraShell Grab & Remove", "Blocked: " + t.exe_name + " is a protected system/shell window.");
        return;
    }
    if (g_pt.cb.force_close_hwnd) {
        g_pt.cb.force_close_hwnd(g_pt.cb.ctx, t.hwnd);
    } else {
        PostMessageW(t.hwnd, WM_CLOSE, 0, 0);
    }
}

void show_grab_context_menu(HWND overlay_hwnd, POINT scr_pt) {
    if (!g_pt.grab_hover.hwnd) return;
    GrabTarget t = g_pt.grab_hover;
    HMENU m = CreatePopupMenu();
    if (t.is_widget) {
        AppendMenuW(m, MF_STRING, IDM_GRAB_REMOVE_WDG, L"Remove This Floating Widget");
    } else {
        AppendMenuW(m, MF_STRING, IDM_GRAB_FANCYZONES, L"Snap Window with FancyZones...");
        bool is_top = (GetWindowLongPtrW(t.hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        AppendMenuW(m, MF_STRING | (is_top ? MF_CHECKED : 0), IDM_GRAB_TOPMOST, L"Toggle Always-On-Top");
        if (!t.exe_name.empty()) {
            AppendMenuW(m, MF_STRING, IDM_GRAB_PIN_TB, L"Pin App to UltraShell Taskbar");
        }
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, IDM_GRAB_CLOSE, L"Close Window");
        AppendMenuW(m, MF_STRING, IDM_GRAB_FORCE_KILL, L"Force Remove (TrustedInstaller)");
    }

    UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, scr_pt.x, scr_pt.y, 0, overlay_hwnd, nullptr);
    DestroyMenu(m);

    if (cmd == IDM_GRAB_REMOVE_WDG) {
        powertoys_win32_close_overlay();
        remove_grab_target(t);
    } else if (cmd == IDM_GRAB_FANCYZONES) {
        powertoys_win32_start_fancyzones(t.hwnd);
    } else if (cmd == IDM_GRAB_TOPMOST) {
        powertoys_win32_close_overlay();
        powertoys_win32_toggle_always_on_top(t.hwnd);
    } else if (cmd == IDM_GRAB_PIN_TB && !t.exe_name.empty()) {
        if (g_pt.cb.pin_to_taskbar) g_pt.cb.pin_to_taskbar(g_pt.cb.ctx, t.exe_name.c_str());
        powertoys_win32_close_overlay();
    } else if (cmd == IDM_GRAB_CLOSE) {
        powertoys_win32_close_overlay();
        if (IsWindow(t.hwnd)) PostMessageW(t.hwnd, WM_CLOSE, 0, 0);
    } else if (cmd == IDM_GRAB_FORCE_KILL) {
        powertoys_win32_close_overlay();
        remove_grab_target(t);
    }
}

LRESULT CALLBACK overlay_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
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
            switch (g_pt.overlay_mode) {
                case OverlayMode::GrabRemove:  paint_grab_remove_overlay(mem, w, h);  break;
                case OverlayMode::ColorPicker: paint_color_picker_overlay(mem, w, h); break;
                case OverlayMode::FancyZones:  paint_fancyzones_overlay(mem, w, h);   break;
                case OverlayMode::ScreenRuler: paint_ruler_overlay(mem, w, h);        break;
                default: break;
            }
            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            g_pt.cur_pt = pt;
            if (g_pt.overlay_mode == OverlayMode::GrabRemove) {
                if (g_pt.grab_dragging && g_pt.grab_drag_hwnd && IsWindow(g_pt.grab_drag_hwnd)) {
                    int nx = pt.x - g_pt.grab_drag_offset.x;
                    int ny = pt.y - g_pt.grab_drag_offset.y;
                    SetWindowPos(g_pt.grab_drag_hwnd, nullptr, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    GetWindowRect(g_pt.grab_drag_hwnd, &g_pt.grab_hover.rc);
                } else {
                    update_grab_target(pt);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (g_pt.overlay_mode == OverlayMode::ColorPicker) {
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (g_pt.overlay_mode == OverlayMode::FancyZones) {
                int hz = powertoys_hit_test_zone(g_pt.fz_zones, pt.x, pt.y);
                if (hz != g_pt.fz_hover_zone) {
                    g_pt.fz_hover_zone = hz;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            } else if (g_pt.overlay_mode == OverlayMode::ScreenRuler) {
                if (g_pt.ruler_dragging) g_pt.ruler_end = pt;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            if (g_pt.overlay_mode == OverlayMode::GrabRemove) {
                update_grab_target(pt);
                if (g_pt.grab_hover.hwnd) {
                    if (GetKeyState(VK_SHIFT) & 0x8000) {
                        GrabTarget t = g_pt.grab_hover;
                        powertoys_win32_close_overlay();
                        remove_grab_target(t);
                        return 0;
                    }
                    g_pt.grab_dragging = true;
                    g_pt.grab_drag_hwnd = g_pt.grab_hover.hwnd;
                    g_pt.grab_drag_offset.x = pt.x - g_pt.grab_hover.rc.left;
                    g_pt.grab_drag_offset.y = pt.y - g_pt.grab_hover.rc.top;
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            } else if (g_pt.overlay_mode == OverlayMode::ColorPicker) {
                COLORREF c = g_pt.screen_dc ? GetPixel(g_pt.screen_dc, pt.x, pt.y) : RGB(56, 189, 248);
                if (c != CLR_INVALID) {
                    uint8_t r = GetRValue(c), g = GetGValue(c), b = GetBValue(c);
                    auto fmt = powertoys_format_rgb(r, g, b);
                    g_pt.color_history.push((static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b);
                    copy_utf8_clipboard(hwnd, fmt.hex);
                    notify_host("UltraShell Color Picker", "Copied " + fmt.hex + " (" + fmt.rgb + ") to clipboard");
                }
                powertoys_win32_close_overlay();
            } else if (g_pt.overlay_mode == OverlayMode::FancyZones) {
                /* Check preset buttons first */
                for (size_t i = 0; i < g_pt.fz_preset_btns.size(); ++i) {
                    if (PtInRect(&g_pt.fz_preset_btns[i], pt)) {
                        if (g_pt.cb.settings) {
                            g_pt.cb.settings->fancyzones_layout_idx = static_cast<uint32_t>(i);
                            if (g_pt.cb.save_settings) g_pt.cb.save_settings(g_pt.cb.ctx);
                        }
                        recompute_fz_zones();
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
                int zi = powertoys_hit_test_zone(g_pt.fz_zones, pt.x, pt.y);
                if (zi >= 0 && zi < static_cast<int>(g_pt.fz_zones.size())) {
                    ZoneRect z = g_pt.fz_zones[static_cast<size_t>(zi)];
                    HWND tgt = g_pt.fz_target_hwnd;
                    powertoys_win32_close_overlay();
                    snap_window_to_zone(tgt, z);
                }
            } else if (g_pt.overlay_mode == OverlayMode::ScreenRuler) {
                g_pt.ruler_dragging = true;
                g_pt.ruler_has_box = true;
                g_pt.ruler_start = pt;
                g_pt.ruler_end = pt;
                SetCapture(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (g_pt.overlay_mode == OverlayMode::GrabRemove && g_pt.grab_dragging) {
                g_pt.grab_dragging = false;
                g_pt.grab_drag_hwnd = nullptr;
                ReleaseCapture();
                powertoys_win32_close_overlay();
            } else if (g_pt.overlay_mode == OverlayMode::ScreenRuler && g_pt.ruler_dragging) {
                g_pt.ruler_dragging = false;
                ReleaseCapture();
                auto m = powertoys_measure_ruler(g_pt.ruler_start.x, g_pt.ruler_start.y, g_pt.ruler_end.x, g_pt.ruler_end.y);
                if (m.width >= 4 || m.height >= 4) {
                    copy_utf8_clipboard(hwnd, m.summary);
                    notify_host("UltraShell Screen Ruler", "Copied measurement: " + m.summary);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            if (g_pt.overlay_mode == OverlayMode::GrabRemove) {
                update_grab_target(pt);
                if (g_pt.grab_hover.hwnd) show_grab_context_menu(hwnd, pt);
                else powertoys_win32_close_overlay();
            } else if (g_pt.overlay_mode == OverlayMode::ColorPicker) {
                COLORREF c = g_pt.screen_dc ? GetPixel(g_pt.screen_dc, pt.x, pt.y) : RGB(56, 189, 248);
                if (c != CLR_INVALID) {
                    auto fmt = powertoys_format_rgb(GetRValue(c), GetGValue(c), GetBValue(c));
                    copy_utf8_clipboard(hwnd, fmt.rgb);
                    notify_host("UltraShell Color Picker", "Copied " + fmt.rgb + " to clipboard");
                }
                powertoys_win32_close_overlay();
            } else {
                powertoys_win32_close_overlay();
            }
            return 0;
        }
        case WM_KEYDOWN: {
            if (wp == VK_ESCAPE) {
                powertoys_win32_close_overlay();
                return 0;
            }
            if (g_pt.overlay_mode == OverlayMode::GrabRemove) {
                if (wp == VK_DELETE && g_pt.grab_hover.hwnd) {
                    GrabTarget t = g_pt.grab_hover;
                    powertoys_win32_close_overlay();
                    remove_grab_target(t);
                    return 0;
                }
                if (wp == 'T' && g_pt.grab_hover.hwnd && !g_pt.grab_hover.is_widget) {
                    HWND tgt = g_pt.grab_hover.hwnd;
                    powertoys_win32_close_overlay();
                    powertoys_win32_toggle_always_on_top(tgt);
                    return 0;
                }
            } else if (g_pt.overlay_mode == OverlayMode::FancyZones) {
                if (wp >= '1' && wp <= '6') {
                    size_t idx = static_cast<size_t>(wp - '1');
                    if (idx < g_pt.fz_zones.size()) {
                        ZoneRect z = g_pt.fz_zones[idx];
                        HWND tgt = g_pt.fz_target_hwnd;
                        powertoys_win32_close_overlay();
                        snap_window_to_zone(tgt, z);
                        return 0;
                    }
                }
            }
            break;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * PART 2: ULTRASHELL POWERTOYS COMMAND HUB (860 x 540)
 * ============================================================================ */

void paint_hub(HDC hdc, int W, int H) {
    g_pt.hub_hits.clear();

    RECT full = { 0, 0, W, H };
    fill_rect_c(hdc, full, RGB(11, 15, 23));

    /* Outer chrome border + cyan glow bar */
    HPEN obp = CreatePen(PS_SOLID, 1, RGB(42, 60, 86));
    HGDIOBJ op = SelectObject(hdc, obp);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, 0, 0, W, H);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(obp);

    RECT top_glow = { 1, 1, W - 1, 4 };
    fill_rect_c(hdc, top_glow, RGB(56, 189, 248));

    /* Header bar */
    RECT hdr = { 1, 4, W - 1, 56 };
    fill_rect_c(hdc, hdr, RGB(15, 22, 34));
    RECT hsep = { 1, 55, W - 1, 56 };
    fill_rect_c(hdc, hsep, RGB(34, 50, 74));

    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ of = SelectObject(hdc, g_pt.f_title);
    SetTextColor(hdc, RGB(240, 248, 255));
    RECT r_title = { 18, 12, 390, 48 };
    DrawTextW(hdc, L"ULTRASHELL POWERTOYS SUITE", -1, &r_title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    /* Status pills in header */
    SelectObject(hdc, g_pt.f_small);
    RECT p_awake = { W - 322, 16, W - 216, 42 };
    draw_round_card(hdc, p_awake, g_pt.awake_enabled ? RGB(16, 124, 88) : RGB(24, 34, 50),
                    g_pt.awake_enabled ? RGB(52, 211, 153) : RGB(52, 70, 96), 8);
    SetTextColor(hdc, RGB(240, 250, 255));
    DrawTextW(hdc, g_pt.awake_enabled ? L"AWAKE: ON" : L"AWAKE: OFF", -1, &p_awake,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    char top_buf[32];
    std::snprintf(top_buf, sizeof(top_buf), "TOP PINNED: %zu", g_pt.topmost_windows.size());
    RECT p_top = { W - 208, 16, W - 62, 42 };
    draw_round_card(hdc, p_top, RGB(24, 36, 54), RGB(56, 189, 248), 8);
    DrawTextW(hdc, utf8_w(top_buf).c_str(), -1, &p_top, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    RECT btn_cls = { W - 46, 16, W - 16, 42 };
    int hi_cls = static_cast<int>(g_pt.hub_hits.size());
    draw_round_card(hdc, btn_cls, hi_cls == g_pt.hub_hover ? RGB(190, 42, 58) : RGB(32, 42, 58), RGB(80, 98, 124), 7);
    SetTextColor(hdc, RGB(246, 250, 255));
    DrawTextW(hdc, L"X", -1, &btn_cls, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    g_pt.hub_hits.push_back({ btn_cls, HH_CLOSE, 0, 0 });

    /* 2 x 4 Interactive PowerToy Tool Cards */
    struct ToolSpec {
        const wchar_t* glyph;
        const wchar_t* title;
        const wchar_t* hotkey;
        const wchar_t* desc;
        uint32_t       accent;
    };
    static const ToolSpec kTools[8] = {
        { L"GRB", L"Grab & Remove",     L"Ctrl+Shift+X", L"Grab & drag any window or widget; Shift+Click/Del removes (TrustedInstaller)", 0xF43F5EU },
        { L"CLR", L"Color Picker",      L"Ctrl+Shift+C", L"Live 8x pixel magnifier loupe; copies #HEX, rgb() & hsl() to clipboard",       0x0EA5E9U },
        { L"ZNE", L"FancyZones Snap",   L"Ctrl+Shift+Z", L"Snap active window into 2-Col, 3-Col, 60/40, 2x2 or 3x2 work-area zones",      0x8B5CF6U },
        { L"TOP", L"Always-On-Top",     L"Ctrl+Shift+T", L"Toggle WS_EX_TOPMOST pin on the active foreground window instantly",             0x06B6D4U },
        { L"RLR", L"Screen Ruler",      L"Ctrl+Shift+R", L"Drag anywhere on screen to measure W x H px, diagonal, angle & aspect ratio",    0x10B981U },
        { L"AWK", L"Keep Awake",        L"1-Click",      L"Prevent Windows sleep & display timeout via SetThreadExecutionState",             0xF59E0BU },
        { L"TXT", L"Clipboard Cleaner", L"6 Modes",      L"Sanitize clipboard to plain trimmed text, UPPER, lower, Title, or 1-Line",        0xEC4899U },
        { L"WDG", L"Widget Grab/Trash", L"Drag & [x]",   L"Click [x] on any floating widget or drag it to the top Trash zone to remove",    0x3B82F6U }
    };

    const int cols = 4, gap = 12;
    const int gx = 18, gy = 72;
    const int cw = (W - 36 - (cols - 1) * gap) / cols;
    const int ch = 148;

    for (int i = 0; i < 8; ++i) {
        int col = i % cols;
        int row = i / cols;
        RECT cr = { gx + col * (cw + gap), gy + row * (ch + gap),
                    gx + col * (cw + gap) + cw, gy + row * (ch + gap) + ch };
        int hi = static_cast<int>(g_pt.hub_hits.size());
        bool hov = (hi == g_pt.hub_hover);
        COLORREF ac = rgb_c(kTools[i].accent);
        draw_round_card(hdc, cr, hov ? RGB(26, 38, 58) : RGB(18, 25, 38), hov ? ac : RGB(40, 56, 82), 10);

        /* Top accent strip */
        RECT bar = { cr.left + 12, cr.top + 1, cr.right - 12, cr.top + 4 };
        fill_rect_c(hdc, bar, ac);

        /* Glyph pill */
        RECT gr = { cr.left + 12, cr.top + 14, cr.left + 54, cr.top + 38 };
        draw_round_card(hdc, gr, ac, ac, 6);
        SelectObject(hdc, g_pt.f_glyph);
        SetTextColor(hdc, RGB(255, 255, 255));
        DrawTextW(hdc, kTools[i].glyph, -1, &gr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        /* Hotkey pill */
        RECT hk = { cr.right - 92, cr.top + 15, cr.right - 10, cr.top + 37 };
        draw_round_card(hdc, hk, RGB(24, 34, 52), RGB(52, 70, 98), 6);
        SelectObject(hdc, g_pt.f_small);
        SetTextColor(hdc, RGB(166, 196, 228));
        DrawTextW(hdc, kTools[i].hotkey, -1, &hk, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        /* Title */
        SelectObject(hdc, g_pt.f_bold);
        SetTextColor(hdc, RGB(246, 250, 255));
        RECT tr = { cr.left + 12, cr.top + 48, cr.right - 12, cr.top + 70 };
        DrawTextW(hdc, kTools[i].title, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        /* Description */
        SelectObject(hdc, g_pt.f_small);
        SetTextColor(hdc, RGB(154, 178, 206));
        RECT dr = { cr.left + 12, cr.top + 72, cr.right - 12, cr.bottom - 10 };
        DrawTextW(hdc, kTools[i].desc, -1, &dr, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);

        g_pt.hub_hits.push_back({ cr, HH_TOOL_CARD, i, 0 });
    }

    /* Bottom Utility Panel (y = 392 .. 496) */
    RECT ucard = { 18, 392, W - 18, 496 };
    draw_round_card(hdc, ucard, RGB(16, 23, 36), RGB(38, 54, 78), 10);

    /* Left: Recent Picked Color Swatches */
    SelectObject(hdc, g_pt.f_small);
    SetTextColor(hdc, RGB(125, 211, 252));
    RECT sw_lbl = { ucard.left + 14, ucard.top + 10, ucard.left + 250, ucard.top + 26 };
    DrawTextW(hdc, L"COLOR PALETTE (Click to copy #HEX)", -1, &sw_lbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    const auto& cols_hist = g_pt.color_history.items();
    int sx = ucard.left + 14;
    for (size_t i = 0; i < cols_hist.size() && i < 8; ++i) {
        RECT sr = { sx, ucard.top + 34, sx + 26, ucard.top + 64 };
        draw_round_card(hdc, sr, rgb_c(cols_hist[i]), RGB(190, 212, 234), 6);
        g_pt.hub_hits.push_back({ sr, HH_SWATCH, static_cast<int>(i), cols_hist[i] });
        sx += 31;
    }

    /* Middle: FancyZones Preset Picker */
    int fx = ucard.left + 276;
    RECT fz_lbl = { fx, ucard.top + 10, fx + 270, ucard.top + 26 };
    SetTextColor(hdc, RGB(167, 139, 250));
    DrawTextW(hdc, L"FANCYZONES ACTIVE LAYOUT", -1, &fz_lbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    static const wchar_t* kPNames[5] = { L"2-Col", L"3-Col", L"60/40", L"2x2", L"3x2" };
    int cur_p = static_cast<int>(active_fz_preset());
    for (int i = 0; i < 5; ++i) {
        RECT pr = { fx + i * 52, ucard.top + 34, fx + i * 52 + 48, ucard.top + 64 };
        bool act = (i == cur_p);
        draw_round_card(hdc, pr, act ? RGB(109, 40, 217) : RGB(24, 34, 52),
                        act ? RGB(196, 181, 253) : RGB(52, 70, 98), 6);
        SetTextColor(hdc, RGB(255, 255, 255));
        DrawTextW(hdc, kPNames[i], -1, &pr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        g_pt.hub_hits.push_back({ pr, HH_ZONE_PRESET, i, 0 });
    }

    /* Right: Clipboard Text Transformers */
    int tx = ucard.left + 550;
    RECT tx_lbl = { tx, ucard.top + 10, ucard.right - 12, ucard.top + 26 };
    SetTextColor(hdc, RGB(244, 114, 182));
    DrawTextW(hdc, L"CLIPBOARD TEXT TRANSFORM", -1, &tx_lbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    static const wchar_t* kTNames[6] = { L"Trim", L"UPPER", L"lower", L"Title", L"NoBlank", L"1-Line" };
    for (int i = 0; i < 6; ++i) {
        int r = i / 3, c = i % 3;
        RECT tr = { tx + c * 86, ucard.top + 32 + r * 30, tx + c * 86 + 80, ucard.top + 56 + r * 30 };
        int hi = static_cast<int>(g_pt.hub_hits.size());
        draw_round_card(hdc, tr, hi == g_pt.hub_hover ? RGB(190, 24, 93) : RGB(28, 38, 56), RGB(80, 98, 128), 6);
        SetTextColor(hdc, RGB(246, 250, 255));
        DrawTextW(hdc, kTNames[i], -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        g_pt.hub_hits.push_back({ tr, HH_TEXT_XFORM, i, 0 });
    }

    /* Bottom status bar */
    RECT st_rc = { 18, 506, W - 18, 530 };
    SetTextColor(hdc, RGB(148, 180, 214));
    DrawTextW(hdc, utf8_w(g_pt.status_msg).c_str(), -1, &st_rc,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    SelectObject(hdc, of);
}

LRESULT CALLBACK hub_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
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
            paint_hub(mem, w, h);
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
            for (int i = 0; i < static_cast<int>(g_pt.hub_hits.size()); ++i) {
                if (PtInRect(&g_pt.hub_hits[static_cast<size_t>(i)].rc, pt)) {
                    found = i;
                    break;
                }
            }
            if (found != g_pt.hub_hover) {
                g_pt.hub_hover = found;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            for (const auto& hz : g_pt.hub_hits) {
                if (!PtInRect(&hz.rc, pt)) continue;
                switch (hz.kind) {
                    case HH_CLOSE:
                        powertoys_win32_hide_hub();
                        return 0;
                    case HH_TOOL_CARD:
                        switch (hz.index) {
                            case 0: powertoys_win32_hide_hub(); powertoys_win32_start_grab_remove(); break;
                            case 1: powertoys_win32_hide_hub(); powertoys_win32_start_color_picker(); break;
                            case 2: powertoys_win32_hide_hub(); powertoys_win32_start_fancyzones(nullptr); break;
                            case 3: powertoys_win32_hide_hub(); powertoys_win32_toggle_always_on_top(nullptr); break;
                            case 4: powertoys_win32_hide_hub(); powertoys_win32_start_ruler(); break;
                            case 5: powertoys_win32_set_awake(!g_pt.awake_enabled); break;
                            case 6: powertoys_win32_transform_clipboard(TextTransform::PlainTrim); break;
                            case 7:
                                dashboard_win32_set_widgets_enabled(true);
                                set_status("Widget Grab & Remove active: click [x] on any widget or drag it to the top Trash zone!");
                                break;
                        }
                        return 0;
                    case HH_SWATCH: {
                        auto fmt = powertoys_format_rgb(
                            static_cast<uint8_t>((hz.val >> 16) & 0xFFU),
                            static_cast<uint8_t>((hz.val >> 8) & 0xFFU),
                            static_cast<uint8_t>(hz.val & 0xFFU));
                        copy_utf8_clipboard(hwnd, fmt.hex);
                        set_status("Copied swatch " + fmt.hex + " (" + fmt.rgb + ") to clipboard.");
                        return 0;
                    }
                    case HH_ZONE_PRESET:
                        if (g_pt.cb.settings) {
                            g_pt.cb.settings->fancyzones_layout_idx = static_cast<uint32_t>(hz.index);
                            if (g_pt.cb.save_settings) g_pt.cb.save_settings(g_pt.cb.ctx);
                        }
                        set_status(std::string("FancyZones preset set to: ") +
                                   zone_layout_name(static_cast<ZoneLayoutPreset>(hz.index)));
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    case HH_TEXT_XFORM:
                        powertoys_win32_transform_clipboard(static_cast<TextTransform>(hz.index));
                        return 0;
                    default:
                        break;
                }
            }
            if (pt.y < 56) {
                ReleaseCapture();
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) {
                powertoys_win32_hide_hub();
                return 0;
            }
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void show_overlay(OverlayMode mode, bool take_snapshot, BYTE alpha) {
    powertoys_win32_close_overlay();
    g_pt.overlay_mode = mode;
    if (take_snapshot) capture_screen_snapshot();
    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    GetCursorPos(&g_pt.cur_pt);

    DWORD ex = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | (alpha < 255 ? WS_EX_LAYERED : 0);
    g_pt.hwnd_overlay = CreateWindowExW(
        ex, kOverlayClass, L"UltraShell PowerToys Overlay",
        WS_POPUP,
        0, 0, sw, sh,
        g_pt.hwnd_host, nullptr, g_pt.hInst, nullptr);
    if (g_pt.hwnd_overlay) {
        if (alpha < 255) {
            SetLayeredWindowAttributes(g_pt.hwnd_overlay, 0, alpha, LWA_ALPHA);
        }
        ShowWindow(g_pt.hwnd_overlay, SW_SHOW);
        SetForegroundWindow(g_pt.hwnd_overlay);
        InvalidateRect(g_pt.hwnd_overlay, nullptr, FALSE);
    }
}

} // namespace

/* ============================================================================
 * PUBLIC API
 * ============================================================================ */

void powertoys_win32_init(HINSTANCE hinst, HWND hwnd_host, const PowerToysHostCallbacks& cb) {
    g_pt.hInst = hinst;
    g_pt.hwnd_host = hwnd_host;
    g_pt.cb = cb;

    /* Seed initial curated swatch history */
    g_pt.color_history.push(0x0B192CU);
    g_pt.color_history.push(0x8B5CF6U);
    g_pt.color_history.push(0xE11D48U);
    g_pt.color_history.push(0xF59E0BU);
    g_pt.color_history.push(0x10B981U);
    g_pt.color_history.push(0x38BDF8U);

    g_pt.f_title = CreateFontW(-17, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_pt.f_bold  = CreateFontW(-13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_pt.f_main  = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_pt.f_small = CreateFontW(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_pt.f_glyph = CreateFontW(-11, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Consolas");
    g_pt.f_big   = CreateFontW(-28, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = hub_wnd_proc;
    wc.lpszClassName = kHubClass;
    RegisterClassExW(&wc);

    wc.style = 0;
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    wc.lpfnWndProc = overlay_wnd_proc;
    wc.lpszClassName = kOverlayClass;
    RegisterClassExW(&wc);

    if (g_pt.cb.settings && g_pt.cb.settings->powertoys_awake) {
        powertoys_win32_set_awake(true);
    }
    powertoys_win32_sync_hotkeys();
}

void powertoys_win32_shutdown() {
    powertoys_win32_close_overlay();
    if (g_pt.awake_enabled) {
        SetThreadExecutionState(ES_CONTINUOUS);
        g_pt.awake_enabled = false;
    }
    if (g_pt.hwnd_host && g_pt.hotkeys_registered) {
        UnregisterHotKey(g_pt.hwnd_host, HOTKEY_POWERTOYS_HUB);
        UnregisterHotKey(g_pt.hwnd_host, HOTKEY_GRAB_REMOVE);
        UnregisterHotKey(g_pt.hwnd_host, HOTKEY_COLOR_PICKER);
        UnregisterHotKey(g_pt.hwnd_host, HOTKEY_FANCYZONES);
        UnregisterHotKey(g_pt.hwnd_host, HOTKEY_ALWAYS_ON_TOP);
        UnregisterHotKey(g_pt.hwnd_host, HOTKEY_SCREEN_RULER);
        g_pt.hotkeys_registered = false;
    }
    if (g_pt.hwnd_hub && IsWindow(g_pt.hwnd_hub)) {
        DestroyWindow(g_pt.hwnd_hub);
        g_pt.hwnd_hub = nullptr;
    }
    HFONT* fonts[] = { &g_pt.f_title, &g_pt.f_bold, &g_pt.f_main, &g_pt.f_small, &g_pt.f_glyph, &g_pt.f_big };
    for (HFONT* f : fonts) {
        if (*f) { DeleteObject(*f); *f = nullptr; }
    }
}

void powertoys_win32_sync_hotkeys() {
    if (!g_pt.hwnd_host) return;
    bool want = !g_pt.cb.settings || (g_pt.cb.settings->powertoys_enabled && g_pt.cb.settings->powertoys_hotkeys);
    if (want && !g_pt.hotkeys_registered) {
        RegisterHotKey(g_pt.hwnd_host, HOTKEY_POWERTOYS_HUB, MOD_CONTROL | MOD_SHIFT, 'P');
        RegisterHotKey(g_pt.hwnd_host, HOTKEY_GRAB_REMOVE,   MOD_CONTROL | MOD_SHIFT, 'X');
        RegisterHotKey(g_pt.hwnd_host, HOTKEY_COLOR_PICKER,  MOD_CONTROL | MOD_SHIFT, 'C');
        RegisterHotKey(g_pt.hwnd_host, HOTKEY_FANCYZONES,    MOD_CONTROL | MOD_SHIFT, 'Z');
        RegisterHotKey(g_pt.hwnd_host, HOTKEY_ALWAYS_ON_TOP, MOD_CONTROL | MOD_SHIFT, 'T');
        RegisterHotKey(g_pt.hwnd_host, HOTKEY_SCREEN_RULER,  MOD_CONTROL | MOD_SHIFT, 'R');
        g_pt.hotkeys_registered = true;
    } else if (!want && g_pt.hotkeys_registered) {
        UnregisterHotKey(g_pt.hwnd_host, HOTKEY_POWERTOYS_HUB);
        UnregisterHotKey(g_pt.hwnd_host, HOTKEY_GRAB_REMOVE);
        UnregisterHotKey(g_pt.hwnd_host, HOTKEY_COLOR_PICKER);
        UnregisterHotKey(g_pt.hwnd_host, HOTKEY_FANCYZONES);
        UnregisterHotKey(g_pt.hwnd_host, HOTKEY_ALWAYS_ON_TOP);
        UnregisterHotKey(g_pt.hwnd_host, HOTKEY_SCREEN_RULER);
        g_pt.hotkeys_registered = false;
    }
}

bool powertoys_win32_handle_hotkey(int hotkey_id) {
    switch (hotkey_id) {
        case HOTKEY_POWERTOYS_HUB: powertoys_win32_toggle_hub();            return true;
        case HOTKEY_GRAB_REMOVE:   powertoys_win32_start_grab_remove();     return true;
        case HOTKEY_COLOR_PICKER:  powertoys_win32_start_color_picker();    return true;
        case HOTKEY_FANCYZONES:    powertoys_win32_start_fancyzones();      return true;
        case HOTKEY_ALWAYS_ON_TOP: powertoys_win32_toggle_always_on_top();  return true;
        case HOTKEY_SCREEN_RULER:  powertoys_win32_start_ruler();           return true;
    }
    return false;
}

void powertoys_win32_show_hub() {
    if (!g_pt.hwnd_hub || !IsWindow(g_pt.hwnd_hub)) {
        RECT wa{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        int sw = wa.right - wa.left;
        int sh = wa.bottom - wa.top;
        int x = wa.left + std::max(10, (sw - kHubW) / 2);
        int y = wa.top  + std::max(10, (sh - kHubH) / 2);
        g_pt.hwnd_hub = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
            kHubClass, L"UltraShell PowerToys Suite",
            WS_POPUP,
            x, y, kHubW, kHubH,
            g_pt.hwnd_host, nullptr, g_pt.hInst, nullptr);
    }
    ShowWindow(g_pt.hwnd_hub, SW_SHOW);
    SetForegroundWindow(g_pt.hwnd_hub);
    InvalidateRect(g_pt.hwnd_hub, nullptr, FALSE);
}

void powertoys_win32_hide_hub() {
    if (g_pt.hwnd_hub && IsWindow(g_pt.hwnd_hub)) ShowWindow(g_pt.hwnd_hub, SW_HIDE);
}

void powertoys_win32_toggle_hub() {
    if (powertoys_win32_is_hub_visible()) powertoys_win32_hide_hub();
    else powertoys_win32_show_hub();
}

bool powertoys_win32_is_hub_visible() {
    return g_pt.hwnd_hub && IsWindow(g_pt.hwnd_hub) && IsWindowVisible(g_pt.hwnd_hub);
}

void powertoys_win32_start_grab_remove() {
    g_pt.grab_dragging = false;
    g_pt.grab_drag_hwnd = nullptr;
    POINT pt{};
    GetCursorPos(&pt);
    update_grab_target(pt);
    show_overlay(OverlayMode::GrabRemove, true, 255);
}

void powertoys_win32_start_color_picker() {
    show_overlay(OverlayMode::ColorPicker, true, 255);
}

void powertoys_win32_start_fancyzones(HWND target_window) {
    if (!target_window) {
        HWND fg = GetForegroundWindow();
        if (fg && fg != g_pt.hwnd_hub && fg != g_pt.hwnd_overlay && fg != g_pt.hwnd_host) {
            target_window = fg;
        }
    }
    g_pt.fz_target_hwnd = target_window;
    g_pt.fz_hover_zone = -1;
    recompute_fz_zones();
    show_overlay(OverlayMode::FancyZones, false, 224);
}

void powertoys_win32_start_ruler() {
    g_pt.ruler_dragging = false;
    g_pt.ruler_has_box = false;
    show_overlay(OverlayMode::ScreenRuler, true, 255);
}

void powertoys_win32_toggle_always_on_top(HWND target_window) {
    HWND tgt = target_window ? target_window : GetForegroundWindow();
    if (!tgt || !IsWindow(tgt) || tgt == g_pt.hwnd_hub || tgt == g_pt.hwnd_overlay || tgt == g_pt.hwnd_host) {
        set_status("Always-On-Top: focus an application window first, then press Ctrl+Shift+T.");
        return;
    }
    LONG_PTR ex = GetWindowLongPtrW(tgt, GWL_EXSTYLE);
    bool make_top = (ex & WS_EX_TOPMOST) == 0;
    SetWindowPos(tgt, make_top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (make_top) g_pt.topmost_windows.insert(tgt);
    else g_pt.topmost_windows.erase(tgt);

    wchar_t title[128] = {};
    GetWindowTextW(tgt, title, 128);
    std::string t8 = w_utf8(title);
    if (t8.empty()) t8 = "Active Window";
    notify_host("UltraShell Always-On-Top",
                std::string(make_top ? "Pinned Always-On-Top: " : "Unpinned Always-On-Top: ") + t8);
}

void powertoys_win32_set_awake(bool enabled) {
    g_pt.awake_enabled = enabled;
    if (enabled) {
        SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
    } else {
        SetThreadExecutionState(ES_CONTINUOUS);
    }
    if (g_pt.cb.settings) {
        g_pt.cb.settings->powertoys_awake = enabled;
        if (g_pt.cb.save_settings) g_pt.cb.save_settings(g_pt.cb.ctx);
    }
    notify_host("UltraShell Keep Awake",
                enabled ? "Keep Awake ENABLED (system & display stay awake)."
                        : "Keep Awake DISABLED (normal power sleep restored).");
}

bool powertoys_win32_is_awake() {
    return g_pt.awake_enabled;
}

bool powertoys_win32_transform_clipboard(TextTransform mode) {
    std::string cur = read_utf8_clipboard(g_pt.hwnd_host);
    if (cur.empty()) {
        set_status("Clipboard has no text to transform.");
        return false;
    }
    std::string next = powertoys_transform_text(cur, mode);
    copy_utf8_clipboard(g_pt.hwnd_host, next);
    set_status(std::string("Clipboard transformed (") + text_transform_name(mode) + "): " +
               std::to_string(next.size()) + " chars.");
    return true;
}

void powertoys_win32_close_overlay() {
    if (g_pt.hwnd_overlay && IsWindow(g_pt.hwnd_overlay)) {
        DestroyWindow(g_pt.hwnd_overlay);
        g_pt.hwnd_overlay = nullptr;
    }
    free_screen_snapshot();
    g_pt.overlay_mode = OverlayMode::None;
    g_pt.grab_dragging = false;
    g_pt.grab_drag_hwnd = nullptr;
    g_pt.ruler_dragging = false;
}

bool powertoys_win32_is_overlay_visible() {
    return g_pt.hwnd_overlay && IsWindow(g_pt.hwnd_overlay) && IsWindowVisible(g_pt.hwnd_overlay);
}

} // namespace openshell

#endif /* _WIN32 */
