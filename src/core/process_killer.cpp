/*
 * UltraShell Zero-Dependency Reimplementation
 * Process Force-Close Engine with Optional TrustedInstaller Escalation
 *
 * Uses strictly Windows XP SP3 -> Windows 11 stock Win32 APIs (kernel32, user32, advapi32).
 */
#include "openshell/process_killer.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

#ifdef _WIN32
#  include <tlhelp32.h>
#  include "openshell/ipc_protocol.hpp"
#endif

namespace openshell {

namespace {

std::string lower_ascii(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string basename_of(const std::string& p) {
    size_t pos = p.find_last_of("\\/");
    return (pos == std::string::npos) ? p : p.substr(pos + 1);
}

#ifdef _WIN32
std::string wide_to_utf8_pk(const wchar_t* ws) {
    if (!ws || !*ws) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws, -1, &out[0], n, nullptr, nullptr);
    return out;
}

bool try_terminate_pid_direct(uint32_t pid, DWORD& out_err) {
    out_err = 0;
    HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid));
    if (!hProc) {
        out_err = GetLastError();
        return false;
    }
    BOOL ok = TerminateProcess(hProc, 1);
    if (!ok) out_err = GetLastError();
    CloseHandle(hProc);
    return ok != FALSE;
}

bool try_terminate_pid_as_trusted_installer(uint32_t target_pid, DWORD& out_err) {
    out_err = 0;
    enable_process_privilege(L"SeDebugPrivilege");
    enable_process_privilege(L"SeImpersonatePrivilege");

    uint32_t ti_pid = 0;
    if (!start_and_get_trusted_installer_pid(ti_pid) || ti_pid == 0) {
        out_err = GetLastError();
        if (out_err == 0) out_err = ERROR_SERVICE_NOT_ACTIVE;
        return false;
    }

    HANDLE hTiProc = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, static_cast<DWORD>(ti_pid));
    if (!hTiProc) {
        out_err = GetLastError();
        return false;
    }

    HANDLE hTiToken = nullptr;
    if (!OpenProcessToken(hTiProc, TOKEN_DUPLICATE | TOKEN_QUERY, &hTiToken)) {
        out_err = GetLastError();
        CloseHandle(hTiProc);
        return false;
    }

    HANDLE hImpToken = nullptr;
    BOOL dup_ok = DuplicateTokenEx(
        hTiToken,
        MAXIMUM_ALLOWED,
        nullptr,
        SecurityImpersonation,
        TokenImpersonation,
        &hImpToken);
    if (!dup_ok || !hImpToken) {
        out_err = GetLastError();
        CloseHandle(hTiToken);
        CloseHandle(hTiProc);
        return false;
    }

    bool killed = false;
    if (ImpersonateLoggedOnUser(hImpToken)) {
        killed = try_terminate_pid_direct(target_pid, out_err);
        RevertToSelf();
    } else {
        out_err = GetLastError();
    }

    CloseHandle(hImpToken);
    CloseHandle(hTiToken);
    CloseHandle(hTiProc);
    return killed;
}
#endif /* _WIN32 */

} // namespace

const char* kill_method_name(KillMethod m) {
    switch (m) {
        case KillMethod::None:              return "None";
        case KillMethod::StandardTerminate: return "StandardTerminate";
        case KillMethod::DebugPrivilege:    return "SeDebugPrivilege";
        case KillMethod::TrustedInstaller:  return "TrustedInstaller";
        case KillMethod::ServiceBroker:     return "UltraShellMftSvc/TrustedInstaller";
        case KillMethod::BlockedProtected:  return "BlockedProtected";
        case KillMethod::Failed:            return "Failed";
    }
    return "None";
}

