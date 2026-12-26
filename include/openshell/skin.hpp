/*
 * Open-Shell Zero-Dependency Reimplementation
 * Open-Shell SkinDescription.txt Parser & Built-in Theme Palette Engine
 *
 * Parses authentic Open-Shell SkinDescription.txt files (e.g. Src/Skins/Win7Aero7,
 * ClassicSkin, Midnight7, Metro7, WinXP) with zero third-party dependencies.
 */
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace openshell {

enum class SkinOpacity : uint8_t {
    Solid     = 0,
    Region    = 1,
    Alpha     = 2,
    Glass     = 3,
    FullGlass = 4
};

struct SkinPadding {
    int32_t left = 8;
    int32_t top = 8;
    int32_t right = 8;
    int32_t bottom = 8;
};

struct SkinFontSpec {
    std::string family = "Segoe UI";
    int32_t     size_pt = 9;
    bool        bold = false;
    bool        italic = false;
};

struct SkinDefinition {
    std::string name = "Win7Aero7";
    std::string about;
    int32_t     version = 2;

    SkinOpacity main_opacity = SkinOpacity::Glass;
    SkinOpacity main2_opacity = SkinOpacity::FullGlass;
    bool        main_large_icons = false;

    /* Colors stored as 0x00RRGGBB */
    uint32_t main_bg = 0xFFFFFFU;
    uint32_t main2_bg = 0x1D2834U;
    uint32_t frame_border = 0x2F445AU;
    uint32_t main_text = 0x111111U;
    uint32_t main_text_selected = 0x000000U;
    uint32_t main2_text = 0xF2F6FAU;
    uint32_t main2_text_selected = 0xFFFFFFU;
    uint32_t selection_bg = 0xD6E9FBU;
    uint32_t selection_border = 0x7DA2CEU;
    uint32_t search_bg = 0xFFFFFFU;
    uint32_t search_text = 0x111111U;
    uint32_t separator_color = 0xD8DDE3U;
    uint32_t shutdown_bg = 0x2B3B4CU;
    uint32_t shutdown_text = 0xFFFFFFU;

    SkinFontSpec main_font;
    SkinFontSpec main2_font;
    SkinPadding  main_padding{10, 10, 10, 10};
    SkinPadding  main2_padding{8, 10, 8, 10};

    std::vector<int32_t> main_slices_x;
    std::vector<int32_t> main_slices_y;

    /* All raw key=value pairs preserved for skin-specific extensions & options */
    std::unordered_map<std::string, std::string> raw_keys;
    std::vector<std::string> option_names;
};

/* Load built-in zero-asset skin preset by name */
SkinDefinition skin_builtin_preset(const std::string& name);

/* Parse an authentic Open-Shell SkinDescription.txt file */
bool skin_load_from_file(const std::string& description_txt_path, SkinDefinition& out);

/* Parse Open-Shell #RRGGBB or #BBGGRR color tokens */
bool skin_parse_color(const std::string& token, uint32_t& out_rgb);

/* Parse comma-separated integers (slices, padding) */
std::vector<int32_t> skin_parse_int_list(const std::string& val);

/* Parse Open-Shell font specification ("Segoe UI, normal, -9" or "Tahoma, bold, 10") */
SkinFontSpec skin_parse_font(const std::string& val);

} // namespace openshell
