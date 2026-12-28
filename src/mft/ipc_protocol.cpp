/*
 * Open-Shell Zero-Dependency Reimplementation
 * Binary IPC Protocol Encoding / Decoding + Win32 Named Pipe Client
 */
#include "openshell/ipc_protocol.hpp"

#include <cstring>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

namespace openshell {

namespace {

constexpr size_t FRAME_HEADER_SIZE = 12; /* magic(4) + ver(2) + cmd(2) + payload_len(4) */
constexpr uint32_t MAX_FRAME_PAYLOAD = 32U * 1024U * 1024U;

void put_u16(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>(v & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xFFU));
}

void put_u32(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>(v & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 16) & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 24) & 0xFFU));
}

void put_u64(std::vector<uint8_t>& b, uint64_t v) {
    put_u32(b, static_cast<uint32_t>(v & 0xFFFFFFFFULL));
    put_u32(b, static_cast<uint32_t>(v >> 32));
}

void put_str(std::vector<uint8_t>& b, const std::string& s) {
    put_u32(b, static_cast<uint32_t>(s.size()));
    b.insert(b.end(), s.begin(), s.end());
}

struct Reader {
    const uint8_t* p;
    size_t len;
    size_t pos = 0;

    bool get_u8(uint8_t& v) {
        if (pos + 1 > len) return false;
        v = p[pos++];
        return true;
    }
    bool get_u16(uint16_t& v) {
        if (pos + 2 > len) return false;
        v = static_cast<uint16_t>(p[pos] | (static_cast<uint16_t>(p[pos + 1]) << 8));
        pos += 2;
        return true;
    }
    bool get_u32(uint32_t& v) {
        if (pos + 4 > len) return false;
        v = static_cast<uint32_t>(p[pos]) |
            (static_cast<uint32_t>(p[pos + 1]) << 8) |
            (static_cast<uint32_t>(p[pos + 2]) << 16) |
            (static_cast<uint32_t>(p[pos + 3]) << 24);
        pos += 4;
        return true;
    }
    bool get_u64(uint64_t& v) {
        uint32_t lo = 0, hi = 0;
        if (!get_u32(lo) || !get_u32(hi)) return false;
        v = static_cast<uint64_t>(lo) | (static_cast<uint64_t>(hi) << 32);
        return true;
    }
    bool get_str(std::string& s) {
        uint32_t n = 0;
        if (!get_u32(n) || n > (1024U * 1024U) || pos + n > len) return false;
        s.assign(reinterpret_cast<const char*>(p + pos), n);
        pos += n;
        return true;
    }
};

std::vector<uint8_t> wrap_frame(IpcCommand cmd, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> frame;
    frame.reserve(FRAME_HEADER_SIZE + payload.size());
    put_u32(frame, OS_IPC_MAGIC);
    put_u16(frame, OS_IPC_VERSION);
    put_u16(frame, static_cast<uint16_t>(cmd));
    put_u32(frame, static_cast<uint32_t>(payload.size()));
    frame.insert(frame.end(), payload.begin(), payload.end());
    return frame;
}

} // namespace

bool ipc_peek_header(const uint8_t* data, size_t len, IpcCommand& out_cmd, uint32_t& out_payload_len) {
    if (!data || len < FRAME_HEADER_SIZE) return false;
    Reader r{data, len, 0};
    uint32_t magic = 0;
    uint16_t ver = 0, cmd = 0;
    uint32_t plen = 0;
    if (!r.get_u32(magic) || !r.get_u16(ver) || !r.get_u16(cmd) || !r.get_u32(plen)) return false;
    if (magic != OS_IPC_MAGIC || ver != OS_IPC_VERSION || plen > MAX_FRAME_PAYLOAD) return false;
    out_cmd = static_cast<IpcCommand>(cmd);
    out_payload_len = plen;
    return true;
}

std::vector<uint8_t> ipc_encode_simple_request(IpcCommand cmd) {
    return wrap_frame(cmd, {});
}

std::vector<uint8_t> ipc_encode_search_request(const IpcSearchRequest& req) {
    std::vector<uint8_t> payload;
    payload.reserve(16 + req.query.size());
    put_u32(payload, req.max_results);
    put_u32(payload, req.flags);
    put_str(payload, req.query);
    return wrap_frame(IpcCommand::Search, payload);
}

bool ipc_decode_search_request(const uint8_t* data, size_t len, IpcSearchRequest& out) {
    IpcCommand cmd;
    uint32_t plen = 0;
    if (!ipc_peek_header(data, len, cmd, plen)) return false;
    if (cmd != IpcCommand::Search || len < FRAME_HEADER_SIZE + plen) return false;
    Reader r{data + FRAME_HEADER_SIZE, plen, 0};
    return r.get_u32(out.max_results) && r.get_u32(out.flags) && r.get_str(out.query);
}

