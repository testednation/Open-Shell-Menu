/*
 * UltraShell Zero-Dependency Taskbar Plugin: Tesla / OpenDeck Dashboard Launcher (Pure C17)
 * Builds to Plugins/UltraShellPlugin_Dashboard.dll (WinXP SP3 -> Win11, zero external deps).
 *
 * Left-click toggles the Tesla/OpenDeck Dashboard overlay.
 * Right-click toggles floating per-desktop desktop widgets on/off.
 */
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openshell/taskbar_plugin.h"

typedef struct deck_plugin_state {
    os_taskbar_host_api_v1_t host;
    uint32_t active_desktop;
    uint32_t desktop_count;
    HFONT    font_bold;
    HFONT    font_small;
} deck_plugin_state_t;

static void refresh_state(deck_plugin_state_t* s) {
    uint32_t a = 0, c = 4;
    if (s->host.get_desktop_info) {
        s->host.get_desktop_info(s->host.host_ctx, &a, &c);
    }
    s->active_desktop = a;
    s->desktop_count = (c > 0) ? c : 4;
}

static void* OS_TASKBAR_PLUGIN_CALL deck_init(const os_taskbar_host_api_v1_t* host) {
    deck_plugin_state_t* s = (deck_plugin_state_t*)calloc(1, sizeof(deck_plugin_state_t));
    if (!s) return NULL;
    if (host) s->host = *host;
    s->font_bold = CreateFontA(-11, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    s->font_small = CreateFontA(-10, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    refresh_state(s);
    return s;
}

static void OS_TASKBAR_PLUGIN_CALL deck_shutdown(void* st) {
    deck_plugin_state_t* s = (deck_plugin_state_t*)st;
    if (!s) return;
    if (s->font_bold) DeleteObject(s->font_bold);
    if (s->font_small) DeleteObject(s->font_small);
    free(s);
}

static int32_t OS_TASKBAR_PLUGIN_CALL deck_width(void* st, int32_t taskbar_h, int32_t dpi) {
    (void)st; (void)taskbar_h;
    return (96 * (dpi > 0 ? dpi : 96)) / 96;
}

static void OS_TASKBAR_PLUGIN_CALL deck_tick(void* st) {
    deck_plugin_state_t* s = (deck_plugin_state_t*)st;
    if (!s) return;
    uint32_t prev = s->active_desktop;
    refresh_state(s);
    if (prev != s->active_desktop && s->host.request_repaint) {
        s->host.request_repaint(s->host.host_ctx);
    }
}

static void OS_TASKBAR_PLUGIN_CALL deck_paint(
    void* st, void* hdc_ptr, const os_taskbar_rect_t* r, int32_t dpi, bool hovered)
{
    deck_plugin_state_t* s = (deck_plugin_state_t*)st;
    HDC hdc = (HDC)hdc_ptr;
    (void)dpi;
    if (!s || !hdc || !r) return;
    refresh_state(s);

    RECT rc = { r->left, r->top, r->right, r->bottom };
    HBRUSH bg = CreateSolidBrush(hovered ? RGB(22, 48, 70) : RGB(17, 26, 38));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    /* Top cyan Tesla accent bar */
    RECT accent = { rc.left + 1, rc.top + 1, rc.right - 1, rc.top + 3 };
    HBRUSH ab = CreateSolidBrush(hovered ? RGB(0, 212, 255) : RGB(0, 168, 232));
    FillRect(hdc, &accent, ab);
    DeleteObject(ab);

    HPEN border = CreatePen(PS_SOLID, 1, hovered ? RGB(0, 200, 245) : RGB(44, 64, 88));
    HGDIOBJ op = SelectObject(hdc, border);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(border);

    /* 2x2 OpenDeck pad glyph on the left */
    int gx = rc.left + 9;
    int gy = (rc.top + rc.bottom) / 2 - 7;
    COLORREF pad_cols[4] = {
        RGB(0, 180, 216), RGB(59, 130, 246),
        RGB(16, 185, 129), RGB(245, 158, 11)
    };
    for (int i = 0; i < 4; ++i) {
        int px = gx + (i % 2) * 8;
        int py = gy + (i / 2) * 8;
        RECT pr = { px, py, px + 6, py + 6 };
        HBRUSH pb = CreateSolidBrush(pad_cols[i]);
        FillRect(hdc, &pr, pb);
        DeleteObject(pb);
    }

    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ old_f = s->font_bold ? SelectObject(hdc, s->font_bold) : NULL;
    SetTextColor(hdc, RGB(236, 246, 255));
    RECT rt = { gx + 21, rc.top + 4, rc.right - 5, (rc.top + rc.bottom) / 2 + 1 };
    DrawTextA(hdc, "DECK", -1, &rt, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    if (s->font_small) SelectObject(hdc, s->font_small);
    SetTextColor(hdc, RGB(125, 211, 252));
    char sub[24];
    snprintf(sub, sizeof(sub), "D%u HUD", s->active_desktop + 1);
    RECT rs = { gx + 21, (rc.top + rc.bottom) / 2 - 1, rc.right - 5, rc.bottom - 3 };
    DrawTextA(hdc, sub, -1, &rs, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    if (old_f) SelectObject(hdc, old_f);
}

static void OS_TASKBAR_PLUGIN_CALL deck_click(void* st, int32_t button, int32_t x, int32_t y) {
    deck_plugin_state_t* s = (deck_plugin_state_t*)st;
    (void)x; (void)y;
    if (!s) return;
    if (button == OS_PLUGIN_BTN_LEFT && s->host.toggle_dashboard) {
        s->host.toggle_dashboard(s->host.host_ctx);
    } else if (button == OS_PLUGIN_BTN_RIGHT && s->host.toggle_desktop_widgets) {
        s->host.toggle_desktop_widgets(s->host.host_ctx);
    }
}

static void OS_TASKBAR_PLUGIN_CALL deck_tooltip(void* st, char* out, size_t cap) {
    deck_plugin_state_t* s = (deck_plugin_state_t*)st;
    if (!s || !out || cap == 0) return;
    snprintf(out, cap, "UltraShell OpenDeck Dashboard (Desktop %u) - Left-click: Deck, Right-click: Widgets",
             s->active_desktop + 1);
}

OS_TASKBAR_PLUGIN_EXPORT bool OS_TASKBAR_PLUGIN_CALL os_taskbar_plugin_get_v1(os_taskbar_plugin_v1_t* out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    out->api_version       = OS_TASKBAR_PLUGIN_API_VERSION;
    out->id                = "ultrashell.dashboard";
    out->name              = "Tesla / OpenDeck Dashboard";
    out->version           = "1.0.0";
    out->author            = "UltraShell";
    out->description       = "Toggle Tesla/OpenDeck Dashboard & per-desktop widgets";
    out->init              = deck_init;
    out->shutdown          = deck_shutdown;
    out->get_desired_width = deck_width;
    out->on_tick           = deck_tick;
    out->paint_win32       = deck_paint;
    out->on_click          = deck_click;
    out->get_tooltip       = deck_tooltip;
    return true;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(hinst);
    return TRUE;
}

#endif /* _WIN32 */
