/*
 * Open-Shell Zero-Dependency Reimplementation
 * OpenShellMftSvc.exe — Lightweight LocalSystem NTFS $MFT & USN Search Service
 *
 * Mirrors Voidtools Everything Service architecture:
 *  - Runs as LocalSystem service ("OpenShellMftSvc") or interactive --console daemon
 *  - Reads local NTFS $MFT directly on all fixed volumes (with USN enum fallback)
 *  - Polls NTFS USN Journals in real time for instant create/rename/delete updates
 *  - Serves sub-millisecond queries to unprivileged OpenShellMenu.exe over a
 *    secured Named Pipe (\\.\pipe\OpenShellMftSearch) with zero external deps.
 */
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <sddl.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "openshell/mft_index.hpp"
#include "openshell/search_query.hpp"
#include "openshell/ipc_protocol.hpp"
#include "openshell/process_killer.hpp"
#include "openshell/power_engine.hpp"

namespace {

constexpr const wchar_t* kServiceName    = L"UltraShellMftSvc";
constexpr const wchar_t* kServiceDisplay = L"UltraShell NTFS MFT Instant Search Service";

openshell::MftIndex g_index;
volatile LONG g_stop_flag = 0;
volatile LONG g_rescan_requested = 0;
bool g_prefer_raw_mft = true;
SERVICE_STATUS_HANDLE g_svc_status_handle = nullptr;
SERVICE_STATUS g_svc_status{};

void report_svc_status(DWORD state, DWORD win32_exit = NO_ERROR, DWORD wait_hint = 0) {
    if (!g_svc_status_handle) return;
    g_svc_status.dwCurrentState = state;
    g_svc_status.dwWin32ExitCode = win32_exit;
    g_svc_status.dwWaitHint = wait_hint;
    g_svc_status.dwControlsAccepted = (state == SERVICE_START_PENDING) ? 0 : (SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN);
    SetServiceStatus(g_svc_status_handle, &g_svc_status);
}

void do_full_scan() {
    os_mft_scan_options_t opts{};
    opts.include_system_metafiles = false;
    opts.include_dos_only_names = false;
    opts.chunk_bytes = 4U * 1024U * 1024U;
    g_index.clear();
    g_index.index_all_win32_ntfs_drives(g_prefer_raw_mft, &opts);
}

DWORD WINAPI indexer_thread_proc(LPVOID) {
    g_index.clear();
    os_mft_scan_options_t opts{};
    opts.chunk_bytes = 4U * 1024U * 1024U;
    g_index.index_all_win32_ntfs_drives(g_prefer_raw_mft, &opts);

    while (!InterlockedCompareExchange(&g_stop_flag, 0, 0)) {
        if (InterlockedExchange(&g_rescan_requested, 0) != 0) {
            do_full_scan();
        } else {
            size_t vcount = 0;
            {
                openshell::ScopedLock lk(g_index.mutex());
                vcount = g_index.volumes().size();
            }
            for (size_t i = 0; i < vcount; ++i) {
                if (InterlockedCompareExchange(&g_stop_flag, 0, 0)) break;
                g_index.poll_win32_usn_updates(static_cast<uint8_t>(i));
            }
        }
        for (int s = 0; s < 15 && !InterlockedCompareExchange(&g_stop_flag, 0, 0); ++s) {
            if (InterlockedCompareExchange(&g_rescan_requested, 0, 0)) break;
            Sleep(50);
        }
    }
    return 0;
}

bool read_exact(HANDLE h, uint8_t* dst, size_t n) {
    size_t got = 0;
    while (got < n) {
        DWORD br = 0;
        if (!ReadFile(h, dst + got, static_cast<DWORD>(n - got), &br, nullptr) || br == 0) {
            return false;
        }
        got += br;
    }
    return true;
}

bool write_exact(HANDLE h, const uint8_t* src, size_t n) {
    size_t sent = 0;
    while (sent < n) {
        DWORD bw = 0;
        if (!WriteFile(h, src + sent, static_cast<DWORD>(n - sent), &bw, nullptr) || bw == 0) {
            return false;
        }
        sent += bw;
    }
    return true;
}

bool is_pipe_caller_authorized_for_kill(HANDLE hPipe, uint32_t target_pid) {
    if (!ImpersonateNamedPipeClient(hPipe)) return false;

    bool authorized = false;
    /* 1. Administrators are authorized to force-close any non-protected process */
    SID_IDENTIFIER_AUTHORITY nt_auth = SECURITY_NT_AUTHORITY;
    PSID admin_sid = nullptr;
    if (AllocateAndInitializeSid(&nt_auth, 2, SECURITY_BUILTIN_DOMAIN_RID,
            DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &admin_sid)) {
        BOOL is_admin = FALSE;
        if (CheckTokenMembership(nullptr, admin_sid, &is_admin) && is_admin) {
            authorized = true;
        }
        FreeSid(admin_sid);
    }

    /* 2. Non-admin interactive users may force-close processes inside their own logon session */
    if (!authorized) {
        HANDLE hTok = nullptr;
        if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, FALSE, &hTok)) {
            DWORD caller_sess = 0, sz = sizeof(caller_sess);
            DWORD target_sess = 0;
            if (GetTokenInformation(hTok, TokenSessionId, &caller_sess, sizeof(caller_sess), &sz) &&
                ProcessIdToSessionId(static_cast<DWORD>(target_pid), &target_sess) &&
                caller_sess == target_sess) {
                authorized = true;
            }
            CloseHandle(hTok);
        }
    }

    RevertToSelf();
    return authorized;
}

