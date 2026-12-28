/*
 * UltraShell Zero-Dependency Reimplementation
 * Pure C++20 RSS 2.0 & Atom 1.0 Parser, Cache & Dynamic WinHTTP Fetcher
 */
#include "openshell/rss_feed.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

namespace openshell {

namespace {

std::string lower_ascii(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string trim_ws(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

/* Strip <![CDATA[ ... ]]> wrapper if present */
std::string unwrap_cdata(const std::string& s) {
    std::string t = trim_ws(s);
    const std::string start = "<![CDATA[";
    const std::string end = "]]>";
    if (t.rfind(start, 0) == 0) {
        size_t epos = t.rfind(end);
        if (epos != std::string::npos && epos >= start.size()) {
            return t.substr(start.size(), epos - start.size());
        }
    }
    return t;
}

void append_utf8_cp(std::string& out, uint32_t cp) {
    if (cp < 0x80U) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800U) {
        out.push_back(static_cast<char>(0xC0U | (cp >> 6)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp < 0x10000U) {
        out.push_back(static_cast<char>(0xE0U | (cp >> 12)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp <= 0x10FFFFU) {
        out.push_back(static_cast<char>(0xF0U | (cp >> 18)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 12) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    }
}

std::string unescape_xml_entities(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '&') {
            size_t semi = in.find(';', i + 1);
            if (semi != std::string::npos && semi - i <= 10) {
                std::string ent = in.substr(i + 1, semi - i - 1);
                if (ent == "amp")       { out.push_back('&'); i = semi; continue; }
                if (ent == "lt")        { out.push_back('<'); i = semi; continue; }
                if (ent == "gt")        { out.push_back('>'); i = semi; continue; }
                if (ent == "quot")      { out.push_back('"'); i = semi; continue; }
                if (ent == "apos")      { out.push_back('\''); i = semi; continue; }
                if (ent == "nbsp")      { out.push_back(' '); i = semi; continue; }
                if (ent.size() >= 2 && ent[0] == '#') {
                    unsigned long cp = 0;
                    if (ent[1] == 'x' || ent[1] == 'X') {
                        cp = std::strtoul(ent.c_str() + 2, nullptr, 16);
                    } else {
                        cp = std::strtoul(ent.c_str() + 1, nullptr, 10);
                    }
                    if (cp > 0 && cp <= 0x10FFFFUL) {
                        append_utf8_cp(out, static_cast<uint32_t>(cp));
                        i = semi;
                        continue;
                    }
                }
            }
        }
        out.push_back(in[i]);
    }
    return out;
}

/* Extract inner content of the first <tag ...>...</tag> within [start, end) */
bool extract_tag_inner(
    const std::string& xml,
    const std::string& xml_lower,
    const std::string& tag_lower,
    size_t search_from,
    size_t search_end,
    std::string& out_inner,
    size_t* out_next_pos = nullptr)
{
    std::string open_pat = "<" + tag_lower;
    std::string close_pat = "</" + tag_lower + ">";

    size_t pos = search_from;
    while (pos < search_end) {
        size_t found = xml_lower.find(open_pat, pos);
        if (found == std::string::npos || found >= search_end) return false;
        size_t after = found + open_pat.size();
        if (after < search_end) {
            char next_c = xml_lower[after];
            if (next_c != '>' && next_c != '/' && !std::isspace(static_cast<unsigned char>(next_c))) {
                pos = after;
                continue;
            }
        }
        size_t gt = xml.find('>', after);
        if (gt == std::string::npos || gt >= search_end) return false;
        /* Self-closing tag <tag .../> has empty inner content */
        if (gt > found && xml[gt - 1] == '/') {
            out_inner.clear();
            if (out_next_pos) *out_next_pos = gt + 1;
            return true;
        }
        size_t close_pos = xml_lower.find(close_pat, gt + 1);
        if (close_pos == std::string::npos || close_pos >= search_end) return false;
        out_inner = xml.substr(gt + 1, close_pos - (gt + 1));
        if (out_next_pos) *out_next_pos = close_pos + close_pat.size();
        return true;
    }
    return false;
}

/* Extract Atom <link ... href="..." .../> attribute inside a block */
std::string extract_atom_link_href(const std::string& block, const std::string& block_lower) {
    size_t pos = 0;
    std::string fallback_href;
    while (pos < block.size()) {
        size_t lt = block_lower.find("<link", pos);
        if (lt == std::string::npos) break;
        size_t gt = block.find('>', lt);
        if (gt == std::string::npos) break;
        std::string tag = block.substr(lt, gt - lt + 1);
        std::string tag_l = block_lower.substr(lt, gt - lt + 1);
        size_t hp = tag_l.find("href=");
        if (hp != std::string::npos && hp + 6 < tag.size()) {
            char q = tag[hp + 5];
            if (q == '"' || q == '\'') {
                size_t qe = tag.find(q, hp + 6);
                if (qe != std::string::npos) {
                    std::string href = unescape_xml_entities(tag.substr(hp + 6, qe - (hp + 6)));
                    if (tag_l.find("rel=\"alternate\"") != std::string::npos ||
                        tag_l.find("rel='alternate'") != std::string::npos) {
                        return href;
                    }
                    if (fallback_href.empty()) fallback_href = href;
                }
            }
        }
        pos = gt + 1;
    }
    return fallback_href;
}

} // namespace

std::string rss_clean_text(const std::string& raw, size_t max_len) {
    std::string s = unescape_xml_entities(unwrap_cdata(raw));
    /* Strip embedded HTML tags (<p>, <a>, <br>, etc.) and collapse whitespace */
    std::string clean;
    clean.reserve(std::min(s.size(), max_len + 4));
    bool in_tag = false;
    bool prev_space = true;
    for (char c : s) {
        if (c == '<') { in_tag = true; continue; }
        if (c == '>') { in_tag = false; continue; }
        if (in_tag) continue;
        if (std::isspace(static_cast<unsigned char>(c))) {
            if (!prev_space) {
                clean.push_back(' ');
                prev_space = true;
            }
        } else {
            clean.push_back(c);
            prev_space = false;
        }
        if (clean.size() >= max_len) break;
    }
    while (!clean.empty() && clean.back() == ' ') clean.pop_back();
    return clean;
}

bool rss_parse_xml(const std::string& xml, RssFeed& out_feed, size_t max_items) {
    out_feed.items.clear();
    if (xml.empty()) return false;

    std::string low = lower_ascii(xml);
    bool is_atom = (low.find("<feed") != std::string::npos && low.find("<entry") != std::string::npos);

    /* Extract channel / feed title */
    size_t first_item = is_atom ? low.find("<entry") : low.find("<item");
    size_t hdr_limit = (first_item == std::string::npos) ? xml.size() : first_item;
    std::string ch_title;
    if (extract_tag_inner(xml, low, "title", 0, hdr_limit, ch_title)) {
        out_feed.channel_title = rss_clean_text(ch_title, 96);
    }

    const std::string item_tag = is_atom ? "entry" : "item";
    size_t cursor = (first_item == std::string::npos) ? 0 : first_item;

    while (out_feed.items.size() < max_items && cursor < xml.size()) {
        std::string block;
        size_t next_pos = 0;
        if (!extract_tag_inner(xml, low, item_tag, cursor, xml.size(), block, &next_pos)) {
            break;
        }
        cursor = next_pos;

        std::string block_l = lower_ascii(block);
        RssItem item;
        item.source_title = out_feed.channel_title;

        std::string raw_title, raw_link, raw_desc, raw_date;
        if (extract_tag_inner(block, block_l, "title", 0, block.size(), raw_title)) {
            item.title = rss_clean_text(raw_title, 180);
        }
        if (is_atom) {
            item.link = extract_atom_link_href(block, block_l);
            if (!extract_tag_inner(block, block_l, "summary", 0, block.size(), raw_desc)) {
                extract_tag_inner(block, block_l, "content", 0, block.size(), raw_desc);
            }
            if (!extract_tag_inner(block, block_l, "updated", 0, block.size(), raw_date)) {
                extract_tag_inner(block, block_l, "published", 0, block.size(), raw_date);
            }
        } else {
            if (extract_tag_inner(block, block_l, "link", 0, block.size(), raw_link)) {
                item.link = trim_ws(unescape_xml_entities(unwrap_cdata(raw_link)));
            }
            extract_tag_inner(block, block_l, "description", 0, block.size(), raw_desc);
            extract_tag_inner(block, block_l, "pubdate", 0, block.size(), raw_date);
        }

        item.summary = rss_clean_text(raw_desc, 220);
        item.pub_date = rss_clean_text(raw_date, 48);

        if (!item.title.empty()) {
            out_feed.items.push_back(std::move(item));
        }
    }

    return !out_feed.items.empty() || !out_feed.channel_title.empty();
}

bool rss_load_file(const std::string& file_path, RssFeed& out_feed, size_t max_items) {
    FILE* fp = std::fopen(file_path.c_str(), "rb");
    if (!fp) return false;
    std::string data;
    char buf[8192];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), fp)) > 0) {
        data.append(buf, n);
        if (data.size() > 4U * 1024U * 1024U) break;
    }
    std::fclose(fp);
    out_feed.feed_url = file_path;
    return rss_parse_xml(data, out_feed, max_items);
}

bool rss_save_cache(const std::string& cache_path, const std::vector<RssItem>& items) {
    FILE* fp = std::fopen(cache_path.c_str(), "wb");
    if (!fp) return false;
    for (const auto& it : items) {
        auto sanitize = [](std::string s) {
            for (char& c : s) if (c == '\t' || c == '\r' || c == '\n') c = ' ';
            return s;
        };
        std::fprintf(fp, "%s\t%s\t%s\t%s\n",
            sanitize(it.source_title).c_str(),
            sanitize(it.title).c_str(),
            sanitize(it.link).c_str(),
            sanitize(it.pub_date).c_str());
    }
    std::fclose(fp);
    return true;
}

bool rss_load_cache(const std::string& cache_path, std::vector<RssItem>& out_items) {
    FILE* fp = std::fopen(cache_path.c_str(), "rb");
    if (!fp) return false;
    out_items.clear();
    char line[2048];
    while (std::fgets(line, sizeof(line), fp)) {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        if (s.empty()) continue;
        size_t t1 = s.find('\t');
        size_t t2 = (t1 == std::string::npos) ? std::string::npos : s.find('\t', t1 + 1);
        size_t t3 = (t2 == std::string::npos) ? std::string::npos : s.find('\t', t2 + 1);
        if (t1 == std::string::npos || t2 == std::string::npos) continue;
        RssItem it;
        it.source_title = s.substr(0, t1);
        it.title = s.substr(t1 + 1, t2 - t1 - 1);
        it.link = (t3 == std::string::npos) ? s.substr(t2 + 1) : s.substr(t2 + 1, t3 - t2 - 1);
        if (t3 != std::string::npos) it.pub_date = s.substr(t3 + 1);
        if (!it.title.empty()) out_items.push_back(std::move(it));
    }
    std::fclose(fp);
    return true;
}

#ifdef _WIN32

/* Minimal WinHTTP declarations so winhttp.dll is dynamically loaded (zero static PE import!) */
namespace {
using HINTERNET = void*;
constexpr DWORD kWinHttpAccessDefaultProxy = 0;
constexpr DWORD kWinHttpFlagSecure = 0x00800000U;
constexpr WORD  kWinHttpDefaultPort = 0;

struct WinHttpUrlComp {
    DWORD   dwStructSize;
    LPWSTR  lpszScheme;
    DWORD   dwSchemeLength;
    int     nScheme;
    LPWSTR  lpszHostName;
    DWORD   dwHostNameLength;
    WORD    nPort;
    LPWSTR  lpszUserName;
    DWORD   dwUserNameLength;
    LPWSTR  lpszPassword;
    DWORD   dwPasswordLength;
    LPWSTR  lpszUrlPath;
    DWORD   dwUrlPathLength;
    LPWSTR  lpszExtraInfo;
    DWORD   dwExtraInfoLength;
};

using PFN_WinHttpOpen            = HINTERNET (WINAPI*)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD);
using PFN_WinHttpConnect         = HINTERNET (WINAPI*)(HINTERNET, LPCWSTR, WORD, DWORD);
using PFN_WinHttpOpenRequest     = HINTERNET (WINAPI*)(HINTERNET, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR*, DWORD);
using PFN_WinHttpSendRequest     = BOOL      (WINAPI*)(HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR);
using PFN_WinHttpReceiveResponse = BOOL      (WINAPI*)(HINTERNET, LPVOID);
using PFN_WinHttpQueryDataAvail  = BOOL      (WINAPI*)(HINTERNET, LPDWORD);
using PFN_WinHttpReadData        = BOOL      (WINAPI*)(HINTERNET, LPVOID, DWORD, LPDWORD);
using PFN_WinHttpCloseHandle     = BOOL      (WINAPI*)(HINTERNET);
using PFN_WinHttpCrackUrl        = BOOL      (WINAPI*)(LPCWSTR, DWORD, DWORD, WinHttpUrlComp*);
using PFN_WinHttpSetTimeouts     = BOOL      (WINAPI*)(HINTERNET, int, int, int, int);

std::wstring utf8_to_wide_local(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}
} // namespace