std::vector<uint8_t> ipc_encode_search_response(const IpcSearchResponse& resp) {
    std::vector<uint8_t> payload;
    payload.reserve(64 + resp.hits.size() * 96);
    put_u16(payload, static_cast<uint16_t>(resp.status));
    put_u64(payload, resp.elapsed_us);
    put_u64(payload, resp.total_matches);
    put_u64(payload, resp.indexed_files);
    put_u64(payload, resp.indexed_dirs);
    put_u32(payload, static_cast<uint32_t>(resp.hits.size()));
    for (const auto& h : resp.hits) {
        payload.push_back(static_cast<uint8_t>(h.category));
        payload.push_back(h.is_directory ? 1 : 0);
        put_u32(payload, static_cast<uint32_t>(h.score));
        put_u64(payload, h.file_size);
        put_u64(payload, h.modified_time);
        put_u32(payload, h.attributes);
        put_str(payload, h.name);
        put_str(payload, h.full_path);
    }
    return wrap_frame(IpcCommand::Search, payload);
}

bool ipc_decode_search_response(const uint8_t* data, size_t len, IpcSearchResponse& out) {
    IpcCommand cmd;
    uint32_t plen = 0;
    if (!ipc_peek_header(data, len, cmd, plen)) return false;
    if (cmd != IpcCommand::Search || len < FRAME_HEADER_SIZE + plen) return false;

    Reader r{data + FRAME_HEADER_SIZE, plen, 0};
    uint16_t st = 0;
    uint32_t count = 0;
    if (!r.get_u16(st) ||
        !r.get_u64(out.elapsed_us) ||
        !r.get_u64(out.total_matches) ||
        !r.get_u64(out.indexed_files) ||
        !r.get_u64(out.indexed_dirs) ||
        !r.get_u32(count) ||
        count > 100000U) {
        return false;
    }
    out.status = static_cast<IpcStatus>(st);
    out.hits.clear();
    out.hits.reserve(count);

    for (uint32_t i = 0; i < count; ++i) {
        SearchHit h;
        uint8_t cat = 0, is_dir = 0;
        uint32_t score_u = 0;
        if (!r.get_u8(cat) || !r.get_u8(is_dir) || !r.get_u32(score_u) ||
            !r.get_u64(h.file_size) || !r.get_u64(h.modified_time) || !r.get_u32(h.attributes) ||
            !r.get_str(h.name) || !r.get_str(h.full_path)) {
            return false;
        }
        h.category = static_cast<SearchCategory>(cat);
        h.is_directory = (is_dir != 0);
        h.score = static_cast<int32_t>(score_u);
        out.hits.push_back(std::move(h));
    }
    return true;
}

std::vector<uint8_t> ipc_encode_stats_response(const IpcStatsResponse& resp) {
    std::vector<uint8_t> payload;
    payload.reserve(128 + resp.volumes.size() * 64);
    put_u16(payload, static_cast<uint16_t>(resp.status));
    put_u64(payload, resp.stats.volume_count);
    put_u64(payload, resp.stats.total_records);
    put_u64(payload, resp.stats.alive_files);
    put_u64(payload, resp.stats.alive_dirs);
    put_u64(payload, resp.stats.arena_bytes);
    put_u64(payload, resp.stats.last_scan_us);
    put_u32(payload, static_cast<uint32_t>(resp.volumes.size()));
    for (const auto& v : resp.volumes) {
        payload.push_back(static_cast<uint8_t>(v.drive_letter));
        put_str(payload, v.root_prefix);
        put_str(payload, v.source_mode);
        put_u64(payload, v.total_files);
        put_u64(payload, v.total_dirs);
        put_u64(payload, v.scan_time_us);
    }
    return wrap_frame(IpcCommand::Stats, payload);
}

