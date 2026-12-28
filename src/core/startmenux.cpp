/*
 * UltraShell Zero-Dependency Start Menu X Engine Implementation
 * Pure C17/C++20. Zero external dependencies. Windows XP SP3 (5.01) -> Windows 11.
 */
#include "openshell/startmenux.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace openshell {

namespace {

std::string to_lower_ascii(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    }
    return out;
}

} // namespace

/* ============================================================================
 * 1. VIRTUAL GROUPS
 * ============================================================================ */

const char* virtual_group_name(VirtualGroup vg) {
    switch (vg) {
        case VirtualGroup::All:         return "All";
        case VirtualGroup::Office:      return "Office";
        case VirtualGroup::Graphics:    return "Graphics";
        case VirtualGroup::Internet:    return "Internet";
        case VirtualGroup::Media:       return "Media";
        case VirtualGroup::System:      return "System";
        case VirtualGroup::Development: return "Development";
        case VirtualGroup::Utilities:   return "Utilities";
        case VirtualGroup::Games:       return "Games";
        case VirtualGroup::Other:       return "Other";
        default:                        return "Other";
    }
}

const char* virtual_group_display_name(VirtualGroup vg) {
    switch (vg) {
        case VirtualGroup::All:         return "All Programs";
        case VirtualGroup::Office:      return "Office & Productivity";
        case VirtualGroup::Graphics:    return "Graphics & Design";
        case VirtualGroup::Internet:    return "Internet & Network";
        case VirtualGroup::Media:       return "Media & Audio";
        case VirtualGroup::System:      return "System & Administration";
        case VirtualGroup::Development: return "Development & Engineering";
        case VirtualGroup::Utilities:   return "Utilities & Tools";
        case VirtualGroup::Games:       return "Games & Entertainment";
        case VirtualGroup::Other:       return "Other Applications";
        default:                        return "Programs";
    }
}

VirtualGroup virtual_group_from_name(const std::string& name) {
    std::string n = to_lower_ascii(name);
    if (n == "all")         return VirtualGroup::All;
    if (n == "office")      return VirtualGroup::Office;
    if (n == "graphics")    return VirtualGroup::Graphics;
    if (n == "internet" || n == "web") return VirtualGroup::Internet;
    if (n == "media" || n == "audio" || n == "video") return VirtualGroup::Media;
    if (n == "system" || n == "admin") return VirtualGroup::System;
    if (n == "development" || n == "dev" || n == "code") return VirtualGroup::Development;
    if (n == "utilities" || n == "utils" || n == "tools") return VirtualGroup::Utilities;
    if (n == "games" || n == "game") return VirtualGroup::Games;
    return VirtualGroup::Other;
}

