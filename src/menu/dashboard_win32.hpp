/*
 * UltraShell Zero-Dependency Reimplementation
 * Win32 Tesla / OpenDeck Dashboard Overlay & Floating Per-Desktop Widgets UI
 */
#pragma once

#ifdef _WIN32

#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

#include "openshell/dashboard.hpp"
#include "openshell/rss_feed.hpp"

namespace openshell {

/* Callbacks bridging Dashboard/Widgets to UltraShellMenu host state */
struct DashboardHostCallbacks {
    void* ctx = nullptr;
    uint32_t (*get_active_desktop)(void* ctx) = nullptr;
    uint32_t (*get_desktop_count)(void* ctx) = nullptr;
    std::string (*get_desktop_name)(void* ctx, uint32_t idx) = nullptr;
    void (*switch_desktop)(void* ctx, uint32_t idx) = nullptr;
    void (*open_mft_search)(void* ctx, const char* query) = nullptr;
    void (*launch_target)(void* ctx, const char* target, bool admin) = nullptr;
    void (*open_settings)(void* ctx) = nullptr;
    void (*get_mft_stats)(void* ctx, uint64_t* out_files, uint64_t* out_dirs) = nullptr;
    std::vector<RssItem> (*get_rss_items)(void* ctx) = nullptr;
    void (*on_widgets_toggled)(void* ctx, bool enabled) = nullptr;
};

/* Initialize dashboard subsystem, register window classes, load dashboard.ini */
void dashboard_win32_init(HINSTANCE hinst, HWND hwnd_host, const std::string& ini_path,
                          const DashboardHostCallbacks& cb, bool widgets_enabled);

/* Shutdown & destroy dashboard and all floating widget windows */
void dashboard_win32_shutdown();

/* Show / hide / toggle the full Tesla/OpenDeck Dashboard window */
void dashboard_win32_show();
void dashboard_win32_hide();
void dashboard_win32_toggle();
bool dashboard_win32_is_visible();

/* Enable/disable and synchronize floating per-desktop widgets with active Virtual Desktop */
void dashboard_win32_set_widgets_enabled(bool enabled);
bool dashboard_win32_widgets_enabled();
void dashboard_win32_sync_desktop_widgets();

/* 1-second tick to update live clock, CPU/RAM telemetry sparkline, and RSS cards */
void dashboard_win32_tick();

/* Create a floating widget from a desktop drag-rectangle or file drop */
uint32_t dashboard_win32_create_widget_from_drag(
    WidgetKind kind,
    int32_t desktop_idx,
    int32_t x1, int32_t y1, int32_t x2, int32_t y2,
    const std::string& custom_title = "",
    const std::string& note_or_target = "");

/* Query whether an HWND is one of UltraShell's floating desktop widgets */
bool dashboard_win32_is_widget_hwnd(HWND hwnd);

/* Remove a floating desktop widget directly by its HWND (used by Grab & Remove) */
bool dashboard_win32_remove_widget_by_hwnd(HWND hwnd);

/* Access config for status summaries */
const DashboardConfig& dashboard_win32_config();

} // namespace openshell

#endif /* _WIN32 */