void handle_pipe_client(HANDLE hPipe) {
    uint8_t hdr[12];
    if (!read_exact(hPipe, hdr, sizeof(hdr))) return;

    openshell::IpcCommand cmd;
    uint32_t plen = 0;
    if (!openshell::ipc_peek_header(hdr, sizeof(hdr), cmd, plen)) return;

    std::vector<uint8_t> frame(12 + plen);
    std::memcpy(frame.data(), hdr, 12);
    if (plen > 0 && !read_exact(hPipe, frame.data() + 12, plen)) return;

    std::vector<uint8_t> reply;
    if (cmd == openshell::IpcCommand::Ping) {
        reply = openshell::ipc_encode_simple_request(openshell::IpcCommand::Ping);
    } else if (cmd == openshell::IpcCommand::Rescan) {
        InterlockedExchange(&g_rescan_requested, 1);
        reply = openshell::ipc_encode_simple_request(openshell::IpcCommand::Rescan);
    } else if (cmd == openshell::IpcCommand::Stats) {
        openshell::IpcStatsResponse sr;
        sr.status = openshell::IpcStatus::Ok;
        sr.stats = g_index.stats();
        {
            openshell::ScopedLock lk(g_index.mutex());
            sr.volumes = g_index.volumes();
        }
        reply = openshell::ipc_encode_stats_response(sr);
    } else if (cmd == openshell::IpcCommand::Search) {
        openshell::IpcSearchRequest req;
        openshell::IpcSearchResponse resp;
        if (openshell::ipc_decode_search_request(frame.data(), frame.size(), req)) {
            openshell::SearchOptions sopts;
            sopts.max_results = req.max_results ? req.max_results : 60;
            sopts.match_path_always = (req.flags & 1U) != 0;
            sopts.include_hidden_system = (req.flags & 2U) != 0;
            sopts.boost_programs = (req.flags & 4U) != 0;

            auto out = openshell::execute_mft_search(g_index, req.query, sopts);
            auto st = g_index.stats();
            resp.status = openshell::IpcStatus::Ok;
            resp.elapsed_us = out.elapsed_us;
            resp.total_matches = out.total_matches;
            resp.indexed_files = st.alive_files;
            resp.indexed_dirs = st.alive_dirs;
            resp.hits = std::move(out.hits);
        } else {
            resp.status = openshell::IpcStatus::InvalidFrame;
        }
        reply = openshell::ipc_encode_search_response(resp);
    } else if (cmd == openshell::IpcCommand::ForceKillPid) {
        openshell::IpcForceKillRequest kreq;
        openshell::IpcForceKillResponse kresp;
        if (openshell::ipc_decode_force_kill_request(frame.data(), frame.size(), kreq)) {
            if (!is_pipe_caller_authorized_for_kill(hPipe, kreq.pid)) {
                kresp.status = openshell::IpcStatus::Error;
                kresp.win32_error = ERROR_ACCESS_DENIED;
                kresp.method_code = static_cast<uint8_t>(openshell::KillMethod::Failed);
                kresp.detail = "Caller not authorized to terminate target session process.";
            } else {
                bool allow_ti = (kreq.flags & 1U) != 0;
                auto kres = openshell::force_kill_pid_local(kreq.pid, allow_ti);
                kresp.status = kres.success ? openshell::IpcStatus::Ok : openshell::IpcStatus::Error;
                kresp.win32_error = kres.win32_error;
                kresp.method_code = static_cast<uint8_t>(kres.method);
                kresp.detail = kres.detail;
            }
        } else {
            kresp.status = openshell::IpcStatus::InvalidFrame;
            kresp.detail = "Invalid ForceKillPid frame";
        }
        reply = openshell::ipc_encode_force_kill_response(kresp);
    } else if (cmd == openshell::IpcCommand::EmergencyPower) {
        openshell::IpcEmergencyPowerRequest preq;
        openshell::IpcEmergencyPowerResponse presp;
        if (!openshell::ipc_decode_emergency_power_request(frame.data(), frame.size(), preq) ||
            preq.magic != openshell::OS_EMERGENCY_POWER_MAGIC) {
            presp.status = openshell::IpcStatus::InvalidFrame;
            presp.detail = "Invalid EmergencyPower frame or safety magic.";
            reply = openshell::ipc_encode_emergency_power_response(presp);
        } else {
            auto act = static_cast<openshell::EmergencyPowerAction>(preq.action);
            /* Send ACK before pulling motherboard power so caller isn't left hanging */
            presp.status = openshell::IpcStatus::Ok;
            presp.detail = "LocalSystem HAL/ACPI emergency power call executing.";
            reply = openshell::ipc_encode_emergency_power_response(presp);
            write_exact(hPipe, reply.data(), reply.size());
            FlushFileBuffers(hPipe);
            reply.clear();
            uint8_t eflags = static_cast<uint8_t>(preq.flags & ~openshell::OS_EMERG_FLAG_ALLOW_SVC_IPC);
            openshell::execute_emergency_motherboard_power_win32(act, eflags);
        }
    }

    if (!reply.empty()) {
        write_exact(hPipe, reply.data(), reply.size());
        FlushFileBuffers(hPipe);
    }
}