bool rss_win32_http_get(const std::string& url, std::string& out_body, uint32_t timeout_ms) {
    out_body.clear();
    HMODULE hMod = LoadLibraryW(L"winhttp.dll");
    if (!hMod) return false;

    auto pOpen    = reinterpret_cast<PFN_WinHttpOpen>(reinterpret_cast<void*>(GetProcAddress(hMod, "WinHttpOpen")));
    auto pConn    = reinterpret_cast<PFN_WinHttpConnect>(reinterpret_cast<void*>(GetProcAddress(hMod, "WinHttpConnect")));
    auto pReq     = reinterpret_cast<PFN_WinHttpOpenRequest>(reinterpret_cast<void*>(GetProcAddress(hMod, "WinHttpOpenRequest")));
    auto pSend    = reinterpret_cast<PFN_WinHttpSendRequest>(reinterpret_cast<void*>(GetProcAddress(hMod, "WinHttpSendRequest")));
    auto pRecv    = reinterpret_cast<PFN_WinHttpReceiveResponse>(reinterpret_cast<void*>(GetProcAddress(hMod, "WinHttpReceiveResponse")));
    auto pAvail   = reinterpret_cast<PFN_WinHttpQueryDataAvail>(reinterpret_cast<void*>(GetProcAddress(hMod, "WinHttpQueryDataAvailable")));
    auto pRead    = reinterpret_cast<PFN_WinHttpReadData>(reinterpret_cast<void*>(GetProcAddress(hMod, "WinHttpReadData")));
    auto pClose   = reinterpret_cast<PFN_WinHttpCloseHandle>(reinterpret_cast<void*>(GetProcAddress(hMod, "WinHttpCloseHandle")));
    auto pCrack   = reinterpret_cast<PFN_WinHttpCrackUrl>(reinterpret_cast<void*>(GetProcAddress(hMod, "WinHttpCrackUrl")));
    auto pTimeout = reinterpret_cast<PFN_WinHttpSetTimeouts>(reinterpret_cast<void*>(GetProcAddress(hMod, "WinHttpSetTimeouts")));

    if (!pOpen || !pConn || !pReq || !pSend || !pRecv || !pAvail || !pRead || !pClose || !pCrack) {
        FreeLibrary(hMod);
        return false;
    }

    std::wstring wurl = utf8_to_wide_local(url);
    wchar_t host[256] = {};
    wchar_t path[1024] = {};
    wchar_t extra[512] = {};
    WinHttpUrlComp uc{};
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host;    uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path;     uc.dwUrlPathLength = 1023;
    uc.lpszExtraInfo = extra;  uc.dwExtraInfoLength = 511;

    if (!pCrack(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
        FreeLibrary(hMod);
        return false;
    }

    bool ok = false;
    HINTERNET hSess = pOpen(L"UltraShell/5.1 (+https://github.com/testednation/Open-Shell-Menu)",
                            kWinHttpAccessDefaultProxy, nullptr, nullptr, 0);
    if (hSess) {
        if (pTimeout) {
            int t = static_cast<int>(timeout_ms);
            pTimeout(hSess, t, t, t, t);
        }
        WORD port = uc.nPort ? uc.nPort : kWinHttpDefaultPort;
        HINTERNET hConn = pConn(hSess, host, port, 0);
        if (hConn) {
            std::wstring full_path = std::wstring(path) + extra;
            if (full_path.empty()) full_path = L"/";
            DWORD flags = (uc.nScheme == 2 /* HTTPS */) ? kWinHttpFlagSecure : 0;
            HINTERNET hReq = pReq(hConn, L"GET", full_path.c_str(), nullptr, nullptr, nullptr, flags);
            if (hReq) {
                if (pSend(hReq, nullptr, 0, nullptr, 0, 0, 0) && pRecv(hReq, nullptr)) {
                    DWORD avail = 0;
                    while (pAvail(hReq, &avail) && avail > 0) {
                        if (out_body.size() > 2U * 1024U * 1024U) break;
                        size_t cur = out_body.size();
                        out_body.resize(cur + avail);
                        DWORD got = 0;
                        if (!pRead(hReq, &out_body[cur], avail, &got)) {
                            out_body.resize(cur);
                            break;
                        }
                        out_body.resize(cur + got);
                        if (got == 0) break;
                    }
                    ok = !out_body.empty();
                }
                pClose(hReq);
            }
            pClose(hConn);
        }
        pClose(hSess);
    }

    FreeLibrary(hMod);
    return ok;
}

std::vector<RssItem> rss_win32_fetch_all(const std::vector<std::string>& urls, size_t max_per_feed) {
    std::vector<RssItem> combined;
    for (const auto& u : urls) {
        if (u.empty()) continue;
        RssFeed feed;
        feed.feed_url = u;
        bool ok = false;
        if (u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0) {
            std::string body;
            if (rss_win32_http_get(u, body, 5000)) {
                ok = rss_parse_xml(body, feed, max_per_feed);
            }
        } else {
            ok = rss_load_file(u, feed, max_per_feed);
        }
        if (ok) {
            for (auto& it : feed.items) {
                combined.push_back(std::move(it));
            }
        }
    }
    return combined;
}

#endif /* _WIN32 */

} // namespace openshell
