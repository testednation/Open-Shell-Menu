/*
 * Open-Shell Zero-Dependency Reimplementation
 * Taskbar Plugin Host & Dynamic DLL Loader
 */
#pragma once

#include "openshell/taskbar_plugin.h"

#include <cstdint>
#include <string>
#include <vector>

namespace openshell {

struct LoadedTaskbarPlugin {
    std::string            file_path;
    std::string            id;
    std::string            name;
    std::string            version;
    std::string            author;
    std::string            description;
    bool                   enabled = true;
    void*                  native_handle = nullptr; /* HMODULE on Win32, nullptr if static */
    void*                  state = nullptr;
    os_taskbar_plugin_v1_t api{};
    os_taskbar_rect_t      layout_rect{};
};

class TaskbarPluginManager {
public:
    TaskbarPluginManager() = default;
    ~TaskbarPluginManager();

    TaskbarPluginManager(const TaskbarPluginManager&) = delete;
    TaskbarPluginManager& operator=(const TaskbarPluginManager&) = delete;

    void set_host_api(const os_taskbar_host_api_v1_t& host_api);

    /* Register an in-process / static plugin descriptor (usable on Linux & Windows tests) */
    bool register_static_plugin(const os_taskbar_plugin_v1_t& desc, bool enabled = true);

    /* Discover & load all *.dll taskbar plugins from plugins_dir (Win32) */
    size_t load_directory(const std::string& plugins_dir, const std::vector<std::string>& disabled_ids);

    void unload_all();

    /* Compute horizontal layout rects for all enabled plugins; returns total dock width */
    int32_t layout(int32_t taskbar_height, int32_t dpi, int32_t gap_px = 4);

    /* Periodic 1-second tick for all enabled plugins */
    void tick_all();

    /* Hit test a dock-local x coordinate -> returns index into plugins(), or -1 */
    int hit_test(int32_t x, int32_t y) const;

    /* Forward click to the hit plugin */
    bool dispatch_click(int32_t x, int32_t y, int32_t button);

    /* Paint all enabled plugins into a Win32 HDC */
    void paint_all_win32(void* hdc, int32_t dpi, int hover_index);

    const std::vector<LoadedTaskbarPlugin>& plugins() const { return plugins_; }
    size_t enabled_count() const;

private:
    os_taskbar_host_api_v1_t         host_api_{};
    std::vector<LoadedTaskbarPlugin> plugins_;
};

} // namespace openshell