/* Build a SECURITY_ATTRIBUTES granting Authenticated Users read/write pipe access */
bool create_pipe_security(SECURITY_ATTRIBUTES& sa, PSECURITY_DESCRIPTOR& sd) {
    sd = nullptr;
    /* SDDL: System Full + Admins Full + Authenticated Users Generic Read/Write */
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;AU)",
            SDDL_REVISION_1, &sd, nullptr)) {
        return false;
    }
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = sd;
    sa.bInheritHandle = FALSE;
    return true;
}

void run_pipe_server_loop() {
    HANDLE hIndexer = CreateThread(nullptr, 0, indexer_thread_proc, nullptr, 0, nullptr);

    SECURITY_ATTRIBUTES sa{};
    PSECURITY_DESCRIPTOR sd = nullptr;
    bool has_sa = create_pipe_security(sa, sd);

    while (!InterlockedCompareExchange(&g_stop_flag, 0, 0)) {
        HANDLE hPipe = CreateNamedPipeA(
            openshell::OS_IPC_PIPE_NAME,
            PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
            PIPE_UNLIMITED_INSTANCES,
            262144,
            65536,
            1000,
            has_sa ? &sa : nullptr);
        if (hPipe == INVALID_HANDLE_VALUE) {
            Sleep(100);
            continue;
        }

        BOOL connected = ConnectNamedPipe(hPipe, nullptr)
            ? TRUE
            : (GetLastError() == ERROR_PIPE_CONNECTED);
        if (connected && !InterlockedCompareExchange(&g_stop_flag, 0, 0)) {
            handle_pipe_client(hPipe);
        }
        DisconnectNamedPipe(hPipe);
        CloseHandle(hPipe);
    }

    if (sd) LocalFree(sd);
    if (hIndexer) {
        WaitForSingleObject(hIndexer, 5000);
        CloseHandle(hIndexer);
    }
}

