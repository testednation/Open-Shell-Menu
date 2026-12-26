/*
 * UltraShell v6.0 — Zero-Dependency PKZIP (.uspack) Config Pack & Retro Era Presets
 *
 * Implements standard PKZIP Store (compression method 0) with IEEE CRC-32:
 *   - Local File Headers (0x04034b50)
 *   - Central Directory Headers (0x02014b50)
 *   - End of Central Directory (0x06054b50)
 * Validated by both our unit tests and standard `unzip` / Windows Explorer!
 */
#include "openshell/config_pack.hpp"
#include "openshell/rescue_suite.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace openshell {

namespace {

void wr_u16(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>(v & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xFFU));
}

void wr_u32(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>(v & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 16) & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 24) & 0xFFU));
}

uint16_t rd_u16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t rd_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

bool read_file_bytes(const std::string& path, std::vector<uint8_t>& out) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;
    std::fseek(fp, 0, SEEK_END);
    long sz = std::ftell(fp);
    if (sz < 0 || sz > 64 * 1024 * 1024L) { std::fclose(fp); return false; }
    std::fseek(fp, 0, SEEK_SET);
    out.resize(static_cast<size_t>(sz));
    if (sz > 0) {
        if (std::fread(out.data(), 1, static_cast<size_t>(sz), fp) != static_cast<size_t>(sz)) {
            std::fclose(fp);
            return false;
        }
    }
    std::fclose(fp);
    return true;
}

bool write_file_bytes(const std::string& path, const uint8_t* data, size_t len) {
    FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;
    if (len > 0 && std::fwrite(data, 1, len, fp) != len) { std::fclose(fp); return false; }
    std::fclose(fp);
    return true;
}

std::string lower_ascii(const std::string& s) {
    std::string o = s;
    for (char& c : o) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    return o;
}

} // namespace

std::vector<uint8_t> pack_uspack_bytes(const std::vector<ConfigPackEntry>& entries) {
    std::vector<uint8_t> out;
    struct CdRec {
        uint32_t offset;
        uint32_t crc;
        uint32_t size;
        std::string name;
    };
    std::vector<CdRec> cds;
    cds.reserve(entries.size());

    for (const auto& e : entries) {
        uint32_t off = static_cast<uint32_t>(out.size());
        uint32_t crc = crc32_compute(e.data.data(), e.data.size());
        uint32_t sz  = static_cast<uint32_t>(e.data.size());
        uint16_t nl  = static_cast<uint16_t>(e.name.size());

        /* Local File Header */
        wr_u32(out, 0x04034B50U);
        wr_u16(out, 20); /* version needed */
        wr_u16(out, 0);  /* flags */
        wr_u16(out, 0);  /* method 0 = Store */
        wr_u16(out, 0);  /* mod time */
        wr_u16(out, 0);  /* mod date */
        wr_u32(out, crc);
        wr_u32(out, sz);
        wr_u32(out, sz);
        wr_u16(out, nl);
        wr_u16(out, 0);  /* extra len */
        out.insert(out.end(), e.name.begin(), e.name.end());
        out.insert(out.end(), e.data.begin(), e.data.end());

        cds.push_back({off, crc, sz, e.name});
    }

    uint32_t cd_offset = static_cast<uint32_t>(out.size());
    for (const auto& c : cds) {
        uint16_t nl = static_cast<uint16_t>(c.name.size());
        wr_u32(out, 0x02014B50U);
        wr_u16(out, 20); /* version made by */
        wr_u16(out, 20); /* version needed */
        wr_u16(out, 0);  /* flags */
        wr_u16(out, 0);  /* method Store */
        wr_u16(out, 0);  /* time */
        wr_u16(out, 0);  /* date */
        wr_u32(out, c.crc);
        wr_u32(out, c.size);
        wr_u32(out, c.size);
        wr_u16(out, nl);
        wr_u16(out, 0);  /* extra len */
        wr_u16(out, 0);  /* comment len */
        wr_u16(out, 0);  /* disk number */
        wr_u16(out, 0);  /* internal attrs */
        wr_u32(out, 0);  /* external attrs */
        wr_u32(out, c.offset);
        out.insert(out.end(), c.name.begin(), c.name.end());
    }
    uint32_t cd_size = static_cast<uint32_t>(out.size()) - cd_offset;

    /* End of Central Directory Record */
    wr_u32(out, 0x06054B50U);
    wr_u16(out, 0);
    wr_u16(out, 0);
    wr_u16(out, static_cast<uint16_t>(cds.size()));
    wr_u16(out, static_cast<uint16_t>(cds.size()));
    wr_u32(out, cd_size);
    wr_u32(out, cd_offset);
    wr_u16(out, 0);
    return out;
}