bool ipc_decode_stats_response(const uint8_t* data, size_t len, IpcStatsResponse& out) {
    IpcCommand cmd;
    uint32_t plen = 0;
    if (!ipc_peek_header(data, len, cmd, plen)) return false;
    if (cmd != IpcCommand::Stats || len < FRAME_HEADER_SIZE + plen) return false;

    Reader r{data + FRAME_HEADER_SIZE, plen, 0};
    uint16_t st = 0;
    uint32_t vcount = 0;
    if (!r.get_u16(st) ||
        !r.get_u64(out.stats.volume_count) ||
        !r.get_u64(out.stats.total_records) ||
        !r.get_u64(out.stats.alive_files) ||
        !r.get_u64(out.stats.alive_dirs) ||
        !r.get_u64(out.stats.arena_bytes) ||
        !r.get_u64(out.stats.last_scan_us) ||
        !r.get_u32(vcount) || vcount > 64U) {
        return false;
    }
    out.status = static_cast<IpcStatus>(st);
    out.volumes.clear();
    out.volumes.reserve(vcount);
    for (uint32_t i = 0; i < vcount; ++i) {
        VolumeInfo v;
        uint8_t dl = 0;
        if (!r.get_u8(dl) || !r.get_str(v.root_prefix) || !r.get_str(v.source_mode) ||
            !r.get_u64(v.total_files) || !r.get_u64(v.total_dirs) || !r.get_u64(v.scan_time_us)) {
            return false;
        }
        v.drive_letter = static_cast<char>(dl);
        out.volumes.push_back(std::move(v));
    }
    return true;
}

std::vector<uint8_t> ipc_encode_force_kill_request(const IpcForceKillRequest& req) {
    std::vector<uint8_t> payload;
    payload.reserve(8);
    put_u32(payload, req.pid);
    put_u32(payload, req.flags);
    return wrap_frame(IpcCommand::ForceKillPid, payload);
}

bool ipc_decode_force_kill_request(const uint8_t* data, size_t len, IpcForceKillRequest& out) {
    IpcCommand cmd;
    uint32_t plen = 0;
    if (!ipc_peek_header(data, len, cmd, plen)) return false;
    if (cmd != IpcCommand::ForceKillPid || len < FRAME_HEADER_SIZE + plen) return false;
    Reader r{data + FRAME_HEADER_SIZE, plen, 0};
    return r.get_u32(out.pid) && r.get_u32(out.flags);
}

std::vector<uint8_t> ipc_encode_force_kill_response(const IpcForceKillResponse& resp) {
    std::vector<uint8_t> payload;
    payload.reserve(16 + resp.detail.size());
    put_u16(payload, static_cast<uint16_t>(resp.status));
    put_u32(payload, resp.win32_error);
    payload.push_back(resp.method_code);
    put_str(payload, resp.detail);
    return wrap_frame(IpcCommand::ForceKillPid, payload);
}

bool ipc_decode_force_kill_response(const uint8_t* data, size_t len, IpcForceKillResponse& out) {
    IpcCommand cmd;
    uint32_t plen = 0;
    if (!ipc_peek_header(data, len, cmd, plen)) return false;
    if (cmd != IpcCommand::ForceKillPid || len < FRAME_HEADER_SIZE + plen) return false;
    Reader r{data + FRAME_HEADER_SIZE, plen, 0};
    uint16_t st = 0;
    if (!r.get_u16(st) || !r.get_u32(out.win32_error) || !r.get_u8(out.method_code) || !r.get_str(out.detail)) {
        return false;
    }
    out.status = static_cast<IpcStatus>(st);
    return true;
}

std::vector<uint8_t> ipc_encode_emergency_power_request(const IpcEmergencyPowerRequest& req) {
    std::vector<uint8_t> payload;
    payload.reserve(6);
    put_u32(payload, req.magic);
    payload.push_back(req.action);
    payload.push_back(req.flags);
    return wrap_frame(IpcCommand::EmergencyPower, payload);
}

bool ipc_decode_emergency_power_request(const uint8_t* data, size_t len, IpcEmergencyPowerRequest& out) {
    IpcCommand cmd;
    uint32_t plen = 0;
    if (!ipc_peek_header(data, len, cmd, plen)) return false;
    if (cmd != IpcCommand::EmergencyPower || len < FRAME_HEADER_SIZE + plen) return false;
    Reader r{data + FRAME_HEADER_SIZE, plen, 0};
    return r.get_u32(out.magic) && r.get_u8(out.action) && r.get_u8(out.flags);
}

std::vector<uint8_t> ipc_encode_emergency_power_response(const IpcEmergencyPowerResponse& resp) {
    std::vector<uint8_t> payload;
    payload.reserve(16 + resp.detail.size());
    put_u16(payload, static_cast<uint16_t>(resp.status));
    put_u32(payload, resp.error_code);
    put_str(payload, resp.detail);
    return wrap_frame(IpcCommand::EmergencyPower, payload);
}

bool ipc_decode_emergency_power_response(const uint8_t* data, size_t len, IpcEmergencyPowerResponse& out) {
    IpcCommand cmd;
    uint32_t plen = 0;
    if (!ipc_peek_header(data, len, cmd, plen)) return false;
    if (cmd != IpcCommand::EmergencyPower || len < FRAME_HEADER_SIZE + plen) return false;
    Reader r{data + FRAME_HEADER_SIZE, plen, 0};
    uint16_t st = 0;
    if (!r.get_u16(st) || !r.get_u32(out.error_code) || !r.get_str(out.detail)) {
        return false;
    }
    out.status = static_cast<IpcStatus>(st);
    return true;
}

