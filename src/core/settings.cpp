/*
 * Open-Shell Zero-Dependency Reimplementation
 * Settings INI Parser & Serializer (Zero ATL / Zero JSON)
 */
#include "openshell/settings.hpp"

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
#  include <shlobj.h>
#endif

namespace openshell {

namespace {

std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string lower_copy(const std::string& s) {
    std::string r = s;
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

bool parse_bool(const std::string& v) {
    std::string l = lower_copy(v);
    return l == "1" || l == "true" || l == "yes" || l == "on";
}

uint32_t parse_hex_color(const std::string& v, uint32_t fallback) {
    if (v.empty()) return fallback;
    const char* p = v.c_str();
    if (*p == '#') ++p;
    else if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
    char* end = nullptr;
    unsigned long val = std::strtoul(p, &end, 16);
    if (end == p) return fallback;
    return static_cast<uint32_t>(val & 0xFFFFFFUL);
}

} // namespace

const char* menu_style_name(MenuStyle style) {
    switch (style) {
        case MenuStyle::Classic1:  return "Classic1";
        case MenuStyle::Classic2:  return "Classic2";
        case MenuStyle::WinXP:     return "WinXP";
        case MenuStyle::Win7:      return "Win7";
        case MenuStyle::Win8Metro: return "Win8Metro";
        case MenuStyle::Win11:     return "Win11";
        default:                   return "Win7";
    }
}

MenuStyle menu_style_from_str(const std::string& s) {
    std::string l = lower_copy(s);
    if (l == "classic1" || l == "classic" || l == "0") return MenuStyle::Classic1;
    if (l == "classic2" || l == "vista" || l == "1") return MenuStyle::Classic2;
    if (l == "winxp" || l == "xp" || l == "luna" || l == "2") return MenuStyle::WinXP;
    if (l == "win8metro" || l == "win8" || l == "metro" || l == "8" || l == "4") return MenuStyle::Win8Metro;
    if (l == "win11" || l == "11" || l == "fluent" || l == "5") return MenuStyle::Win11;
    return MenuStyle::Win7;
}

const char* bg_mode_name(BackgroundMode mode) {
    switch (mode) {
        case BackgroundMode::SkinDefault:      return "SkinDefault";
        case BackgroundMode::SolidColor:       return "SolidColor";
        case BackgroundMode::Gradient:         return "Gradient";
        case BackgroundMode::ImageBmp:         return "ImageBmp";
        case BackgroundMode::DesktopWallpaper: return "DesktopWallpaper";
        default:                               return "SkinDefault";
    }
}

BackgroundMode bg_mode_from_str(const std::string& s) {
    std::string l = lower_copy(s);
    if (l == "solidcolor" || l == "solid" || l == "1") return BackgroundMode::SolidColor;
    if (l == "gradient" || l == "2") return BackgroundMode::Gradient;
    if (l == "imagebmp" || l == "image" || l == "bmp" || l == "3") return BackgroundMode::ImageBmp;
    if (l == "desktopwallpaper" || l == "wallpaper" || l == "4") return BackgroundMode::DesktopWallpaper;
    return BackgroundMode::SkinDefault;
}

const char* search_mode_name(SearchMode mode) {
    switch (mode) {
        case SearchMode::Auto:           return "Auto";
        case SearchMode::MftRawOnly:     return "MftRawOnly";
        case SearchMode::UsnEnumOnly:    return "UsnEnumOnly";
        case SearchMode::ServicePipe:    return "ServicePipe";
        case SearchMode::FilesystemWalk: return "FilesystemWalk";
        default:                         return "Auto";
    }
}

SearchMode search_mode_from_str(const std::string& s) {
    std::string l = lower_copy(s);
    if (l == "mftrawonly" || l == "mft" || l == "1") return SearchMode::MftRawOnly;
    if (l == "usnenumonly" || l == "usn" || l == "2") return SearchMode::UsnEnumOnly;
    if (l == "servicepipe" || l == "service" || l == "3") return SearchMode::ServicePipe;
    if (l == "filesystemwalk" || l == "fs" || l == "4") return SearchMode::FilesystemWalk;
    return SearchMode::Auto;
}

const char* shutdown_action_name(ShutdownAction act) {
    switch (act) {
        case ShutdownAction::Shutdown:       return "Shutdown";
        case ShutdownAction::Restart:        return "Restart";
        case ShutdownAction::RestartApps:    return "RestartApps";
        case ShutdownAction::Sleep:          return "Sleep";
        case ShutdownAction::Hibernate:      return "Hibernate";
        case ShutdownAction::Lock:           return "Lock";
        case ShutdownAction::SignOut:        return "SignOut";
        case ShutdownAction::SwitchUser:     return "SwitchUser";
        case ShutdownAction::HybridShutdown: return "HybridShutdown";
        case ShutdownAction::FullShutdown:   return "FullShutdown";
        default:                             return "Shutdown";
    }
}

ShutdownAction shutdown_action_from_str(const std::string& s) {
    std::string l = lower_copy(s);
    if (l == "hybridshutdown" || l == "hybrid-shutdown" || l == "hybrid" || l == "faststartup") return ShutdownAction::HybridShutdown;
    if (l == "fullshutdown" || l == "full-shutdown" || l == "full" || l == "coldboot") return ShutdownAction::FullShutdown;
    if (l == "restartapps" || l == "hydratedrestart" || l == "rebootapps" || l == "restart-g") return ShutdownAction::RestartApps;
    if (l == "restart" || l == "reboot") return ShutdownAction::Restart;
    if (l == "sleep" || l == "standby") return ShutdownAction::Sleep;
    if (l == "hibernate") return ShutdownAction::Hibernate;
    if (l == "lock") return ShutdownAction::Lock;
    if (l == "signout" || l == "logoff") return ShutdownAction::SignOut;
    if (l == "switchuser") return ShutdownAction::SwitchUser;
    return ShutdownAction::Shutdown;
}

bool settings_load_ini(const std::string& path, OpenShellSettings& out) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;

