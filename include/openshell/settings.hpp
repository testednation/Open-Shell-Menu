/*
 * Open-Shell Zero-Dependency Reimplementation
 * Settings & Configuration Engine (Zero ATL / Zero JSON deps)
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace openshell {

enum class MenuStyle : uint8_t {
    Classic1  = 0, /* Classic 1-column (Windows 95/2000) */
    Classic2  = 1, /* Classic 2-column (Vista / Open-Shell 2-col) */
    WinXP     = 2, /* Windows XP Luna 2-column (Blue header/footer + All Programs) */
    Win7      = 3, /* Windows 7 Aero (2-column + inline All Programs + MFT Search) */
    Win8Metro = 4, /* Windows 8 / 8.1 Metro Start Screen (Vibrant Live Tiles + RSS + Desktops) */
    Win11     = 5  /* Windows 11 Fluent (Top MFT search pill + Pinned grid + Recommended) */
};

enum class BackgroundMode : uint8_t {
    SkinDefault      = 0, /* Use active skin default background */
    SolidColor       = 1, /* Custom solid RGB background */
    Gradient         = 2, /* Custom dual-color vertical gradient */
    ImageBmp         = 3, /* Custom local .bmp background image (pure GDI, zero deps) */
    DesktopWallpaper = 4  /* Mirror current Windows desktop wallpaper */
};

enum class SearchMode : uint8_t {
    Auto           = 0, /* Service Pipe -> Direct Raw $MFT -> USN Enum -> FS Walk */
    MftRawOnly     = 1, /* Direct raw NTFS \\.\X: $MFT reading (UltraSearch style) */
    UsnEnumOnly    = 2, /* FSCTL_ENUM_USN_DATA + USN Journal (Everything style) */
    ServicePipe    = 3, /* Query UltraShellMftSvc over Named Pipe */
    FilesystemWalk = 4  /* Unprivileged FindFirstFileExW fallback */
};

enum class ShutdownAction : uint8_t {
    Shutdown       = 0,
    Restart        = 1,
    RestartApps    = 2, /* Hydrated reboot (#152 / CS#37): restart and reopen registered apps (shutdown -g) */
    Sleep          = 3,
    Hibernate      = 4,
    Lock           = 5,
    SignOut        = 6,
    SwitchUser     = 7,
    HybridShutdown = 8, /* Fast Startup hybrid shutdown (CS#32) */
    FullShutdown   = 9  /* Clean cold full shutdown bypassing Fast Startup (CS#32) */
};

enum class TaskbarEdge : uint8_t {
    Bottom = 0,
    Top    = 1,
    Left   = 2,
    Right  = 3
};

enum class ProceduralWallpaper : uint8_t {
    None         = 0,
    Starfield    = 1,
    MatrixRain   = 2,
    AuroraWaves  = 3,
    AudioCpuWave = 4
};

struct OpenShellSettings {
    MenuStyle      menu_style = MenuStyle::Win7;
    std::string    skin_name = "Win7Aero7";
    std::string    skins_dir = "Skins";

    /* Custom Start Menu / Start Screen Background */
    BackgroundMode bg_mode = BackgroundMode::SkinDefault;
    uint32_t       bg_color1_rgb = 0x004D60U; /* Default Metro Teal top/solid color */
    uint32_t       bg_color2_rgb = 0x002B36U; /* Default Metro Teal bottom gradient color */
    std::string    bg_image_path;             /* Path to local .bmp image */
    std::string    bg_preset_name = "MetroTeal";

    /* Search (Local NTFS $MFT Engine) */
    SearchMode     search_mode = SearchMode::Auto;
    bool           search_enabled = true;
    bool           search_match_path = false;
    bool           search_include_hidden_system = false;
    bool           search_boost_programs = true;
    bool           search_live_usn_updates = true;
    uint32_t       max_search_results = 60;
    std::string    included_drives; /* Empty = all fixed NTFS drives, else e.g. "C;D" */

    /* Start Button, Taskbar & Taskbar Plugins */
    bool           replace_start_button = true;
    bool           intercept_win_key = true;
    bool           customize_taskbar = false;
    uint8_t        taskbar_opacity = 215; /* 0..255 */
    uint32_t       taskbar_color_rgb = 0x1E2630U;
    bool           taskbar_plugins_enabled = true;
    bool           taskbar_button_labels = true; /* coddec/Classic-Shell#49: Taskbar button labels toggle (false = icon-only) */
    int            taskbar_height = 44;          /* Resizable taskbar height (28..240 px) */
    bool           taskbar_locked = false;       /* Lock taskbar to prevent resizing */
    std::string    plugins_dir = "Plugins";
    std::vector<std::string> disabled_plugins;

    /* Start Menu X Features (https://www.startmenux.com/index.html) */
    bool           start_menu_x_virtual_groups = true;   /* Group programs by purpose without changing disk layout */
    bool           start_menu_x_one_click_launch = true; /* Folders launch primary app on click, expand on hover */
    bool           start_menu_x_fullscreen = false;      /* Multi-column wide screen layout for fast visual selection */
    bool           start_menu_x_25_places = true;        /* 25 quick system folders & admin tools */

