/*
 * UltraShell v6.0 — $MFT Superpowers Engine Implementation (Zero-Dep C++20)
 *
 * Strictly zero <sstream>, zero third-party dependencies, WinXP SP3 safe.
 */
#include "openshell/mft_superpowers.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace openshell {

namespace {

std::string to_lower_ascii(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    }
    return out;
}

std::string trim_ws(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

/* --- Recursive-Descent Arithmetic Parser --- */
class MathParser {
public:
    explicit MathParser(const std::string& expr) : s_(expr) {}
    bool parse(double& out) {
        pos_ = 0;
        ok_ = true;
        out = parse_expr();
        skip_ws();
        if (pos_ != s_.size()) ok_ = false;
        if (!std::isfinite(out)) ok_ = false;
        return ok_;
    }

private:
    const std::string& s_;
    size_t pos_ = 0;
    bool ok_ = true;

    void skip_ws() {
        while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) ++pos_;
    }

    char peek() { skip_ws(); return pos_ < s_.size() ? s_[pos_] : '\0'; }

    double parse_expr() {
        double v = parse_term();
        while (ok_) {
            char c = peek();
            if (c == '+') { ++pos_; v += parse_term(); }
            else if (c == '-') { ++pos_; v -= parse_term(); }
            else break;
        }
        return v;
    }

    double parse_term() {
        double v = parse_power();
        while (ok_) {
            char c = peek();
            if (c == '*') { ++pos_; v *= parse_power(); }
            else if (c == '/') {
                ++pos_;
                double d = parse_power();
                if (d == 0.0) { ok_ = false; return 0.0; }
                v /= d;
            } else if (c == '%') {
                ++pos_;
                double d = parse_power();
                if (d == 0.0) { ok_ = false; return 0.0; }
                v = std::fmod(v, d);
            } else break;
        }
        return v;
    }

    double parse_power() {
        double base = parse_unary();
        if (ok_ && peek() == '^') {
            ++pos_;
            double exp = parse_power();
            return std::pow(base, exp);
        }
        return base;
    }

    double parse_unary() {
        char c = peek();
        if (c == '+') { ++pos_; return parse_unary(); }
        if (c == '-') { ++pos_; return -parse_unary(); }
        return parse_primary();
    }

    double parse_primary() {
        char c = peek();
        if (c == '(') {
            ++pos_;
            double v = parse_expr();
            if (peek() == ')') ++pos_;
            else ok_ = false;
            return v;
        }
        if (std::isalpha(static_cast<unsigned char>(c))) {
            size_t start = pos_;
            while (pos_ < s_.size() && std::isalpha(static_cast<unsigned char>(s_[pos_]))) ++pos_;
            std::string fn = to_lower_ascii(s_.substr(start, pos_ - start));
            if (fn == "pi") return 3.14159265358979323846;
            if (fn == "e")  return 2.71828182845904523536;
            if (peek() != '(') { ok_ = false; return 0.0; }
            ++pos_;
            double arg = parse_expr();
            if (peek() == ')') ++pos_;
            else ok_ = false;
            if (fn == "sqrt") { if (arg < 0.0) { ok_ = false; return 0.0; } return std::sqrt(arg); }
            if (fn == "abs")  return std::fabs(arg);
            if (fn == "sin")  return std::sin(arg);
            if (fn == "cos")  return std::cos(arg);
            if (fn == "tan")  return std::tan(arg);
            if (fn == "log")  { if (arg <= 0.0) { ok_ = false; return 0.0; } return std::log10(arg); }
            if (fn == "ln")   { if (arg <= 0.0) { ok_ = false; return 0.0; } return std::log(arg); }
            if (fn == "floor") return std::floor(arg);
            if (fn == "ceil")  return std::ceil(arg);
            ok_ = false;
            return 0.0;
        }
        if (c == '0' && pos_ + 2 < s_.size() && (s_[pos_ + 1] == 'x' || s_[pos_ + 1] == 'X')) {
            char* endp = nullptr;
            unsigned long long hv = std::strtoull(s_.c_str() + pos_, &endp, 16);
            if (endp && endp > s_.c_str() + pos_ + 2) {
                pos_ = static_cast<size_t>(endp - s_.c_str());
                return static_cast<double>(hv);
            }
            ok_ = false;
            return 0.0;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.') {
            char* endp = nullptr;
            double v = std::strtod(s_.c_str() + pos_, &endp);
            if (endp && endp > s_.c_str() + pos_) {
                pos_ = static_cast<size_t>(endp - s_.c_str());
                return v;
            }
        }
        ok_ = false;
        return 0.0;
    }
};