    std::string section;
    bool cleared_default_feeds = false;
    bool cleared_default_tb_pins = false;
    char buf[1024];
    while (std::fgets(buf, sizeof(buf), fp)) {
        std::string line = trim(buf);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            section = lower_copy(trim(line.substr(1, line.size() - 2)));
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = lower_copy(trim(line.substr(0, eq)));
        std::string val = trim(line.substr(eq + 1));

        if (section == "pinned") {
            if (!val.empty()) out.pinned_items.push_back(val);
            continue;
        }
        if (section == "pinnedtaskbar") {
            if (!cleared_default_tb_pins) { out.taskbar_pinned_apps.clear(); cleared_default_tb_pins = true; }
            if (!val.empty()) out.taskbar_pinned_apps.push_back(val);
            continue;
        }
        if (section == "disabledplugins") {
            if (!val.empty()) out.disabled_plugins.push_back(val);
            continue;
        }
        if (section == "rssfeeds") {
            if (!cleared_default_feeds) { out.rss_feeds.clear(); cleared_default_feeds = true; }
            if (!val.empty()) out.rss_feeds.push_back(val);
            continue;
        }

        if (key == "menustyle") out.menu_style = menu_style_from_str(val);
        else if (key == "skinname") out.skin_name = val;
        else if (key == "skinsdir") out.skins_dir = val;
        else if (key == "backgroundmode") out.bg_mode = bg_mode_from_str(val);
        else if (key == "backgroundcolor1") out.bg_color1_rgb = parse_hex_color(val, out.bg_color1_rgb);
        else if (key == "backgroundcolor2") out.bg_color2_rgb = parse_hex_color(val, out.bg_color2_rgb);
        else if (key == "backgroundimage") out.bg_image_path = val;
        else if (key == "backgroundpreset") out.bg_preset_name = val;
        else if (key == "searchmode") out.search_mode = search_mode_from_str(val);
        else if (key == "searchenabled") out.search_enabled = parse_bool(val);
        else if (key == "searchmatchpath") out.search_match_path = parse_bool(val);
        else if (key == "searchincludehiddensystem") out.search_include_hidden_system = parse_bool(val);
        else if (key == "searchboostprograms") out.search_boost_programs = parse_bool(val);
        else if (key == "searchliveusnupdates") out.search_live_usn_updates = parse_bool(val);
        else if (key == "maxsearchresults") {
            long n = std::strtol(val.c_str(), nullptr, 10);
            if (n > 0 && n <= 1000) out.max_search_results = static_cast<uint32_t>(n);
        }
        else if (key == "includeddrives") out.included_drives = val;
        else if (key == "replacestartbutton") out.replace_start_button = parse_bool(val);
        else if (key == "interceptwinkey") out.intercept_win_key = parse_bool(val);
        else if (key == "customizetaskbar") out.customize_taskbar = parse_bool(val);
        else if (key == "taskbaropacity") {
            long n = std::strtol(val.c_str(), nullptr, 10);
            if (n >= 0 && n <= 255) out.taskbar_opacity = static_cast<uint8_t>(n);
        }
        else if (key == "taskbarcolor") out.taskbar_color_rgb = parse_hex_color(val, out.taskbar_color_rgb);
        else if (key == "taskbarpluginsenabled") out.taskbar_plugins_enabled = parse_bool(val);
        else if (key == "taskbarbuttonlabels") out.taskbar_button_labels = parse_bool(val);
        else if (key == "taskbarheight") {
            long n = std::strtol(val.c_str(), nullptr, 10);
            if (n >= 28 && n <= 240) out.taskbar_height = static_cast<int>(n);
        }
        else if (key == "taskbarlocked") out.taskbar_locked = parse_bool(val);
        else if (key == "startmenuxvirtualgroups") out.start_menu_x_virtual_groups = parse_bool(val);
        else if (key == "startmenuxoneclicklaunch") out.start_menu_x_one_click_launch = parse_bool(val);
        else if (key == "startmenuxfullscreen") out.start_menu_x_fullscreen = parse_bool(val);
        else if (key == "startmenux25places") out.start_menu_x_25_places = parse_bool(val);
        else if (key == "pluginsdir") out.plugins_dir = val;
        else if (key == "rssenabled") out.rss_enabled = parse_bool(val);
        else if (key == "rssrefreshminutes") {
            long n = std::strtol(val.c_str(), nullptr, 10);
            if (n >= 1 && n <= 1440) out.rss_refresh_minutes = static_cast<uint32_t>(n);
        }
        else if (key == "virtualdesktopsenabled") out.virtual_desktops_enabled = parse_bool(val);
        else if (key == "virtualdesktopcount") {
            long n = std::strtol(val.c_str(), nullptr, 10);
            if (n >= 1 && n <= 9) out.virtual_desktop_count = static_cast<uint32_t>(n);
        }
        else if (key == "virtualdesktopwin10native") out.virtual_desktop_win10_native = parse_bool(val);
        else if (key == "dashboardwidgetsenabled") out.dashboard_widgets_enabled = parse_bool(val);
        else if (key == "showrecentprograms") out.show_recent_programs = parse_bool(val);
        else if (key == "maxrecentprograms") {
            long n = std::strtol(val.c_str(), nullptr, 10);
            if (n >= 0 && n <= 50) out.max_recent_programs = static_cast<uint32_t>(n);
        }
        else if (key == "showrunitem") out.show_run_item = parse_bool(val);
        else if (key == "showuserpicture") out.show_user_picture = parse_bool(val);
        else if (key == "win11centermenu") out.win11_center_menu = parse_bool(val);
        else if (key == "defaultshutdown") out.default_shutdown = shutdown_action_from_str(val);
        else if (key == "explorerupbutton") out.explorer_up_button = parse_bool(val);
        else if (key == "explorerstatusbar") out.explorer_status_bar = parse_bool(val);
        else if (key == "explorerbackspaceup") out.explorer_backspace_up = parse_bool(val);
        else if (key == "doubleescforceclose") out.double_esc_force_close = parse_bool(val);
        else if (key == "doubleesctrustedinstaller") out.double_esc_trusted_installer = parse_bool(val);
        else if (key == "doubleescwindowms") {
            long n = std::strtol(val.c_str(), nullptr, 10);
            if (n >= 120 && n <= 1500) out.double_esc_window_ms = static_cast<uint32_t>(n);
        }
        else if (key == "independentshellmode") out.independent_shell_mode = parse_bool(val);
        else if (key == "independenttaskbar") out.independent_taskbar = parse_bool(val);
        else if (key == "dragtocreatewidget") out.drag_to_create_widget = parse_bool(val);
        else if (key == "desktopwallmode") out.desktop_wall_mode = bg_mode_from_str(val);
        else if (key == "desktopwallc1") out.desktop_wall_c1 = parse_hex_color(val, out.desktop_wall_c1);
        else if (key == "desktopwallc2") out.desktop_wall_c2 = parse_hex_color(val, out.desktop_wall_c2);
        else if (key == "desktopwallbmp") out.desktop_wall_bmp = val;
        else if (key == "powertoysenabled") out.powertoys_enabled = parse_bool(val);
        else if (key == "powertoyshotkeys") out.powertoys_hotkeys = parse_bool(val);
        else if (key == "powertoysawake") out.powertoys_awake = parse_bool(val);
        else if (key == "fancyzoneslayout") {
            long n = std::strtol(val.c_str(), nullptr, 10);
            if (n >= 0 && n <= 4) out.fancyzones_layout_idx = static_cast<uint32_t>(n);
        }
        else if (key == "settingsdarkmode") out.settings_dark_mode = parse_bool(val);
        else if (key == "startbuttonopenonmouseup") out.start_button_open_on_mouse_up = parse_bool(val);
        else if (key == "taskbarfullscreenhide") out.taskbar_fullscreen_hide = parse_bool(val);
        else if (key == "showgodmode") out.show_god_mode = parse_bool(val);
        else if (key == "includedfolders") out.included_folders = val;
        else if (key == "taskbaredge") out.taskbar_edge = taskbar_edge_from_str(val);
        else if (key == "taskbarautohide") out.taskbar_autohide = parse_bool(val);
        else if (key == "taskbarislandmode") out.taskbar_island_mode = parse_bool(val);
        else if (key == "multimonitorshell") out.multi_monitor_shell = parse_bool(val);
        else if (key == "proceduralwallpaper") out.procedural_wallpaper = procedural_wallpaper_from_str(val);
        else if (key == "nightlightstrength") {
            long n = std::strtol(val.c_str(), nullptr, 10);
            if (n >= 0 && n <= 100) out.night_light_strength = static_cast<uint32_t>(n);
        }
        else if (key == "realiconsenabled") out.real_icons_enabled = parse_bool(val);
        else if (key == "clipboardhistoryenabled") out.clipboard_history_enabled = parse_bool(val);
        else if (key == "weathercity") out.weather_city = val;
        else if (key == "weatherlat") out.weather_lat = std::strtod(val.c_str(), nullptr);
        else if (key == "weatherlon") out.weather_lon = std::strtod(val.c_str(), nullptr);
        else if (key == "workspaceprofile") out.active_workspace_profile = val;
    }

