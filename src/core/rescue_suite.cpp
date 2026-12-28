/*
 * UltraShell v6.0 — PowerToys & System Rescue Core Implementation (Zero-Dep C++20)
 *
 * Strictly zero <sstream>, zero external dependencies, WinXP SP3 safe.
 */
#include "openshell/rescue_suite.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_set>

namespace openshell {

namespace {

std::string to_lower_str(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    }
    return out;
}

std::string make_preview(const std::string& s) {
    std::string out;
    out.reserve(96);
    bool prev_sp = false;
    for (char c : s) {
        if (c == '\r' || c == '\n' || c == '\t' || c == ' ') {
            if (!out.empty() && !prev_sp) { out.push_back(' '); prev_sp = true; }
        } else {
            out.push_back(c);
            prev_sp = false;
        }
        if (out.size() >= 84) { out += "..."; break; }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

std::string escape_ini_val(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out.push_back(c);
    }
    return out;
}

std::string unescape_ini_val(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char n = s[++i];
            if (n == 'n') out.push_back('\n');
            else if (n == 'r') out.push_back('\r');
            else out.push_back(n);
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

std::string apply_case_mode(const std::string& s, RenameCaseMode mode) {
    if (mode == RenameCaseMode::Keep) return s;
    std::string out = s;
    if (mode == RenameCaseMode::Lowercase) {
        for (char& c : out) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    } else if (mode == RenameCaseMode::Uppercase) {
        for (char& c : out) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - ('a' - 'A'));
    } else if (mode == RenameCaseMode::TitleCase) {
        bool word_start = true;
        for (char& c : out) {
            if (std::isalnum(static_cast<unsigned char>(c))) {
                if (word_start && c >= 'a' && c <= 'z') c = static_cast<char>(c - ('a' - 'A'));
                else if (!word_start && c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
                word_start = false;
            } else {
                word_start = true;
            }
        }
    }
    return out;
}

void push_u16_le(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>(v & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xFFU));
}

void push_u32_le(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>(v & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 16) & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 24) & 0xFFU));
}

