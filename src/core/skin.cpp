/*
 * Open-Shell Zero-Dependency Reimplementation
 * Open-Shell SkinDescription.txt Parser & Built-in Theme Engine
 */
#include "openshell/skin.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace openshell {

namespace {

std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string lower_copy(const std::string& s) {
    std::string r = s;
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

SkinOpacity parse_opacity(const std::string& v) {
    std::string l = lower_copy(v);
    if (l == "fullglass") return SkinOpacity::FullGlass;
    if (l == "glass")     return SkinOpacity::Glass;
    if (l == "alpha")     return SkinOpacity::Alpha;
    if (l == "region")    return SkinOpacity::Region;
    return SkinOpacity::Solid;
}

} // namespace

bool skin_parse_color(const std::string& token, uint32_t& out_rgb) {
    std::string t = trim(token);
    if (t.empty()) return false;
    /* In Open-Shell SkinDescription.txt, colors are #RRGGBB (sometimes multiple comma-separated) */
    size_t comma = t.find(',');
    if (comma != std::string::npos) t = trim(t.substr(0, comma));
    if (t.empty()) return false;
    const char* p = t.c_str();
    if (*p == '#') ++p;
    else if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
    else return false;

    char* end = nullptr;
    unsigned long v = std::strtoul(p, &end, 16);
    if (end == p) return false;
    out_rgb = static_cast<uint32_t>(v & 0xFFFFFFUL);
    return true;
}

std::vector<int32_t> skin_parse_int_list(const std::string& val) {
    std::vector<int32_t> out;
    size_t pos = 0;
    while (pos < val.size()) {
        size_t comma = val.find(',', pos);
        std::string part = trim(comma == std::string::npos ? val.substr(pos) : val.substr(pos, comma - pos));
        if (!part.empty()) {
            out.push_back(static_cast<int32_t>(std::strtol(part.c_str(), nullptr, 10)));
        }
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return out;
}

SkinFontSpec skin_parse_font(const std::string& val) {
    SkinFontSpec spec;
    std::vector<std::string> parts;
    size_t pos = 0;
    while (pos < val.size()) {
        size_t comma = val.find(',', pos);
        parts.push_back(trim(comma == std::string::npos ? val.substr(pos) : val.substr(pos, comma - pos)));
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    if (parts.size() >= 1 && !parts[0].empty()) {
        spec.family = parts[0];
    }
    if (parts.size() >= 2) {
        std::string st = lower_copy(parts[1]);
        spec.bold = (st.find("bold") != std::string::npos);
        spec.italic = (st.find("italic") != std::string::npos);
    }
    if (parts.size() >= 3 && !parts[2].empty()) {
        int32_t sz = static_cast<int32_t>(std::strtol(parts[2].c_str(), nullptr, 10));
        if (sz < 0) sz = -sz;
        if (sz >= 6 && sz <= 48) spec.size_pt = sz;
    }
    return spec;
}

SkinDefinition skin_builtin_preset(const std::string& name) {
    SkinDefinition d;
    d.name = name;
    std::string low = lower_copy(name);

    if (low.find("win11dark") != std::string::npos || low == "win11" || low.find("fluentdark") != std::string::npos) {
        d.main_opacity = SkinOpacity::Glass;
        d.main_bg = 0x202020U;
        d.main2_bg = 0x1C1C1CU;
        d.frame_border = 0x3A3A3AU;
        d.main_text = 0xF3F3F3U;
        d.main_text_selected = 0xFFFFFFU;
        d.main2_text = 0xD8D8D8U;
        d.main2_text_selected = 0xFFFFFFU;
        d.selection_bg = 0x2E3B4EU;
        d.selection_border = 0x60CDFFU;
        d.search_bg = 0x2B2B2BU;
        d.search_text = 0xFFFFFFU;
        d.separator_color = 0x333333U;
        d.shutdown_bg = 0x2D2D2DU;
        d.shutdown_text = 0xFFFFFFU;
        d.main_font.family = "Segoe UI";
    } else if (low.find("win11light") != std::string::npos || low.find("fluentlight") != std::string::npos) {
        d.main_opacity = SkinOpacity::Glass;
        d.main_bg = 0xF3F6FAU;
        d.main2_bg = 0xE9EEF5U;
        d.frame_border = 0xC6D0DCU;
        d.main_text = 0x1A1A1AU;
        d.main_text_selected = 0x000000U;
        d.main2_text = 0x222222U;
        d.main2_text_selected = 0x000000U;
        d.selection_bg = 0xDCE9F8U;
        d.selection_border = 0x0067C0U;
        d.search_bg = 0xFFFFFFU;
        d.search_text = 0x1A1A1AU;
        d.separator_color = 0xD5DCE5U;
        d.shutdown_bg = 0xE2E8F0U;
        d.shutdown_text = 0x1A1A1AU;
        d.main_font.family = "Segoe UI";
    } else if (low.find("win8metro") != std::string::npos) {
        d.main_opacity = SkinOpacity::Solid;
        d.main_bg = 0x004D60U;
        d.main2_bg = 0x003344U;
        d.frame_border = 0x008299U;
        d.main_text = 0xFFFFFFU;
        d.main_text_selected = 0xFFFFFFU;
        d.main2_text = 0xE6F4F8U;
        d.main2_text_selected = 0xFFFFFFU;
        d.selection_bg = 0x008299U;
        d.selection_border = 0x5CE1FFU;
        d.search_bg = 0xFFFFFFU;
        d.search_text = 0x111111U;
        d.separator_color = 0x1F6C80U;
        d.shutdown_bg = 0x006A82U;
        d.shutdown_text = 0xFFFFFFU;
        d.main_font.family = "Segoe UI";
    } else if (low.find("midnight") != std::string::npos || low.find("dark") != std::string::npos || low.find("smoked") != std::string::npos) {
        d.main_opacity = SkinOpacity::Glass;
        d.main_bg = 0x1B1F26U;
        d.main2_bg = 0x13171DU;
        d.frame_border = 0x3A4454U;
        d.main_text = 0xEAEFF5U;
        d.main_text_selected = 0xFFFFFFU;
        d.main2_text = 0xD0DAE6U;
        d.main2_text_selected = 0xFFFFFFU;
        d.selection_bg = 0x2C4E78U;
        d.selection_border = 0x5288C8U;
        d.search_bg = 0x252B34U;
        d.search_text = 0xFFFFFFU;
        d.separator_color = 0x2E3540U;
        d.shutdown_bg = 0x2A3240U;
        d.shutdown_text = 0xFFFFFFU;
    } else if (low.find("classic") != std::string::npos) {
        d.main_opacity = SkinOpacity::Solid;
        d.main_bg = 0xD4D0C8U;
        d.main2_bg = 0xD4D0C8U;
        d.frame_border = 0x808080U;
        d.main_text = 0x000000U;
        d.main_text_selected = 0xFFFFFFU;
        d.main2_text = 0x000000U;
        d.main2_text_selected = 0xFFFFFFU;
        d.selection_bg = 0x0A246AU;
        d.selection_border = 0x0A246AU;
        d.search_bg = 0xFFFFFFU;
        d.search_text = 0x000000U;
        d.separator_color = 0x808080U;
        d.shutdown_bg = 0xD4D0C8U;
        d.shutdown_text = 0x000000U;
        d.main_font.family = "Tahoma";
    } else if (low.find("xp") != std::string::npos) {
        d.main_opacity = SkinOpacity::Solid;
        d.main_bg = 0xFFFFFFU;
        d.main2_bg = 0xD3E5FAU;
        d.frame_border = 0x1C5AB5U;
        d.main_text = 0x000000U;
        d.main_text_selected = 0xFFFFFFU;
        d.main2_text = 0x0A246AU;
        d.main2_text_selected = 0xFFFFFFU;
        d.selection_bg = 0x316AC5U;
        d.selection_border = 0x316AC5U;
        d.search_bg = 0xFFFFFFU;
        d.search_text = 0x000000U;
        d.separator_color = 0xB8CFEAU;
        d.shutdown_bg = 0x2A66CEU;
        d.shutdown_text = 0xFFFFFFU;
        d.main_font.family = "Tahoma";
    } else if (low.find("metro") != std::string::npos || low.find("win8") != std::string::npos) {
        d.main_opacity = SkinOpacity::Solid;
        d.main_bg = 0xF5F6F7U;
        d.main2_bg = 0x1B2B3AU;
        d.frame_border = 0x0078D7U;
        d.main_text = 0x111111U;
        d.main_text_selected = 0xFFFFFFU;
        d.main2_text = 0xF0F4F8U;
        d.main2_text_selected = 0xFFFFFFU;
        d.selection_bg = 0x0078D7U;
        d.selection_border = 0x005A9EU;
        d.search_bg = 0xFFFFFFU;
        d.search_text = 0x111111U;
        d.separator_color = 0xDCDFE4U;
        d.shutdown_bg = 0x0078D7U;
        d.shutdown_text = 0xFFFFFFU;
    }
    return d;
}

bool skin_load_from_file(const std::string& description_txt_path, SkinDefinition& out) {
    FILE* fp = std::fopen(description_txt_path.c_str(), "rb");
    if (!fp) return false;

    /* Start from built-in heuristic palette based on path name */
    out = skin_builtin_preset(description_txt_path);

    /* Extract skin folder name if possible */
    size_t last_sep = description_txt_path.find_last_of("/\\");
    if (last_sep != std::string::npos && last_sep > 0) {
        size_t prev_sep = description_txt_path.find_last_of("/\\", last_sep - 1);
        if (prev_sep != std::string::npos) {
            out.name = description_txt_path.substr(prev_sep + 1, last_sep - prev_sep - 1);
        } else {
            out.name = description_txt_path.substr(0, last_sep);
        }
    }

    bool in_options_block = false;
    char buf[2048];
    while (std::fgets(buf, sizeof(buf), fp)) {
        /* Strip UTF-8 BOM on first line if present */
        char* start = buf;
        if (static_cast<unsigned char>(start[0]) == 0xEF &&
            static_cast<unsigned char>(start[1]) == 0xBB &&
            static_cast<unsigned char>(start[2]) == 0xBF) {
            start += 3;
        }
        std::string line = trim(start);
        if (line.empty() || line[0] == ';') continue;

        /* Open-Shell uses [OPTION_NAME] blocks for conditional overrides */
        if (line.front() == '[' && line.back() == ']') {
            in_options_block = true;
            continue;
        }

        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string raw_key = trim(line.substr(0, eq));
        std::string key = lower_copy(raw_key);
        std::string val = trim(line.substr(eq + 1));

        /* Skip conditional override blocks unless we are in the base section */
        if (in_options_block) continue;

        out.raw_keys[key] = val;

        if (key == "option") {
            size_t comma = val.find(',');
            out.option_names.push_back(comma == std::string::npos ? val : trim(val.substr(0, comma)));
        } else if (key == "about") {
            out.about = val;
        } else if (key == "version") {
            out.version = static_cast<int32_t>(std::strtol(val.c_str(), nullptr, 10));
        } else if (key == "main_opacity") {
            out.main_opacity = parse_opacity(val);
        } else if (key == "main2_opacity") {
            out.main2_opacity = parse_opacity(val);
        } else if (key == "main_large_icons") {
            out.main_large_icons = (val == "1");
        } else if (key == "main_background") {
            skin_parse_color(val, out.main_bg);
        } else if (key == "main2_background") {
            skin_parse_color(val, out.main2_bg);
        } else if (key == "main_text_color") {
            skin_parse_color(val, out.main_text);
        } else if (key == "main2_text_color") {
            skin_parse_color(val, out.main2_text);
        } else if (key == "main_selection") {
            skin_parse_color(val, out.selection_bg);
        } else if (key == "search_background") {
            skin_parse_color(val, out.search_bg);
        } else if (key == "main_font") {
            out.main_font = skin_parse_font(val);
        } else if (key == "main2_font") {
            out.main2_font = skin_parse_font(val);
        } else if (key == "main_padding") {
            auto v = skin_parse_int_list(val);
            if (v.size() >= 4) {
                out.main_padding = {v[0], v[1], v[2], v[3]};
            }
        } else if (key == "main2_padding") {
            auto v = skin_parse_int_list(val);
            if (v.size() >= 4) {
                out.main2_padding = {v[0], v[1], v[2], v[3]};
            }
        } else if (key == "main_bitmap_slices_x") {
            out.main_slices_x = skin_parse_int_list(val);
        } else if (key == "main_bitmap_slices_y") {
            out.main_slices_y = skin_parse_int_list(val);
        }
    }

    std::fclose(fp);
    return !out.raw_keys.empty();
}

} // namespace openshell
