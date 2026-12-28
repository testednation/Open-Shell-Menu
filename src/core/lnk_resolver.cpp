/*
 * UltraShell Zero-Dependency Reimplementation
 * Pure-C++20 MS-SHLLINK (.lnk) Binary Parser (Zero COM / Zero External Deps)
 *
 * Implements the [MS-SHLLINK] Shell Link Binary File Format specification:
 *  - ShellLinkHeader (76 bytes, magic HeaderSize=0x4C, CLSID 00021401-0000-0000-C000-000000000046)
 *  - Optional LinkTargetIDList (HasLinkTargetIDList = 0x01)
 *  - Optional LinkInfo (HasLinkInfo = 0x02): LocalBasePath + CommonPathSuffix (ANSI & Unicode)
 *  - Optional StringData fallback (RelativePath / WorkingDir)
 */
#include "openshell/lnk_resolver.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <vector>

namespace openshell {

namespace {

inline uint16_t rd_u16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

inline uint32_t rd_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

std::string utf16le_to_utf8(const uint8_t* p, size_t max_bytes) {
    std::string out;
    for (size_t i = 0; i + 1 < max_bytes; i += 2) {
        uint16_t ch = rd_u16(p + i);
        if (ch == 0) break;
        if (ch < 0x80) {
            out.push_back(static_cast<char>(ch));
        } else if (ch < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (ch >> 6)));
            out.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xE0 | (ch >> 12)));
            out.push_back(static_cast<char>(0x80 | ((ch >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
        }
    }
    return out;
}

std::string read_cstr(const uint8_t* p, size_t max_bytes) {
    size_t n = 0;
    while (n < max_bytes && p[n] != 0) ++n;
    return std::string(reinterpret_cast<const char*>(p), n);
}

std::string join_path(const std::string& base, const std::string& suffix) {
    if (suffix.empty()) return base;
    if (base.empty()) return suffix;
    if (base.back() == '\\' || base.back() == '/' || suffix.front() == '\\' || suffix.front() == '/') {
        return base + suffix;
    }
    return base + "\\" + suffix;
}

bool ends_with_lnk(const std::string& p) {
    if (p.size() < 4) return false;
    size_t n = p.size();
    return p[n - 4] == '.' &&
           std::tolower(static_cast<unsigned char>(p[n - 3])) == 'l' &&
           std::tolower(static_cast<unsigned char>(p[n - 2])) == 'n' &&
           std::tolower(static_cast<unsigned char>(p[n - 1])) == 'k';
}

} // namespace

bool resolve_lnk_bytes(const uint8_t* data, size_t len, std::string& out_target_path) {
    out_target_path.clear();
    if (!data || len < 76) return false;

    /* Validate MS-SHLLINK HeaderSize (0x0000004C) and LinkCLSID */
    if (rd_u32(data) != 0x0000004CU) return false;
    static const uint8_t kLinkClsid[16] = {
        0x01, 0x14, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46
    };
    if (std::memcmp(data + 4, kLinkClsid, 16) != 0) return false;

    const uint32_t link_flags = rd_u32(data + 20);
    constexpr uint32_t kHasLinkTargetIDList = 0x00000001U;
    constexpr uint32_t kHasLinkInfo         = 0x00000002U;
    constexpr uint32_t kHasName             = 0x00000004U;
    constexpr uint32_t kHasRelativePath     = 0x00000008U;
    constexpr uint32_t kHasWorkingDir       = 0x00000010U;
    constexpr uint32_t kIsUnicode           = 0x00000080U;

    size_t off = 76;

    /* 1. Skip optional LinkTargetIDList */
    if (link_flags & kHasLinkTargetIDList) {
        if (off + 2 > len) return false;
        uint16_t idlist_size = rd_u16(data + off);
        off += 2 + idlist_size;
        if (off > len) return false;
    }

    /* 2. Parse optional LinkInfo structure */
    if (link_flags & kHasLinkInfo) {
        if (off + 28 > len) return false;
        uint32_t li_size     = rd_u32(data + off);
        uint32_t li_hdr_size = rd_u32(data + off + 4);
        uint32_t li_flags    = rd_u32(data + off + 8);
        if (li_size < 28 || off + li_size > len) return false;

        constexpr uint32_t kVolumeIDAndLocalBasePath = 0x00000001U;
        if (li_flags & kVolumeIDAndLocalBasePath) {
            /* Prefer Unicode offsets when LinkInfoHeaderSize >= 0x24 */
            if (li_hdr_size >= 0x24U && off + 36 <= len) {
                uint32_t u_base_off = rd_u32(data + off + 28);
                uint32_t u_suf_off  = rd_u32(data + off + 32);
                if (u_base_off > 0 && u_base_off < li_size) {
                    std::string base = utf16le_to_utf8(data + off + u_base_off, li_size - u_base_off);
                    std::string suf;
                    if (u_suf_off > 0 && u_suf_off < li_size) {
                        suf = utf16le_to_utf8(data + off + u_suf_off, li_size - u_suf_off);
                    }
                    out_target_path = join_path(base, suf);
                }
            }
            /* Standard ANSI LocalBasePath + CommonPathSuffix */
            if (out_target_path.empty()) {
                uint32_t base_off = rd_u32(data + off + 16);
                uint32_t suf_off  = rd_u32(data + off + 24);
                if (base_off > 0 && base_off < li_size) {
                    std::string base = read_cstr(data + off + base_off, li_size - base_off);
                    std::string suf;
                    if (suf_off > 0 && suf_off < li_size) {
                        suf = read_cstr(data + off + suf_off, li_size - suf_off);
                    }
                    out_target_path = join_path(base, suf);
                }
            }
        }
        off += li_size;
    }

    if (!out_target_path.empty()) return true;

    /* 3. Fallback: scan StringData (Name, RelativePath, WorkingDir) */
    auto read_counted_str = [&](std::string& dst) -> bool {
        if (off + 2 > len) return false;
        uint16_t chars = rd_u16(data + off);
        off += 2;
        if (link_flags & kIsUnicode) {
            size_t bytes = static_cast<size_t>(chars) * 2;
            if (off + bytes > len) return false;
            dst = utf16le_to_utf8(data + off, bytes);
            off += bytes;
        } else {
            if (off + chars > len) return false;
            dst.assign(reinterpret_cast<const char*>(data + off), chars);
            off += chars;
        }
        return true;
    };

    std::string tmp, rel_path, work_dir;
    if (link_flags & kHasName) {
        if (!read_counted_str(tmp)) return false;
    }
    if (link_flags & kHasRelativePath) {
        if (!read_counted_str(rel_path)) return false;
    }
    if (link_flags & kHasWorkingDir) {
        if (!read_counted_str(work_dir)) return false;
    }

    if (!rel_path.empty()) {
        out_target_path = (!work_dir.empty() && rel_path.find(':') == std::string::npos)
            ? join_path(work_dir, rel_path)
            : rel_path;
        return true;
    }
    return false;
}

bool resolve_lnk_file(const std::string& lnk_path, std::string& out_target_path) {
    out_target_path.clear();
    if (!ends_with_lnk(lnk_path)) return false;
    FILE* fp = std::fopen(lnk_path.c_str(), "rb");
    if (!fp) return false;
    std::fseek(fp, 0, SEEK_END);
    long sz = std::ftell(fp);
    if (sz < 76 || sz > 2 * 1024 * 1024) {
        std::fclose(fp);
        return false;
    }
    std::fseek(fp, 0, SEEK_SET);
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    size_t got = std::fread(buf.data(), 1, buf.size(), fp);
    std::fclose(fp);
    if (got != buf.size()) return false;
    return resolve_lnk_bytes(buf.data(), buf.size(), out_target_path);
}

std::string resolve_shortcut_or_self(const std::string& path) {
    std::string resolved;
    if (resolve_lnk_file(path, resolved) && !resolved.empty()) {
        return resolved;
    }
    return path;
}

} // namespace openshell
