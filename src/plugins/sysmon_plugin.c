/*
 * Open-Shell Zero-Dependency Taskbar Plugin: Live CPU & RAM Monitor (Pure C17)
 * Builds to OpenShellPlugin_SysMon.dll (WinXP SP3 -> Win11, zero external deps).
 *
 * Displays live CPU% + RAM% with a rolling mini sparkline directly on the taskbar.
 * Left-click opens Task Manager; right-click opens Resource Monitor / Settings.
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

#define HIST_LEN 20

typedef struct sysmon_state {
    os_taskbar_host_api_v1_t host;
    uint64_t prev_idle;
    uint64_t prev_kernel;
    uint64_t prev_user;
    bool     has_prev;
    int      cpu_pct;
    int      ram_pct;
    uint8_t  history[HIST_LEN];
    int      hist_pos;
    HFONT    font;
} sysmon_state_t;

static uint64_t ft_to_u64(FILETIME ft) {
    return ((uint64_t)ft.dwHighDateTime << 32) | (uint64_t)ft.dwLowDateTime;
}

static void sample_metrics(sysmon_state_t* s) {
    FILETIME idle_ft, kern_ft, user_ft;
    if (GetSystemTimes(&idle_ft, &kern_ft, &user_ft)) {
        uint64_t idle = ft_to_u64(idle_ft);
        uint64_t kern = ft_to_u64(kern_ft);
        uint64_t user = ft_to_u64(user_ft);
        if (s->has_prev) {
            uint64_t d_idle = idle - s->prev_idle;
            uint64_t d_sys  = (kern - s->prev_kernel) + (user - s->prev_user);
            if (d_sys > 0 && d_sys >= d_idle) {
                s->cpu_pct = (int)(((d_sys - d_idle) * 100ULL) / d_sys);
                if (s->cpu_pct > 100) s->cpu_pct = 100;
            }
        }
        s->prev_idle = idle;
        s->prev_kernel = kern;
        s->prev_user = user;
        s->has_prev = true;
    }

    MEMORYSTATUSEX ms;
    memset(&ms, 0, sizeof(ms));
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        s->ram_pct = (int)ms.dwMemoryLoad;
    }

    s->history[s->hist_pos] = (uint8_t)s->cpu_pct;
    s->hist_pos = (s->hist_pos + 1) % HIST_LEN;
}

static void* OS_TASKBAR_PLUGIN_CALL sysmon_init(const os_taskbar_host_api_v1_t* host) {
    sysmon_state_t* s = (sysmon_state_t*)calloc(1, sizeof(sysmon_state_t));
    if (!s) return NULL;
    if (host) s->host = *host;
    s->font = CreateFontA(-11, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    sample_metrics(s);
    return s;
}

static void OS_TASKBAR_PLUGIN_CALL sysmon_shutdown(void* st) {
    sysmon_state_t* s = (sysmon_state_t*)st;
    if (!s) return;
    if (s->font) DeleteObject(s->font);
    free(s);
}

static int32_t OS_TASKBAR_PLUGIN_CALL sysmon_width(void* st, int32_t taskbar_h, int32_t dpi) {
    (void)st; (void)taskbar_h;
    return (116 * (dpi > 0 ? dpi : 96)) / 96;
}

static void OS_TASKBAR_PLUGIN_CALL sysmon_tick(void* st) {
    sysmon_state_t* s = (sysmon_state_t*)st;
    if (!s) return;
    sample_metrics(s);
    if (s->host.request_repaint) {
        s->host.request_repaint(s->host.host_ctx);
    }
}

static void OS_TASKBAR_PLUGIN_CALL sysmon_paint(
    void* st, void* hdc_ptr, const os_taskbar_rect_t* r, int32_t dpi, bool hovered)
{
    sysmon_state_t* s = (sysmon_state_t*)st;
    HDC hdc = (HDC)hdc_ptr;
    (void)dpi;
    if (!s || !hdc || !r) return;

    RECT rc = { r->left, r->top, r->right, r->bottom };
    HBRUSH bg = CreateSolidBrush(hovered ? RGB(42, 58, 76) : RGB(28, 36, 46));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    HPEN border = CreatePen(PS_SOLID, 1, hovered ? RGB(96, 175, 245) : RGB(56, 70, 86));
    HGDIOBJ old_pen = SelectObject(hdc, border);
    HGDIOBJ old_br  = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(border);

    /* Mini sparkline on the right half */
    int gx = rc.left + 64;
    int gw = (rc.right - 5) - gx;
    int gy = rc.top + 5;
    int gh = (rc.bottom - 5) - gy;
    if (gw > 10 && gh > 8) {
        HBRUSH gbg = CreateSolidBrush(RGB(16, 22, 28));
        RECT grc = { gx, gy, gx + gw, gy + gh };
        FillRect(hdc, &grc, gbg);
        DeleteObject(gbg);

        COLORREF line_col = (s->cpu_pct >= 85) ? RGB(240, 82, 82)
                          : (s->cpu_pct >= 55 ? RGB(245, 185, 66) : RGB(78, 205, 130));
        HPEN gp = CreatePen(PS_SOLID, 1, line_col);
        HGDIOBJ op2 = SelectObject(hdc, gp);
        for (int i = 0; i < HIST_LEN; ++i) {
            int idx = (s->hist_pos + i) % HIST_LEN;
            int px = gx + (i * (gw - 1)) / (HIST_LEN - 1);
            int py = gy + gh - 1 - ((int)s->history[idx] * (gh - 2)) / 100;
            if (i == 0) MoveToEx(hdc, px, py, NULL);
            else LineTo(hdc, px, py);
        }
        SelectObject(hdc, op2);
        DeleteObject(gp);
    }

    /* Text readout on left half */
    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ old_font = s->font ? SelectObject(hdc, s->font) : NULL;
    char l1[24], l2[24];
    snprintf(l1, sizeof(l1), "CPU %2d%%", s->cpu_pct);
    snprintf(l2, sizeof(l2), "RAM %2d%%", s->ram_pct);

    RECT t1 = { rc.left + 5, rc.top + 2, rc.left + 62, (rc.top + rc.bottom) / 2 };
    RECT t2 = { rc.left + 5, (rc.top + rc.bottom) / 2, rc.left + 62, rc.bottom - 2 };
    SetTextColor(hdc, RGB(130, 225, 170));
    DrawTextA(hdc, l1, -1, &t1, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SetTextColor(hdc, RGB(135, 195, 250));
    DrawTextA(hdc, l2, -1, &t2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (old_font) SelectObject(hdc, old_font);
}

static void OS_TASKBAR_PLUGIN_CALL sysmon_click(void* st, int32_t button, int32_t x, int32_t y) {
    sysmon_state_t* s = (sysmon_state_t*)st;
    (void)x; (void)y;
    if (!s || !s->host.launch_target) return;
    if (button == OS_PLUGIN_BTN_LEFT) {
        s->host.launch_target(s->host.host_ctx, "taskmgr.exe", false);
    } else if (button == OS_PLUGIN_BTN_RIGHT && s->host.open_settings) {
        s->host.open_settings(s->host.host_ctx);
    }
}

static void OS_TASKBAR_PLUGIN_CALL sysmon_tooltip(void* st, char* out, size_t cap) {
    sysmon_state_t* s = (sysmon_state_t*)st;
    if (!s || !out || cap == 0) return;
    snprintf(out, cap, "CPU: %d%% | RAM: %d%% (Click for Task Manager)", s->cpu_pct, s->ram_pct);
}

OS_TASKBAR_PLUGIN_EXPORT bool OS_TASKBAR_PLUGIN_CALL os_taskbar_plugin_get_v1(os_taskbar_plugin_v1_t* out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    out->api_version       = OS_TASKBAR_PLUGIN_API_VERSION;
    out->id                = "openshell.sysmon";
    out->name              = "System Monitor (CPU/RAM)";
    out->version           = "1.0.0";
    out->author            = "Open-Shell Zero";
    out->description       = "Live taskbar CPU & RAM sparkline widget";
    out->init              = sysmon_init;
    out->shutdown          = sysmon_shutdown;
    out->get_desired_width = sysmon_width;
    out->on_tick           = sysmon_tick;
    out->paint_win32       = sysmon_paint;
    out->on_click          = sysmon_click;
    out->get_tooltip       = sysmon_tooltip;
    return true;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(hinst);
    return TRUE;
}

#endif /* _WIN32 */