std::string format_number(double v) {
    char buf[64];
    if (std::fabs(v - std::round(v)) < 1e-9 && std::fabs(v) < 1e15) {
        std::snprintf(buf, sizeof(buf), "%.0f", std::round(v));
    } else {
        std::snprintf(buf, sizeof(buf), "%.6f", v);
        char* dot = std::strchr(buf, '.');
        if (dot) {
            char* end = buf + std::strlen(buf) - 1;
            while (end > dot && *end == '0') *end-- = '\0';
            if (end == dot) *end = '\0';
        }
    }
    return buf;
}

bool try_unit_conversion(const std::string& raw, OmniEvalResult& out) {
    std::string low = to_lower_ascii(trim_ws(raw));
    if (!low.empty() && low[0] == '=') low = trim_ws(low.substr(1));

    size_t to_pos = low.find(" to ");
    size_t sep_len = 4;
    if (to_pos == std::string::npos) { to_pos = low.find(" in "); sep_len = 4; }
    if (to_pos == std::string::npos) return false;

    std::string left = trim_ws(low.substr(0, to_pos));
    std::string dst  = trim_ws(low.substr(to_pos + sep_len));
    if (left.empty() || dst.empty()) return false;

    char* endp = nullptr;
    double val = std::strtod(left.c_str(), &endp);
    if (!endp || endp == left.c_str()) return false;
    std::string src = trim_ws(std::string(endp));
    if (src.empty()) return false;

    /* Data storage (binary IEC / decimal common) */
    auto data_factor = [](const std::string& u) -> double {
        if (u == "b" || u == "byte" || u == "bytes") return 1.0;
        if (u == "kb" || u == "kib") return 1024.0;
        if (u == "mb" || u == "mib") return 1024.0 * 1024.0;
        if (u == "gb" || u == "gib") return 1024.0 * 1024.0 * 1024.0;
        if (u == "tb" || u == "tib") return 1024.0 * 1024.0 * 1024.0 * 1024.0;
        return 0.0;
    };
    double df1 = data_factor(src), df2 = data_factor(dst);
    if (df1 > 0.0 && df2 > 0.0) {
        double ans = (val * df1) / df2;
        out.kind = OmniResultKind::UnitConversion;
        out.title = format_number(ans) + " " + dst;
        out.subtitle = format_number(val) + " " + src + " -> " + dst + " (Press Enter to copy)";
        out.action_id = "copy:" + format_number(ans);
        return true;
    }

    /* Temperature */
    auto is_temp = [](const std::string& u) { return u == "c" || u == "f" || u == "k"; };
    if (is_temp(src) && is_temp(dst)) {
        double c = val;
        if (src == "f") c = (val - 32.0) * 5.0 / 9.0;
        else if (src == "k") c = val - 273.15;
        double ans = c;
        if (dst == "f") ans = c * 9.0 / 5.0 + 32.0;
        else if (dst == "k") ans = c + 273.15;
        out.kind = OmniResultKind::UnitConversion;
        out.title = format_number(ans) + " " + dst;
        out.subtitle = "Temperature conversion (Press Enter to copy)";
        out.action_id = "copy:" + format_number(ans);
        return true;
    }

    /* Length */
    auto len_m = [](const std::string& u) -> double {
        if (u == "mm") return 0.001;
        if (u == "cm") return 0.01;
        if (u == "m")  return 1.0;
        if (u == "km") return 1000.0;
        if (u == "in" || u == "inch") return 0.0254;
        if (u == "ft" || u == "feet") return 0.3048;
        if (u == "mi" || u == "mile" || u == "miles") return 1609.344;
        if (u == "px") return 0.0254 / 96.0;
        return 0.0;
    };
    double lf1 = len_m(src), lf2 = len_m(dst);
    if (lf1 > 0.0 && lf2 > 0.0) {
        double ans = (val * lf1) / lf2;
        out.kind = OmniResultKind::UnitConversion;
        out.title = format_number(ans) + " " + dst;
        out.subtitle = format_number(val) + " " + src + " -> " + dst + " (Press Enter to copy)";
        out.action_id = "copy:" + format_number(ans);
        return true;
    }

    /* Mass */
    auto mass_kg = [](const std::string& u) -> double {
        if (u == "g")  return 0.001;
        if (u == "kg") return 1.0;
        if (u == "lb" || u == "lbs") return 0.45359237;
        if (u == "oz") return 0.028349523125;
        return 0.0;
    };
    double mf1 = mass_kg(src), mf2 = mass_kg(dst);
    if (mf1 > 0.0 && mf2 > 0.0) {
        double ans = (val * mf1) / mf2;
        out.kind = OmniResultKind::UnitConversion;
        out.title = format_number(ans) + " " + dst;
        out.subtitle = format_number(val) + " " + src + " -> " + dst + " (Press Enter to copy)";
        out.action_id = "copy:" + format_number(ans);
        return true;
    }
    return false;
}