    /* RSS / Atom Feeds */
    bool           rss_enabled = true;
    uint32_t       rss_refresh_minutes = 15;
    std::vector<std::string> rss_feeds = {
        "https://hnrss.org/frontpage",
        "https://github.blog/feed/"
    };

    /* Virtual Desktops (XP SP3 -> Win11) & Per-Desktop Dashboard Widgets */
    bool           virtual_desktops_enabled = true;
    uint32_t       virtual_desktop_count = 4;
    bool           virtual_desktop_win10_native = false;
    bool           dashboard_widgets_enabled = true;

    /* Menu Behavior */
    bool           show_recent_programs = true;
    uint32_t       max_recent_programs = 10;
    bool           show_run_item = true;
    bool           show_user_picture = true;
    bool           win11_center_menu = true;
    ShutdownAction default_shutdown = ShutdownAction::Shutdown;

    /* Classic Explorer & Power Tools (used by UltraShellHook.dll & process killer) */
    bool           explorer_up_button = true;
    bool           explorer_status_bar = true;
    bool           explorer_backspace_up = true;
    bool           double_esc_force_close = true;
    bool           double_esc_trusted_installer = true;
    uint32_t       double_esc_window_ms = 350;

    /* Independent Shell (Watermark-Free Wallpaper + Pinned Taskbar + Drag-to-Widget) */
    bool           independent_shell_mode = false;
    bool           independent_taskbar = true;
    bool           drag_to_create_widget = true;
    BackgroundMode desktop_wall_mode = BackgroundMode::Gradient;
    uint32_t       desktop_wall_c1 = 0x0B192CU;
    uint32_t       desktop_wall_c2 = 0x050A14U;
    std::string    desktop_wall_bmp;
    std::vector<std::string> taskbar_pinned_apps = {
        "explorer.exe",
        "cmd.exe",
        "notepad.exe",
        "taskmgr.exe",
        "control.exe"
    };

    /* PowerToys Suite (Grab & Remove, Color Picker, FancyZones, Always-on-Top, Ruler, Awake) */
    bool           powertoys_enabled = true;
    bool           powertoys_hotkeys = true;
    bool           powertoys_awake = false;
    uint32_t       fancyzones_layout_idx = 2; /* 2 = PriorityGrid (60/40) */

    /* Upstream Open-Shell Community Fixes (#2560, #2572, #2590, #123, #1975) */
    bool           settings_dark_mode = true;            /* #2560 Dark mode for Settings dialog */
    bool           start_button_open_on_mouse_up = true; /* #2572 Win10/11 MouseUp vs Classic MouseDown */
    bool           taskbar_fullscreen_hide = true;       /* #2590 Auto-drop taskbar behind fullscreen apps */
    bool           show_god_mode = true;                 /* #1975 God Mode shortcut in System Places */
    std::string    included_folders;                     /* #123 Custom search folders (semicolon-separated) */

    /* v6.0 Omni Shell, Multi-Monitor, Procedural Wallpapers, Quick Settings & Rescue */
    TaskbarEdge         taskbar_edge = TaskbarEdge::Bottom;
    bool                taskbar_autohide = false;
    bool                taskbar_island_mode = false;
    bool                multi_monitor_shell = true;
    ProceduralWallpaper procedural_wallpaper = ProceduralWallpaper::None;
    uint32_t            night_light_strength = 0; /* 0..100 */
    bool                real_icons_enabled = true;
    bool                clipboard_history_enabled = true;
    std::string         weather_city = "Vancouver";
    double              weather_lat = 49.2827;
    double              weather_lon = -123.1207;
    std::string         active_workspace_profile = "WorkMode";

    /* Pinned Start Menu item paths */
    std::vector<std::string> pinned_items;
};

/* Parse and serialize settings in plain INI format (zero third-party libs) */
bool settings_load_ini(const std::string& path, OpenShellSettings& out);
bool settings_save_ini(const std::string& path, const OpenShellSettings& s);

/* String conversions */
const char* menu_style_name(MenuStyle style);
MenuStyle   menu_style_from_str(const std::string& s);
const char* bg_mode_name(BackgroundMode mode);
BackgroundMode bg_mode_from_str(const std::string& s);
const char* search_mode_name(SearchMode mode);
SearchMode  search_mode_from_str(const std::string& s);
const char* shutdown_action_name(ShutdownAction act);
ShutdownAction shutdown_action_from_str(const std::string& s);
const char* taskbar_edge_name(TaskbarEdge edge);
TaskbarEdge taskbar_edge_from_str(const std::string& s);
const char* procedural_wallpaper_name(ProceduralWallpaper pw);
ProceduralWallpaper procedural_wallpaper_from_str(const std::string& s);

#ifdef _WIN32
/* Default per-user settings path (%APPDATA%\OpenShellZero\settings.ini) */
std::string settings_default_path_win32();
#endif

} // namespace openshell