VirtualGroup classify_program(const std::string& label, const std::string& target_path) {
    std::string hay = to_lower_ascii(label + " " + target_path);

    /* 1. Office & Productivity */
    static const char* kOfficeKeys[] = {
        "winword", "excel", "powerpnt", "outlook", "onenote", "wordpad", "soffice",
        "libreoffice", "acrobat", "foxit", "pdf", "writer", "calc", "impress",
        "notion", "obsidian", "evernote", "document", "spreadsheet", "presentation",
        nullptr
    };
    for (int i = 0; kOfficeKeys[i]; ++i) {
        if (hay.find(kOfficeKeys[i]) != std::string::npos) return VirtualGroup::Office;
    }

    /* 2. Graphics & Design */
    static const char* kGraphicsKeys[] = {
        "photoshop", "illustrator", "indesign", "lightroom", "gimp", "inkscape",
        "blender", "paint", "mspaint", "paint.net", "corel", "canva", "autocad",
        "solidworks", "xara", "figma", "sketch", "photo", "drawing", "render",
        nullptr
    };
    for (int i = 0; kGraphicsKeys[i]; ++i) {
        if (hay.find(kGraphicsKeys[i]) != std::string::npos) return VirtualGroup::Graphics;
    }

    /* 3. Internet & Network */
    static const char* kNetKeys[] = {
        "chrome", "firefox", "msedge", "opera", "brave", "vivaldi", "safari",
        "thunderbird", "discord", "telegram", "slack", "zoom", "teams", "skype",
        "putty", "filezilla", "winscp", "browser", "mail", "messenger", "torrent",
        "wireguard", "openvpn", nullptr
    };
    for (int i = 0; kNetKeys[i]; ++i) {
        if (hay.find(kNetKeys[i]) != std::string::npos) return VirtualGroup::Internet;
    }

    /* 4. Media & Audio */
    static const char* kMediaKeys[] = {
        "vlc", "wmplayer", "spotify", "audacity", "foobar", "itunes", "winamp",
        "obs64", "obs32", "handbrake", "premiere", "music", "video", "player",
        "sound", "recording", "equalizer", "audio", "codec", nullptr
    };
    for (int i = 0; kMediaKeys[i]; ++i) {
        if (hay.find(kMediaKeys[i]) != std::string::npos) return VirtualGroup::Media;
    }

    /* 5. Development & Engineering */
    static const char* kDevKeys[] = {
        "code", "devenv", "visual studio", "sublime", "pycharm", "clion", "intellij",
        "rider", "webstorm", "git", "python", "node", "rust", "cargo", "gcc",
        "g++", "clang", "cmake", "ninja", "terminal", "powershell", "wsl", "docker",
        "postman", "wireshark", nullptr
    };
    for (int i = 0; kDevKeys[i]; ++i) {
        if (hay.find(kDevKeys[i]) != std::string::npos) return VirtualGroup::Development;
    }

    /* 6. System & Administration */
    static const char* kSysKeys[] = {
        "control", "taskmgr", "cmd", "regedit", "cleanmgr", "mmc", "diskmgmt",
        "services", "eventvwr", "perfmon", "dxdiag", "msconfig", "device manager",
        "control panel", "powershell", "administrative", "god mode", "recovery",
        nullptr
    };
    for (int i = 0; kSysKeys[i]; ++i) {
        if (hay.find(kSysKeys[i]) != std::string::npos) return VirtualGroup::System;
    }

    /* 7. Games & Entertainment */
    static const char* kGameKeys[] = {
        "steam", "epicgames", "minecraft", "riot", "battle.net", "origin", "gog",
        "game", "solitaire", "chess", "arcade", "emulator", "geforce", "xbox",
        nullptr
    };
    for (int i = 0; kGameKeys[i]; ++i) {
        if (hay.find(kGameKeys[i]) != std::string::npos) return VirtualGroup::Games;
    }

    /* 8. Utilities & Tools */
    static const char* kUtilKeys[] = {
        "7z", "winrar", "notepad", "calc", "snippingtool", "snip", "character map",
        "magnify", "recorder", "clock", "weather", "zip", "archiver", "backup",
        nullptr
    };
    for (int i = 0; kUtilKeys[i]; ++i) {
        if (hay.find(kUtilKeys[i]) != std::string::npos) return VirtualGroup::Utilities;
    }

    return VirtualGroup::Other;
}

VirtualGroupManager::VirtualGroupManager() {
    active_tab_ = VirtualGroup::All;
    folded_mask_ = 0;
}

bool VirtualGroupManager::is_group_folded(VirtualGroup vg) const {
    uint8_t idx = static_cast<uint8_t>(vg);
    if (idx >= 32) return false;
    return (folded_mask_ & (1U << idx)) != 0;
}

void VirtualGroupManager::set_group_folded(VirtualGroup vg, bool folded) {
    uint8_t idx = static_cast<uint8_t>(vg);
    if (idx >= 32) return;
    if (folded) folded_mask_ |= (1U << idx);
    else folded_mask_ &= ~(1U << idx);
}

void VirtualGroupManager::toggle_group_folded(VirtualGroup vg) {
    uint8_t idx = static_cast<uint8_t>(vg);
    if (idx >= 32) return;
    folded_mask_ ^= (1U << idx);
}

std::vector<VirtualGroupEntry> VirtualGroupManager::organize(const std::vector<VirtualGroupEntry>& items) const {
    std::vector<VirtualGroupEntry> out;
    out.reserve(items.size());

    if (active_tab_ != VirtualGroup::All) {
        for (const auto& it : items) {
            VirtualGroup vg = (it.group != VirtualGroup::Other) ? it.group : classify_program(it.label, it.target);
            if (vg == active_tab_) {
                VirtualGroupEntry copy = it;
                copy.group = vg;
                out.push_back(std::move(copy));
            }
        }
        return out;
    }

    /* VirtualGroup::All: keep items but assign their classified group */
    for (const auto& it : items) {
        VirtualGroupEntry copy = it;
        if (copy.group == VirtualGroup::Other || copy.group == VirtualGroup::All) {
            copy.group = classify_program(copy.label, copy.target);
        }
        out.push_back(std::move(copy));
    }
    return out;
}