bool unpack_uspack_bytes(const uint8_t* data, size_t len, std::vector<ConfigPackEntry>& out_entries) {
    out_entries.clear();
    if (!data || len < 22) return false;

    /* Locate End of Central Directory signature (0x06054B50) */
    size_t eocd = std::string::npos;
    size_t min_pos = (len > 65557) ? (len - 65557) : 0;
    for (size_t i = len - 22; ; --i) {
        if (rd_u32(data + i) == 0x06054B50U) { eocd = i; break; }
        if (i == min_pos) break;
    }
    if (eocd == std::string::npos) return false;

    uint16_t count  = rd_u16(data + eocd + 10);
    uint32_t cd_off = rd_u32(data + eocd + 16);
    if (cd_off > eocd) return false;

    size_t pos = cd_off;
    for (uint16_t i = 0; i < count; ++i) {
        if (pos + 46 > eocd) return false;
        if (rd_u32(data + pos) != 0x02014B50U) return false;
        uint16_t method = rd_u16(data + pos + 10);
        uint32_t crc    = rd_u32(data + pos + 16);
        uint32_t sz     = rd_u32(data + pos + 20);
        uint16_t nl     = rd_u16(data + pos + 28);
        uint16_t xl     = rd_u16(data + pos + 30);
        uint16_t cl     = rd_u16(data + pos + 32);
        uint32_t loff   = rd_u32(data + pos + 42);
        if (method != 0) return false; /* Only uncompressed Store entries supported */
        if (pos + 46 + nl + xl + cl > eocd) return false;

        std::string name(reinterpret_cast<const char*>(data + pos + 46), nl);
        pos += 46 + nl + xl + cl;

        /* Validate local header & extract payload */
        if (loff + 30 > len || rd_u32(data + loff) != 0x04034B50U) return false;
        uint16_t lnl = rd_u16(data + loff + 26);
        uint16_t lxl = rd_u16(data + loff + 28);
        size_t payload_off = static_cast<size_t>(loff) + 30 + lnl + lxl;
        if (payload_off + sz > len) return false;

        if (crc32_compute(data + payload_off, sz) != crc) return false;

        ConfigPackEntry ent;
        ent.name = std::move(name);
        ent.data.assign(data + payload_off, data + payload_off + sz);
        out_entries.push_back(std::move(ent));
    }
    return true;
}

bool save_uspack_file(const std::string& archive_path, const std::vector<ConfigPackEntry>& entries) {
    auto blob = pack_uspack_bytes(entries);
    return write_file_bytes(archive_path, blob.data(), blob.size());
}

bool load_uspack_file(const std::string& archive_path, std::vector<ConfigPackEntry>& out_entries) {
    std::vector<uint8_t> blob;
    if (!read_file_bytes(archive_path, blob)) return false;
    return unpack_uspack_bytes(blob.data(), blob.size(), out_entries);
}

bool export_ultrashell_config_pack(const std::string& settings_ini_path, const std::string& out_pack_path, size_t* out_file_count) {
    if (out_file_count) *out_file_count = 0;
    const std::pair<std::string, std::string> candidates[] = {
        {settings_ini_path, "settings.ini"},
        {settings_ini_path + ".ranks", "settings.ini.ranks"},
        {settings_ini_path + ".dashboard", "settings.ini.dashboard"},
        {settings_ini_path + ".clipboard", "settings.ini.clipboard"},
        {settings_ini_path + ".rss", "settings.ini.rss"},
    };
    std::vector<ConfigPackEntry> entries;
    for (const auto& c : candidates) {
        std::vector<uint8_t> bytes;
        if (read_file_bytes(c.first, bytes)) {
            entries.push_back({c.second, std::move(bytes)});
        }
    }
    if (entries.empty()) return false;
    if (!save_uspack_file(out_pack_path, entries)) return false;
    if (out_file_count) *out_file_count = entries.size();
    return true;
}

