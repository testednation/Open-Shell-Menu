/*
 * UltraShell Zero-Dependency Taskbar Plugin: Virtual Desktops Switcher (Pure C17)
 * Builds to Plugins/UltraShellPlugin_Desktops.dll (WinXP SP3 -> Win11, zero external deps).
 *
 * Displays interactive [ 1 ][ 2 ][ 3 ][ 4 ] desktop cells directly on the taskbar.
 * Left-click any cell to switch desktops instantly; right-click to open Settings.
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

typedef struct desktops_state {
    os_taskbar_host_api_v1_t host;
    uint32_t active_idx;
    uint32_t count;
    int32_t  last_w;
    HFONT    font;
} desktops_state_t;

static void refresh_desktops(desktops_state_t* s) {
    uint32_t act = 0, cnt = 4;
    if (s->host.get_desktop_info) {
        s->host.get_desktop_info(s->host.host_ctx, &act, &cnt);
    }
    if (cnt < 1) cnt = 1;
    if (cnt > 9) cnt = 9;
    s->active_idx = act;
    s->count = cnt;
}

static void* OS_TASKBAR_PLUGIN_CALL vd_init(const os_taskbar_host_api_v1_t* host) {
    desktops_state_t* s = (desktops_state_t*)calloc(1, sizeof(desktops_state_t));
    if (!s) return NULL;
    if (host) s->host = *host;
    s->count = 4;
    s->font = CreateFontA(-12, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    refresh_desktops(s);
    return s;
}

static void OS_TASKBAR_PLUGIN_CALL vd_shutdown(void* st) {
    desktops_state_t* s = (desktops_state_t*)st;
    if (!s) return;
    if (s->font) DeleteObject(s->font);
    free(s);
}

static int32_t OS_TASKBAR_PLUGIN_CALL vd_width(void* st, int32_t taskbar_h, int32_t dpi) {
    desktops_state_t* s = (desktops_state_t*)st;
    (void)taskbar_h;
    refresh_desktops(s);
    int32_t cell = (24 * (dpi > 0 ? dpi : 96)) / 96;
    int32_t w = (int32_t)s->count * (cell + 2) + 8;
    s->last_w = w;
    return w;
}

static void OS_TASKBAR_PLUGIN_CALL vd_tick(void* st) {
    desktops_state_t* s = (desktops_state_t*)st;
    if (!s) return;
    uint32_t prev_a = s->active_idx, prev_c = s->count;
    refresh_desktops(s);
    if ((prev_a != s->active_idx || prev_c != s->count) && s->host.request_repaint) {
        s->host.request_repaint(s->host.host_ctx);
    }
}

static void OS_TASKBAR_PLUGIN_CALL vd_paint(
    void* st, void* hdc_ptr, const os_taskbar_rect_t* r, int32_t dpi, bool hovered)
{
    desktops_state_t* s = (desktops_state_t*)st;
    HDC hdc = (HDC)hdc_ptr;
    (void)dpi;
    if (!s || !hdc || !r) return;
    refresh_desktops(s);

    RECT rc = { r->left, r->top, r->right, r->bottom };
    HBRUSH bg = CreateSolidBrush(hovered ? RGB(34, 46, 62) : RGB(24, 32, 42));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    HPEN border = CreatePen(PS_SOLID, 1, hovered ? RGB(96, 175, 245) : RGB(56, 70, 86));
    HGDIOBJ op = SelectObject(hdc, border);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(border);

    int total_w = (rc.right - rc.left) - 6;
    int cell_w = (s->count > 0) ? (total_w / (int)s->count) : total_w;
    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ old_f = s->font ? SelectObject(hdc, s->font) : NULL;

    for (uint32_t i = 0; i < s->count; ++i) {
        RECT cell = {
            rc.left + 3 + (int)i * cell_w + 1,
            rc.top + 4,
            rc.left + 3 + (int)(i + 1) * cell_w - 1,
            rc.bottom - 4
        };
        bool active = (i == s->active_idx);
        HBRUSH cb = CreateSolidBrush(active ? RGB(0, 120, 215) : RGB(40, 50, 64));
        FillRect(hdc, &cell, cb);
        DeleteObject(cb);

        SetTextColor(hdc, active ? RGB(255, 255, 255) : RGB(180, 198, 216));
        char num[4];
        snprintf(num, sizeof(num), "%u", i + 1);
        DrawTextA(hdc, num, -1, &cell, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    if (old_f) SelectObject(hdc, old_f);
}

static void OS_TASKBAR_PLUGIN_CALL vd_click(void* st, int32_t button, int32_t rel_x, int32_t rel_y) {
    desktops_state_t* s = (desktops_state_t*)st;
    (void)rel_y;
    if (!s) return;
    if (button == OS_PLUGIN_BTN_LEFT && s->host.switch_desktop && s->count > 0 && s->last_w > 6) {
        int cell_w = (s->last_w - 6) / (int)s->count;
        if (cell_w > 0) {
            int idx = (rel_x - 3) / cell_w;
            if (idx < 0) idx = 0;
            if ((uint32_t)idx >= s->count) idx = (int)s->count - 1;
            s->host.switch_desktop(s->host.host_ctx, (uint32_t)idx);
            s->active_idx = (uint32_t)idx;
            if (s->host.request_repaint) s->host.request_repaint(s->host.host_ctx);
        }
    } else if (button == OS_PLUGIN_BTN_RIGHT && s->host.open_settings) {
        s->host.open_settings(s->host.host_ctx);
    }
}

static void OS_TASKBAR_PLUGIN_CALL vd_tooltip(void* st, char* out, size_t cap) {
    desktops_state_t* s = (desktops_state_t*)st;
    if (!s || !out || cap == 0) return;
    snprintf(out, cap, "Virtual Desktop %u of %u (Click to switch)", s->active_idx + 1, s->count);
}

OS_TASKBAR_PLUGIN_EXPORT bool OS_TASKBAR_PLUGIN_CALL os_taskbar_plugin_get_v1(os_taskbar_plugin_v1_t* out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    out->api_version       = OS_TASKBAR_PLUGIN_API_VERSION;
    out->id                = "ultrashell.desktops";
    out->name              = "Virtual Desktops Switcher";
    out->version           = "1.0.0";
    out->author            = "UltraShell";
    out->description       = "Taskbar virtual desktop pager (WinXP SP3 -> Win11)";
    out->init              = vd_init;
    out->shutdown          = vd_shutdown;
    out->get_desired_width = vd_width;
    out->on_tick           = vd_tick;
    out->paint_win32       = vd_paint;
    out->on_click          = vd_click;
    out->get_tooltip       = vd_tooltip;
    return true;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(hinst);
    return TRUE;
}

#endif /* _WIN32 */