bool VirtualGroupManager::save_ini(const std::string& path) const {
    FILE* fp = std::fopen(path.c_str(), "w");
    if (!fp) return false;
    std::fprintf(fp, "[VirtualGroups]\n");
    std::fprintf(fp, "ActiveTab=%s\n", virtual_group_name(active_tab_));
    std::fprintf(fp, "FoldedMask=%u\n", folded_mask_);
    std::fclose(fp);
    return true;
}

bool VirtualGroupManager::load_ini(const std::string& path) {
    FILE* fp = std::fopen(path.c_str(), "r");
    if (!fp) return false;
    char line[256];
    bool in_vg = false;
    while (std::fgets(line, sizeof(line), fp)) {
        char* p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == ';' || *p == '\r' || *p == '\n') continue;
        if (*p == '[') {
            in_vg = (std::strncmp(p, "[VirtualGroups]", 15) == 0);
            continue;
        }
        if (!in_vg) continue;
        char* eq = std::strchr(p, '=');
        if (!eq) continue;
        *eq = '\0';
        std::string k = to_lower_ascii(p);
        std::string v = eq + 1;
        while (!v.empty() && (v.back() == '\r' || v.back() == '\n' || v.back() == ' ')) v.pop_back();

        if (k == "activetab") {
            active_tab_ = virtual_group_from_name(v);
        } else if (k == "foldedmask") {
            folded_mask_ = static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 10));
        }
    }
    std::fclose(fp);
    return true;
}

/* ============================================================================
 * 2. ONE-CLICK LAUNCH (Single-Click Start)
 * ============================================================================ */

std::string SmxOneClickStore::get_primary_target(const std::string& folder_key,
                                                 const std::vector<std::string>& candidate_targets) const {
    auto it = folder_defaults_.find(folder_key);
    if (it != folder_defaults_.end() && !it->second.empty()) {
        return it->second;
    }
    /* Fallback: pick the first viable executable candidate */
    for (const auto& c : candidate_targets) {
        if (!c.empty()) return c;
    }
    return {};
}

void SmxOneClickStore::set_primary_target(const std::string& folder_key, const std::string& target) {
    if (folder_key.empty() || target.empty()) return;
    folder_defaults_[folder_key] = target;
}

bool SmxOneClickStore::has_primary_target(const std::string& folder_key) const {
    auto it = folder_defaults_.find(folder_key);
    return (it != folder_defaults_.end() && !it->second.empty());
}

void SmxOneClickStore::clear_primary_target(const std::string& folder_key) {
    folder_defaults_.erase(folder_key);
}

bool SmxOneClickStore::save_ini(const std::string& path) const {
    FILE* fp = std::fopen(path.c_str(), "w");
    if (!fp) return false;
    std::fprintf(fp, "[FolderDefaults]\n");
    for (const auto& kv : folder_defaults_) {
        std::fprintf(fp, "%s=%s\n", kv.first.c_str(), kv.second.c_str());
    }
    std::fclose(fp);
    return true;
}

bool SmxOneClickStore::load_ini(const std::string& path) {
    FILE* fp = std::fopen(path.c_str(), "r");
    if (!fp) return false;
    char line[1024];
    bool in_section = false;
    while (std::fgets(line, sizeof(line), fp)) {
        char* p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == ';' || *p == '\r' || *p == '\n') continue;
        if (*p == '[') {
            in_section = (std::strncmp(p, "[FolderDefaults]", 16) == 0);
            continue;
        }
        if (!in_section) continue;
        char* eq = std::strchr(p, '=');
        if (!eq) continue;
        *eq = '\0';
        std::string k = p;
        std::string v = eq + 1;
        while (!v.empty() && (v.back() == '\r' || v.back() == '\n' || v.back() == ' ')) v.pop_back();
        if (!k.empty() && !v.empty()) {
            folder_defaults_[k] = v;
        }
    }
    std::fclose(fp);
    return true;
}

