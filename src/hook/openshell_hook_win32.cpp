/*
 * Open-Shell Zero-Dependency Reimplementation
 * OpenShellHook.dll — Pure Win32 Taskbar, Win-Key & Classic Explorer Hook
 *
 * Zero ATL, zero Detours, zero external runtime dependencies.
 * Dynamically resolves SetWindowCompositionAttribute so the DLL loads cleanly
 * on Windows XP SP3 through Windows 11 24H2+.
 */
#ifdef _WIN32

#define OPENSHELL_HOOK_BUILD
#include "openshell/hook_api.h"

#include <cstring>

namespace {

HINSTANCE g_hInst = nullptr;
HHOOK     g_kbd_hook = nullptr;
HWND      g_host_hwnd = nullptr;
UINT      g_wm_toggle = 0;
UINT      g_wm_force_close = 0;
bool      g_intercept_win = true;
bool      g_explorer_backspace = true;
bool      g_double_esc_enable = true;
uint32_t  g_double_esc_ms = 350;
bool      g_esc_is_down = false;
DWORD     g_last_esc_tick = 0;

bool      g_win_down = false;
bool      g_win_combo_used = false;
DWORD     g_win_vk = 0;

/* Undocumented Win10/11 SetWindowCompositionAttribute structures (dynamically loaded) */
enum ACCENT_STATE {
    ACCENT_DISABLED = 0,
    ACCENT_ENABLE_GRADIENT = 1,
    ACCENT_ENABLE_TRANSPARENTGRADIENT = 2,
    ACCENT_ENABLE_BLURBEHIND = 3,
    ACCENT_ENABLE_ACRYLICBLURBEHIND = 4,
    ACCENT_INVALID_STATE = 5
};

struct ACCENT_POLICY {
    int AccentState;
    int AccentFlags;
    DWORD GradientColor; /* AABBGGRR */
    int AnimationId;
};

struct WINDOWCOMPOSITIONATTRIBDATA {
    DWORD Attrib;
    PVOID pvData;
    SIZE_T cbData;
};

using PFN_SetWindowCompositionAttribute = BOOL (WINAPI*)(HWND, WINDOWCOMPOSITIONATTRIBDATA*);

bool is_explorer_file_view_focused() {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    wchar_t cls[64] = {};
    if (!GetClassNameW(fg, cls, 63)) return false;
    if (_wcsicmp(cls, L"CabinetWClass") != 0 && _wcsicmp(cls, L"ExploreWClass") != 0) {
        return false;
    }
    GUITHREADINFO gti{};
    gti.cbSize = sizeof(gti);
    DWORD tid = GetWindowThreadProcessId(fg, nullptr);
    if (!GetGUIThreadInfo(tid, &gti) || !gti.hwndFocus) return false;
    wchar_t fcls[64] = {};
    if (!GetClassNameW(gti.hwndFocus, fcls, 63)) return false;
    /* Only intercept Backspace when focus is in the file list, never in Edit/Search/Address boxes */
    return _wcsicmp(fcls, L"DirectUIHWND") == 0 ||
           _wcsicmp(fcls, L"SysListView32") == 0 ||
           _wcsicmp(fcls, L"SHELLDLL_DefView") == 0;
}

void trigger_explorer_navigate_up() {
    INPUT inputs[4] = {};
    inputs[0].type = INPUT_KEYBOARD; inputs[0].ki.wVk = VK_MENU;
    inputs[1].type = INPUT_KEYBOARD; inputs[1].ki.wVk = VK_UP;
    inputs[2].type = INPUT_KEYBOARD; inputs[2].ki.wVk = VK_UP;   inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
    inputs[3].type = INPUT_KEYBOARD; inputs[3].ki.wVk = VK_MENU; inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, inputs, sizeof(INPUT));
}

