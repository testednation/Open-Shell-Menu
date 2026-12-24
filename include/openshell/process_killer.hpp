/*
 * UltraShell Zero-Dependency Reimplementation
 * Process Force-Close Engine with Optional TrustedInstaller Escalation
 *
 * Pure C++20 + stock Win32 APIs (WinXP SP3 -> Windows 11 24H2+, zero external deps).
 * Features:
 *  - Built-in critical OS / shell / self process & window class safety guardrails
 *  - Tier 1: Direct PROCESS_TERMINATE + SeDebugPrivilege
 *  - Tier 2: TrustedInstaller service start + token impersonation (NT SERVICE\TrustedInstaller)
 *  - Tier 3: Optional LocalSystem IPC broker fallback via UltraShellMftSvc named pipe
 */
#pragma once

#include <cstdint>
#include <string>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

namespace openshell {

enum class KillMethod : uint8_t {
    None              = 0,
    StandardTerminate = 1,
    DebugPrivilege    = 2,
    TrustedInstaller  = 3,
    ServiceBroker     = 4,
    BlockedProtected  = 5,
    Failed            = 6
};

struct ForceKillResult {
    bool        success = false;
    KillMethod  method = KillMethod::None;
    uint32_t    pid = 0;
    uint32_t    win32_error = 0;
    std::string process_name;
    std::string detail;
};

const char* kill_method_name(KillMethod m);

/* Safety guardrails (cross-platform, unit-testable) */
bool is_protected_process_name(const std::string& exe_name_or_path);
bool is_protected_window_class(const std::string& class_name);

#ifdef _WIN32
/* Enable a token privilege (e.g. SE_DEBUG_NAME / SE_IMPERSONATE_NAME) on current process */
bool enable_process_privilege(const wchar_t* priv_name);

/* Resolve process executable basename via XP-compatible CreateToolhelp32Snapshot */
std::string query_process_image_basename(uint32_t pid);

/* Start (if needed) and retrieve the PID of the Windows TrustedInstaller service */
bool start_and_get_trusted_installer_pid(uint32_t& out_pid);

/* Force-terminate a PID locally using Standard -> SeDebugPrivilege -> TrustedInstaller */
ForceKillResult force_kill_pid_local(uint32_t pid, bool allow_trusted_installer = true);

/* Force-close a window's owning process (with optional LocalSystem service broker fallback) */
ForceKillResult force_close_window_win32(HWND hwnd, bool allow_trusted_installer = true, bool use_service_broker = true);
#endif

} // namespace openshell
