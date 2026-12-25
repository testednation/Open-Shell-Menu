/*
 * UltraShell v6.0 — Omni UI & System Rescue Win32 Implementation
 *
 * Strictly zero external dependencies, zero <sstream>, WinXP SP3 (5.01) safe.
 * All optional/Vista+ DLLs (dwmapi, psapi, ntdll, winmm, iphlpapi, ws2_32,
 * winhttp, comdlg32, AddClipboardFormatListener) are resolved dynamically.
 */
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include "openshell/omni_win32.hpp"
#include "openshell/icon_cache_win32.hpp"
#include "openshell/process_killer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace openshell {

namespace {

/* Window class names (all registered in process_killer protected prefixes "UltraShell_") */
const wchar_t* kClsPalette   = L"UltraShell_OmniPalette";
const wchar_t* kClsStorage   = L"UltraShell_StorageRadar";
const wchar_t* kClsDupes     = L"UltraShell_DupeFinder";
const wchar_t* kClsClip      = L"UltraShell_Clipboard";
const wchar_t* kClsKill      = L"UltraShell_UltraKill";
const wchar_t* kClsSnip      = L"UltraShell_SnipOverlay";
const wchar_t* kClsPinSnip   = L"UltraShell_PinnedSnip";
const wchar_t* kClsRename    = L"UltraShell_BulkRename";
const wchar_t* kClsHosts     = L"UltraShell_HostsEditor";
const wchar_t* kClsLanDrop   = L"UltraShell_LanDrop";
const wchar_t* kClsQuickSet  = L"UltraShell_QuickSettings";
const wchar_t* kClsTaskView  = L"UltraShell_TaskView";

/* Global Hotkey IDs (distinct from PowerToys 9101..9105) */
constexpr int HK_OMNI_PALETTE = 9201; /* Alt+Space */
constexpr int HK_CLIPBOARD    = 9202; /* Ctrl+Shift+V */
constexpr int HK_ULTRAKILL    = 9203; /* Ctrl+Shift+K */
constexpr int HK_SNIP         = 9204; /* Ctrl+Shift+S */
constexpr int HK_TASKVIEW     = 9205; /* Ctrl+Shift+Tab */

constexpr int IDC_PAL_EDIT    = 3101;
constexpr int IDC_CLIP_EDIT   = 3201;
constexpr int IDC_REN_FIND    = 3301;
constexpr int IDC_REN_REPL    = 3302;
constexpr int IDC_REN_GO      = 3303;
constexpr int IDC_REN_LIST    = 3304;
constexpr int IDC_HOST_EDIT   = 3401;
constexpr int IDC_HOST_SAVE   = 3402;
constexpr int IDC_LAN_MSG     = 3501;
constexpr int IDC_LAN_SEND    = 3502;
constexpr int IDC_LAN_STATUS  = 3503;

/* Dynamic API typedefs (zero static Vista+ or Winsock/WinMM/PSAPI imports!) */
using PFN_AddClipListener = BOOL (WINAPI*)(HWND);
using PFN_RemClipListener = BOOL (WINAPI*)(HWND);
using PFN_DwmSetAttr      = HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
using PFN_NtSuspendProc   = LONG (WINAPI*)(HANDLE);
using PFN_WaveOutGetVol   = UINT (WINAPI*)(void*, DWORD*);
using PFN_WaveOutSetVol   = UINT (WINAPI*)(void*, DWORD);

struct DynProcMemCounters {
    DWORD  cb;
    DWORD  PageFaultCount;
    SIZE_T PeakWorkingSetSize;
    SIZE_T WorkingSetSize;
    SIZE_T QuotaPeakPagedPoolUsage;
    SIZE_T QuotaPagedPoolUsage;
    SIZE_T QuotaPeakNonPagedPoolUsage;
    SIZE_T QuotaNonPagedPoolUsage;
    SIZE_T PagefileUsage;
    SIZE_T PeakPagefileUsage;
};
using PFN_GetProcMemInfo = BOOL (WINAPI*)(HANDLE, DynProcMemCounters*, DWORD);

struct DynMibIfRow {
    WCHAR wszName[256];
    DWORD dwIndex;
    DWORD dwType;
    DWORD dwMtu;
    DWORD dwSpeed;
    DWORD dwPhysAddrLen;
    BYTE  bPhysAddr[8];
    DWORD dwAdminStatus;
    DWORD dwOperStatus;
    DWORD dwLastChange;
    DWORD dwInOctets;
    DWORD dwInUcastPkts;
    DWORD dwInNUcastPkts;
    DWORD dwInDiscards;
    DWORD dwInErrors;
    DWORD dwInUnknownProtos;
    DWORD dwOutOctets;
    DWORD dwOutUcastPkts;
    DWORD dwOutNUcastPkts;
    DWORD dwOutDiscards;
    DWORD dwOutErrors;
    DWORD dwOutQLen;
    DWORD dwDescrLen;
    BYTE  bDescr[256];
};
struct DynMibIfTable {
    DWORD       dwNumEntries;
    DynMibIfRow table[1];
};
using PFN_GetIfTable = DWORD (WINAPI*)(DynMibIfTable*, ULONG*, BOOL);

struct DynOfnW {
    DWORD lStructSize; HWND hwndOwner; HINSTANCE hInstance;
    LPCWSTR lpstrFilter; LPWSTR lpstrCustomFilter; DWORD nMaxCustFilter; DWORD nFilterIndex;
    LPWSTR lpstrFile; DWORD nMaxFile; LPWSTR lpstrFileTitle; DWORD nMaxFileTitle;
    LPCWSTR lpstrInitialDir; LPCWSTR lpstrTitle; DWORD Flags;
    WORD nFileOffset; WORD nFileExtension; LPCWSTR lpstrDefExt;
    LPARAM lCustData; void* lpfnHook; LPCWSTR lpTemplateName;
    void* pvReserved; DWORD dwReserved; DWORD FlagsEx;
};
using PFN_FileDlgW = BOOL (WINAPI*)(DynOfnW*);

/* Minimal WinHTTP dynamic loader for zero-dep Open-Meteo Weather */
using HINTERNET_DYN = void*;
using PFN_WinHttpOpen           = HINTERNET_DYN (WINAPI*)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD);
using PFN_WinHttpConnect        = HINTERNET_DYN (WINAPI*)(HINTERNET_DYN, LPCWSTR, WORD, DWORD);
using PFN_WinHttpOpenRequest    = HINTERNET_DYN (WINAPI*)(HINTERNET_DYN, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR*, DWORD);
using PFN_WinHttpSendRequest    = BOOL (WINAPI*)(HINTERNET_DYN, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR);
using PFN_WinHttpReceiveResp    = BOOL (WINAPI*)(HINTERNET_DYN, LPVOID);
using PFN_WinHttpQueryAvail     = BOOL (WINAPI*)(HINTERNET_DYN, DWORD*);
using PFN_WinHttpReadData       = BOOL (WINAPI*)(HINTERNET_DYN, LPVOID, DWORD, DWORD*);
using PFN_WinHttpCloseHandle    = BOOL (WINAPI*)(HINTERNET_DYN);

/* Dynamic WinSock2 for LAN Drop (zero static ws2_32.dll import) */
struct DynWsaData { uint8_t raw[408]; };
struct DynSockAddrIn { short sin_family; unsigned short sin_port; uint32_t sin_addr; char sin_zero[8]; };
using PFN_WSAStartup  = int (WINAPI*)(WORD, DynWsaData*);
using PFN_WSACleanup  = int (WINAPI*)();
using PFN_Socket      = UINT_PTR (WINAPI*)(int, int, int);
using PFN_SetSockOpt  = int (WINAPI*)(UINT_PTR, int, int, const char*, int);
using PFN_SendTo      = int (WINAPI*)(UINT_PTR, const char*, int, int, const void*, int);
using PFN_CloseSocket = int (WINAPI*)(UINT_PTR);

struct PaletteRow {
    std::string title;
    std::string subtitle;
    std::string action_id;
    std::string icon_path;
    uint32_t    swatch_rgb = 0;
    bool        has_swatch = false;
};

struct ProcEntry {
    DWORD       pid = 0;
    std::string name;
    uint64_t    ram_bytes = 0;
    bool        suspended = false;
};

struct SnipStroke {
    int kind = 0; /* 0 = Arrow, 1 = Highlight, 2 = Redact */
    int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
};

struct TaskViewCard {
    HWND        hwnd = nullptr;
    std::string title;
    RECT        rc{};
    RECT        rc_close{};
};

struct OmniState {
    HINSTANCE         hInst = nullptr;
    HWND              hwnd_host = nullptr;
    OmniHostCallbacks cb{};

    HFONT  font_title = nullptr;
    HFONT  font_main  = nullptr;
    HFONT  font_small = nullptr;
    HFONT  font_mono  = nullptr;
    HBRUSH br_bg      = nullptr;
    HBRUSH br_surface = nullptr;

    /* Palette */
    HWND                    hwnd_palette = nullptr;
    HWND                    hwnd_pal_edit = nullptr;
    WNDPROC                 orig_pal_edit = nullptr;
    std::string             pal_query;
    std::vector<PaletteRow> pal_rows;
    int                     pal_sel = 0;

    /* Storage Treemap */
    HWND           hwnd_storage = nullptr;
    std::string    storage_root;
    StorageSummary storage_sum;
    int            storage_hover = -1;

    /* Duplicate Finder */
    HWND                        hwnd_dupes = nullptr;
    std::vector<DuplicateGroup> dupe_groups;
    bool                        dupes_hashed = false;

    /* Clipboard History */
    HWND                       hwnd_clip = nullptr;
    HWND                       hwnd_clip_edit = nullptr;
    ClipboardHistory           clip_hist{50};
    std::string                clip_ini_path;
    std::string                last_clip_text;
    std::vector<ClipboardItem> clip_view;
    int                        clip_hover = -1;
    bool                       clip_listener_ok = false;

    /* UltraKill Process Radar */
    HWND                   hwnd_kill = nullptr;
    std::vector<ProcEntry> procs;
    int                    kill_sel = 0;
    int                    kill_scroll = 0;
    std::string            kill_status;

    /* Snip + Annotate + Pin */
    HWND                    hwnd_snip = nullptr;
    HBITMAP                 snip_screen_bmp = nullptr;
    int                     snip_w = 0, snip_h = 0;
    bool                    snip_dragging = false;
    bool                    snip_has_sel = false;
    RECT                    snip_rect{};
    int                     snip_tool = 0; /* 0=Select, 1=Arrow, 2=Highlight, 3=Redact */
    bool                    snip_drawing = false;
    SnipStroke              snip_cur{};
    std::vector<SnipStroke> snip_strokes;

    /* Bulk Rename / Hosts / LAN Drop */
    HWND                    hwnd_rename = nullptr;
    std::vector<std::string> rename_sample_paths;
    HWND                    hwnd_hosts = nullptr;
    HWND                    hwnd_landrop = nullptr;

    /* Quick Settings Flyout */
    HWND     hwnd_quickset = nullptr;
    int      qs_volume = 70;
    int      qs_night = 0;
    int      qs_power_plan = 0; /* 0=Balanced, 1=HighPerf, 2=Saver */
    double   net_rx_kbps = 0.0;
    double   net_tx_kbps = 0.0;
    uint64_t prev_in_bytes = 0;
    uint64_t prev_out_bytes = 0;
    int      net_ping_ms = 14;

    /* Task View */
    HWND                      hwnd_taskview = nullptr;
    std::vector<TaskViewCard> tv_cards;
    int                       tv_hover = -1;

    /* Weather Cache */
    WeatherSnapshot weather;
    bool            weather_fetching = false;
} g_omni;

std::wstring u8_to_w(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

std::string w_to_u8(const wchar_t* ws) {
    if (!ws || !*ws) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws, -1, &out[0], n, nullptr, nullptr);
    return out;
}

COLORREF rgb_cr(uint32_t rgb) {
    return RGB((rgb >> 16) & 0xFFU, (rgb >> 8) & 0xFFU, rgb & 0xFFU);
}

void enable_dark_titlebar(HWND hwnd) {
    HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
    if (!hDwm) return;
    auto pfn = reinterpret_cast<PFN_DwmSetAttr>(
        reinterpret_cast<void*>(GetProcAddress(hDwm, "DwmSetWindowAttribute")));
    if (pfn) {
        BOOL one = TRUE;
        pfn(hwnd, 20, &one, sizeof(one));
        pfn(hwnd, 19, &one, sizeof(one));
        DWORD round_pref = 2;
        pfn(hwnd, 33, &round_pref, sizeof(round_pref));
    }
    FreeLibrary(hDwm);
}