std::string url_encode(const std::string& s) {
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else if (c == ' ') {
            out.push_back('+');
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0xF]);
            out.push_back(kHex[c & 0xF]);
        }
    }
    return out;
}

/* --- Pure-C++20 SHA-256 (FIPS 180-4) --- */
struct Sha256Ctx {
    uint32_t state[8];
    uint64_t bitlen = 0;
    uint8_t  buf[64];
    size_t   buflen = 0;

    static inline uint32_t rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }

    void init() {
        state[0] = 0x6a09e667U; state[1] = 0xbb67ae85U;
        state[2] = 0x3c6ef372U; state[3] = 0xa54ff53aU;
        state[4] = 0x510e527fU; state[5] = 0x9b05688cU;
        state[6] = 0x1f83d9abU; state[7] = 0x5be0cd19U;
        bitlen = 0;
        buflen = 0;
    }

    void transform(const uint8_t block[64]) {
        static const uint32_t k[64] = {
            0x428a2f98U,0x71374491U,0xb5c0fbcfU,0xe9b5dba5U,0x3956c25bU,0x59f111f1U,0x923f82a4U,0xab1c5ed5U,
            0xd807aa98U,0x12835b01U,0x243185beU,0x550c7dc3U,0x72be5d74U,0x80deb1feU,0x9bdc06a7U,0xc19bf174U,
            0xe49b69c1U,0xefbe4786U,0x0fc19dc6U,0x240ca1ccU,0x2de92c6fU,0x4a7484aaU,0x5cb0a9dcU,0x76f988daU,
            0x983e5152U,0xa831c66dU,0xb00327c8U,0xbf597fc7U,0xc6e00bf3U,0xd5a79147U,0x06ca6351U,0x14292967U,
            0x27b70a85U,0x2e1b2138U,0x4d2c6dfcU,0x53380d13U,0x650a7354U,0x766a0abbU,0x81c2c92eU,0x92722c85U,
            0xa2bfe8a1U,0xa81a664bU,0xc24b8b70U,0xc76c51a3U,0xd192e819U,0xd6990624U,0xf40e3585U,0x106aa070U,
            0x19a4c116U,0x1e376c08U,0x2748774cU,0x34b0bcb5U,0x391c0cb3U,0x4ed8aa4aU,0x5b9cca4fU,0x682e6ff3U,
            0x748f82eeU,0x78a5636fU,0x84c87814U,0x8cc70208U,0x90befffaU,0xa4506cebU,0xbef9a3f7U,0xc67178f2U
        };
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
                   (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
                   static_cast<uint32_t>(block[i * 4 + 3]);
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
        uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t temp1 = h + S1 + ch + k[i] + w[i];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t temp2 = S0 + maj;
            h = g; g = f; f = e; e = d + temp1;
            d = c; c = b; b = a; a = temp1 + temp2;
        }
        state[0] += a; state[1] += b; state[2] += c; state[3] += d;
        state[4] += e; state[5] += f; state[6] += g; state[7] += h;
    }

    void update(const uint8_t* data, size_t len) {
        for (size_t i = 0; i < len; ++i) {
            buf[buflen++] = data[i];
            if (buflen == 64) {
                transform(buf);
                bitlen += 512;
                buflen = 0;
            }
        }
    }

    std::string final_hex() {
        bitlen += static_cast<uint64_t>(buflen) * 8ULL;
        buf[buflen++] = 0x80;
        if (buflen > 56) {
            while (buflen < 64) buf[buflen++] = 0;
            transform(buf);
            buflen = 0;
        }
        while (buflen < 56) buf[buflen++] = 0;
        for (int i = 7; i >= 0; --i) {
            buf[buflen++] = static_cast<uint8_t>((bitlen >> (i * 8)) & 0xFFU);
        }
        transform(buf);
        static const char* kHex = "0123456789abcdef";
        std::string out(64, '0');
        for (int i = 0; i < 8; ++i) {
            for (int j = 0; j < 8; ++j) {
                out[static_cast<size_t>(i * 8 + j)] = kHex[(state[i] >> ((7 - j) * 4)) & 0xFU];
            }
        }
        return out;
    }
};

