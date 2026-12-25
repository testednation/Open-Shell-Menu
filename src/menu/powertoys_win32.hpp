/*
 * UltraShell Zero-Dependency Reimplementation
 * Win32 PowerToys Suite UI: Grab & Remove, Color Picker, FancyZones,
 * Always-On-Top, Screen Ruler, Keep Awake & Clipboard Cleaner
 *
 * Pure Win32 GDI + stock APIs (XP SP3 5.01 -> Windows 11, zero third-party deps).
 */
#pragma once

#ifdef _WIN32

#include <windows.h>
#include <cstdint>
#include <string>

#include "openshell/powertoys.hpp"
#include "openshell/settings.hpp"

namespace openshell {

struct PowerToysHostCallbacks {
    void*              ctx = nullptr;
    OpenShellSettings* settings = nullptr;

    void (*save_settings)(void* ctx) = nullptr;
    void (*pin_to_taskbar)(void* ctx, const char* target_utf8) = nullptr;
    void (*force_close_hwnd)(void* ctx, HWND target) = nullptr;
    void (*show_notification)(void* ctx, const char* title, const char* body) = nullptr;
    bool (*remove_widget_hwnd)(void* ctx, HWND widget_hwnd) = nullptr;
};

/* Global hotkey IDs registered on hwnd_host (Ctrl+Shift+P/X/C/Z/T/R) */
constexpr int HOTKEY_POWERTOYS_HUB   = 9101; /* Ctrl+Shift+P */
constexpr int HOTKEY_GRAB_REMOVE     = 9102; /* Ctrl+Shift+X */
constexpr int HOTKEY_COLOR_PICKER    = 9103; /* Ctrl+Shift+C */
constexpr int HOTKEY_FANCYZONES      = 9104; /* Ctrl+Shift+Z */
constexpr int HOTKEY_ALWAYS_ON_TOP   = 9105; /* Ctrl+Shift+T */
constexpr int HOTKEY_SCREEN_RULER    = 9106; /* Ctrl+Shift+R */

/* Initialize & shutdown PowerToys subsystem */
void powertoys_win32_init(HINSTANCE hinst, HWND hwnd_host, const PowerToysHostCallbacks& cb);
void powertoys_win32_shutdown();

/* Register / unregister global PowerToys hotkeys on hwnd_host */
void powertoys_win32_sync_hotkeys();
bool powertoys_win32_handle_hotkey(int hotkey_id);

/* Open / hide / toggle the UltraShell PowerToys Command Hub */
void powertoys_win32_show_hub();
void powertoys_win32_hide_hub();
void powertoys_win32_toggle_hub();
bool powertoys_win32_is_hub_visible();

/* Launch individual PowerToys tools */
void powertoys_win32_start_grab_remove();
void powertoys_win32_start_color_picker();
void powertoys_win32_start_fancyzones(HWND target_window = nullptr);
void powertoys_win32_start_ruler();
void powertoys_win32_toggle_always_on_top(HWND target_window = nullptr);
void powertoys_win32_set_awake(bool enabled);
bool powertoys_win32_is_awake();
bool powertoys_win32_transform_clipboard(TextTransform mode);

/* Close any active full-screen overlay */
void powertoys_win32_close_overlay();
bool powertoys_win32_is_overlay_visible();

} // namespace openshell

#endif /* _WIN32 */
