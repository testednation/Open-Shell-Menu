/*
 * UltraShell v6.0 — Native Win32 .exe / .ico Icon Extractor & Bounded LRU Cache
 */
#ifdef _WIN32
#include "openshell/icon_cache_win32.hpp"

#include <shellapi.h>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace openshell {

namespace {

constexpr size_t kMaxCachedIcons = 256;

struct IconEntry {
    HICON icon = nullptr;
    uint64_t last_use = 0;
};

std::unordered_map<std::string, IconEntry> g_icons;
uint64_t g_icon_tick = 1;

std::wstring utf8_to_w(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

std::string normalize_key(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    }
    return out;
}

void evict_if_full() {
    if (g_icons.size() < kMaxCachedIcons) return;
    std::string oldest_key;
    uint64_t oldest_tick = UINT64_MAX;
    for (const auto& kv : g_icons) {
        if (kv.second.last_use < oldest_tick) {
            oldest_tick = kv.second.last_use;
            oldest_key = kv.first;
        }
    }
    if (!oldest_key.empty()) {
        auto it = g_icons.find(oldest_key);
        if (it != g_icons.end()) {
            if (it->second.icon) DestroyIcon(it->second.icon);
            g_icons.erase(it);
        }
    }
}

} // namespace

HICON icon_cache_get_win32(const std::string& path_utf8) {
    if (path_utf8.empty()) return nullptr;
    std::string key = normalize_key(path_utf8);
    auto it = g_icons.find(key);
    if (it != g_icons.end()) {
        it->second.last_use = ++g_icon_tick;
        return it->second.icon;
    }

    std::wstring wp = utf8_to_w(path_utf8);
    SHFILEINFOW sfi{};
    HICON hi = nullptr;
    if (SHGetFileInfoW(wp.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_SMALLICON)) {
        hi = sfi.hIcon;
    }
    if (!hi) {
        /* Fallback to extension-based virtual lookup (works even for bare names like "notepad.exe") */
        if (SHGetFileInfoW(wp.c_str(), FILE_ATTRIBUTE_NORMAL, &sfi, sizeof(sfi),
                SHGFI_ICON | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES)) {
            hi = sfi.hIcon;
        }
    }
    evict_if_full();
    g_icons[key] = {hi, ++g_icon_tick};
    return hi;
}

bool icon_cache_draw_win32(HDC hdc, const std::string& path_utf8, int x, int y, int size) {
    if (!hdc || path_utf8.empty()) return false;
    HICON hi = icon_cache_get_win32(path_utf8);
    if (!hi) return false;
    return DrawIconEx(hdc, x, y, hi, size, size, 0, nullptr, DI_NORMAL) != FALSE;
}

void icon_cache_shutdown_win32() {
    for (auto& kv : g_icons) {
        if (kv.second.icon) DestroyIcon(kv.second.icon);
    }
    g_icons.clear();
}

} // namespace openshell
#endif
