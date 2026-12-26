/*
 * UltraShell Zero-Dependency Reimplementation
 * Pure-C++20 PowerToys Core Engine (Color Picker, FancyZones, Screen Ruler, Text Transforms)
 *
 * Cross-platform, zero third-party dependencies, 100% WinXP SP3 -> Win11 & Linux testable.
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace openshell {

/* 1. Color Picker formatting & MRU palette history */
struct ColorFormats {
    std::string hex;    /* "#38BDF8" */
    std::string rgb;    /* "rgb(56, 189, 248)" */
    std::string hsl;    /* "hsl(198, 93%, 60%)" */
    std::string c_hex;  /* "0x38BDF8" */
};

ColorFormats powertoys_format_rgb(uint8_t r, uint8_t g, uint8_t b);

class ColorHistory {
public:
    explicit ColorHistory(size_t max_items = 12);
    void push(uint32_t rgb); /* 0xRRGGBB */
    const std::vector<uint32_t>& items() const { return items_; }
    void clear() { items_.clear(); }
private:
    size_t                max_items_ = 12;
    std::vector<uint32_t> items_;
};

/* 2. FancyZones Window Snap Layout Engine */
enum class ZoneLayoutPreset : uint8_t {
    Columns2     = 0, /* 50% | 50% side-by-side */
    Columns3     = 1, /* 33% | 33% | 33% ultrawide */
    PriorityGrid = 2, /* 60% main left + 2 stacked right (40%) */
    Quad2x2      = 3, /* 2x2 four-corner grid */
    Studio3x2    = 4  /* 3x2 six-zone command layout */
};

struct ZoneRect {
    int32_t     left = 0;
    int32_t     top = 0;
    int32_t     right = 0;
    int32_t     bottom = 0;
    uint32_t    index = 0;   /* 1-based zone number */
    std::string label;       /* Short zone title e.g. "Main", "Top-Right" */
};

const char* zone_layout_name(ZoneLayoutPreset preset);
std::vector<ZoneRect> powertoys_compute_zones(
    ZoneLayoutPreset preset,
    int32_t work_left, int32_t work_top,
    int32_t work_right, int32_t work_bottom,
    int32_t gap_px = 8);
int powertoys_hit_test_zone(const std::vector<ZoneRect>& zones, int32_t x, int32_t y);

/* 3. Screen Ruler Pixel Measurement Engine */
struct RulerMeasurement {
    int32_t     dx = 0;
    int32_t     dy = 0;
    int32_t     width = 0;
    int32_t     height = 0;
    double      diagonal_px = 0.0;
    double      angle_deg = 0.0;
    std::string aspect_ratio; /* e.g. "16:9", "4:3", "1:1" */
    std::string summary;      /* e.g. "320 x 180 px (diag 367.2 px, 16:9)" */
};

RulerMeasurement powertoys_measure_ruler(int32_t x1, int32_t y1, int32_t x2, int32_t y2);

/* 4. Clipboard Plain-Text Sanitizer & Case Transformer */
enum class TextTransform : uint8_t {
    PlainTrim        = 0, /* Trim leading/trailing whitespace on each line + outer */
    Uppercase        = 1, /* UPPERCASE */
    Lowercase        = 2, /* lowercase */
    TitleCase        = 3, /* Title Case Every Word */
    RemoveBlankLines = 4, /* Drop empty/whitespace-only lines */
    SingleLine       = 5  /* Collapse all whitespace/newlines into single spaces */
};

const char* text_transform_name(TextTransform t);
std::string powertoys_transform_text(const std::string& input, TextTransform mode);

} // namespace openshell
