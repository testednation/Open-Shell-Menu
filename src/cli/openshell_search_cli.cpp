/*
 * Open-Shell Zero-Dependency Reimplementation
 * Cross-Platform NTFS $MFT Instant Search CLI (Everything/UltraSearch CLI)
 *
 * Works on Windows (live raw $MFT, FSCTL_ENUM_USN_DATA, OpenShellMftSvc pipe,
 * or offline .mft/.img files) and Linux (offline raw $MFT / NTFS image files
 * or directory walk).
 */
#include "openshell/mft_index.hpp"
#include "openshell/search_query.hpp"
#include "openshell/ipc_protocol.hpp"
#include "openshell/menu_model.hpp"
#include "openshell/process_killer.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

void print_usage(const char* argv0) {
    std::printf(
        "UltraShell — Zero-Dependency NTFS $MFT Search & Process Force-Close CLI\n"
        "Usage: %s [options] <query>\n\n"
        "Sources:\n"
        "  --mft-file <path>       Parse a raw dumped $MFT binary file directly\n"
        "  --volume-image <path>   Parse a raw NTFS partition/volume image (VBR + fragmented $MFT)\n"
        "  --dir <path>            Index a local directory tree (unprivileged fallback)\n"
        "  --load-db <path.osdb>   Load a saved binary MFT index snapshot\n"
        "  --save-db <path.osdb>   Save the indexed MFT snapshot to disk\n"
#ifdef _WIN32
        "  --drive <C>             Scan live NTFS drive directly via raw \\\\.\\C: $MFT\n"
        "  --all-ntfs              Scan all fixed NTFS volumes directly\n"
        "  --usn                   Prefer FSCTL_ENUM_USN_DATA over raw $MFT read\n"
        "  --service               Query running UltraShellMftSvc over Named Pipe\n"
        "  --kill-pid <pid>        Force-terminate PID (Standard -> SeDebug -> TrustedInstaller / Service)\n"
        "  --no-ti                 Disable TrustedInstaller escalation for --kill-pid\n"
#endif
        "\nOptions:\n"
        "  --limit <N>             Maximum results to display (default: 40)\n"
        "  --match-path            Match query terms against full path\n"
        "  --include-hidden        Include Hidden+System entries\n"
        "  --stats                 Print index statistics\n"
        "  -h, --help              Show this help\n\n"
        "Query syntax (Everything / UltraSearch compatible):\n"
        "  term1 term2             AND (case-insensitive)\n"
        "  term1 | term2           OR\n"
        "  !term                   NOT / exclude\n"
        "  \"exact phrase\"          Quoted phrase\n"
        "  *.pdf, report_?.docx    Wildcards (* and ?)\n"
        "  ext:exe;dll;lnk         Extension filter\n"
        "  size:>10mb              Size filter (>, <, >=, <=, =, lo..hi; b/kb/mb/gb)\n"
        "  file: / folder: / prog: Entry type filter\n"
        "  path:\\Windows\\System32  Path filter\n",
        argv0);
}

std::string format_size(uint64_t sz, bool is_dir) {
    if (is_dir) return "<DIR>";
    char buf[32];
    if (sz >= (1024ULL * 1024ULL * 1024ULL)) {
        std::snprintf(buf, sizeof(buf), "%.2f GB", static_cast<double>(sz) / (1024.0 * 1024.0 * 1024.0));
    } else if (sz >= (1024ULL * 1024ULL)) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(sz) / (1024.0 * 1024.0));
    } else if (sz >= 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(sz) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(sz));
    }
    return buf;
}

const char* category_tag(openshell::SearchCategory c) {
    switch (c) {
        case openshell::SearchCategory::Program:      return "PROG";
        case openshell::SearchCategory::ControlPanel: return "CTRL";
        case openshell::SearchCategory::Folder:       return "DIR ";
        case openshell::SearchCategory::File:         return "FILE";
        default:                                      return "ITEM";
    }
}

} // namespace

