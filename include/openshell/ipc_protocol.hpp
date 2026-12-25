/*
 * Open-Shell Zero-Dependency Reimplementation
 * Binary IPC Protocol between OpenShellMenu and OpenShellMftSvc
 *
 * Transport: Windows Named Pipe ("\\\\.\\pipe\\OpenShellMftSearch")
 * Wire format: compact little-endian length-prefixed binary frames (zero JSON/protobuf deps).
 */
#pragma once

#include "openshell/search_query.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace openshell {

constexpr uint32_t OS_IPC_MAGIC   = 0x43504955U; /* "UIPC" */
constexpr uint16_t OS_IPC_VERSION = 1;
constexpr const char* OS_IPC_PIPE_NAME = "\\\\.\\pipe\\UltraShellMftSearch";

enum class IpcCommand : uint16_t {
    Ping           = 1,
    Stats          = 2,
    Search         = 3,
    Rescan         = 4,
    ForceKillPid   = 5,
    EmergencyPower = 6
};

enum class IpcStatus : uint16_t {
    Ok           = 0,
    InvalidFrame = 1,
    Busy         = 2,
    Error        = 3
};

struct IpcSearchRequest {
    std::string query;
    uint32_t    max_results = 64;
    uint32_t    flags = 0; /* bit 0: match_path_always, bit 1: include_hidden_system, bit 2: boost_programs */
};

struct IpcSearchResponse {
    IpcStatus              status = IpcStatus::Ok;
    uint64_t               elapsed_us = 0;
    uint64_t               total_matches = 0;
    uint64_t               indexed_files = 0;
    uint64_t               indexed_dirs = 0;
    std::vector<SearchHit> hits;
};

struct IpcStatsResponse {
    IpcStatus               status = IpcStatus::Ok;
    IndexStats              stats;
    std::vector<VolumeInfo> volumes;
};

struct IpcForceKillRequest {
    uint32_t pid = 0;
    uint32_t flags = 1; /* bit 0: allow TrustedInstaller token escalation */
};

struct IpcForceKillResponse {
    IpcStatus   status = IpcStatus::Ok;
    uint32_t    win32_error = 0;
    uint8_t     method_code = 0;
    std::string detail;
};

struct IpcEmergencyPowerRequest {
    uint32_t magic = 0;   /* Must match OS_EMERGENCY_POWER_MAGIC (0x50575221 "PWR!") */
    uint8_t  action = 0;  /* 1 = PowerOffAcpiS5, 2 = HardResetMobo, 3 = KernelHalt */
    uint8_t  flags = 0;   /* bit 0 = skip disk flush */
};

struct IpcEmergencyPowerResponse {
    IpcStatus   status = IpcStatus::Ok;
    uint32_t    error_code = 0;
    std::string detail;
};

/* Pure wire serialization / deserialization (cross-platform, unit-testable) */
std::vector<uint8_t> ipc_encode_search_request(const IpcSearchRequest& req);
bool ipc_decode_search_request(const uint8_t* data, size_t len, IpcSearchRequest& out);

std::vector<uint8_t> ipc_encode_search_response(const IpcSearchResponse& resp);
bool ipc_decode_search_response(const uint8_t* data, size_t len, IpcSearchResponse& out);

std::vector<uint8_t> ipc_encode_stats_response(const IpcStatsResponse& resp);
bool ipc_decode_stats_response(const uint8_t* data, size_t len, IpcStatsResponse& out);

std::vector<uint8_t> ipc_encode_force_kill_request(const IpcForceKillRequest& req);
bool ipc_decode_force_kill_request(const uint8_t* data, size_t len, IpcForceKillRequest& out);

std::vector<uint8_t> ipc_encode_force_kill_response(const IpcForceKillResponse& resp);
bool ipc_decode_force_kill_response(const uint8_t* data, size_t len, IpcForceKillResponse& out);

std::vector<uint8_t> ipc_encode_emergency_power_request(const IpcEmergencyPowerRequest& req);
bool ipc_decode_emergency_power_request(const uint8_t* data, size_t len, IpcEmergencyPowerRequest& out);

std::vector<uint8_t> ipc_encode_emergency_power_response(const IpcEmergencyPowerResponse& resp);
bool ipc_decode_emergency_power_response(const uint8_t* data, size_t len, IpcEmergencyPowerResponse& out);

std::vector<uint8_t> ipc_encode_simple_request(IpcCommand cmd);
bool ipc_peek_header(const uint8_t* data, size_t len, IpcCommand& out_cmd, uint32_t& out_payload_len);

#ifdef _WIN32
/* Client helpers: sends a single request frame to UltraShellMftSvc named pipe */
bool ipc_win32_client_search(const IpcSearchRequest& req, IpcSearchResponse& resp, uint32_t timeout_ms = 1500);
bool ipc_win32_client_stats(IpcStatsResponse& resp, uint32_t timeout_ms = 1000);
bool ipc_win32_client_rescan(uint32_t timeout_ms = 1000);
bool ipc_win32_client_ping(uint32_t timeout_ms = 500);
bool ipc_win32_client_force_kill(const IpcForceKillRequest& req, IpcForceKillResponse& resp, uint32_t timeout_ms = 2500);
bool ipc_win32_client_emergency_power(const IpcEmergencyPowerRequest& req, IpcEmergencyPowerResponse& resp, uint32_t timeout_ms = 3000);
#endif

} // namespace openshell