/* Binary space partitioning treemap layout (clean, fast, balanced aspect ratios) */
void layout_treemap_slice(
    std::vector<TreemapNode>& nodes,
    size_t start,
    size_t end,
    int32_t x,
    int32_t y,
    int32_t w,
    int32_t h) {
    if (start >= end || w <= 0 || h <= 0) return;
    if (end - start == 1) {
        nodes[start].x = x;
        nodes[start].y = y;
        nodes[start].w = w;
        nodes[start].h = h;
        return;
    }
    uint64_t total = 0;
    for (size_t i = start; i < end; ++i) total += std::max<uint64_t>(1, nodes[i].bytes);

    uint64_t half = total / 2;
    uint64_t acc = 0;
    size_t mid = start;
    while (mid + 1 < end && acc + std::max<uint64_t>(1, nodes[mid].bytes) <= half) {
        acc += std::max<uint64_t>(1, nodes[mid].bytes);
        ++mid;
    }
    if (mid == start) {
        acc = std::max<uint64_t>(1, nodes[start].bytes);
        mid = start + 1;
    }
    double ratio = static_cast<double>(acc) / static_cast<double>(total);
    if (w >= h) {
        int32_t w1 = std::max<int32_t>(1, static_cast<int32_t>(std::round(w * ratio)));
        if (w1 >= w) w1 = std::max<int32_t>(1, w - 1);
        layout_treemap_slice(nodes, start, mid, x, y, w1, h);
        layout_treemap_slice(nodes, mid, end, x + w1, y, w - w1, h);
    } else {
        int32_t h1 = std::max<int32_t>(1, static_cast<int32_t>(std::round(h * ratio)));
        if (h1 >= h) h1 = std::max<int32_t>(1, h - 1);
        layout_treemap_slice(nodes, start, mid, x, y, w, h1);
        layout_treemap_slice(nodes, mid, end, x, y + h1, w, h - h1);
    }
}

} // namespace