void wake_pipe_for_shutdown() {
    HANDLE h = CreateFileA(openshell::OS_IPC_PIPE_NAME, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}

DWORD WINAPI svc_ctrl_handler(DWORD ctrl, DWORD, LPVOID, LPVOID) {
    if (ctrl == SERVICE_CONTROL_STOP || ctrl == SERVICE_CONTROL_SHUTDOWN) {
        report_svc_status(SERVICE_STOP_PENDING, NO_ERROR, 3000);
        InterlockedExchange(&g_stop_flag, 1);
        wake_pipe_for_shutdown();
        return NO_ERROR;
    }
    return ERROR_CALL_NOT_IMPLEMENTED;
}

void WINAPI service_main(DWORD, LPWSTR*) {
    g_svc_status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_svc_status_handle = RegisterServiceCtrlHandlerExW(kServiceName, svc_ctrl_handler, nullptr);
    if (!g_svc_status_handle) return;

    report_svc_status(SERVICE_START_PENDING, NO_ERROR, 3000);
    report_svc_status(SERVICE_RUNNING);
    run_pipe_server_loop();
    report_svc_status(SERVICE_STOPPED);
}

int install_service() {
    wchar_t exe_path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    std::wstring cmd = std::wstring(L"\"") + exe_path + L"\"";

    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE);
    if (!scm) {
        std::fprintf(stderr, "Failed to open SCM (run as Administrator). Error %lu\n", GetLastError());
        return 1;
    }
    SC_HANDLE svc = CreateServiceW(
        scm, kServiceName, kServiceDisplay,
        SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START,
        SERVICE_ERROR_NORMAL, cmd.c_str(),
        nullptr, nullptr, nullptr, nullptr, nullptr);
    if (!svc) {
        DWORD err = GetLastError();
        if (err == ERROR_SERVICE_EXISTS) {
            svc = OpenServiceW(scm, kServiceName, SERVICE_ALL_ACCESS);
        } else {
            std::fprintf(stderr, "CreateServiceW failed: %lu\n", err);
            CloseServiceHandle(scm);
            return 1;
        }
    }
    if (svc) {
        StartServiceW(svc, 0, nullptr);
        CloseServiceHandle(svc);
        std::printf("OpenShellMftSvc installed and started.\n");
    }
    CloseServiceHandle(scm);
    return 0;
}

int uninstall_service() {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) {
        std::fprintf(stderr, "Failed to open SCM (run as Administrator). Error %lu\n", GetLastError());
        return 1;
    }
    SC_HANDLE svc = OpenServiceW(scm, kServiceName, SERVICE_STOP | DELETE | SERVICE_QUERY_STATUS);
    if (!svc) {
        std::fprintf(stderr, "Service not found or access denied (%lu)\n", GetLastError());
        CloseServiceHandle(scm);
        return 1;
    }
    SERVICE_STATUS st{};
    ControlService(svc, SERVICE_CONTROL_STOP, &st);
    Sleep(500);
    BOOL ok = DeleteService(svc);
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    if (!ok) {
        std::fprintf(stderr, "DeleteService failed: %lu\n", GetLastError());
        return 1;
    }
    std::printf("OpenShellMftSvc removed.\n");
    return 0;
}

BOOL WINAPI console_ctrl_handler(DWORD ctrl) {
    if (ctrl == CTRL_C_EVENT || ctrl == CTRL_BREAK_EVENT || ctrl == CTRL_CLOSE_EVENT) {
        InterlockedExchange(&g_stop_flag, 1);
        wake_pipe_for_shutdown();
        return TRUE;
    }
    return FALSE;
}

} // namespace

int main(int argc, char** argv) {
    bool console_mode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--install") == 0) return install_service();
        if (std::strcmp(argv[i], "--uninstall") == 0) return uninstall_service();
        if (std::strcmp(argv[i], "--console") == 0) console_mode = true;
        if (std::strcmp(argv[i], "--usn") == 0) g_prefer_raw_mft = false;
        if (std::strcmp(argv[i], "-h") == 0 || std::strcmp(argv[i], "--help") == 0) {
            std::printf("OpenShellMftSvc — Zero-Dependency NTFS $MFT Search Service\n"
                        "Flags:\n"
                        "  --install     Install and start as LocalSystem Windows Service\n"
                        "  --uninstall   Stop and uninstall the Windows Service\n"
                        "  --console     Run interactively in console mode\n"
                        "  --usn         Prefer FSCTL_ENUM_USN_DATA over raw $MFT reading\n");
            return 0;
        }
    }

    if (console_mode) {
        SetConsoleCtrlHandler(console_ctrl_handler, TRUE);
        std::printf("OpenShellMftSvc running in console mode on %s (Ctrl+C to stop)...\n",
                    openshell::OS_IPC_PIPE_NAME);
        run_pipe_server_loop();
        return 0;
    }

    SERVICE_TABLE_ENTRYW table[] = {
        { const_cast<LPWSTR>(kServiceName), service_main },
        { nullptr, nullptr }
    };
    if (!StartServiceCtrlDispatcherW(table)) {
        DWORD err = GetLastError();
        if (err == ERROR_FAILED_SERVICE_CONTROLLER_CONNECT) {
            std::printf("Run with --console to run interactively, or --install to register as a Windows Service.\n");
            return 0;
        }
        return 1;
    }
    return 0;
}

#endif /* _WIN32 */
