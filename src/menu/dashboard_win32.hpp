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

/* Access config for status summaries */
const DashboardConfig& dashboard_win32_config();

} // namespace openshell

#endif /* _WIN32 */
