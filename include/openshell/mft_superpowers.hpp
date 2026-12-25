#pragma once
/*
 * UltraShell v6.0 — $MFT Superpowers Engine (Zero-Dependency C++20)
 *
 * 1. Raycast-style Omni-Launcher expression evaluator:
 *    - Recursive-descent arithmetic (+ - * / ^ %, parens, sqrt/sin/cos/abs/pi, 0xHEX)
 *    - Unit conversions (B/KB/MB/GB/TB, C/F/K, km/mi/m/ft, kg/lb, px/in/cm)
 *    - Hex/RGB color preview & web bangs (!gh, !yt, !g, !ddg, !w, !so)
 *    - Quick shell commands (> kill, > storage, > dupes, > mode xp, ...)
 * 2. Instant Disk Space Treemap (WizTree-style directly from MftIndex)
 * 3. Duplicate File & Ghost-Bloat Finder (MFT size-collision + pure-C++20 SHA-256)
 * 4. Live File-Activity Ring Buffer (USN Journal mutation feed)
 */
#include "openshell/mft_index.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace openshell {

/* --- 1. Omni Command Palette Evaluator --- */

enum class OmniResultKind : uint8_t {
    None = 0,
    MathAnswer,
    UnitConversion,
    ColorPreview,
    ShellCommand,
    WebBang
};

struct OmniEvalResult {
    OmniResultKind kind = OmniResultKind::None;
    std::string title;       /* Primary answer / command label */
    std::string subtitle;    /* Secondary detail / URL / action description */
    std::string action_id;   /* Action token: "copy:...", "cmd:...", "url:..." */
    uint32_t    color_rgb = 0;
};

/* Evaluate math (`= 2+2`, `144*1.12`), unit conversions (`64gb to mb`), `#HEX`, `> cmd`, or `!bang` */
OmniEvalResult evaluate_omni_query(const std::string& raw_query);

/* List all built-in `>` quick shell commands matching an optional filter */
std::vector<OmniEvalResult> list_omni_commands(const std::string& filter = "");

/* --- 2. Instant Disk Space Treemap (WizTree-style from MftIndex) --- */

struct TreemapNode {
    std::string name;
    std::string full_path;
    uint64_t    bytes = 0;
    uint64_t    file_count = 0;
    bool        is_dir = false;
    /* Normalized layout rectangle inside viewport [0..W, 0..H] */
    int32_t     x = 0, y = 0, w = 0, h = 0;
    uint32_t    color_rgb = 0x2563EBU;
};

struct StorageSummary {
    uint64_t total_bytes = 0;
    uint64_t total_files = 0;
    uint64_t total_dirs  = 0;
    uint64_t elapsed_us  = 0;
    std::vector<TreemapNode> nodes;      /* Top-level aggregated folders/files laid out as treemap */
    std::vector<TreemapNode> top_files;  /* Largest individual files */
};

StorageSummary compute_storage_treemap(
    const MftIndex& index,
    const std::string& root_prefix,
    int32_t viewport_w,
    int32_t viewport_h,
    size_t max_nodes = 28);

/* --- 3. Pure-C++20 SHA-256 & Duplicate File Finder --- */

std::string sha256_bytes(const uint8_t* data, size_t len);
std::string sha256_file(const std::string& path, bool* out_ok = nullptr);

struct DuplicateGroup {
    uint64_t                 file_size = 0;
    std::string              sha256_hex; /* Empty if size-only pre-pass */
    std::vector<std::string> paths;
    uint64_t                 wasted_bytes() const {
        return paths.size() > 1 ? file_size * (paths.size() - 1) : 0;
    }
};

/* Group identical-size files from MftIndex; optionally verify true content with SHA-256 on disk */
std::vector<DuplicateGroup> find_duplicate_files(
    const MftIndex& index,
    uint64_t min_bytes = 1024,
    bool verify_sha256_on_disk = false,
    size_t max_groups = 100);

/* --- 4. Live File-Activity Feed (USN Journal Ring Buffer) --- */

enum class FileActivityKind : uint8_t {
    Created = 0,
    Modified = 1,
    Renamed = 2,
    Deleted = 3
};

struct FileActivityEvent {
    uint64_t         timestamp_ms = 0;
    FileActivityKind kind = FileActivityKind::Modified;
    std::string      path;
    uint64_t         size_bytes = 0;
};

class FileActivityLog {
public:
    explicit FileActivityLog(size_t capacity = 128) : capacity_(capacity) {}
    void push(FileActivityKind kind, const std::string& path, uint64_t size_bytes, uint64_t ts_ms = 0);
    std::vector<FileActivityEvent> recent(size_t max_items = 20) const;
    size_t count() const { return events_.size(); }
    void clear() { events_.clear(); }

private:
    size_t capacity_;
    std::vector<FileActivityEvent> events_;
};

const char* file_activity_kind_name(FileActivityKind k);
std::string format_bytes_human(uint64_t bytes);

} // namespace openshell