int main(int argc, char** argv) {
    std::string mft_file;
    std::string volume_image;
    std::string dir_walk;
    std::string load_db;
    std::string save_db;
    char drive_letter = 0;
    bool all_ntfs = false;
    bool prefer_usn = false;
    bool use_service = false;
    bool show_stats = false;
    uint32_t kill_pid = 0;
    bool allow_ti = true;
    openshell::SearchOptions opts;
    opts.max_results = 40;

    std::string query;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "-h" || a == "--help") {
            print_usage(argv[0]);
            return 0;
        } else if (a == "--mft-file" && i + 1 < argc) {
            mft_file = argv[++i];
        } else if (a == "--volume-image" && i + 1 < argc) {
            volume_image = argv[++i];
        } else if (a == "--dir" && i + 1 < argc) {
            dir_walk = argv[++i];
        } else if (a == "--load-db" && i + 1 < argc) {
            load_db = argv[++i];
        } else if (a == "--save-db" && i + 1 < argc) {
            save_db = argv[++i];
        } else if (a == "--drive" && i + 1 < argc) {
            drive_letter = argv[++i][0];
        } else if (a == "--all-ntfs") {
            all_ntfs = true;
        } else if (a == "--usn") {
            prefer_usn = true;
        } else if (a == "--service") {
            use_service = true;
        } else if (a == "--kill-pid" && i + 1 < argc) {
            kill_pid = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
        } else if (a == "--no-ti") {
            allow_ti = false;
        } else if (a == "--limit" && i + 1 < argc) {
            opts.max_results = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
        } else if (a == "--match-path") {
            opts.match_path_always = true;
        } else if (a == "--include-hidden") {
            opts.include_hidden_system = true;
        } else if (a == "--stats") {
            show_stats = true;
        } else {
            if (!query.empty()) query.push_back(' ');
            query.append(a);
        }
    }

    if (kill_pid != 0) {
#ifdef _WIN32
        auto kres = openshell::force_kill_pid_local(kill_pid, allow_ti);
        if (!kres.success && kres.method != openshell::KillMethod::BlockedProtected && allow_ti) {
            openshell::IpcForceKillRequest kreq{ kill_pid, 1U };
            openshell::IpcForceKillResponse kresp{};
            if (openshell::ipc_win32_client_force_kill(kreq, kresp, 2500)) {
                kres.success = (kresp.status == openshell::IpcStatus::Ok);
                kres.method = kres.success ? openshell::KillMethod::ServiceBroker : openshell::KillMethod::Failed;
                kres.win32_error = kresp.win32_error;
                if (!kresp.detail.empty()) kres.detail = kresp.detail;
            }
        }
        std::printf("[%s] PID %u (%s) via %s: %s\n",
            kres.success ? "OK" : "FAIL", kres.pid,
            kres.process_name.empty() ? "?" : kres.process_name.c_str(),
            openshell::kill_method_name(kres.method),
            kres.detail.c_str());
        return kres.success ? 0 : 1;
#else
        (void)allow_ti;
        std::fprintf(stderr, "--kill-pid is only supported on Windows.\n");
        return 1;
#endif
    }

#ifdef _WIN32
    if (use_service) {
        if (show_stats && query.empty()) {
            openshell::IpcStatsResponse sr;
            if (!openshell::ipc_win32_client_stats(sr)) {
                std::fprintf(stderr, "Error: OpenShellMftSvc is not reachable on %s\n", openshell::OS_IPC_PIPE_NAME);
                return 1;
            }
            std::printf("Service Index: %llu files, %llu dirs across %llu volumes (arena %.2f MB)\n",
                static_cast<unsigned long long>(sr.stats.alive_files),
                static_cast<unsigned long long>(sr.stats.alive_dirs),
                static_cast<unsigned long long>(sr.stats.volume_count),
                static_cast<double>(sr.stats.arena_bytes) / (1024.0 * 1024.0));
            for (const auto& v : sr.volumes) {
                std::printf("  %s [%s]: %llu files, %llu dirs (scan %.2f ms)\n",
                    v.root_prefix.c_str(), v.source_mode.c_str(),
                    static_cast<unsigned long long>(v.total_files),
                    static_cast<unsigned long long>(v.total_dirs),
                    static_cast<double>(v.scan_time_us) / 1000.0);
            }
            return 0;
        }

        openshell::IpcSearchRequest req;
        req.query = query;
        req.max_results = opts.max_results;
        req.flags = (opts.match_path_always ? 1U : 0U) |
                    (opts.include_hidden_system ? 2U : 0U) |
                    (opts.boost_programs ? 4U : 0U);
        openshell::IpcSearchResponse resp;
        if (!openshell::ipc_win32_client_search(req, resp)) {
            std::fprintf(stderr, "Error: failed to query OpenShellMftSvc on %s\n", openshell::OS_IPC_PIPE_NAME);
            return 1;
        }
        for (const auto& h : resp.hits) {
            std::printf("[%s] %10s  %s\n", category_tag(h.category),
                        format_size(h.file_size, h.is_directory).c_str(),
                        h.full_path.c_str());
        }
        std::printf("\n%zu shown / %llu total matches in %.2f ms (service index: %llu files, %llu dirs)\n",
            resp.hits.size(),
            static_cast<unsigned long long>(resp.total_matches),
            static_cast<double>(resp.elapsed_us) / 1000.0,
            static_cast<unsigned long long>(resp.indexed_files),
            static_cast<unsigned long long>(resp.indexed_dirs));
        return 0;
    }