uint16_t rd_u16_le(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t rd_u32_le(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

bool extract_json_number(const std::string& json, const std::string& key, double& out) {
    std::string needle = "\"" + key + "\"";
    size_t p = json.find(needle);
    if (p == std::string::npos) return false;
    p = json.find(':', p + needle.size());
    if (p == std::string::npos) return false;
    ++p;
    while (p < json.size() && (json[p] == ' ' || json[p] == '\t' || json[p] == '\r' || json[p] == '\n')) ++p;
    char* endp = nullptr;
    double v = std::strtod(json.c_str() + p, &endp);
    if (!endp || endp == json.c_str() + p) return false;
    out = v;
    return true;
}

} // namespace

/* --- 1. ClipboardHistory --- */

uint32_t ClipboardHistory::add_text(const std::string& text, uint64_t timestamp) {
    if (text.empty()) return 0;
    /* Deduplicate existing entry and bump to top (preserving pin state) */
    bool was_pinned = false;
    for (auto it = items_.begin(); it != items_.end(); ++it) {
        if (it->text == text) {
            was_pinned = it->pinned;
            items_.erase(it);
            break;
        }
    }
    ClipboardItem item;
    item.id = next_id_++;
    item.text = text;
    item.preview = make_preview(text);
    item.timestamp = timestamp;
    item.pinned = was_pinned;
    items_.insert(items_.begin(), std::move(item));

    /* Enforce max_items_ while preserving pinned items */
    while (items_.size() > max_items_) {
        bool evicted = false;
        for (size_t i = items_.size(); i > 0; --i) {
            if (!items_[i - 1].pinned) {
                items_.erase(items_.begin() + static_cast<ptrdiff_t>(i - 1));
                evicted = true;
                break;
            }
        }
        if (!evicted) break;
    }
    return items_.front().id;
}

bool ClipboardHistory::toggle_pin(uint32_t id) {
    for (auto& it : items_) {
        if (it.id == id) { it.pinned = !it.pinned; return true; }
    }
    return false;
}

bool ClipboardHistory::remove_item(uint32_t id) {
    for (auto it = items_.begin(); it != items_.end(); ++it) {
        if (it->id == id) { items_.erase(it); return true; }
    }
    return false;
}

void ClipboardHistory::clear(bool keep_pinned) {
    if (!keep_pinned) { items_.clear(); return; }
    items_.erase(std::remove_if(items_.begin(), items_.end(),
        [](const ClipboardItem& it) { return !it.pinned; }), items_.end());
}

std::vector<ClipboardItem> ClipboardHistory::search(const std::string& query) const {
    std::string ql = to_lower_str(query);
    std::vector<ClipboardItem> pinned_hits, normal_hits;
    for (const auto& it : items_) {
        if (ql.empty() || to_lower_str(it.text).find(ql) != std::string::npos) {
            if (it.pinned) pinned_hits.push_back(it);
            else normal_hits.push_back(it);
        }
    }
    pinned_hits.insert(pinned_hits.end(), normal_hits.begin(), normal_hits.end());
    return pinned_hits;
}

bool ClipboardHistory::save_ini(const std::string& path) const {
    FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;
    std::fprintf(fp, "[ClipboardHistory]\nCount=%zu\n", items_.size());
    for (size_t i = 0; i < items_.size(); ++i) {
        std::fprintf(fp, "Pin%zu=%d\nTs%zu=%llu\nText%zu=%s\n",
            i, items_[i].pinned ? 1 : 0,
            i, static_cast<unsigned long long>(items_[i].timestamp),
            i, escape_ini_val(items_[i].text).c_str());
    }
    std::fclose(fp);
    return true;
}

bool ClipboardHistory::load_ini(const std::string& path) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;
    items_.clear();
    std::vector<ClipboardItem> loaded;
    char line[4096];
    while (std::fgets(line, sizeof(line), fp)) {
        size_t len = std::strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        char* eq = std::strchr(line, '=');
        if (!eq) continue;
        std::string key(line, static_cast<size_t>(eq - line));
        std::string val(eq + 1);
        if (key.compare(0, 3, "Pin") == 0) {
            size_t idx = static_cast<size_t>(std::strtoull(key.c_str() + 3, nullptr, 10));
            if (idx < 256) {
                if (loaded.size() <= idx) loaded.resize(idx + 1);
                loaded[idx].pinned = (val == "1");
            }
        } else if (key.compare(0, 2, "Ts") == 0) {
            size_t idx = static_cast<size_t>(std::strtoull(key.c_str() + 2, nullptr, 10));
            if (idx < 256) {
                if (loaded.size() <= idx) loaded.resize(idx + 1);
                loaded[idx].timestamp = std::strtoull(val.c_str(), nullptr, 10);
            }
        } else if (key.compare(0, 4, "Text") == 0) {
            size_t idx = static_cast<size_t>(std::strtoull(key.c_str() + 4, nullptr, 10));
            if (idx < 256) {
                if (loaded.size() <= idx) loaded.resize(idx + 1);
                loaded[idx].text = unescape_ini_val(val);
                loaded[idx].preview = make_preview(loaded[idx].text);
            }
        }
    }
    std::fclose(fp);
    for (auto& it : loaded) {
        if (!it.text.empty()) {
            it.id = next_id_++;
            items_.push_back(std::move(it));
        }
    }
    return true;
}

/* --- 2. Bulk File Renamer (PowerRename) --- */