std::vector<OmniEvalResult> list_omni_commands(const std::string& filter) {
    struct CmdSpec { const char* id; const char* title; const char* sub; };
    static const CmdSpec kCmds[] = {
        {"cmd:storage",       "> storage",          "Open Instant NTFS $MFT Disk Space Treemap (Storage Radar)"},
        {"cmd:dupes",         "> dupes",            "Find Duplicate Files via $MFT Size + SHA-256"},
        {"cmd:clipboard",     "> clipboard",        "Open Clipboard History Manager (Ctrl+Shift+V)"},
        {"cmd:ultrakill",     "> kill / ultrakill", "Open UltraKill Process Radar (TrustedInstaller Kill / Suspend)"},
        {"cmd:snip",          "> snip",             "Quick Screenshot + Annotate + Pin Region to Desktop (Ctrl+Shift+S)"},
        {"cmd:rename",        "> rename",           "Open PowerRename Bulk File Renamer"},
        {"cmd:hosts",         "> hosts",            "Open Windows Hosts File Editor"},
        {"cmd:landrop",       "> landrop",          "Open LAN Local File & Clipboard Drop"},
        {"cmd:quicksettings", "> quicksettings",    "Open Quick Settings Flyout (Volume, Network, Power, Night Light)"},
        {"cmd:taskview",      "> taskview",         "Open Virtual Desktops & Live Window Task View (Ctrl+Shift+Tab)"},
        {"cmd:dashboard",     "> dashboard",        "Open Tesla / OpenDeck Macro Dashboard"},
        {"cmd:powertoys",     "> powertoys",        "Open UltraShell PowerToys Suite Hub"},
        {"cmd:export",        "> export",           "Backup UltraShell Configs to Portable .uspack ZIP"},
        {"cmd:import",        "> import",           "Restore UltraShell Configs from .uspack ZIP"},
        {"cmd:mode:work",     "> mode work",        "Apply Work Mode Workspace Profile"},
        {"cmd:mode:gaming",   "> mode gaming",      "Apply Gaming Mode (Fullscreen Auto-Hide + Minimal Widgets)"},
        {"cmd:mode:win95",    "> mode win95",       "Apply Windows 95 Classic Full-Shell Preset"},
        {"cmd:mode:xp",       "> mode xp",          "Apply Windows XP Luna Full-Shell Preset"},
        {"cmd:mode:win7",     "> mode win7",        "Apply Windows 7 Aero Glass Full-Shell Preset"},
        {"cmd:mode:win8",     "> mode win8",        "Apply Windows 8 Metro Live Tiles Preset"},
        {"cmd:mode:win11",    "> mode win11",       "Apply Windows 11 Fluent Full-Shell Preset"},
        {"cmd:mode:cyberpunk","> mode cyberpunk",   "Apply Cyberpunk HUD + Matrix Wallpaper Preset"},
        {"cmd:flushdns",      "> flushdns",         "Flush Windows DNS Resolver Cache (ipconfig /flushdns)"},
        {"cmd:restart_exp",   "> restart explorer", "Restart Windows Explorer cleanly"},
        {"cmd:power",         "> power",            "Open XP Turn Off Computer, Advanced Startup & Direct Motherboard Dialog"},
        {"cmd:uefi",          "> uefi / bios",      "Reboot straight into Motherboard UEFI / BIOS Firmware Setup"},
        {"cmd:recovery",      "> recovery / winre", "Reboot to Windows Advanced Startup / WinRE Recovery"},
        {"cmd:safemode",      "> safemode",         "Reboot into Windows Safe Mode (bcdedit safeboot minimal)"},
        {"cmd:emergency",     "> emergency",        "Open Direct Motherboard Emergency Power (ACPI S5 / FADT 0xCF9)"},
        {"cmd:lock",          "> lock",             "Lock Workstation"},
        {"cmd:sleep",         "> sleep",            "Put System to Sleep"},
        {"cmd:settings",      "> settings",         "Open UltraShell Dark Settings Window"},
    };
    std::string fl = to_lower_ascii(trim_ws(filter));
    if (!fl.empty() && fl[0] == '>') fl = trim_ws(fl.substr(1));

    std::vector<OmniEvalResult> out;
    for (const auto& c : kCmds) {
        std::string hay = to_lower_ascii(std::string(c.title) + " " + c.sub);
        if (fl.empty() || hay.find(fl) != std::string::npos) {
            out.push_back({OmniResultKind::ShellCommand, c.title, c.sub, c.id, 0x38BDF8U});
        }
    }
    return out;
}

