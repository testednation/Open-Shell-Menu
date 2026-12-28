/*
 * Open-Shell Zero-Dependency Reimplementation
 * Start Menu Data Model, Merged Programs Tree & Built-in Windows Tools
 */
#include "openshell/menu_model.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <shlobj.h>
#else
#  include <dirent.h>
#  include <sys/stat.h>
#endif

namespace openshell {

namespace {

std::string lower_ascii(const std::string& s) {
    std::string r(s.size(), '\0');
    utf8_ascii_tolower(s.data(), s.size(), r.data());
    return r;
}

std::string strip_shortcut_ext(const std::string& name) {
    std::string low = lower_ascii(name);
    if (low.size() > 4 && low.compare(low.size() - 4, 4, ".lnk") == 0) {
        return name.substr(0, name.size() - 4);
    }
    if (low.size() > 4 && low.compare(low.size() - 4, 4, ".url") == 0) {
        return name.substr(0, name.size() - 4);
    }
    if (low.size() > 10 && low.compare(low.size() - 10, 10, ".appref-ms") == 0) {
        return name.substr(0, name.size() - 10);
    }
    return name;
}

void sort_children(std::vector<MenuEntry>& items) {
    std::sort(items.begin(), items.end(), [](const MenuEntry& a, const MenuEntry& b) {
        bool ad = (a.kind == MenuItemKind::Folder);
        bool bd = (b.kind == MenuItemKind::Folder);
        if (ad != bd) return ad > bd; /* Folders first, matching Classic/Win7 Start Menu */
        return lower_ascii(a.label) < lower_ascii(b.label);
    });
}

static const BuiltinTool kBuiltinTools[] = {
    {"Command Prompt",        "cmd.exe",         "cmd terminal console shell",            SearchCategory::Program},
    {"Windows PowerShell",    "powershell.exe",  "powershell ps terminal shell",          SearchCategory::Program},
    {"Task Manager",          "taskmgr.exe",     "taskmgr processes cpu memory kill",     SearchCategory::Program},
    {"Registry Editor",       "regedit.exe",     "regedit registry hkcu hklm",            SearchCategory::Program},
    {"Control Panel",         "control.exe",     "control panel settings classic",        SearchCategory::ControlPanel},
    {"Device Manager",        "devmgmt.msc",     "devmgmt hardware drivers usb pci",      SearchCategory::ControlPanel},
    {"Disk Management",       "diskmgmt.msc",    "diskmgmt partition volume ntfs drive",  SearchCategory::ControlPanel},
    {"Services",              "services.msc",    "services daemon background svc",        SearchCategory::ControlPanel},
    {"Event Viewer",          "eventvwr.msc",    "eventvwr logs errors crash",            SearchCategory::ControlPanel},
    {"Network Connections",   "ncpa.cpl",        "ncpa wifi ethernet adapter ip dns",     SearchCategory::ControlPanel},
    {"Programs and Features", "appwiz.cpl",      "appwiz uninstall apps programs",        SearchCategory::ControlPanel},
    {"System Properties",     "sysdm.cpl",       "sysdm environment variables computer",  SearchCategory::ControlPanel},
    {"Sound Settings",        "mmsys.cpl",       "mmsys audio speakers microphone",       SearchCategory::ControlPanel},
    {"Firewall",              "firewall.cpl",    "firewall security ports defender",      SearchCategory::ControlPanel},
    {"System Configuration",  "msconfig.exe",    "msconfig boot startup services",        SearchCategory::ControlPanel},
    {"Resource Monitor",      "resmon.exe",      "resmon disk network cpu perf",          SearchCategory::Program},
    {"Notepad",               "notepad.exe",     "notepad text editor",                   SearchCategory::Program},
    {"Calculator",            "calc.exe",        "calc math calculator",                  SearchCategory::Program},
    {"File Explorer",         "explorer.exe",    "explorer files folders computer",       SearchCategory::Program},
    {"Remote Desktop",        "mstsc.exe",       "mstsc rdp remote desktop",              SearchCategory::Program},
    {"God Mode (All Tasks)",  "shell:::{ED7BA470-8E54-465E-825C-99712043E01C}", "god mode all tasks control panel master settings", SearchCategory::ControlPanel},
    {"UltraShell Settings",   "openshell:settings", "ultrashell openshell classic start menu settings mft", SearchCategory::ControlPanel},
};

} // namespace

std::vector<MenuEntry> build_default_system_places(const OpenShellSettings& settings) {
    std::vector<MenuEntry> items;
    auto add = [&](const char* label, const char* target, MenuItemKind kind = MenuItemKind::SystemPlace) {
        MenuEntry e;
        e.kind = kind;
        e.label = label;
        e.target_path = target;
        items.push_back(std::move(e));
    };

    add("User Files",       "shell:Profile");
    add("Documents",        "shell:Personal");
    add("Pictures",         "shell:My Pictures");
    add("Music",            "shell:My Music");
    add("Downloads",        "shell:Downloads");
    add("", "", MenuItemKind::Separator);
    add("This PC",          "shell:MyComputerFolder");
    add("Network",          "shell:NetworkPlacesFolder");
    add("", "", MenuItemKind::Separator);
    add("Control Panel",    "control.exe", MenuItemKind::Command);
    add("Devices & Printers","shell:PrintersFolder");
    add("Default Programs", "control.exe /name Microsoft.DefaultPrograms", MenuItemKind::Command);
    if (settings.show_god_mode) {
        add("God Mode",     "shell:::{ED7BA470-8E54-465E-825C-99712043E01C}", MenuItemKind::Command);
    }
    if (settings.show_run_item) {
        add("Run...",       "openshell:run", MenuItemKind::Command);
    }
    if (settings.start_menu_x_25_places) {
        add("", "", MenuItemKind::Separator);
        add("Administrative Tools", "shell:Administrative Tools");
        add("Device Manager",       "devmgmt.msc", MenuItemKind::Command);
        add("Disk Management",      "diskmgmt.msc", MenuItemKind::Command);
        add("Services",             "services.msc", MenuItemKind::Command);
        add("Event Viewer",         "eventvwr.msc", MenuItemKind::Command);
        add("Registry Editor",      "regedit.exe", MenuItemKind::Command);
    }
    add("", "", MenuItemKind::Separator);
    add("UltraShell Settings", "openshell:settings", MenuItemKind::Command);
    return items;
}

std::vector<MenuEntry> build_power_actions() {
    std::vector<MenuEntry> items;
    auto add = [&](const char* label, const char* verb) {
        MenuEntry e;
        e.kind = MenuItemKind::Command;
        e.label = label;
        e.target_path = verb;
        items.push_back(std::move(e));
    };
    add("Shut down",                      "power:shutdown");
    add("Hybrid Shutdown (Fast Startup)", "power:hybrid_shutdown");
    add("Full Shutdown (Cold Boot)",      "power:full_shutdown");
    add("Restart",                        "power:restart");
    add("Restart and reopen apps",        "power:restartapps");
    add("Sleep",                          "power:sleep");
    add("Hibernate",                "power:hibernate");
    add("Lock",                     "power:lock");
    add("Sign out",                 "power:signout");
    add("Switch user",              "power:switchuser");
    add("Timer: Shutdown in 30m",   "power:timer_shutdown_30m");
    add("Timer: Shutdown in 1h",    "power:timer_shutdown_1h");
    add("Timer: Sleep in 30m",      "power:timer_sleep_30m");
    add("Cancel Power Timer",       "power:timer_cancel");
    add("Advanced Startup (WinRE)", "power:adv_winre");
    add("UEFI / BIOS Firmware",     "power:adv_uefi");
    add("Safe Mode (Minimal)",      "power:adv_safemode");
    add("XP Power & Emergency...",  "power:dialog");
    return items;
}

std::vector<SearchHit> search_builtin_tools(const std::string& raw_query) {
    std::vector<SearchHit> hits;
    std::string q = lower_ascii(raw_query);
    if (q.empty()) return hits;
    /* Don't match built-in tools when user explicitly typed file-only/size/ext/path filters */
    if (q.find("ext:") != std::string::npos ||
        q.find("size:") != std::string::npos ||
        q.find("file:") != std::string::npos ||
        q.find("folder:") != std::string::npos ||
        q.find('\\') != std::string::npos) {
        return hits;
    }

    for (const auto& t : kBuiltinTools) {
        std::string nlow = lower_ascii(t.name);
        std::string tlow = lower_ascii(t.target);
        std::string klow = lower_ascii(t.keywords);
        std::string stem = tlow;
        size_t dot = stem.rfind('.');
        if (dot != std::string::npos) stem = stem.substr(0, dot);

        int32_t score = 0;
        if (nlow == q || tlow == q || stem == q) score = 450; /* Exact stem or full name match (coddec#14) */
        else if (nlow.rfind(q, 0) == 0 || tlow.rfind(q, 0) == 0 || stem.rfind(q, 0) == 0) score = 320;
        else if (nlow.find(q) != std::string::npos) score = 260;
        else if (klow.find(q) != std::string::npos) score = 210;

        if (score > 0) {
            SearchHit h;
            h.category = t.category;
            h.score = score;
            h.name = t.name;
            h.full_path = t.target;
            h.is_directory = false;
            hits.push_back(std::move(h));
        }
    }
    return hits;
}

void scan_programs_directory(const std::string& dir_path, MenuEntry& target_folder, int max_depth) {
    if (max_depth <= 0 || dir_path.empty()) return;

#ifdef _WIN32
    std::string pat = dir_path;
    if (pat.back() != '\\' && pat.back() != '/') pat.push_back('\\');
    pat.push_back('*');

    int wlen = MultiByteToWideChar(CP_UTF8, 0, pat.c_str(), -1, nullptr, 0);
    if (wlen <= 0) return;
    std::wstring wpat(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, pat.c_str(), -1, &wpat[0], wlen);

    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(wpat.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;

    do {
        if (fd.cFileName[0] == L'.') continue;
        if (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) continue;

        char name_utf8[512];
        int ulen = WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name_utf8, sizeof(name_utf8), nullptr, nullptr);
        if (ulen <= 1) continue;
        std::string fname(name_utf8);
        if (lower_ascii(fname) == "desktop.ini") continue;

        std::string full = dir_path;
        if (full.back() != '\\' && full.back() != '/') full.push_back('\\');
        full.append(fname);

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            MenuEntry sub;
            sub.kind = MenuItemKind::Folder;
            sub.label = fname;
            sub.target_path = full;
            scan_programs_directory(full, sub, max_depth - 1);
            if (!sub.children.empty()) {
                target_folder.children.push_back(std::move(sub));
            }
        } else {
            MenuEntry item;
            item.kind = MenuItemKind::Program;
            item.label = strip_shortcut_ext(fname);
            item.target_path = full;
            target_folder.children.push_back(std::move(item));
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    DIR* d = opendir(dir_path.c_str());
    if (!d) return;
    struct dirent* de = nullptr;
    while ((de = readdir(d)) != nullptr) {
        if (de->d_name[0] == '.') continue;
        std::string fname(de->d_name);
        if (lower_ascii(fname) == "desktop.ini") continue;
        std::string full = dir_path;
        if (full.back() != '/') full.push_back('/');
        full.append(fname);
        struct stat st{};
        if (stat(full.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            MenuEntry sub;
            sub.kind = MenuItemKind::Folder;
            sub.label = fname;
            sub.target_path = full;
            scan_programs_directory(full, sub, max_depth - 1);
            if (!sub.children.empty()) {
                target_folder.children.push_back(std::move(sub));
            }
        } else {
            MenuEntry item;
            item.kind = MenuItemKind::Program;
            item.label = strip_shortcut_ext(fname);
            item.target_path = full;
            target_folder.children.push_back(std::move(item));
        }
    }
    closedir(d);
#endif
    sort_children(target_folder.children);
}

void merge_menu_trees(MenuEntry& dst, const MenuEntry& src) {
    for (const auto& item : src.children) {
        std::string key = lower_ascii(item.label);
        bool merged = false;
        for (auto& existing : dst.children) {
            if (existing.kind == item.kind && lower_ascii(existing.label) == key) {
                if (item.kind == MenuItemKind::Folder) {
                    merge_menu_trees(existing, item);
                }
                merged = true;
                break;
            }
        }
        if (!merged) {
            dst.children.push_back(item);
        }
    }
    sort_children(dst.children);
}

char extract_menu_accelerator(const std::string& label) {
    for (size_t i = 0; i + 1 < label.size(); ++i) {
        if (label[i] == '&') {
            if (label[i + 1] == '&') {
                ++i; /* Escaped '&&' -> literal '&' */
                continue;
            }
            char c = label[i + 1];
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
                return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
            }
        }
    }
    return '\0';
}

int find_entry_by_accelerator(const std::vector<MenuEntry>& entries, char accel) {
    if (!accel) return -1;
    char target = (accel >= 'A' && accel <= 'Z') ? static_cast<char>(accel + ('a' - 'A')) : accel;
    /* Pass 1: Explicit '&<accel>' mnemonic */
    for (size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].kind == MenuItemKind::Separator) continue;
        if (extract_menu_accelerator(entries[i].label) == target) {
            return static_cast<int>(i);
        }
    }
    /* Pass 2: Fallback to first alphanumeric character of label */
    for (size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].kind == MenuItemKind::Separator || entries[i].label.empty()) continue;
        for (char c : entries[i].label) {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
                char first = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
                if (first == target) return static_cast<int>(i);
                break;
            }
        }
    }
    return -1;
}

#ifdef _WIN32
MenuEntry load_win32_start_menu_programs() {
    MenuEntry root;
    root.kind = MenuItemKind::Folder;
    root.label = "All Programs";

    auto load_csidl = [&](int csidl) {
        wchar_t wpath[MAX_PATH] = {};
        if (SUCCEEDED(SHGetFolderPathW(nullptr, csidl, nullptr, 0, wpath))) {
            char utf8[MAX_PATH * 3] = {};
            WideCharToMultiByte(CP_UTF8, 0, wpath, -1, utf8, sizeof(utf8), nullptr, nullptr);
            MenuEntry tmp;
            tmp.kind = MenuItemKind::Folder;
            scan_programs_directory(utf8, tmp, 6);
            merge_menu_trees(root, tmp);
        }
    };

    load_csidl(CSIDL_COMMON_PROGRAMS);
    load_csidl(CSIDL_PROGRAMS);
    return root;
}
#endif

} // namespace openshell
