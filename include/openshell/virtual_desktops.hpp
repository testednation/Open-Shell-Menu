/*
 * UltraShell Zero-Dependency Reimplementation
 * Cross-Version Windows Virtual Desktops Manager (Windows XP SP3 -> Windows 11)
 *
 * Uses native Win32 window-group visibility management so virtual desktops work
 * identically across Windows XP SP3, 7, 8/8.1, 10, and 11 without relying on
 * unstable undocumented COM GUIDs. Automatically unhides all managed windows
 * on exit so no user window is ever lost.
 */
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace openshell {

struct VirtualDesktopInfo {
    uint32_t    id = 0;
    std::string name;
    size_t      window_count = 0;
};

class VirtualDesktopManager {
public:
    VirtualDesktopManager();
    ~VirtualDesktopManager();

    /* Initialize with N desktops (clamped to 1..9, default 4) */
    void init(uint32_t count = 4);

    uint32_t desktop_count() const { return static_cast<uint32_t>(desktops_.size()); }
    uint32_t active_desktop() const { return active_idx_; }
    std::string desktop_name(uint32_t idx) const;
    void set_desktop_name(uint32_t idx, const std::string& name);

    /* Add a new desktop (up to 9) and return its 0-based index */
    uint32_t add_desktop(const std::string& name = "");

    /* Remove a desktop (moves any windows on it to desktop 0); never removes last desktop */
    bool remove_desktop(uint32_t idx);

    /* Switch active desktop (0-based). On Windows, hides outgoing desktop's windows & shows target's. */
    bool switch_to(uint32_t target_idx);
    bool switch_next();
    bool switch_prev();

    /* Move a tracked window handle (uintptr_t HWND) to another desktop */
    bool move_window_to(uintptr_t hwnd_val, uint32_t target_idx);

    /* Register a window on a specific desktop (used internally & in cross-platform tests) */
    void track_window(uintptr_t hwnd_val, uint32_t desktop_idx);

    /* Query which desktop owns a window (returns active_desktop() if untracked) */
    uint32_t window_desktop(uintptr_t hwnd_val) const;

    /* Return snapshot of desktops with current window counts */
    std::vector<VirtualDesktopInfo> list_desktops() const;

    /* Restore visibility of ALL hidden windows (ALWAYS called on exit!) */
    void restore_all_windows();

#ifdef _WIN32
    /* Move current foreground user window to target desktop */
    bool move_foreground_window_to(uint32_t target_idx);

    /* Optional Windows 10/11 native hotkey bridge (Ctrl+Win+Left / Right / D) */
    static void win10_native_switch_next();
    static void win10_native_switch_prev();
    static void win10_native_new_desktop();
#endif

private:
    void prune_closed_windows();

    std::vector<std::string>               desktops_;
    uint32_t                               active_idx_ = 0;
    std::unordered_map<uintptr_t, uint32_t> window_map_; /* HWND -> desktop index */
};

} // namespace openshell
