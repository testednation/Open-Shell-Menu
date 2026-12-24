/*
 * Open-Shell Zero-Dependency Taskbar Plugin: Seconds Clock & MFT Quick-Search Pill (Pure C17)
 * Builds to OpenShellPlugin_QuickSearch.dll (WinXP SP3 -> Win11, zero external deps).
 *
 * Displays live HH:MM:SS + indexed NTFS MFT count on the taskbar.
 * Left-click pops open the Start Menu focused on live MFT Search; right-click opens Settings.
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

typedef struct quicksearch_state {
    os_taskbar_host_api_v1_t host;
    char     time_str[16];
    uint64_t mft_files;
    uint64_t mft_dirs;
    HFONT    font_bold;
    HFONT    font_small;
} quicksearch_state_t;

static void refresh_state(quicksearch_state_t* s) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    snprintf(s->time_str, sizeof(s->time_str), "%02u:%02u:%02u",
             (unsigned)st.wHour, (unsigned)st.wMinute, (unsigned)st.wSecond);
    if (s->host.get_mft_stats) {
        s->host.get_mft_stats(s->host.host_ctx, &s->mft_files, &s->mft_dirs);
    }
}

static void* OS_TASKBAR_PLUGIN_CALL qs_init(const os_taskbar_host_api_v1_t* host) {
    quicksearch_state_t* s = (quicksearch_state_t*)calloc(1, sizeof(quicksearch_state_t));
    if (!s) return NULL;
    if (host) s->host = *host;
    s->font_bold = CreateFontA(-12, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    s->font_small = CreateFontA(-10, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    refresh_state(s);
    return s;
}

static void OS_TASKBAR_PLUGIN_CALL qs_shutdown(void* st) {
    quicksearch_state_t* s = (quicksearch_state_t*)st;
    if (!s) return;
    if (s->font_bold) DeleteObject(s->font_bold);
    if (s->font_small) DeleteObject(s->font_small);
    free(s);
}

static int32_t OS_TASKBAR_PLUGIN_CALL qs_width(void* st, int32_t taskbar_h, int32_t dpi) {
    (void)st; (void)taskbar_h;
    return (118 * (dpi > 0 ? dpi : 96)) / 96;
}

static void OS_TASKBAR_PLUGIN_CALL qs_tick(void* st) {
    quicksearch_state_t* s = (quicksearch_state_t*)st;
    if (!s) return;
    refresh_state(s);
    if (s->host.request_repaint) {
        s->host.request_repaint(s->host.host_ctx);
    }
}

static void OS_TASKBAR_PLUGIN_CALL qs_paint(
    void* st, void* hdc_ptr, const os_taskbar_rect_t* r, int32_t dpi, bool hovered)
{
    quicksearch_state_t* s = (quicksearch_state_t*)st;
    HDC hdc = (HDC)hdc_ptr;
    (void)dpi;
    if (!s || !hdc || !r) return;

    RECT rc = { r->left, r->top, r->right, r->bottom };
    HBRUSH bg = CreateSolidBrush(hovered ? RGB(38, 72, 114) : RGB(26, 36, 48));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    HPEN border = CreatePen(PS_SOLID, 1, hovered ? RGB(96, 205, 255) : RGB(56, 72, 92));
    HGDIOBJ op = SelectObject(hdc, border);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(border);

    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ old_f = s->font_bold ? SelectObject(hdc, s->font_bold) : NULL;
    SetTextColor(hdc, RGB(240, 246, 255));
    RECT r1 = { rc.left + 6, rc.top + 2, rc.right - 6, (rc.top + rc.bottom) / 2 + 1 };
    DrawTextA(hdc, s->time_str, -1, &r1, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    if (s->font_small) SelectObject(hdc, s->font_small);
    SetTextColor(hdc, RGB(120, 200, 255));
    char sub[40];
    uint64_t total = s->mft_files + s->mft_dirs;
    if (total >= 1000ULL) {
        snprintf(sub, sizeof(sub), "MFT %lluk  [Search]", (unsigned long long)(total / 1000ULL));
    } else if (total > 0) {
        snprintf(sub, sizeof(sub), "MFT %llu  [Search]", (unsigned long long)total);
    } else {
        snprintf(sub, sizeof(sub), "MFT Quick Search");
    }
    RECT r2 = { rc.left + 4, (rc.top + rc.bottom) / 2, rc.right - 4, rc.bottom - 2 };
    DrawTextA(hdc, sub, -1, &r2, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    if (old_f) SelectObject(hdc, old_f);
}

static void OS_TASKBAR_PLUGIN_CALL qs_click(void* st, int32_t button, int32_t x, int32_t y) {
    quicksearch_state_t* s = (quicksearch_state_t*)st;
    (void)x; (void)y;
    if (!s) return;
    if (button == OS_PLUGIN_BTN_LEFT && s->host.open_start_menu) {
        s->host.open_start_menu(s->host.host_ctx, "");
    } else if (button == OS_PLUGIN_BTN_RIGHT && s->host.open_settings) {
        s->host.open_settings(s->host.host_ctx);
    }
}

static void OS_TASKBAR_PLUGIN_CALL qs_tooltip(void* st, char* out, size_t cap) {
    quicksearch_state_t* s = (quicksearch_state_t*)st;
    if (!s || !out || cap == 0) return;
    snprintf(out, cap, "Time: %s | %llu MFT entries (Click to search)",
             s->time_str, (unsigned long long)(s->mft_files + s->mft_dirs));
}

OS_TASKBAR_PLUGIN_EXPORT bool OS_TASKBAR_PLUGIN_CALL os_taskbar_plugin_get_v1(os_taskbar_plugin_v1_t* out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    out->api_version       = OS_TASKBAR_PLUGIN_API_VERSION;
    out->id                = "openshell.quicksearch";
    out->name              = "Seconds Clock & MFT Quick Search";
    out->version           = "1.0.0";
    out->author            = "Open-Shell Zero";
    out->description       = "Live seconds clock + one-click NTFS MFT search pill";
    out->init              = qs_init;
    out->shutdown          = qs_shutdown;
    out->get_desired_width = qs_width;
    out->on_tick           = qs_tick;
    out->paint_win32       = qs_paint;
    out->on_click          = qs_click;
    out->get_tooltip       = qs_tooltip;
    return true;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(hinst);
    return TRUE;
}

#endif /* _WIN32 */