#endif

    openshell::MftIndex index;
    bool loaded = false;

    if (!load_db.empty()) {
        if (!index.load_snapshot(load_db)) {
            std::fprintf(stderr, "Error: failed to load snapshot %s\n", load_db.c_str());
            return 1;
        }
        loaded = true;
    } else if (!mft_file.empty()) {
        os_mft_status_t st = index.load_from_mft_file(drive_letter ? drive_letter : 'C', mft_file);
        if (st != OS_MFT_OK) {
            std::fprintf(stderr, "Error scanning $MFT file %s: %s\n", mft_file.c_str(), os_mft_status_str(st));
            return 1;
        }
        loaded = true;
    } else if (!volume_image.empty()) {
        os_mft_status_t st = index.load_from_raw_volume_file(drive_letter ? drive_letter : 'C', volume_image);
        if (st != OS_MFT_OK) {
            std::fprintf(stderr, "Error scanning volume image %s: %s\n", volume_image.c_str(), os_mft_status_str(st));
            return 1;
        }
        loaded = true;
    } else if (!dir_walk.empty()) {
        if (!index.load_from_directory_walk(drive_letter ? drive_letter : 'C', dir_walk)) {
            std::fprintf(stderr, "Error walking directory %s\n", dir_walk.c_str());
            return 1;
        }
        loaded = true;
    }
#ifdef _WIN32
    else if (drive_letter != 0) {
        os_mft_status_t st = index.index_win32_drive(drive_letter, !prefer_usn);
        if (st != OS_MFT_OK) {
            std::fprintf(stderr, "Error indexing %c: %s\n", drive_letter, os_mft_status_str(st));
            return 1;
        }
        loaded = true;
    } else if (all_ntfs || !query.empty() || show_stats) {
        size_t n = index.index_all_win32_ntfs_drives(!prefer_usn);
        if (n == 0) {
            std::fprintf(stderr, "Error: could not read local NTFS $MFT (run elevated or start OpenShellMftSvc).\n");
            return 1;
        }
        loaded = true;
    }
#endif

    if (!loaded) {
#ifndef _WIN32
        (void)all_ntfs; (void)prefer_usn; (void)use_service;
#endif
        print_usage(argv[0]);
        return 1;
    }
#ifndef _WIN32
    (void)all_ntfs; (void)prefer_usn; (void)use_service;
#endif

    if (!save_db.empty()) {
        if (!index.save_snapshot(save_db)) {
            std::fprintf(stderr, "Warning: failed to save snapshot to %s\n", save_db.c_str());
        }
    }

    auto st = index.stats();
    if (show_stats || query.empty()) {
        std::printf("Indexed %llu files, %llu dirs across %llu volume(s) in %.2f ms (arena %.2f MB)\n",
            static_cast<unsigned long long>(st.alive_files),
            static_cast<unsigned long long>(st.alive_dirs),
            static_cast<unsigned long long>(st.volume_count),
            static_cast<double>(st.last_scan_us) / 1000.0,
            static_cast<double>(st.arena_bytes) / (1024.0 * 1024.0));
        if (query.empty()) return 0;
    }

    auto result = openshell::execute_mft_search(index, query, opts);
    for (const auto& h : result.hits) {
        std::printf("[%s] %10s  %s\n", category_tag(h.category),
                    format_size(h.file_size, h.is_directory).c_str(),
                    h.full_path.c_str());
    }
    std::printf("\n%zu shown / %llu total matches in %.2f ms\n",
        result.hits.size(),
        static_cast<unsigned long long>(result.total_matches),
        static_cast<double>(result.elapsed_us) / 1000.0);
    return 0;
}