bool is_protected_process_name(const std::string& exe_name_or_path) {
    std::string base = lower_ascii(basename_of(exe_name_or_path));
    if (base.empty()) return false;

    static const char* kProtected[] = {
        "system",
        "system idle process",
        "registry",
        "smss.exe",
        "csrss.exe",
        "wininit.exe",
        "winlogon.exe",
        "lsass.exe",
        "services.exe",
        "dwm.exe",
        "explorer.exe",
        "ultrashellmenu.exe",
        "ultrashellmftsvc.exe"
    };
    for (const char* p : kProtected) {
        if (base == p) return true;
    }
    return false;
}

bool is_protected_window_class(const std::string& class_name) {
    std::string cls = lower_ascii(class_name);
    if (cls.empty()) return false;
    if (cls.compare(0, 11, "ultrashell_") == 0) return true;

    static const char* kProtectedCls[] = {
        "progman",
        "workerw",
        "shell_traywnd",
        "shell_secondarytraywnd",
        "dv2controlhost",
        "windows.ui.core.corewindow",
        "ultrashell_host",
        "ultrashell_menu",
        "ultrashell_startbtn",
        "ultrashell_plugindock",
        "ultrashell_settings",
        "ultrashell_opendeck_dashboard",
        "ultrashell_desktop_widget",
        "ultrashell_desktopcanvas",
        "ultrashell_taskbar",
        "ultrashell_powertoys_hub",
        "ultrashell_powertoys_overlay",
        "ultrashell_widget_trash"
    };
    for (const char* c : kProtectedCls) {
        if (cls == c) return true;
    }
    return false;
}

#ifdef _WIN32

bool enable_process_privilege(const wchar_t* priv_name) {
    if (!priv_name || !*priv_name) return false;
    HANDLE hTok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hTok)) {
        return false;
    }
    LUID luid{};
    bool ok = false;
    if (LookupPrivilegeValueW(nullptr, priv_name, &luid)) {
        TOKEN_PRIVILEGES tp{};
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Luid = luid;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        if (AdjustTokenPrivileges(hTok, FALSE, &tp, sizeof(tp), nullptr, nullptr)) {
            ok = (GetLastError() == ERROR_SUCCESS);
        }
    }
    CloseHandle(hTok);
    return ok;
}

std::string query_process_image_basename(uint32_t pid) {
    if (pid == 0) return "System Idle Process";
    if (pid == 4) return "System";

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return {};

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    std::string found;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID == static_cast<DWORD>(pid)) {
                found = wide_to_utf8_pk(pe.szExeFile);
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

bool start_and_get_trusted_installer_pid(uint32_t& out_pid) {
    out_pid = 0;
    SC_HANDLE hScm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!hScm) return false;

    SC_HANDLE hSvc = OpenServiceW(hScm, L"TrustedInstaller", SERVICE_QUERY_STATUS | SERVICE_START);
    if (!hSvc) {
        CloseServiceHandle(hScm);
        return false;
    }

    SERVICE_STATUS_PROCESS ssp{};
    DWORD needed = 0;
    bool ok = false;

    if (QueryServiceStatusEx(hSvc, SC_STATUS_PROCESS_INFO,
                             reinterpret_cast<LPBYTE>(&ssp), sizeof(ssp), &needed)) {
        if (ssp.dwCurrentState == SERVICE_STOPPED || ssp.dwCurrentState == SERVICE_STOP_PENDING) {
            StartServiceW(hSvc, 0, nullptr);
        }
        /* Poll briefly (up to ~1.5s) until TrustedInstaller has a running PID */
        for (int i = 0; i < 30; ++i) {
            if (QueryServiceStatusEx(hSvc, SC_STATUS_PROCESS_INFO,
                                     reinterpret_cast<LPBYTE>(&ssp), sizeof(ssp), &needed) &&
                ssp.dwCurrentState == SERVICE_RUNNING && ssp.dwProcessId != 0) {
                out_pid = static_cast<uint32_t>(ssp.dwProcessId);
                ok = true;
                break;
            }
            Sleep(50);
        }
    }

    CloseServiceHandle(hSvc);
    CloseServiceHandle(hScm);
    return ok;
}

