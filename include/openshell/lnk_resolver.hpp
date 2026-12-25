/*
 * UltraShell Zero-Dependency Reimplementation
 * Pure-C++20 MS-SHLLINK (.lnk) Target Path Resolver (Zero COM / Zero OLE)
 *
 * Fixes upstream Open-Shell #2564: resolves .lnk shortcuts to their real target
 * executable/folder path so "Open Target Program Location" navigates directly
 * to the program's directory instead of the Start Menu shortcut folder.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace openshell {

/* Parse raw MS-SHLLINK (.lnk) binary bytes and extract the resolved target path (UTF-8). */
bool resolve_lnk_bytes(const uint8_t* data, size_t len, std::string& out_target_path);

/* Read a .lnk file from disk and extract its target path (returns false if not a valid .lnk). */
bool resolve_lnk_file(const std::string& lnk_path, std::string& out_target_path);

/* Helper: if path ends with .lnk, resolve to target path; otherwise return path unchanged. */
std::string resolve_shortcut_or_self(const std::string& path);

} // namespace openshell
