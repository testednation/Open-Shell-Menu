/*
 * UltraShell Zero-Dependency Start Menu X Engine
 * Implements signature features from Start Menu X (https://www.startmenux.com/index.html):
 *  1. Virtual Groups: Group programs by purpose without changing disk layout, with foldable categories
 *  2. One-Click Launch (Single-click start): Folders remember and launch primary app directly
 *  3. Timer-Based Power Management: Delayed shutdown/sleep timer with countdown & cancel
 *  4. Fullscreen / Multi-Column View: Full-width expanded view of all programs across the screen
 *  5. 25 Quick System Folders: Direct access to all 25 system folders & administration hubs
 *
 * Pure C17/C++20 + Win32 GDI. Zero external dependencies. Windows XP SP3 (5.01) -> Windows 11.
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>

namespace openshell {

/* ============================================================================
 * 1. VIRTUAL GROUPS
 * ============================================================================ */

enum class VirtualGroup : uint8_t {
    All = 0,
    Office,
    Graphics,
    Internet,
    Media,
    System,
    Development,
    Utilities,
    Games,
    Other,
    Count
};

const char* virtual_group_name(VirtualGroup vg);
const char* virtual_group_display_name(VirtualGroup vg);
VirtualGroup virtual_group_from_name(const std::string& name);

/* Classify an application or shortcut into a virtual group based on its name and path */
VirtualGroup classify_program(const std::string& label, const std::string& target_path);

struct VirtualGroupEntry {
    std::string label;
    std::string target;
    std::string subtitle;
    VirtualGroup group = VirtualGroup::Other;
    bool is_dir = false;
};

class VirtualGroupManager {
public:
    VirtualGroupManager();

    /* Active filter tab (VirtualGroup::All displays all or grouped) */
    VirtualGroup active_tab() const { return active_tab_; }
    void set_active_tab(VirtualGroup vg) { active_tab_ = vg; }

    /* Collapsed / Folded state per category */
    bool is_group_folded(VirtualGroup vg) const;
    void set_group_folded(VirtualGroup vg, bool folded);
    void toggle_group_folded(VirtualGroup vg);

    /* Organize a flat or nested program list into classified virtual groups */
    std::vector<VirtualGroupEntry> organize(const std::vector<VirtualGroupEntry>& items) const;

    /* INI serialization for folded state */
    bool save_ini(const std::string& path) const;
    bool load_ini(const std::string& path);

private:
    VirtualGroup active_tab_ = VirtualGroup::All;
    uint32_t folded_mask_ = 0; /* Bitmask for VirtualGroup enum values */
};

/* ============================================================================
 * 2. ONE-CLICK LAUNCH (Single-Click Start)
 * ============================================================================ */

class SmxOneClickStore {
public:
    SmxOneClickStore() = default;

    /* Get the primary launch target for a folder. If unset, selects the first viable program */
    std::string get_primary_target(const std::string& folder_key,
                                  const std::vector<std::string>& candidate_targets) const;

    /* Set or update the primary launch target for a folder */
    void set_primary_target(const std::string& folder_key, const std::string& target);

    /* Check if folder has a designated primary launch target */
    bool has_primary_target(const std::string& folder_key) const;

    /* Clear designated target */
    void clear_primary_target(const std::string& folder_key);

    size_t size() const { return folder_defaults_.size(); }

    /* INI serialization */
    bool save_ini(const std::string& path) const;
    bool load_ini(const std::string& path);

private:
    std::unordered_map<std::string, std::string> folder_defaults_;
};

/* ============================================================================
 * 3. TIMER-BASED POWER MANAGEMENT
 * ============================================================================ */

class SmxPowerTimer {
public:
    SmxPowerTimer() = default;

    void start_timer(const std::string& verb, uint32_t seconds, const std::string& label);
    void cancel_timer();

    bool is_active() const { return active_; }
    uint32_t remaining_seconds() const { return remaining_secs_; }
    uint32_t initial_seconds() const { return initial_secs_; }
    const std::string& verb() const { return verb_; }
    const std::string& label() const { return label_; }

    /* Formatted string (e.g. "29:45" or "01:14:32") */
    std::string formatted_time() const;

    /* Decrement by one second. Returns true if timer expired and verb should execute */
    bool tick_one_second(std::string& out_verb);

private:
    bool        active_ = false;
    uint32_t    initial_secs_ = 0;
    uint32_t    remaining_secs_ = 0;
    std::string verb_;
    std::string label_;
};

/* ============================================================================
 * 4. 25 QUICK SYSTEM FOLDERS
 * ============================================================================ */

struct QuickSystemPlace {
    std::string name;
    std::string target;
    std::string subtitle;
    const char* icon_verb;
};

/* Returns the complete list of 25 Start Menu X quick system folders */
std::vector<QuickSystemPlace> get_25_system_places();

} // namespace openshell