OmniEvalResult evaluate_omni_query(const std::string& raw_query) {
    OmniEvalResult res;
    std::string q = trim_ws(raw_query);
    if (q.empty()) return res;

    /* 1. Shell command (`> ...`) */
    if (q[0] == '>') {
        auto cmds = list_omni_commands(q);
        if (!cmds.empty()) return cmds[0];
        return res;
    }

    /* 2. Web bangs (`!gh`, `!yt`, `!g`, `!ddg`, `!w`, `!so`) */
    if (q[0] == '!' && q.size() >= 3) {
        size_t sp = q.find(' ');
        std::string bang = to_lower_ascii(sp == std::string::npos ? q.substr(1) : q.substr(1, sp - 1));
        std::string term = sp == std::string::npos ? "" : trim_ws(q.substr(sp + 1));
        std::string url;
        std::string site;
        if (bang == "gh" || bang == "github") { site = "GitHub"; url = "https://github.com/search?q=" + url_encode(term); }
        else if (bang == "yt" || bang == "youtube") { site = "YouTube"; url = "https://www.youtube.com/results?search_query=" + url_encode(term); }
        else if (bang == "g" || bang == "google") { site = "Google"; url = "https://www.google.com/search?q=" + url_encode(term); }
        else if (bang == "ddg") { site = "DuckDuckGo"; url = "https://duckduckgo.com/?q=" + url_encode(term); }
        else if (bang == "w" || bang == "wiki") { site = "Wikipedia"; url = "https://en.wikipedia.org/w/index.php?search=" + url_encode(term); }
        else if (bang == "so") { site = "Stack Overflow"; url = "https://stackoverflow.com/search?q=" + url_encode(term); }
        if (!url.empty()) {
            res.kind = OmniResultKind::WebBang;
            res.title = "Search " + site + (term.empty() ? "" : (": " + term));
            res.subtitle = url;
            res.action_id = "url:" + url;
            return res;
        }
    }

    /* 3. Hex color preview (`#RRGGBB` or `#RGB`) */
    if (q[0] == '#' && (q.size() == 7 || q.size() == 4)) {
        bool hex_ok = true;
        for (size_t i = 1; i < q.size(); ++i) {
            if (!std::isxdigit(static_cast<unsigned char>(q[i]))) { hex_ok = false; break; }
        }
        if (hex_ok) {
            uint32_t rgb = 0;
            if (q.size() == 7) {
                rgb = static_cast<uint32_t>(std::strtoul(q.c_str() + 1, nullptr, 16));
            } else {
                uint32_t r = static_cast<uint32_t>(std::strtoul(q.substr(1, 1).c_str(), nullptr, 16)) * 17U;
                uint32_t g = static_cast<uint32_t>(std::strtoul(q.substr(2, 1).c_str(), nullptr, 16)) * 17U;
                uint32_t b = static_cast<uint32_t>(std::strtoul(q.substr(3, 1).c_str(), nullptr, 16)) * 17U;
                rgb = (r << 16) | (g << 8) | b;
            }
            char sub[96];
            std::snprintf(sub, sizeof(sub), "RGB(%u, %u, %u)  |  0x%06X  (Press Enter to copy)",
                (rgb >> 16) & 0xFFU, (rgb >> 8) & 0xFFU, rgb & 0xFFU, rgb);
            res.kind = OmniResultKind::ColorPreview;
            res.title = "Color Swatch " + q;
            res.subtitle = sub;
            res.action_id = "copy:" + q;
            res.color_rgb = rgb;
            return res;
        }
    }

    /* 4. Unit conversion (`64gb to mb`, `100 f to c`, `10 km in mi`) */
    if (try_unit_conversion(q, res)) return res;

    /* 5. Arithmetic expression (explicit `=...` or containing math operator/hex/fn) */
    bool explicit_math = (q[0] == '=');
    std::string expr = explicit_math ? trim_ws(q.substr(1)) : q;
    bool has_math_cue = explicit_math ||
        (expr.find_first_of("+-*/^%()") != std::string::npos) ||
        (expr.size() > 2 && expr[0] == '0' && (expr[1] == 'x' || expr[1] == 'X'));
    if (has_math_cue && !expr.empty()) {
        MathParser mp(expr);
        double ans = 0.0;
        if (mp.parse(ans)) {
            std::string formatted = format_number(ans);
            res.kind = OmniResultKind::MathAnswer;
            res.title = "= " + formatted;
            if (std::fabs(ans - std::round(ans)) < 1e-9 && ans >= 0.0 && ans <= 4294967295.0) {
                char hb[64];
                std::snprintf(hb, sizeof(hb), "Hex: 0x%llX  |  Press Enter to copy %s",
                    static_cast<unsigned long long>(std::llround(ans)), formatted.c_str());
                res.subtitle = hb;
            } else {
                res.subtitle = "Calculator result (Press Enter to copy)";
            }
            res.action_id = "copy:" + formatted;
            return res;
        }
    }

    return res;
}