bool import_ultrashell_config_pack(const std::string& pack_path, const std::string& settings_ini_path, size_t* out_file_count) {
    if (out_file_count) *out_file_count = 0;
    std::vector<ConfigPackEntry> entries;
    if (!load_uspack_file(pack_path, entries)) return false;

    size_t restored = 0;
    for (const auto& e : entries) {
        std::string dst;
        if (e.name == "settings.ini")                dst = settings_ini_path;
        else if (e.name == "settings.ini.ranks")     dst = settings_ini_path + ".ranks";
        else if (e.name == "settings.ini.dashboard") dst = settings_ini_path + ".dashboard";
        else if (e.name == "settings.ini.clipboard") dst = settings_ini_path + ".clipboard";
        else if (e.name == "settings.ini.rss")       dst = settings_ini_path + ".rss";
        else continue; /* Guard against path traversal */
        if (write_file_bytes(dst, e.data.data(), e.data.size())) ++restored;
    }
    if (out_file_count) *out_file_count = restored;
    return restored > 0;
}

/* --- 1-Click Retro Era & Workspace Full-Shell Presets --- */

const char* workspace_preset_name(WorkspacePreset p) {
    switch (p) {
        case WorkspacePreset::WorkMode:     return "WorkMode";
        case WorkspacePreset::GamingMode:   return "GamingMode";
        case WorkspacePreset::Win95Classic: return "Win95Classic";
        case WorkspacePreset::WinXPLuna:    return "WinXPLuna";
        case WorkspacePreset::Win7Aero:     return "Win7Aero";
        case WorkspacePreset::Win8Metro:    return "Win8Metro";
        case WorkspacePreset::Win11Fluent:  return "Win11Fluent";
        case WorkspacePreset::CyberpunkHUD: return "CyberpunkHUD";
    }
    return "WorkMode";
}

bool workspace_preset_from_str(const std::string& s, WorkspacePreset& out) {
    std::string l = lower_ascii(s);
    if (l == "work" || l == "workmode")                 { out = WorkspacePreset::WorkMode; return true; }
    if (l == "gaming" || l == "gamingmode" || l == "game") { out = WorkspacePreset::GamingMode; return true; }
    if (l == "win95" || l == "95" || l == "win95classic" || l == "classic") { out = WorkspacePreset::Win95Classic; return true; }
    if (l == "xp" || l == "winxp" || l == "winxpluna")  { out = WorkspacePreset::WinXPLuna; return true; }
    if (l == "win7" || l == "7" || l == "win7aero")     { out = WorkspacePreset::Win7Aero; return true; }
    if (l == "win8" || l == "8" || l == "metro" || l == "win8metro") { out = WorkspacePreset::Win8Metro; return true; }
    if (l == "win11" || l == "11" || l == "win11fluent"){ out = WorkspacePreset::Win11Fluent; return true; }
    if (l == "cyberpunk" || l == "cyberpunkhud" || l == "hud") { out = WorkspacePreset::CyberpunkHUD; return true; }
    return false;
}

