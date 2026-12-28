/*
 * UltraShell Zero-Dependency Windows XP Power Icons, Flyout & Emergency Dialog UI
 * Pure Win32 GDI (zero external libraries, WinXP SP3 5.01 -> Windows 11).
 */
#ifdef _WIN32

#include "openshell/power_win32.hpp"

#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace openshell {

namespace {

constexpr const wchar_t* kClsPowerDialog = L"UltraShell_PowerDialog";
constexpr const wchar_t* kClsPowerFlyout = L"UltraShell_PowerFlyout";

struct HitItem {
    RECT rc{};
    std::string action;
    PowerIconKind icon = PowerIconKind::TurnOffRed;
    std::string label;
    std::string subtitle;
    bool is_sep = false;
    bool is_emergency = false;
};

struct PowerUiState {
    HINSTANCE hInst = nullptr;
    HWND hwnd_host = nullptr;
    HWND hwnd_dlg = nullptr;
    HWND hwnd_flyout = nullptr;
    PowerUiCallbacks cb{};

    HFONT f_header = nullptr;
    HFONT f_bold   = nullptr;
    HFONT f_main   = nullptr;
    HFONT f_small  = nullptr;
    HFONT f_mono   = nullptr;

    AcpiFadtInfo acpi{};
    bool acpi_queried = false;
    bool emerg_armed = false;
    bool skip_flush = false;
    std::string dlg_status;

    std::vector<HitItem> dlg_hits;
    int dlg_hover = -1;
    RECT rc_arm_chk{};
    RECT rc_flush_chk{};
    RECT rc_cancel{};

    std::vector<HitItem> fly_items;
    int fly_hover = -1;
};

PowerUiState g_pwr;

std::wstring u8w(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

void fill_vgrad(HDC hdc, const RECT& r, COLORREF top_c, COLORREF bot_c) {
    int h = r.bottom - r.top;
    if (h <= 0 || r.right <= r.left) return;
    int r1 = GetRValue(top_c), g1 = GetGValue(top_c), b1 = GetBValue(top_c);
    int r2 = GetRValue(bot_c), g2 = GetGValue(bot_c), b2 = GetBValue(bot_c);
    int steps = std::min(h, 64);
    for (int i = 0; i < steps; ++i) {
        int y0 = r.top + (i * h) / steps;
        int y1 = r.top + ((i + 1) * h) / steps;
        if (y1 <= y0) y1 = y0 + 1;
        int cr = r1 + ((r2 - r1) * i) / std::max(1, steps - 1);
        int cg = g1 + ((g2 - g1) * i) / std::max(1, steps - 1);
        int cb = b1 + ((b2 - b1) * i) / std::max(1, steps - 1);
        RECT band{ r.left, y0, r.right, y1 };
        HBRUSH br = CreateSolidBrush(RGB(cr, cg, cb));
        FillRect(hdc, &band, br);
        DeleteObject(br);
    }
}

void draw_round_box(HDC hdc, const RECT& r, COLORREF fill, COLORREF border, int rad = 8, int border_w = 1) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, border_w, border);
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, pen);
    RoundRect(hdc, r.left, r.top, r.right, r.bottom, rad, rad);
    SelectObject(hdc, op);
    SelectObject(hdc, ob);
    DeleteObject(pen);
    DeleteObject(br);
}

void draw_xp_flag(HDC hdc, int x, int y, int sz) {
    int q = sz / 2 - 2;
    auto pane = [&](int px, int py, COLORREF c) {
        RECT rr{ px, py, px + q, py + q };
        draw_round_box(hdc, rr, c, RGB(255, 255, 255), 3, 1);
    };
    pane(x,         y,         RGB(239, 68, 68));   /* Red */
    pane(x + q + 3, y,         RGB(34, 197, 94));   /* Green */
    pane(x,         y + q + 3, RGB(59, 130, 246));  /* Blue */
    pane(x + q + 3, y + q + 3, RGB(250, 204, 21));  /* Yellow */
}

void enable_dark_caption(HWND hwnd) {
    HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
    if (!hDwm) return;
    typedef HRESULT (WINAPI *PFN_DwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);
    auto pfn = reinterpret_cast<PFN_DwmSetWindowAttribute>(
        reinterpret_cast<void*>(GetProcAddress(hDwm, "DwmSetWindowAttribute")));
    if (pfn) {
        BOOL v = TRUE;
        pfn(hwnd, 20, &v, sizeof(v));
    }
    FreeLibrary(hDwm);
}

void trigger_verb(const std::string& verb) {
    if (verb == "ui:open_dialog") {
        power_win32_hide_flyout();
        power_win32_show_dialog(false, false);
        return;
    }
    if (verb == "ui:open_dialog_adv") {
        power_win32_hide_flyout();
        power_win32_show_dialog(true, false);
        return;
    }
    if (verb == "ui:open_dialog_emerg") {
        power_win32_hide_flyout();
        power_win32_show_dialog(false, false);
        return;
    }
    if (g_pwr.cb.on_power_verb) {
        g_pwr.cb.on_power_verb(g_pwr.cb.ctx, verb.c_str());
    } else {
        execute_power_verb_win32(verb);
    }
}

void ensure_acpi_queried() {
    if (!g_pwr.acpi_queried) {
        g_pwr.acpi = query_motherboard_acpi_info_win32();
        g_pwr.acpi_queried = true;
    }
}

