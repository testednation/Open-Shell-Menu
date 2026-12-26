/*
 * UltraShell Zero-Dependency Reimplementation
 * Tesla / OpenDeck-Style Dashboard & Per-Desktop Widgets Core Implementation
 */
#include "openshell/dashboard.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace openshell {

namespace {

std::string trim_copy(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string lower_copy(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

uint32_t parse_hex_rgb(const std::string& v, uint32_t fallback) {
    std::string s = trim_copy(v);
    if (!s.empty() && s[0] == '#') s.erase(0, 1);
    if (s.size() >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s.erase(0, 2);
    if (s.empty()) return fallback;
    char* end = nullptr;
    unsigned long n = std::strtoul(s.c_str(), &end, 16);
    if (end == s.c_str()) return fallback;
    return static_cast<uint32_t>(n & 0xFFFFFFUL);
}

std::string escape_note(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\n') out += "\\n";
        else if (c == '\r') continue;
        else out.push_back(c);
    }
    return out;
}

std::string unescape_note(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size() && s[i + 1] == 'n') {
            out.push_back('\n');
            ++i;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

} // namespace

const char* widget_kind_name(WidgetKind k) {
    switch (k) {
        case WidgetKind::ClockTelemetry:  return "ClockTelemetry";
        case WidgetKind::OpenDeck:        return "OpenDeck";
        case WidgetKind::RssFeed:         return "RssFeed";
        case WidgetKind::MftQuickSearch:  return "MftQuickSearch";
        case WidgetKind::VirtualDesktops: return "VirtualDesktops";
        case WidgetKind::MediaControls:   return "MediaControls";
        case WidgetKind::StickyNote:      return "StickyNote";
        case WidgetKind::AppLauncher:     return "AppLauncher";
        case WidgetKind::Pomodoro:        return "Pomodoro";
        case WidgetKind::NetMonitor:      return "NetMonitor";
        case WidgetKind::Weather:         return "Weather";
        case WidgetKind::FolderPortal:    return "FolderPortal";
        case WidgetKind::ActivityFeed:    return "ActivityFeed";
    }
    return "ClockTelemetry";
}

WidgetKind widget_kind_from_str(const std::string& s) {
    std::string l = lower_copy(trim_copy(s));
    if (l == "opendeck" || l == "deck")             return WidgetKind::OpenDeck;
    if (l == "rssfeed" || l == "rss")               return WidgetKind::RssFeed;
    if (l == "mftquicksearch" || l == "mft")        return WidgetKind::MftQuickSearch;
    if (l == "virtualdesktops" || l == "desktops")  return WidgetKind::VirtualDesktops;
    if (l == "mediacontrols" || l == "media")       return WidgetKind::MediaControls;
    if (l == "stickynote" || l == "note")           return WidgetKind::StickyNote;
    if (l == "applauncher" || l == "app")           return WidgetKind::AppLauncher;
    if (l == "pomodoro" || l == "focus")            return WidgetKind::Pomodoro;
    if (l == "netmonitor" || l == "network")        return WidgetKind::NetMonitor;
    if (l == "weather")                             return WidgetKind::Weather;
    if (l == "folderportal" || l == "fences")       return WidgetKind::FolderPortal;
    if (l == "activityfeed" || l == "usn")          return WidgetKind::ActivityFeed;
    return WidgetKind::ClockTelemetry;
}

const char* widget_kind_display(WidgetKind k) {
    switch (k) {
        case WidgetKind::ClockTelemetry:  return "Tesla Clock & Telemetry";
        case WidgetKind::OpenDeck:        return "OpenDeck Action Pads";
        case WidgetKind::RssFeed:         return "Live RSS News Feed";
        case WidgetKind::MftQuickSearch:  return "NTFS $MFT Quick Search";
        case WidgetKind::VirtualDesktops: return "Virtual Desktops Pager";
        case WidgetKind::MediaControls:   return "Media & Audio Controls";
        case WidgetKind::StickyNote:      return "Desktop Sticky Note";
        case WidgetKind::AppLauncher:     return "App / File Launcher";
        case WidgetKind::Pomodoro:        return "Pomodoro & World Clocks";
        case WidgetKind::NetMonitor:      return "Network Speed & Ping";
        case WidgetKind::Weather:         return "Live Weather (Open-Meteo)";
        case WidgetKind::FolderPortal:    return "Folder Portal (Fences)";
        case WidgetKind::ActivityFeed:    return "Live $MFT Activity Feed";
    }
    return "Clock & Telemetry";
}

const char* deck_action_name(DeckActionKind a) {
    switch (a) {
        case DeckActionKind::LaunchTarget:   return "LaunchTarget";
        case DeckActionKind::OpenUrl:        return "OpenUrl";
        case DeckActionKind::OpenMftSearch:  return "OpenMftSearch";
        case DeckActionKind::SwitchDesktop:  return "SwitchDesktop";
        case DeckActionKind::MediaPlayPause: return "MediaPlayPause";
        case DeckActionKind::MediaNext:      return "MediaNext";
        case DeckActionKind::MediaPrev:      return "MediaPrev";
        case DeckActionKind::VolumeMute:     return "VolumeMute";
        case DeckActionKind::VolumeDown:     return "VolumeDown";
        case DeckActionKind::VolumeUp:       return "VolumeUp";
        case DeckActionKind::LockPc:         return "LockPc";
        case DeckActionKind::OpenSettings:   return "OpenSettings";
        case DeckActionKind::ToggleWidgets:  return "ToggleWidgets";
        case DeckActionKind::MacroChain:     return "MacroChain";
    }
    return "LaunchTarget";
}

DeckActionKind deck_action_from_str(const std::string& s) {
    std::string l = lower_copy(trim_copy(s));
    if (l == "openurl")        return DeckActionKind::OpenUrl;
    if (l == "openmftsearch")  return DeckActionKind::OpenMftSearch;
    if (l == "switchdesktop")  return DeckActionKind::SwitchDesktop;
    if (l == "mediaplaypause") return DeckActionKind::MediaPlayPause;
    if (l == "medianext")      return DeckActionKind::MediaNext;
    if (l == "mediaprev")      return DeckActionKind::MediaPrev;
    if (l == "volumemute")     return DeckActionKind::VolumeMute;
    if (l == "volumedown")     return DeckActionKind::VolumeDown;
    if (l == "volumeup")       return DeckActionKind::VolumeUp;
    if (l == "lockpc")         return DeckActionKind::LockPc;
    if (l == "opensettings")   return DeckActionKind::OpenSettings;
    if (l == "togglewidgets")  return DeckActionKind::ToggleWidgets;
    if (l == "macrochain" || l == "macro") return DeckActionKind::MacroChain;
    return DeckActionKind::LaunchTarget;
}

std::vector<std::string> parse_macro_steps(const std::string& payload) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos < payload.size()) {
        size_t semi = payload.find(';', pos);
        std::string tok = trim_copy(semi == std::string::npos ? payload.substr(pos) : payload.substr(pos, semi - pos));
        if (!tok.empty()) out.push_back(std::move(tok));
        if (semi == std::string::npos) break;
        pos = semi + 1;
    }
    return out;
}

DashboardConfig::DashboardConfig() {
    load_defaults();
}

void DashboardConfig::load_defaults() {
    widgets_.clear();
    pads_.clear();
    next_widget_id_ = 1;
    next_pad_id_ = 1;

    /* --- Per-Desktop Curated Floating Widgets --- */

    /* Desktop 1 (index 0): Main Command Deck */
    add_widget({0, WidgetKind::ClockTelemetry, "Drive Cluster", 0, 36, 64, 340, 176, 0x00B4D8U, "", true});
    add_widget({0, WidgetKind::OpenDeck,       "OpenDeck Quick Pads", 0, 396, 64, 380, 176, 0x3B82F6U, "", true});
    add_widget({0, WidgetKind::RssFeed,        "Live RSS Feed", 0, 36, 258, 340, 162, 0xF97316U, "", true});
    add_widget({0, WidgetKind::MftQuickSearch, "NTFS $MFT Search", 0, 396, 258, 380, 162, 0x10B981U, "", true});
    add_widget({0, WidgetKind::Weather,        "Local Weather", 0, 796, 64, 280, 126, 0x38BDF8U, "Vancouver", true});
    add_widget({0, WidgetKind::NetMonitor,     "Network & Ping", 0, 796, 206, 280, 126, 0x22C55EU, "", true});
    add_widget({0, WidgetKind::ActivityFeed,   "$MFT Live Activity", 0, 796, 348, 280, 140, 0xA855F7U, "", true});

    /* Desktop 2 (index 1): Work & Engineering */
    add_widget({0, WidgetKind::Pomodoro,       "Focus Pomodoro & Clocks", 1, 36, 64, 320, 172, 0xF43F5EU, "", true});
    add_widget({0, WidgetKind::StickyNote,     "Work Sprint Notes", 1, 376, 64, 340, 172, 0xF59E0BU,
        "- UltraShell v6.0 Omni Edition\n- Alt+Space Omni Launcher | Ctrl+Shift+V Clipboard\n- Drag folder to desktop for Folder Portal", true});
    add_widget({0, WidgetKind::FolderPortal,   "Workspace Folder Portal", 1, 36, 254, 380, 172, 0x0EA5E9U, "C:\\", true});

    /* Desktop 3 (index 2): Media & News Lounge */
    add_widget({0, WidgetKind::MediaControls,  "Tesla Media Deck", 2, 36, 64, 360, 164, 0xE11D48U, "", true});
    add_widget({0, WidgetKind::RssFeed,        "Media & Tech Headlines", 2, 416, 64, 360, 164, 0xF97316U, "", true});

    /* Desktop 4 (index 3): Clean Focus */
    add_widget({0, WidgetKind::MftQuickSearch, "Focus MFT Finder", 3, 36, 64, 350, 148, 0x06B6D4U, "", true});

    /* Pinned across ALL desktops (-1): Compact Virtual Desktops Switcher */
    add_widget({0, WidgetKind::VirtualDesktops, "Workspaces", -1, 36, 440, 340, 88, 0x6366F1U, "", true});

    /* --- 12 Default Tesla / OpenDeck Programmable Action & Macro Pads --- */
    add_pad({0, "MFT Search",   "Instant NTFS",  "MFT",  DeckActionKind::OpenMftSearch,  "",             0x10B981U, -1, ""});
    add_pad({0, "Terminal",     "cmd.exe",       "CMD",  DeckActionKind::LaunchTarget,   "cmd.exe",      0x3B82F6U, -1, ""});
    add_pad({0, "Explorer",     "This PC",       "DIR",  DeckActionKind::LaunchTarget,   "explorer.exe", 0x0EA5E9U, -1, ""});
    add_pad({0, "Dev Macro",    "Desk2 + CMD",   "MAC",  DeckActionKind::MacroChain,     "desktop:1;launch:cmd.exe;zone:0", 0xA855F7U, -1, ""});

    add_pad({0, "Play / Pause", "Media Deck",    "PLAY", DeckActionKind::MediaPlayPause, "",             0xE11D48U, -1, ""});
    add_pad({0, "Prev Track",   "Rewind",        "PREV", DeckActionKind::MediaPrev,      "",             0xEC4899U, -1, ""});
    add_pad({0, "Next Track",   "Skip",          "NEXT", DeckActionKind::MediaNext,      "",             0xEC4899U, -1, ""});
    add_pad({0, "Mute Audio",   "Toggle Mute",   "MUTE", DeckActionKind::VolumeMute,     "",             0xF59E0BU, -1, ""});

    add_pad({0, "Notepad",      "Quick Edit",    "NOTE", DeckActionKind::LaunchTarget,   "notepad.exe",  0x14B8A6U, -1, ""});
    add_pad({0, "Next Desktop", "Workspace >",   "DESK", DeckActionKind::SwitchDesktop,  "next",         0x8B5CF6U, -1, ""});
    add_pad({0, "Widgets",      "Show / Hide",   "WDGT", DeckActionKind::ToggleWidgets,  "",             0x06B6D4U, -1, ""});
    add_pad({0, "Lock PC",      "Secure",        "LOCK", DeckActionKind::LockPc,         "",             0x64748BU, -1, ""});
}

std::vector<const DesktopWidget*> DashboardConfig::widgets_for_desktop(uint32_t active_desktop) const {
    std::vector<const DesktopWidget*> out;
    for (const auto& w : widgets_) {
        if (!w.visible) continue;
        if (w.desktop_idx < 0 || w.desktop_idx == static_cast<int32_t>(active_desktop)) {
            out.push_back(&w);
        }
    }
    return out;
}

size_t DashboardConfig::count_widgets_on_desktop(uint32_t desktop_idx, bool include_pinned) const {
    size_t n = 0;
    for (const auto& w : widgets_) {
        if (!w.visible) continue;
        if (w.desktop_idx == static_cast<int32_t>(desktop_idx) || (include_pinned && w.desktop_idx < 0)) {
            ++n;
        }
    }
    return n;
}

std::vector<const DeckPad*> DashboardConfig::pads_for_desktop(uint32_t active_desktop) const {
    return pads_for_context(active_desktop, "");
}

std::vector<const DeckPad*> DashboardConfig::pads_for_context(uint32_t active_desktop, const std::string& foreground_exe) const {
    std::string fg = lower_copy(trim_copy(foreground_exe));
    std::vector<const DeckPad*> app_specific;
    std::vector<const DeckPad*> general;
    for (const auto& p : pads_) {
        if (p.desktop_idx >= 0 && p.desktop_idx != static_cast<int32_t>(active_desktop)) continue;
        if (!p.app_profile_exe.empty()) {
            if (!fg.empty() && lower_copy(p.app_profile_exe) == fg) app_specific.push_back(&p);
        } else {
            general.push_back(&p);
        }
    }
    app_specific.insert(app_specific.end(), general.begin(), general.end());
    return app_specific;
}

uint32_t DashboardConfig::add_widget(DesktopWidget w) {
    if (w.id == 0) {
        w.id = next_widget_id_++;
    } else if (w.id >= next_widget_id_) {
        next_widget_id_ = w.id + 1;
    }
    if (w.w < 160) w.w = 160;
    if (w.h < 72)  w.h = 72;
    if (w.desktop_idx < -1) w.desktop_idx = -1;
    if (w.desktop_idx > 8)  w.desktop_idx = 8;
    if (w.title.empty()) w.title = widget_kind_display(w.kind);
    widgets_.push_back(std::move(w));
    return widgets_.back().id;
}

uint32_t DashboardConfig::add_widget_from_drag(
    WidgetKind kind, int32_t desktop_idx,
    int32_t x1, int32_t y1, int32_t x2, int32_t y2,
    const std::string& custom_title, const std::string& note_or_target)
{
    int32_t left = std::min(x1, x2);
    int32_t top  = std::min(y1, y2);
    int32_t w    = std::max<int32_t>(180, std::abs(x2 - x1));
    int32_t h    = std::max<int32_t>(84,  std::abs(y2 - y1));
    static const uint32_t kAccents[8] = {
        0x00B4D8U, 0x3B82F6U, 0xF97316U, 0x10B981U,
        0x6366F1U, 0xE11D48U, 0xF59E0BU, 0x14B8A6U
    };
    DesktopWidget dw{};
    dw.kind = kind;
    dw.title = custom_title.empty() ? widget_kind_display(kind) : custom_title;
    dw.desktop_idx = desktop_idx;
    dw.x = left;
    dw.y = top;
    dw.w = w;
    dw.h = h;
    dw.accent_rgb = kAccents[static_cast<size_t>(kind) % 8];
    dw.note_text = note_or_target;
    if (kind == WidgetKind::StickyNote && dw.note_text.empty()) {
        dw.note_text = "- Created by dragging on Desktop\n- Right-click to assign to any Virtual Desktop";
    }
    dw.visible = true;
    return add_widget(std::move(dw));
}

bool DashboardConfig::remove_widget(uint32_t widget_id) {
    auto it = std::remove_if(widgets_.begin(), widgets_.end(),
        [widget_id](const DesktopWidget& w) { return w.id == widget_id; });
    if (it == widgets_.end()) return false;
    widgets_.erase(it, widgets_.end());
    return true;
}

DesktopWidget* DashboardConfig::find_widget(uint32_t widget_id) {
    for (auto& w : widgets_) {
        if (w.id == widget_id) return &w;
    }
    return nullptr;
}

bool DashboardConfig::move_widget(uint32_t widget_id, int32_t x, int32_t y) {
    DesktopWidget* w = find_widget(widget_id);
    if (!w) return false;
    w->x = x;
    w->y = y;
    return true;
}

bool DashboardConfig::resize_widget(uint32_t widget_id, int32_t width, int32_t height) {
    DesktopWidget* w = find_widget(widget_id);
    if (!w) return false;
    w->w = std::max<int32_t>(160, width);
    w->h = std::max<int32_t>(72, height);
    return true;
}

bool DashboardConfig::assign_widget_desktop(uint32_t widget_id, int32_t desktop_idx) {
    DesktopWidget* w = find_widget(widget_id);
    if (!w) return false;
    if (desktop_idx < -1) desktop_idx = -1;
    if (desktop_idx > 8)  desktop_idx = 8;
    w->desktop_idx = desktop_idx;
    return true;
}

bool DashboardConfig::set_widget_visible(uint32_t widget_id, bool visible) {
    DesktopWidget* w = find_widget(widget_id);
    if (!w) return false;
    w->visible = visible;
    return true;
}

bool DashboardConfig::set_widget_note(uint32_t widget_id, const std::string& text) {
    DesktopWidget* w = find_widget(widget_id);
    if (!w) return false;
    w->note_text = text;
    return true;
}

uint32_t DashboardConfig::add_pad(DeckPad p) {
    if (p.id == 0) {
        p.id = next_pad_id_++;
    } else if (p.id >= next_pad_id_) {
        next_pad_id_ = p.id + 1;
    }
    if (p.desktop_idx < -1) p.desktop_idx = -1;
    if (p.desktop_idx > 8)  p.desktop_idx = 8;
    pads_.push_back(std::move(p));
    return pads_.back().id;
}

bool DashboardConfig::remove_pad(uint32_t pad_id) {
    auto it = std::remove_if(pads_.begin(), pads_.end(),
        [pad_id](const DeckPad& p) { return p.id == pad_id; });
    if (it == pads_.end()) return false;
    pads_.erase(it, pads_.end());
    return true;
}

bool DashboardConfig::save_ini(const std::string& path) const {
    FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;

    std::fprintf(fp, "; UltraShell Tesla / OpenDeck Dashboard & Per-Desktop Widgets Layout\n");
    for (size_t i = 0; i < widgets_.size(); ++i) {
        const auto& w = widgets_[i];
        std::fprintf(fp, "\n[Widget.%zu]\n", i);
        std::fprintf(fp, "Id=%u\n", w.id);
        std::fprintf(fp, "Kind=%s\n", widget_kind_name(w.kind));
        std::fprintf(fp, "Title=%s\n", w.title.c_str());
        std::fprintf(fp, "Desktop=%d\n", w.desktop_idx);
        std::fprintf(fp, "X=%d\n", w.x);
        std::fprintf(fp, "Y=%d\n", w.y);
        std::fprintf(fp, "W=%d\n", w.w);
        std::fprintf(fp, "H=%d\n", w.h);
        std::fprintf(fp, "Accent=#%06X\n", w.accent_rgb & 0xFFFFFFU);
        std::fprintf(fp, "Visible=%d\n", w.visible ? 1 : 0);
        if (!w.note_text.empty()) {
            std::fprintf(fp, "Note=%s\n", escape_note(w.note_text).c_str());
        }
    }

    for (size_t i = 0; i < pads_.size(); ++i) {
        const auto& p = pads_[i];
        std::fprintf(fp, "\n[Pad.%zu]\n", i);
        std::fprintf(fp, "Id=%u\n", p.id);
        std::fprintf(fp, "Label=%s\n", p.label.c_str());
        std::fprintf(fp, "Sublabel=%s\n", p.sublabel.c_str());
        std::fprintf(fp, "Glyph=%s\n", p.glyph.c_str());
        std::fprintf(fp, "Action=%s\n", deck_action_name(p.action));
        std::fprintf(fp, "Payload=%s\n", p.payload.c_str());
        std::fprintf(fp, "Accent=#%06X\n", p.accent_rgb & 0xFFFFFFU);
        std::fprintf(fp, "Desktop=%d\n", p.desktop_idx);
        if (!p.app_profile_exe.empty()) {
            std::fprintf(fp, "AppProfile=%s\n", p.app_profile_exe.c_str());
        }
    }

    std::fclose(fp);
    return true;
}

bool DashboardConfig::load_ini(const std::string& path) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;