    std::fclose(fp);
    return true;
}

const char* taskbar_edge_name(TaskbarEdge edge) {
    switch (edge) {
        case TaskbarEdge::Top:   return "Top";
        case TaskbarEdge::Left:  return "Left";
        case TaskbarEdge::Right: return "Right";
        case TaskbarEdge::Bottom: default: return "Bottom";
    }
}

TaskbarEdge taskbar_edge_from_str(const std::string& s) {
    std::string l = lower_copy(trim(s));
    if (l == "top")   return TaskbarEdge::Top;
    if (l == "left")  return TaskbarEdge::Left;
    if (l == "right") return TaskbarEdge::Right;
    return TaskbarEdge::Bottom;
}

const char* procedural_wallpaper_name(ProceduralWallpaper pw) {
    switch (pw) {
        case ProceduralWallpaper::Starfield:    return "Starfield";
        case ProceduralWallpaper::MatrixRain:   return "MatrixRain";
        case ProceduralWallpaper::AuroraWaves:  return "AuroraWaves";
        case ProceduralWallpaper::AudioCpuWave: return "AudioCpuWave";
        case ProceduralWallpaper::None: default: return "None";
    }
}

ProceduralWallpaper procedural_wallpaper_from_str(const std::string& s) {
    std::string l = lower_copy(trim(s));
    if (l == "starfield" || l == "stars")      return ProceduralWallpaper::Starfield;
    if (l == "matrixrain" || l == "matrix")    return ProceduralWallpaper::MatrixRain;
    if (l == "aurorawaves" || l == "aurora")   return ProceduralWallpaper::AuroraWaves;
    if (l == "audiocpuwave" || l == "wave")    return ProceduralWallpaper::AudioCpuWave;
    return ProceduralWallpaper::None;
}

bool settings_save_ini(const std::string& path, const OpenShellSettings& s) {
    FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;

    std::fprintf(fp, "; UltraShell Zero-Dependency Configuration\n");
    std::fprintf(fp, "[General]\n");
    std::fprintf(fp, "MenuStyle=%s\n", menu_style_name(s.menu_style));
    std::fprintf(fp, "SkinName=%s\n", s.skin_name.c_str());
    std::fprintf(fp, "SkinsDir=%s\n", s.skins_dir.c_str());
    std::fprintf(fp, "ShowRecentPrograms=%d\n", s.show_recent_programs ? 1 : 0);
    std::fprintf(fp, "MaxRecentPrograms=%u\n", s.max_recent_programs);
    std::fprintf(fp, "ShowRunItem=%d\n", s.show_run_item ? 1 : 0);
    std::fprintf(fp, "ShowUserPicture=%d\n", s.show_user_picture ? 1 : 0);
    std::fprintf(fp, "Win11CenterMenu=%d\n", s.win11_center_menu ? 1 : 0);
    std::fprintf(fp, "DefaultShutdown=%s\n", shutdown_action_name(s.default_shutdown));

    std::fprintf(fp, "\n[Background]\n");
    std::fprintf(fp, "BackgroundMode=%s\n", bg_mode_name(s.bg_mode));
    std::fprintf(fp, "BackgroundPreset=%s\n", s.bg_preset_name.c_str());
    std::fprintf(fp, "BackgroundColor1=#%06X\n", s.bg_color1_rgb & 0xFFFFFFU);
    std::fprintf(fp, "BackgroundColor2=#%06X\n", s.bg_color2_rgb & 0xFFFFFFU);
    std::fprintf(fp, "BackgroundImage=%s\n", s.bg_image_path.c_str());

    std::fprintf(fp, "\n[Shell]\n");
    std::fprintf(fp, "IndependentShellMode=%d\n", s.independent_shell_mode ? 1 : 0);
    std::fprintf(fp, "IndependentTaskbar=%d\n", s.independent_taskbar ? 1 : 0);
    std::fprintf(fp, "DragToCreateWidget=%d\n", s.drag_to_create_widget ? 1 : 0);
    std::fprintf(fp, "DesktopWallMode=%s\n", bg_mode_name(s.desktop_wall_mode));
    std::fprintf(fp, "DesktopWallC1=#%06X\n", s.desktop_wall_c1 & 0xFFFFFFU);
    std::fprintf(fp, "DesktopWallC2=#%06X\n", s.desktop_wall_c2 & 0xFFFFFFU);
    std::fprintf(fp, "DesktopWallBmp=%s\n", s.desktop_wall_bmp.c_str());

    std::fprintf(fp, "\n[Search]\n");
    std::fprintf(fp, "SearchEnabled=%d\n", s.search_enabled ? 1 : 0);
    std::fprintf(fp, "SearchMode=%s\n", search_mode_name(s.search_mode));
    std::fprintf(fp, "SearchMatchPath=%d\n", s.search_match_path ? 1 : 0);
    std::fprintf(fp, "SearchIncludeHiddenSystem=%d\n", s.search_include_hidden_system ? 1 : 0);
    std::fprintf(fp, "SearchBoostPrograms=%d\n", s.search_boost_programs ? 1 : 0);
    std::fprintf(fp, "SearchLiveUsnUpdates=%d\n", s.search_live_usn_updates ? 1 : 0);
    std::fprintf(fp, "MaxSearchResults=%u\n", s.max_search_results);
    std::fprintf(fp, "IncludedDrives=%s\n", s.included_drives.c_str());

    std::fprintf(fp, "\n[Taskbar]\n");
    std::fprintf(fp, "ReplaceStartButton=%d\n", s.replace_start_button ? 1 : 0);
    std::fprintf(fp, "InterceptWinKey=%d\n", s.intercept_win_key ? 1 : 0);
    std::fprintf(fp, "CustomizeTaskbar=%d\n", s.customize_taskbar ? 1 : 0);
    std::fprintf(fp, "TaskbarOpacity=%u\n", static_cast<unsigned>(s.taskbar_opacity));
    std::fprintf(fp, "TaskbarColor=#%06X\n", s.taskbar_color_rgb & 0xFFFFFFU);
    std::fprintf(fp, "TaskbarPluginsEnabled=%d\n", s.taskbar_plugins_enabled ? 1 : 0);
    std::fprintf(fp, "TaskbarButtonLabels=%d\n", s.taskbar_button_labels ? 1 : 0);
    std::fprintf(fp, "TaskbarHeight=%d\n", s.taskbar_height);
    std::fprintf(fp, "TaskbarLocked=%d\n", s.taskbar_locked ? 1 : 0);
    std::fprintf(fp, "PluginsDir=%s\n", s.plugins_dir.c_str());

    std::fprintf(fp, "\n[StartMenuX]\n");
    std::fprintf(fp, "StartMenuXVirtualGroups=%d\n", s.start_menu_x_virtual_groups ? 1 : 0);
    std::fprintf(fp, "StartMenuXOneClickLaunch=%d\n", s.start_menu_x_one_click_launch ? 1 : 0);
    std::fprintf(fp, "StartMenuXFullscreen=%d\n", s.start_menu_x_fullscreen ? 1 : 0);
    std::fprintf(fp, "StartMenuX25Places=%d\n", s.start_menu_x_25_places ? 1 : 0);

    std::fprintf(fp, "\n[RSS]\n");
    std::fprintf(fp, "RssEnabled=%d\n", s.rss_enabled ? 1 : 0);
    std::fprintf(fp, "RssRefreshMinutes=%u\n", s.rss_refresh_minutes);

    std::fprintf(fp, "\n[VirtualDesktops]\n");
    std::fprintf(fp, "VirtualDesktopsEnabled=%d\n", s.virtual_desktops_enabled ? 1 : 0);
    std::fprintf(fp, "VirtualDesktopCount=%u\n", s.virtual_desktop_count);
    std::fprintf(fp, "VirtualDesktopWin10Native=%d\n", s.virtual_desktop_win10_native ? 1 : 0);
    std::fprintf(fp, "DashboardWidgetsEnabled=%d\n", s.dashboard_widgets_enabled ? 1 : 0);

    std::fprintf(fp, "\n[Explorer]\n");
    std::fprintf(fp, "ExplorerUpButton=%d\n", s.explorer_up_button ? 1 : 0);
    std::fprintf(fp, "ExplorerStatusBar=%d\n", s.explorer_status_bar ? 1 : 0);
    std::fprintf(fp, "ExplorerBackspaceUp=%d\n", s.explorer_backspace_up ? 1 : 0);
    std::fprintf(fp, "DoubleEscForceClose=%d\n", s.double_esc_force_close ? 1 : 0);
    std::fprintf(fp, "DoubleEscTrustedInstaller=%d\n", s.double_esc_trusted_installer ? 1 : 0);
    std::fprintf(fp, "DoubleEscWindowMs=%u\n", s.double_esc_window_ms);

    std::fprintf(fp, "\n[PowerToys]\n");
    std::fprintf(fp, "PowerToysEnabled=%d\n", s.powertoys_enabled ? 1 : 0);
    std::fprintf(fp, "PowerToysHotkeys=%d\n", s.powertoys_hotkeys ? 1 : 0);
    std::fprintf(fp, "PowerToysAwake=%d\n", s.powertoys_awake ? 1 : 0);
    std::fprintf(fp, "FancyZonesLayout=%u\n", s.fancyzones_layout_idx);
    std::fprintf(fp, "SettingsDarkMode=%d\n", s.settings_dark_mode ? 1 : 0);
    std::fprintf(fp, "StartButtonOpenOnMouseUp=%d\n", s.start_button_open_on_mouse_up ? 1 : 0);
    std::fprintf(fp, "TaskbarFullscreenHide=%d\n", s.taskbar_fullscreen_hide ? 1 : 0);
    std::fprintf(fp, "ShowGodMode=%d\n", s.show_god_mode ? 1 : 0);
    if (!s.included_folders.empty()) std::fprintf(fp, "IncludedFolders=%s\n", s.included_folders.c_str());

    std::fprintf(fp, "\n[Omni]\n");
    std::fprintf(fp, "TaskbarEdge=%s\n", taskbar_edge_name(s.taskbar_edge));
    std::fprintf(fp, "TaskbarAutoHide=%d\n", s.taskbar_autohide ? 1 : 0);
    std::fprintf(fp, "TaskbarIslandMode=%d\n", s.taskbar_island_mode ? 1 : 0);
    std::fprintf(fp, "MultiMonitorShell=%d\n", s.multi_monitor_shell ? 1 : 0);
    std::fprintf(fp, "ProceduralWallpaper=%s\n", procedural_wallpaper_name(s.procedural_wallpaper));
    std::fprintf(fp, "NightLightStrength=%u\n", s.night_light_strength);
    std::fprintf(fp, "RealIconsEnabled=%d\n", s.real_icons_enabled ? 1 : 0);
    std::fprintf(fp, "ClipboardHistoryEnabled=%d\n", s.clipboard_history_enabled ? 1 : 0);
    std::fprintf(fp, "WeatherCity=%s\n", s.weather_city.c_str());
    std::fprintf(fp, "WeatherLat=%.4f\n", s.weather_lat);
    std::fprintf(fp, "WeatherLon=%.4f\n", s.weather_lon);
    std::fprintf(fp, "WorkspaceProfile=%s\n", s.active_workspace_profile.c_str());

    if (!s.taskbar_pinned_apps.empty()) {
        std::fprintf(fp, "\n[PinnedTaskbar]\n");
        for (size_t i = 0; i < s.taskbar_pinned_apps.size(); ++i) {
            std::fprintf(fp, "App%zu=%s\n", i, s.taskbar_pinned_apps[i].c_str());
        }
    }

    if (!s.rss_feeds.empty()) {
        std::fprintf(fp, "\n[RssFeeds]\n");
        for (size_t i = 0; i < s.rss_feeds.size(); ++i) {
            std::fprintf(fp, "Feed%zu=%s\n", i, s.rss_feeds[i].c_str());
        }
    }
    if (!s.pinned_items.empty()) {
        std::fprintf(fp, "\n[Pinned]\n");
        for (size_t i = 0; i < s.pinned_items.size(); ++i) {
            std::fprintf(fp, "Item%zu=%s\n", i, s.pinned_items[i].c_str());
        }
    }
    if (!s.disabled_plugins.empty()) {
        std::fprintf(fp, "\n[DisabledPlugins]\n");
        for (size_t i = 0; i < s.disabled_plugins.size(); ++i) {
            std::fprintf(fp, "Plugin%zu=%s\n", i, s.disabled_plugins[i].c_str());
        }
    }

    std::fclose(fp);
    return true;
}

#ifdef _WIN32
std::string settings_default_path_win32() {
    char appdata[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_APPDATA, nullptr, 0, appdata))) {
        std::string dir = std::string(appdata) + "\\UltraShell";
        CreateDirectoryA(dir.c_str(), nullptr);
        return dir + "\\settings.ini";
    }
    return "ultrashell.ini";
}
#endif

} // namespace openshell