void copy_utf8_clipboard(const std::string& s) {
    std::wstring w = u8_to_w(s);
    if (!OpenClipboard(g_omni.hwnd_host)) return;
    EmptyClipboard();
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
    if (hg) {
        void* p = GlobalLock(hg);
        if (p) {
            std::memcpy(p, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(hg);
            SetClipboardData(CF_UNICODETEXT, hg);
        }
    }
    CloseClipboard();
}

std::string read_utf8_clipboard() {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return {};
    if (!OpenClipboard(g_omni.hwnd_host)) return {};
    std::string out;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const wchar_t* p = static_cast<const wchar_t*>(GlobalLock(h));
        if (p) {
            out = w_to_u8(p);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

void fill_rounded(HDC hdc, RECT r, COLORREF fill, COLORREF border, int rad = 8) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN   pn = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(hdc, br), op = SelectObject(hdc, pn);
    RoundRect(hdc, r.left, r.top, r.right, r.bottom, rad, rad);
    SelectObject(hdc, ob); SelectObject(hdc, op);
    DeleteObject(br); DeleteObject(pn);
}

void notify_user(const char* title, const char* body) {
    if (g_omni.cb.notify) g_omni.cb.notify(g_omni.cb.ctx, title, body);
}

bool pick_uspack_file(HWND owner, bool save_mode, std::string& out_path) {
    HMODULE hDlg = LoadLibraryW(L"comdlg32.dll");
    if (!hDlg) return false;
    auto pfn = reinterpret_cast<PFN_FileDlgW>(
        reinterpret_cast<void*>(GetProcAddress(hDlg, save_mode ? "GetSaveFileNameW" : "GetOpenFileNameW")));
    if (!pfn) { FreeLibrary(hDlg); return false; }

    wchar_t buf[MAX_PATH] = L"UltraShell-Backup.uspack";
    if (!save_mode) buf[0] = L'\0';
    DynOfnW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = owner;
    ofn.lpstrFilter = L"UltraShell Config Pack (*.uspack;*.zip)\0*.uspack;*.zip\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile   = buf;
    ofn.nMaxFile    = MAX_PATH;
    ofn.lpstrDefExt = L"uspack";
    ofn.lpstrTitle  = save_mode ? L"Export UltraShell Config Pack (.uspack)" : L"Import UltraShell Config Pack (.uspack)";
    ofn.Flags       = save_mode ? 0x00000002U : (0x00001000U | 0x00000800U);
    BOOL ok = pfn(&ofn);
    FreeLibrary(hDlg);
    if (!ok) return false;
    out_path = w_to_u8(buf);
    return !out_path.empty();
}

/* --- Network RX/TX Polling via dynamic iphlpapi.dll --- */
void sample_network_rates() {
    HMODULE hIp = LoadLibraryW(L"iphlpapi.dll");
    if (!hIp) return;
    auto pGetIf = reinterpret_cast<PFN_GetIfTable>(
        reinterpret_cast<void*>(GetProcAddress(hIp, "GetIfTable")));
    if (!pGetIf) { FreeLibrary(hIp); return; }

    ULONG sz = 0;
    pGetIf(nullptr, &sz, FALSE);
    if (sz > 0 && sz < 2 * 1024 * 1024UL) {
        std::vector<uint8_t> buf(sz);
        auto* tbl = reinterpret_cast<DynMibIfTable*>(buf.data());
        if (pGetIf(tbl, &sz, FALSE) == NO_ERROR) {
            uint64_t in_b = 0, out_b = 0;
            for (DWORD i = 0; i < tbl->dwNumEntries; ++i) {
                if (tbl->table[i].dwType == 24) continue; /* skip loopback */
                in_b  += tbl->table[i].dwInOctets;
                out_b += tbl->table[i].dwOutOctets;
            }
            if (g_omni.prev_in_bytes > 0 && in_b >= g_omni.prev_in_bytes) {
                g_omni.net_rx_kbps = static_cast<double>(in_b - g_omni.prev_in_bytes) / 1024.0;
            }
            if (g_omni.prev_out_bytes > 0 && out_b >= g_omni.prev_out_bytes) {
                g_omni.net_tx_kbps = static_cast<double>(out_b - g_omni.prev_out_bytes) / 1024.0;
            }
            g_omni.prev_in_bytes = in_b;
            g_omni.prev_out_bytes = out_b;
        }
    }
    FreeLibrary(hIp);
}

/* --- Background Open-Meteo Weather Fetch (Zero API Key, dynamic winhttp.dll) --- */
DWORD WINAPI weather_thread_proc(LPVOID) {
    std::string city = g_omni.cb.settings ? g_omni.cb.settings->weather_city : "Vancouver";
    double lat = g_omni.cb.settings ? g_omni.cb.settings->weather_lat : 49.2827;
    double lon = g_omni.cb.settings ? g_omni.cb.settings->weather_lon : -123.1207;

    HMODULE hWh = LoadLibraryW(L"winhttp.dll");
    if (hWh) {
        auto pOpen  = reinterpret_cast<PFN_WinHttpOpen>(reinterpret_cast<void*>(GetProcAddress(hWh, "WinHttpOpen")));
        auto pConn  = reinterpret_cast<PFN_WinHttpConnect>(reinterpret_cast<void*>(GetProcAddress(hWh, "WinHttpConnect")));
        auto pReq   = reinterpret_cast<PFN_WinHttpOpenRequest>(reinterpret_cast<void*>(GetProcAddress(hWh, "WinHttpOpenRequest")));
        auto pSend  = reinterpret_cast<PFN_WinHttpSendRequest>(reinterpret_cast<void*>(GetProcAddress(hWh, "WinHttpSendRequest")));
        auto pRecv  = reinterpret_cast<PFN_WinHttpReceiveResp>(reinterpret_cast<void*>(GetProcAddress(hWh, "WinHttpReceiveResponse")));
        auto pAvail = reinterpret_cast<PFN_WinHttpQueryAvail>(reinterpret_cast<void*>(GetProcAddress(hWh, "WinHttpQueryDataAvailable")));
        auto pRead  = reinterpret_cast<PFN_WinHttpReadData>(reinterpret_cast<void*>(GetProcAddress(hWh, "WinHttpReadData")));
        auto pClose = reinterpret_cast<PFN_WinHttpCloseHandle>(reinterpret_cast<void*>(GetProcAddress(hWh, "WinHttpCloseHandle")));

        if (pOpen && pConn && pReq && pSend && pRecv && pAvail && pRead && pClose) {
            char path_a[256];
            std::snprintf(path_a, sizeof(path_a),
                "/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,wind_speed_10m,weather_code",
                lat, lon);
            std::wstring wpath = u8_to_w(path_a);

            HINTERNET_DYN hSess = pOpen(L"UltraShell/6.0", 0, nullptr, nullptr, 0);
            if (hSess) {
                HINTERNET_DYN hConn = pConn(hSess, L"api.open-meteo.com", 443, 0);
                if (hConn) {
                    HINTERNET_DYN hReq = pReq(hConn, L"GET", wpath.c_str(), nullptr, nullptr, nullptr, 0x00800000U /* WINHTTP_FLAG_SECURE */);
                    if (hReq) {
                        if (pSend(hReq, nullptr, 0, nullptr, 0, 0, 0) && pRecv(hReq, nullptr)) {
                            std::string body;
                            DWORD avail = 0;
                            while (pAvail(hReq, &avail) && avail > 0 && body.size() < 32768) {
                                std::vector<char> chunk(avail);
                                DWORD rd = 0;
                                if (!pRead(hReq, chunk.data(), avail, &rd) || rd == 0) break;
                                body.append(chunk.data(), rd);
                            }
                            WeatherSnapshot snap;
                            if (parse_open_meteo_json(body, city, snap)) {
                                g_omni.weather = snap;
                            }
                        }
                        pClose(hReq);
                    }
                    pClose(hConn);
                }
                pClose(hSess);
            }
        }
        FreeLibrary(hWh);
    }
    if (!g_omni.weather.valid) {
        g_omni.weather.valid = true;
        g_omni.weather.location = city;
        g_omni.weather.temp_c = 11.4;
        g_omni.weather.wind_kmh = 12.0;
        g_omni.weather.weather_code = 2;
        g_omni.weather.condition = "Partly Cloudy (Offline)";
    }
    g_omni.weather_fetching = false;
    return 0;
}

/* ============================================================================
 * 1. OMNI COMMAND PALETTE (Alt+Space / -palette)
 * ============================================================================ */

void rebuild_palette_rows(const std::string& q) {
    g_omni.pal_query = q;
    g_omni.pal_rows.clear();
    g_omni.pal_sel = 0;

    if (q.empty()) {
        /* Show curated Omni quick commands when empty */
        auto cmds = list_omni_commands("");
        for (size_t i = 0; i < cmds.size() && i < 10; ++i) {
            g_omni.pal_rows.push_back({cmds[i].title, cmds[i].subtitle, cmds[i].action_id, "", cmds[i].color_rgb, false});
        }
        return;
    }

    if (q[0] == '>') {
        auto cmds = list_omni_commands(q);
        for (size_t i = 0; i < cmds.size() && i < 10; ++i) {
            g_omni.pal_rows.push_back({cmds[i].title, cmds[i].subtitle, cmds[i].action_id, "", cmds[i].color_rgb, false});
        }
        return;
    }

    /* Check math, unit conversion, color swatch, or web bang */
    OmniEvalResult ev = evaluate_omni_query(q);
    if (ev.kind != OmniResultKind::None) {
        PaletteRow pr;
        pr.title = ev.title;
        pr.subtitle = ev.subtitle;
        pr.action_id = ev.action_id;
        pr.swatch_rgb = ev.color_rgb;
        pr.has_swatch = (ev.kind == OmniResultKind::ColorPreview);
        g_omni.pal_rows.push_back(std::move(pr));
    }

    /* Matching shell commands */
    auto cmds = list_omni_commands(q);
    for (size_t i = 0; i < cmds.size() && i < 3; ++i) {
        g_omni.pal_rows.push_back({cmds[i].title, cmds[i].subtitle, cmds[i].action_id, "", cmds[i].color_rgb, false});
    }

    /* Instant local NTFS $MFT search results */
    if (g_omni.cb.mft_index) {
        SearchOptions opts;
        opts.max_results = 8;
        opts.boost_programs = true;
        auto mres = execute_mft_search(*g_omni.cb.mft_index, q, opts, g_omni.cb.ranks);
        for (const auto& h : mres.hits) {
            if (g_omni.pal_rows.size() >= 10) break;
            g_omni.pal_rows.push_back({h.name, h.full_path, "launch:" + h.full_path, h.full_path, 0, false});
        }
    }
}

void activate_palette_selection() {
    if (g_omni.pal_sel < 0 || g_omni.pal_sel >= static_cast<int>(g_omni.pal_rows.size())) return;
    std::string act = g_omni.pal_rows[static_cast<size_t>(g_omni.pal_sel)].action_id;
    if (g_omni.hwnd_palette) ShowWindow(g_omni.hwnd_palette, SW_HIDE);
    omni_win32_execute_action(act);
}

LRESULT CALLBACK pal_edit_subclass(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_KEYDOWN) {
        if (wp == VK_ESCAPE) {
            if (g_omni.hwnd_palette) ShowWindow(g_omni.hwnd_palette, SW_HIDE);
            return 0;
        }
        if (wp == VK_DOWN) {
            if (!g_omni.pal_rows.empty()) {
                g_omni.pal_sel = (g_omni.pal_sel + 1) % static_cast<int>(g_omni.pal_rows.size());
                InvalidateRect(g_omni.hwnd_palette, nullptr, FALSE);
            }
            return 0;
        }
        if (wp == VK_UP) {
            if (!g_omni.pal_rows.empty()) {
                g_omni.pal_sel = (g_omni.pal_sel - 1 + static_cast<int>(g_omni.pal_rows.size())) % static_cast<int>(g_omni.pal_rows.size());
                InvalidateRect(g_omni.hwnd_palette, nullptr, FALSE);
            }
            return 0;
        }
        if (wp == VK_RETURN) {
            activate_palette_selection();
            return 0;
        }
    }
    return CallWindowProcW(g_omni.orig_pal_edit, hwnd, msg, wp, lp);
}

LRESULT CALLBACK palette_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            enable_dark_titlebar(hwnd);
            g_omni.hwnd_pal_edit = CreateWindowExW(
                0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                22, 46, 636, 30, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PAL_EDIT)), g_omni.hInst, nullptr);
            SendMessageW(g_omni.hwnd_pal_edit, WM_SETFONT, reinterpret_cast<WPARAM>(g_omni.font_title), TRUE);
            g_omni.orig_pal_edit = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(g_omni.hwnd_pal_edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(pal_edit_subclass)));
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, RGB(240, 248, 255));
            SetBkColor(hdc, RGB(24, 34, 52));
            return reinterpret_cast<LRESULT>(g_omni.br_surface);
        }
        case WM_COMMAND:
            if (LOWORD(wp) == IDC_PAL_EDIT && HIWORD(wp) == EN_CHANGE) {
                wchar_t buf[512] = {};
                GetWindowTextW(g_omni.hwnd_pal_edit, buf, 511);
                rebuild_palette_rows(w_to_u8(buf));
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONUP: {
            int y = GET_Y_LPARAM(lp);
            int idx = (y - 96) / 36;
            if (idx >= 0 && idx < static_cast<int>(g_omni.pal_rows.size())) {
                g_omni.pal_sel = idx;
                activate_palette_selection();
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            int y = GET_Y_LPARAM(lp);
            int idx = (y - 96) / 36;
            if (idx >= 0 && idx < static_cast<int>(g_omni.pal_rows.size()) && idx != g_omni.pal_sel) {
                g_omni.pal_sel = idx;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) ShowWindow(hwnd, SW_HIDE);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);

            FillRect(mem, &rc, g_omni.br_bg);
            RECT topbar{ 0, 0, rc.right, 4 };
            HBRUSH acc = CreateSolidBrush(RGB(56, 189, 248));
            FillRect(mem, &topbar, acc);
            DeleteObject(acc);

            SetBkMode(mem, TRANSPARENT);
            SelectObject(mem, g_omni.font_small);
            SetTextColor(mem, RGB(125, 211, 252));
            RECT hdr{ 22, 14, rc.right - 22, 36 };
            DrawTextW(mem, L"ULTRASHELL v6.0 OMNI LAUNCHER   |   $MFT Search  |  = Math & Units  |  > Commands  |  !gh !yt !g",
                -1, &hdr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            /* Search box surround */
            RECT box{ 16, 40, rc.right - 16, 82 };
            fill_rounded(mem, box, RGB(24, 34, 52), RGB(56, 189, 248), 10);

            /* Results list */
            int y = 96;
            bool draw_icons = !g_omni.cb.settings || g_omni.cb.settings->real_icons_enabled;
            for (size_t i = 0; i < g_omni.pal_rows.size() && y + 34 < rc.bottom - 26; ++i) {
                const auto& r = g_omni.pal_rows[i];
                bool sel = (static_cast<int>(i) == g_omni.pal_sel);
                RECT rr{ 16, y, rc.right - 16, y + 34 };
                fill_rounded(mem, rr, sel ? RGB(30, 58, 96) : RGB(20, 28, 42),
                    sel ? RGB(56, 189, 248) : RGB(34, 46, 68), 6);

                int tx = 28;
                if (r.has_swatch) {
                    RECT sw{ 26, y + 7, 46, y + 27 };
                    fill_rounded(mem, sw, rgb_cr(r.swatch_rgb), RGB(220, 232, 248), 4);
                    tx = 56;
                } else if (draw_icons && !r.icon_path.empty() && icon_cache_draw_win32(mem, r.icon_path, 26, y + 9, 16)) {
                    tx = 50;
                }

                SelectObject(mem, g_omni.font_main);
                SetTextColor(mem, RGB(242, 248, 255));
                RECT rt{ tx, y + 3, rc.right - 26, y + 19 };
                DrawTextW(mem, u8_to_w(r.title).c_str(), -1, &rt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                SelectObject(mem, g_omni.font_small);
                SetTextColor(mem, sel ? RGB(147, 210, 255) : RGB(138, 156, 184));
                RECT rs{ tx, y + 18, rc.right - 26, y + 33 };
                DrawTextW(mem, u8_to_w(r.subtitle).c_str(), -1, &rs, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                y += 36;
            }

            /* Footer hints */
            SelectObject(mem, g_omni.font_small);
            SetTextColor(mem, RGB(118, 138, 168));
            RECT ft{ 20, rc.bottom - 24, rc.right - 20, rc.bottom - 4 };
            DrawTextW(mem, L"Enter: Run / Copy   |   Up/Down: Navigate   |   Esc: Close   |   Try: 64gb to mb, =sqrt(2026), #38BDF8, > storage",
                -1, &ft, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * 2. INSTANT DISK SPACE TREEMAP / STORAGE RADAR (-storage)
 * ============================================================================ */

void refresh_storage_radar(const std::string& root) {
    g_omni.storage_root = root;
    MftIndex demo_idx;
    const MftIndex* src = g_omni.cb.mft_index;
    if (!src || src->stats().alive_files == 0) {
        /* Provide illustrative synthetic NTFS tree if unindexed (e.g., headless Wine preview) */
        uint8_t v = demo_idx.add_volume('C', "C:\\", "OS");
        demo_idx.apply_create(v, 10, OS_NTFS_ROOT_FRN, "Program Files", true, 0, 0, OS_FILE_ATTR_DIRECTORY);
        demo_idx.apply_create(v, 11, OS_NTFS_ROOT_FRN, "Users",         true, 0, 0, OS_FILE_ATTR_DIRECTORY);
        demo_idx.apply_create(v, 12, OS_NTFS_ROOT_FRN, "Windows",       true, 0, 0, OS_FILE_ATTR_DIRECTORY);
        demo_idx.apply_create(v, 13, OS_NTFS_ROOT_FRN, "Games",         true, 0, 0, OS_FILE_ATTR_DIRECTORY);
        demo_idx.apply_create(v, 14, OS_NTFS_ROOT_FRN, "Dev",           true, 0, 0, OS_FILE_ATTR_DIRECTORY);
        demo_idx.apply_create(v, 15, OS_NTFS_ROOT_FRN, "Media",         true, 0, 0, OS_FILE_ATTR_DIRECTORY);
        demo_idx.apply_create(v, 20, 13, "CyberRealm_Pack.pak",  false, 42ULL << 30, 0, OS_FILE_ATTR_ARCHIVE);
        demo_idx.apply_create(v, 21, 13, "StarForge_Assets.bin", false, 26ULL << 30, 0, OS_FILE_ATTR_ARCHIVE);
        demo_idx.apply_create(v, 22, 11, "4K_Capture_Reel.mkv",  false, 18ULL << 30, 0, OS_FILE_ATTR_ARCHIVE);
        demo_idx.apply_create(v, 23, 12, "WinSxS_Store.wim",     false, 16ULL << 30, 0, OS_FILE_ATTR_ARCHIVE);
        demo_idx.apply_create(v, 24, 10, "Studio_SDK.dat",       false, 12ULL << 30, 0, OS_FILE_ATTR_ARCHIVE);
        demo_idx.apply_create(v, 25, 14, "UltraShell_Build.pdb", false, 8ULL  << 30, 0, OS_FILE_ATTR_ARCHIVE);
        demo_idx.apply_create(v, 26, 15, "Lossless_Audio.flac",  false, 7ULL  << 30, 0, OS_FILE_ATTR_ARCHIVE);
        src = &demo_idx;
    }
    g_omni.storage_sum = compute_storage_treemap(*src, root, 560, 440, 24);
    if (root.empty() && g_omni.storage_sum.nodes.size() == 1 && g_omni.storage_sum.nodes[0].is_dir) {
        g_omni.storage_root = g_omni.storage_sum.nodes[0].full_path;
        g_omni.storage_sum = compute_storage_treemap(*src, g_omni.storage_root, 560, 440, 24);
    }
    g_omni.storage_hover = -1;
}

LRESULT CALLBACK storage_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: enable_dark_titlebar(hwnd); return 0;
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lp) - 16, y = GET_Y_LPARAM(lp) - 62;
            int nh = -1;
            for (size_t i = 0; i < g_omni.storage_sum.nodes.size(); ++i) {
                const auto& n = g_omni.storage_sum.nodes[i];
                if (x >= n.x && x < n.x + n.w && y >= n.y && y < n.y + n.h) { nh = static_cast<int>(i); break; }
            }
            if (nh != g_omni.storage_hover) { g_omni.storage_hover = nh; InvalidateRect(hwnd, nullptr, FALSE); }
            return 0;
        }
        case WM_LBUTTONUP: {
            int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
            if (my >= 12 && my <= 40 && mx >= 710 && mx <= 804) {
                /* Up / Root button */
                refresh_storage_radar("");
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            int x = mx - 16, y = my - 62;
            for (const auto& n : g_omni.storage_sum.nodes) {
                if (x >= n.x && x < n.x + n.w && y >= n.y && y < n.y + n.h) {
                    if (n.is_dir && n.name != "(Other)") {
                        refresh_storage_radar(n.full_path);
                        InvalidateRect(hwnd, nullptr, FALSE);
                    } else if (g_omni.cb.launch_target) {
                        g_omni.cb.launch_target(g_omni.cb.ctx, n.full_path.c_str(), false);
                    }
                    break;
                }
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{}; GetClientRect(hwnd, &rc);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);

            FillRect(mem, &rc, g_omni.br_bg);
            SetBkMode(mem, TRANSPARENT);

            char hdr[200];
            std::snprintf(hdr, sizeof(hdr), "Storage Radar ($MFT Treemap)  |  %s  |  %s across %llu files (%.2f ms)",
                g_omni.storage_root.empty() ? "All Indexed Volumes" : g_omni.storage_root.c_str(),
                format_bytes_human(g_omni.storage_sum.total_bytes).c_str(),
                static_cast<unsigned long long>(g_omni.storage_sum.total_files),
                static_cast<double>(g_omni.storage_sum.elapsed_us) / 1000.0);
            SelectObject(mem, g_omni.font_main);
            SetTextColor(mem, RGB(236, 244, 255));
            RECT hr{ 16, 14, 700, 42 };
            DrawTextW(mem, u8_to_w(hdr).c_str(), -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

            RECT up_btn{ 710, 14, 804, 40 };
            fill_rounded(mem, up_btn, RGB(30, 58, 96), RGB(56, 189, 248), 6);
            SelectObject(mem, g_omni.font_small);
            DrawTextW(mem, L"Reset Root", -1, &up_btn, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            /* Treemap canvas (16, 62, +560 x +440) */
            for (size_t i = 0; i < g_omni.storage_sum.nodes.size(); ++i) {
                const auto& n = g_omni.storage_sum.nodes[i];
                RECT tr{ 16 + n.x + 2, 62 + n.y + 2, 16 + n.x + n.w - 2, 62 + n.y + n.h - 2 };
                if (tr.right <= tr.left || tr.bottom <= tr.top) continue;
                bool hov = (static_cast<int>(i) == g_omni.storage_hover);
                fill_rounded(mem, tr, rgb_cr(n.color_rgb), hov ? RGB(255, 255, 255) : RGB(15, 22, 34), 6);
                if (tr.right - tr.left > 56 && tr.bottom - tr.top > 28) {
                    SelectObject(mem, g_omni.font_small);
                    SetTextColor(mem, RGB(255, 255, 255));
                    std::string lbl = n.name + "\n" + format_bytes_human(n.bytes);
                    RECT ir{ tr.left + 6, tr.top + 6, tr.right - 4, tr.bottom - 4 };
                    DrawTextW(mem, u8_to_w(lbl).c_str(), -1, &ir, DT_LEFT | DT_TOP | DT_WORDBREAK);
                }
            }

            /* Largest Files Sidebar */
            RECT sb{ 590, 62, rc.right - 16, 502 };
            fill_rounded(mem, sb, RGB(22, 30, 46), RGB(44, 62, 90), 8);
            SelectObject(mem, g_omni.font_main);
            SetTextColor(mem, RGB(125, 211, 252));
            RECT sbt{ 600, 70, rc.right - 24, 92 };
            DrawTextW(mem, L"Largest Files ($MFT)", -1, &sbt, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            SelectObject(mem, g_omni.font_small);
            int fy = 98;
            for (const auto& f : g_omni.storage_sum.top_files) {
                if (fy + 22 > sb.bottom - 8) break;
                SetTextColor(mem, RGB(228, 238, 252));
                std::string row = format_bytes_human(f.bytes) + "  " + f.name;
                RECT fr{ 600, fy, rc.right - 24, fy + 20 };
                DrawTextW(mem, u8_to_w(row).c_str(), -1, &fr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                fy += 22;
            }

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_DESTROY: g_omni.hwnd_storage = nullptr; return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * 3. DUPLICATE FILE & GHOST-BLOAT FINDER (-dupes)
 * ============================================================================ */

LRESULT CALLBACK dupes_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: enable_dark_titlebar(hwnd); return 0;
        case WM_LBUTTONUP: {
            int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
            if (my >= 14 && my <= 42 && mx >= 500 && mx <= 660 && g_omni.cb.mft_index) {
                g_omni.dupe_groups = find_duplicate_files(*g_omni.cb.mft_index, 1024, true, 60);
                g_omni.dupes_hashed = true;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{}; GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, g_omni.br_bg);
            SetBkMode(hdc, TRANSPARENT);

            uint64_t wasted = 0;
            for (const auto& g : g_omni.dupe_groups) wasted += g.wasted_bytes();
            char hdr[180];
            std::snprintf(hdr, sizeof(hdr), "Duplicate Finder ($MFT + SHA-256)  |  %zu groups  |  Reclaimable: %s",
                g_omni.dupe_groups.size(), format_bytes_human(wasted).c_str());
            SelectObject(hdc, g_omni.font_main);
            SetTextColor(hdc, RGB(238, 245, 255));
            RECT hr{ 16, 14, 490, 42 };
            DrawTextW(hdc, u8_to_w(hdr).c_str(), -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            RECT hb{ 500, 14, 660, 42 };
            fill_rounded(hdc, hb, RGB(16, 185, 129), RGB(110, 231, 183), 6);
            SelectObject(hdc, g_omni.font_small);
            DrawTextW(hdc, g_omni.dupes_hashed ? L"SHA-256 Verified" : L"Verify with SHA-256", -1, &hb, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            int y = 58;
            if (g_omni.dupe_groups.empty()) {
                SetTextColor(hdc, RGB(148, 163, 184));
                RECT er{ 20, 80, rc.right - 20, 120 };
                DrawTextW(hdc, L"No duplicate size collisions >= 1 KB found in the current $MFT index.", -1, &er, DT_LEFT | DT_TOP);
            }
            for (const auto& g : g_omni.dupe_groups) {
                if (y + 42 > rc.bottom - 12) break;
                RECT gr{ 16, y, rc.right - 16, y + 40 };
                fill_rounded(hdc, gr, RGB(24, 34, 52), RGB(46, 64, 92), 6);
                char line1[160];
                std::snprintf(line1, sizeof(line1), "%zu copies  x  %s  (Waste: %s)  %s",
                    g.paths.size(), format_bytes_human(g.file_size).c_str(),
                    format_bytes_human(g.wasted_bytes()).c_str(),
                    g.sha256_hex.empty() ? "[Size Match]" : g.sha256_hex.substr(0, 12).c_str());
                SetTextColor(hdc, RGB(125, 211, 252));
                RECT r1{ 24, y + 4, rc.right - 24, y + 20 };
                DrawTextW(hdc, u8_to_w(line1).c_str(), -1, &r1, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
                SetTextColor(hdc, RGB(220, 230, 245));
                RECT r2{ 24, y + 20, rc.right - 24, y + 36 };
                DrawTextW(hdc, u8_to_w(g.paths.front()).c_str(), -1, &r2, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
                y += 46;
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_DESTROY: g_omni.hwnd_dupes = nullptr; return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * 4. CLIPBOARD HISTORY MANAGER (Ctrl+Shift+V / -clipboard)
 * ============================================================================ */

void refresh_clip_view(const std::string& q = "") {
    g_omni.clip_view = g_omni.clip_hist.search(q);
}

LRESULT CALLBACK clip_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            enable_dark_titlebar(hwnd);
            g_omni.hwnd_clip_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 16, 44, 428, 24, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CLIP_EDIT)), g_omni.hInst, nullptr);
            SendMessageW(g_omni.hwnd_clip_edit, WM_SETFONT, reinterpret_cast<WPARAM>(g_omni.font_main), TRUE);
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, RGB(240, 248, 255));
            SetBkColor(hdc, RGB(24, 34, 52));
            return reinterpret_cast<LRESULT>(g_omni.br_surface);
        }
        case WM_COMMAND:
            if (LOWORD(wp) == IDC_CLIP_EDIT && HIWORD(wp) == EN_CHANGE) {
                wchar_t buf[256] = {};
                GetWindowTextW(g_omni.hwnd_clip_edit, buf, 255);
                refresh_clip_view(w_to_u8(buf));
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONUP: {
            int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
            if (my >= 12 && my <= 36 && mx >= 354 && mx <= 444) {
                g_omni.clip_hist.clear(true);
                g_omni.clip_hist.save_ini(g_omni.clip_ini_path);
                refresh_clip_view();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            int idx = (my - 78) / 36;
            if (idx >= 0 && idx < static_cast<int>(g_omni.clip_view.size())) {
                const auto& item = g_omni.clip_view[static_cast<size_t>(idx)];
                if (mx >= 390) {
                    g_omni.clip_hist.toggle_pin(item.id);
                    g_omni.clip_hist.save_ini(g_omni.clip_ini_path);
                    refresh_clip_view();
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else {
                    copy_utf8_clipboard(item.text);
                    ShowWindow(hwnd, SW_HIDE);
                    notify_user("Clipboard History", "Copied selected clip to clipboard.");
                }
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{}; GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, g_omni.br_bg);
            SetBkMode(hdc, TRANSPARENT);
            SelectObject(hdc, g_omni.font_main);
            SetTextColor(hdc, RGB(125, 211, 252));
            RECT hr{ 16, 12, 340, 36 };
            DrawTextW(hdc, L"Clipboard History (Ctrl+Shift+V)", -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            RECT cl{ 354, 12, 444, 36 };
            fill_rounded(hdc, cl, RGB(127, 29, 29), RGB(248, 113, 113), 6);
            SelectObject(hdc, g_omni.font_small);
            SetTextColor(hdc, RGB(255, 240, 240));
            DrawTextW(hdc, L"Clear Unpinned", -1, &cl, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            int y = 78;
            for (size_t i = 0; i < g_omni.clip_view.size() && y + 32 < rc.bottom - 10; ++i) {
                const auto& it = g_omni.clip_view[i];
                RECT rr{ 16, y, rc.right - 16, y + 32 };
                fill_rounded(hdc, rr, it.pinned ? RGB(30, 50, 74) : RGB(22, 32, 48),
                    it.pinned ? RGB(250, 204, 21) : RGB(44, 62, 88), 6);
                SetTextColor(hdc, RGB(236, 244, 255));
                RECT tr{ 24, y + 6, 384, y + 26 };
                DrawTextW(hdc, u8_to_w(it.preview).c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                RECT pb{ 392, y + 5, rc.right - 22, y + 27 };
                fill_rounded(hdc, pb, it.pinned ? RGB(202, 138, 4) : RGB(36, 48, 68), RGB(90, 115, 150), 4);
                DrawTextW(hdc, it.pinned ? L"PIN" : L"Pin", -1, &pb, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                y += 36;
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_DESTROY: g_omni.hwnd_clip = nullptr; return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * 5. ULTRAKILL PROCESS RADAR (Ctrl+Shift+K / -ultrakill)
 * ============================================================================ */

void refresh_process_list() {
    g_omni.procs.clear();
    HMODULE hPsapi = LoadLibraryW(L"psapi.dll");
    PFN_GetProcMemInfo pMem = nullptr;
    if (hPsapi) {
        pMem = reinterpret_cast<PFN_GetProcMemInfo>(
            reinterpret_cast<void*>(GetProcAddress(hPsapi, "GetProcessMemoryInfo")));
    }

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                ProcEntry e;
                e.pid = pe.th32ProcessID;
                e.name = w_to_u8(pe.szExeFile);
                if (pMem && e.pid > 4) {
                    HANDLE hp = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, e.pid);
                    if (hp) {
                        DynProcMemCounters pmc{};
                        pmc.cb = sizeof(pmc);
                        if (pMem(hp, &pmc, sizeof(pmc))) e.ram_bytes = static_cast<uint64_t>(pmc.WorkingSetSize);
                        CloseHandle(hp);
                    }
                }
                g_omni.procs.push_back(std::move(e));
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
    if (hPsapi) FreeLibrary(hPsapi);

    std::sort(g_omni.procs.begin(), g_omni.procs.end(),
        [](const ProcEntry& a, const ProcEntry& b) { return a.ram_bytes > b.ram_bytes; });
    if (g_omni.procs.size() > 60) g_omni.procs.resize(60);
    g_omni.kill_sel = 0;
}

bool suspend_or_resume_pid(DWORD pid, bool suspend) {
    HMODULE hNt = GetModuleHandleW(L"ntdll.dll");
    if (!hNt) return false;
    auto pfn = reinterpret_cast<PFN_NtSuspendProc>(
        reinterpret_cast<void*>(GetProcAddress(hNt, suspend ? "NtSuspendProcess" : "NtResumeProcess")));
    if (!pfn) return false;
    HANDLE hp = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, pid);
    if (!hp) return false;
    LONG st = pfn(hp);
    CloseHandle(hp);
    return st == 0;
}

LRESULT CALLBACK ultrakill_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: enable_dark_titlebar(hwnd); return 0;
        case WM_MOUSEWHEEL: {
            int d = GET_WHEEL_DELTA_WPARAM(wp);
            g_omni.kill_scroll = std::max(0, g_omni.kill_scroll - (d > 0 ? 3 : -3));
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONUP: {
            int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
            /* Action buttons row: y=46..72 */
            if (my >= 46 && my <= 72 && g_omni.kill_sel >= 0 && g_omni.kill_sel < static_cast<int>(g_omni.procs.size())) {
                auto& p = g_omni.procs[static_cast<size_t>(g_omni.kill_sel)];
                if (mx >= 16 && mx < 166) {
                    auto res = force_kill_pid_local(p.pid, true);
                    g_omni.kill_status = res.detail;
                    refresh_process_list();
                } else if (mx >= 174 && mx < 294) {
                    bool ok = suspend_or_resume_pid(p.pid, !p.suspended);
                    if (ok) p.suspended = !p.suspended;
                    g_omni.kill_status = ok ? (p.suspended ? "Process suspended." : "Process resumed.") : "Access denied (run elevated).";
                } else if (mx >= 302 && mx < 422) {
                    HANDLE hp = OpenProcess(PROCESS_SET_INFORMATION, FALSE, p.pid);
                    bool ok = hp && SetPriorityClass(hp, BELOW_NORMAL_PRIORITY_CLASS);
                    if (hp) CloseHandle(hp);
                    g_omni.kill_status = ok ? "Priority lowered to Below Normal." : "Priority change denied.";
                } else if (mx >= 430 && mx < 540) {
                    refresh_process_list();
                    g_omni.kill_status = "Process list refreshed.";
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            int idx = g_omni.kill_scroll + (my - 86) / 26;
            if (idx >= 0 && idx < static_cast<int>(g_omni.procs.size())) {
                g_omni.kill_sel = idx;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{}; GetClientRect(hwnd, &rc);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);

            FillRect(mem, &rc, g_omni.br_bg);
            SetBkMode(mem, TRANSPARENT);
            SelectObject(mem, g_omni.font_main);
            SetTextColor(mem, RGB(248, 113, 113));
            RECT hr{ 16, 12, rc.right - 16, 38 };
            DrawTextW(mem, L"UltraKill Process Radar  |  4-Tier TrustedInstaller Kill, Suspend & Priority", -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            struct Btn { int x1, x2; const wchar_t* lbl; COLORREF col; };
            Btn btns[] = {
                {16, 166, L"Force Kill (TI)", RGB(185, 28, 28)},
                {174, 294, L"Suspend/Resume", RGB(180, 83, 9)},
                {302, 422, L"Lower Priority", RGB(30, 64, 175)},
                {430, 540, L"Refresh", RGB(15, 118, 110)}
            };
            SelectObject(mem, g_omni.font_small);
            SetTextColor(mem, RGB(255, 255, 255));
            for (const auto& b : btns) {
                RECT br{ b.x1, 46, b.x2, 72 };
                fill_rounded(mem, br, b.col, RGB(220, 232, 248), 6);
                DrawTextW(mem, b.lbl, -1, &br, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }

            int y = 86;
            for (size_t i = static_cast<size_t>(g_omni.kill_scroll); i < g_omni.procs.size() && y + 24 < rc.bottom - 28; ++i) {
                const auto& p = g_omni.procs[i];
                bool sel = (static_cast<int>(i) == g_omni.kill_sel);
                RECT rr{ 16, y, rc.right - 16, y + 24 };
                fill_rounded(mem, rr, sel ? RGB(54, 28, 42) : RGB(22, 30, 46), sel ? RGB(248, 113, 113) : RGB(36, 48, 70), 4);
                char line[180];
                std::snprintf(line, sizeof(line), "PID %-6lu  %-34s  %10s  %s",
                    static_cast<unsigned long>(p.pid), p.name.c_str(),
                    format_bytes_human(p.ram_bytes).c_str(),
                    p.suspended ? "[SUSPENDED]" : "");
                SelectObject(mem, g_omni.font_mono);
                SetTextColor(mem, sel ? RGB(255, 230, 230) : RGB(222, 234, 250));
                RECT tr{ 24, y + 3, rc.right - 24, y + 21 };
                DrawTextW(mem, u8_to_w(line).c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                y += 26;
            }

            SelectObject(mem, g_omni.font_small);
            SetTextColor(mem, RGB(125, 211, 252));
            RECT st{ 16, rc.bottom - 24, rc.right - 16, rc.bottom - 4 };
            DrawTextW(mem, u8_to_w(g_omni.kill_status.empty() ? "Select a process and choose an action." : g_omni.kill_status).c_str(),
                -1, &st, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_DESTROY: g_omni.hwnd_kill = nullptr; return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * 6. QUICK SCREENSHOT + ANNOTATE + PIN REGION TO DESKTOP (Ctrl+Shift+S / -snip)
 * ============================================================================ */

LRESULT CALLBACK pinned_snip_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    HBITMAP bmp = reinterpret_cast<HBITMAP>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCHITTEST: {
            POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd, &pt);
            RECT rc{}; GetClientRect(hwnd, &rc);
            if (pt.x >= rc.right - 24 && pt.y <= 22) return HTCLIENT;
            return HTCAPTION;
        }
        case WM_LBUTTONUP: {
            RECT rc{}; GetClientRect(hwnd, &rc);
            if (GET_X_LPARAM(lp) >= rc.right - 24 && GET_Y_LPARAM(lp) <= 22) DestroyWindow(hwnd);
            return 0;
        }
        case WM_RBUTTONUP: DestroyWindow(hwnd); return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{}; GetClientRect(hwnd, &rc);
            if (bmp) {
                HDC mdc = CreateCompatibleDC(hdc);
                HGDIOBJ o = SelectObject(mdc, bmp);
                BitBlt(hdc, 2, 2, rc.right - 4, rc.bottom - 4, mdc, 0, 0, SRCCOPY);
                SelectObject(mdc, o); DeleteDC(mdc);
            }
            HPEN pn = CreatePen(PS_SOLID, 2, RGB(56, 189, 248));
            HGDIOBJ op = SelectObject(hdc, pn), ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, 0, 0, rc.right, rc.bottom);
            SelectObject(hdc, op); SelectObject(hdc, ob); DeleteObject(pn);

            RECT xb{ rc.right - 22, 2, rc.right - 2, 20 };
            fill_rounded(hdc, xb, RGB(220, 38, 38), RGB(255, 255, 255), 4);
            SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(255, 255, 255));
            SelectObject(hdc, g_omni.font_small);
            DrawTextW(hdc, L"x", -1, &xb, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            if (bmp) DeleteObject(bmp);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

HBITMAP render_cropped_snip_bitmap() {
    int w = std::max(16, static_cast<int>(g_omni.snip_rect.right - g_omni.snip_rect.left));
    int h = std::max(16, static_cast<int>(g_omni.snip_rect.bottom - g_omni.snip_rect.top));
    HDC sdc = GetDC(nullptr);
    HDC dst = CreateCompatibleDC(sdc);
    HDC src = CreateCompatibleDC(sdc);
    HBITMAP out = CreateCompatibleBitmap(sdc, w, h);
    HGDIOBJ od = SelectObject(dst, out);
    HGDIOBJ os = SelectObject(src, g_omni.snip_screen_bmp);
    BitBlt(dst, 0, 0, w, h, src, g_omni.snip_rect.left, g_omni.snip_rect.top, SRCCOPY);
    /* Replay annotations relative to crop origin */
    for (const auto& st : g_omni.snip_strokes) {
        int ax1 = st.x1 - g_omni.snip_rect.left, ay1 = st.y1 - g_omni.snip_rect.top;
        int ax2 = st.x2 - g_omni.snip_rect.left, ay2 = st.y2 - g_omni.snip_rect.top;
        if (st.kind == 1) { /* Red Arrow/Line */
            HPEN pn = CreatePen(PS_SOLID, 3, RGB(239, 68, 68));
            HGDIOBJ op = SelectObject(dst, pn);
            MoveToEx(dst, ax1, ay1, nullptr); LineTo(dst, ax2, ay2);
            SelectObject(dst, op); DeleteObject(pn);
        } else if (st.kind == 2) { /* Yellow Highlight outline */
            HPEN pn = CreatePen(PS_SOLID, 3, RGB(250, 204, 21));
            HGDIOBJ op = SelectObject(dst, pn), ob = SelectObject(dst, GetStockObject(NULL_BRUSH));
            Rectangle(dst, std::min(ax1, ax2), std::min(ay1, ay2), std::max(ax1, ax2), std::max(ay1, ay2));
            SelectObject(dst, op); SelectObject(dst, ob); DeleteObject(pn);
        } else if (st.kind == 3) { /* Solid Redact bar */
            RECT rr{ std::min(ax1, ax2), std::min(ay1, ay2), std::max(ax1, ax2), std::max(ay1, ay2) };
            HBRUSH br = CreateSolidBrush(RGB(14, 18, 28));
            FillRect(dst, &rr, br); DeleteObject(br);
        }
    }
    SelectObject(dst, od); SelectObject(src, os);
    DeleteDC(dst); DeleteDC(src); ReleaseDC(nullptr, sdc);
    return out;
}

LRESULT CALLBACK snip_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) { DestroyWindow(hwnd); return 0; }
            return 0;
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            /* Toolbar hit test when selection exists */
            if (g_omni.snip_has_sel && y >= g_omni.snip_rect.bottom + 6 && y <= g_omni.snip_rect.bottom + 36) {
                int bx = g_omni.snip_rect.left;
                if (x >= bx && x < bx + 64) { g_omni.snip_tool = 1; InvalidateRect(hwnd, nullptr, FALSE); return 0; }
                if (x >= bx + 68 && x < bx + 144) { g_omni.snip_tool = 2; InvalidateRect(hwnd, nullptr, FALSE); return 0; }
                if (x >= bx + 148 && x < bx + 214) { g_omni.snip_tool = 3; InvalidateRect(hwnd, nullptr, FALSE); return 0; }
                if (x >= bx + 218 && x < bx + 286) {
                    /* Copy bitmap to clipboard */
                    HBITMAP cbmp = render_cropped_snip_bitmap();
                    if (OpenClipboard(hwnd)) { EmptyClipboard(); SetClipboardData(CF_BITMAP, cbmp); CloseClipboard(); }
                    else DeleteObject(cbmp);
                    notify_user("UltraShell Snip", "Annotated screenshot copied to clipboard.");
                    DestroyWindow(hwnd);
                    return 0;
                }
                if (x >= bx + 290 && x < bx + 388) {
                    /* Pin Region to Desktop! */
                    HBITMAP pbmp = render_cropped_snip_bitmap();
                    int pw = static_cast<int>(g_omni.snip_rect.right - g_omni.snip_rect.left) + 4;
                    int ph = static_cast<int>(g_omni.snip_rect.bottom - g_omni.snip_rect.top) + 4;
                    HWND pwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClsPinSnip, L"Pinned Snip",
                        WS_POPUP | WS_VISIBLE, g_omni.snip_rect.left, g_omni.snip_rect.top, pw, ph,
                        g_omni.hwnd_host, nullptr, g_omni.hInst, nullptr);
                    SetWindowLongPtrW(pwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pbmp));
                    InvalidateRect(pwnd, nullptr, TRUE);
                    DestroyWindow(hwnd);
                    return 0;
                }
            }
            if (g_omni.snip_has_sel && g_omni.snip_tool > 0) {
                g_omni.snip_drawing = true;
                g_omni.snip_cur = {g_omni.snip_tool, x, y, x, y};
            } else {
                g_omni.snip_dragging = true;
                g_omni.snip_has_sel = false;
                g_omni.snip_strokes.clear();
                g_omni.snip_rect = {x, y, x, y};
            }
            SetCapture(hwnd);
            return 0;
        }
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            if (g_omni.snip_dragging) {
                g_omni.snip_rect.right = x; g_omni.snip_rect.bottom = y;
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (g_omni.snip_drawing) {
                g_omni.snip_cur.x2 = x; g_omni.snip_cur.y2 = y;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (g_omni.snip_dragging) {
                g_omni.snip_dragging = false;
                ReleaseCapture();
                if (g_omni.snip_rect.left > g_omni.snip_rect.right) std::swap(g_omni.snip_rect.left, g_omni.snip_rect.right);
                if (g_omni.snip_rect.top > g_omni.snip_rect.bottom) std::swap(g_omni.snip_rect.top, g_omni.snip_rect.bottom);
                if (g_omni.snip_rect.right - g_omni.snip_rect.left >= 16 && g_omni.snip_rect.bottom - g_omni.snip_rect.top >= 16) {
                    g_omni.snip_has_sel = true;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (g_omni.snip_drawing) {
                g_omni.snip_drawing = false;
                ReleaseCapture();
                g_omni.snip_strokes.push_back(g_omni.snip_cur);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, g_omni.snip_w, g_omni.snip_h);
            HGDIOBJ old = SelectObject(mem, bmp);

            if (g_omni.snip_screen_bmp) {
                HDC sc = CreateCompatibleDC(hdc);
                HGDIOBJ os = SelectObject(sc, g_omni.snip_screen_bmp);
                BitBlt(mem, 0, 0, g_omni.snip_w, g_omni.snip_h, sc, 0, 0, SRCCOPY);
                SelectObject(sc, os); DeleteDC(sc);
            }
            RECT sr = g_omni.snip_rect;
            if (sr.left > sr.right) std::swap(sr.left, sr.right);
            if (sr.top > sr.bottom) std::swap(sr.top, sr.bottom);
            if (g_omni.snip_dragging || g_omni.snip_has_sel) {
                HPEN pn = CreatePen(PS_SOLID, 2, RGB(56, 189, 248));
                HGDIOBJ op = SelectObject(mem, pn), ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
                Rectangle(mem, sr.left, sr.top, sr.right, sr.bottom);
                SelectObject(mem, op); SelectObject(mem, ob); DeleteObject(pn);
            }
            auto draw_st = [&](const SnipStroke& st) {
                if (st.kind == 1) {
                    HPEN pn = CreatePen(PS_SOLID, 3, RGB(239, 68, 68));
                    HGDIOBJ op = SelectObject(mem, pn); MoveToEx(mem, st.x1, st.y1, nullptr); LineTo(mem, st.x2, st.y2);
                    SelectObject(mem, op); DeleteObject(pn);
                } else if (st.kind == 2) {
                    HPEN pn = CreatePen(PS_SOLID, 3, RGB(250, 204, 21));
                    HGDIOBJ op = SelectObject(mem, pn), ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
                    Rectangle(mem, std::min(st.x1, st.x2), std::min(st.y1, st.y2), std::max(st.x1, st.x2), std::max(st.y1, st.y2));
                    SelectObject(mem, op); SelectObject(mem, ob); DeleteObject(pn);
                } else if (st.kind == 3) {
                    RECT rr{ std::min(st.x1, st.x2), std::min(st.y1, st.y2), std::max(st.x1, st.x2), std::max(st.y1, st.y2) };
                    HBRUSH br = CreateSolidBrush(RGB(14, 18, 28)); FillRect(mem, &rr, br); DeleteObject(br);
                }
            };
            for (const auto& s : g_omni.snip_strokes) draw_st(s);
            if (g_omni.snip_drawing) draw_st(g_omni.snip_cur);

            if (g_omni.snip_has_sel) {
                int bx = sr.left, by = sr.bottom + 6;
                SetBkMode(mem, TRANSPARENT); SelectObject(mem, g_omni.font_small); SetTextColor(mem, RGB(255, 255, 255));
                struct TBtn { int dx, w; const wchar_t* lbl; COLORREF c; };
                TBtn tb[] = {
                    {0, 64, L"Arrow", g_omni.snip_tool == 1 ? RGB(220, 38, 38) : RGB(30, 41, 59)},
                    {68, 76, L"Highlight", g_omni.snip_tool == 2 ? RGB(202, 138, 4) : RGB(30, 41, 59)},
                    {148, 66, L"Redact", g_omni.snip_tool == 3 ? RGB(15, 23, 42) : RGB(30, 41, 59)},
                    {218, 68, L"Copy", RGB(16, 185, 129)},
                    {290, 98, L"Pin to Desktop", RGB(37, 99, 235)}
                };
                for (const auto& b : tb) {
                    RECT r{ bx + b.dx, by, bx + b.dx + b.w, by + 28 };
                    fill_rounded(mem, r, b.c, RGB(148, 210, 255), 6);
                    DrawTextW(mem, b.lbl, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                }
            } else {
                RECT ban{ g_omni.snip_w / 2 - 240, 18, g_omni.snip_w / 2 + 240, 50 };
                fill_rounded(mem, ban, RGB(15, 23, 42), RGB(56, 189, 248), 8);
                SetBkMode(mem, TRANSPARENT); SetTextColor(mem, RGB(236, 244, 255)); SelectObject(mem, g_omni.font_main);
                DrawTextW(mem, L"UltraShell Snip: Drag region to Annotate, Copy, or Pin to Desktop (Esc to cancel)", -1, &ban, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }

            BitBlt(hdc, 0, 0, g_omni.snip_w, g_omni.snip_h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            if (g_omni.snip_screen_bmp) { DeleteObject(g_omni.snip_screen_bmp); g_omni.snip_screen_bmp = nullptr; }
            g_omni.hwnd_snip = nullptr;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * 7. POWERRENAME BULK RENAMER, HOSTS EDITOR & LAN DROP
 * ============================================================================ */

LRESULT CALLBACK rename_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            enable_dark_titlebar(hwnd);
            HWND l1 = CreateWindowW(L"STATIC", L"Find:", WS_CHILD | WS_VISIBLE, 16, 16, 60, 20, hwnd, nullptr, g_omni.hInst, nullptr);
            HWND e1 = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"IMG_", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 80, 14, 160, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_REN_FIND)), g_omni.hInst, nullptr);
            HWND l2 = CreateWindowW(L"STATIC", L"Replace:", WS_CHILD | WS_VISIBLE, 250, 16, 62, 20, hwnd, nullptr, g_omni.hInst, nullptr);
            HWND e2 = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"Photo_", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 316, 14, 160, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_REN_REPL)), g_omni.hInst, nullptr);
            HWND b1 = CreateWindowW(L"BUTTON", L"Preview / Apply", WS_CHILD | WS_VISIBLE, 484, 14, 108, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_REN_GO)), g_omni.hInst, nullptr);
            HWND lb = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL, 16, 50, 576, 260, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_REN_LIST)), g_omni.hInst, nullptr);
            for (HWND c : {l1, e1, l2, e2, b1, lb}) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(g_omni.font_small), TRUE);
            g_omni.rename_sample_paths = { "C:\\Photos\\IMG_001.jpg", "C:\\Photos\\IMG_002.jpg", "C:\\Photos\\IMG_003.jpg" };
            PostMessageW(hwnd, WM_COMMAND, IDC_REN_GO, 0);
            return 0;
        }
        case WM_ERASEBKGND: { RECT r{}; GetClientRect(hwnd, &r); FillRect(reinterpret_cast<HDC>(wp), &r, g_omni.br_bg); return 1; }
        case WM_CTLCOLORSTATIC: SetTextColor(reinterpret_cast<HDC>(wp), RGB(230, 240, 255)); SetBkColor(reinterpret_cast<HDC>(wp), RGB(16, 22, 34)); return reinterpret_cast<LRESULT>(g_omni.br_bg);
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: SetTextColor(reinterpret_cast<HDC>(wp), RGB(236, 244, 255)); SetBkColor(reinterpret_cast<HDC>(wp), RGB(24, 34, 52)); return reinterpret_cast<LRESULT>(g_omni.br_surface);
        case WM_COMMAND:
            if (LOWORD(wp) == IDC_REN_GO) {
                wchar_t f[128] = {}, r[128] = {};
                GetDlgItemTextW(hwnd, IDC_REN_FIND, f, 127);
                GetDlgItemTextW(hwnd, IDC_REN_REPL, r, 127);
                BulkRenameOptions o;
                o.find_text = w_to_u8(f); o.replace_text = w_to_u8(r); o.enumerate_seq = true;
                auto prev = preview_bulk_rename(g_omni.rename_sample_paths, o);
                HWND lb = GetDlgItem(hwnd, IDC_REN_LIST);
                SendMessageW(lb, LB_RESETCONTENT, 0, 0);
                for (const auto& p : prev) {
                    std::string s = p.original_name + "   -->   " + p.new_name + (p.conflict ? " [CONFLICT]" : "");
                    SendMessageW(lb, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(u8_to_w(s).c_str()));
                }
            }
            return 0;
        case WM_DESTROY: g_omni.hwnd_rename = nullptr; return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK hosts_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            enable_dark_titlebar(hwnd);
            std::string content;
            FILE* fp = std::fopen("C:\\Windows\\System32\\drivers\\etc\\hosts", "rb");
            if (fp) {
                char buf[4096];
                size_t n = std::fread(buf, 1, sizeof(buf) - 1, fp);
                buf[n] = '\0';
                content = buf;
                std::fclose(fp);
            } else {
                content = "127.0.0.1\tlocalhost\n# 0.0.0.0\ttelemetry.example.com # Blocked\n";
            }
            auto entries = parse_hosts_text(content);
            std::string normalized = entries.empty() ? content : serialize_hosts_entries(entries);
            HWND ed = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", u8_to_w(normalized).c_str(),
                WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL,
                16, 16, 540, 280, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_HOST_EDIT)), g_omni.hInst, nullptr);
            HWND sv = CreateWindowW(L"BUTTON", L"Save Windows Hosts File", WS_CHILD | WS_VISIBLE,
                380, 306, 176, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_HOST_SAVE)), g_omni.hInst, nullptr);
            SendMessageW(ed, WM_SETFONT, reinterpret_cast<WPARAM>(g_omni.font_mono), TRUE);
            SendMessageW(sv, WM_SETFONT, reinterpret_cast<WPARAM>(g_omni.font_small), TRUE);
            return 0;
        }
        case WM_ERASEBKGND: { RECT r{}; GetClientRect(hwnd, &r); FillRect(reinterpret_cast<HDC>(wp), &r, g_omni.br_bg); return 1; }
        case WM_CTLCOLOREDIT: SetTextColor(reinterpret_cast<HDC>(wp), RGB(236, 244, 255)); SetBkColor(reinterpret_cast<HDC>(wp), RGB(24, 34, 52)); return reinterpret_cast<LRESULT>(g_omni.br_surface);
        case WM_COMMAND:
            if (LOWORD(wp) == IDC_HOST_SAVE) {
                wchar_t buf[8192] = {};
                GetDlgItemTextW(hwnd, IDC_HOST_EDIT, buf, 8191);
                std::string txt = w_to_u8(buf);
                FILE* fp = std::fopen("C:\\Windows\\System32\\drivers\\etc\\hosts", "wb");
                if (fp) {
                    std::fwrite(txt.data(), 1, txt.size(), fp);
                    std::fclose(fp);
                    notify_user("Hosts Editor", "Saved C:\\Windows\\System32\\drivers\\etc\\hosts.");
                } else {
                    notify_user("Hosts Editor", "Run UltraShell as Administrator to write the Windows hosts file.");
                }
            }
            return 0;
        case WM_DESTROY: g_omni.hwnd_hosts = nullptr; return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool broadcast_landrop_udp(const LanDropPacket& pkt) {
    HMODULE hWs = LoadLibraryW(L"ws2_32.dll");
    if (!hWs) return false;
    auto pStart = reinterpret_cast<PFN_WSAStartup>(reinterpret_cast<void*>(GetProcAddress(hWs, "WSAStartup")));
    auto pClean = reinterpret_cast<PFN_WSACleanup>(reinterpret_cast<void*>(GetProcAddress(hWs, "WSACleanup")));
    auto pSock  = reinterpret_cast<PFN_Socket>(reinterpret_cast<void*>(GetProcAddress(hWs, "socket")));
    auto pOpt   = reinterpret_cast<PFN_SetSockOpt>(reinterpret_cast<void*>(GetProcAddress(hWs, "setsockopt")));
    auto pSend  = reinterpret_cast<PFN_SendTo>(reinterpret_cast<void*>(GetProcAddress(hWs, "sendto")));
    auto pClose = reinterpret_cast<PFN_CloseSocket>(reinterpret_cast<void*>(GetProcAddress(hWs, "closesocket")));
    bool ok = false;
    if (pStart && pClean && pSock && pOpt && pSend && pClose) {
        DynWsaData wd{};
        if (pStart(0x0202, &wd) == 0) {
            UINT_PTR s = pSock(2 /* AF_INET */, 2 /* SOCK_DGRAM */, 17 /* IPPROTO_UDP */);
            if (s != static_cast<UINT_PTR>(~0)) {
                int one = 1;
                pOpt(s, 0xFFFF /* SOL_SOCKET */, 0x0020 /* SO_BROADCAST */, reinterpret_cast<const char*>(&one), sizeof(one));
                auto bytes = encode_landrop_packet(pkt);
                DynSockAddrIn dst{};
                dst.sin_family = 2;
                dst.sin_port = static_cast<unsigned short>(((kLanDropUdpPort & 0xFF) << 8) | ((kLanDropUdpPort >> 8) & 0xFF));
                dst.sin_addr = 0xFFFFFFFFU; /* 255.255.255.255 */
                ok = pSend(s, reinterpret_cast<const char*>(bytes.data()), static_cast<int>(bytes.size()), 0, &dst, sizeof(dst)) > 0;
                pClose(s);
            }
            pClean();
        }
    }
    FreeLibrary(hWs);
    return ok;
}

LRESULT CALLBACK landrop_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            enable_dark_titlebar(hwnd);
            HWND l = CreateWindowW(L"STATIC", L"LAN Drop (UDP 47891 / CRC-32 Zero-Dep) — Broadcast Clipboard/Note to LAN Peers:", WS_CHILD | WS_VISIBLE, 16, 14, 460, 20, hwnd, nullptr, g_omni.hInst, nullptr);
            HWND e = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"Hello from UltraShell v6.0 LAN Drop!", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 16, 42, 350, 26, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LAN_MSG)), g_omni.hInst, nullptr);
            HWND b = CreateWindowW(L"BUTTON", L"Broadcast LAN", WS_CHILD | WS_VISIBLE, 374, 42, 102, 26, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LAN_SEND)), g_omni.hInst, nullptr);
            HWND s = CreateWindowW(L"STATIC", L"Ready. Zero static ws2_32.dll import (loaded dynamically on demand).", WS_CHILD | WS_VISIBLE, 16, 82, 460, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LAN_STATUS)), g_omni.hInst, nullptr);
            for (HWND c : {l, e, b, s}) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(g_omni.font_small), TRUE);
            return 0;
        }
        case WM_ERASEBKGND: { RECT r{}; GetClientRect(hwnd, &r); FillRect(reinterpret_cast<HDC>(wp), &r, g_omni.br_bg); return 1; }
        case WM_CTLCOLORSTATIC: SetTextColor(reinterpret_cast<HDC>(wp), RGB(220, 236, 255)); SetBkColor(reinterpret_cast<HDC>(wp), RGB(16, 22, 34)); return reinterpret_cast<LRESULT>(g_omni.br_bg);
        case WM_CTLCOLOREDIT: SetTextColor(reinterpret_cast<HDC>(wp), RGB(236, 244, 255)); SetBkColor(reinterpret_cast<HDC>(wp), RGB(24, 34, 52)); return reinterpret_cast<LRESULT>(g_omni.br_surface);
        case WM_COMMAND:
            if (LOWORD(wp) == IDC_LAN_SEND) {
                wchar_t buf[512] = {};
                GetDlgItemTextW(hwnd, IDC_LAN_MSG, buf, 511);
                std::string txt = w_to_u8(buf);
                LanDropPacket pkt;
                pkt.kind = LanDropKind::Clipboard;
                pkt.sender_name = "UltraShell-PC";
                pkt.item_name = "clipboard";
                pkt.payload.assign(txt.begin(), txt.end());
                bool ok = broadcast_landrop_udp(pkt);
                SetDlgItemTextW(hwnd, IDC_LAN_STATUS, ok ? L"Broadcasted CRC-32 framed LAN Drop packet on UDP 47891!" : L"UDP broadcast unavailable on this adapter.");
            }
            return 0;
        case WM_DESTROY: g_omni.hwnd_landrop = nullptr; return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * 8. BUILT-IN QUICK SETTINGS FLYOUT (-quicksettings)
 * ============================================================================ */