std::vector<BulkRenamePreview> preview_bulk_rename(
    const std::vector<std::string>& input_paths,
    const BulkRenameOptions& opts) {
    std::vector<BulkRenamePreview> out;
    out.reserve(input_paths.size());
    std::unordered_set<std::string> seen_targets;

    uint32_t seq = opts.seq_start;
    for (const auto& full : input_paths) {
        BulkRenamePreview p;
        p.original_path = full;
        size_t sep = full.find_last_of("\\/");
        std::string dir = (sep == std::string::npos) ? "" : full.substr(0, sep + 1);
        p.original_name = (sep == std::string::npos) ? full : full.substr(sep + 1);

        size_t dot = p.original_name.rfind('.');
        std::string stem = (dot == std::string::npos || dot == 0) ? p.original_name : p.original_name.substr(0, dot);
        std::string ext  = (dot == std::string::npos || dot == 0) ? "" : p.original_name.substr(dot);

        std::string name = p.original_name;
        if (!opts.find_text.empty()) {
            if (opts.use_wildcard && opts.find_text.find('*') != std::string::npos) {
                /* Simple prefix*suffix wildcard match on full filename */
                size_t star = opts.find_text.find('*');
                std::string pre = opts.find_text.substr(0, star);
                std::string suf = opts.find_text.substr(star + 1);
                std::string hay = opts.case_sensitive ? name : to_lower_str(name);
                std::string pl  = opts.case_sensitive ? pre : to_lower_str(pre);
                std::string sl  = opts.case_sensitive ? suf : to_lower_str(suf);
                if (hay.size() >= pl.size() + sl.size() &&
                    hay.compare(0, pl.size(), pl) == 0 &&
                    hay.compare(hay.size() - sl.size(), sl.size(), sl) == 0) {
                    std::string mid = name.substr(pl.size(), name.size() - pl.size() - sl.size());
                    std::string rep = opts.replace_text;
                    size_t rp = rep.find("$1");
                    if (rp != std::string::npos) rep.replace(rp, 2, mid);
                    name = rep;
                }
            } else {
                std::string hay = opts.case_sensitive ? name : to_lower_str(name);
                std::string ndl = opts.case_sensitive ? opts.find_text : to_lower_str(opts.find_text);
                std::string built;
                size_t pos = 0;
                while (pos < name.size()) {
                    size_t hit = hay.find(ndl, pos);
                    if (hit == std::string::npos) { built.append(name, pos, std::string::npos); break; }
                    built.append(name, pos, hit - pos);
                    built.append(opts.replace_text);
                    pos = hit + ndl.size();
                }
                name = std::move(built);
            }
        }

        if (opts.enumerate_seq) {
            size_t d2 = name.rfind('.');
            char sbuf[16];
            std::snprintf(sbuf, sizeof(sbuf), "_%03u", seq++);
            if (d2 == std::string::npos || d2 == 0) name += sbuf;
            else name = name.substr(0, d2) + sbuf + name.substr(d2);
        }

        /* Apply case transform to stem while preserving extension case if Keep */
        if (opts.case_mode != RenameCaseMode::Keep) {
            size_t d2 = name.rfind('.');
            if (d2 == std::string::npos || d2 == 0) name = apply_case_mode(name, opts.case_mode);
            else name = apply_case_mode(name.substr(0, d2), opts.case_mode) + name.substr(d2);
        }

        p.new_name = name;
        p.new_path = dir + name;
        p.changed = (p.new_name != p.original_name);
        std::string key = to_lower_str(p.new_path);
        if (!seen_targets.insert(key).second) p.conflict = true;
        out.push_back(std::move(p));
    }
    return out;
}

/* --- 3. Hosts File Editor --- */

std::vector<HostsEntry> parse_hosts_text(const std::string& text) {
    std::vector<HostsEntry> out;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = (nl == std::string::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        pos = (nl == std::string::npos) ? text.size() : nl + 1;

        size_t i = 0;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (i >= line.size()) continue;

        bool enabled = true;
        if (line[i] == '#') {
            enabled = false;
            ++i;
            while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        }

        /* Read IP token */
        size_t ip_start = i;
        while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '#') ++i;
        std::string ip = line.substr(ip_start, i - ip_start);
        /* Validate minimal IPv4/IPv6 shape so pure prose comments are ignored */
        bool looks_ip = (!ip.empty() && (ip.find('.') != std::string::npos || ip.find(':') != std::string::npos));
        if (!looks_ip) continue;
        for (char c : ip) {
            if (!std::isxdigit(static_cast<unsigned char>(c)) && c != '.' && c != ':') { looks_ip = false; break; }
        }
        if (!looks_ip) continue;

        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        size_t host_start = i;
        while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '#') ++i;
        std::string host = line.substr(host_start, i - host_start);
        if (host.empty()) continue;

        std::string comment;
        size_t hash = line.find('#', i);
        if (hash != std::string::npos) {
            comment = line.substr(hash + 1);
            while (!comment.empty() && (comment.front() == ' ' || comment.front() == '\t')) comment.erase(comment.begin());
        }
        out.push_back({enabled, std::move(ip), std::move(host), std::move(comment)});
    }
    return out;
}

std::string serialize_hosts_entries(const std::vector<HostsEntry>& entries) {
    std::string out = "# Managed by UltraShell v6.0 Hosts Editor\n";
    for (const auto& e : entries) {
        if (!e.enabled) out += "# ";
        out += e.ip;
        out += "\t";
        out += e.hostname;
        if (!e.comment.empty()) {
            out += " # ";
            out += e.comment;
        }
        out += "\n";
    }
    return out;
}

