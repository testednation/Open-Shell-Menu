#pragma once
/*
 * UltraShell v6.0 — Native Win32 .exe / .ico Icon Extractor & Bounded LRU Cache
 * Zero external dependencies, WinXP SP3 compatible (stock shell32.dll + user32.dll).
 */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string>

namespace openshell {

/* Retrieve (or extract & cache) a small 16x16 HICON for a file path, .exe, or extension */
HICON icon_cache_get_win32(const std::string& path_utf8);

/* Draw cached icon cleanly into hdc at (x, y) with target size (default 16x16); returns true if drawn */
bool icon_cache_draw_win32(HDC hdc, const std::string& path_utf8, int x, int y, int size = 16);

/* Destroy all cached HICON handles on application shutdown */
void icon_cache_shutdown_win32();

} // namespace openshell
#endif
