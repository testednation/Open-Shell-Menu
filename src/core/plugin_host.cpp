/*
 * Open-Shell Zero-Dependency Reimplementation
 * Taskbar Plugin Host & Dynamic DLL Loader
 */
#include "openshell/plugin_host.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

namespace openshell {

#ifdef _WIN32
namespace {

bool is_id_disabled(const std::string& id, const std::vector<std::string>& disabled) {
    for (const auto& d : disabled) {
        if (d.size() == id.size()) {
            bool eq = true;
            for (size_t i = 0; i < d.size(); ++i) {
                if (std::tolower(static_cast<unsigned char>(d[i])) !=
                    std::tolower(static_cast<unsigned char>(id[i]))) {
                    eq = false;
                    break;
                }
            }
            if (eq) return true;
        }
    }
    return false;
}

} // namespace
#endif

TaskbarPluginManager::~TaskbarPluginManager() {
    unload_all();
}

void TaskbarPluginManager::set_host_api(const os_taskbar_host_api_v1_t& host_api) {
    host_api_ = host_api;
    host_api_.api_version = OS_TASKBAR_PLUGIN_API_VERSION;
}

bool TaskbarPluginManager::register_static_plugin(const os_taskbar_plugin_v1_t& desc, bool enabled) {
    if (desc.api_version != OS_TASKBAR_PLUGIN_API_VERSION || !desc.id || !desc.name) {
        return false;
    }
    LoadedTaskbarPlugin p;
    p.id = desc.id;
    p.name = desc.name;
    p.version = desc.version ? desc.version : "1.0.0";
    p.author = desc.author ? desc.author : "Open-Shell";
    p.description = desc.description ? desc.description : "";
    p.enabled = enabled;
    p.api = desc;
    if (p.enabled && p.api.init) {
        p.state = p.api.init(&host_api_);
    }
    plugins_.push_back(std::move(p));
    return true;
}

size_t TaskbarPluginManager::load_directory(
    const std::string& plugins_dir,
    const std::vector<std::string>& disabled_ids)
{
    size_t loaded = 0;
#ifdef _WIN32
    if (plugins_dir.empty()) return 0;
    std::string pattern = plugins_dir;
    if (pattern.back() != '\\' && pattern.back() != '/') pattern.push_back('\\');
    pattern.append("*.dll");

    int wlen = MultiByteToWideChar(CP_UTF8, 0, pattern.c_str(), -1, nullptr, 0);
    if (wlen <= 0) return 0;
    std::wstring wpat(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, pattern.c_str(), -1, &wpat[0], wlen);

    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(wpat.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return 0;

    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        char fname[MAX_PATH * 3] = {};
        WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, fname, sizeof(fname), nullptr, nullptr);
        std::string full = plugins_dir;
        if (full.back() != '\\' && full.back() != '/') full.push_back('\\');
        full.append(fname);

        int flen = MultiByteToWideChar(CP_UTF8, 0, full.c_str(), -1, nullptr, 0);
        std::wstring wfull(static_cast<size_t>(flen), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, full.c_str(), -1, &wfull[0], flen);

        HMODULE hMod = LoadLibraryW(wfull.c_str());
        if (!hMod) continue;

        auto get_fn = reinterpret_cast<os_taskbar_plugin_get_v1_fn>(
            reinterpret_cast<void*>(GetProcAddress(hMod, OS_TASKBAR_PLUGIN_ENTRY_NAME)));
        if (!get_fn) {
            FreeLibrary(hMod);
            continue;
        }

        os_taskbar_plugin_v1_t desc{};
        if (!get_fn(&desc) || desc.api_version != OS_TASKBAR_PLUGIN_API_VERSION || !desc.id || !desc.name) {
            FreeLibrary(hMod);
            continue;
        }

        LoadedTaskbarPlugin p;
        p.file_path = full;
        p.id = desc.id;
        p.name = desc.name;
        p.version = desc.version ? desc.version : "1.0.0";
        p.author = desc.author ? desc.author : "Unknown";
        p.description = desc.description ? desc.description : "";
        p.enabled = !is_id_disabled(p.id, disabled_ids);
        p.native_handle = hMod;
        p.api = desc;
        if (p.enabled && p.api.init) {
            p.state = p.api.init(&host_api_);
        }
        plugins_.push_back(std::move(p));
        loaded++;
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
#else
    (void)plugins_dir;
    (void)disabled_ids;
#endif
    return loaded;
}

void TaskbarPluginManager::unload_all() {
    for (auto& p : plugins_) {
        if (p.state && p.api.shutdown) {
            p.api.shutdown(p.state);
            p.state = nullptr;
        }
#ifdef _WIN32
        if (p.native_handle) {
            FreeLibrary(static_cast<HMODULE>(p.native_handle));
            p.native_handle = nullptr;
        }
#endif
    }
    plugins_.clear();
}

int32_t TaskbarPluginManager::layout(int32_t taskbar_height, int32_t dpi, int32_t gap_px) {
    int32_t x = gap_px;
    for (auto& p : plugins_) {
        if (!p.enabled) {
            p.layout_rect = {0, 0, 0, 0};
            continue;
        }
        int32_t w = 80;
        if (p.api.get_desired_width) {
            w = p.api.get_desired_width(p.state, taskbar_height, dpi);
            if (w < 24) w = 24;
            if (w > 400) w = 400;
        }
        p.layout_rect = { x, 2, x + w, taskbar_height - 2 };
        x += w + gap_px;
    }
    return x;
}

void TaskbarPluginManager::tick_all() {
    for (auto& p : plugins_) {
        if (p.enabled && p.api.on_tick) {
            p.api.on_tick(p.state);
        }
    }
}

int TaskbarPluginManager::hit_test(int32_t x, int32_t y) const {
    for (size_t i = 0; i < plugins_.size(); ++i) {
        const auto& p = plugins_[i];
        if (!p.enabled) continue;
        if (x >= p.layout_rect.left && x < p.layout_rect.right &&
            y >= p.layout_rect.top && y < p.layout_rect.bottom) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool TaskbarPluginManager::dispatch_click(int32_t x, int32_t y, int32_t button) {
    int idx = hit_test(x, y);
    if (idx < 0) return false;
    auto& p = plugins_[static_cast<size_t>(idx)];
    if (p.api.on_click) {
        p.api.on_click(p.state, button, x - p.layout_rect.left, y - p.layout_rect.top);
        return true;
    }
    return false;
}

void TaskbarPluginManager::paint_all_win32(void* hdc, int32_t dpi, int hover_index) {
    for (size_t i = 0; i < plugins_.size(); ++i) {
        const auto& p = plugins_[i];
        if (!p.enabled || !p.api.paint_win32) continue;
        p.api.paint_win32(p.state, hdc, &p.layout_rect, dpi, static_cast<int>(i) == hover_index);
    }
}

size_t TaskbarPluginManager::enabled_count() const {
    size_t c = 0;
    for (const auto& p : plugins_) if (p.enabled) ++c;
    return c;
}

} // namespace openshell
