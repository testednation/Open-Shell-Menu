#pragma once
/*
 * UltraShell v6.0 — Omni UI & System Rescue Win32 Module (Zero External Deps)
 *
 * Hosts:
 *  - Omni Command Palette (Alt+Space / -palette): MFT + Math + Units + Color + Commands + Web Bangs
 *  - Instant Disk Space Treemap / Storage Radar (-storage)
 *  - Duplicate File Finder with SHA-256 verification (-dupes)
 *  - Clipboard History Manager (Ctrl+Shift+V / -clipboard)
 *  - UltraKill Process Radar (Ctrl+Shift+K / -ultrakill): TrustedInstaller Kill / Suspend / Priority
 *  - Quick Screenshot + Annotate + Pin Region to Desktop (Ctrl+Shift+S / -snip)
 *  - PowerRename Bulk File Renamer (-rename)
 *  - Windows Hosts File Editor (-hosts)
 *  - LAN Local File & Clipboard Drop (-landrop)
 *  - Quick Settings Flyout (-quicksettings): Volume, Network, Power Plan, Night Light, Presets, .uspack
 *  - Pure-Win32 Task View & Virtual Desktops Switcher (Ctrl+Shift+Tab / -taskview)
 */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "openshell/config_pack.hpp"
#include "openshell/mft_index.hpp"
#include "openshell/mft_superpowers.hpp"
#include "openshell/rescue_suite.hpp"
#include "openshell/search_query.hpp"
#include "openshell/settings.hpp"

#include <cstdint>
#include <string>

namespace openshell {

struct OmniHostCallbacks {
    void*              ctx = nullptr;
    OpenShellSettings* settings = nullptr;
    MftIndex*          mft_index = nullptr;
    RankStore*         ranks = nullptr;
    FileActivityLog*   activity_log = nullptr;
    std::string        settings_path;

    void        (*save_settings)(void* ctx) = nullptr;
    void        (*apply_preset)(void* ctx, WorkspacePreset preset) = nullptr;
    void        (*launch_target)(void* ctx, const char* target, bool as_admin) = nullptr;
    void        (*open_settings)(void* ctx) = nullptr;
    void        (*open_dashboard)(void* ctx) = nullptr;
    void        (*open_powertoys)(void* ctx) = nullptr;
    void        (*reload_all)(void* ctx) = nullptr;
    void        (*notify)(void* ctx, const char* title, const char* body) = nullptr;
    uint32_t    (*get_active_desktop)(void* ctx) = nullptr;
    uint32_t    (*get_desktop_count)(void* ctx) = nullptr;
    std::string (*get_desktop_name)(void* ctx, uint32_t idx) = nullptr;
    void        (*switch_desktop)(void* ctx, uint32_t idx) = nullptr;
};

void omni_win32_init(HINSTANCE hInst, HWND hwnd_host, const OmniHostCallbacks& cb);
void omni_win32_shutdown();
void omni_win32_tick();
bool omni_win32_handle_hotkey(int hotkey_id);
bool omni_win32_handle_clipboard_update();

/* Window entry points */
void omni_win32_toggle_palette(const char* initial_query = nullptr);
void omni_win32_show_storage_radar(const char* root_prefix = "");
void omni_win32_show_dupe_finder();
void omni_win32_show_clipboard();
void omni_win32_show_ultrakill();
void omni_win32_start_snip_annotate();
void omni_win32_show_bulk_rename();
void omni_win32_show_hosts_editor();
void omni_win32_show_landrop();
void omni_win32_show_quick_settings();
void omni_win32_show_task_view();

/* Night Light gamma helper (0 = neutral, 1..100 = warm amber shift) */
bool omni_win32_apply_night_light(uint32_t strength);

/* Execute an Omni command action_id (e.g. "cmd:storage", "cmd:mode:xp", "copy:...", "url:...") */
void omni_win32_execute_action(const std::string& action_id);

/* Live telemetry helpers used by new v6.0 floating widgets */
void omni_win32_get_net_rates(double& rx_kbps, double& tx_kbps, int& ping_ms);
WeatherSnapshot omni_win32_get_weather_snapshot();
void omni_win32_trigger_weather_refresh();

/* Check if any Omni overlay/palette is open (for clean Double-ESC dismissal) */
bool omni_win32_dismiss_if_open();

} // namespace openshell
#endif