void rebuild_dialog_layout(int W, int H) {
    g_pwr.dlg_hits.clear();

    /* Row 1: Iconic XP 4-Button Main Bar (y = 70..162) */
    struct TopBtn { const char* verb; const char* lbl; const char* sub; PowerIconKind ic; };
    TopBtn top4[] = {
        { "power:sleep",     "Stand By",  "ACPI S3 Sleep",  PowerIconKind::StandByAmber },
        { "power:shutdown",  "Turn Off",  "Clean Power Off",PowerIconKind::TurnOffRed },
        { "power:restart",   "Restart",   "Clean Reboot",   PowerIconKind::RestartGreen },
        { "power:hibernate", "Hibernate", "Save RAM (S4)",  PowerIconKind::HibernateIndigo }
    };
    int card_w = (W - 48 - 3 * 12) / 4;
    for (int i = 0; i < 4; ++i) {
        int x = 24 + i * (card_w + 12);
        g_pwr.dlg_hits.push_back({ {x, 70, x + card_w, 160}, top4[i].verb, top4[i].ic, top4[i].lbl, top4[i].sub, false, false });
    }

    /* Row 2: Quick Session Strip (y = 170..202) */
    TopBtn sess4[] = {
        { "power:signout",     "Log Off",        "", PowerIconKind::LogOffGoldKey },
        { "power:lock",        "Lock PC",        "", PowerIconKind::LockBluePadlock },
        { "power:switchuser",  "Switch User",    "", PowerIconKind::SwitchUserCyan },
        { "power:restartapps", "Restart (-g)",   "", PowerIconKind::RestartAppsTeal }
    };
    for (int i = 0; i < 4; ++i) {
        int x = 24 + i * (card_w + 12);
        g_pwr.dlg_hits.push_back({ {x, 168, x + card_w, 200}, sess4[i].verb, sess4[i].ic, sess4[i].lbl, "", false, false });
    }

    /* Row 3: Advanced Startup & Firmware Options (3x2 grid, y = 242..342) */
    TopBtn adv6[] = {
        { "power:adv_winre",       "WinRE Advanced Boot",      "shutdown /r /o",    PowerIconKind::AdvWinReGear },
        { "power:adv_uefi",        "UEFI / BIOS Setup",        "shutdown /r /fw",   PowerIconKind::AdvUefiChip },
        { "power:adv_safemode",    "Safe Mode (Minimal)",      "safeboot minimal",  PowerIconKind::AdvSafeModeShield },
        { "power:adv_safemode_net","Safe Mode + Network",      "safeboot network",  PowerIconKind::AdvSafeModeShield },
        { "power:adv_bootmenu",    "F8 Boot Options Menu",     "displaybootmenu",   PowerIconKind::AdvBootMenuList },
        { "power:adv_normal_boot", "Clear Safe Mode Flag",     "Restore Normal",    PowerIconKind::AdvNormalCheck }
    };
    int aw = (W - 48 - 2 * 10) / 3;
    for (int i = 0; i < 6; ++i) {
        int r = i / 3, c = i % 3;
        int x = 24 + c * (aw + 10);
        int y = 242 + r * 52;
        g_pwr.dlg_hits.push_back({ {x, y, x + aw, y + 44}, adv6[i].verb, adv6[i].ic, adv6[i].lbl, adv6[i].sub, false, false });
    }

    /* Row 4: Emergency Direct Motherboard Controls (inside card y = 358..496) */
    g_pwr.rc_arm_chk   = { 34, 404, 370, 424 };
    g_pwr.rc_flush_chk = { 382, 404, W - 34, 424 };

    int ew = (W - 68 - 14) / 2;
    g_pwr.dlg_hits.push_back({
        { 34, 434, 34 + ew, 484 },
        "power:emergency_poweroff",
        PowerIconKind::EmergencyPowerOff,
        "Emergency Hard Power Off",
        "Direct HAL -> ACPI S5 (PM1a_CNT)",
        false, true
    });
    g_pwr.dlg_hits.push_back({
        { 34 + ew + 14, 434, 34 + ew * 2 + 14, 484 },
        "power:emergency_reboot",
        PowerIconKind::EmergencyReset,
        "Emergency Hard Reset",
        "Direct HAL -> FADT RESET_REG / 0xCF9",
        false, true
    });

    /* Footer Cancel button */
    g_pwr.rc_cancel = { W - 122, H - 38, W - 20, H - 10 };
}

void build_flyout_items() {
    g_pwr.fly_items.clear();
    auto add = [&](const char* verb, const char* lbl, const char* sub, PowerIconKind ic, bool emerg = false) {
        g_pwr.fly_items.push_back({ {}, verb, ic, lbl, sub, false, emerg });
    };
    auto sep = [&]() {
        g_pwr.fly_items.push_back({ {}, "", PowerIconKind::TurnOffRed, "", "", true, false });
    };

    add("power:shutdown",        "Turn Off",               "Clean power off",      PowerIconKind::TurnOffRed);
    add("power:hybrid_shutdown", "Hybrid Shutdown",        "Fast Startup (hiber)", PowerIconKind::TurnOffRed);
    add("power:full_shutdown",   "Full Shutdown",          "Bypass Fast Startup",  PowerIconKind::TurnOffRed);
    add("power:restart",         "Restart",                "Clean reboot",         PowerIconKind::RestartGreen);
    add("power:restartapps",     "Restart & Reopen Apps",  "shutdown -g",          PowerIconKind::RestartAppsTeal);
    add("power:sleep",         "Stand By",               "Sleep (S3)",           PowerIconKind::StandByAmber);
    add("power:hibernate",     "Hibernate",              "Disk sleep (S4)",      PowerIconKind::HibernateIndigo);
    add("power:signout",       "Log Off",                "End session",          PowerIconKind::LogOffGoldKey);
    add("power:lock",          "Lock Computer",          "Win+L",                PowerIconKind::LockBluePadlock);
    add("power:switchuser",    "Switch User",            "Keep apps open",       PowerIconKind::SwitchUserCyan);
    sep();
    add("power:adv_winre",     "Advanced Startup (WinRE)","Recovery options",    PowerIconKind::AdvWinReGear);
    add("power:adv_uefi",      "UEFI / BIOS Firmware",   "Motherboard setup",    PowerIconKind::AdvUefiChip);
    sep();
    /* Start Menu X Timer-Based Power Management */
    add("power:timer_shutdown_15m", "Timer: Shutdown in 15m", "Delayed soft-off", PowerIconKind::TurnOffRed);
    add("power:timer_shutdown_30m", "Timer: Shutdown in 30m", "Delayed soft-off", PowerIconKind::TurnOffRed);
    add("power:timer_shutdown_1h",  "Timer: Shutdown in 1h",  "Delayed soft-off", PowerIconKind::TurnOffRed);
    add("power:timer_sleep_30m",    "Timer: Sleep in 30m",    "Delayed sleep",    PowerIconKind::StandByAmber);
    add("power:timer_cancel",       "Cancel Active Power Timer", "Stop timer",   PowerIconKind::AdvNormalCheck);
    sep();
    add("ui:open_dialog",      "XP Turn Off & Mobo Emergency...", "Full dialog", PowerIconKind::EmergencyPowerOff, true);
}