void apply_workspace_preset(OpenShellSettings& s, WorkspacePreset preset) {
    s.active_workspace_profile = workspace_preset_name(preset);
    switch (preset) {
        case WorkspacePreset::WorkMode:
            s.menu_style = MenuStyle::Win11;
            s.skin_name = "Win11Dark";
            s.bg_mode = BackgroundMode::SkinDefault;
            s.desktop_wall_mode = BackgroundMode::Gradient;
            s.desktop_wall_c1 = 0x0F1C2EU;
            s.desktop_wall_c2 = 0x070D17U;
            s.procedural_wallpaper = ProceduralWallpaper::None;
            s.taskbar_edge = TaskbarEdge::Bottom;
            s.taskbar_island_mode = false;
            s.taskbar_autohide = false;
            s.dashboard_widgets_enabled = true;
            s.settings_dark_mode = true;
            break;
        case WorkspacePreset::GamingMode:
            s.menu_style = MenuStyle::Win11;
            s.skin_name = "Midnight7";
            s.desktop_wall_c1 = 0x090B10U;
            s.desktop_wall_c2 = 0x040508U;
            s.procedural_wallpaper = ProceduralWallpaper::Starfield;
            s.taskbar_fullscreen_hide = true;
            s.taskbar_autohide = true;
            s.dashboard_widgets_enabled = false;
            s.powertoys_awake = true;
            s.settings_dark_mode = true;
            break;
        case WorkspacePreset::Win95Classic:
            s.menu_style = MenuStyle::Classic1;
            s.skin_name = "ClassicSkin";
            s.bg_mode = BackgroundMode::SolidColor;
            s.bg_color1_rgb = 0xC0C0C0U;
            s.desktop_wall_mode = BackgroundMode::SolidColor;
            s.desktop_wall_c1 = 0x008080U; /* Authentic Win95 Teal */
            s.desktop_wall_c2 = 0x008080U;
            s.procedural_wallpaper = ProceduralWallpaper::None;
            s.taskbar_edge = TaskbarEdge::Bottom;
            s.taskbar_island_mode = false;
            s.settings_dark_mode = false;
            break;
        case WorkspacePreset::WinXPLuna:
            s.menu_style = MenuStyle::WinXP;
            s.skin_name = "WinXP";
            s.bg_mode = BackgroundMode::SkinDefault;
            s.desktop_wall_mode = BackgroundMode::Gradient;
            s.desktop_wall_c1 = 0x3A86E8U; /* Bliss Sky Blue */
            s.desktop_wall_c2 = 0x4EA33CU; /* Bliss Rolling Green */
            s.procedural_wallpaper = ProceduralWallpaper::None;
            s.taskbar_edge = TaskbarEdge::Bottom;
            s.taskbar_island_mode = false;
            s.settings_dark_mode = false;
            break;
        case WorkspacePreset::Win7Aero:
            s.menu_style = MenuStyle::Win7;
            s.skin_name = "Win7Aero7";
            s.bg_mode = BackgroundMode::SkinDefault;
            s.desktop_wall_mode = BackgroundMode::Gradient;
            s.desktop_wall_c1 = 0x0A3D7AU;
            s.desktop_wall_c2 = 0x041B3CU;
            s.procedural_wallpaper = ProceduralWallpaper::AuroraWaves;
            s.taskbar_edge = TaskbarEdge::Bottom;
            s.taskbar_island_mode = false;
            s.settings_dark_mode = true;
            break;
        case WorkspacePreset::Win8Metro:
            s.menu_style = MenuStyle::Win8Metro;
            s.skin_name = "Win8Metro";
            s.bg_mode = BackgroundMode::Gradient;
            s.bg_color1_rgb = 0x004D60U;
            s.bg_color2_rgb = 0x002430U;
            s.desktop_wall_c1 = 0x005266U;
            s.desktop_wall_c2 = 0x002430U;
            s.procedural_wallpaper = ProceduralWallpaper::None;
            s.taskbar_edge = TaskbarEdge::Bottom;
            s.settings_dark_mode = true;
            break;
        case WorkspacePreset::Win11Fluent:
            s.menu_style = MenuStyle::Win11;
            s.skin_name = "Win11Dark";
            s.win11_center_menu = true;
            s.desktop_wall_c1 = 0x102A54U;
            s.desktop_wall_c2 = 0x081428U;
            s.procedural_wallpaper = ProceduralWallpaper::AuroraWaves;
            s.taskbar_edge = TaskbarEdge::Bottom;
            s.taskbar_island_mode = true;
            s.settings_dark_mode = true;
            break;
        case WorkspacePreset::CyberpunkHUD:
            s.menu_style = MenuStyle::Win11;
            s.skin_name = "Midnight7";
            s.bg_mode = BackgroundMode::Gradient;
            s.bg_color1_rgb = 0x140826U;
            s.bg_color2_rgb = 0x071824U;
            s.desktop_wall_c1 = 0x090418U;
            s.desktop_wall_c2 = 0x02121AU;
            s.procedural_wallpaper = ProceduralWallpaper::MatrixRain;
            s.taskbar_edge = TaskbarEdge::Top;
            s.taskbar_island_mode = true;
            s.dashboard_widgets_enabled = true;
            s.settings_dark_mode = true;
            break;
    }
}

} // namespace openshell