LRESULT CALLBACK low_level_kbd_proc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && lParam != 0) {
        const auto* kbd = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        const bool is_injected = (kbd->flags & LLKHF_INJECTED) != 0;

        if (!is_injected && g_intercept_win) {
            const bool is_down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
            const bool is_up   = (wParam == WM_KEYUP   || wParam == WM_SYSKEYUP);

            if (kbd->vkCode == VK_LWIN || kbd->vkCode == VK_RWIN) {
                if (is_down) {
                    if (!g_win_down) {
                        g_win_down = true;
                        /* Fix #2569: if Shift/Ctrl/Alt is already held (e.g. Shift+Win chord), never trigger Start Menu */
                        bool mod_held = ((GetAsyncKeyState(VK_SHIFT)   & 0x8000) != 0) ||
                                        ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0) ||
                                        ((GetAsyncKeyState(VK_MENU)    & 0x8000) != 0);
                        g_win_combo_used = mod_held;
                        g_win_vk = kbd->vkCode;
                    }
                    /* Pass down so Win+E / Win+R / Win+X / Win+Shift+S shortcuts continue working seamlessly */
                } else if (is_up && g_win_down && kbd->vkCode == g_win_vk) {
                    g_win_down = false;
                    bool mod_held = ((GetAsyncKeyState(VK_SHIFT)   & 0x8000) != 0) ||
                                    ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0) ||
                                    ((GetAsyncKeyState(VK_MENU)    & 0x8000) != 0);
                    if (!g_win_combo_used && !mod_held && g_host_hwnd && IsWindow(g_host_hwnd)) {
                        /* Suppress Windows' built-in Start Menu by injecting a harmless dummy key
                           before release and toggling UltraShell instead */
                        INPUT dummy[2] = {};
                        dummy[0].type = INPUT_KEYBOARD; dummy[0].ki.wVk = 0xFF;
                        dummy[1].type = INPUT_KEYBOARD; dummy[1].ki.wVk = 0xFF; dummy[1].ki.dwFlags = KEYEVENTF_KEYUP;
                        SendInput(2, dummy, sizeof(INPUT));
                        PostMessageW(g_host_hwnd, g_wm_toggle, 0, 0);
                    }
                    g_win_combo_used = false;
                }
            } else if (g_win_down && (is_down || is_up)) {
                /* Any other key pressed or released while Win is held (e.g. Win+Shift+S, Win+E): let OS handle it */
                g_win_combo_used = true;
            }
        }

        /* Open-Shell #2605: Alt+M in Start menu triggers Explorer's "Minimize all" (table 251 FVIRTKEY|FALT 'M' -> 419)
           instead of the menu item with accelerator M. When any OpenShell/UltraShell start menu window is visible,
           swallow Alt+M so Explorer's accelerator table never minimizes windows, and dispatch WM_SYSCHAR
           directly to the active menu window. */
        if (!is_injected && (kbd->vkCode == 'M' || kbd->vkCode == 'm')) {
            const bool is_alt_down = ((kbd->flags & LLKHF_ALTDOWN) != 0) ||
                                     ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0);
            if (is_alt_down) {
                HWND menu_wnd = FindWindowW(L"UltraShellMenu", nullptr);
                if (!menu_wnd || !IsWindowVisible(menu_wnd)) {
                    menu_wnd = FindWindowW(L"OpenShell.CMenuContainer", nullptr);
                }
                if (!menu_wnd || !IsWindowVisible(menu_wnd)) {
                    menu_wnd = FindWindowW(L"ClassicShell.CMenuContainer", nullptr);
                }
                if (menu_wnd && IsWindowVisible(menu_wnd)) {
                    if (wParam == WM_SYSKEYDOWN) {
                        /* Send WM_SYSCHAR directly to menu window with Alt context bit (bit 29) */
                        LPARAM char_lp = 1 | (1 << 29);
                        PostMessageW(menu_wnd, WM_SYSCHAR, static_cast<WPARAM>('m'), char_lp);
                    }
                    return 1; /* Swallowed: suppress Explorer table 251 command 419 */
                }
            }
        }

        /* Double-ESC Force-Close Foreground Window/Process (ignores held auto-repeat & modifier combos) */
        if (!is_injected && g_double_esc_enable && kbd->vkCode == VK_ESCAPE) {
            if (wParam == WM_KEYUP || wParam == WM_SYSKEYUP) {
                g_esc_is_down = false;
            } else if (wParam == WM_KEYDOWN && !g_esc_is_down) {
                g_esc_is_down = true;
                bool has_mod = ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0) ||
                               ((GetAsyncKeyState(VK_MENU)    & 0x8000) != 0) ||
                               ((GetAsyncKeyState(VK_SHIFT)   & 0x8000) != 0) ||
                               g_win_down;
                if (has_mod) {
                    g_last_esc_tick = 0;
                } else {
                    DWORD now = GetTickCount();
                    DWORD delta = now - g_last_esc_tick;
                    if (g_last_esc_tick != 0 && delta >= 20 && delta <= g_double_esc_ms) {
                        g_last_esc_tick = 0;
                        if (g_host_hwnd && IsWindow(g_host_hwnd) && g_wm_force_close != 0) {
                            PostMessageW(g_host_hwnd, g_wm_force_close, 0, 0);
                        }
                    } else {
                        g_last_esc_tick = now;
                    }
                }
            }
        } else if (!is_injected && (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) && kbd->vkCode != VK_ESCAPE) {
            /* Any other key pressed resets the pending single-Esc tap */
            g_last_esc_tick = 0;
        }

        /* Classic Explorer Backspace -> Navigate Up to Parent Folder */
        if (!is_injected && g_explorer_backspace &&
            wParam == WM_KEYDOWN && kbd->vkCode == VK_BACK &&
            (GetAsyncKeyState(VK_CONTROL) & 0x8000) == 0 &&
            (GetAsyncKeyState(VK_MENU) & 0x8000) == 0 &&
            is_explorer_file_view_focused()) {
            trigger_explorer_navigate_up();
            return 1;
        }
    }
    return CallNextHookEx(g_kbd_hook, nCode, wParam, lParam);
}

} // namespace