LRESULT CALLBACK power_dialog_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            enable_dark_caption(hwnd);
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) { power_win32_hide_dialog(); return 0; }
            return 0;
        case WM_MOUSEMOVE: {
            POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            int nh = -1;
            for (size_t i = 0; i < g_pwr.dlg_hits.size(); ++i) {
                if (PtInRect(&g_pwr.dlg_hits[i].rc, pt)) { nh = static_cast<int>(i); break; }
            }
            if (nh != g_pwr.dlg_hover) {
                g_pwr.dlg_hover = nh;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            if (PtInRect(&g_pwr.rc_cancel, pt)) {
                power_win32_hide_dialog();
                return 0;
            }
            if (PtInRect(&g_pwr.rc_arm_chk, pt)) {
                g_pwr.emerg_armed = !g_pwr.emerg_armed;
                g_pwr.dlg_status = g_pwr.emerg_armed
                    ? "ARMED: Direct Kernel HAL / Motherboard ACPI bypass is LIVE."
                    : "Safety lock engaged. Emergency motherboard buttons disarmed.";
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (PtInRect(&g_pwr.rc_flush_chk, pt)) {
                g_pwr.skip_flush = !g_pwr.skip_flush;
                g_pwr.dlg_status = g_pwr.skip_flush
                    ? "Zero-Flush mode ON: skips FlushFileBuffers for frozen disks."
                    : "Disk Cache Flush ON: flushes fixed NTFS volumes before cut.";
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            for (const auto& it : g_pwr.dlg_hits) {
                if (!PtInRect(&it.rc, pt)) continue;
                if (it.is_emergency) {
                    if (!g_pwr.emerg_armed) {
                        g_pwr.dlg_status = "Safety Lock: check 'ARM Emergency Motherboard Bypass' first!";
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                    uint8_t flags = OS_EMERG_FLAG_ALLOW_SVC_IPC;
                    if (g_pwr.skip_flush) flags |= OS_EMERG_FLAG_SKIP_DISK_FLUSH;
                    auto act = (it.action == "power:emergency_reboot")
                        ? EmergencyPowerAction::HardResetMobo
                        : EmergencyPowerAction::PowerOffAcpiS5;
                    auto res = execute_emergency_motherboard_power_win32(act, flags);
                    g_pwr.dlg_status = res.method + ": " + res.detail;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                power_win32_hide_dialog();
                trigger_verb(it.action);
                return 0;
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{}; GetClientRect(hwnd, &rc);
            int W = rc.right, H = rc.bottom;
            rebuild_dialog_layout(W, H);
            ensure_acpi_queried();

            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H);
            HGDIOBJ obmp = SelectObject(mem, bmp);

            /* Background base: deep midnight navy under classic XP blue top banner */
            RECT full{ 0, 0, W, H };
            fill_vgrad(mem, full, RGB(14, 24, 46), RGB(10, 16, 30));

            /* Iconic Windows XP Luna Blue Top Header (y = 0..54) */
            RECT hdr_bg{ 0, 0, W, 54 };
            fill_vgrad(mem, hdr_bg, RGB(0, 52, 154), RGB(22, 92, 206));
            /* Classic XP Glowing Orange/Blue Divider Line */
            RECT div_line{ 0, 54, W, 57 };
            fill_vgrad(mem, div_line, RGB(147, 197, 253), RGB(56, 189, 248));

            SetBkMode(mem, TRANSPARENT);
            SelectObject(mem, g_pwr.f_header);
            SetTextColor(mem, RGB(255, 255, 255));
            RECT htr{ 22, 8, W - 80, 34 };
            DrawTextW(mem, L"Turn off computer", -1, &htr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(mem, g_pwr.f_small);
            SetTextColor(mem, RGB(191, 219, 254));
            RECT hsub{ 22, 32, W - 80, 50 };
            DrawTextW(mem, L"UltraShell v6.1  |  XP Power Icons, Advanced Startup & Direct Motherboard Calls",
                -1, &hsub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            draw_xp_flag(mem, W - 56, 11, 32);

            /* Iconic Windows XP Blue Center Strip (y = 57..210) */
            RECT xp_strip{ 0, 57, W, 210 };
            fill_vgrad(mem, xp_strip, RGB(94, 134, 218), RGB(56, 98, 190));

            /* Draw Top 4 Iconic XP Large Buttons (indices 0..3) */
            for (size_t i = 0; i < 4 && i < g_pwr.dlg_hits.size(); ++i) {
                const auto& it = g_pwr.dlg_hits[i];
                bool hot = (static_cast<int>(i) == g_pwr.dlg_hover);
                draw_round_box(mem, it.rc,
                    hot ? RGB(78, 124, 224) : RGB(46, 86, 174),
                    hot ? RGB(224, 242, 254) : RGB(126, 164, 238), 10, hot ? 2 : 1);
                int cx = (it.rc.left + it.rc.right) / 2;
                RECT icr{ cx - 20, it.rc.top + 8, cx + 20, it.rc.top + 48 };
                draw_xp_power_icon_win32(mem, icr, it.icon, hot);

                SelectObject(mem, g_pwr.f_bold);
                SetTextColor(mem, RGB(255, 255, 255));
                RECT lr{ it.rc.left + 4, it.rc.top + 52, it.rc.right - 4, it.rc.top + 70 };
                DrawTextW(mem, u8w(it.label).c_str(), -1, &lr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                SelectObject(mem, g_pwr.f_small);
                SetTextColor(mem, RGB(214, 232, 255));
                RECT sr{ it.rc.left + 4, it.rc.top + 70, it.rc.right - 4, it.rc.bottom - 4 };
                DrawTextW(mem, u8w(it.subtitle).c_str(), -1, &sr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }

            /* Draw Row 2 Session Strip (indices 4..7) */
            for (size_t i = 4; i < 8 && i < g_pwr.dlg_hits.size(); ++i) {
                const auto& it = g_pwr.dlg_hits[i];
                bool hot = (static_cast<int>(i) == g_pwr.dlg_hover);
                draw_round_box(mem, it.rc,
                    hot ? RGB(68, 114, 212) : RGB(36, 72, 152),
                    hot ? RGB(191, 219, 254) : RGB(104, 146, 224), 7, 1);
                RECT icr{ it.rc.left + 8, it.rc.top + 5, it.rc.left + 30, it.rc.bottom - 5 };
                draw_xp_power_icon_win32(mem, icr, it.icon, hot);
                SelectObject(mem, g_pwr.f_main);
                SetTextColor(mem, RGB(248, 250, 252));
                RECT lr{ icr.right + 8, it.rc.top, it.rc.right - 6, it.rc.bottom };
                DrawTextW(mem, u8w(it.label).c_str(), -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            }

            /* Section 2: Advanced Startup & Firmware Boot Options (y = 218..348) */
            SelectObject(mem, g_pwr.f_bold);
            SetTextColor(mem, RGB(125, 211, 252));
            RECT sh2{ 24, 218, W - 24, 238 };
            DrawTextW(mem, L"ADVANCED STARTUP & FIRMWARE BOOT OPTIONS", -1, &sh2, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            for (size_t i = 8; i < 14 && i < g_pwr.dlg_hits.size(); ++i) {
                const auto& it = g_pwr.dlg_hits[i];
                bool hot = (static_cast<int>(i) == g_pwr.dlg_hover);
                draw_round_box(mem, it.rc,
                    hot ? RGB(30, 54, 92) : RGB(20, 32, 54),
                    hot ? RGB(56, 189, 248) : RGB(44, 66, 102), 8, 1);
                RECT icr{ it.rc.left + 8, it.rc.top + 8, it.rc.left + 36, it.rc.bottom - 8 };
                draw_xp_power_icon_win32(mem, icr, it.icon, hot);
                SelectObject(mem, g_pwr.f_bold);
                SetTextColor(mem, RGB(241, 245, 249));
                RECT lr{ icr.right + 8, it.rc.top + 4, it.rc.right - 6, it.rc.top + 22 };
                DrawTextW(mem, u8w(it.label).c_str(), -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                SelectObject(mem, g_pwr.f_small);
                SetTextColor(mem, RGB(148, 163, 184));
                RECT sr{ icr.right + 8, it.rc.top + 22, it.rc.right - 6, it.rc.bottom - 4 };
                DrawTextW(mem, u8w(it.subtitle).c_str(), -1, &sr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            }

            /* Section 3: Emergency Direct Motherboard Power Card (y = 356..494) */
            RECT em_card{ 20, 356, W - 20, 494 };
            draw_round_box(mem, em_card,
                g_pwr.emerg_armed ? RGB(48, 14, 20) : RGB(28, 16, 22),
                g_pwr.emerg_armed ? RGB(239, 68, 68) : RGB(127, 29, 29), 10, g_pwr.emerg_armed ? 2 : 1);

            SelectObject(mem, g_pwr.f_bold);
            SetTextColor(mem, RGB(252, 165, 165));
            RECT sh3{ 34, 362, W - 34, 380 };
            DrawTextW(mem, L"EMERGENCY DIRECT MOTHERBOARD POWER  (KERNEL HAL / ACPI BYPASS)", -1, &sh3, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            /* Live Motherboard ACPI FADT Register Strip */
            SelectObject(mem, g_pwr.f_mono);
            SetTextColor(mem, RGB(253, 224, 71));
            RECT acpi_r{ 34, 381, W - 34, 399 };
            DrawTextW(mem, u8w(g_pwr.acpi.summary_line).c_str(), -1, &acpi_r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            /* Safety Arm & Zero-Flush Checkboxes */
            auto draw_chk = [&](const RECT& r, bool checked, const wchar_t* txt, COLORREF chk_col) {
                RECT box{ r.left, r.top + 2, r.left + 16, r.top + 18 };
                draw_round_box(mem, box, checked ? chk_col : RGB(24, 30, 44), RGB(248, 113, 113), 3, 1);
                if (checked) {
                    HPEN wp = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
                    HGDIOBJ op = SelectObject(mem, wp);
                    MoveToEx(mem, box.left + 3, box.top + 8, nullptr);
                    LineTo(mem, box.left + 7, box.top + 12);
                    LineTo(mem, box.left + 13, box.top + 4);
                    SelectObject(mem, op);
                    DeleteObject(wp);
                }
                SelectObject(mem, g_pwr.f_small);
                SetTextColor(mem, checked ? RGB(254, 226, 226) : RGB(203, 213, 225));
                RECT tr{ box.right + 8, r.top, r.right, r.bottom };
                DrawTextW(mem, txt, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            };
            draw_chk(g_pwr.rc_arm_chk, g_pwr.emerg_armed, L"ARM Emergency Motherboard Bypass (Skip Winlogon/Apps)", RGB(220, 38, 38));
            draw_chk(g_pwr.rc_flush_chk, g_pwr.skip_flush, L"Zero-Flush Instant Cut (Skip Disk Flush)", RGB(217, 119, 6));

            /* Emergency Hard Power Off & Emergency Hard Reset Buttons (indices 14..15) */
            for (size_t i = 14; i < g_pwr.dlg_hits.size(); ++i) {
                const auto& it = g_pwr.dlg_hits[i];
                bool hot = (static_cast<int>(i) == g_pwr.dlg_hover);
                COLORREF bg = g_pwr.emerg_armed
                    ? (hot ? RGB(185, 28, 28) : RGB(140, 22, 22))
                    : RGB(46, 28, 34);
                COLORREF bd = g_pwr.emerg_armed
                    ? RGB(250, 204, 21)
                    : RGB(100, 52, 60);
                draw_round_box(mem, it.rc, bg, bd, 8, g_pwr.emerg_armed ? 2 : 1);
                RECT icr{ it.rc.left + 10, it.rc.top + 9, it.rc.left + 42, it.rc.bottom - 9 };
                draw_xp_power_icon_win32(mem, icr, it.icon, hot && g_pwr.emerg_armed);
                SelectObject(mem, g_pwr.f_bold);
                SetTextColor(mem, g_pwr.emerg_armed ? RGB(255, 255, 255) : RGB(180, 148, 156));
                RECT lr{ icr.right + 10, it.rc.top + 6, it.rc.right - 8, it.rc.top + 25 };
                DrawTextW(mem, u8w(it.label).c_str(), -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                SelectObject(mem, g_pwr.f_small);
                SetTextColor(mem, g_pwr.emerg_armed ? RGB(254, 240, 138) : RGB(148, 118, 126));
                RECT sr{ icr.right + 10, it.rc.top + 26, it.rc.right - 8, it.rc.bottom - 6 };
                DrawTextW(mem, u8w(it.subtitle).c_str(), -1, &sr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }

            /* Classic XP Luna Footer Bar (y = H-46..H) */
            RECT ftr{ 0, H - 46, W, H };
            fill_vgrad(mem, ftr, RGB(14, 58, 148), RGB(8, 38, 108));
            SelectObject(mem, g_pwr.f_small);
            SetTextColor(mem, RGB(191, 219, 254));
            std::string st = g_pwr.dlg_status.empty()
                ? "Tip: Check ARM to enable direct NtSetSystemPowerState / NtShutdownSystem motherboard calls."
                : g_pwr.dlg_status;
            RECT str{ 20, H - 42, g_pwr.rc_cancel.left - 12, H - 6 };
            DrawTextW(mem, u8w(st).c_str(), -1, &str, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            draw_round_box(mem, g_pwr.rc_cancel, RGB(34, 78, 168), RGB(147, 197, 253), 6, 1);
            SelectObject(mem, g_pwr.f_main);
            SetTextColor(mem, RGB(255, 255, 255));
            DrawTextW(mem, L"Cancel", -1, &g_pwr.rc_cancel, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            BitBlt(hdc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
            SelectObject(mem, obmp); DeleteObject(bmp); DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CLOSE:
            power_win32_hide_dialog();
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK power_flyout_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) power_win32_hide_flyout();
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) { power_win32_hide_flyout(); return 0; }
            if (wp == VK_DOWN) {
                int n = static_cast<int>(g_pwr.fly_items.size());
                for (int step = 0; step < n; ++step) {
                    g_pwr.fly_hover = (g_pwr.fly_hover + 1) % n;
                    if (!g_pwr.fly_items[static_cast<size_t>(g_pwr.fly_hover)].is_sep) break;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_UP) {
                int n = static_cast<int>(g_pwr.fly_items.size());
                for (int step = 0; step < n; ++step) {
                    g_pwr.fly_hover = (g_pwr.fly_hover <= 0) ? (n - 1) : (g_pwr.fly_hover - 1);
                    if (!g_pwr.fly_items[static_cast<size_t>(g_pwr.fly_hover)].is_sep) break;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_RETURN && g_pwr.fly_hover >= 0 && g_pwr.fly_hover < static_cast<int>(g_pwr.fly_items.size())) {
                std::string act = g_pwr.fly_items[static_cast<size_t>(g_pwr.fly_hover)].action;
                power_win32_hide_flyout();
                trigger_verb(act);
                return 0;
            }
            return 0;
        case WM_MOUSEMOVE: {
            POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            int nh = -1;
            for (size_t i = 0; i < g_pwr.fly_items.size(); ++i) {
                if (!g_pwr.fly_items[i].is_sep && PtInRect(&g_pwr.fly_items[i].rc, pt)) {
                    nh = static_cast<int>(i);
                    break;
                }
            }
            if (nh != g_pwr.fly_hover) {
                g_pwr.fly_hover = nh;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            for (const auto& it : g_pwr.fly_items) {
                if (!it.is_sep && PtInRect(&it.rc, pt)) {
                    std::string act = it.action;
                    power_win32_hide_flyout();
                    trigger_verb(act);
                    return 0;
                }
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{}; GetClientRect(hwnd, &rc);
            int W = rc.right, H = rc.bottom;

            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H);
            HGDIOBJ obmp = SelectObject(mem, bmp);

            /* Outer XP-blue/obsidian chrome */
            draw_round_box(mem, rc, RGB(15, 23, 42), RGB(56, 189, 248), 8, 1);
            RECT topb{ 1, 1, W - 1, 26 };
            fill_vgrad(mem, topb, RGB(0, 58, 168), RGB(24, 96, 212));
            SetBkMode(mem, TRANSPARENT);
            SelectObject(mem, g_pwr.f_bold);
            SetTextColor(mem, RGB(255, 255, 255));
            RECT htr{ 10, 2, W - 10, 24 };
            DrawTextW(mem, L"XP Power & Advanced Startup", -1, &htr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            int y = 30;
            for (size_t i = 0; i < g_pwr.fly_items.size(); ++i) {
                auto& it = g_pwr.fly_items[i];
                if (it.is_sep) {
                    HPEN sp = CreatePen(PS_SOLID, 1, RGB(44, 62, 92));
                    HGDIOBJ op = SelectObject(mem, sp);
                    MoveToEx(mem, 10, y + 4, nullptr);
                    LineTo(mem, W - 10, y + 4);
                    SelectObject(mem, op);
                    DeleteObject(sp);
                    it.rc = { 0, y, W, y + 8 };
                    y += 8;
                    continue;
                }
                it.rc = { 6, y, W - 6, y + 30 };
                bool hot = (static_cast<int>(i) == g_pwr.fly_hover);
                if (hot || it.is_emergency) {
                    COLORREF bg = it.is_emergency
                        ? (hot ? RGB(153, 27, 27) : RGB(68, 20, 28))
                        : RGB(30, 64, 118);
                    COLORREF bd = it.is_emergency ? RGB(239, 68, 68) : RGB(96, 165, 250);
                    draw_round_box(mem, it.rc, bg, bd, 6, 1);
                }
                RECT icr{ 12, y + 4, 34, y + 26 };
                draw_xp_power_icon_win32(mem, icr, it.icon, hot);

                SelectObject(mem, it.is_emergency ? g_pwr.f_bold : g_pwr.f_main);
                SetTextColor(mem, it.is_emergency ? RGB(254, 202, 202) : RGB(241, 245, 249));
                RECT lr{ 42, y, W - 110, y + 30 };
                if (it.is_emergency) lr.right = W - 12;
                DrawTextW(mem, u8w(it.label).c_str(), -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                if (!it.is_emergency && !it.subtitle.empty()) {
                    SelectObject(mem, g_pwr.f_small);
                    SetTextColor(mem, hot ? RGB(186, 230, 253) : RGB(128, 148, 178));
                    RECT sr{ W - 108, y, W - 12, y + 30 };
                    DrawTextW(mem, u8w(it.subtitle).c_str(), -1, &sr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }
                y += 32;
            }

            BitBlt(hdc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
            SelectObject(mem, obmp); DeleteObject(bmp); DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

void draw_xp_power_icon_win32(HDC hdc, const RECT& r, PowerIconKind kind, bool hovered) {
    int w = r.right - r.left;
    int h = r.bottom - r.top;
    if (w < 8 || h < 8) return;

    COLORREF top_c = RGB(239, 68, 68), bot_c = RGB(185, 28, 28), bd_c = RGB(255, 255, 255);
    switch (kind) {
        case PowerIconKind::TurnOffRed:        top_c = RGB(244, 67, 54);  bot_c = RGB(180, 24, 24);  break;
        case PowerIconKind::RestartGreen:      top_c = RGB(46, 204, 113); bot_c = RGB(21, 128, 61);  break;
        case PowerIconKind::RestartAppsTeal:   top_c = RGB(20, 184, 166); bot_c = RGB(13, 110, 98);  break;
        case PowerIconKind::StandByAmber:      top_c = RGB(251, 191, 36); bot_c = RGB(217, 119, 6);  break;
        case PowerIconKind::HibernateIndigo:   top_c = RGB(129, 140, 248);bot_c = RGB(67, 56, 202);  break;
        case PowerIconKind::LogOffGoldKey:     top_c = RGB(245, 178, 32); bot_c = RGB(194, 108, 12); break;
        case PowerIconKind::LockBluePadlock:   top_c = RGB(56, 189, 248); bot_c = RGB(3, 105, 161);  break;
        case PowerIconKind::SwitchUserCyan:    top_c = RGB(34, 211, 238); bot_c = RGB(14, 116, 144); break;
        case PowerIconKind::AdvWinReGear:      top_c = RGB(14, 165, 233); bot_c = RGB(3, 105, 161);  break;
        case PowerIconKind::AdvUefiChip:       top_c = RGB(59, 130, 246); bot_c = RGB(29, 78, 216);  break;
        case PowerIconKind::AdvSafeModeShield: top_c = RGB(249, 115, 22); bot_c = RGB(194, 65, 12);  break;
        case PowerIconKind::AdvBootMenuList:   top_c = RGB(139, 92, 246); bot_c = RGB(109, 40, 217); break;
        case PowerIconKind::AdvNormalCheck:    top_c = RGB(16, 185, 129); bot_c = RGB(4, 120, 87);   break;
        case PowerIconKind::AdvMemDiagRam:     top_c = RGB(20, 184, 166); bot_c = RGB(15, 118, 110); break;
        case PowerIconKind::EmergencyPowerOff: top_c = RGB(220, 38, 38);  bot_c = RGB(127, 29, 29);  bd_c = RGB(250, 204, 21); break;
        case PowerIconKind::EmergencyReset:    top_c = RGB(234, 88, 12);  bot_c = RGB(124, 45, 18);  bd_c = RGB(250, 204, 21); break;
        case PowerIconKind::EmergencyHalt:     top_c = RGB(185, 28, 28);  bot_c = RGB(88, 16, 22);   bd_c = RGB(250, 204, 21); break;
    }
    if (hovered) {
        top_c = RGB(std::min(255, GetRValue(top_c) + 22), std::min(255, GetGValue(top_c) + 22), std::min(255, GetBValue(top_c) + 22));
    }

    int rad = std::max(4, w / 4);
    /* Glossy XP badge base */
    draw_round_box(hdc, r, bot_c, bd_c, rad, 1);
    /* Top glossy sheen half */
    RECT gloss{ r.left + 2, r.top + 2, r.right - 2, r.top + h / 2 + 1 };
    if (gloss.right > gloss.left && gloss.bottom > gloss.top) {
        HBRUSH gbr = CreateSolidBrush(top_c);
        HPEN gpen = CreatePen(PS_NULL, 0, 0);
        HGDIOBJ ob = SelectObject(hdc, gbr), op = SelectObject(hdc, gpen);
        RoundRect(hdc, gloss.left, gloss.top, gloss.right, gloss.bottom, std::max(2, rad - 1), std::max(2, rad - 1));
        SelectObject(hdc, op); SelectObject(hdc, ob);
        DeleteObject(gpen); DeleteObject(gbr);
    }

    int cx = (r.left + r.right) / 2;
    int cy = (r.top + r.bottom) / 2;
    int s = std::min(w, h);
    int stroke = std::max(2, s / 10);
    COLORREF glyph_c = RGB(255, 255, 255);

    HPEN wpen = CreatePen(PS_SOLID, stroke, glyph_c);
    HBRUSH wbr = CreateSolidBrush(glyph_c);
    HGDIOBJ op = SelectObject(hdc, wpen);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));

    switch (kind) {
        case PowerIconKind::TurnOffRed: {
            /* Iconic XP Power Symbol: open circle + vertical top stem */
            int rad_p = std::max(4, (s * 28) / 100);
            int gap = std::max(2, rad_p / 2);
            Arc(hdc, cx - rad_p, cy - rad_p + 1, cx + rad_p, cy + rad_p + 1,
                cx - gap, cy - rad_p, cx + gap, cy - rad_p);
            MoveToEx(hdc, cx, cy - rad_p - stroke, nullptr);
            LineTo(hdc, cx, cy + 1);
            break;
        }
        case PowerIconKind::RestartGreen:
        case PowerIconKind::RestartAppsTeal: {
            /* Iconic XP Green Circular Refresh Arrow (GDI Arc sweeps CCW from start -> end) */
            int rad_p = std::max(4, (s * 28) / 100);
            Arc(hdc, cx - rad_p, cy - rad_p, cx + rad_p, cy + rad_p,
                cx, cy - rad_p, cx + rad_p, cy - rad_p / 3);
            /* Crisp clockwise arrowhead at top pointing right */
            int ax = cx + rad_p / 4;
            int ay = cy - rad_p;
            int ah = std::max(3, s / 7);
            POINT tri[3] = {
                { ax + ah,     ay + 1 },
                { ax - ah / 2, ay - ah },
                { ax - ah / 2, ay + ah }
            };
            SelectObject(hdc, wbr);
            Polygon(hdc, tri, 3);
            if (kind == PowerIconKind::RestartAppsTeal) {
                /* Small center dot indicating hydrated app restore */
                Ellipse(hdc, cx - 2, cy - 2, cx + 3, cy + 3);
            }
            break;
        }
        case PowerIconKind::StandByAmber:
        case PowerIconKind::HibernateIndigo: {
            /* Iconic XP Crescent Moon */
            int rad_m = std::max(4, (s * 30) / 100);
            int my = (kind == PowerIconKind::HibernateIndigo) ? (cy - s / 10) : cy;
            SelectObject(hdc, wbr);
            HPEN np = CreatePen(PS_NULL, 0, 0);
            SelectObject(hdc, np);
            Ellipse(hdc, cx - rad_m, my - rad_m, cx + rad_m, my + rad_m);
            /* Carve inner circle with badge fill color */
            HBRUSH cbr = CreateSolidBrush(top_c);
            SelectObject(hdc, cbr);
            int off = std::max(2, (rad_m * 55) / 100);
            Ellipse(hdc, cx - rad_m + off, my - rad_m - off / 3, cx + rad_m + off, my + rad_m - off / 3);
            DeleteObject(cbr);
            DeleteObject(np);
            if (kind == PowerIconKind::HibernateIndigo) {
                /* Disk save bar below moon */
                RECT dk{ cx - rad_m, cy + rad_m - 1, cx + rad_m, cy + rad_m + std::max(2, stroke) };
                FillRect(hdc, &dk, wbr);
            }
            break;
        }
        case PowerIconKind::LogOffGoldKey: {
            /* Iconic XP Classic Key: circular bow on left + shaft + 2 teeth */
            int bow_r = std::max(3, (s * 17) / 100);
            int bx = cx - (s * 16) / 100;
            Ellipse(hdc, bx - bow_r, cy - bow_r, bx + bow_r, cy + bow_r);
            int sx1 = bx + bow_r - 1;
            int sx2 = cx + (s * 30) / 100;
            MoveToEx(hdc, sx1, cy, nullptr);
            LineTo(hdc, sx2, cy);
            /* Key teeth */
            int tooth = std::max(2, (s * 14) / 100);
            MoveToEx(hdc, sx2 - stroke, cy, nullptr);
            LineTo(hdc, sx2 - stroke, cy + tooth);
            MoveToEx(hdc, sx2 - stroke * 3, cy, nullptr);
            LineTo(hdc, sx2 - stroke * 3, cy + (tooth * 3) / 4);
            break;
        }
        case PowerIconKind::LockBluePadlock: {
            int bw = std::max(6, (s * 44) / 100);
            int bh = std::max(5, (s * 30) / 100);
            int sh = std::max(3, (s * 22) / 100);
            Arc(hdc, cx - bw / 3, cy - bh / 2 - sh, cx + bw / 3, cy - bh / 2 + sh / 2,
                cx + bw / 3, cy - bh / 2, cx - bw / 3, cy - bh / 2);
            RECT body{ cx - bw / 2, cy - bh / 4, cx + bw / 2, cy + bh / 2 + 2 };
            SelectObject(hdc, wbr);
            RoundRect(hdc, body.left, body.top, body.right, body.bottom, 3, 3);
            break;
        }
        case PowerIconKind::SwitchUserCyan: {
            int dx = std::max(4, (s * 26) / 100);
            int dy = std::max(2, (s * 14) / 100);
            /* Top right arrow */
            MoveToEx(hdc, cx - dx, cy - dy, nullptr); LineTo(hdc, cx + dx, cy - dy);
            MoveToEx(hdc, cx + dx - 3, cy - dy - 3, nullptr); LineTo(hdc, cx + dx, cy - dy); LineTo(hdc, cx + dx - 3, cy - dy + 3);
            /* Bottom left arrow */
            MoveToEx(hdc, cx + dx, cy + dy, nullptr); LineTo(hdc, cx - dx, cy + dy);
            MoveToEx(hdc, cx - dx + 3, cy + dy - 3, nullptr); LineTo(hdc, cx - dx, cy + dy); LineTo(hdc, cx - dx + 3, cy + dy + 3);
            break;
        }
        case PowerIconKind::AdvWinReGear: {
            int rg = std::max(4, (s * 24) / 100);
            Ellipse(hdc, cx - rg, cy - rg, cx + rg, cy + rg);
            int tooth = std::max(2, s / 8);
            for (int k = 0; k < 8; ++k) {
                double a = (k * 3.14159265) / 4.0;
                int x1 = cx + static_cast<int>(std::cos(a) * rg);
                int y1 = cy + static_cast<int>(std::sin(a) * rg);
                int x2 = cx + static_cast<int>(std::cos(a) * (rg + tooth));
                int y2 = cy + static_cast<int>(std::sin(a) * (rg + tooth));
                MoveToEx(hdc, x1, y1, nullptr); LineTo(hdc, x2, y2);
            }
            break;
        }
        case PowerIconKind::AdvUefiChip: {
            int ch = std::max(4, (s * 22) / 100);
            RECT core{ cx - ch, cy - ch, cx + ch, cy + ch };
            Rectangle(hdc, core.left, core.top, core.right, core.bottom);
            int pin = std::max(2, s / 9);
            for (int off = -ch + 2; off <= ch - 2; off += std::max(3, ch)) {
                MoveToEx(hdc, cx + off, core.top, nullptr);    LineTo(hdc, cx + off, core.top - pin);
                MoveToEx(hdc, cx + off, core.bottom, nullptr); LineTo(hdc, cx + off, core.bottom + pin);
                MoveToEx(hdc, core.left, cy + off, nullptr);   LineTo(hdc, core.left - pin, cy + off);
                MoveToEx(hdc, core.right, cy + off, nullptr);  LineTo(hdc, core.right + pin, cy + off);
            }
            break;
        }
        case PowerIconKind::AdvSafeModeShield: {
            int sw = std::max(4, (s * 26) / 100);
            int sh = std::max(5, (s * 30) / 100);
            POINT shld[5] = {
                { cx, cy - sh },
                { cx + sw, cy - sh / 2 },
                { cx + (sw * 3) / 4, cy + sh / 3 },
                { cx, cy + sh },
                { cx - (sw * 3) / 4, cy + sh / 3 }
            };
            POINT shld6[6] = { shld[0], shld[1], shld[2], shld[3], shld[4], { cx - sw, cy - sh / 2 } };
            Polygon(hdc, shld6, 6);
            /* Cross inside shield */
            int cr = std::max(2, sw / 2);
            MoveToEx(hdc, cx, cy - cr, nullptr); LineTo(hdc, cx, cy + cr);
            MoveToEx(hdc, cx - cr, cy, nullptr); LineTo(hdc, cx + cr, cy);
            break;
        }
        case PowerIconKind::AdvBootMenuList: {
            int dx = std::max(4, (s * 26) / 100);
            int dy = std::max(3, (s * 18) / 100);
            for (int k = -1; k <= 1; ++k) {
                MoveToEx(hdc, cx - dx, cy + k * dy, nullptr);
                LineTo(hdc, cx + dx, cy + k * dy);
            }
            break;
        }
        case PowerIconKind::AdvNormalCheck: {
            int d = std::max(4, (s * 26) / 100);
            MoveToEx(hdc, cx - d, cy, nullptr);
            LineTo(hdc, cx - d / 4, cy + d);
            LineTo(hdc, cx + d, cy - d);
            break;
        }
        case PowerIconKind::AdvMemDiagRam: {
            int rw = std::max(5, (s * 30) / 100);
            int rh = std::max(3, (s * 16) / 100);
            Rectangle(hdc, cx - rw, cy - rh, cx + rw, cy + rh);
            for (int px = cx - rw + 2; px <= cx + rw - 2; px += std::max(3, rw / 2)) {
                MoveToEx(hdc, px, cy + rh, nullptr); LineTo(hdc, px, cy + rh + std::max(2, s / 10));
            }
            break;
        }
        case PowerIconKind::EmergencyPowerOff:
        case PowerIconKind::EmergencyReset: {
            /* High-contrast Yellow-White Lightning Bolt for Direct Hardware/Motherboard Cut */
            HPEN ypen = CreatePen(PS_SOLID, 1, RGB(254, 240, 138));
            HBRUSH ybr = CreateSolidBrush(RGB(254, 240, 138));
            SelectObject(hdc, ypen);
            SelectObject(hdc, ybr);
            int dx = std::max(3, (s * 24) / 100);
            int dy = std::max(4, (s * 34) / 100);
            POINT bolt[6] = {
                { cx + dx / 3, cy - dy },
                { cx - dx,     cy + dy / 8 },
                { cx,          cy + dy / 8 },
                { cx - dx / 3, cy + dy },
                { cx + dx,     cy - dy / 8 },
                { cx,          cy - dy / 8 }
            };
            Polygon(hdc, bolt, 6);
            DeleteObject(ybr);
            DeleteObject(ypen);
            break;
        }
        case PowerIconKind::EmergencyHalt: {
            int d = std::max(4, (s * 26) / 100);
            Ellipse(hdc, cx - d, cy - d, cx + d, cy + d);
            MoveToEx(hdc, cx - d / 2, cy, nullptr);
            LineTo(hdc, cx + d / 2, cy);
            break;
        }
    }

    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(wbr);
    DeleteObject(wpen);
}

void power_win32_init(HINSTANCE hInst, HWND hwnd_host, const PowerUiCallbacks& cb) {
    g_pwr.hInst = hInst;
    g_pwr.hwnd_host = hwnd_host;
    g_pwr.cb = cb;

    g_pwr.f_header = CreateFontW(-20, 0, 0, 0, FW_BOLD,     FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_pwr.f_bold   = CreateFontW(-13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_pwr.f_main   = CreateFontW(-13, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_pwr.f_small  = CreateFontW(-11, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_pwr.f_mono   = CreateFontW(-11, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");

    auto reg = [&](const wchar_t* cls, WNDPROC proc, UINT style) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.lpfnWndProc = proc;
        wc.lpszClassName = cls;
        wc.style = style;
        RegisterClassExW(&wc);
    };
    reg(kClsPowerDialog, power_dialog_proc, CS_DROPSHADOW);
    reg(kClsPowerFlyout, power_flyout_proc, CS_DROPSHADOW);
}

void power_win32_shutdown() {
    power_win32_hide_flyout();
    power_win32_hide_dialog();
    if (g_pwr.hwnd_dlg)    { DestroyWindow(g_pwr.hwnd_dlg);    g_pwr.hwnd_dlg = nullptr; }
    if (g_pwr.hwnd_flyout) { DestroyWindow(g_pwr.hwnd_flyout); g_pwr.hwnd_flyout = nullptr; }
    auto del = [](HFONT& f) { if (f) { DeleteObject(f); f = nullptr; } };
    del(g_pwr.f_header); del(g_pwr.f_bold); del(g_pwr.f_main); del(g_pwr.f_small); del(g_pwr.f_mono);
}

void power_win32_show_dialog(bool focus_advanced, bool arm_emergency) {
    (void)focus_advanced;
    ensure_acpi_queried();
    g_pwr.emerg_armed = arm_emergency;
    g_pwr.dlg_hover = -1;
    g_pwr.dlg_status.clear();

    const int W = 700, H = 548;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - W) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - H) / 2;
    if (!g_pwr.hwnd_dlg) {
        g_pwr.hwnd_dlg = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
            kClsPowerDialog, L"Turn off computer — UltraShell v6.1",
            WS_POPUP | WS_BORDER,
            sx, sy, W, H, g_pwr.hwnd_host, nullptr, g_pwr.hInst, nullptr);
    } else {
        SetWindowPos(g_pwr.hwnd_dlg, HWND_TOPMOST, sx, sy, W, H, SWP_SHOWWINDOW);
    }
    if (g_pwr.hwnd_dlg) {
        ShowWindow(g_pwr.hwnd_dlg, SW_SHOW);
        SetForegroundWindow(g_pwr.hwnd_dlg);
        InvalidateRect(g_pwr.hwnd_dlg, nullptr, FALSE);
    }
}

void power_win32_hide_dialog() {
    if (g_pwr.hwnd_dlg) ShowWindow(g_pwr.hwnd_dlg, SW_HIDE);
}

bool power_win32_is_dialog_visible() {
    return g_pwr.hwnd_dlg && IsWindowVisible(g_pwr.hwnd_dlg);
}

void power_win32_show_flyout(int anchor_x, int anchor_y) {
    build_flyout_items();
    g_pwr.fly_hover = -1;

    int W = 310;
    int H = 36;
    for (const auto& it : g_pwr.fly_items) H += it.is_sep ? 8 : 32;

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int x = anchor_x;
    int y = anchor_y - H;
    if (x + W > sw - 8) x = sw - W - 8;
    if (x < 8) x = 8;
    if (y < 8) y = std::min(sh - H - 8, anchor_y + 4);
    if (y < 8) y = 8;

    if (!g_pwr.hwnd_flyout) {
        g_pwr.hwnd_flyout = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
            kClsPowerFlyout, L"UltraShell XP Power Menu",
            WS_POPUP,
            x, y, W, H, g_pwr.hwnd_host, nullptr, g_pwr.hInst, nullptr);
    } else {
        SetWindowPos(g_pwr.hwnd_flyout, HWND_TOPMOST, x, y, W, H, SWP_SHOWWINDOW);
    }
    if (g_pwr.hwnd_flyout) {
        ShowWindow(g_pwr.hwnd_flyout, SW_SHOW);
        SetForegroundWindow(g_pwr.hwnd_flyout);
        InvalidateRect(g_pwr.hwnd_flyout, nullptr, FALSE);
    }
}

void power_win32_hide_flyout() {
    if (g_pwr.hwnd_flyout) ShowWindow(g_pwr.hwnd_flyout, SW_HIDE);
}

} // namespace openshell

#endif /* _WIN32 */
