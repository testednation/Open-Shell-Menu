/*
 * UltraShell Zero-Dependency Reimplementation
 * Cross-Version Windows Virtual Desktops Manager
 */
#include "openshell/virtual_desktops.hpp"

#include <cstdio>
#include <cstring>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

namespace openshell {

#ifdef _WIN32
namespace {

bool is_manageable_app_window(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return false;
    if (GetWindow(hwnd, GW_OWNER) != nullptr) return false;

    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return false;
    if (ex & WS_EX_NOACTIVATE) return false;

    wchar_t cls[64] = {};
    if (!GetClassNameW(hwnd, cls, 63)) return false;

    /* Never hide Shell, Taskbar, Desktop, or UltraShell's own windows */
    if (_wcsicmp(cls, L"Shell_TrayWnd") == 0 ||
        _wcsicmp(cls, L"Shell_SecondaryTrayWnd") == 0 ||
        _wcsicmp(cls, L"Progman") == 0 ||
        _wcsicmp(cls, L"WorkerW") == 0 ||
        _wcsicmp(cls, L"Button") == 0 ||
        wcsncmp(cls, L"UltraShell_", 11) == 0 ||
        wcsncmp(cls, L"OpenShellZero_", 14) == 0) {
        return false;
    }

    int tlen = GetWindowTextLengthW(hwnd);
    if (tlen <= 0) return false;

    RECT rc{};
    if (!GetWindowRect(hwnd, &rc) || (rc.right - rc.left) < 32 || (rc.bottom - rc.top) < 32) {
        return false;
    }
    return true;
}

struct EnumCaptureCtx {
    std::vector<HWND>* out;
};

BOOL CALLBACK enum_visible_windows_proc(HWND hwnd, LPARAM lp) {
    auto* ctx = reinterpret_cast<EnumCaptureCtx*>(lp);
    if (IsWindowVisible(hwnd) && is_manageable_app_window(hwnd)) {
        ctx->out->push_back(hwnd);
    }
    return TRUE;
}

void send_ctrl_win_key(WORD vk) {
    INPUT in[6] = {};
    in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = VK_CONTROL;
    in[1].type = INPUT_KEYBOARD; in[1].ki.wVk = VK_LWIN;
    in[2].type = INPUT_KEYBOARD; in[2].ki.wVk = vk;
    in[3].type = INPUT_KEYBOARD; in[3].ki.wVk = vk;         in[3].ki.dwFlags = KEYEVENTF_KEYUP;
    in[4].type = INPUT_KEYBOARD; in[4].ki.wVk = VK_LWIN;    in[4].ki.dwFlags = KEYEVENTF_KEYUP;
    in[5].type = INPUT_KEYBOARD; in[5].ki.wVk = VK_CONTROL; in[5].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(6, in, sizeof(INPUT));
}

} // namespace
#endif /* _WIN32 */

VirtualDesktopManager::VirtualDesktopManager() {
    init(4);
}

VirtualDesktopManager::~VirtualDesktopManager() {
    restore_all_windows();
}

void VirtualDesktopManager::init(uint32_t count) {
    restore_all_windows();
    if (count < 1) count = 1;
    if (count > 9) count = 9;
    desktops_.clear();
    window_map_.clear();
    active_idx_ = 0;
    for (uint32_t i = 0; i < count; ++i) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "Desktop %u", i + 1);
        desktops_.emplace_back(buf);
    }
}

std::string VirtualDesktopManager::desktop_name(uint32_t idx) const {
    if (idx >= desktops_.size()) return {};
    return desktops_[idx];
}

void VirtualDesktopManager::set_desktop_name(uint32_t idx, const std::string& name) {
    if (idx < desktops_.size() && !name.empty()) {
        desktops_[idx] = name;
    }
}

uint32_t VirtualDesktopManager::add_desktop(const std::string& name) {
    if (desktops_.size() >= 9) return static_cast<uint32_t>(desktops_.size() - 1);
    uint32_t idx = static_cast<uint32_t>(desktops_.size());
    if (name.empty()) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "Desktop %u", idx + 1);
        desktops_.emplace_back(buf);
    } else {
        desktops_.push_back(name);
    }
    return idx;
}

bool VirtualDesktopManager::remove_desktop(uint32_t idx) {
    if (desktops_.size() <= 1 || idx >= desktops_.size()) return false;
    uint32_t fallback = (idx == 0) ? 0 : (idx - 1);
    if (active_idx_ == idx) {
        switch_to(fallback);
    }
    /* Reassign any windows on removed desktop to fallback, and shift higher indices down */
    for (auto& kv : window_map_) {
        if (kv.second == idx) {
            kv.second = fallback;
#ifdef _WIN32
            if (fallback == active_idx_) {
                ShowWindowAsync(reinterpret_cast<HWND>(kv.first), SW_SHOWNOACTIVATE);
            }
#endif
        } else if (kv.second > idx) {
            kv.second -= 1;
        }
    }
    desktops_.erase(desktops_.begin() + idx);
    if (active_idx_ > idx) active_idx_ -= 1;
    if (active_idx_ >= desktops_.size()) active_idx_ = 0;
    return true;
}

