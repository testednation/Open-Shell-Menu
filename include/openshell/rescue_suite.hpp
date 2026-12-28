#pragma once
/*
 * UltraShell v6.0 — PowerToys & System Rescue Core Engine (Zero-Dependency C++20)
 *
 * 1. Clipboard History Manager (50-item MRU ring buffer, pin, fuzzy search, INI persistence)
 * 2. Bulk File Renamer (PowerRename: literal/wildcard/counter/case transforms + preview)
 * 3. Hosts File Parser & Toggler (C:\Windows\System32\drivers\etc\hosts)
 * 4. LAN File & Clipboard Drop Framing Protocol (zero-dep CRC-32 framed packets)
 * 5. Open-Meteo Weather JSON Minimal Parser (zero-dep, no API key needed)
 */
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace openshell {

/* --- 1. Clipboard History Manager --- */

struct ClipboardItem {
    uint32_t    id = 0;
    std::string text;
    std::string preview;     /* Single-line trimmed summary */
    uint64_t    timestamp = 0;
    bool        pinned = false;
};

class ClipboardHistory {
public:
    explicit ClipboardHistory(size_t max_items = 50) : max_items_(max_items) {}

    uint32_t add_text(const std::string& text, uint64_t timestamp = 0);
    bool     toggle_pin(uint32_t id);
    bool     remove_item(uint32_t id);
    void     clear(bool keep_pinned = true);
    std::vector<ClipboardItem> search(const std::string& query) const;
    const std::vector<ClipboardItem>& items() const { return items_; }

    bool save_ini(const std::string& path) const;
    bool load_ini(const std::string& path);

private:
    size_t max_items_;
    uint32_t next_id_ = 1;
    std::vector<ClipboardItem> items_;
};

/* --- 2. Bulk File Renamer (PowerRename) --- */

enum class RenameCaseMode : uint8_t {
    Keep = 0,
    Lowercase = 1,
    Uppercase = 2,
    TitleCase = 3
};

struct BulkRenameOptions {
    std::string    find_text;
    std::string    replace_text;
    bool           case_sensitive = false;
    bool           use_wildcard   = false; /* Supports '*' wildcard capture replacement */
    bool           enumerate_seq  = false; /* Appends _001, _002 before extension */
    uint32_t       seq_start      = 1;
    RenameCaseMode case_mode      = RenameCaseMode::Keep;
};

struct BulkRenamePreview {
    std::string original_path;
    std::string original_name;
    std::string new_name;
    std::string new_path;
    bool        changed = false;
    bool        conflict = false;
};

std::vector<BulkRenamePreview> preview_bulk_rename(
    const std::vector<std::string>& input_paths,
    const BulkRenameOptions& opts);

/* --- 3. Hosts File Editor --- */

struct HostsEntry {
    bool        enabled = true;
    std::string ip;
    std::string hostname;
    std::string comment;
};

std::vector<HostsEntry> parse_hosts_text(const std::string& text);
std::string serialize_hosts_entries(const std::vector<HostsEntry>& entries);

/* --- 4. LAN Local File & Clipboard Drop Framing Protocol --- */

constexpr uint32_t kLanDropMagic = 0x55534C44U; /* "USLD" */
constexpr uint16_t kLanDropUdpPort = 47891;
constexpr uint16_t kLanDropTcpPort = 47892;

enum class LanDropKind : uint8_t {
    Beacon    = 1,
    Clipboard = 2,
    FileChunk = 3
};

struct LanDropPacket {
    LanDropKind          kind = LanDropKind::Beacon;
    std::string          sender_name;
    std::string          item_name;   /* Filename or "clipboard" */
    std::vector<uint8_t> payload;
};

uint32_t crc32_compute(const uint8_t* data, size_t len);
std::vector<uint8_t> encode_landrop_packet(const LanDropPacket& pkt);
bool decode_landrop_packet(const uint8_t* data, size_t len, LanDropPacket& out_pkt);

/* --- 5. Open-Meteo Minimal Weather JSON Parser (Zero-Dep) --- */

struct WeatherSnapshot {
    bool        valid = false;
    std::string location;
    double      temp_c = 0.0;
    double      wind_kmh = 0.0;
    int         weather_code = 0;
    std::string condition;
};

bool parse_open_meteo_json(const std::string& json_text, const std::string& location_label, WeatherSnapshot& out);
const char* wmo_weather_description(int code);

} // namespace openshell