    std::vector<DesktopWidget> parsed_widgets;
    std::vector<DeckPad>       parsed_pads;

    enum class SecType { None, Widget, Pad } sec = SecType::None;
    DesktopWidget cur_w{};
    DeckPad       cur_p{};

    auto flush = [&]() {
        if (sec == SecType::Widget) {
            parsed_widgets.push_back(cur_w);
        } else if (sec == SecType::Pad) {
            parsed_pads.push_back(cur_p);
        }
        sec = SecType::None;
    };

    char buf[2048];
    while (std::fgets(buf, sizeof(buf), fp)) {
        std::string line = trim_copy(buf);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            flush();
            std::string name = lower_copy(trim_copy(line.substr(1, line.size() - 2)));
            if (name.rfind("widget.", 0) == 0) {
                sec = SecType::Widget;
                cur_w = DesktopWidget{};
            } else if (name.rfind("pad.", 0) == 0) {
                sec = SecType::Pad;
                cur_p = DeckPad{};
            }
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = lower_copy(trim_copy(line.substr(0, eq)));
        std::string val = trim_copy(line.substr(eq + 1));

        if (sec == SecType::Widget) {
            if (key == "id")      cur_w.id = static_cast<uint32_t>(std::strtoul(val.c_str(), nullptr, 10));
            else if (key == "kind")    cur_w.kind = widget_kind_from_str(val);
            else if (key == "title")   cur_w.title = val;
            else if (key == "desktop") cur_w.desktop_idx = static_cast<int32_t>(std::strtol(val.c_str(), nullptr, 10));
            else if (key == "x")       cur_w.x = static_cast<int32_t>(std::strtol(val.c_str(), nullptr, 10));
            else if (key == "y")       cur_w.y = static_cast<int32_t>(std::strtol(val.c_str(), nullptr, 10));
            else if (key == "w")       cur_w.w = static_cast<int32_t>(std::strtol(val.c_str(), nullptr, 10));
            else if (key == "h")       cur_w.h = static_cast<int32_t>(std::strtol(val.c_str(), nullptr, 10));
            else if (key == "accent")  cur_w.accent_rgb = parse_hex_rgb(val, cur_w.accent_rgb);
            else if (key == "visible") cur_w.visible = (val == "1" || lower_copy(val) == "true");
            else if (key == "note")    cur_w.note_text = unescape_note(val);
        } else if (sec == SecType::Pad) {
            if (key == "id")       cur_p.id = static_cast<uint32_t>(std::strtoul(val.c_str(), nullptr, 10));
            else if (key == "label")    cur_p.label = val;
            else if (key == "sublabel") cur_p.sublabel = val;
            else if (key == "glyph")    cur_p.glyph = val;
            else if (key == "action")   cur_p.action = deck_action_from_str(val);
            else if (key == "payload")  cur_p.payload = val;
            else if (key == "accent")   cur_p.accent_rgb = parse_hex_rgb(val, cur_p.accent_rgb);
            else if (key == "desktop")  cur_p.desktop_idx = static_cast<int32_t>(std::strtol(val.c_str(), nullptr, 10));
            else if (key == "appprofile") cur_p.app_profile_exe = val;
        }
    }
    flush();
    std::fclose(fp);

    if (parsed_widgets.empty() && parsed_pads.empty()) return false;

    if (!parsed_widgets.empty()) {
        widgets_.clear();
        next_widget_id_ = 1;
        for (auto& w : parsed_widgets) add_widget(std::move(w));
    }
    if (!parsed_pads.empty()) {
        pads_.clear();
        next_pad_id_ = 1;
        for (auto& p : parsed_pads) add_pad(std::move(p));
    }
    return true;
}

} // namespace openshell
