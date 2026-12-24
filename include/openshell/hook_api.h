/*
 * Open-Shell Zero-Dependency Reimplementation
 * OpenShellHook.dll Public C API (Taskbar, Start Button & Explorer Integration)
 */
#ifndef OPENSHELL_HOOK_API_H
#define OPENSHELL_HOOK_API_H

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <stdint.h>
#  include <stdbool.h>

#  ifdef OPENSHELL_HOOK_BUILD
#    define OS_HOOK_API __declspec(dllexport)
#  else
#    define OS_HOOK_API __declspec(dllimport)
#  endif

#  ifdef __cplusplus
extern "C" {
#  endif

/* Registered window messages posted to menu host */
#  define OS_WM_TOGGLE_MENU_NAMEW  L"OpenShellZero_ToggleMenu"
#  define OS_WM_FORCE_CLOSE_NAMEW  L"UltraShell_ForceCloseForeground"

/* Install global Win-key, Classic Explorer Backspace-Up & Double-ESC Force-Close hook */
OS_HOOK_API bool __stdcall OpenShellHook_Install(HWND menu_host_hwnd, bool intercept_win_key, bool explorer_backspace_up);
OS_HOOK_API void __stdcall OpenShellHook_Uninstall(void);
OS_HOOK_API void __stdcall OpenShellHook_UpdateOptions(bool intercept_win_key, bool explorer_backspace_up);
OS_HOOK_API void __stdcall OpenShellHook_SetDoubleEscForceClose(bool enable, uint32_t window_ms);

/* Taskbar & Start button discovery helpers */
OS_HOOK_API HWND __stdcall OpenShellHook_FindPrimaryTaskbar(void);
OS_HOOK_API HWND __stdcall OpenShellHook_FindStartButton(HWND taskbar_hwnd);

/* Apply taskbar glass/acrylic/opacity customization via dynamic SetWindowCompositionAttribute */
OS_HOOK_API bool __stdcall OpenShellHook_ApplyTaskbarStyle(HWND taskbar_hwnd, bool enable, uint8_t opacity, uint32_t rgb_color);

#  ifdef __cplusplus
}
#  endif
#endif /* _WIN32 */

#endif /* OPENSHELL_HOOK_API_H */