/* --- 4. IEEE CRC-32 & LAN Drop Protocol --- */

uint32_t crc32_compute(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);
        }
    }
    return ~crc;
}

std::vector<uint8_t> encode_landrop_packet(const LanDropPacket& pkt) {
    std::vector<uint8_t> buf;
    uint16_t slen = static_cast<uint16_t>(std::min<size_t>(pkt.sender_name.size(), 255));
    uint16_t ilen = static_cast<uint16_t>(std::min<size_t>(pkt.item_name.size(), 512));
    uint32_t plen = static_cast<uint32_t>(pkt.payload.size());
    uint32_t crc  = crc32_compute(pkt.payload.data(), pkt.payload.size());

    buf.reserve(18 + slen + ilen + plen);
    push_u32_le(buf, kLanDropMagic);
    buf.push_back(static_cast<uint8_t>(pkt.kind));
    buf.push_back(1); /* protocol version */
    push_u16_le(buf, slen);
    push_u16_le(buf, ilen);
    push_u32_le(buf, plen);
    push_u32_le(buf, crc);
    buf.insert(buf.end(), pkt.sender_name.begin(), pkt.sender_name.begin() + slen);
    buf.insert(buf.end(), pkt.item_name.begin(), pkt.item_name.begin() + ilen);
    buf.insert(buf.end(), pkt.payload.begin(), pkt.payload.end());
    return buf;
}

bool decode_landrop_packet(const uint8_t* data, size_t len, LanDropPacket& out_pkt) {
    if (!data || len < 18) return false;
    if (rd_u32_le(data) != kLanDropMagic) return false;
    out_pkt.kind = static_cast<LanDropKind>(data[4]);
    uint16_t slen = rd_u16_le(data + 6);
    uint16_t ilen = rd_u16_le(data + 8);
    uint32_t plen = rd_u32_le(data + 10);
    uint32_t crc  = rd_u32_le(data + 14);
    if (18ULL + slen + ilen + plen > len) return false;

    const uint8_t* p = data + 18;
    out_pkt.sender_name.assign(reinterpret_cast<const char*>(p), slen); p += slen;
    out_pkt.item_name.assign(reinterpret_cast<const char*>(p), ilen);   p += ilen;
    out_pkt.payload.assign(p, p + plen);
    if (crc32_compute(out_pkt.payload.data(), out_pkt.payload.size()) != crc) return false;
    return true;
}

/* --- 5. Open-Meteo Weather JSON Minimal Parser --- */

const char* wmo_weather_description(int code) {
    if (code == 0) return "Clear Sky";
    if (code <= 2) return "Partly Cloudy";
    if (code == 3) return "Overcast";
    if (code == 45 || code == 48) return "Foggy";
    if (code >= 51 && code <= 57) return "Drizzle";
    if (code >= 61 && code <= 67) return "Rain";
    if (code >= 71 && code <= 77) return "Snow";
    if (code >= 80 && code <= 82) return "Rain Showers";
    if (code >= 85 && code <= 86) return "Snow Showers";
    if (code >= 95) return "Thunderstorm";
    return "Cloudy";
}

bool parse_open_meteo_json(const std::string& json_text, const std::string& location_label, WeatherSnapshot& out) {
    out = WeatherSnapshot{};
    out.location = location_label;

    /* Look inside "current" or "current_weather" object */
    size_t cur = json_text.find("\"current\"");
    if (cur == std::string::npos) cur = json_text.find("\"current_weather\"");
    std::string sub = (cur == std::string::npos) ? json_text : json_text.substr(cur);

    double temp = 0.0, wind = 0.0, wcode = 0.0;
    bool has_t = extract_json_number(sub, "temperature_2m", temp) || extract_json_number(sub, "temperature", temp);
    if (!has_t) return false;
    extract_json_number(sub, "wind_speed_10m", wind) || extract_json_number(sub, "windspeed", wind);
    extract_json_number(sub, "weather_code", wcode) || extract_json_number(sub, "weathercode", wcode);

    out.valid = true;
    out.temp_c = temp;
    out.wind_kmh = wind;
    out.weather_code = static_cast<int>(wcode);
    out.condition = wmo_weather_description(out.weather_code);
    return true;
}

} // namespace openshell
