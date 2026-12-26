/*
 * UltraShell Zero-Dependency Reimplementation
 * Pure-C++20 PowerToys Core Engine
 */
#include "openshell/powertoys.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace openshell {

/* ============================================================================
 * 1. Color Picker Formatting & History
 * ============================================================================ */

ColorFormats powertoys_format_rgb(uint8_t r, uint8_t g, uint8_t b) {
    ColorFormats out;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", r, g, b);
    out.hex = buf;

    std::snprintf(buf, sizeof(buf), "rgb(%u, %u, %u)", r, g, b);
    out.rgb = buf;

    std::snprintf(buf, sizeof(buf), "0x%02X%02X%02X", r, g, b);
    out.c_hex = buf;

    double rf = r / 255.0;
    double gf = g / 255.0;
    double bf = b / 255.0;
    double cmax = std::max({ rf, gf, bf });
    double cmin = std::min({ rf, gf, bf });
    double delta = cmax - cmin;
    double l = (cmax + cmin) * 0.5;
    double s = 0.0;
    double h = 0.0;

    if (delta > 1e-9) {
        s = delta / (1.0 - std::fabs(2.0 * l - 1.0));
        if (cmax == rf)      h = 60.0 * std::fmod(((gf - bf) / delta) + 6.0, 6.0);
        else if (cmax == gf) h = 60.0 * (((bf - rf) / delta) + 2.0);
        else                 h = 60.0 * (((rf - gf) / delta) + 4.0);
    }

    int hi = static_cast<int>(std::lround(h)) % 360;
    if (hi < 0) hi += 360;
    int si = static_cast<int>(std::lround(s * 100.0));
    int li = static_cast<int>(std::lround(l * 100.0));
    std::snprintf(buf, sizeof(buf), "hsl(%d, %d%%, %d%%)", hi, si, li);
    out.hsl = buf;
    return out;
}

ColorHistory::ColorHistory(size_t max_items) : max_items_(max_items > 0 ? max_items : 12) {}

void ColorHistory::push(uint32_t rgb) {
    rgb &= 0xFFFFFFU;
    items_.erase(std::remove(items_.begin(), items_.end(), rgb), items_.end());
    items_.insert(items_.begin(), rgb);
    if (items_.size() > max_items_) items_.resize(max_items_);
}

/* ============================================================================
 * 2. FancyZones Window Snap Layout Engine
 * ============================================================================ */

const char* zone_layout_name(ZoneLayoutPreset preset) {
    switch (preset) {
        case ZoneLayoutPreset::Columns2:     return "2-Column Focus";
        case ZoneLayoutPreset::Columns3:     return "3-Column Ultrawide";
        case ZoneLayoutPreset::PriorityGrid: return "Priority Grid (60/40)";
        case ZoneLayoutPreset::Quad2x2:      return "2x2 Quad Grid";
        case ZoneLayoutPreset::Studio3x2:    return "3x2 Studio Grid";
    }
    return "Priority Grid (60/40)";
}

std::vector<ZoneRect> powertoys_compute_zones(
    ZoneLayoutPreset preset,
    int32_t work_left, int32_t work_top,
    int32_t work_right, int32_t work_bottom,
    int32_t gap_px)
{
    std::vector<ZoneRect> zones;
    if (gap_px < 0) gap_px = 0;
    int32_t x0 = work_left + gap_px;
    int32_t y0 = work_top + gap_px;
    int32_t W  = (work_right - work_left) - 2 * gap_px;
    int32_t H  = (work_bottom - work_top) - 2 * gap_px;
    if (W <= 32 || H <= 32) return zones;

    auto add = [&](int32_t l, int32_t t, int32_t r, int32_t b, const char* lbl) {
        zones.push_back({ l, t, r, b, static_cast<uint32_t>(zones.size() + 1), lbl });
    };

    switch (preset) {
        case ZoneLayoutPreset::Columns2: {
            int32_t cw = (W - gap_px) / 2;
            add(x0, y0, x0 + cw, y0 + H, "Left Half");
            add(x0 + cw + gap_px, y0, x0 + W, y0 + H, "Right Half");
            break;
        }
        case ZoneLayoutPreset::Columns3: {
            int32_t cw = (W - 2 * gap_px) / 3;
            add(x0, y0, x0 + cw, y0 + H, "Left Third");
            add(x0 + cw + gap_px, y0, x0 + 2 * cw + gap_px, y0 + H, "Center Third");
            add(x0 + 2 * (cw + gap_px), y0, x0 + W, y0 + H, "Right Third");
            break;
        }
        case ZoneLayoutPreset::PriorityGrid: {
            int32_t lw = ((W - gap_px) * 60) / 100;
            int32_t rx = x0 + lw + gap_px;
            int32_t rh = (H - gap_px) / 2;
            add(x0, y0, x0 + lw, y0 + H, "Primary Focus (60%)");
            add(rx, y0, x0 + W, y0 + rh, "Top Right");
            add(rx, y0 + rh + gap_px, x0 + W, y0 + H, "Bottom Right");
            break;
        }
        case ZoneLayoutPreset::Quad2x2: {
            int32_t cw = (W - gap_px) / 2;
            int32_t rh = (H - gap_px) / 2;
            add(x0, y0, x0 + cw, y0 + rh, "Top Left");
            add(x0 + cw + gap_px, y0, x0 + W, y0 + rh, "Top Right");
            add(x0, y0 + rh + gap_px, x0 + cw, y0 + H, "Bottom Left");
            add(x0 + cw + gap_px, y0 + rh + gap_px, x0 + W, y0 + H, "Bottom Right");
            break;
        }
        case ZoneLayoutPreset::Studio3x2: {
            int32_t cw = (W - 2 * gap_px) / 3;
            int32_t rh = (H - gap_px) / 2;
            static const char* kLbls[6] = { "Top Left", "Top Center", "Top Right", "Bot Left", "Bot Center", "Bot Right" };
            for (int r = 0; r < 2; ++r) {
                int32_t yt = (r == 0) ? y0 : (y0 + rh + gap_px);
                int32_t yb = (r == 0) ? (y0 + rh) : (y0 + H);
                for (int c = 0; c < 3; ++c) {
                    int32_t xl = x0 + c * (cw + gap_px);
                    int32_t xr = (c == 2) ? (x0 + W) : (xl + cw);
                    add(xl, yt, xr, yb, kLbls[r * 3 + c]);
                }
            }
            break;
        }
    }
    return zones;
}