/* ============================================================================
 * 3. TIMER-BASED POWER MANAGEMENT
 * ============================================================================ */

void SmxPowerTimer::start_timer(const std::string& verb, uint32_t seconds, const std::string& label) {
    if (seconds == 0) return;
    active_ = true;
    initial_secs_ = seconds;
    remaining_secs_ = seconds;
    verb_ = verb;
    label_ = label;
}

void SmxPowerTimer::cancel_timer() {
    active_ = false;
    initial_secs_ = 0;
    remaining_secs_ = 0;
    verb_.clear();
    label_.clear();
}

std::string SmxPowerTimer::formatted_time() const {
    if (!active_ || remaining_secs_ == 0) return "00:00";
    uint32_t hrs = remaining_secs_ / 3600;
    uint32_t mins = (remaining_secs_ % 3600) / 60;
    uint32_t secs = remaining_secs_ % 60;
    char buf[32];
    if (hrs > 0) {
        std::snprintf(buf, sizeof(buf), "%02u:%02u:%02u", hrs, mins, secs);
    } else {
        std::snprintf(buf, sizeof(buf), "%02u:%02u", mins, secs);
    }
    return std::string(buf);
}

bool SmxPowerTimer::tick_one_second(std::string& out_verb) {
    if (!active_) return false;
    if (remaining_secs_ > 0) {
        remaining_secs_--;
    }
    if (remaining_secs_ == 0) {
        out_verb = verb_;
        active_ = false;
        return true;
    }
    return false;
}

/* ============================================================================
 * 4. 25 QUICK SYSTEM FOLDERS
 * ============================================================================ */

std::vector<QuickSystemPlace> get_25_system_places() {
    return {
        { "Control Panel",        "control.exe",                                     "All Control Panel items",         "control" },
        { "Administrative Tools", "shell:Administrative Tools",                      "System management consoles",      "admin" },
        { "Network Connections",  "ncpa.cpl",                                        "Ethernet, Wi-Fi & adapters",      "network" },
        { "Device Manager",       "devmgmt.msc",                                     "Hardware and driver manager",     "device" },
        { "God Mode (All Tasks)", "shell:::{ED7BA470-8E54-465E-825C-99712043E01C}", "Complete 200+ system controls",   "godmode" },
        { "Printers & Scanners",  "shell:PrintersFolder",                            "Print queues and scanners",       "printer" },
        { "Downloads",            "shell:Downloads",                                 "User downloaded files",           "download" },
        { "Documents",            "shell:Personal",                                  "My Documents folder",             "doc" },
        { "Pictures",             "shell:My Pictures",                               "Photos and camera roll",          "pic" },
        { "Music",                "shell:My Music",                                  "Audio library and playlists",     "music" },
        { "Videos",               "shell:My Video",                                  "Movies and screen captures",      "video" },
        { "Desktop",              "shell:Desktop",                                   "Desktop icons and files",         "desktop" },
        { "This PC",              "shell:MyComputerFolder",                          "Drives, devices and storage",     "thispc" },
        { "Recycle Bin",          "shell:RecycleBinFolder",                          "Deleted files and restore",       "recycle" },
        { "Program Files",        "shell:ProgramFiles",                              "64-bit application root",         "progfiles" },
        { "Program Files (x86)",  "shell:ProgramFilesX86",                           "32-bit application root",         "progfiles32" },
        { "AppData (Roaming)",    "shell:AppData",                                   "Application configuration data",  "appdata" },
        { "Local AppData",        "shell:Local AppData",                             "Per-machine local app caches",    "localdata" },
        { "Temp Folder",          "%TEMP%",                                          "Temporary scratch files",         "temp" },
        { "Startup Folder",       "shell:Startup",                                   "Programs launched on sign-in",    "startup" },
        { "Services",             "services.msc",                                    "Windows background services",     "services" },
        { "Registry Editor",      "regedit.exe",                                     "Windows registry database",       "regedit" },
        { "Event Viewer",         "eventvwr.msc",                                    "System, app and security logs",   "eventvwr" },
        { "Disk Management",      "diskmgmt.msc",                                    "Partitions, NTFS volumes & disks","diskmgmt" },
        { "Windows Fonts",        "shell:Fonts",                                     "Installed TrueType/OpenType fonts","fonts" }
    };
}

} // namespace openshell