extern "C" {

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        g_hInst = hinstDLL;
        DisableThreadLibraryCalls(hinstDLL);
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        OpenShellHook_Uninstall();
    }
    return TRUE;
}

OS_HOOK_API bool __stdcall OpenShellHook_Install(
    HWND menu_host_hwnd,
    bool intercept_win_key,
    bool explorer_backspace_up)
{
    g_host_hwnd = menu_host_hwnd;
    g_intercept_win = intercept_win_key;
    g_explorer_backspace = explorer_backspace_up;
    if (!g_wm_toggle) {
        g_wm_toggle = RegisterWindowMessageW(OS_WM_TOGGLE_MENU_NAMEW);
    }
    if (!g_wm_force_close) {
        g_wm_force_close = RegisterWindowMessageW(OS_WM_FORCE_CLOSE_NAMEW);
    }
    if (!g_kbd_hook) {
        g_kbd_hook = SetWindowsHookExW(WH_KEYBOARD_LL, low_level_kbd_proc, g_hInst, 0);
    }
    return g_kbd_hook != nullptr;
}

OS_HOOK_API void __stdcall OpenShellHook_Uninstall(void) {
    if (g_kbd_hook) {
        UnhookWindowsHookEx(g_kbd_hook);
        g_kbd_hook = nullptr;
    }
    g_host_hwnd = nullptr;
    g_last_esc_tick = 0;
    g_esc_is_down = false;
}

OS_HOOK_API void __stdcall OpenShellHook_UpdateOptions(
    bool intercept_win_key,
    bool explorer_backspace_up)
{
    g_intercept_win = intercept_win_key;
    g_explorer_backspace = explorer_backspace_up;
}

OS_HOOK_API void __stdcall OpenShellHook_SetDoubleEscForceClose(bool enable, uint32_t window_ms) {
    g_double_esc_enable = enable;
    if (window_ms < 120) window_ms = 120;
    if (window_ms > 1500) window_ms = 1500;
    g_double_esc_ms = window_ms;
    g_last_esc_tick = 0;
    g_esc_is_down = false;
}

OS_HOOK_API HWND __stdcall OpenShellHook_FindPrimaryTaskbar(void) {
    return FindWindowW(L"Shell_TrayWnd", nullptr);
}

OS_HOOK_API HWND __stdcall OpenShellHook_FindStartButton(HWND taskbar_hwnd) {
    if (!taskbar_hwnd) taskbar_hwnd = OpenShellHook_FindPrimaryTaskbar();
    if (!taskbar_hwnd) return nullptr;
    HWND btn = FindWindowExW(taskbar_hwnd, nullptr, L"Start", nullptr);
    if (!btn) {
        /* Windows 7 top-level Start button fallback */
        btn = FindWindowW(L"Button", L"Start");
    }
    return btn;
}

OS_HOOK_API bool __stdcall OpenShellHook_ApplyTaskbarStyle(
    HWND taskbar_hwnd,
    bool enable,
    uint8_t opacity,
    uint32_t rgb_color)
{
    if (!taskbar_hwnd || !IsWindow(taskbar_hwnd)) return false;
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (!hUser32) return false;
    auto pfn = reinterpret_cast<PFN_SetWindowCompositionAttribute>(
        reinterpret_cast<void*>(GetProcAddress(hUser32, "SetWindowCompositionAttribute")));
    if (!pfn) return false;

    uint32_t r = (rgb_color >> 16) & 0xFFU;
    uint32_t g = (rgb_color >> 8) & 0xFFU;
    uint32_t b = rgb_color & 0xFFU;
    DWORD abgr = (static_cast<DWORD>(opacity) << 24) | (b << 16) | (g << 8) | r;

    ACCENT_POLICY policy{};
    policy.AccentState = enable ? ACCENT_ENABLE_ACRYLICBLURBEHIND : ACCENT_DISABLED;
    policy.AccentFlags = 2;
    policy.GradientColor = enable ? abgr : 0;

    WINDOWCOMPOSITIONATTRIBDATA data{};
    data.Attrib = 19; /* WCA_ACCENT_POLICY */
    data.pvData = &policy;
    data.cbData = sizeof(policy);
    return pfn(taskbar_hwnd, &data) != FALSE;
}

} // extern "C"

#endif /* _WIN32 */