void VirtualDesktopManager::prune_closed_windows() {
#ifdef _WIN32
    for (auto it = window_map_.begin(); it != window_map_.end(); ) {
        if (!IsWindow(reinterpret_cast<HWND>(it->first))) {
            it = window_map_.erase(it);
        } else {
            ++it;
        }
    }
#endif
}

bool VirtualDesktopManager::switch_to(uint32_t target_idx) {
    if (target_idx >= desktops_.size()) return false;
    if (target_idx == active_idx_) return true;

    prune_closed_windows();

#ifdef _WIN32
    /* Snapshot all currently visible user windows and assign them to the outgoing desktop */
    std::vector<HWND> current_vis;
    EnumCaptureCtx ctx{ &current_vis };
    EnumWindows(enum_visible_windows_proc, reinterpret_cast<LPARAM>(&ctx));

    for (HWND h : current_vis) {
        uintptr_t key = reinterpret_cast<uintptr_t>(h);
        window_map_[key] = active_idx_;
        ShowWindowAsync(h, SW_HIDE);
    }

    /* Show all windows belonging to target_idx */
    HWND last_shown = nullptr;
    for (const auto& kv : window_map_) {
        if (kv.second == target_idx) {
            HWND h = reinterpret_cast<HWND>(kv.first);
            if (IsWindow(h)) {
                ShowWindowAsync(h, SW_SHOWNOACTIVATE);
                last_shown = h;
            }
        }
    }
    if (last_shown) {
        SetForegroundWindow(last_shown);
    }
#endif

    active_idx_ = target_idx;
    return true;
}

bool VirtualDesktopManager::switch_next() {
    if (desktops_.size() <= 1) return false;
    return switch_to((active_idx_ + 1) % static_cast<uint32_t>(desktops_.size()));
}

bool VirtualDesktopManager::switch_prev() {
    if (desktops_.size() <= 1) return false;
    uint32_t n = static_cast<uint32_t>(desktops_.size());
    return switch_to((active_idx_ + n - 1) % n);
}

void VirtualDesktopManager::track_window(uintptr_t hwnd_val, uint32_t desktop_idx) {
    if (desktop_idx < desktops_.size()) {
        window_map_[hwnd_val] = desktop_idx;
    }
}

bool VirtualDesktopManager::move_window_to(uintptr_t hwnd_val, uint32_t target_idx) {
    if (target_idx >= desktops_.size() || hwnd_val == 0) return false;
    window_map_[hwnd_val] = target_idx;
#ifdef _WIN32
    HWND h = reinterpret_cast<HWND>(hwnd_val);
    if (IsWindow(h)) {
        ShowWindowAsync(h, (target_idx == active_idx_) ? SW_SHOWNOACTIVATE : SW_HIDE);
    }
#endif
    return true;
}

uint32_t VirtualDesktopManager::window_desktop(uintptr_t hwnd_val) const {
    auto it = window_map_.find(hwnd_val);
    return (it == window_map_.end()) ? active_idx_ : it->second;
}

std::vector<VirtualDesktopInfo> VirtualDesktopManager::list_desktops() const {
    std::vector<VirtualDesktopInfo> out;
    out.reserve(desktops_.size());
    for (uint32_t i = 0; i < desktops_.size(); ++i) {
        VirtualDesktopInfo info;
        info.id = i;
        info.name = desktops_[i];
        info.window_count = 0;
        for (const auto& kv : window_map_) {
            if (kv.second == i) info.window_count++;
        }
        out.push_back(std::move(info));
    }
    return out;
}

void VirtualDesktopManager::restore_all_windows() {
#ifdef _WIN32
    for (const auto& kv : window_map_) {
        HWND h = reinterpret_cast<HWND>(kv.first);
        if (IsWindow(h) && !IsWindowVisible(h)) {
            ShowWindowAsync(h, SW_SHOWNOACTIVATE);
        }
    }
#endif
    window_map_.clear();
}

#ifdef _WIN32
bool VirtualDesktopManager::move_foreground_window_to(uint32_t target_idx) {
    HWND fg = GetForegroundWindow();
    if (!is_manageable_app_window(fg)) return false;
    return move_window_to(reinterpret_cast<uintptr_t>(fg), target_idx);
}

void VirtualDesktopManager::win10_native_switch_next() { send_ctrl_win_key(VK_RIGHT); }
void VirtualDesktopManager::win10_native_switch_prev() { send_ctrl_win_key(VK_LEFT); }
void VirtualDesktopManager::win10_native_new_desktop() { send_ctrl_win_key('D'); }
#endif

} // namespace openshell
