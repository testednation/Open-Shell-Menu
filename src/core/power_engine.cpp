/*
 * UltraShell Zero-Dependency Power, Advanced Startup & Direct Motherboard Engine
 */
#include "openshell/power_engine.hpp"
#include "openshell/ipc_protocol.hpp"

#include <cstdio>
#include <cstring>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <shellapi.h>
#endif

namespace openshell {

namespace {

uint32_t rd_le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
          (static_cast<uint32_t>(p[1]) << 8) |
          (static_cast<uint32_t>(p[2]) << 16) |
          (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t rd_le64(const uint8_t* p) {
    return static_cast<uint64_t>(rd_le32(p)) |
          (static_cast<uint64_t>(rd_le32(p + 4)) << 32);
}

std::string trim_ascii_fixed(const uint8_t* p, size_t n) {
    std::string s;
    s.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        if (p[i] == 0) break;
        if (p[i] >= 32 && p[i] < 127) s.push_back(static_cast<char>(p[i]));
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

} // namespace

const char* acpi_address_space_name(uint8_t space_id) {
    switch (space_id) {
        case 0:  return "SysMem";
        case 1:  return "SysIO";
        case 2:  return "PCI-Cfg";
        case 3:  return "EC";
        case 4:  return "SMBus";
        case 0x7F: return "FFH";
        default: return "Other";
    }
}

AcpiFadtInfo parse_acpi_fadt(const uint8_t* data, size_t len) {
    AcpiFadtInfo info;
    if (!data || len < 116) return info;
    if (std::memcmp(data, "FACP", 4) != 0) return info;

    info.valid        = true;
    info.revision     = data[8];
    info.oem_id       = trim_ascii_fixed(data + 10, 6);
    info.oem_table_id = trim_ascii_fixed(data + 16, 8);
    info.smi_cmd_port = rd_le32(data + 48);
    info.pm1a_cnt_blk = rd_le32(data + 64);
    info.pm1b_cnt_blk = rd_le32(data + 68);
    info.fadt_flags   = rd_le32(data + 112);
    info.reset_reg_supported = (info.fadt_flags & (1U << 10)) != 0;

    /* ACPI 2.0+ FADT includes RESET_REG (offset 116, 12-byte GAS) and RESET_VALUE (offset 128) */
    if (len >= 129) {
        info.reset_reg_space = data[116];
        info.reset_reg_addr  = rd_le64(data + 120);
        info.reset_value     = data[128];
    }

    char buf[220];
    if (info.reset_reg_supported && info.reset_reg_addr != 0) {
        std::snprintf(buf, sizeof(buf),
            "Board %s (%s) | ACPI PM1a_CNT=0x%04X (S5) | RESET_REG=%s 0x%llX (val 0x%02X)",
            info.oem_id.empty() ? "ACPI" : info.oem_id.c_str(),
            info.oem_table_id.empty() ? "FADT" : info.oem_table_id.c_str(),
            static_cast<unsigned>(info.pm1a_cnt_blk),
            acpi_address_space_name(info.reset_reg_space),
            static_cast<unsigned long long>(info.reset_reg_addr),
            static_cast<unsigned>(info.reset_value));
    } else {
        std::snprintf(buf, sizeof(buf),
            "Board %s (%s) | ACPI PM1a_CNT=0x%04X (S5) | Legacy Reset: PCI 0xCF9 / KBC 0x64",
            info.oem_id.empty() ? "ACPI" : info.oem_id.c_str(),
            info.oem_table_id.empty() ? "FADT" : info.oem_table_id.c_str(),
            static_cast<unsigned>(info.pm1a_cnt_blk));
    }
    info.summary_line = buf;
    return info;
}

std::vector<PowerActionSpec> build_all_power_specs() {
    std::vector<PowerActionSpec> v;
    auto add = [&](const char* verb, const char* label, const char* sub,
                   PowerCategory cat, PowerIconKind ic, uint32_t rgb, bool confirm = false) {
        v.push_back({verb, label, sub, cat, ic, rgb, confirm});
    };

    /* Standard Windows XP-style Power Actions */
    add("power:shutdown",        "Turn Off",                "Clean ACPI power off",               PowerCategory::Standard,        PowerIconKind::TurnOffRed,        0xDC2626U);
    add("power:hybrid_shutdown", "Hybrid Shutdown",         "Fast Startup kernel hibernation (shutdown /s /hybrid)", PowerCategory::Standard, PowerIconKind::TurnOffRed, 0xDC2626U);
    add("power:full_shutdown",   "Full Shutdown",           "Clean cold power off without Fast Startup (shutdown /s /f)", PowerCategory::Standard, PowerIconKind::TurnOffRed, 0xB91C1CU);
    add("power:restart",         "Restart",                 "Reboot Windows cleanly",             PowerCategory::Standard,        PowerIconKind::RestartGreen,      0x16A34AU);
    add("power:restartapps",   "Restart & Reopen Apps",   "Hydrated reboot (shutdown -g)",      PowerCategory::Standard,        PowerIconKind::RestartAppsTeal,   0x10B981U);
    add("power:sleep",         "Stand By",                "Low-power sleep (ACPI S3)",          PowerCategory::Standard,        PowerIconKind::StandByAmber,      0xF59E0BU);
    add("power:hibernate",     "Hibernate",               "Save RAM to disk & power off (S4)",  PowerCategory::Standard,        PowerIconKind::HibernateIndigo,   0x6366F1U);
    add("power:signout",       "Log Off",                 "Close apps & end Windows session",   PowerCategory::Standard,        PowerIconKind::LogOffGoldKey,     0xD97706U);
    add("power:lock",          "Lock Computer",           "Lock workstation immediately",       PowerCategory::Standard,        PowerIconKind::LockBluePadlock,   0x0284C7U);
    add("power:switchuser",    "Switch User",             "Keep apps open & switch account",    PowerCategory::Standard,        PowerIconKind::SwitchUserCyan,    0x0EA5E9U);

    /* Advanced Startup & Firmware Boot Options */
    add("power:adv_winre",        "Advanced Startup (WinRE)", "Boot recovery & startup settings", PowerCategory::AdvancedStartup, PowerIconKind::AdvWinReGear,      0x0EA5E9U);
    add("power:adv_uefi",         "UEFI / BIOS Firmware",     "Reboot straight to mobo setup",    PowerCategory::AdvancedStartup, PowerIconKind::AdvUefiChip,       0x2563EBU);
    add("power:adv_safemode",     "Safe Mode (Minimal)",      "bcdedit safeboot minimal + reboot",PowerCategory::AdvancedStartup, PowerIconKind::AdvSafeModeShield, 0xF97316U);
    add("power:adv_safemode_net", "Safe Mode + Networking",   "bcdedit safeboot network + reboot",PowerCategory::AdvancedStartup, PowerIconKind::AdvSafeModeShield, 0xEA580CU);
    add("power:adv_safemode_cmd", "Safe Mode + Cmd Prompt",   "Minimal safeboot alternate shell", PowerCategory::AdvancedStartup, PowerIconKind::AdvSafeModeShield, 0xD97706U);
    add("power:adv_bootmenu",     "F8 Boot Options Menu",     "Force Windows Boot Manager menu",  PowerCategory::AdvancedStartup, PowerIconKind::AdvBootMenuList,   0x8B5CF6U);
    add("power:adv_normal_boot",  "Clear Safe Mode Flag",     "Restore normal Windows boot",      PowerCategory::AdvancedStartup, PowerIconKind::AdvNormalCheck,    0x10B981U);
    add("power:adv_memdiag",      "Memory Diagnostic",        "Schedule mdsched.exe RAM check",   PowerCategory::AdvancedStartup, PowerIconKind::AdvMemDiagRam,     0x14B8A6U);

    /* Emergency Direct Motherboard / Kernel HAL Power Calls */
    add("power:emergency_poweroff", "Emergency Hard Power Off", "Direct Kernel HAL -> ACPI S5 cut",      PowerCategory::EmergencyDirect, PowerIconKind::EmergencyPowerOff, 0xDC2626U, true);
    add("power:emergency_reboot",   "Emergency Hard Reset",     "Direct Kernel HAL -> FADT/0xCF9 reset",   PowerCategory::EmergencyDirect, PowerIconKind::EmergencyReset,    0xEA580CU, true);
    add("power:emergency_halt",     "Emergency Kernel Halt",    "Direct NtShutdownSystem(NoReboot)",       PowerCategory::EmergencyDirect, PowerIconKind::EmergencyHalt,     0x991B1BU, true);
    return v;
}

const PowerActionSpec* find_power_spec(const std::string& verb, const std::vector<PowerActionSpec>& specs) {
    for (const auto& s : specs) {
        if (s.verb == verb) return &s;
    }
    return nullptr;
}

PowerIconKind power_icon_for_verb(const std::string& verb) {
    if (verb == "power:shutdown" || verb == "power:hybrid_shutdown" || verb == "power:hybridshutdown" ||
        verb == "power:full_shutdown" || verb == "power:fullshutdown")
        return PowerIconKind::TurnOffRed;
    if (verb == "power:restart")           return PowerIconKind::RestartGreen;
    if (verb == "power:restartapps")       return PowerIconKind::RestartAppsTeal;
    if (verb == "power:sleep" || verb == "power:standby") return PowerIconKind::StandByAmber;
    if (verb == "power:hibernate")         return PowerIconKind::HibernateIndigo;
    if (verb == "power:signout" || verb == "power:logoff") return PowerIconKind::LogOffGoldKey;
    if (verb == "power:lock")              return PowerIconKind::LockBluePadlock;
    if (verb == "power:switchuser")        return PowerIconKind::SwitchUserCyan;
    if (verb == "power:adv_winre")         return PowerIconKind::AdvWinReGear;
    if (verb == "power:adv_uefi")          return PowerIconKind::AdvUefiChip;
    if (verb == "power:adv_safemode" || verb == "power:adv_safemode_net" || verb == "power:adv_safemode_cmd")
        return PowerIconKind::AdvSafeModeShield;
    if (verb == "power:adv_bootmenu")      return PowerIconKind::AdvBootMenuList;
    if (verb == "power:adv_normal_boot")   return PowerIconKind::AdvNormalCheck;
    if (verb == "power:adv_memdiag")       return PowerIconKind::AdvMemDiagRam;
    if (verb == "power:emergency_poweroff")return PowerIconKind::EmergencyPowerOff;
    if (verb == "power:emergency_reboot")  return PowerIconKind::EmergencyReset;
    if (verb == "power:emergency_halt")    return PowerIconKind::EmergencyHalt;
    return PowerIconKind::TurnOffRed;
}

bool build_advanced_startup_command(const std::string& verb, BootCmdSpec& out) {
    out = {};
    if (verb == "power:hybrid_shutdown" || verb == "power:hybridshutdown") {
        out.exe = "shutdown.exe";
        out.args = "/s /hybrid /f /t 0";
        out.needs_admin = false;
        return true;
    }
    if (verb == "power:full_shutdown" || verb == "power:fullshutdown") {
        out.exe = "shutdown.exe";
        out.args = "/s /f /t 0";
        out.needs_admin = false;
        return true;
    }
    if (verb == "power:adv_winre") {
        out.exe = "shutdown.exe";
        out.args = "/r /o /f /t 0";
        out.needs_admin = false;
        return true;
    }
    if (verb == "power:adv_uefi") {
        out.exe = "shutdown.exe";
        out.args = "/r /fw /f /t 0";
        out.needs_admin = true;
        return true;
    }
    if (verb == "power:adv_safemode") {
        out.exe = "cmd.exe";
        out.args = "/c bcdedit /set {current} safeboot minimal && shutdown /r /f /t 0";
        out.needs_admin = true;
        return true;
    }
    if (verb == "power:adv_safemode_net") {
        out.exe = "cmd.exe";
        out.args = "/c bcdedit /set {current} safeboot network && shutdown /r /f /t 0";
        out.needs_admin = true;
        return true;
    }
    if (verb == "power:adv_safemode_cmd") {
        out.exe = "cmd.exe";
        out.args = "/c bcdedit /set {current} safeboot minimal && bcdedit /set {current} safebootalternateshell yes && shutdown /r /f /t 0";
        out.needs_admin = true;
        return true;
    }
    if (verb == "power:adv_bootmenu") {
        out.exe = "cmd.exe";
        out.args = "/c bcdedit /set {bootmgr} displaybootmenu yes && bcdedit /set {current} advancedoptions yes && shutdown /r /f /t 0";
        out.needs_admin = true;
        return true;
    }
    if (verb == "power:adv_normal_boot") {
        out.exe = "cmd.exe";
        out.args = "/c bcdedit /deletevalue {current} safeboot & bcdedit /deletevalue {current} safebootalternateshell & bcdedit /deletevalue {current} advancedoptions";
        out.needs_admin = true;
        return true;
    }
    if (verb == "power:adv_memdiag") {
        out.exe = "mdsched.exe";
        out.args = "";
        out.needs_admin = true;
        return true;
    }
    return false;
}

#ifdef _WIN32

namespace {

std::wstring u8_to_w(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

bool enable_shutdown_privilege() {
    bool ok = false;
    /* 1. Try ntdll!RtlAdjustPrivilege(19 = SE_SHUTDOWN_PRIVILEGE) */
    HMODULE hNt = GetModuleHandleW(L"ntdll.dll");
    if (hNt) {
        typedef LONG (NTAPI *PFN_RtlAdjustPrivilege)(ULONG, BOOLEAN, BOOLEAN, PBOOLEAN);
        auto pRtl = reinterpret_cast<PFN_RtlAdjustPrivilege>(
            reinterpret_cast<void*>(GetProcAddress(hNt, "RtlAdjustPrivilege")));
        if (pRtl) {
            BOOLEAN prev = FALSE;
            if (pRtl(19U, TRUE, FALSE, &prev) == 0) ok = true;
        }
    }
    /* 2. Standard Win32 AdjustTokenPrivileges */
    HANDLE hTok = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hTok)) {
        TOKEN_PRIVILEGES tp{};
        if (LookupPrivilegeValueW(nullptr, L"SeShutdownPrivilege", &tp.Privileges[0].Luid)) {
            tp.PrivilegeCount = 1;
            tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            if (AdjustTokenPrivileges(hTok, FALSE, &tp, 0, nullptr, nullptr) &&
                GetLastError() == ERROR_SUCCESS) {
                ok = true;
            }
        }
        CloseHandle(hTok);
    }
    return ok;
}

void flush_fixed_volumes_best_effort() {
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if ((mask & (1U << i)) == 0) continue;
        wchar_t root[4] = { static_cast<wchar_t>(L'A' + i), L':', L'\\', L'\0' };
        if (GetDriveTypeW(root) != DRIVE_FIXED) continue;
        wchar_t vol[8] = { L'\\', L'\\', L'.', L'\\', static_cast<wchar_t>(L'A' + i), L':', L'\0', L'\0' };
        HANDLE hv = CreateFileW(vol, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                nullptr, OPEN_EXISTING, 0, nullptr);
        if (hv != INVALID_HANDLE_VALUE) {
            FlushFileBuffers(hv);
            CloseHandle(hv);
        }
    }
}

} // namespace

AcpiFadtInfo query_motherboard_acpi_info_win32() {
    AcpiFadtInfo info;
    HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
    if (hK32) {
        typedef UINT (WINAPI *PFN_GetSystemFirmwareTable)(DWORD, DWORD, PVOID, DWORD);
        auto pGet = reinterpret_cast<PFN_GetSystemFirmwareTable>(
            reinterpret_cast<void*>(GetProcAddress(hK32, "GetSystemFirmwareTable")));
        if (pGet) {
            /* Provider = 'ACPI' (0x41435049), Table = 'FACP' little-endian (0x50434146) */
            const DWORD kAcpiProvider = 0x41435049U;
            const DWORD kFacpTable    = 0x50434146U;
            UINT needed = pGet(kAcpiProvider, kFacpTable, nullptr, 0);
            if (needed >= 116 && needed <= 65536) {
                std::vector<uint8_t> buf(needed);
                UINT got = pGet(kAcpiProvider, kFacpTable, buf.data(), needed);
                if (got >= 116) {
                    info = parse_acpi_fadt(buf.data(), got);
                }
            }
        }
    }
    if (!info.valid) {
        /* Clean fallback summary when running under Wine or WinXP without GetSystemFirmwareTable */
        info.pm1a_cnt_blk = 0x1804U;
        info.reset_reg_space = 1; /* SysIO */
        info.reset_reg_addr = 0x0CF9ULL;
        info.reset_value = 0x06U;
        info.reset_reg_supported = true;
        info.summary_line = "Kernel HAL Direct Path | ACPI S5 PM1a_CNT / FADT RESET_REG (0xCF9 val 0x06) / KBC 0x64";
    }
    return info;
}

PowerExecResult execute_emergency_motherboard_power_win32(EmergencyPowerAction action, uint8_t flags) {
    PowerExecResult res;

    if ((flags & OS_EMERG_FLAG_SKIP_DISK_FLUSH) == 0) {
        flush_fixed_volumes_best_effort();
    }

    enable_shutdown_privilege();

    HMODULE hNt = GetModuleHandleW(L"ntdll.dll");
    if (!hNt) hNt = LoadLibraryW(L"ntdll.dll");

    /*
     * Tier 1: ntdll!NtSetSystemPowerState with POWER_ACTION_CRITICAL (0x80000000) | POWER_ACTION_DISABLE_WAKES (0x40000000)
     * Forces the Windows Kernel Power Manager & ACPI.sys driver to transition the motherboard power state
     * immediately without querying applications, services, or Winlogon.
     */
    if (hNt && (action == EmergencyPowerAction::PowerOffAcpiS5 || action == EmergencyPowerAction::HardResetMobo)) {
        typedef LONG (NTAPI *PFN_NtSetSystemPowerState)(ULONG SystemAction, ULONG MinSystemState, ULONG Flags);
        auto pSetPwr = reinterpret_cast<PFN_NtSetSystemPowerState>(
            reinterpret_cast<void*>(GetProcAddress(hNt, "NtSetSystemPowerState")));
        if (pSetPwr) {
            /* POWER_ACTION: PowerActionShutdownReset=5, PowerActionShutdownOff=6; PowerSystemShutdown=6 */
            const ULONG kAction = (action == EmergencyPowerAction::HardResetMobo) ? 5UL : 6UL;
            const ULONG kState  = 6UL; /* PowerSystemShutdown (S5) */
            const ULONG kFlags  = 0x80000000UL | 0x40000000UL; /* POWER_ACTION_CRITICAL | POWER_ACTION_DISABLE_WAKES */
            LONG st = pSetPwr(kAction, kState, kFlags);
            if (st == 0) {
                res.success = true;
                res.method = "NtSetSystemPowerState(POWER_ACTION_CRITICAL)";
                res.detail = (action == EmergencyPowerAction::HardResetMobo)
                    ? "Direct ACPI.sys critical motherboard reset dispatched."
                    : "Direct ACPI.sys critical motherboard S5 power-off dispatched.";
                return res;
            }
            res.error_code = static_cast<uint32_t>(st);
        }
    }

    /*
     * Tier 2: ntdll!NtShutdownSystem -> Direct Kernel HAL (HalReturnToFirmware -> ACPI PM1a_CNT / FADT RESET_REG / 0xCF9 / KBC 0x64)
     * Bypasses CSRSS, Winlogon, Explorer, and every user-mode process completely.
     */
    if (hNt) {
        typedef LONG (NTAPI *PFN_NtShutdownSystem)(ULONG Action);
        auto pShut = reinterpret_cast<PFN_NtShutdownSystem>(
            reinterpret_cast<void*>(GetProcAddress(hNt, "NtShutdownSystem")));
        if (pShut) {
            /* SHUTDOWN_ACTION: ShutdownNoReboot=0, ShutdownReboot=1, ShutdownPowerOff=2 */
            ULONG nt_act = 2UL;
            if (action == EmergencyPowerAction::HardResetMobo) nt_act = 1UL;
            else if (action == EmergencyPowerAction::KernelHalt) nt_act = 0UL;
            LONG st = pShut(nt_act);
            if (st == 0) {
                res.success = true;
                res.method = "NtShutdownSystem(HAL/ACPI Direct)";
                res.detail = "Direct Kernel HAL motherboard power command completed.";
                return res;
            }
            res.error_code = static_cast<uint32_t>(st);
        }
    }

    /*
     * Tier 3: Escalate to LocalSystem UltraShellMftSvc.exe over Named Pipe IPC
     * (when UltraShellMenu.exe runs non-elevated and lacks SeShutdownPrivilege).
     */
    if ((flags & OS_EMERG_FLAG_ALLOW_SVC_IPC) != 0) {
        IpcEmergencyPowerRequest req;
        req.magic  = OS_EMERGENCY_POWER_MAGIC;
        req.action = static_cast<uint8_t>(action);
        req.flags  = static_cast<uint8_t>(flags & ~OS_EMERG_FLAG_ALLOW_SVC_IPC);
        IpcEmergencyPowerResponse resp;
        if (ipc_win32_client_emergency_power(req, resp, 3000) && resp.status == IpcStatus::Ok) {
            res.success = true;
            res.method = "UltraShellMftSvc(LocalSystem HAL/ACPI)";
            res.detail = resp.detail;
            return res;
        }
    }

    /* Tier 4: Win32 Forced Emergency Fallback */
    UINT ewx = (action == EmergencyPowerAction::HardResetMobo) ? EWX_REBOOT : EWX_POWEROFF;
    if (ExitWindowsEx(ewx | EWX_FORCE | 0x00000010U /* EWX_FORCEIFHUNG */, SHTDN_REASON_MAJOR_OTHER)) {
        res.success = true;
        res.method = "ExitWindowsEx(EWX_FORCEIFHUNG)";
        res.detail = "Forced Win32 emergency power call dispatched.";
        return res;
    }

    res.success = false;
    if (res.error_code == 0) res.error_code = GetLastError();
    res.method = "Failed";
    res.detail = "Emergency motherboard power denied (run as Administrator or install UltraShellMftSvc).";
    return res;
}

PowerExecResult execute_power_verb_win32(const std::string& verb) {
    PowerExecResult res;

    if (verb == "power:lock") {
        res.success = LockWorkStation() != FALSE;
        res.method = "LockWorkStation";
        res.detail = res.success ? "Workstation locked." : "LockWorkStation failed.";
        return res;
    }
    if (verb == "power:signout" || verb == "power:logoff") {
        res.success = ExitWindowsEx(EWX_LOGOFF, 0) != FALSE;
        res.method = "ExitWindowsEx(EWX_LOGOFF)";
        res.detail = res.success ? "Signing out..." : "Log off failed.";
        return res;
    }
    if (verb == "power:switchuser") {
        HMODULE hWts = LoadLibraryW(L"wtsapi32.dll");
        if (hWts) {
            typedef BOOL (WINAPI *PFN_WTSDisconnectSession)(HANDLE, DWORD, BOOL);
            auto pfn = reinterpret_cast<PFN_WTSDisconnectSession>(
                reinterpret_cast<void*>(GetProcAddress(hWts, "WTSDisconnectSession")));
            if (pfn && pfn(nullptr, static_cast<DWORD>(-1) /* WTS_CURRENT_SESSION */, FALSE)) {
                FreeLibrary(hWts);
                res.success = true;
                res.method = "WTSDisconnectSession";
                res.detail = "Switched to user sign-in screen.";
                return res;
            }
            FreeLibrary(hWts);
        }
        res.success = LockWorkStation() != FALSE;
        res.method = "LockWorkStation(Fallback)";
        res.detail = "Locked for user switch.";
        return res;
    }
    if (verb == "power:sleep" || verb == "power:standby" || verb == "power:hibernate") {
        HMODULE hPowr = LoadLibraryW(L"powrprof.dll");
        if (hPowr) {
            typedef BOOLEAN (WINAPI *PFN_SetSuspendState)(BOOLEAN, BOOLEAN, BOOLEAN);
            auto pfn = reinterpret_cast<PFN_SetSuspendState>(
                reinterpret_cast<void*>(GetProcAddress(hPowr, "SetSuspendState")));
            if (pfn) {
                res.success = pfn(verb == "power:hibernate" ? TRUE : FALSE, FALSE, FALSE) != FALSE;
                res.method = "powrprof!SetSuspendState";
                res.detail = res.success ? "Suspending system..." : "SetSuspendState failed.";
            }
            FreeLibrary(hPowr);
        }
        return res;
    }
    if (verb == "power:restartapps") {
        enable_shutdown_privilege();
        typedef DWORD (WINAPI *PFN_InitiateShutdownW)(LPWSTR, LPWSTR, DWORD, DWORD, DWORD);
        HMODULE hAdv = GetModuleHandleW(L"advapi32.dll");
        if (!hAdv) hAdv = LoadLibraryW(L"advapi32.dll");
        if (hAdv) {
            auto pfn = reinterpret_cast<PFN_InitiateShutdownW>(
                reinterpret_cast<void*>(GetProcAddress(hAdv, "InitiateShutdownW")));
            if (pfn && pfn(nullptr, nullptr, 0, 0x00000004U | 0x00000080U, SHTDN_REASON_MAJOR_OTHER) == ERROR_SUCCESS) {
                res.success = true;
                res.method = "InitiateShutdownW(SHUTDOWN_RESTARTAPPS)";
                res.detail = "Hydrated reboot initiated.";
                return res;
            }
        }
        ShellExecuteW(nullptr, L"open", L"shutdown.exe", L"/g /t 0", nullptr, SW_HIDE);
        res.success = true;
        res.method = "shutdown.exe /g /t 0";
        res.detail = "Hydrated reboot initiated via shutdown.exe.";
        return res;
    }

    /* Emergency Direct Motherboard calls */
    if (verb == "power:emergency_poweroff") {
        return execute_emergency_motherboard_power_win32(EmergencyPowerAction::PowerOffAcpiS5, OS_EMERG_FLAG_ALLOW_SVC_IPC);
    }
    if (verb == "power:emergency_reboot") {
        return execute_emergency_motherboard_power_win32(EmergencyPowerAction::HardResetMobo, OS_EMERG_FLAG_ALLOW_SVC_IPC);
    }
    if (verb == "power:emergency_halt") {
        return execute_emergency_motherboard_power_win32(EmergencyPowerAction::KernelHalt, OS_EMERG_FLAG_ALLOW_SVC_IPC);
    }

    /* Fast Startup Hybrid Shutdown (CS#32) */
    if (verb == "power:hybrid_shutdown" || verb == "power:hybridshutdown") {
        enable_shutdown_privilege();
        typedef DWORD (WINAPI *PFN_InitiateShutdownW)(LPWSTR, LPWSTR, DWORD, DWORD, DWORD);
        HMODULE hAdv = GetModuleHandleW(L"advapi32.dll");
        if (!hAdv) hAdv = LoadLibraryW(L"advapi32.dll");
        if (hAdv) {
            auto pfn = reinterpret_cast<PFN_InitiateShutdownW>(
                reinterpret_cast<void*>(GetProcAddress(hAdv, "InitiateShutdownW")));
            if (pfn && pfn(nullptr, nullptr, 0, 0x00000200U | 0x00000008U, SHTDN_REASON_MAJOR_OTHER) == ERROR_SUCCESS) {
                res.success = true;
                res.method = "InitiateShutdownW(SHUTDOWN_HYBRID | SHUTDOWN_POWEROFF)";
                res.detail = "Hybrid shutdown (Fast Startup) initiated.";
                return res;
            }
        }
        ShellExecuteW(nullptr, L"open", L"shutdown.exe", L"/s /hybrid /f /t 0", nullptr, SW_HIDE);
        res.success = true;
        res.method = "shutdown.exe /s /hybrid /f /t 0";
        res.detail = "Hybrid shutdown (Fast Startup) initiated via shutdown.exe.";
        return res;
    }

    /* Full Cold Shutdown Bypassing Fast Startup (CS#32) */
    if (verb == "power:full_shutdown" || verb == "power:fullshutdown") {
        enable_shutdown_privilege();
        res.success = ExitWindowsEx(EWX_POWEROFF | 0x00000004 /* EWX_FORCEIFHUNG */, SHTDN_REASON_MAJOR_OTHER) != FALSE;
        if (!res.success) {
            ShellExecuteW(nullptr, L"open", L"shutdown.exe", L"/s /f /t 0", nullptr, SW_HIDE);
            res.success = true;
            res.method = "shutdown.exe /s /f /t 0";
        } else {
            res.method = "ExitWindowsEx(EWX_POWEROFF | EWX_FORCEIFHUNG)";
        }
        res.detail = "Full cold shutdown initiated.";
        return res;
    }

    /* Advanced Startup Options (WinRE, UEFI/BIOS, Safe Mode, Boot Menu, Clear Safe Mode, Memory Diag) */
    BootCmdSpec bcmd;
    if (build_advanced_startup_command(verb, bcmd)) {
        const wchar_t* verb_w = bcmd.needs_admin ? L"runas" : L"open";
        HINSTANCE hi = ShellExecuteW(nullptr, verb_w, u8_to_w(bcmd.exe).c_str(),
            bcmd.args.empty() ? nullptr : u8_to_w(bcmd.args).c_str(), nullptr, SW_HIDE);
        res.success = reinterpret_cast<uintptr_t>(hi) > 32;
        res.method = bcmd.exe + " " + bcmd.args;
        res.detail = res.success
            ? ("Advanced startup command dispatched: " + bcmd.exe)
            : "Elevation cancelled or command failed.";
        return res;
    }

    /* Standard Shutdown / Restart */
    enable_shutdown_privilege();
    if (verb == "power:restart") {
        res.success = ExitWindowsEx(EWX_REBOOT, SHTDN_REASON_MAJOR_OTHER) != FALSE;
        res.method = "ExitWindowsEx(EWX_REBOOT)";
    } else {
        res.success = ExitWindowsEx(EWX_POWEROFF, SHTDN_REASON_MAJOR_OTHER) != FALSE;
        res.method = "ExitWindowsEx(EWX_POWEROFF)";
    }
    res.detail = res.success ? "Power action initiated." : "Power action failed.";
    return res;
}

#endif /* _WIN32 */

} // namespace openshell
