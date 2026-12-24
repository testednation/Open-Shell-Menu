/*
 * UltraShell Zero-Dependency Taskbar Plugin: Live RSS News Ticker (Pure C17)
 * Builds to Plugins/UltraShellPlugin_RssTicker.dll (WinXP SP3 -> Win11, zero external deps).
 *
 * Rotates through live RSS/Atom feed headlines fetched by UltraShell.
 * Left-click opens the current article URL in browser; right-click advances to next headline.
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

typedef struct rss_plugin_state {
    os_taskbar_host_api_v1_t host;
    uint32_t current_idx;
    uint32_t total_items;
    uint32_t tick_counter;
    char     headline[256];
    char     link[512];
    HFONT    font_tag;
    HFONT    font_text;
} rss_plugin_state_t;

static void pull_headline(rss_plugin_state_t* s) {
    s->headline[0] = '\0';
    s->link[0] = '\0';
    s->total_items = 0;
    if (s->host.get_rss_headline) {
        if (s->host.get_rss_headline(
                s->host.host_ctx, s->current_idx,
                s->headline, sizeof(s->headline),
                s->link, sizeof(s->link),
                &s->total_items)) {
            if (s->total_items > 0 && s->current_idx >= s->total_items) {
                s->current_idx = 0;
            }
            return;
        }
    }
    snprintf(s->headline, sizeof(s->headline), "UltraShell RSS Ready (Configure in Settings)");
}

static void* OS_TASKBAR_PLUGIN_CALL rss_init(const os_taskbar_host_api_v1_t* host) {
    rss_plugin_state_t* s = (rss_plugin_state_t*)calloc(1, sizeof(rss_plugin_state_t));
    if (!s) return NULL;
    if (host) s->host = *host;
    s->font_tag = CreateFontA(-10, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    s->font_text = CreateFontA(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    pull_headline(s);
    return s;
}

static void OS_TASKBAR_PLUGIN_CALL rss_shutdown(void* st) {
    rss_plugin_state_t* s = (rss_plugin_state_t*)st;
    if (!s) return;
    if (s->font_tag) DeleteObject(s->font_tag);
    if (s->font_text) DeleteObject(s->font_text);
    free(s);
}

static int32_t OS_TASKBAR_PLUGIN_CALL rss_width(void* st, int32_t taskbar_h, int32_t dpi) {
    (void)st; (void)taskbar_h;
    return (210 * (dpi > 0 ? dpi : 96)) / 96;
}

static void OS_TASKBAR_PLUGIN_CALL rss_tick(void* st) {
    rss_plugin_state_t* s = (rss_plugin_state_t*)st;
    if (!s) return;
    s->tick_counter++;
    if (s->tick_counter >= 8) {
        s->tick_counter = 0;
        if (s->total_items > 0) {
            s->current_idx = (s->current_idx + 1) % s->total_items;
        }
        pull_headline(s);
        if (s->host.request_repaint) s->host.request_repaint(s->host.host_ctx);
    } else if (s->total_items == 0) {
        pull_headline(s);
        if (s->total_items > 0 && s->host.request_repaint) {
            s->host.request_repaint(s->host.host_ctx);
        }
    }
}

static void OS_TASKBAR_PLUGIN_CALL rss_paint(
    void* st, void* hdc_ptr, const os_taskbar_rect_t* r, int32_t dpi, bool hovered)
{
    rss_plugin_state_t* s = (rss_plugin_state_t*)st;
    HDC hdc = (HDC)hdc_ptr;
    (void)dpi;
    if (!s || !hdc || !r) return;

    RECT rc = { r->left, r->top, r->right, r->bottom };
    HBRUSH bg = CreateSolidBrush(hovered ? RGB(48, 42, 34) : RGB(28, 32, 38));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    HPEN border = CreatePen(PS_SOLID, 1, hovered ? RGB(242, 138, 46) : RGB(72, 62, 54));
    HGDIOBJ op = SelectObject(hdc, border);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(border);

    /* Orange RSS badge on the left */
    RECT badge = { rc.left + 5, rc.top + 7, rc.left + 35, rc.bottom - 7 };
    HBRUSH bbr = CreateSolidBrush(RGB(228, 114, 24));
    FillRect(hdc, &badge, bbr);
    DeleteObject(bbr);

    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ old_f = s->font_tag ? SelectObject(hdc, s->font_tag) : NULL;
    SetTextColor(hdc, RGB(255, 255, 255));
    DrawTextA(hdc, "RSS", -1, &badge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    if (s->font_text) SelectObject(hdc, s->font_text);
    SetTextColor(hdc, RGB(236, 240, 246));
    RECT rt = { badge.right + 6, rc.top + 2, rc.right - 6, rc.bottom - 2 };
    DrawTextA(hdc, s->headline, -1, &rt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    if (old_f) SelectObject(hdc, old_f);
}

static void OS_TASKBAR_PLUGIN_CALL rss_click(void* st, int32_t button, int32_t x, int32_t y) {
    rss_plugin_state_t* s = (rss_plugin_state_t*)st;
    (void)x; (void)y;
    if (!s) return;
    if (button == OS_PLUGIN_BTN_LEFT) {
        if (s->link[0] && s->host.launch_target) {
            s->host.launch_target(s->host.host_ctx, s->link, false);
        } else if (s->host.open_settings) {
            s->host.open_settings(s->host.host_ctx);
        }
    } else if (button == OS_PLUGIN_BTN_RIGHT) {
        if (s->total_items > 0) {
            s->current_idx = (s->current_idx + 1) % s->total_items;
            s->tick_counter = 0;
            pull_headline(s);
            if (s->host.request_repaint) s->host.request_repaint(s->host.host_ctx);
        }
    }
}

static void OS_TASKBAR_PLUGIN_CALL rss_tooltip(void* st, char* out, size_t cap) {
    rss_plugin_state_t* s = (rss_plugin_state_t*)st;
    if (!s || !out || cap == 0) return;
    snprintf(out, cap, "RSS: %s (Left-click open, Right-click next)", s->headline);
}

OS_TASKBAR_PLUGIN_EXPORT bool OS_TASKBAR_PLUGIN_CALL os_taskbar_plugin_get_v1(os_taskbar_plugin_v1_t* out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    out->api_version       = OS_TASKBAR_PLUGIN_API_VERSION;
    out->id                = "ultrashell.rssticker";
    out->name              = "RSS News Ticker";
    out->version           = "1.0.0";
    out->author            = "UltraShell";
    out->description       = "Live taskbar RSS/Atom headline ticker";
    out->init              = rss_init;
    out->shutdown          = rss_shutdown;
    out->get_desired_width = rss_width;
    out->on_tick           = rss_tick;
    out->paint_win32       = rss_paint;
    out->on_click          = rss_click;
    out->get_tooltip       = rss_tooltip;
    return true;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(hinst);
    return TRUE;
}

#endif /* _WIN32 */
