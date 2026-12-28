/*
 * UltraShell Zero-Dependency Reimplementation
 * Independent Watermark-Free Desktop Shell, Pinned Taskbar & Drag-to-Create Widgets
 *
 * Pure Win32 GDI + stock APIs (XP SP3 -> Windows 11, zero third-party deps).
 */
#pragma once

#ifdef _WIN32

#include <windows.h>
#include <cstdint>
#include <string>

#include "openshell/settings.hpp"
#include "openshell/plugin_host.hpp"

namespace openshell {

/* Callbacks bridging Independent Shell & Pinned Taskbar to UltraShellMenu host */
struct ShellHostCallbacks {
    void*                 ctx = nullptr;
    OpenShellSettings*    settings = nullptr;
    TaskbarPluginManager* plugin_mgr = nullptr;

    void (*save_settings)(void* ctx) = nullptr;
    void (*toggle_menu)(void* ctx) = nullptr;
    void (*open_start_context)(void* ctx, int scr_x, int scr_y) = nullptr;
    void (*launch_target)(void* ctx, const char* target, bool admin) = nullptr;
    void (*open_settings)(void* ctx) = nullptr;
    void (*toggle_dashboard)(void* ctx) = nullptr;
    void (*toggle_widgets)(void* ctx) = nullptr;
    void (*toggle_powertoys)(void* ctx) = nullptr;
    uint32_t (*get_active_desktop)(void* ctx) = nullptr;
    uint32_t (*get_desktop_count)(void* ctx) = nullptr;
    std::string (*get_desktop_name)(void* ctx, uint32_t idx) = nullptr;
    void (*switch_desktop)(void* ctx, uint32_t idx) = nullptr;
    void (*force_close_hwnd)(void* ctx, HWND target) = nullptr;
};

/* Initialize Independent Shell & Pinned Taskbar subsystem (registers window classes) */
void shell_win32_init(HINSTANCE hinst, HWND hwnd_host, const ShellHostCallbacks& cb);

/* Shutdown & destroy Desktop Canvas, Independent Taskbar, and unregister AppBar */
void shell_win32_shutdown();

/* Synchronize visibility & wallpaper of Independent Desktop Canvas + Taskbar with settings */
void shell_win32_apply_settings();

/* Periodic 1-second tick: refreshes clock, running window list, and embedded taskbar plugins */
void shell_win32_tick();

/* Pin / unpin an application executable or shortcut on the UltraShell Taskbar */
bool shell_win32_pin_app(const std::string& target_utf8);
bool shell_win32_unpin_app(const std::string& target_utf8);
bool shell_win32_is_app_pinned(const std::string& target_utf8);

/* Trigger a repaint of the Independent Desktop Canvas and Taskbar */
void shell_win32_repaint();

/* Scaled height of taskbar based on DPI and taskbar_height setting */
int scaled_taskbar_height();

/* Query window handles & visibility */
bool shell_win32_is_shell_active();
bool shell_win32_is_taskbar_visible();
HWND shell_win32_desktop_hwnd();
HWND shell_win32_taskbar_hwnd();

/* Optional demo rubber-band rectangle for visual screenshot verification (-demo-drag) */
void shell_win32_set_demo_drag_rect(bool enabled, int x1, int y1, int x2, int y2);

/* Reversible per-user Windows Shell registration (HKCU\...\Winlogon\Shell) */
bool shell_win32_register_user_shell(const std::string& exe_path_utf8);
bool shell_win32_restore_explorer_shell();

} // namespace openshell

#endif /* _WIN32 */
