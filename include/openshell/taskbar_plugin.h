/*
 * Open-Shell Zero-Dependency Reimplementation
 * Public Pure-C Taskbar Plugin ABI (v1)
 *
 * Anyone can build a native zero-dependency taskbar widget DLL in C or C++
 * by implementing and exporting a single C symbol:
 *
 *   OS_TASKBAR_PLUGIN_EXPORT bool __cdecl os_taskbar_plugin_get_v1(os_taskbar_plugin_v1_t* out);
 */
#ifndef OPENSHELL_TASKBAR_PLUGIN_H
#define OPENSHELL_TASKBAR_PLUGIN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OS_TASKBAR_PLUGIN_API_VERSION 1U
#define OS_TASKBAR_PLUGIN_ENTRY_NAME  "os_taskbar_plugin_get_v1"

#ifdef _WIN32
#  define OS_TASKBAR_PLUGIN_EXPORT __declspec(dllexport)
#  define OS_TASKBAR_PLUGIN_CALL   __cdecl
#else
#  define OS_TASKBAR_PLUGIN_EXPORT __attribute__((visibility("default")))
#  define OS_TASKBAR_PLUGIN_CALL
#endif

typedef struct os_taskbar_rect {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} os_taskbar_rect_t;

/* Mouse button constants for on_click */
#define OS_PLUGIN_BTN_LEFT   0
#define OS_PLUGIN_BTN_RIGHT  1
#define OS_PLUGIN_BTN_MIDDLE 2

/* Host callbacks supplied by UltraShellMenu to every loaded plugin */
typedef struct os_taskbar_host_api_v1 {
    uint32_t api_version;
    void*    host_ctx;

    void (OS_TASKBAR_PLUGIN_CALL *request_repaint)(void* host_ctx);
    void (OS_TASKBAR_PLUGIN_CALL *open_start_menu)(void* host_ctx, const char* initial_search_utf8);
    void (OS_TASKBAR_PLUGIN_CALL *launch_target)(void* host_ctx, const char* target_utf8, bool run_as_admin);
    void (OS_TASKBAR_PLUGIN_CALL *get_mft_stats)(void* host_ctx, uint64_t* out_files, uint64_t* out_dirs);
    void (OS_TASKBAR_PLUGIN_CALL *open_settings)(void* host_ctx);
    void (OS_TASKBAR_PLUGIN_CALL *get_desktop_info)(void* host_ctx, uint32_t* out_active, uint32_t* out_count);
    void (OS_TASKBAR_PLUGIN_CALL *switch_desktop)(void* host_ctx, uint32_t desktop_idx);
    bool (OS_TASKBAR_PLUGIN_CALL *get_rss_headline)(
        void* host_ctx, uint32_t index,
        char* out_title, size_t title_cap,
        char* out_link, size_t link_cap,
        uint32_t* out_total);
    void (OS_TASKBAR_PLUGIN_CALL *toggle_dashboard)(void* host_ctx);
    void (OS_TASKBAR_PLUGIN_CALL *toggle_desktop_widgets)(void* host_ctx);
} os_taskbar_host_api_v1_t;

/* Plugin descriptor returned by os_taskbar_plugin_get_v1 */
typedef struct os_taskbar_plugin_v1 {
    uint32_t    api_version;
    const char* id;          /* Unique reverse-DNS/slug ID, e.g. "openshell.sysmon" */
    const char* name;        /* Display name */
    const char* version;     /* Semver string */
    const char* author;      /* Author name */
    const char* description; /* Short description */

    void*   (OS_TASKBAR_PLUGIN_CALL *init)(const os_taskbar_host_api_v1_t* host);
    void    (OS_TASKBAR_PLUGIN_CALL *shutdown)(void* state);
    int32_t (OS_TASKBAR_PLUGIN_CALL *get_desired_width)(void* state, int32_t taskbar_height, int32_t dpi);
    void    (OS_TASKBAR_PLUGIN_CALL *on_tick)(void* state);
    void    (OS_TASKBAR_PLUGIN_CALL *paint_win32)(
                void* state,
                void* hdc, /* Win32 HDC */
                const os_taskbar_rect_t* rect,
                int32_t dpi,
                bool hovered);
    void    (OS_TASKBAR_PLUGIN_CALL *on_click)(void* state, int32_t button, int32_t rel_x, int32_t rel_y);
    void    (OS_TASKBAR_PLUGIN_CALL *get_tooltip)(void* state, char* out_utf8, size_t cap);
} os_taskbar_plugin_v1_t;

typedef bool (OS_TASKBAR_PLUGIN_CALL *os_taskbar_plugin_get_v1_fn)(os_taskbar_plugin_v1_t* out);

#ifdef __cplusplus
}
#endif

#endif /* OPENSHELL_TASKBAR_PLUGIN_H */