StorageSummary compute_storage_treemap(
    const MftIndex& index,
    const std::string& root_prefix,
    int32_t viewport_w,
    int32_t viewport_h,
    size_t max_nodes) {
    uint64_t t0 = monotonic_us();
    StorageSummary out;

    std::string pref = root_prefix;
    while (!pref.empty() && (pref.back() == '\\' || pref.back() == '/')) pref.pop_back();
    std::string pref_low = to_lower_ascii(pref);

    struct Agg {
        std::string name;
        std::string full_path;
        uint64_t bytes = 0;
        uint64_t count = 0;
        bool is_dir = false;
    };
    std::unordered_map<std::string, Agg> buckets;
    std::vector<TreemapNode> big_files;

    {
        ScopedLock lk(index.mutex());
        const auto& recs = index.records();
        for (uint32_t ri = 0; ri < static_cast<uint32_t>(recs.size()); ++ri) {
            const auto& r = recs[ri];
            if (!r.alive()) continue;
            if (r.is_directory()) { out.total_dirs++; continue; }
            std::string fp = index.build_full_path(ri);
            if (!pref_low.empty()) {
                std::string fpl = to_lower_ascii(fp);
                if (fpl.size() < pref_low.size() || fpl.compare(0, pref_low.size(), pref_low) != 0) continue;
                if (fpl.size() > pref_low.size() && fpl[pref_low.size()] != '\\' && fpl[pref_low.size()] != '/') continue;
            }

            out.total_files++;
            out.total_bytes += r.file_size;

            if (r.file_size > 0) {
                TreemapNode fn;
                fn.name.assign(index.name_at(r.name_offset), r.name_len);
                fn.full_path = fp;
                fn.bytes = r.file_size;
                fn.file_count = 1;
                fn.is_dir = false;
                big_files.push_back(std::move(fn));
            }

            /* Aggregate into immediate child folder/file under root_prefix */
            size_t start_off = pref.empty() ? 0 : pref.size();
            while (start_off < fp.size() && (fp[start_off] == '\\' || fp[start_off] == '/')) ++start_off;
            if (start_off >= fp.size()) continue;
            size_t next_sep = fp.find_first_of("\\/", start_off);
            std::string child_name = (next_sep == std::string::npos)
                ? fp.substr(start_off)
                : fp.substr(start_off, next_sep - start_off);
            std::string child_full = (next_sep == std::string::npos) ? fp : fp.substr(0, next_sep);
            std::string key = to_lower_ascii(child_full);
            auto& agg = buckets[key];
            if (agg.name.empty()) {
                agg.name = child_name;
                agg.full_path = child_full;
                agg.is_dir = (next_sep != std::string::npos);
            }
            agg.bytes += r.file_size;
            agg.count++;
        }
    }

    static const uint32_t kPalette[] = {
        0x2563EBU, 0x0EA5E9U, 0x10B981U, 0x8B5CF6U, 0xF59E0BU,
        0xEC4899U, 0x06B6D4U, 0x6366F1U, 0xEF4444U, 0x14B8A6U
    };

    out.nodes.reserve(buckets.size());
    for (auto& kv : buckets) {
        TreemapNode n;
        n.name = std::move(kv.second.name);
        n.full_path = std::move(kv.second.full_path);
        n.bytes = kv.second.bytes;
        n.file_count = kv.second.count;
        n.is_dir = kv.second.is_dir;
        out.nodes.push_back(std::move(n));
    }
    std::sort(out.nodes.begin(), out.nodes.end(),
        [](const TreemapNode& a, const TreemapNode& b) { return a.bytes > b.bytes; });
    if (out.nodes.size() > max_nodes) {
        uint64_t rest_b = 0, rest_c = 0;
        for (size_t i = max_nodes - 1; i < out.nodes.size(); ++i) {
            rest_b += out.nodes[i].bytes;
            rest_c += out.nodes[i].file_count;
        }
        out.nodes.resize(max_nodes);
        out.nodes.back().name = "(Other)";
        out.nodes.back().full_path = pref;
        out.nodes.back().bytes = rest_b;
        out.nodes.back().file_count = rest_c;
        out.nodes.back().is_dir = true;
    }
    for (size_t i = 0; i < out.nodes.size(); ++i) {
        out.nodes[i].color_rgb = kPalette[i % (sizeof(kPalette) / sizeof(kPalette[0]))];
    }
    if (!out.nodes.empty() && viewport_w > 0 && viewport_h > 0) {
        layout_treemap_slice(out.nodes, 0, out.nodes.size(), 0, 0, viewport_w, viewport_h);
    }

    std::sort(big_files.begin(), big_files.end(),
        [](const TreemapNode& a, const TreemapNode& b) { return a.bytes > b.bytes; });
    if (big_files.size() > 25) big_files.resize(25);
    out.top_files = std::move(big_files);

    out.elapsed_us = monotonic_us() - t0;
    return out;
}

