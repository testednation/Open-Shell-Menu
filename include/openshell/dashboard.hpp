/*
 * UltraShell Zero-Dependency Reimplementation
 * Tesla / OpenDeck-Style Dashboard & Per-Desktop Widgets Core Model (Pure C++20)
 *
 * Manages:
 *  - Programmable OpenDeck action pads (global or per-virtual-desktop)
 *  - Independent desktop widgets pinned to specific Virtual Desktops (0..8)
 *    or pinned across all desktops (-1)
 *  - Zero-dependency INI persistence (%APPDATA%\UltraShell\dashboard.ini)
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace openshell {

enum class WidgetKind : uint8_t {
    ClockTelemetry  = 0,  /* Tesla instrument cluster: digital clock, date, CPU/RAM bars + sparkline */
    OpenDeck        = 1,  /* Interactive OpenDeck programmable macro/launcher pad grid */
    RssFeed         = 2,  /* Live RSS/Atom headlines feed card */
    MftQuickSearch  = 3,  /* Instant local NTFS $MFT search & status card */
    VirtualDesktops = 4,  /* Interactive virtual desktop switcher & workspace card */
    MediaControls   = 5,  /* Tesla-style media transport & volume strip */
    StickyNote      = 6,  /* Custom per-desktop note card */
    AppLauncher     = 7,  /* Custom dragged app/file/folder launcher widget */
    Pomodoro        = 8,  /* Focus Pomodoro timer + World Clocks (UTC/NYC/LON/TYO) */
    NetMonitor      = 9,  /* Live network bandwidth sparkline + ping latency monitor */
    Weather         = 10, /* Zero-dep Open-Meteo weather card (no API key needed) */
    FolderPortal    = 11, /* Fences-style collapsible desktop folder box showing live files */
    ActivityFeed    = 12  /* Live NTFS $MFT / USN Journal file-activity heatmap widget */
};

enum class DeckActionKind : uint8_t {
    LaunchTarget   = 0,  /* ShellExecute / launch executable or path */
    OpenUrl        = 1,  /* Open http/https URL in default browser */
    OpenMftSearch  = 2,  /* Open UltraShell Start Menu focused on MFT search (optional query payload) */
    SwitchDesktop  = 3,  /* Switch to virtual desktop index (payload = "0".."8" or "next"/"prev") */
    MediaPlayPause = 4,  /* VK_MEDIA_PLAY_PAUSE */
    MediaNext      = 5,  /* VK_MEDIA_NEXT_TRACK */
    MediaPrev      = 6,  /* VK_MEDIA_PREV_TRACK */
    VolumeMute     = 7,  /* VK_VOLUME_MUTE */
    VolumeDown     = 8,  /* VK_VOLUME_DOWN */
    VolumeUp       = 9,  /* VK_VOLUME_UP */
    LockPc         = 10, /* LockWorkStation() */
    OpenSettings   = 11, /* Open UltraShell Settings */
    ToggleWidgets  = 12, /* Show/hide floating per-desktop widgets */
    MacroChain     = 13  /* Multi-step macro sequence e.g. "desktop:1;launch:cmd.exe;zone:0;mute" */
};

struct DeckPad {
    uint32_t       id = 0;
    std::string    label;
    std::string    sublabel;
    std::string    glyph;          /* Short crisp ASCII badge e.g. "MFT", "CMD", "PLAY" */
    DeckActionKind action = DeckActionKind::LaunchTarget;
    std::string    payload;
    uint32_t       accent_rgb = 0x00A8E8U;
    int32_t        desktop_idx = -1; /* -1 = visible on all desktops; 0..8 = desktop-specific */
    std::string    app_profile_exe;  /* Empty = global; else auto-shown when foreground exe matches */
};

struct DesktopWidget {
    uint32_t    id = 0;
    WidgetKind  kind = WidgetKind::ClockTelemetry;
    std::string title;
    int32_t     desktop_idx = 0;   /* -1 = pinned on ALL desktops; 0..8 = specific Virtual Desktop */
    int32_t     x = 40;
    int32_t     y = 40;
    int32_t     w = 320;
    int32_t     h = 180;
    uint32_t    accent_rgb = 0x00B4D8U;
    std::string note_text;         /* Note body for StickyNote, target path for AppLauncher/FolderPortal */
    bool        visible = true;
};

const char* widget_kind_name(WidgetKind k);
WidgetKind  widget_kind_from_str(const std::string& s);
const char* widget_kind_display(WidgetKind k);

const char*    deck_action_name(DeckActionKind a);
DeckActionKind deck_action_from_str(const std::string& s);

/* Parse a MacroChain payload ("step1;step2;...") into ordered trimmed steps */
std::vector<std::string> parse_macro_steps(const std::string& payload);

class DashboardConfig {
public:
    DashboardConfig();

    /* Populate curated multi-desktop widget layout + 12 Tesla/OpenDeck pads */
    void load_defaults();

    const std::vector<DesktopWidget>& widgets() const { return widgets_; }
    std::vector<DesktopWidget>&       widgets()       { return widgets_; }
    const std::vector<DeckPad>&       pads()    const { return pads_; }
    std::vector<DeckPad>&             pads()          { return pads_; }

    /* Return pointers to visible widgets assigned to active_desktop (or pinned to all: -1) */
    std::vector<const DesktopWidget*> widgets_for_desktop(uint32_t active_desktop) const;
    size_t count_widgets_on_desktop(uint32_t desktop_idx, bool include_pinned = true) const;

    /* Return pointers to OpenDeck pads visible on active_desktop (and optionally matching foreground exe) */
    std::vector<const DeckPad*> pads_for_desktop(uint32_t active_desktop) const;
    std::vector<const DeckPad*> pads_for_context(uint32_t active_desktop, const std::string& foreground_exe) const;

    /* Widget mutations */
    uint32_t       add_widget(DesktopWidget w);
    uint32_t       add_widget_from_drag(WidgetKind kind, int32_t desktop_idx,
                                        int32_t x1, int32_t y1, int32_t x2, int32_t y2,
                                        const std::string& custom_title = "",
                                        const std::string& note_or_target = "");
    bool           remove_widget(uint32_t widget_id);
    DesktopWidget* find_widget(uint32_t widget_id);
    bool           move_widget(uint32_t widget_id, int32_t x, int32_t y);
    bool           resize_widget(uint32_t widget_id, int32_t w, int32_t h);
    bool           assign_widget_desktop(uint32_t widget_id, int32_t desktop_idx);
    bool           set_widget_visible(uint32_t widget_id, bool visible);
    bool           set_widget_note(uint32_t widget_id, const std::string& text);

    /* Pad mutations */
    uint32_t add_pad(DeckPad p);
    bool     remove_pad(uint32_t pad_id);

    /* Zero-dependency INI persistence */
    bool save_ini(const std::string& path) const;
    bool load_ini(const std::string& path);

private:
    uint32_t                   next_widget_id_ = 1;
    uint32_t                   next_pad_id_    = 1;
    std::vector<DesktopWidget> widgets_;
    std::vector<DeckPad>       pads_;
};

} // namespace openshell