ForceKillResult force_kill_pid_local(uint32_t pid, bool allow_trusted_installer) {
    ForceKillResult res{};
    res.pid = pid;
    res.process_name = query_process_image_basename(pid);

    if (pid == 0 || pid == 4 || pid == static_cast<uint32_t>(GetCurrentProcessId()) ||
        is_protected_process_name(res.process_name)) {
        res.success = false;
        res.method = KillMethod::BlockedProtected;
        res.detail = "Refused to terminate protected OS/shell/self process: " + res.process_name;
        return res;
    }

    /* Tier 1: Direct PROCESS_TERMINATE */
    DWORD err = 0;
    if (try_terminate_pid_direct(pid, err)) {
        res.success = true;
        res.method = KillMethod::StandardTerminate;
        res.detail = "Terminated " + res.process_name + " directly.";
        return res;
    }

    /* Tier 2: Enable SeDebugPrivilege and retry */
    if (enable_process_privilege(L"SeDebugPrivilege") && try_terminate_pid_direct(pid, err)) {
        res.success = true;
        res.method = KillMethod::DebugPrivilege;
        res.detail = "Terminated " + res.process_name + " with SeDebugPrivilege.";
        return res;
    }

    /* Tier 3: TrustedInstaller token impersonation */
    if (allow_trusted_installer) {
        DWORD ti_err = 0;
        if (try_terminate_pid_as_trusted_installer(pid, ti_err)) {
            res.success = true;
            res.method = KillMethod::TrustedInstaller;
            res.detail = "Terminated " + res.process_name + " with TrustedInstaller privileges.";
            return res;
        }
        if (ti_err != 0) err = ti_err;
    }

    res.success = false;
    res.method = KillMethod::Failed;
    res.win32_error = static_cast<uint32_t>(err);
    char buf[128];
    std::snprintf(buf, sizeof(buf), "Failed to terminate PID %u (%s), Win32 error %lu",
                  pid, res.process_name.c_str(), static_cast<unsigned long>(err));
    res.detail = buf;
    return res;
}

ForceKillResult force_close_window_win32(HWND hwnd, bool allow_trusted_installer, bool use_service_broker) {
    ForceKillResult res{};
    if (!hwnd || !IsWindow(hwnd)) {
        res.method = KillMethod::Failed;
        res.detail = "No valid foreground window.";
        return res;
    }

    HWND root = GetAncestor(hwnd, GA_ROOT);
    if (!root) root = hwnd;

    wchar_t cls_w[128] = {};
    GetClassNameW(root, cls_w, 127);
    std::string cls = wide_to_utf8_pk(cls_w);
    if (is_protected_window_class(cls)) {
        res.method = KillMethod::BlockedProtected;
        res.detail = "Refused to force-close protected desktop/shell window: " + cls;
        return res;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(root, &pid);
    if (pid == 0) {
        res.method = KillMethod::Failed;
        res.detail = "Could not resolve window PID.";
        return res;
    }

    /* Try local termination first (Standard -> SeDebugPrivilege -> TrustedInstaller) */
    res = force_kill_pid_local(static_cast<uint32_t>(pid), allow_trusted_installer);
    if (res.success || res.method == KillMethod::BlockedProtected) {
        return res;
    }

    /* Tier 4: Broker through LocalSystem UltraShellMftSvc (which holds SYSTEM + TrustedInstaller escalation rights) */
    if (use_service_broker && allow_trusted_installer) {
        IpcForceKillRequest kreq{};
        kreq.pid = static_cast<uint32_t>(pid);
        kreq.flags = 1U; /* bit 0: allow TrustedInstaller escalation */
        IpcForceKillResponse kresp{};
        if (ipc_win32_client_force_kill(kreq, kresp, 2500)) {
            res.success = (kresp.status == IpcStatus::Ok);
            res.method = res.success ? KillMethod::ServiceBroker : KillMethod::Failed;
            res.win32_error = kresp.win32_error;
            if (!kresp.detail.empty()) res.detail = kresp.detail;
            return res;
        }
    }

    return res;
}

#endif /* _WIN32 */

} // namespace openshell
