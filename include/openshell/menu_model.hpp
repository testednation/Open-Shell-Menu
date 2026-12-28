/*
 * Open-Shell Zero-Dependency Reimplementation
 * Start Menu Data Model, Programs Tree & System Catalog
 */
#pragma once

#include "openshell/settings.hpp"
#include "openshell/search_query.hpp"

#include <string>
#include <vector>

namespace openshell {

enum class MenuItemKind : uint8_t {
    Program     = 0,
    Folder      = 1,
    SystemPlace = 2,
    Command     = 3,
    Separator   = 4,
    AllPrograms = 5,
    BackButton  = 6,
    ShutdownBtn = 7
};

struct MenuEntry {
    MenuItemKind kind = MenuItemKind::Program;
    std::string  label;
    std::string  target_path;   /* Executable, .lnk, folder path, or command verb */
    std::string  arguments;
    std::string  icon_path;
    bool         expanded = false;
    std::vector<MenuEntry> children;
};

struct BuiltinTool {
    const char* name;
    const char* target;
    const char* keywords;
    SearchCategory category;
};

/* Build the right-column Windows 7 / Classic system places list */
std::vector<MenuEntry> build_default_system_places(const OpenShellSettings& settings);

/* Build the default Shutdown split-menu actions */
std::vector<MenuEntry> build_power_actions();

/* Search built-in Windows Admin/Control Panel tools (cmd, regedit, devmgmt.msc, etc.) */
std::vector<SearchHit> search_builtin_tools(const std::string& raw_query);

/* Recursively scan a directory into a sorted MenuEntry folder tree (cross-platform) */
void scan_programs_directory(const std::string& dir_path, MenuEntry& target_folder, int max_depth = 6);

/* Merge two Start Menu trees (e.g. Common + User Start Menu\Programs) alphabetically */
void merge_menu_trees(MenuEntry& dst, const MenuEntry& src);

/* Extract menu accelerator mnemonic preceded by '&' (case-insensitive ASCII lowercase, or '\0') */
char extract_menu_accelerator(const std::string& label);

/* Find index of first item in entries matching accelerator mnemonic (or -1 if none) */
int find_entry_by_accelerator(const std::vector<MenuEntry>& entries, char accel);

#ifdef _WIN32
/* Enumerates merged Common + User Windows Start Menu\Programs */
MenuEntry load_win32_start_menu_programs();
#endif

} // namespace openshell
