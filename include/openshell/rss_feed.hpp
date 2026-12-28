/*
 * Open-Shell / UltraShell Zero-Dependency Reimplementation
 * Pure C++20 RSS 2.0 & Atom 1.0 Feed Parser, Cache & Dynamic WinHTTP Fetcher
 *
 * Zero third-party XML or HTTP libraries (no libxml2, curl, or OpenSSL).
 * On Windows, winhttp.dll is dynamically loaded via LoadLibraryW so the binary
 * retains zero extra static PE imports and runs cleanly on Windows XP SP3 -> Win11.
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace openshell {

struct RssItem {
    std::string title;
    std::string link;
    std::string summary;
    std::string pub_date;
    std::string source_title;
};

struct RssFeed {
    std::string          feed_url;
    std::string          channel_title;
    std::vector<RssItem> items;
};

/* Parse raw RSS 2.0 or Atom 1.0 XML bytes into structured RssFeed */
bool rss_parse_xml(const std::string& xml, RssFeed& out_feed, size_t max_items = 25);

/* Utility: unescape standard XML entities (&amp; &lt; &gt; &quot; &apos; &#...;) & strip HTML tags */
std::string rss_clean_text(const std::string& raw, size_t max_len = 280);

/* Load RSS/Atom XML from a local file path (useful offline & in tests) */
bool rss_load_file(const std::string& file_path, RssFeed& out_feed, size_t max_items = 25);

/* Save / load flat tab-separated headline cache for taskbar plugin IPC (zero deps) */
bool rss_save_cache(const std::string& cache_path, const std::vector<RssItem>& items);
bool rss_load_cache(const std::string& cache_path, std::vector<RssItem>& out_items);

#ifdef _WIN32
/* Fetch an HTTP/HTTPS URL via dynamically loaded winhttp.dll (XP SP3 -> Win11 safe) */
bool rss_win32_http_get(const std::string& url, std::string& out_body, uint32_t timeout_ms = 6000);

/* Fetch & parse one or more feed URLs (supports http://, https://, and local file paths) */
std::vector<RssItem> rss_win32_fetch_all(const std::vector<std::string>& urls, size_t max_per_feed = 10);
#endif

} // namespace openshell