int powertoys_hit_test_zone(const std::vector<ZoneRect>& zones, int32_t x, int32_t y) {
    for (size_t i = 0; i < zones.size(); ++i) {
        const auto& z = zones[i];
        if (x >= z.left && x <= z.right && y >= z.top && y <= z.bottom) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

/* ============================================================================
 * 3. Screen Ruler Pixel Measurement
 * ============================================================================ */

RulerMeasurement powertoys_measure_ruler(int32_t x1, int32_t y1, int32_t x2, int32_t y2) {
    RulerMeasurement m{};
    m.dx = x2 - x1;
    m.dy = y2 - y1;
    m.width  = std::abs(m.dx);
    m.height = std::abs(m.dy);
    m.diagonal_px = std::hypot(static_cast<double>(m.dx), static_cast<double>(m.dy));
    m.angle_deg = std::atan2(static_cast<double>(m.dy), static_cast<double>(m.dx)) * (180.0 / 3.14159265358979323846);
    if (m.angle_deg < 0.0) m.angle_deg += 360.0;

    if (m.width > 0 && m.height > 0) {
        int32_t g = std::gcd(m.width, m.height);
        char ar[32];
        std::snprintf(ar, sizeof(ar), "%d:%d", m.width / g, m.height / g);
        m.aspect_ratio = ar;
    } else {
        m.aspect_ratio = (m.width > 0) ? "1:0" : (m.height > 0 ? "0:1" : "0:0");
    }

    char sum[128];
    std::snprintf(sum, sizeof(sum), "%d x %d px  |  diag %.1f px  |  %s",
                  m.width, m.height, m.diagonal_px, m.aspect_ratio.c_str());
    m.summary = sum;
    return m;
}

/* ============================================================================
 * 4. Clipboard Plain-Text Sanitizer & Case Transformer
 * ============================================================================ */

const char* text_transform_name(TextTransform t) {
    switch (t) {
        case TextTransform::PlainTrim:        return "Plain Trim";
        case TextTransform::Uppercase:        return "UPPERCASE";
        case TextTransform::Lowercase:        return "lowercase";
        case TextTransform::TitleCase:        return "Title Case";
        case TextTransform::RemoveBlankLines: return "Remove Blank Lines";
        case TextTransform::SingleLine:       return "Single Line";
    }
    return "Plain Trim";
}

static std::string trim_ws(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string powertoys_transform_text(const std::string& input, TextTransform mode) {
    if (input.empty()) return {};
    switch (mode) {
        case TextTransform::PlainTrim: {
            std::string out;
            size_t pos = 0;
            bool first = true;
            while (pos <= input.size()) {
                size_t nl = input.find('\n', pos);
                std::string line = (nl == std::string::npos) ? input.substr(pos) : input.substr(pos, nl - pos);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (!first) out.push_back('\n');
                out += trim_ws(line);
                first = false;
                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
            return trim_ws(out);
        }
        case TextTransform::Uppercase: {
            std::string out = input;
            for (char& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return out;
        }
        case TextTransform::Lowercase: {
            std::string out = input;
            for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }
        case TextTransform::TitleCase: {
            std::string out = input;
            bool new_word = true;
            for (char& c : out) {
                unsigned char uc = static_cast<unsigned char>(c);
                if (std::isspace(uc) || c == '-' || c == '_' || c == '/') {
                    new_word = true;
                } else if (new_word) {
                    c = static_cast<char>(std::toupper(uc));
                    new_word = false;
                } else {
                    c = static_cast<char>(std::tolower(uc));
                }
            }
            return out;
        }
        case TextTransform::RemoveBlankLines: {
            std::string out;
            size_t pos = 0;
            bool first = true;
            while (pos <= input.size()) {
                size_t nl = input.find('\n', pos);
                std::string line = (nl == std::string::npos) ? input.substr(pos) : input.substr(pos, nl - pos);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (!trim_ws(line).empty()) {
                    if (!first) out.push_back('\n');
                    out += line;
                    first = false;
                }
                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
            return out;
        }
        case TextTransform::SingleLine: {
            std::string out;
            bool in_ws = false;
            for (char c : input) {
                if (std::isspace(static_cast<unsigned char>(c))) {
                    if (!out.empty() && !in_ws) {
                        out.push_back(' ');
                        in_ws = true;
                    }
                } else {
                    out.push_back(c);
                    in_ws = false;
                }
            }
            if (!out.empty() && out.back() == ' ') out.pop_back();
            return out;
        }
    }
    return input;
}

} // namespace openshell