std::string sha256_bytes(const uint8_t* data, size_t len) {
    Sha256Ctx ctx;
    ctx.init();
    if (data && len > 0) ctx.update(data, len);
    return ctx.final_hex();
}

std::string sha256_file(const std::string& path, bool* out_ok) {
    if (out_ok) *out_ok = false;
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return {};
    Sha256Ctx ctx;
    ctx.init();
    uint8_t buf[16384];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), fp)) > 0) {
        ctx.update(buf, n);
    }
    std::fclose(fp);
    if (out_ok) *out_ok = true;
    return ctx.final_hex();
}

std::vector<DuplicateGroup> find_duplicate_files(
    const MftIndex& index,
    uint64_t min_bytes,
    bool verify_sha256_on_disk,
    size_t max_groups) {
    std::unordered_map<uint64_t, std::vector<std::string>> by_size;
    {
        ScopedLock lk(index.mutex());
        const auto& recs = index.records();
        for (uint32_t ri = 0; ri < static_cast<uint32_t>(recs.size()); ++ri) {
            const auto& r = recs[ri];
            if (!r.alive() || r.is_directory() || r.file_size < min_bytes) continue;
            by_size[r.file_size].push_back(index.build_full_path(ri));
        }
    }

    std::vector<DuplicateGroup> out;
    for (auto& kv : by_size) {
        if (kv.second.size() < 2) continue;
        if (!verify_sha256_on_disk) {
            DuplicateGroup g;
            g.file_size = kv.first;
            g.paths = std::move(kv.second);
            out.push_back(std::move(g));
        } else {
            std::unordered_map<std::string, std::vector<std::string>> by_hash;
            for (const auto& p : kv.second) {
                bool ok = false;
                std::string h = sha256_file(p, &ok);
                if (ok) by_hash[h].push_back(p);
            }
            for (auto& hk : by_hash) {
                if (hk.second.size() < 2) continue;
                DuplicateGroup g;
                g.file_size = kv.first;
                g.sha256_hex = hk.first;
                g.paths = std::move(hk.second);
                out.push_back(std::move(g));
            }
        }
    }

    std::sort(out.begin(), out.end(),
        [](const DuplicateGroup& a, const DuplicateGroup& b) { return a.wasted_bytes() > b.wasted_bytes(); });
    if (out.size() > max_groups) out.resize(max_groups);
    return out;
}

void FileActivityLog::push(FileActivityKind kind, const std::string& path, uint64_t size_bytes, uint64_t ts_ms) {
    if (path.empty()) return;
    if (events_.size() >= capacity_) {
        events_.erase(events_.begin());
    }
    events_.push_back({ts_ms ? ts_ms : (monotonic_us() / 1000ULL), kind, path, size_bytes});
}

std::vector<FileActivityEvent> FileActivityLog::recent(size_t max_items) const {
    std::vector<FileActivityEvent> out;
    if (events_.empty()) return out;
    size_t n = std::min(max_items, events_.size());
    out.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        out.push_back(events_[events_.size() - 1 - i]);
    }
    return out;
}

const char* file_activity_kind_name(FileActivityKind k) {
    switch (k) {
        case FileActivityKind::Created:  return "ADD";
        case FileActivityKind::Modified: return "MOD";
        case FileActivityKind::Renamed:  return "REN";
        case FileActivityKind::Deleted:  return "DEL";
    }
    return "MOD";
}

std::string format_bytes_human(uint64_t bytes) {
    char buf[48];
    if (bytes >= (1ULL << 40))      std::snprintf(buf, sizeof(buf), "%.2f TB", static_cast<double>(bytes) / static_cast<double>(1ULL << 40));
    else if (bytes >= (1ULL << 30)) std::snprintf(buf, sizeof(buf), "%.2f GB", static_cast<double>(bytes) / static_cast<double>(1ULL << 30));
    else if (bytes >= (1ULL << 20)) std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / static_cast<double>(1ULL << 20));
    else if (bytes >= (1ULL << 10)) std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    else                            std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    return buf;
}

} // namespace openshell