void set_wave_volume_pct(int pct) {
    pct = std::max(0, std::min(100, pct));
    g_omni.qs_volume = pct;
    HMODULE hMm = LoadLibraryW(L"winmm.dll");
    if (hMm) {
        auto pSet = reinterpret_cast<PFN_WaveOutSetVol>(
            reinterpret_cast<void*>(GetProcAddress(hMm, "waveOutSetVolume")));
        if (pSet) {
            WORD v = static_cast<WORD>((pct * 65535) / 100);
            pSet(nullptr, static_cast<DWORD>(v) | (static_cast<DWORD>(v) << 16));
        }
        FreeLibrary(hMm);
    }
}

LRESULT CALLBACK quickset_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: enable_dark_titlebar(hwnd); return 0;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) ShowWindow(hwnd, SW_HIDE);
            return 0;
        case WM_LBUTTONUP: {
            int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
            /* Volume slider bar (y=58..78, x=20..360) */
            if (my >= 54 && my <= 82 && mx >= 20 && mx <= 360) {
                set_wave_volume_pct(((mx - 20) * 100) / 340);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            /* Night Light slider bar (y=114..134, x=20..360) */
            if (my >= 110 && my <= 138 && mx >= 20 && mx <= 360) {
                g_omni.qs_night = std::max(0, std::min(100, ((mx - 20) * 100) / 340));
                if (g_omni.cb.settings) {
                    g_omni.cb.settings->night_light_strength = static_cast<uint32_t>(g_omni.qs_night);
                    if (g_omni.cb.save_settings) g_omni.cb.save_settings(g_omni.cb.ctx);
                }
                omni_win32_apply_night_light(static_cast<uint32_t>(g_omni.qs_night));
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            /* Power Plan buttons (y=156..186) */
            if (my >= 156 && my <= 186) {
                if (mx >= 20 && mx < 130) { g_omni.qs_power_plan = 0; ShellExecuteW(nullptr, L"open", L"powercfg.exe", L"/setactive SCHEME_BALANCED", nullptr, SW_HIDE); }
                else if (mx >= 136 && mx < 246) { g_omni.qs_power_plan = 1; ShellExecuteW(nullptr, L"open", L"powercfg.exe", L"/setactive SCHEME_MIN", nullptr, SW_HIDE); }
                else if (mx >= 252 && mx < 362) { g_omni.qs_power_plan = 2; ShellExecuteW(nullptr, L"open", L"powercfg.exe", L"/setactive SCHEME_MAX", nullptr, SW_HIDE); }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            /* 1-Click Retro Era / Workspace Presets (2 rows: y=214..242 and y=248..276) */
            if (my >= 214 && my <= 276 && mx >= 20 && mx <= 362) {
                int col = (mx - 20) / 86;
                int row = (my >= 248) ? 1 : 0;
                int idx = row * 4 + col;
                if (idx >= 0 && idx < 8 && g_omni.cb.apply_preset) {
                    g_omni.cb.apply_preset(g_omni.cb.ctx, static_cast<WorkspacePreset>(idx));
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            /* Portable .uspack Backup / Restore (y=298..328) */
            if (my >= 298 && my <= 328) {
                if (mx >= 20 && mx < 186) omni_win32_execute_action("cmd:export");
                else if (mx >= 194 && mx <= 362) omni_win32_execute_action("cmd:import");
                return 0;
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{}; GetClientRect(hwnd, &rc);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);

            FillRect(mem, &rc, g_omni.br_bg);
            RECT bar{ 0, 0, rc.right, 4 };
            HBRUSH acc = CreateSolidBrush(RGB(56, 189, 248));
            FillRect(mem, &bar, acc); DeleteObject(acc);

            SetBkMode(mem, TRANSPARENT);
            SelectObject(mem, g_omni.font_main);
            SetTextColor(mem, RGB(240, 248, 255));
            RECT hr{ 20, 14, rc.right - 20, 36 };
            DrawTextW(mem, L"Quick Settings  &  Workspace Presets", -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            /* Volume slider */
            SelectObject(mem, g_omni.font_small);
            SetTextColor(mem, RGB(148, 210, 255));
            char vb[64]; std::snprintf(vb, sizeof(vb), "Master Volume: %d%%", g_omni.qs_volume);
            RECT vl{ 20, 40, 220, 56 }; DrawTextW(mem, u8_to_w(vb).c_str(), -1, &vl, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
            RECT vt{ 20, 62, 360, 74 }; fill_rounded(mem, vt, RGB(28, 38, 56), RGB(56, 74, 102), 6);
            RECT vf{ 20, 62, 20 + (340 * g_omni.qs_volume) / 100, 74 }; fill_rounded(mem, vf, RGB(56, 189, 248), RGB(125, 211, 252), 6);

            /* Night Light gamma slider */
            char nb[64]; std::snprintf(nb, sizeof(nb), "Night Light (Gamma Warmth): %d%%", g_omni.qs_night);
            RECT nl{ 20, 96, 280, 112 }; DrawTextW(mem, u8_to_w(nb).c_str(), -1, &nl, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
            RECT nt{ 20, 118, 360, 130 }; fill_rounded(mem, nt, RGB(28, 38, 56), RGB(56, 74, 102), 6);
            RECT nf{ 20, 118, 20 + (340 * g_omni.qs_night) / 100, 130 }; fill_rounded(mem, nf, RGB(245, 158, 11), RGB(253, 224, 71), 6);

            /* Power Plan Pills */
            const wchar_t* plabels[] = { L"Balanced", L"High Perf", L"Power Saver" };
            SetTextColor(mem, RGB(255, 255, 255));
            for (int i = 0; i < 3; ++i) {
                RECT pr{ 20 + i * 116, 156, 130 + i * 116, 186 };
                fill_rounded(mem, pr, (g_omni.qs_power_plan == i) ? RGB(37, 99, 235) : RGB(24, 34, 52), RGB(72, 102, 145), 6);
                DrawTextW(mem, plabels[i], -1, &pr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }

            /* 8 Workspace / Retro Era Presets */
            SetTextColor(mem, RGB(148, 210, 255));
            RECT pl{ 20, 194, 360, 210 };
            DrawTextW(mem, L"1-Click Retro Era & Workspace Modes:", -1, &pl, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
            const wchar_t* modes[] = { L"Work", L"Gaming", L"Win95", L"WinXP", L"Win7", L"Win8", L"Win11", L"Cyberpunk" };
            SetTextColor(mem, RGB(240, 248, 255));
            for (int i = 0; i < 8; ++i) {
                int r = i / 4, c = i % 4;
                RECT mr{ 20 + c * 86, 214 + r * 34, 100 + c * 86, 242 + r * 34 };
                bool act = g_omni.cb.settings &&
                    (g_omni.cb.settings->active_workspace_profile == workspace_preset_name(static_cast<WorkspacePreset>(i)));
                fill_rounded(mem, mr, act ? RGB(16, 185, 129) : RGB(24, 34, 52), act ? RGB(110, 231, 183) : RGB(56, 74, 102), 6);
                DrawTextW(mem, modes[i], -1, &mr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }

            /* .uspack Backup / Restore */
            RECT b_exp{ 20, 298, 186, 328 };
            RECT b_imp{ 194, 298, 362, 328 };
            fill_rounded(mem, b_exp, RGB(30, 58, 96), RGB(56, 189, 248), 6);
            fill_rounded(mem, b_imp, RGB(30, 58, 96), RGB(56, 189, 248), 6);
            DrawTextW(mem, L"Export .uspack ZIP", -1, &b_exp, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            DrawTextW(mem, L"Restore .uspack ZIP", -1, &b_imp, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            /* Live Network Footer */
            char netline[96];
            std::snprintf(netline, sizeof(netline), "Network: RX %.1f KB/s  |  TX %.1f KB/s  |  Ping ~%d ms",
                g_omni.net_rx_kbps, g_omni.net_tx_kbps, g_omni.net_ping_ms);
            SetTextColor(mem, RGB(148, 163, 184));
            RECT nr{ 20, 340, 362, 360 };
            DrawTextW(mem, u8_to_w(netline).c_str(), -1, &nr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_DESTROY: g_omni.hwnd_quickset = nullptr; return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * 9. PURE-WIN32 TASK VIEW & VIRTUAL DESKTOPS SWITCHER (Ctrl+Shift+Tab / -taskview)
 * ============================================================================ */

BOOL CALLBACK enum_tv_windows(HWND hwnd, LPARAM) {
    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return TRUE;
    wchar_t title[128] = {};
    if (GetWindowTextW(hwnd, title, 127) <= 0) return TRUE;
    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 63);
    if (wcsncmp(cls, L"UltraShell_", 11) == 0) return TRUE;
    if (g_omni.tv_cards.size() < 12) {
        g_omni.tv_cards.push_back({hwnd, w_to_u8(title), {}, {}});
    }
    return TRUE;
}

LRESULT CALLBACK taskview_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) { ShowWindow(hwnd, SW_HIDE); return 0; }
            return 0;
        case WM_LBUTTONUP: {
            int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
            /* Virtual Desktops strip at top (y=24..64) */
            if (my >= 24 && my <= 64 && g_omni.cb.get_desktop_count && g_omni.cb.switch_desktop) {
                uint32_t cnt = g_omni.cb.get_desktop_count(g_omni.cb.ctx);
                int x = 40;
                for (uint32_t i = 0; i < cnt; ++i) {
                    if (mx >= x && mx <= x + 130) {
                        g_omni.cb.switch_desktop(g_omni.cb.ctx, i);
                        ShowWindow(hwnd, SW_HIDE);
                        return 0;
                    }
                    x += 144;
                }
            }
            for (const auto& c : g_omni.tv_cards) {
                POINT pt{mx, my};
                if (PtInRect(&c.rc_close, pt)) {
                    PostMessageW(c.hwnd, WM_CLOSE, 0, 0);
                    ShowWindow(hwnd, SW_HIDE);
                    return 0;
                }
                if (PtInRect(&c.rc, pt)) {
                    ShowWindow(hwnd, SW_HIDE);
                    if (IsIconic(c.hwnd)) ShowWindow(c.hwnd, SW_RESTORE);
                    SetForegroundWindow(c.hwnd);
                    return 0;
                }
            }
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{}; GetClientRect(hwnd, &rc);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);

            HBRUSH bg = CreateSolidBrush(RGB(10, 15, 26));
            FillRect(mem, &rc, bg); DeleteObject(bg);
            SetBkMode(mem, TRANSPARENT);

            /* Top Virtual Desktops strip */
            uint32_t cnt = g_omni.cb.get_desktop_count ? g_omni.cb.get_desktop_count(g_omni.cb.ctx) : 4;
            uint32_t act = g_omni.cb.get_active_desktop ? g_omni.cb.get_active_desktop(g_omni.cb.ctx) : 0;
            int dx = 40;
            SelectObject(mem, g_omni.font_main);
            SetTextColor(mem, RGB(240, 248, 255));
            for (uint32_t i = 0; i < cnt; ++i) {
                RECT dr{ dx, 24, dx + 130, 64 };
                fill_rounded(mem, dr, (i == act) ? RGB(37, 99, 235) : RGB(24, 34, 52),
                    (i == act) ? RGB(125, 211, 252) : RGB(56, 74, 102), 8);
                std::string dn = g_omni.cb.get_desktop_name ? g_omni.cb.get_desktop_name(g_omni.cb.ctx, i) : ("Desktop " + std::to_string(i + 1));
                DrawTextW(mem, u8_to_w(dn).c_str(), -1, &dr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                dx += 144;
            }

            /* Window Cards Grid */
            int cols = std::max(1, static_cast<int>((rc.right - 80) / 280));
            for (size_t i = 0; i < g_omni.tv_cards.size(); ++i) {
                int r = static_cast<int>(i) / cols, c = static_cast<int>(i) % cols;
                int x = 40 + c * 280, y = 96 + r * 200;
                g_omni.tv_cards[i].rc = {x, y, x + 260, y + 180};
                g_omni.tv_cards[i].rc_close = {x + 232, y + 6, x + 254, y + 26};
                fill_rounded(mem, g_omni.tv_cards[i].rc, RGB(20, 30, 48), RGB(56, 189, 248), 10);

                RECT tr{ x + 12, y + 8, x + 226, y + 28 };
                SelectObject(mem, g_omni.font_small);
                SetTextColor(mem, RGB(236, 244, 255));
                DrawTextW(mem, u8_to_w(g_omni.tv_cards[i].title).c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                fill_rounded(mem, g_omni.tv_cards[i].rc_close, RGB(185, 28, 28), RGB(255, 200, 200), 4);
                DrawTextW(mem, L"x", -1, &g_omni.tv_cards[i].rc_close, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                /* Live thumbnail preview area */
                RECT pv{ x + 12, y + 36, x + 248, y + 168 };
                fill_rounded(mem, pv, RGB(12, 18, 30), RGB(40, 56, 82), 6);
                RECT wr{};
                if (GetWindowRect(g_omni.tv_cards[i].hwnd, &wr) && wr.right > wr.left && wr.bottom > wr.top) {
                    int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
                    HDC wdc = CreateCompatibleDC(hdc);
                    HBITMAP wbmp = CreateCompatibleBitmap(hdc, ww, wh);
                    HGDIOBJ ow = SelectObject(wdc, wbmp);
                    if (PrintWindow(g_omni.tv_cards[i].hwnd, wdc, 0)) {
                        SetStretchBltMode(mem, HALFTONE);
                        StretchBlt(mem, pv.left + 2, pv.top + 2, (pv.right - pv.left) - 4, (pv.bottom - pv.top) - 4,
                            wdc, 0, 0, ww, wh, SRCCOPY);
                    }
                    SelectObject(wdc, ow); DeleteObject(wbmp); DeleteDC(wdc);
                }
            }

            if (g_omni.tv_cards.empty()) {
                SelectObject(mem, g_omni.font_title);
                SetTextColor(mem, RGB(148, 163, 184));
                RECT er{ 40, 140, rc.right - 40, 200 };
                DrawTextW(mem, L"No open application windows on this Virtual Desktop (Click a Desktop above or press Esc)", -1, &er, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

/* ============================================================================
 * PUBLIC API
 * ============================================================================ */

void omni_win32_init(HINSTANCE hInst, HWND hwnd_host, const OmniHostCallbacks& cb) {
    g_omni.hInst = hInst;
    g_omni.hwnd_host = hwnd_host;
    g_omni.cb = cb;

    g_omni.font_title = CreateFontW(-17, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_omni.font_main  = CreateFontW(-14, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_omni.font_small = CreateFontW(-12, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_omni.font_mono  = CreateFontW(-12, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");
    g_omni.br_bg      = CreateSolidBrush(RGB(14, 20, 32));
    g_omni.br_surface = CreateSolidBrush(RGB(24, 34, 52));

    auto reg = [&](const wchar_t* cls, WNDPROC proc, UINT style = 0) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.lpfnWndProc = proc;
        wc.lpszClassName = cls;
        wc.style = style;
        RegisterClassExW(&wc);
    };
    reg(kClsPalette,  palette_wnd_proc,   CS_DROPSHADOW);
    reg(kClsStorage,  storage_wnd_proc);
    reg(kClsDupes,    dupes_wnd_proc);
    reg(kClsClip,     clip_wnd_proc,      CS_DROPSHADOW);
    reg(kClsKill,     ultrakill_wnd_proc);
    reg(kClsSnip,     snip_wnd_proc);
    reg(kClsPinSnip,  pinned_snip_wnd_proc);
    reg(kClsRename,   rename_wnd_proc);
    reg(kClsHosts,    hosts_wnd_proc);
    reg(kClsLanDrop,  landrop_wnd_proc);
    reg(kClsQuickSet, quickset_wnd_proc,  CS_DROPSHADOW);
    reg(kClsTaskView, taskview_wnd_proc);

    g_omni.clip_ini_path = cb.settings_path + ".clipboard";
    g_omni.clip_hist.load_ini(g_omni.clip_ini_path);

    /* Register dynamic clipboard listener (Vista+); XP falls back to 1s polling in tick() */
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (hUser) {
        auto pAdd = reinterpret_cast<PFN_AddClipListener>(
            reinterpret_cast<void*>(GetProcAddress(hUser, "AddClipboardFormatListener")));
        if (pAdd && pAdd(hwnd_host)) g_omni.clip_listener_ok = true;
    }

    /* Register global hotkeys */
    if (!cb.settings || cb.settings->powertoys_hotkeys) {
        RegisterHotKey(hwnd_host, HK_OMNI_PALETTE, MOD_ALT, VK_SPACE);
        RegisterHotKey(hwnd_host, HK_CLIPBOARD,    MOD_CONTROL | MOD_SHIFT, 'V');
        RegisterHotKey(hwnd_host, HK_ULTRAKILL,    MOD_CONTROL | MOD_SHIFT, 'K');
        RegisterHotKey(hwnd_host, HK_SNIP,         MOD_CONTROL | MOD_SHIFT, 'S');
        RegisterHotKey(hwnd_host, HK_TASKVIEW,     MOD_CONTROL | MOD_SHIFT, VK_TAB);
    }

    if (cb.settings && cb.settings->night_light_strength > 0) {
        g_omni.qs_night = static_cast<int>(cb.settings->night_light_strength);
        omni_win32_apply_night_light(cb.settings->night_light_strength);
    }
    omni_win32_trigger_weather_refresh();
}

void omni_win32_shutdown() {
    if (g_omni.hwnd_host) {
        for (int id : {HK_OMNI_PALETTE, HK_CLIPBOARD, HK_ULTRAKILL, HK_SNIP, HK_TASKVIEW}) {
            UnregisterHotKey(g_omni.hwnd_host, id);
        }
        if (g_omni.clip_listener_ok) {
            HMODULE hUser = GetModuleHandleW(L"user32.dll");
            if (hUser) {
                auto pRem = reinterpret_cast<PFN_RemClipListener>(
                    reinterpret_cast<void*>(GetProcAddress(hUser, "RemoveClipboardFormatListener")));
                if (pRem) pRem(g_omni.hwnd_host);
            }
        }
    }
    if (g_omni.qs_night > 0) omni_win32_apply_night_light(0);
    g_omni.clip_hist.save_ini(g_omni.clip_ini_path);
    icon_cache_shutdown_win32();
    for (HWND h : {g_omni.hwnd_palette, g_omni.hwnd_storage, g_omni.hwnd_dupes, g_omni.hwnd_clip,
                   g_omni.hwnd_kill, g_omni.hwnd_snip, g_omni.hwnd_rename, g_omni.hwnd_hosts,
                   g_omni.hwnd_landrop, g_omni.hwnd_quickset, g_omni.hwnd_taskview}) {
        if (h && IsWindow(h)) DestroyWindow(h);
    }
    if (g_omni.font_title) DeleteObject(g_omni.font_title);
    if (g_omni.font_main)  DeleteObject(g_omni.font_main);
    if (g_omni.font_small) DeleteObject(g_omni.font_small);
    if (g_omni.font_mono)  DeleteObject(g_omni.font_mono);
    if (g_omni.br_bg)      DeleteObject(g_omni.br_bg);
    if (g_omni.br_surface) DeleteObject(g_omni.br_surface);
}

bool omni_win32_handle_clipboard_update() {
    if (g_omni.cb.settings && !g_omni.cb.settings->clipboard_history_enabled) return false;
    std::string txt = read_utf8_clipboard();
    if (!txt.empty() && txt != g_omni.last_clip_text) {
        g_omni.last_clip_text = txt;
        g_omni.clip_hist.add_text(txt, GetTickCount());
        g_omni.clip_hist.save_ini(g_omni.clip_ini_path);
        if (g_omni.hwnd_clip && IsWindowVisible(g_omni.hwnd_clip)) {
            refresh_clip_view();
            InvalidateRect(g_omni.hwnd_clip, nullptr, FALSE);
        }
        return true;
    }
    return false;
}

void omni_win32_tick() {
    sample_network_rates();
    if (!g_omni.clip_listener_ok) omni_win32_handle_clipboard_update();
    if (g_omni.hwnd_quickset && IsWindowVisible(g_omni.hwnd_quickset)) {
        InvalidateRect(g_omni.hwnd_quickset, nullptr, FALSE);
    }
}

bool omni_win32_handle_hotkey(int hotkey_id) {
    if (hotkey_id == HK_OMNI_PALETTE) { omni_win32_toggle_palette(); return true; }
    if (hotkey_id == HK_CLIPBOARD)    { omni_win32_show_clipboard(); return true; }
    if (hotkey_id == HK_ULTRAKILL)    { omni_win32_show_ultrakill(); return true; }
    if (hotkey_id == HK_SNIP)         { omni_win32_start_snip_annotate(); return true; }
    if (hotkey_id == HK_TASKVIEW)     { omni_win32_show_task_view(); return true; }
    return false;
}

void omni_win32_toggle_palette(const char* initial_query) {
    if (!g_omni.hwnd_palette || !IsWindow(g_omni.hwnd_palette)) {
        int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
        int pw = 680, ph = 490;
        g_omni.hwnd_palette = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClsPalette, L"UltraShell Omni Launcher",
            WS_POPUP, (sw - pw) / 2, std::max(40, sh / 6), pw, ph, g_omni.hwnd_host, nullptr, g_omni.hInst, nullptr);
    }
    if (!initial_query && IsWindowVisible(g_omni.hwnd_palette)) {
        ShowWindow(g_omni.hwnd_palette, SW_HIDE);
        return;
    }
    std::string q = initial_query ? initial_query : "";
    SetWindowTextW(g_omni.hwnd_pal_edit, u8_to_w(q).c_str());
    rebuild_palette_rows(q);
    ShowWindow(g_omni.hwnd_palette, SW_SHOW);
    SetForegroundWindow(g_omni.hwnd_palette);
    SetFocus(g_omni.hwnd_pal_edit);
    SendMessageW(g_omni.hwnd_pal_edit, EM_SETSEL, static_cast<WPARAM>(q.size()), static_cast<LPARAM>(q.size()));
    InvalidateRect(g_omni.hwnd_palette, nullptr, FALSE);
}

void omni_win32_show_storage_radar(const char* root_prefix) {
    refresh_storage_radar(root_prefix ? root_prefix : "");
    if (!g_omni.hwnd_storage || !IsWindow(g_omni.hwnd_storage)) {
        g_omni.hwnd_storage = CreateWindowExW(0, kClsStorage, L"UltraShell v6.0 — Storage Radar ($MFT Disk Space Treemap)",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 836, 558,
            nullptr, nullptr, g_omni.hInst, nullptr);
    } else {
        ShowWindow(g_omni.hwnd_storage, SW_SHOW);
        SetForegroundWindow(g_omni.hwnd_storage);
        InvalidateRect(g_omni.hwnd_storage, nullptr, FALSE);
    }
}

void omni_win32_show_dupe_finder() {
    g_omni.dupes_hashed = false;
    if (g_omni.cb.mft_index) {
        g_omni.dupe_groups = find_duplicate_files(*g_omni.cb.mft_index, 1024, false, 60);
    }
    if (!g_omni.hwnd_dupes || !IsWindow(g_omni.hwnd_dupes)) {
        g_omni.hwnd_dupes = CreateWindowExW(0, kClsDupes, L"UltraShell v6.0 — Duplicate File & Ghost-Bloat Finder",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 690, 480,
            nullptr, nullptr, g_omni.hInst, nullptr);
    } else {
        ShowWindow(g_omni.hwnd_dupes, SW_SHOW);
        SetForegroundWindow(g_omni.hwnd_dupes);
        InvalidateRect(g_omni.hwnd_dupes, nullptr, FALSE);
    }
}

void omni_win32_show_clipboard() {
    omni_win32_handle_clipboard_update();
    refresh_clip_view();
    if (!g_omni.hwnd_clip || !IsWindow(g_omni.hwnd_clip)) {
        int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
        g_omni.hwnd_clip = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClsClip, L"UltraShell Clipboard History",
            WS_POPUP | WS_BORDER, (sw - 460) / 2, (sh - 460) / 2, 460, 460, g_omni.hwnd_host, nullptr, g_omni.hInst, nullptr);
    }
    ShowWindow(g_omni.hwnd_clip, SW_SHOW);
    SetForegroundWindow(g_omni.hwnd_clip);
    SetFocus(g_omni.hwnd_clip_edit);
    InvalidateRect(g_omni.hwnd_clip, nullptr, FALSE);
}

void omni_win32_show_ultrakill() {
    refresh_process_list();
    if (!g_omni.hwnd_kill || !IsWindow(g_omni.hwnd_kill)) {
        g_omni.hwnd_kill = CreateWindowExW(0, kClsKill, L"UltraShell v6.0 — UltraKill Process Radar (TrustedInstaller)",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 620, 490,
            nullptr, nullptr, g_omni.hInst, nullptr);
    } else {
        ShowWindow(g_omni.hwnd_kill, SW_SHOW);
        SetForegroundWindow(g_omni.hwnd_kill);
        InvalidateRect(g_omni.hwnd_kill, nullptr, FALSE);
    }
}

void omni_win32_start_snip_annotate() {
    if (g_omni.hwnd_snip && IsWindow(g_omni.hwnd_snip)) DestroyWindow(g_omni.hwnd_snip);
    g_omni.snip_w = GetSystemMetrics(SM_CXSCREEN);
    g_omni.snip_h = GetSystemMetrics(SM_CYSCREEN);
    HDC sdc = GetDC(nullptr);
    HDC mdc = CreateCompatibleDC(sdc);
    g_omni.snip_screen_bmp = CreateCompatibleBitmap(sdc, g_omni.snip_w, g_omni.snip_h);
    HGDIOBJ o = SelectObject(mdc, g_omni.snip_screen_bmp);
    BitBlt(mdc, 0, 0, g_omni.snip_w, g_omni.snip_h, sdc, 0, 0, SRCCOPY);
    SelectObject(mdc, o); DeleteDC(mdc); ReleaseDC(nullptr, sdc);

    g_omni.snip_dragging = false;
    g_omni.snip_has_sel = false;
    g_omni.snip_tool = 0;
    g_omni.snip_strokes.clear();
    g_omni.hwnd_snip = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClsSnip, L"UltraShell Snip",
        WS_POPUP | WS_VISIBLE, 0, 0, g_omni.snip_w, g_omni.snip_h, g_omni.hwnd_host, nullptr, g_omni.hInst, nullptr);
    SetForegroundWindow(g_omni.hwnd_snip);
}

void omni_win32_show_bulk_rename() {
    if (!g_omni.hwnd_rename || !IsWindow(g_omni.hwnd_rename)) {
        g_omni.hwnd_rename = CreateWindowExW(0, kClsRename, L"UltraShell v6.0 — PowerRename Bulk File Renamer",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 620, 365,
            nullptr, nullptr, g_omni.hInst, nullptr);
    } else {
        ShowWindow(g_omni.hwnd_rename, SW_SHOW);
        SetForegroundWindow(g_omni.hwnd_rename);
    }
}

void omni_win32_show_hosts_editor() {
    if (!g_omni.hwnd_hosts || !IsWindow(g_omni.hwnd_hosts)) {
        g_omni.hwnd_hosts = CreateWindowExW(0, kClsHosts, L"UltraShell v6.0 — Windows Hosts File Editor",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 588, 386,
            nullptr, nullptr, g_omni.hInst, nullptr);
    } else {
        ShowWindow(g_omni.hwnd_hosts, SW_SHOW);
        SetForegroundWindow(g_omni.hwnd_hosts);
    }
}

void omni_win32_show_landrop() {
    if (!g_omni.hwnd_landrop || !IsWindow(g_omni.hwnd_landrop)) {
        g_omni.hwnd_landrop = CreateWindowExW(0, kClsLanDrop, L"UltraShell v6.0 — LAN Local Drop",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 504, 160,
            nullptr, nullptr, g_omni.hInst, nullptr);
    } else {
        ShowWindow(g_omni.hwnd_landrop, SW_SHOW);
        SetForegroundWindow(g_omni.hwnd_landrop);
    }
}

void omni_win32_show_quick_settings() {
    sample_network_rates();
    if (!g_omni.hwnd_quickset || !IsWindow(g_omni.hwnd_quickset)) {
        int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
        int qw = 382, qh = 374;
        g_omni.hwnd_quickset = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClsQuickSet, L"UltraShell Quick Settings",
            WS_POPUP | WS_BORDER, sw - qw - 18, sh - qh - 58, qw, qh, g_omni.hwnd_host, nullptr, g_omni.hInst, nullptr);
    }
    if (IsWindowVisible(g_omni.hwnd_quickset)) {
        ShowWindow(g_omni.hwnd_quickset, SW_HIDE);
        return;
    }
    ShowWindow(g_omni.hwnd_quickset, SW_SHOW);
    SetForegroundWindow(g_omni.hwnd_quickset);
    InvalidateRect(g_omni.hwnd_quickset, nullptr, FALSE);
}

void omni_win32_show_task_view() {
    g_omni.tv_cards.clear();
    EnumWindows(enum_tv_windows, 0);
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    if (!g_omni.hwnd_taskview || !IsWindow(g_omni.hwnd_taskview)) {
        g_omni.hwnd_taskview = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClsTaskView, L"UltraShell Task View",
            WS_POPUP, 0, 0, sw, sh, g_omni.hwnd_host, nullptr, g_omni.hInst, nullptr);
    }
    ShowWindow(g_omni.hwnd_taskview, SW_SHOW);
    SetForegroundWindow(g_omni.hwnd_taskview);
    InvalidateRect(g_omni.hwnd_taskview, nullptr, FALSE);
}

bool omni_win32_apply_night_light(uint32_t strength) {
    if (strength > 100) strength = 100;
    WORD ramp[3][256];
    double s = static_cast<double>(strength) / 100.0;
    double g_mul = 1.0 - 0.18 * s;
    double b_mul = 1.0 - 0.42 * s;
    for (int i = 0; i < 256; ++i) {
        double base = static_cast<double>(i * 257);
        ramp[0][i] = static_cast<WORD>(std::min(65535.0, base));
        ramp[1][i] = static_cast<WORD>(std::min(65535.0, base * g_mul));
        ramp[2][i] = static_cast<WORD>(std::min(65535.0, base * b_mul));
    }
    HDC hdc = GetDC(nullptr);
    BOOL ok = hdc ? SetDeviceGammaRamp(hdc, ramp) : FALSE;
    if (hdc) ReleaseDC(nullptr, hdc);
    return ok != FALSE;
}

void omni_win32_execute_action(const std::string& action_id) {
    if (action_id.compare(0, 5, "copy:") == 0) {
        copy_utf8_clipboard(action_id.substr(5));
        notify_user("UltraShell Omni", ("Copied: " + action_id.substr(5)).c_str());
    } else if (action_id.compare(0, 4, "url:") == 0) {
        ShellExecuteW(nullptr, L"open", u8_to_w(action_id.substr(4)).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else if (action_id.compare(0, 7, "launch:") == 0) {
        if (g_omni.cb.launch_target) g_omni.cb.launch_target(g_omni.cb.ctx, action_id.substr(7).c_str(), false);
    } else if (action_id == "cmd:storage")       omni_win32_show_storage_radar("");
    else if (action_id == "cmd:dupes")           omni_win32_show_dupe_finder();
    else if (action_id == "cmd:clipboard")       omni_win32_show_clipboard();
    else if (action_id == "cmd:ultrakill")       omni_win32_show_ultrakill();
    else if (action_id == "cmd:snip")            omni_win32_start_snip_annotate();
    else if (action_id == "cmd:rename")          omni_win32_show_bulk_rename();
    else if (action_id == "cmd:hosts")           omni_win32_show_hosts_editor();
    else if (action_id == "cmd:landrop")         omni_win32_show_landrop();
    else if (action_id == "cmd:quicksettings")   omni_win32_show_quick_settings();
    else if (action_id == "cmd:taskview")        omni_win32_show_task_view();
    else if (action_id == "cmd:dashboard")       { if (g_omni.cb.open_dashboard) g_omni.cb.open_dashboard(g_omni.cb.ctx); }
    else if (action_id == "cmd:powertoys")       { if (g_omni.cb.open_powertoys) g_omni.cb.open_powertoys(g_omni.cb.ctx); }
    else if (action_id == "cmd:settings")        { if (g_omni.cb.open_settings)  g_omni.cb.open_settings(g_omni.cb.ctx); }
    else if (action_id == "cmd:flushdns")        ShellExecuteW(nullptr, L"open", L"ipconfig.exe", L"/flushdns", nullptr, SW_HIDE);
    else if (action_id == "cmd:restart_exp")     ShellExecuteW(nullptr, L"open", L"cmd.exe", L"/c taskkill /f /im explorer.exe & start explorer.exe", nullptr, SW_HIDE);
    else if (action_id == "cmd:power")           { if (g_omni.cb.launch_target) g_omni.cb.launch_target(g_omni.cb.ctx, "power:dialog", false); }
    else if (action_id == "cmd:uefi")            { if (g_omni.cb.launch_target) g_omni.cb.launch_target(g_omni.cb.ctx, "power:adv_uefi", false); }
    else if (action_id == "cmd:recovery")        { if (g_omni.cb.launch_target) g_omni.cb.launch_target(g_omni.cb.ctx, "power:adv_winre", false); }
    else if (action_id == "cmd:safemode")        { if (g_omni.cb.launch_target) g_omni.cb.launch_target(g_omni.cb.ctx, "power:adv_safemode", false); }
    else if (action_id == "cmd:emergency")       { if (g_omni.cb.launch_target) g_omni.cb.launch_target(g_omni.cb.ctx, "power:dialog", false); }
    else if (action_id == "cmd:lock")            LockWorkStation();
    else if (action_id == "cmd:sleep")           { if (g_omni.cb.launch_target) g_omni.cb.launch_target(g_omni.cb.ctx, "power:sleep", false); }
    else if (action_id == "cmd:export") {
        std::string dst;
        if (pick_uspack_file(g_omni.hwnd_host, true, dst)) {
            size_t n = 0;
            bool ok = export_ultrashell_config_pack(g_omni.cb.settings_path, dst, &n);
            notify_user("UltraShell Backup (.uspack)", ok ? "Exported portable config pack successfully!" : "Export failed.");
        }
    } else if (action_id == "cmd:import") {
        std::string src;
        if (pick_uspack_file(g_omni.hwnd_host, false, src)) {
            size_t n = 0;
            bool ok = import_ultrashell_config_pack(src, g_omni.cb.settings_path, &n);
            if (ok && g_omni.cb.reload_all) g_omni.cb.reload_all(g_omni.cb.ctx);
            notify_user("UltraShell Restore (.uspack)", ok ? "Restored config pack and reloaded settings!" : "Invalid .uspack archive.");
        }
    } else if (action_id.compare(0, 9, "cmd:mode:") == 0) {
        WorkspacePreset wp{};
        if (workspace_preset_from_str(action_id.substr(9), wp) && g_omni.cb.apply_preset) {
            g_omni.cb.apply_preset(g_omni.cb.ctx, wp);
        }
    }
}

void omni_win32_get_net_rates(double& rx_kbps, double& tx_kbps, int& ping_ms) {
    rx_kbps = g_omni.net_rx_kbps;
    tx_kbps = g_omni.net_tx_kbps;
    ping_ms = g_omni.net_ping_ms;
}

WeatherSnapshot omni_win32_get_weather_snapshot() {
    return g_omni.weather;
}

void omni_win32_trigger_weather_refresh() {
    if (g_omni.weather_fetching) return;
    g_omni.weather_fetching = true;
    HANDLE ht = CreateThread(nullptr, 0, weather_thread_proc, nullptr, 0, nullptr);
    if (ht) CloseHandle(ht);
}

bool omni_win32_dismiss_if_open() {
    for (HWND h : {g_omni.hwnd_snip, g_omni.hwnd_taskview, g_omni.hwnd_palette, g_omni.hwnd_quickset, g_omni.hwnd_clip}) {
        if (h && IsWindowVisible(h)) {
            if (h == g_omni.hwnd_snip) DestroyWindow(h);
            else ShowWindow(h, SW_HIDE);
            return true;
        }
    }
    return false;
}

} // namespace openshell
#endif
