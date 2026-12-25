/*
 * UltraShell Zero-Dependency Windows XP Power Icons, Flyout & Emergency Dialog UI
 *
 * Pure Win32 GDI vector icons (zero external PNGs/DLLs, WinXP SP3 5.01 compatible):
 *  - draw_xp_power_icon_win32(): Glossy XP-style rounded-square vector badges at any size
 *  - power_win32_show_flyout(): Custom XP-icon Start Menu Power Flyout (replaces plain HMENU)
 *  - power_win32_show_dialog(): Iconic XP "Turn Off Computer" + Advanced Startup + Direct Motherboard Emergency Power dialog
 */
#pragma once

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "openshell/power_engine.hpp"

namespace openshell {

struct PowerUiCallbacks {
    void* ctx = nullptr;
    void (*on_power_verb)(void* ctx, const char* verb) = nullptr;
};

void power_win32_init(HINSTANCE hInst, HWND hwnd_host, const PowerUiCallbacks& cb);
void power_win32_shutdown();

/* Draw a crisp, glossy Windows XP-style vector power icon into RECT r */
void draw_xp_power_icon_win32(HDC hdc, const RECT& r, PowerIconKind kind, bool hovered = false);

/* Show the XP-icon Power Menu Flyout anchored near (anchor_x, anchor_y) in screen coords */
void power_win32_show_flyout(int anchor_x, int anchor_y);
void power_win32_hide_flyout();

/* Show the full XP "Turn Off Computer" + Advanced Startup + Direct Motherboard Emergency Dialog */
void power_win32_show_dialog(bool focus_advanced = false, bool arm_emergency = false);
void power_win32_hide_dialog();
bool power_win32_is_dialog_visible();

} // namespace openshell
#endif /* _WIN32 */
