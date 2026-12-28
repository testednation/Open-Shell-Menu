#pragma once
/*
 * UltraShell v6.0 — Portable Config Pack (.uspack / PKZIP Store) & Retro Era Presets
 *
 * Pure-C++20 zero-dependency standard ZIP (method 0 / Store + IEEE CRC-32)
 * writer & reader so any standard unzip tool can also inspect `.uspack` bundles!
 * Exports/imports settings.ini, launch ranks, dashboard widgets, clipboard history,
 * and custom skins into a single portable archive.
 */
#include "openshell/settings.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace openshell {

struct ConfigPackEntry {
    std::string          name; /* Relative archive path using '/' */
    std::vector<uint8_t> data;
};

/* Serialize entries into a valid standard PKZIP (Store / method 0) byte buffer */
std::vector<uint8_t> pack_uspack_bytes(const std::vector<ConfigPackEntry>& entries);

/* Parse a standard PKZIP Store (.uspack) buffer back into entries (verifying CRC-32) */
bool unpack_uspack_bytes(const uint8_t* data, size_t len, std::vector<ConfigPackEntry>& out_entries);

/* File helpers */
bool save_uspack_file(const std::string& archive_path, const std::vector<ConfigPackEntry>& entries);
bool load_uspack_file(const std::string& archive_path, std::vector<ConfigPackEntry>& out_entries);

/* Export/import UltraShell config files from a config directory into a single .uspack bundle */
bool export_ultrashell_config_pack(const std::string& settings_ini_path, const std::string& out_pack_path, size_t* out_file_count = nullptr);
bool import_ultrashell_config_pack(const std::string& pack_path, const std::string& settings_ini_path, size_t* out_file_count = nullptr);

/* --- 1-Click Retro Era & Workspace Full-Shell Presets --- */

enum class WorkspacePreset : uint8_t {
    WorkMode     = 0,
    GamingMode   = 1,
    Win95Classic = 2,
    WinXPLuna    = 3,
    Win7Aero     = 4,
    Win8Metro    = 5,
    Win11Fluent  = 6,
    CyberpunkHUD = 7
};

const char* workspace_preset_name(WorkspacePreset p);
bool workspace_preset_from_str(const std::string& s, WorkspacePreset& out);

/* Apply cohesive Start Menu + Skin + Taskbar + Wallpaper + Widget profile to settings */
void apply_workspace_preset(OpenShellSettings& settings, WorkspacePreset preset);

} // namespace openshell