#ifdef _WIN32

namespace {

bool win32_pipe_roundtrip(const std::vector<uint8_t>& req, std::vector<uint8_t>& resp, uint32_t timeout_ms) {
    if (!WaitNamedPipeA(OS_IPC_PIPE_NAME, timeout_ms)) {
        return false;
    }
    HANDLE hPipe = CreateFileA(
        OS_IPC_PIPE_NAME,
        GENERIC_READ | GENERIC_WRITE,
        0,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr);
    if (hPipe == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD written = 0;
    const uint8_t* wptr = req.data();
    size_t wleft = req.size();
    while (wleft > 0) {
        if (!WriteFile(hPipe, wptr, static_cast<DWORD>(wleft), &written, nullptr) || written == 0) {
            CloseHandle(hPipe);
            return false;
        }
        wptr += written;
        wleft -= written;
    }

    uint8_t hdr[FRAME_HEADER_SIZE];
    size_t hgot = 0;
    while (hgot < FRAME_HEADER_SIZE) {
        DWORD br = 0;
        if (!ReadFile(hPipe, hdr + hgot, static_cast<DWORD>(FRAME_HEADER_SIZE - hgot), &br, nullptr) || br == 0) {
            CloseHandle(hPipe);
            return false;
        }
        hgot += br;
    }

    IpcCommand cmd;
    uint32_t plen = 0;
    if (!ipc_peek_header(hdr, FRAME_HEADER_SIZE, cmd, plen)) {
        CloseHandle(hPipe);
        return false;
    }

    resp.resize(FRAME_HEADER_SIZE + plen);
    std::memcpy(resp.data(), hdr, FRAME_HEADER_SIZE);
    size_t pgot = 0;
    while (pgot < plen) {
        DWORD br = 0;
        if (!ReadFile(hPipe, resp.data() + FRAME_HEADER_SIZE + pgot, static_cast<DWORD>(plen - pgot), &br, nullptr) || br == 0) {
            CloseHandle(hPipe);
            return false;
        }
        pgot += br;
    }

    CloseHandle(hPipe);
    return true;
}

} // namespace

bool ipc_win32_client_search(const IpcSearchRequest& req, IpcSearchResponse& resp, uint32_t timeout_ms) {
    std::vector<uint8_t> raw_resp;
    if (!win32_pipe_roundtrip(ipc_encode_search_request(req), raw_resp, timeout_ms)) {
        return false;
    }
    return ipc_decode_search_response(raw_resp.data(), raw_resp.size(), resp);
}

bool ipc_win32_client_stats(IpcStatsResponse& resp, uint32_t timeout_ms) {
    std::vector<uint8_t> raw_resp;
    if (!win32_pipe_roundtrip(ipc_encode_simple_request(IpcCommand::Stats), raw_resp, timeout_ms)) {
        return false;
    }
    return ipc_decode_stats_response(raw_resp.data(), raw_resp.size(), resp);
}

bool ipc_win32_client_rescan(uint32_t timeout_ms) {
    std::vector<uint8_t> raw_resp;
    return win32_pipe_roundtrip(ipc_encode_simple_request(IpcCommand::Rescan), raw_resp, timeout_ms);
}

bool ipc_win32_client_ping(uint32_t timeout_ms) {
    std::vector<uint8_t> raw_resp;
    return win32_pipe_roundtrip(ipc_encode_simple_request(IpcCommand::Ping), raw_resp, timeout_ms);
}

bool ipc_win32_client_force_kill(const IpcForceKillRequest& req, IpcForceKillResponse& resp, uint32_t timeout_ms) {
    std::vector<uint8_t> raw_resp;
    if (!win32_pipe_roundtrip(ipc_encode_force_kill_request(req), raw_resp, timeout_ms)) {
        return false;
    }
    return ipc_decode_force_kill_response(raw_resp.data(), raw_resp.size(), resp);
}

bool ipc_win32_client_emergency_power(const IpcEmergencyPowerRequest& req, IpcEmergencyPowerResponse& resp, uint32_t timeout_ms) {
    std::vector<uint8_t> raw_resp;
    if (!win32_pipe_roundtrip(ipc_encode_emergency_power_request(req), raw_resp, timeout_ms)) {
        return false;
    }
    return ipc_decode_emergency_power_response(raw_resp.data(), raw_resp.size(), resp);
}

#endif /* _WIN32 */

} // namespace openshell
