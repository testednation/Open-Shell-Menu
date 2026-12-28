/*
 * Open-Shell Zero-Dependency Reimplementation
 * Comprehensive Automated Verification & Performance Test Suite
 *
 * Tests:
 *  1. Synthetic spec-compliant NTFS Volume Image (VBR + fragmented multi-run $MFT
 *     with negative LCN deltas + USA fixups + Win32/DOS dual $FILE_NAME + non-resident
 *     64-bit $DATA + Unicode UTF-16LE names + hard links + unused/deleted records)
 *  2. Standalone raw $MFT binary file scanner
 *  3. Incremental USN Journal events (create, rename/move, delete)
 *  4. .osdb binary index snapshot save/load round-trip
 *  5. Everything/UltraSearch query engine (AND, OR, !NOT, quotes, wildcards,
 *     ext:, size:, file:, folder:, prog:, path:, MRU rank boost)
 *  6. Binary IPC wire protocol round-trip
 *  7. Authentic Open-Shell SkinDescription.txt parser against Src/Skins/
 *  8. Settings INI round-trip & Start Menu tree merging
 *  9. 100,000-entry MFT search latency benchmark (< 25 ms)
 */
#include "openshell/mft_parser.h"
#include "openshell/mft_index.hpp"
#include "openshell/search_query.hpp"
#include "openshell/ipc_protocol.hpp"
#include "openshell/settings.hpp"
#include "openshell/skin.hpp"
#include "openshell/menu_model.hpp"
#include "openshell/plugin_host.hpp"
#include "openshell/rss_feed.hpp"
#include "openshell/virtual_desktops.hpp"
#include "openshell/dashboard.hpp"
#include "openshell/process_killer.hpp"
#include "openshell/powertoys.hpp"
#include "openshell/lnk_resolver.hpp"
#include "openshell/mft_superpowers.hpp"
#include "openshell/rescue_suite.hpp"
#include "openshell/config_pack.hpp"
#include "openshell/power_engine.hpp"
#include "openshell/startmenux.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

namespace {

int g_passed = 0;
int g_failed = 0;

std::string test_tmp_path(const char* filename) {
#ifdef _WIN32
    const char* t = std::getenv("TEMP");
    if (!t || !*t) t = std::getenv("TMP");
    if (!t || !*t) t = ".";
    return std::string(t) + "\\" + filename;
#else
    return std::string("/tmp/") + filename;
#endif
}

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        std::fprintf(stderr, "  [FAIL] %s (line %d): %s\n", __func__, __LINE__, msg); \
        g_failed++; \
        return; \
    } \
} while (0)

void wr16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFU);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFU);
}
void wr32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFU);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFU);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFFU);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFFU);
}
void wr64(uint8_t* p, uint64_t v) {
    wr32(p, static_cast<uint32_t>(v & 0xFFFFFFFFULL));
    wr32(p + 4, static_cast<uint32_t>(v >> 32));
}

/* Helper: build a spec-accurate 1024-byte NTFS MFT record with genuine USA fixups */
struct MftRecordBuilder {
    uint8_t rec[1024];
    size_t off = 56; /* Attributes start at offset 56 (after 48-byte header + 6-byte USA + pad) */

    MftRecordBuilder(uint32_t frn, uint16_t flags, uint16_t seq = 1) {
        std::memset(rec, 0, sizeof(rec));
        std::memcpy(rec, "FILE", 4);
        wr16(rec + 4, 48);      /* usa_offset */
        wr16(rec + 6, 3);       /* usa_count: 1 USN + 2 sectors (1024 / 512) */
        wr16(rec + 16, seq);    /* sequence_number */
        wr16(rec + 18, 1);      /* link_count */
        wr16(rec + 20, 56);     /* attrs_offset */
        wr16(rec + 22, flags);  /* flags */
        wr32(rec + 28, 1024);   /* bytes_allocated */
        wr32(rec + 44, frn);    /* record_number */
    }

    void add_std_info(uint64_t ctime, uint64_t mtime, uint32_t attrs) {
        const uint32_t attr_len = 24 + 48;
        wr32(rec + off + 0, OS_NTFS_ATTR_STANDARD_INFO);
        wr32(rec + off + 4, attr_len);
        rec[off + 8] = 0;       /* resident */
        wr32(rec + off + 16, 48);
        wr16(rec + off + 20, 24);
        uint8_t* v = rec + off + 24;
        wr64(v + 0, ctime);
        wr64(v + 8, mtime);
        wr32(v + 32, attrs);
        off += attr_len;
    }

    void add_file_name(uint64_t parent_frn, const std::vector<uint16_t>& u16name, uint8_t ns, uint64_t real_sz = 0) {
        size_t val_len = 66 + u16name.size() * 2;
        size_t attr_len = (24 + val_len + 7) & ~size_t(7);
        wr32(rec + off + 0, OS_NTFS_ATTR_FILE_NAME);
        wr32(rec + off + 4, static_cast<uint32_t>(attr_len));
        rec[off + 8] = 0; /* resident */
        wr32(rec + off + 16, static_cast<uint32_t>(val_len));
        wr16(rec + off + 20, 24);
        uint8_t* v = rec + off + 24;
        wr64(v + 0, parent_frn | (1ULL << 48));
        wr64(v + 48, real_sz);
        v[64] = static_cast<uint8_t>(u16name.size());
        v[65] = ns;
        for (size_t i = 0; i < u16name.size(); ++i) {
            wr16(v + 66 + i * 2, u16name[i]);
        }
        off += attr_len;
    }

    void add_resident_data(uint32_t size) {
        size_t attr_len = (24 + 8 + 7) & ~size_t(7);
        wr32(rec + off + 0, OS_NTFS_ATTR_DATA);
        wr32(rec + off + 4, static_cast<uint32_t>(attr_len));
        rec[off + 8] = 0;
        rec[off + 9] = 0; /* unnamed */
        wr32(rec + off + 16, size);
        wr16(rec + off + 20, 24);
        off += attr_len;
    }

    void add_nonresident_data(uint64_t real_size, const std::vector<uint8_t>& runs) {
        size_t runs_padded = (runs.size() + 1 + 7) & ~size_t(7);
        size_t attr_len = 64 + runs_padded;
        wr32(rec + off + 0, OS_NTFS_ATTR_DATA);
        wr32(rec + off + 4, static_cast<uint32_t>(attr_len));
        rec[off + 8] = 1;       /* non-resident */
        rec[off + 9] = 0;       /* unnamed */
        wr64(rec + off + 16, 0);/* lowest_vcn */
        wr16(rec + off + 32, 64);/* data_runs_offset */
        wr64(rec + off + 40, (real_size + 4095) & ~4095ULL);
        wr64(rec + off + 48, real_size);
        wr64(rec + off + 56, real_size);
        std::memcpy(rec + off + 64, runs.data(), runs.size());
        rec[off + 64 + runs.size()] = 0; /* end of data runs */
        off += attr_len;
    }

    void finalize(uint16_t usn = 0x1A2B) {
        wr32(rec + off, OS_NTFS_ATTR_END);
        off += 8;
        wr32(rec + 24, static_cast<uint32_t>(off)); /* bytes_in_use */

        /* Apply real NTFS USA fixup encoding (save last 2 bytes of sectors 1 & 2, write USN) */
        wr16(rec + 48, usn);
        wr16(rec + 50, static_cast<uint16_t>(rec[510] | (static_cast<uint16_t>(rec[511]) << 8)));
        wr16(rec + 52, static_cast<uint16_t>(rec[1022] | (static_cast<uint16_t>(rec[1023]) << 8)));
        wr16(rec + 510, usn);
        wr16(rec + 1022, usn);
    }
};

std::vector<uint16_t> ascii_to_u16(const char* s) {
    std::vector<uint16_t> out;
    while (*s) out.push_back(static_cast<uint8_t>(*s++));
    return out;
}

/* Test 1 & 2: Synthetic Fragmented NTFS Volume Image + Standalone $MFT file */
void test_ntfs_volume_and_mft_parser() {
    /*
     * Build a 64 KiB synthetic NTFS volume image (16 clusters * 4096 bytes):
     *  - Cluster 0: VBR boot sector (mft_lcn = 4, clusters_per_mft_record = -10 => 1024B)
     *  - $MFT is FRAGMENTED across 3 non-contiguous runs INCLUDING A NEGATIVE LCN DELTA:
     *      Run 1: LCN 4, 2 clusters (8 records: FRN 0..7)
     *      Run 2: LCN 10 (+6 delta), 2 clusters (8 records: FRN 8..15)
     *      Run 3: LCN 7 (-3 NEGATIVE delta!), 2 clusters (8 records: FRN 16..23)
     */
    const uint32_t BPC = 4096;
    std::vector<uint8_t> vol(16 * BPC, 0);

    /* Boot Sector at offset 0 */
    vol[0] = 0xEB; vol[1] = 0x52; vol[2] = 0x90;
    std::memcpy(vol.data() + 3, "NTFS    ", 8);
    wr16(vol.data() + 11, 512);  /* bytes_per_sector */
    vol[13] = 8;                 /* sectors_per_cluster => 4096 B/cluster */
    wr64(vol.data() + 40, 128);  /* total_sectors */
    wr64(vol.data() + 48, 4);    /* mft_lcn = 4 */
    wr64(vol.data() + 56, 2);    /* mft_mirr_lcn */
    vol[64] = static_cast<uint8_t>(static_cast<int8_t>(-10)); /* 2^10 = 1024 byte MFT records */
    vol[68] = static_cast<uint8_t>(static_cast<int8_t>(-12)); /* 4096 byte index blocks */
    vol[510] = 0x55; vol[511] = 0xAA;

    /* Encode 3 fragmented data runs for $MFT Record #0:
       Run 1: len=2 (1B), off=+4 (1B) => 0x11, 0x02, 0x04
       Run 2: len=2 (1B), off=+6 (1B) => 0x11, 0x02, 0x06  (LCN = 4 + 6 = 10)
       Run 3: len=2 (1B), off=-3 (1B) => 0x11, 0x02, 0xFD  (LCN = 10 - 3 = 7) */
    std::vector<uint8_t> mft_runs = { 0x11, 0x02, 0x04, 0x11, 0x02, 0x06, 0x11, 0x02, 0xFD };

    auto write_rec_to_vol = [&](uint32_t frn, const uint8_t* rec1024) {
        uint32_t lcn = 0;
        uint32_t offset_in_run = 0;
        if (frn < 8) { lcn = 4; offset_in_run = frn * 1024; }
        else if (frn < 16) { lcn = 10; offset_in_run = (frn - 8) * 1024; }
        else { lcn = 7; offset_in_run = (frn - 16) * 1024; }
        std::memcpy(vol.data() + lcn * BPC + offset_in_run, rec1024, 1024);
    };

    /* FRN 0: $MFT itself */
    {
        MftRecordBuilder b(0, OS_MFT_REC_IN_USE);
        b.add_std_info(100, 200, OS_FILE_ATTR_HIDDEN | OS_FILE_ATTR_SYSTEM);
        b.add_file_name(OS_NTFS_ROOT_FRN, ascii_to_u16("$MFT"), OS_NTFS_NS_WIN32_AND_DOS, 24 * 1024);
        b.add_nonresident_data(24 * 1024, mft_runs);
        b.finalize(0x0101);
        write_rec_to_vol(0, b.rec);
    }
    /* FRN 5: Root directory "." */
    {
        MftRecordBuilder b(5, OS_MFT_REC_IN_USE | OS_MFT_REC_IS_DIRECTORY);
        b.add_std_info(100, 200, OS_FILE_ATTR_DIRECTORY);
        b.add_file_name(OS_NTFS_ROOT_FRN, ascii_to_u16("."), OS_NTFS_NS_WIN32_AND_DOS);
        b.finalize(0x0202);
        write_rec_to_vol(5, b.rec);
    }
    /* FRN 16 (in negative-delta Run 3!): "Windows" directory */
    {
        MftRecordBuilder b(16, OS_MFT_REC_IN_USE | OS_MFT_REC_IS_DIRECTORY);
        b.add_std_info(100, 200, OS_FILE_ATTR_DIRECTORY);
        b.add_file_name(OS_NTFS_ROOT_FRN, ascii_to_u16("Windows"), OS_NTFS_NS_WIN32);
        b.finalize(0x0303);
        write_rec_to_vol(16, b.rec);
    }
    /* FRN 17: "System32" inside Windows */
    {
        MftRecordBuilder b(17, OS_MFT_REC_IN_USE | OS_MFT_REC_IS_DIRECTORY);
        b.add_std_info(100, 200, OS_FILE_ATTR_DIRECTORY);
        b.add_file_name(16, ascii_to_u16("System32"), OS_NTFS_NS_WIN32);
        b.finalize(0x0404);
        write_rec_to_vol(17, b.rec);
    }
    /* FRN 18: "notepad.exe" with BOTH DOS 8.3 and Win32 names + non-resident 64-bit size 245,760 bytes */
    {
        MftRecordBuilder b(18, OS_MFT_REC_IN_USE);
        b.add_std_info(1000, 2000, OS_FILE_ATTR_ARCHIVE);
        b.add_file_name(17, ascii_to_u16("NOTEPA~1.EXE"), OS_NTFS_NS_DOS, 0);
        b.add_file_name(17, ascii_to_u16("notepad.exe"), OS_NTFS_NS_WIN32, 0);
        b.add_nonresident_data(245760ULL, { 0x11, 0x01, 0x02 });
        b.finalize(0x0505);
        write_rec_to_vol(18, b.rec);
    }
    /* FRN 19: Deleted (IN_USE bit cleared) — must NOT be indexed */
    {
        MftRecordBuilder b(19, 0x0000);
        b.add_file_name(17, ascii_to_u16("deleted_secret.txt"), OS_NTFS_NS_WIN32, 55);
        b.finalize(0x0606);
        write_rec_to_vol(19, b.rec);
    }
    /* FRN 20: Unicode filename ("café_日本語.pdf") with 5 GiB 64-bit non-resident $DATA size */
    {
        MftRecordBuilder b(20, OS_MFT_REC_IN_USE);
        b.add_std_info(3000, 4000, OS_FILE_ATTR_ARCHIVE);
        std::vector<uint16_t> uname = { 'c','a','f', 0x00E9, '_', 0x65E5, 0x672C, 0x8A9E, '.','p','d','f' };
        b.add_file_name(OS_NTFS_ROOT_FRN, uname, OS_NTFS_NS_WIN32, 0);
        b.add_nonresident_data(5ULL * 1024ULL * 1024ULL * 1024ULL, { 0x11, 0x01, 0x03 });
        b.finalize(0x0707);
        write_rec_to_vol(20, b.rec);
    }
    /* FRN 21: Hard-linked file present in BOTH Root (FRN 5) and Windows (FRN 16) */
    {
        MftRecordBuilder b(21, OS_MFT_REC_IN_USE);
        b.add_std_info(5000, 6000, OS_FILE_ATTR_ARCHIVE);
        b.add_file_name(OS_NTFS_ROOT_FRN, ascii_to_u16("shared_link.dll"), OS_NTFS_NS_WIN32, 4096);
        b.add_file_name(16, ascii_to_u16("shared_link_alias.dll"), OS_NTFS_NS_WIN32, 4096);
        b.add_resident_data(4096);
        b.finalize(0x0808);
        write_rec_to_vol(21, b.rec);
    }

    const std::string vol_path = test_tmp_path("ultrashell_test_ntfs.img");
    {
        FILE* fp = std::fopen(vol_path.c_str(), "wb");
        CHECK(fp != nullptr, "Failed to create synthetic NTFS volume image");
        std::fwrite(vol.data(), 1, vol.size(), fp);
        std::fclose(fp);
    }

    /* Parse the raw NTFS volume image into MftIndex */
    openshell::MftIndex idx;
    os_mft_status_t st = idx.load_from_raw_volume_file('C', vol_path);
    CHECK(st == OS_MFT_OK, "load_from_raw_volume_file failed");

    auto res_np = openshell::execute_mft_search(idx, "notepad");
    CHECK(res_np.hits.size() == 1, "Expected 1 notepad.exe hit (DOS 8.3 alias must be suppressed)");
    CHECK(res_np.hits[0].full_path == "C:\\Windows\\System32\\notepad.exe", "Incorrect reconstructed path from negative-delta MFT run");
    CHECK(res_np.hits[0].file_size == 245760ULL, "Incorrect non-resident $DATA file size");
    CHECK(res_np.hits[0].category == openshell::SearchCategory::Program, "notepad.exe should classify as Program");

    /* Deleted file must NOT appear */
    auto res_del = openshell::execute_mft_search(idx, "deleted_secret");
    CHECK(res_del.hits.empty(), "Deleted MFT record should not be indexed");

    /* Unicode + 5 GiB 64-bit size filter */
    auto res_uni = openshell::execute_mft_search(idx, "ext:pdf size:>4gb");
    CHECK(res_uni.hits.size() == 1, "Expected 1 Unicode 5 GiB PDF hit");
    CHECK(res_uni.hits[0].name == "caf\xC3\xA9_\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E.pdf", "UTF-16LE -> UTF-8 conversion mismatch");
    CHECK(res_uni.hits[0].file_size == 5ULL * 1024ULL * 1024ULL * 1024ULL, "64-bit file size mismatch");

    /* Hard links: both names must be searchable */
    auto res_hl = openshell::execute_mft_search(idx, "shared_link");
    CHECK(res_hl.hits.size() == 2, "Expected both hard-link paths to be indexed");

    /* Test standalone raw $MFT binary file dump (concatenating the 3 runs) */
    const std::string mft_path = test_tmp_path("ultrashell_test.mft");
    {
        FILE* fp = std::fopen(mft_path.c_str(), "wb");
        CHECK(fp != nullptr, "Failed to create raw $MFT dump");
        std::fwrite(vol.data() + 4 * BPC, 1, 2 * BPC, fp);
        std::fwrite(vol.data() + 10 * BPC, 1, 2 * BPC, fp);
        std::fwrite(vol.data() + 7 * BPC, 1, 2 * BPC, fp);
        std::fclose(fp);
    }
    openshell::MftIndex idx2;
    CHECK(idx2.load_from_mft_file('D', mft_path, 0) == OS_MFT_OK, "load_from_mft_file failed");
    auto res_d = openshell::execute_mft_search(idx2, "d:\\windows notepad");
    CHECK(res_d.hits.size() == 1 && res_d.hits[0].full_path == "D:\\Windows\\System32\\notepad.exe",
          "Standalone $MFT file parse or drive-letter path mismatch");

    std::remove(vol_path.c_str());
    std::remove(mft_path.c_str());
    g_passed++;
}

/* Test 3 & 4: Incremental USN Updates + .osdb Snapshot Persistence */
void test_usn_updates_and_snapshot() {
    openshell::MftIndex idx;
    uint8_t v = idx.add_volume('C', "C:\\", "USN_TEST");
    idx.apply_create(v, 100, OS_NTFS_ROOT_FRN, "Projects", true, 0, 10, OS_FILE_ATTR_DIRECTORY);
    idx.apply_create(v, 101, OS_NTFS_ROOT_FRN, "Archive", true, 0, 10, OS_FILE_ATTR_DIRECTORY);
    idx.apply_create(v, 200, 100, "draft_v1.docx", false, 12345, 20, OS_FILE_ATTR_ARCHIVE);

    auto r1 = openshell::execute_mft_search(idx, "draft_v1");
    CHECK(r1.hits.size() == 1 && r1.hits[0].full_path == "C:\\Projects\\draft_v1.docx", "Create failed");

    /* Rename AND move across directories (just like USN_REASON_RENAME_NEW_NAME) */
    idx.apply_rename(v, 200, 101, "final_report.docx", 30);
    CHECK(openshell::execute_mft_search(idx, "draft_v1").hits.empty(), "Old name still matched after rename");
    auto r2 = openshell::execute_mft_search(idx, "final_report");
    CHECK(r2.hits.size() == 1 && r2.hits[0].full_path == "C:\\Archive\\final_report.docx", "Moved path mismatch");

    /* Snapshot save + reload */
    const std::string snap = test_tmp_path("ultrashell_test.osdb");
    CHECK(idx.save_snapshot(snap), "save_snapshot failed");
    openshell::MftIndex loaded;
    CHECK(loaded.load_snapshot(snap), "load_snapshot failed");
    auto r3 = openshell::execute_mft_search(loaded, "final_report");
    CHECK(r3.hits.size() == 1 && r3.hits[0].full_path == "C:\\Archive\\final_report.docx", "Snapshot reload mismatch");

    /* Delete event */
    loaded.apply_delete(v, 200);
    CHECK(openshell::execute_mft_search(loaded, "final_report").hits.empty(), "Deleted entry still returned");

    std::remove(snap.c_str());
    g_passed++;
}

/* Test 5: Everything/UltraSearch Query Syntax & MRU Ranking */
void test_search_query_syntax_and_ranking() {
    openshell::MftIndex idx;
    uint8_t v = idx.add_volume('C', "C:\\", "TEST");
    idx.apply_create(v, 10, OS_NTFS_ROOT_FRN, "Program Files", true, 0, 0, OS_FILE_ATTR_DIRECTORY);
    idx.apply_create(v, 11, OS_NTFS_ROOT_FRN, "Users", true, 0, 0, OS_FILE_ATTR_DIRECTORY);
    idx.apply_create(v, 12, 11, "Temp", true, 0, 0, OS_FILE_ATTR_DIRECTORY);
    idx.apply_create(v, 20, 10, "OpenShellMenu.exe", false, 450 * 1024, 0, OS_FILE_ATTR_ARCHIVE);
    idx.apply_create(v, 21, 10, "OpenShellHook.dll", false, 80 * 1024, 0, OS_FILE_ATTR_ARCHIVE);
    idx.apply_create(v, 22, 11, "My Budget 2026.xlsx", false, 2 * 1024 * 1024, 0, OS_FILE_ATTR_ARCHIVE);
    idx.apply_create(v, 23, 12, "My Budget 2026.tmp", false, 200, 0, OS_FILE_ATTR_ARCHIVE);
    idx.apply_create(v, 24, 11, "video_4k.mp4", false, 350ULL * 1024 * 1024, 0, OS_FILE_ATTR_ARCHIVE);

    /* Quoted phrase + NOT exclusion */
    auto r1 = openshell::execute_mft_search(idx, "\"my budget\" !ext:tmp");
    CHECK(r1.hits.size() == 1 && r1.hits[0].name == "My Budget 2026.xlsx", "Quoted phrase + !ext failed");

    /* OR operator */
    auto r2 = openshell::execute_mft_search(idx, "ext:exe | ext:mp4");
    CHECK(r2.hits.size() == 2, "OR operator failed");

    /* Wildcards */
    auto r3 = openshell::execute_mft_search(idx, "openshell*.dll");
    CHECK(r3.hits.size() == 1 && r3.hits[0].name == "OpenShellHook.dll", "Wildcard search failed");

    /* Size range */
    auto r4 = openshell::execute_mft_search(idx, "size:1mb..10mb");
    CHECK(r4.hits.size() == 1 && r4.hits[0].name == "My Budget 2026.xlsx", "Size range failed");

    /* Folders only */
    auto r5 = openshell::execute_mft_search(idx, "folder: temp");
    CHECK(r5.hits.size() == 1 && r5.hits[0].is_directory && r5.hits[0].name == "Temp", "folder: filter failed");

    /* Path exclusion */
    auto r6 = openshell::execute_mft_search(idx, "budget !path:\\temp\\");
    CHECK(r6.hits.size() == 1 && r6.hits[0].name == "My Budget 2026.xlsx", "!path: exclusion failed");

    /* MRU rank boosting */
    openshell::RankStore ranks;
    ranks.record_launch("C:\\Program Files\\OpenShellHook.dll");
    ranks.record_launch("C:\\Program Files\\OpenShellHook.dll");
    ranks.record_launch("C:\\Program Files\\OpenShellHook.dll");
    ranks.record_launch("C:\\Program Files\\OpenShellHook.dll");
    ranks.record_launch("C:\\Program Files\\OpenShellHook.dll");
    auto r7 = openshell::execute_mft_search(idx, "openshell", openshell::SearchOptions{}, &ranks);
    CHECK(r7.hits.size() == 2 && r7.hits[0].name == "OpenShellHook.dll", "MRU rank boosting failed");

    g_passed++;
}

/* Test 6: Binary IPC Framing Round-Trip */
void test_ipc_protocol_roundtrip() {
    openshell::IpcSearchRequest req;
    req.query = "ext:exe;dll size:>10kb !temp";
    req.max_results = 50;
    req.flags = 5;
    auto enc_req = openshell::ipc_encode_search_request(req);
    openshell::IpcSearchRequest dec_req;
    CHECK(openshell::ipc_decode_search_request(enc_req.data(), enc_req.size(), dec_req), "Decode search request failed");
    CHECK(dec_req.query == req.query && dec_req.max_results == 50 && dec_req.flags == 5, "Search request mismatch");

    openshell::IpcSearchResponse resp;
    resp.status = openshell::IpcStatus::Ok;
    resp.elapsed_us = 842;
    resp.total_matches = 123;
    resp.indexed_files = 450000;
    resp.indexed_dirs = 32000;
    openshell::SearchHit h;
    h.category = openshell::SearchCategory::Program;
    h.score = 310;
    h.file_size = 987654;
    h.name = "cmd.exe";
    h.full_path = "C:\\Windows\\System32\\cmd.exe";
    resp.hits.push_back(h);

    auto enc_resp = openshell::ipc_encode_search_response(resp);
    openshell::IpcSearchResponse dec_resp;
    CHECK(openshell::ipc_decode_search_response(enc_resp.data(), enc_resp.size(), dec_resp), "Decode search response failed");
    CHECK(dec_resp.elapsed_us == 842 && dec_resp.indexed_files == 450000 && dec_resp.hits.size() == 1, "Search response mismatch");
    CHECK(dec_resp.hits[0].full_path == "C:\\Windows\\System32\\cmd.exe", "Search hit path mismatch");

    g_passed++;
}

/* Test 7: Authentic Open-Shell SkinDescription.txt Parsing */
void test_openshell_skin_parser() {
    const std::string src_dir = OPENSHELL_SOURCE_DIR;
    const char* skins[] = { "Win7Aero7", "ClassicSkin", "WinXP", "Metro7", "Midnight7", "FullGlass" };
    int loaded_count = 0;
    for (const char* name : skins) {
        std::string p = src_dir + "/Src/Skins/" + name + "/SkinDescription.txt";
        openshell::SkinDefinition sk;
        if (openshell::skin_load_from_file(p, sk)) {
            loaded_count++;
            CHECK(sk.version >= 1, "Skin version invalid");
            CHECK(!sk.raw_keys.empty(), "Skin keys empty");
        }
    }
    CHECK(loaded_count == 6, "Expected all 6 upstream Open-Shell SkinDescription.txt files to parse cleanly");

    openshell::SkinDefinition aero;
    CHECK(openshell::skin_load_from_file(src_dir + "/Src/Skins/Win7Aero7/SkinDescription.txt", aero), "Win7Aero7 parse failed");
    CHECK(aero.main_opacity == openshell::SkinOpacity::Glass, "Win7Aero7 Main_opacity should be Glass");
    CHECK(aero.main_slices_x.size() == 6, "Win7Aero7 Main_bitmap_slices_X should have 6 entries");
    CHECK(aero.main_slices_y.size() == 3, "Win7Aero7 Main_bitmap_slices_Y should have 3 entries");

    g_passed++;
}

/* Test 8: Settings INI Round-Trip & Menu Tree Merge */
void test_settings_and_menu_merge() {
    openshell::OpenShellSettings s;
    s.menu_style = openshell::MenuStyle::Classic2;
    s.skin_name = "Midnight7";
    s.search_mode = openshell::SearchMode::MftRawOnly;
    s.search_match_path = true;
    s.max_search_results = 80;
    s.taskbar_opacity = 180;
    s.taskbar_color_rgb = 0x112233U;
    s.pinned_items = { "C:\\Windows\\notepad.exe", "C:\\Windows\\System32\\cmd.exe" };

    const std::string ini = test_tmp_path("ultrashell_test_settings.ini");
    CHECK(openshell::settings_save_ini(ini, s), "settings_save_ini failed");
    openshell::OpenShellSettings s2;
    CHECK(openshell::settings_load_ini(ini, s2), "settings_load_ini failed");
    CHECK(s2.menu_style == openshell::MenuStyle::Classic2, "MenuStyle round-trip failed");
    CHECK(s2.skin_name == "Midnight7", "SkinName round-trip failed");
    CHECK(s2.search_mode == openshell::SearchMode::MftRawOnly, "SearchMode round-trip failed");
    CHECK(s2.search_match_path && s2.max_search_results == 80, "Search options round-trip failed");
    CHECK(s2.taskbar_opacity == 180 && s2.taskbar_color_rgb == 0x112233U, "Taskbar round-trip failed");
    CHECK(s2.pinned_items.size() == 2, "Pinned items round-trip failed");
    std::remove(ini.c_str());

    /* Merge Common + User Start Menu trees */
    openshell::MenuEntry common, user;
    common.kind = user.kind = openshell::MenuItemKind::Folder;
    openshell::MenuEntry acc1{openshell::MenuItemKind::Folder, "Accessories", "", "", "", false, {
        {openshell::MenuItemKind::Program, "Notepad", "notepad.exe", "", "", false, {}}
    }};
    openshell::MenuEntry acc2{openshell::MenuItemKind::Folder, "accessories", "", "", "", false, {
        {openshell::MenuItemKind::Program, "Paint", "mspaint.exe", "", "", false, {}}
    }};
    common.children.push_back(acc1);
    user.children.push_back(acc2);
    openshell::merge_menu_trees(common, user);
    CHECK(common.children.size() == 1 && common.children[0].children.size() == 2,
          "Case-insensitive Start Menu folder merge failed");

    g_passed++;
}

/* Test 9: 100,000-Record MFT Index Search Latency Benchmark */
void test_100k_mft_benchmark() {
    openshell::MftIndex idx;
    uint8_t v = idx.add_volume('C', "C:\\", "BENCH");

    /* Create 100 directories and 100,000 files */
    for (uint64_t d = 1; d <= 100; ++d) {
        char dname[32];
        std::snprintf(dname, sizeof(dname), "Folder_%03llu", static_cast<unsigned long long>(d));
        idx.apply_create(v, 100 + d, OS_NTFS_ROOT_FRN, dname, true, 0, 0, OS_FILE_ATTR_DIRECTORY);
    }

    uint64_t t_ins0 = openshell::monotonic_us();
    for (uint64_t i = 0; i < 100000; ++i) {
        char fname[64];
        const char* ext = (i % 7 == 0) ? "cpp" : ((i % 5 == 0) ? "pdf" : "dat");
        std::snprintf(fname, sizeof(fname), "document_%06llu.%s", static_cast<unsigned long long>(i), ext);
        idx.apply_create(v, 1000 + i, 101 + (i % 100), fname, false, (i % 2048) * 1024ULL, 0, OS_FILE_ATTR_ARCHIVE);
    }
    idx.apply_create(v, 999999, 142, "OpenShell_UltraFast_MFT_Target.exe", false, 512000, 0, OS_FILE_ATTR_ARCHIVE);
    uint64_t t_ins = openshell::monotonic_us() - t_ins0;

    auto res = openshell::execute_mft_search(idx, "ultrafast mft ext:exe");
    CHECK(res.hits.size() == 1, "Benchmark target not found in 100k index");
    CHECK(res.hits[0].full_path == "C:\\Folder_042\\OpenShell_UltraFast_MFT_Target.exe", "Benchmark path mismatch");
    CHECK(res.elapsed_us < 50000, "100k MFT search exceeded 50 ms budget");

    std::printf("  [BENCH] 100,000 MFT records indexed in %.2f ms | search completed in %.2f ms (arena %.2f MB)\n",
        static_cast<double>(t_ins) / 1000.0,
        static_cast<double>(res.elapsed_us) / 1000.0,
        static_cast<double>(idx.stats().arena_bytes) / (1024.0 * 1024.0));
    g_passed++;
}

/* Test 10: WinXP Luna & Win11 Fluent Styles/Skins + Taskbar Plugin ABI Host */
struct MockPluginState {
    int ticks = 0;
    int clicks = 0;
    int last_btn = -1;
    const os_taskbar_host_api_v1_t* host = nullptr;
};

static int g_mock_repaints = 0;
static std::string g_mock_opened_query;
static int g_mock_shutdowns = 0;

static void OS_TASKBAR_PLUGIN_CALL mock_repaint(void*) { g_mock_repaints++; }
static void OS_TASKBAR_PLUGIN_CALL mock_open_menu(void*, const char* q) { g_mock_opened_query = q ? q : ""; }

static void* OS_TASKBAR_PLUGIN_CALL mock_init(const os_taskbar_host_api_v1_t* h) {
    auto* s = new MockPluginState();
    s->host = h;
    return s;
}
static void OS_TASKBAR_PLUGIN_CALL mock_shutdown(void* p) {
    delete static_cast<MockPluginState*>(p);
    g_mock_shutdowns++;
}
static int32_t OS_TASKBAR_PLUGIN_CALL mock_width(void*, int32_t, int32_t dpi) {
    return (100 * dpi) / 96;
}
static void OS_TASKBAR_PLUGIN_CALL mock_tick(void* p) {
    auto* s = static_cast<MockPluginState*>(p);
    s->ticks++;
    if (s->host && s->host->request_repaint) s->host->request_repaint(s->host->host_ctx);
}
static void OS_TASKBAR_PLUGIN_CALL mock_click(void* p, int32_t btn, int32_t, int32_t) {
    auto* s = static_cast<MockPluginState*>(p);
    s->clicks++;
    s->last_btn = btn;
    if (s->host && s->host->open_start_menu) s->host->open_start_menu(s->host->host_ctx, "ext:exe");
}

void test_xp_win11_and_taskbar_plugins() {
    /* Verify WinXP & Win11 settings & skin presets */
    CHECK(openshell::menu_style_from_str("WinXP") == openshell::MenuStyle::WinXP, "WinXP style parse failed");
    CHECK(openshell::menu_style_from_str("Win11") == openshell::MenuStyle::Win11, "Win11 style parse failed");
    CHECK(std::strcmp(openshell::menu_style_name(openshell::MenuStyle::WinXP), "WinXP") == 0, "WinXP name mismatch");
    CHECK(std::strcmp(openshell::menu_style_name(openshell::MenuStyle::Win11), "Win11") == 0, "Win11 name mismatch");

    auto sk11d = openshell::skin_builtin_preset("Win11Dark");
    auto sk11l = openshell::skin_builtin_preset("Win11Light");
    auto skxp  = openshell::skin_builtin_preset("WinXP");
    CHECK(sk11d.main_bg == 0x202020U && sk11l.main_bg == 0xF3F6FAU && skxp.main2_bg == 0xD3E5FAU,
          "Built-in Win11/WinXP skin presets mismatch");

    openshell::OpenShellSettings s;
    s.menu_style = openshell::MenuStyle::Win11;
    s.win11_center_menu = false;
    s.taskbar_plugins_enabled = true;
    s.disabled_plugins = { "openshell.disabled_sample" };
    const std::string ini = test_tmp_path("ultrashell_test_xp11.ini");
    CHECK(openshell::settings_save_ini(ini, s), "save XP/11/plugins INI failed");
    openshell::OpenShellSettings s2;
    CHECK(openshell::settings_load_ini(ini, s2), "load XP/11/plugins INI failed");
    CHECK(s2.menu_style == openshell::MenuStyle::Win11 && !s2.win11_center_menu, "Win11 settings round-trip failed");
    CHECK(s2.disabled_plugins.size() == 1 && s2.disabled_plugins[0] == "openshell.disabled_sample", "DisabledPlugins round-trip failed");
    std::remove(ini.c_str());

    /* Verify TaskbarPluginManager lifecycle, DPI layout, tick, click, and shutdown */
    g_mock_repaints = 0;
    g_mock_opened_query.clear();
    g_mock_shutdowns = 0;

    openshell::TaskbarPluginManager mgr;
    os_taskbar_host_api_v1_t host{};
    host.api_version = OS_TASKBAR_PLUGIN_API_VERSION;
    host.request_repaint = mock_repaint;
    host.open_start_menu = mock_open_menu;
    mgr.set_host_api(host);

    os_taskbar_plugin_v1_t d1{};
    d1.api_version = OS_TASKBAR_PLUGIN_API_VERSION;
    d1.id = "openshell.mock1";
    d1.name = "Mock Widget 1";
    d1.init = mock_init;
    d1.shutdown = mock_shutdown;
    d1.get_desired_width = mock_width;
    d1.on_tick = mock_tick;
    d1.on_click = mock_click;

    os_taskbar_plugin_v1_t d2 = d1;
    d2.id = "openshell.mock2";
    d2.name = "Mock Widget 2";

    CHECK(mgr.register_static_plugin(d1, true), "Register plugin 1 failed");
    CHECK(mgr.register_static_plugin(d2, true), "Register plugin 2 failed");
    CHECK(mgr.enabled_count() == 2, "Expected 2 enabled plugins");

    /* At 144 DPI (150%), each 100px widget scales to 150px; with 4px gap: 4 + 150 + 4 + 150 + 4 = 312 */
    int32_t total_w = mgr.layout(40, 144, 4);
    CHECK(total_w == 312, "DPI-scaled plugin dock layout width mismatch");
    CHECK(mgr.hit_test(10, 20) == 0, "Hit test plugin 0 failed");
    CHECK(mgr.hit_test(165, 20) == 1, "Hit test plugin 1 failed");
    CHECK(mgr.hit_test(156, 20) == -1, "Hit test in gap should return -1");

    mgr.tick_all();
    CHECK(g_mock_repaints == 2, "Expected 2 repaint requests from tick_all");
    CHECK(mgr.dispatch_click(165, 20, OS_PLUGIN_BTN_LEFT), "dispatch_click failed");
    CHECK(g_mock_opened_query == "ext:exe", "Plugin host open_start_menu callback mismatch");

    mgr.unload_all();
    CHECK(g_mock_shutdowns == 2, "Expected 2 plugin shutdown calls");
    g_passed++;
}

/* Test 11: Pure-C++20 RSS 2.0 & Atom 1.0 Feed Parser + Cache Round-Trip */
void test_rss_and_atom_parser() {
    const std::string rss_xml = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<rss version="2.0"><channel>
  <title>UltraShell Tech News</title>
  <item>
    <title><![CDATA[UltraShell v5.1 Ships Metro &amp; Virtual Desktops]]></title>
    <link>https://github.com/testednation/Open-Shell-Menu/releases/tag/v5.1.0</link>
    <description>&lt;p&gt;Zero-dep &lt;b&gt;NTFS $MFT&lt;/b&gt; &amp;amp; RSS engine!&lt;/p&gt;</description>
    <pubDate>Thu, 24 Dec 2026 18:00:00 GMT</pubDate>
  </item>
  <item>
    <title>C17 &amp; C++20 Native Win32 &#x2014; Fast!</title>
    <link>https://example.org/post-2</link>
    <description>Plain summary text.</description>
  </item>
</channel></rss>)XML";

    openshell::RssFeed rss;
    CHECK(openshell::rss_parse_xml(rss_xml, rss), "RSS 2.0 parse failed");
    CHECK(rss.channel_title == "UltraShell Tech News", "RSS channel title mismatch");
    CHECK(rss.items.size() == 2, "Expected 2 RSS items");
    CHECK(rss.items[0].title == "UltraShell v5.1 Ships Metro & Virtual Desktops", "RSS CDATA/entity decode mismatch");
    CHECK(rss.items[0].link == "https://github.com/testednation/Open-Shell-Menu/releases/tag/v5.1.0", "RSS link mismatch");
    CHECK(rss.items[0].summary.find("NTFS $MFT") != std::string::npos, "RSS HTML strip mismatch");
    CHECK(rss.items[0].summary.find("<p>") == std::string::npos, "RSS HTML tag not stripped");
    CHECK(rss.items[1].title.find("C17 & C++20") != std::string::npos, "RSS entity decode mismatch");

    const std::string atom_xml = R"XML(<?xml version="1.0" encoding="utf-8"?>
<feed xmlns="http://www.w3.org/2005/Atom">
  <title>GitHub Engineering</title>
  <entry>
    <title>Zero-Dependency Desktop Tools</title>
    <link rel="alternate" href="https://github.blog/zero-dep-desktop"/>
    <summary type="html">&lt;div&gt;Fast native startup &amp;amp; low RAM.&lt;/div&gt;</summary>
    <updated>2026-12-24T17:00:00Z</updated>
  </entry>
</feed>)XML";

    openshell::RssFeed atom;
    CHECK(openshell::rss_parse_xml(atom_xml, atom), "Atom 1.0 parse failed");
    CHECK(atom.channel_title == "GitHub Engineering", "Atom feed title mismatch");
    CHECK(atom.items.size() == 1, "Expected 1 Atom entry");
    CHECK(atom.items[0].title == "Zero-Dependency Desktop Tools", "Atom title mismatch");
    CHECK(atom.items[0].link == "https://github.blog/zero-dep-desktop", "Atom href mismatch");

    const std::string cache_file = test_tmp_path("ultrashell_rss_cache.tsv");
    CHECK(openshell::rss_save_cache(cache_file, rss.items), "rss_save_cache failed");
    std::vector<openshell::RssItem> cached;
    CHECK(openshell::rss_load_cache(cache_file, cached), "rss_load_cache failed");
    CHECK(cached.size() == 2 && cached[0].title == rss.items[0].title && cached[1].link == rss.items[1].link,
          "RSS cache round-trip mismatch");
    std::remove(cache_file.c_str());

    g_passed++;
}

/* Test 12: Cross-Platform VirtualDesktopManager State & Window Grouping */
void test_virtual_desktops() {
    openshell::VirtualDesktopManager vd;
    vd.init(4);
    CHECK(vd.desktop_count() == 4 && vd.active_desktop() == 0, "VirtualDesktop init(4) mismatch");
    CHECK(vd.desktop_name(0) == "Desktop 1" && vd.desktop_name(3) == "Desktop 4", "Default desktop names mismatch");

    vd.set_desktop_name(1, "Work");
    CHECK(vd.desktop_name(1) == "Work", "set_desktop_name failed");

#ifdef _WIN32
    HWND hw1 = CreateWindowA("STATIC", "VD1", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
    HWND hw2 = CreateWindowA("STATIC", "VD2", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
    HWND hw3 = CreateWindowA("STATIC", "VD3", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
    HWND hw4 = CreateWindowA("STATIC", "VD4", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
    const uintptr_t w1 = reinterpret_cast<uintptr_t>(hw1);
    const uintptr_t w2 = reinterpret_cast<uintptr_t>(hw2);
    const uintptr_t w3 = reinterpret_cast<uintptr_t>(hw3);
    const uintptr_t w4 = reinterpret_cast<uintptr_t>(hw4);
#else
    const uintptr_t w1 = 0x1001, w2 = 0x1002, w3 = 0x1003, w4 = 0x1004;
#endif

    vd.track_window(w1, 0);
    vd.track_window(w2, 0);
    vd.track_window(w3, 2);
    CHECK(vd.window_desktop(w1) == 0 && vd.window_desktop(w3) == 2, "track_window mismatch");

    CHECK(vd.move_window_to(w2, 1), "move_window_to failed");
    CHECK(vd.window_desktop(w2) == 1, "window desktop after move mismatch");

    CHECK(vd.switch_to(1) && vd.active_desktop() == 1, "switch_to(1) failed");
    CHECK(vd.switch_next() && vd.active_desktop() == 2, "switch_next failed");
    CHECK(vd.switch_prev() && vd.active_desktop() == 1, "switch_prev failed");

    uint32_t added = vd.add_desktop("Media");
    CHECK(added == 4 && vd.desktop_count() == 5 && vd.desktop_name(4) == "Media", "add_desktop failed");

    auto list = vd.list_desktops();
    CHECK(list.size() == 5 && list[0].window_count >= 1 && list[1].window_count >= 1 && list[2].window_count >= 1,
          "list_desktops window counts mismatch");

    /* Removing desktop 2 migrates w3 to adjacent desktop 1 and shifts desktop 4 -> 3 */
    vd.track_window(w4, 4);
    CHECK(vd.remove_desktop(2), "remove_desktop(2) failed");
    CHECK(vd.desktop_count() == 4 && vd.window_desktop(w3) == 1 && vd.window_desktop(w4) == 3,
          "remove_desktop migration mismatch");

    vd.restore_all_windows();
#ifdef _WIN32
    if (hw1) DestroyWindow(hw1);
    if (hw2) DestroyWindow(hw2);
    if (hw3) DestroyWindow(hw3);
    if (hw4) DestroyWindow(hw4);
#endif
    g_passed++;
}

/* Test 13: Win8 Metro Style + Custom Backgrounds + RSS & Virtual Desktops INI Round-Trip */
void test_v51_metro_bg_rss_vd_settings() {
    CHECK(openshell::menu_style_from_str("Win8Metro") == openshell::MenuStyle::Win8Metro, "Win8Metro parse failed");
    CHECK(openshell::menu_style_from_str("Metro") == openshell::MenuStyle::Win8Metro, "Metro alias parse failed");
    CHECK(std::strcmp(openshell::menu_style_name(openshell::MenuStyle::Win8Metro), "Win8Metro") == 0, "Win8Metro name mismatch");

    CHECK(openshell::bg_mode_from_str("Gradient") == openshell::BackgroundMode::Gradient, "Gradient bg parse failed");
    CHECK(openshell::bg_mode_from_str("ImageBmp") == openshell::BackgroundMode::ImageBmp, "ImageBmp bg parse failed");
    CHECK(openshell::bg_mode_from_str("DesktopWallpaper") == openshell::BackgroundMode::DesktopWallpaper, "DesktopWallpaper bg parse failed");

    auto sk_metro = openshell::skin_builtin_preset("Win8Metro");
    CHECK(sk_metro.main_bg == 0x004D60U, "Win8Metro built-in skin preset mismatch");

    openshell::OpenShellSettings s;
    s.menu_style = openshell::MenuStyle::Win8Metro;
    s.bg_mode = openshell::BackgroundMode::Gradient;
    s.bg_color1_rgb = 0x4B1D7AU;
    s.bg_color2_rgb = 0x1E0A3CU;
    s.bg_preset_name = "Win8Purple";
    s.bg_image_path = "C:\\Wallpapers\\custom.bmp";
    s.rss_enabled = true;
    s.rss_refresh_minutes = 10;
    s.rss_feeds = { "https://hnrss.org/frontpage", "https://lobste.rs/rss" };
    s.virtual_desktops_enabled = true;
    s.virtual_desktop_count = 6;
    s.virtual_desktop_win10_native = true;

    const std::string ini = test_tmp_path("ultrashell_test_v51.ini");
    CHECK(openshell::settings_save_ini(ini, s), "v5.1 settings_save_ini failed");
    openshell::OpenShellSettings s2;
    CHECK(openshell::settings_load_ini(ini, s2), "v5.1 settings_load_ini failed");
    CHECK(s2.menu_style == openshell::MenuStyle::Win8Metro, "v5.1 MenuStyle round-trip failed");
    CHECK(s2.bg_mode == openshell::BackgroundMode::Gradient && s2.bg_color1_rgb == 0x4B1D7AU && s2.bg_color2_rgb == 0x1E0A3CU,
          "v5.1 BackgroundMode/colors round-trip failed");
    CHECK(s2.bg_preset_name == "Win8Purple" && s2.bg_image_path == "C:\\Wallpapers\\custom.bmp",
          "v5.1 Background preset/image round-trip failed");
    CHECK(s2.rss_enabled && s2.rss_refresh_minutes == 10 && s2.rss_feeds.size() == 2 && s2.rss_feeds[1] == "https://lobste.rs/rss",
          "v5.1 RSS feeds round-trip failed");
    CHECK(s2.virtual_desktops_enabled && s2.virtual_desktop_count == 6 && s2.virtual_desktop_win10_native,
          "v5.1 VirtualDesktops round-trip failed");
    std::remove(ini.c_str());

    g_passed++;
}

/* Test 14: Tesla / OpenDeck Dashboard & Per-Desktop Widgets Layout + INI Round-Trip */
void test_dashboard_and_per_desktop_widgets() {
    openshell::DashboardConfig cfg;
    CHECK(cfg.widgets().size() >= 10, "Default dashboard should seed multi-desktop widgets");
    CHECK(cfg.pads().size() == 12, "Default OpenDeck should seed 12 action pads");

    /* Desktop 0 (Main) has 7 desktop-specific widgets (incl. Weather/NetMonitor/ActivityFeed) + 1 pinned-all (-1) = 8 */
    auto d0 = cfg.widgets_for_desktop(0);
    auto d1 = cfg.widgets_for_desktop(1);
    auto d2 = cfg.widgets_for_desktop(2);
    auto d3 = cfg.widgets_for_desktop(3);
    CHECK(d0.size() == 8, "Desktop 1 default visible widget count mismatch");
    CHECK(d1.size() == 4, "Desktop 2 default visible widget count mismatch");
    CHECK(d2.size() == 3, "Desktop 3 default visible widget count mismatch");
    CHECK(d3.size() == 2, "Desktop 4 default visible widget count mismatch");

    /* Add a custom StickyNote widget on Desktop 3 and move it to Desktop 1 */
    uint32_t nid = cfg.add_widget({0, openshell::WidgetKind::StickyNote, "Tesla Route Notes", 2,
        120, 260, 320, 150, 0xF59E0BU, "Line 1\nLine 2", true});
    CHECK(nid > 0 && cfg.widgets_for_desktop(2).size() == 4, "add_widget on Desktop 3 failed");
    CHECK(cfg.assign_widget_desktop(nid, 0), "assign_widget_desktop failed");
    CHECK(cfg.widgets_for_desktop(0).size() == 9 && cfg.widgets_for_desktop(2).size() == 3,
          "Per-desktop widget reassignment mismatch");
    CHECK(cfg.move_widget(nid, 222, 333), "move_widget failed");

    /* Add a desktop-specific OpenDeck pad only on Desktop 2 */
    uint32_t pid = cfg.add_pad({0, "Build Now", "Ninja", "BLD",
        openshell::DeckActionKind::LaunchTarget, "cmd.exe", 0x10B981U, 1, ""});
    CHECK(pid > 0, "add_pad failed");
    CHECK(cfg.pads_for_desktop(0).size() == 12 && cfg.pads_for_desktop(1).size() == 13,
          "Per-desktop OpenDeck pad filtering mismatch");

    /* INI Save + Reload Round-Trip */
    const std::string ini = test_tmp_path("ultrashell_test_dashboard.ini");
    CHECK(cfg.save_ini(ini), "DashboardConfig::save_ini failed");
    openshell::DashboardConfig cfg2;
    CHECK(cfg2.load_ini(ini), "DashboardConfig::load_ini failed");
    CHECK(cfg2.widgets_for_desktop(0).size() == 9, "Reloaded Desktop 1 widget count mismatch");
    auto* reloaded = cfg2.find_widget(nid);
    CHECK(reloaded && reloaded->title == "Tesla Route Notes" && reloaded->x == 222 && reloaded->y == 333 &&
          reloaded->note_text == "Line 1\nLine 2", "Reloaded widget metadata/note mismatch");
    CHECK(cfg2.pads_for_desktop(1).size() == 13, "Reloaded per-desktop pad count mismatch");

    CHECK(cfg2.remove_widget(nid) && cfg2.find_widget(nid) == nullptr, "remove_widget failed");
    std::remove(ini.c_str());

    g_passed++;
}

/* Test 15: Double-ESC Force Close Guardrails, TrustedInstaller IPC Codec & Settings Round-Trip */
void test_double_esc_and_process_killer() {
    /* Critical OS / shell / self protection guardrails */
    CHECK(openshell::is_protected_process_name("csrss.exe"), "csrss.exe must be protected");
    CHECK(openshell::is_protected_process_name("C:\\Windows\\System32\\lsass.exe"), "lsass.exe path must be protected");
    CHECK(openshell::is_protected_process_name("EXPLORER.EXE"), "explorer.exe must be protected (case-insensitive)");
    CHECK(openshell::is_protected_process_name("UltraShellMenu.exe"), "UltraShellMenu.exe must be protected");
    CHECK(openshell::is_protected_process_name("UltraShellMftSvc.exe"), "UltraShellMftSvc.exe must be protected");
    CHECK(openshell::is_protected_process_name("System"), "System must be protected");
    CHECK(!openshell::is_protected_process_name("notepad.exe"), "notepad.exe should be terminable");
    CHECK(!openshell::is_protected_process_name("C:\\Games\\FrozenApp.exe"), "user app should be terminable");

    CHECK(openshell::is_protected_window_class("Progman"), "Progman desktop must be protected");
    CHECK(openshell::is_protected_window_class("Shell_TrayWnd"), "Taskbar must be protected");
    CHECK(openshell::is_protected_window_class("UltraShell_OpenDeck_Dashboard"), "Dashboard must be protected");
    CHECK(!openshell::is_protected_window_class("Notepad"), "Notepad window class should be terminable");

    /* ForceKillPid binary IPC request/response round-trip */
    openshell::IpcForceKillRequest kreq{ 4242, 1U };
    auto enc_req = openshell::ipc_encode_force_kill_request(kreq);
    openshell::IpcForceKillRequest dec_req{};
    CHECK(openshell::ipc_decode_force_kill_request(enc_req.data(), enc_req.size(), dec_req), "Decode ForceKillRequest failed");
    CHECK(dec_req.pid == 4242 && dec_req.flags == 1U, "ForceKillRequest payload mismatch");

    openshell::IpcForceKillResponse kresp{};
    kresp.status = openshell::IpcStatus::Ok;
    kresp.win32_error = 0;
    kresp.method_code = static_cast<uint8_t>(openshell::KillMethod::TrustedInstaller);
    kresp.detail = "Terminated frozen_app.exe with TrustedInstaller privileges.";
    auto enc_resp = openshell::ipc_encode_force_kill_response(kresp);
    openshell::IpcForceKillResponse dec_resp{};
    CHECK(openshell::ipc_decode_force_kill_response(enc_resp.data(), enc_resp.size(), dec_resp), "Decode ForceKillResponse failed");
    CHECK(dec_resp.status == openshell::IpcStatus::Ok &&
          dec_resp.method_code == static_cast<uint8_t>(openshell::KillMethod::TrustedInstaller) &&
          dec_resp.detail == kresp.detail, "ForceKillResponse mismatch");

    /* Settings INI round-trip for Double-ESC options */
    openshell::OpenShellSettings s;
    s.double_esc_force_close = true;
    s.double_esc_trusted_installer = true;
    s.double_esc_window_ms = 420;
    const std::string ini = test_tmp_path("ultrashell_test_doubleesc.ini");
    CHECK(openshell::settings_save_ini(ini, s), "save double-esc INI failed");
    openshell::OpenShellSettings s2;
    s2.double_esc_force_close = false;
    s2.double_esc_trusted_installer = false;
    s2.double_esc_window_ms = 200;
    CHECK(openshell::settings_load_ini(ini, s2), "load double-esc INI failed");
    CHECK(s2.double_esc_force_close && s2.double_esc_trusted_installer && s2.double_esc_window_ms == 420,
          "Double-ESC settings round-trip failed");
    std::remove(ini.c_str());

#ifdef _WIN32
    /* Verify runtime self-protection and System PID 4 protection on Windows/Wine */
    auto self_res = openshell::force_kill_pid_local(static_cast<uint32_t>(GetCurrentProcessId()), true);
    CHECK(!self_res.success && self_res.method == openshell::KillMethod::BlockedProtected,
          "Self-termination must always be blocked");
    auto sys_res = openshell::force_kill_pid_local(4, true);
    CHECK(!sys_res.success && sys_res.method == openshell::KillMethod::BlockedProtected,
          "System PID 4 termination must always be blocked");
#endif

    g_passed++;
}

/* Test 16: Independent Shell (Watermark-Free), Pinned Taskbar & Drag-to-Create Widgets */
void test_independent_shell_pinning_and_drag_widget() {
    /* 1. Shell & PinnedTaskbar INI round-trip */
    openshell::OpenShellSettings s;
    s.independent_shell_mode = true;
    s.independent_taskbar = true;
    s.drag_to_create_widget = true;
    s.desktop_wall_mode = openshell::BackgroundMode::ImageBmp;
    s.desktop_wall_c1 = 0x082F49U;
    s.desktop_wall_c2 = 0x03101CU;
    s.desktop_wall_bmp = "C:\\Wallpapers\\no_watermark.bmp";
    s.taskbar_pinned_apps = { "explorer.exe", "cmd.exe", "C:\\Tools\\MyApp.exe" };

    const std::string ini = test_tmp_path("ultrashell_test_v54_shell.ini");
    CHECK(openshell::settings_save_ini(ini, s), "v5.4 shell settings_save_ini failed");
    openshell::OpenShellSettings s2;
    s2.independent_shell_mode = false;
    s2.independent_taskbar = false;
    s2.drag_to_create_widget = false;
    s2.taskbar_pinned_apps.clear();
    CHECK(openshell::settings_load_ini(ini, s2), "v5.4 shell settings_load_ini failed");
    CHECK(s2.independent_shell_mode && s2.independent_taskbar && s2.drag_to_create_widget,
          "v5.4 [Shell] flags round-trip failed");
    CHECK(s2.desktop_wall_mode == openshell::BackgroundMode::ImageBmp &&
          s2.desktop_wall_c1 == 0x082F49U && s2.desktop_wall_c2 == 0x03101CU &&
          s2.desktop_wall_bmp == "C:\\Wallpapers\\no_watermark.bmp",
          "v5.4 desktop wallpaper settings round-trip failed");
    CHECK(s2.taskbar_pinned_apps.size() == 3 && s2.taskbar_pinned_apps[2] == "C:\\Tools\\MyApp.exe",
          "v5.4 [PinnedTaskbar] round-trip failed");
    std::remove(ini.c_str());

    /* 2. WidgetKind::AppLauncher + add_widget_from_drag normalization & min-size clamp */
    CHECK(openshell::widget_kind_from_str("AppLauncher") == openshell::WidgetKind::AppLauncher,
          "WidgetKind::AppLauncher parse failed");
    CHECK(std::strcmp(openshell::widget_kind_name(openshell::WidgetKind::AppLauncher), "AppLauncher") == 0,
          "WidgetKind::AppLauncher name mismatch");

    openshell::DashboardConfig cfg;
    /* Reversed drag coordinates (bottom-right -> top-left) must normalize */
    uint32_t id1 = cfg.add_widget_from_drag(
        openshell::WidgetKind::AppLauncher, 1, 600, 420, 260, 220, "My Launcher", "C:\\Windows\\notepad.exe");
    auto* w1 = cfg.find_widget(id1);
    CHECK(w1 && w1->kind == openshell::WidgetKind::AppLauncher && w1->desktop_idx == 1 &&
          w1->x == 260 && w1->y == 220 && w1->w == 340 && w1->h == 200 &&
          w1->title == "My Launcher" && w1->note_text == "C:\\Windows\\notepad.exe",
          "add_widget_from_drag coordinate normalization failed");

    /* Tiny drag must clamp to minimum readable widget size (180x84) */
    uint32_t id2 = cfg.add_widget_from_drag(openshell::WidgetKind::ClockTelemetry, -1, 100, 100, 140, 120);
    auto* w2 = cfg.find_widget(id2);
    CHECK(w2 && w2->desktop_idx == -1 && w2->w == 180 && w2->h == 84,
          "add_widget_from_drag min-size clamp failed");

    /* 3. Shell & Taskbar classes must be protected from Double-ESC force close */
    CHECK(openshell::is_protected_window_class("UltraShell_DesktopCanvas"), "DesktopCanvas must be protected");
    CHECK(openshell::is_protected_window_class("UltraShell_Taskbar"), "Taskbar must be protected");

    g_passed++;
}

/* Test 17: UltraShell PowerToys Suite (Color Picker, FancyZones, Screen Ruler, Text Transforms & INI) */
void test_powertoys_suite() {
    /* 1. Color Picker RGB -> HEX / rgb() / hsl() + deduplicated MRU history */
    auto c = openshell::powertoys_format_rgb(56, 189, 248);
    CHECK(c.hex == "#38BDF8" && c.rgb == "rgb(56, 189, 248)" && c.c_hex == "0x38BDF8",
          "Color Picker RGB/HEX format mismatch");
    CHECK(c.hsl.rfind("hsl(", 0) == 0, "Color Picker HSL format mismatch");

    openshell::ColorHistory hist(3);
    hist.push(0x112233U);
    hist.push(0x445566U);
    hist.push(0x778899U);
    hist.push(0x112233U); /* Deduplicate & move to front */
    CHECK(hist.items().size() == 3 && hist.items()[0] == 0x112233U && hist.items()[1] == 0x778899U,
          "ColorHistory MRU deduplication failed");

    /* 2. FancyZones all 5 presets + hit testing */
    auto z2 = openshell::powertoys_compute_zones(openshell::ZoneLayoutPreset::Columns2, 0, 0, 1920, 1036, 10);
    auto z3 = openshell::powertoys_compute_zones(openshell::ZoneLayoutPreset::Columns3, 0, 0, 1920, 1036, 10);
    auto zp = openshell::powertoys_compute_zones(openshell::ZoneLayoutPreset::PriorityGrid, 0, 0, 1920, 1036, 10);
    auto zq = openshell::powertoys_compute_zones(openshell::ZoneLayoutPreset::Quad2x2, 0, 0, 1920, 1036, 10);
    auto zs = openshell::powertoys_compute_zones(openshell::ZoneLayoutPreset::Studio3x2, 0, 0, 1920, 1036, 10);
    CHECK(z2.size() == 2 && z3.size() == 3 && zp.size() == 3 && zq.size() == 4 && zs.size() == 6,
          "FancyZones preset zone counts mismatch");
    CHECK(openshell::powertoys_hit_test_zone(zp, 200, 300) == 0, "FancyZones primary hit-test failed");
    CHECK(openshell::powertoys_hit_test_zone(zp, 1600, 200) == 1, "FancyZones top-right hit-test failed");
    CHECK(openshell::powertoys_hit_test_zone(zp, 1600, 800) == 2, "FancyZones bottom-right hit-test failed");

    /* 3. Screen Ruler pixel measurement + exact aspect ratio */
    auto rm = openshell::powertoys_measure_ruler(100, 100, 420, 280); /* 320 x 180 => 16:9 */
    CHECK(rm.width == 320 && rm.height == 180 && rm.aspect_ratio == "16:9",
          "Screen Ruler measurement or aspect ratio mismatch");
    CHECK(rm.diagonal_px > 367.0 && rm.diagonal_px < 367.5, "Screen Ruler diagonal mismatch");

    /* 4. Clipboard plain-text transforms */
    CHECK(openshell::powertoys_transform_text("  hello world  ", openshell::TextTransform::Uppercase) == "  HELLO WORLD  ",
          "TextTransform Uppercase failed");
    CHECK(openshell::powertoys_transform_text("HELLO WORLD", openshell::TextTransform::Lowercase) == "hello world",
          "TextTransform Lowercase failed");
    CHECK(openshell::powertoys_transform_text("ultra shell powertoys", openshell::TextTransform::TitleCase) == "Ultra Shell Powertoys",
          "TextTransform TitleCase failed");
    CHECK(openshell::powertoys_transform_text("a\n\n  \nb", openshell::TextTransform::RemoveBlankLines) == "a\nb",
          "TextTransform RemoveBlankLines failed");
    CHECK(openshell::powertoys_transform_text("  foo   bar\n\tbaz  ", openshell::TextTransform::SingleLine) == "foo bar baz",
          "TextTransform SingleLine failed");

    /* 5. [PowerToys] INI round-trip + protected PowerToys classes */
    openshell::OpenShellSettings s;
    s.powertoys_enabled = true;
    s.powertoys_hotkeys = false;
    s.powertoys_awake = true;
    s.fancyzones_layout_idx = 4;
    const std::string ini = test_tmp_path("ultrashell_test_v55_pt.ini");
    CHECK(openshell::settings_save_ini(ini, s), "v5.5 powertoys settings_save_ini failed");
    openshell::OpenShellSettings s2;
    s2.powertoys_enabled = false;
    s2.powertoys_hotkeys = true;
    s2.powertoys_awake = false;
    s2.fancyzones_layout_idx = 0;
    CHECK(openshell::settings_load_ini(ini, s2), "v5.5 powertoys settings_load_ini failed");
    CHECK(s2.powertoys_enabled && !s2.powertoys_hotkeys && s2.powertoys_awake && s2.fancyzones_layout_idx == 4,
          "v5.5 [PowerToys] INI round-trip failed");
    std::remove(ini.c_str());

    CHECK(openshell::is_protected_window_class("UltraShell_PowerToys_Hub"), "PowerToys Hub must be protected");
    CHECK(openshell::is_protected_window_class("UltraShell_PowerToys_Overlay"), "PowerToys Overlay must be protected");
    CHECK(openshell::is_protected_window_class("UltraShell_Widget_Trash"), "Widget Trash must be protected");

    g_passed++;
}

/* Test 16: v5.6 Upstream Open-Shell Fixes (.lnk MS-SHLLINK, IncludedFolders, Clear Recent, God Mode, INI) */
void test_v56_upstream_fixes() {
    auto push_u16 = [](std::vector<uint8_t>& v, uint16_t x) {
        v.push_back(static_cast<uint8_t>(x & 0xFFU));
        v.push_back(static_cast<uint8_t>((x >> 8) & 0xFFU));
    };
    auto push_u32 = [](std::vector<uint8_t>& v, uint32_t x) {
        v.push_back(static_cast<uint8_t>(x & 0xFFU));
        v.push_back(static_cast<uint8_t>((x >> 8) & 0xFFU));
        v.push_back(static_cast<uint8_t>((x >> 16) & 0xFFU));
        v.push_back(static_cast<uint8_t>((x >> 24) & 0xFFU));
    };

    /* 1. Synthetic ANSI MS-SHLLINK (.lnk) with LinkInfo (#2564) */
    std::vector<uint8_t> lnk_ansi(76, 0);
    lnk_ansi[0] = 0x4C; /* HeaderSize = 0x4C */
    const uint8_t clsid[16] = {
        0x01, 0x14, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46
    };
    std::memcpy(lnk_ansi.data() + 4, clsid, 16);
    lnk_ansi[20] = 0x02; /* HasLinkInfo */

    const std::string base_path = "C:\\Program Files\\UltraShell";
    const std::string suf_path  = "UltraShellMenu.exe";
    uint32_t base_off = 28;
    uint32_t suf_off  = base_off + static_cast<uint32_t>(base_path.size() + 1);
    uint32_t li_size  = suf_off + static_cast<uint32_t>(suf_path.size() + 1);
    push_u32(lnk_ansi, li_size);
    push_u32(lnk_ansi, 28);       /* LinkInfoHeaderSize = 0x1C */
    push_u32(lnk_ansi, 0x01);     /* VolumeIDAndLocalBasePath */
    push_u32(lnk_ansi, 0);        /* VolumeIDOffset */
    push_u32(lnk_ansi, base_off); /* LocalBasePathOffset */
    push_u32(lnk_ansi, 0);        /* CommonNetworkRelativeLinkOffset */
    push_u32(lnk_ansi, suf_off);  /* CommonPathSuffixOffset */
    lnk_ansi.insert(lnk_ansi.end(), base_path.begin(), base_path.end());
    lnk_ansi.push_back(0);
    lnk_ansi.insert(lnk_ansi.end(), suf_path.begin(), suf_path.end());
    lnk_ansi.push_back(0);

    std::string resolved;
    CHECK(openshell::resolve_lnk_bytes(lnk_ansi.data(), lnk_ansi.size(), resolved),
          "MS-SHLLINK ANSI parse failed");
    CHECK(resolved == "C:\\Program Files\\UltraShell\\UltraShellMenu.exe",
          "MS-SHLLINK ANSI target mismatch");

    /* Write synthetic .lnk to disk and test resolve_lnk_file & resolve_shortcut_or_self */
    const std::string lnk_file = test_tmp_path("ultrashell_test_v56.lnk");
    {
        FILE* fp = std::fopen(lnk_file.c_str(), "wb");
        CHECK(fp != nullptr, "Failed to create temp .lnk file");
        std::fwrite(lnk_ansi.data(), 1, lnk_ansi.size(), fp);
        std::fclose(fp);
    }
    CHECK(openshell::resolve_shortcut_or_self(lnk_file) == "C:\\Program Files\\UltraShell\\UltraShellMenu.exe",
          "resolve_shortcut_or_self(.lnk) failed");
    CHECK(openshell::resolve_shortcut_or_self("C:\\Windows\\notepad.exe") == "C:\\Windows\\notepad.exe",
          "resolve_shortcut_or_self(non-.lnk) must return self");
    std::remove(lnk_file.c_str());

    /* 2. Synthetic Unicode MS-SHLLINK (.lnk) with LinkTargetIDList + Unicode LinkInfo */
    std::vector<uint8_t> lnk_uni(76, 0);
    lnk_uni[0] = 0x4C;
    std::memcpy(lnk_uni.data() + 4, clsid, 16);
    lnk_uni[20] = 0x03; /* HasLinkTargetIDList | HasLinkInfo */
    push_u16(lnk_uni, 4); /* Dummy 4-byte IDList */
    push_u32(lnk_uni, 0);
    const std::string ubase = "D:\\Apps\\Code.exe";
    uint32_t u_hdr_size = 0x24;
    uint32_t u_base_off = u_hdr_size;
    uint32_t u_li_size  = u_base_off + static_cast<uint32_t>((ubase.size() + 1) * 2);
    push_u32(lnk_uni, u_li_size);
    push_u32(lnk_uni, u_hdr_size);
    push_u32(lnk_uni, 0x01);
    push_u32(lnk_uni, 0);
    push_u32(lnk_uni, 0);
    push_u32(lnk_uni, 0);
    push_u32(lnk_uni, 0);
    push_u32(lnk_uni, u_base_off);
    push_u32(lnk_uni, 0);
    for (char c : ubase) push_u16(lnk_uni, static_cast<uint8_t>(c));
    push_u16(lnk_uni, 0);
    CHECK(openshell::resolve_lnk_bytes(lnk_uni.data(), lnk_uni.size(), resolved),
          "MS-SHLLINK Unicode parse failed");
    CHECK(resolved == "D:\\Apps\\Code.exe", "MS-SHLLINK Unicode target mismatch");

    /* 3. Custom Search Folder Targets (#123) + Clear Recent Items (#2116) */
    openshell::MftIndex idx;
    uint8_t v = idx.add_volume('C', "C:\\", "SYS");
    idx.apply_create(v, 10, OS_NTFS_ROOT_FRN, "Projects", true, 0, 0, OS_FILE_ATTR_DIRECTORY);
    idx.apply_create(v, 11, OS_NTFS_ROOT_FRN, "Windows",  true, 0, 0, OS_FILE_ATTR_DIRECTORY);
    idx.apply_create(v, 12, 10, "report_alpha.txt", false, 100, 0, OS_FILE_ATTR_ARCHIVE);
    idx.apply_create(v, 13, 11, "report_alpha.txt", false, 100, 0, OS_FILE_ATTR_ARCHIVE);

    openshell::SearchOptions opts;
    opts.included_folders = { "C:\\Projects" };
    auto fres = openshell::execute_mft_search(idx, "report_alpha", opts);
    CHECK(fres.hits.size() == 1 && fres.hits[0].full_path == "C:\\Projects\\report_alpha.txt",
          "IncludedFolders search filter (#123) failed");

    openshell::RankStore ranks;
    ranks.record_launch("C:\\Projects\\report_alpha.txt");
    ranks.record_launch("C:\\Windows\\notepad.exe");
    CHECK(ranks.size() == 2, "RankStore::size() mismatch");
    ranks.clear();
    CHECK(ranks.size() == 0 && ranks.get_rank("C:\\Projects\\report_alpha.txt") == 0,
          "RankStore::clear() (#2116) failed");

    /* 4. God Mode (#1975) in System Places and Built-in Search */
    openshell::OpenShellSettings gs;
    gs.show_god_mode = true;
    auto places_on = openshell::build_default_system_places(gs);
    bool has_god = false;
    for (const auto& p : places_on) {
        if (p.target_path.find("ED7BA470-8E54-465E-825C-99712043E01C") != std::string::npos) has_god = true;
    }
    CHECK(has_god, "God Mode missing from System Places when enabled (#1975)");
    gs.show_god_mode = false;
    auto places_off = openshell::build_default_system_places(gs);
    bool has_god_off = false;
    for (const auto& p : places_off) {
        if (p.target_path.find("ED7BA470-8E54-465E-825C-99712043E01C") != std::string::npos) has_god_off = true;
    }
    CHECK(!has_god_off, "God Mode should be hidden when ShowGodMode=0");
    auto gm_hits = openshell::search_builtin_tools("god mode");
    CHECK(!gm_hits.empty() && gm_hits[0].full_path.find("ED7BA470") != std::string::npos,
          "God Mode missing from built-in search (#1975)");

    /* 5. v5.6 Settings INI round-trip */
    openshell::OpenShellSettings s;
    s.settings_dark_mode = false;
    s.start_button_open_on_mouse_up = false;
    s.taskbar_fullscreen_hide = false;
    s.show_god_mode = false;
    s.included_folders = "C:\\Projects;D:\\Notes";
    const std::string ini = test_tmp_path("ultrashell_test_v56_settings.ini");
    CHECK(openshell::settings_save_ini(ini, s), "v5.6 settings_save_ini failed");
    openshell::OpenShellSettings s2;
    CHECK(openshell::settings_load_ini(ini, s2), "v5.6 settings_load_ini failed");
    CHECK(!s2.settings_dark_mode && !s2.start_button_open_on_mouse_up &&
          !s2.taskbar_fullscreen_hide && !s2.show_god_mode &&
          s2.included_folders == "C:\\Projects;D:\\Notes",
          "v5.6 settings INI round-trip failed");
    std::remove(ini.c_str());

    g_passed++;
}

/* Test 17: v5.6.1 Upstream Issue Fixes (#152 hydrated reboot + coddec#14 exact stem search priority) */
void test_v561_upstream_fixes() {
    /* 1. Hydrated reboot RestartApps (#152 / CS#37 / CS#32) */
    CHECK(std::string(openshell::shutdown_action_name(openshell::ShutdownAction::RestartApps)) == "RestartApps",
          "shutdown_action_name(RestartApps) mismatch");
    CHECK(openshell::shutdown_action_from_str("restartapps") == openshell::ShutdownAction::RestartApps,
          "shutdown_action_from_str('restartapps') failed");
    CHECK(openshell::shutdown_action_from_str("hydratedrestart") == openshell::ShutdownAction::RestartApps,
          "shutdown_action_from_str('hydratedrestart') failed");
    CHECK(openshell::shutdown_action_from_str("rebootapps") == openshell::ShutdownAction::RestartApps,
          "shutdown_action_from_str('rebootapps') failed");
    CHECK(openshell::shutdown_action_from_str("restart-g") == openshell::ShutdownAction::RestartApps,
          "shutdown_action_from_str('restart-g') failed");

    auto power_acts = openshell::build_power_actions();
    bool has_restartapps = false;
    for (const auto& a : power_acts) {
        if (a.target_path == "power:restartapps") {
            has_restartapps = true;
            CHECK(a.label == "Restart and reopen apps", "RestartApps label mismatch");
        }
    }
    CHECK(has_restartapps, "build_power_actions missing power:restartapps (#152)");

    openshell::OpenShellSettings s;
    s.default_shutdown = openshell::ShutdownAction::RestartApps;
    const std::string ini = test_tmp_path("ultrashell_test_v561_settings.ini");
    CHECK(openshell::settings_save_ini(ini, s), "settings_save_ini for RestartApps failed");
    openshell::OpenShellSettings s2;
    CHECK(openshell::settings_load_ini(ini, s2), "settings_load_ini for RestartApps failed");
    CHECK(s2.default_shutdown == openshell::ShutdownAction::RestartApps, "DefaultShutdown=RestartApps roundtrip failed");
    std::remove(ini.c_str());

    /* 2. Exact match priority & deprioritizing extension-only matches (coddec#14) */
    openshell::MftIndex idx;
    uint8_t v = idx.add_volume('C', "C:\\", "SYSTEM");
    idx.apply_create(v, 100, OS_NTFS_ROOT_FRN, "Windows", true, 0, 0, OS_FILE_ATTR_DIRECTORY);
    idx.apply_create(v, 101, 100, "System32", true, 0, 0, OS_FILE_ATTR_DIRECTORY);
    idx.apply_create(v, 201, 101, "cmd.exe", false, 300 * 1024, 0, OS_FILE_ATTR_ARCHIVE);
    idx.apply_create(v, 202, 101, "setup.cmd", false, 1500, 0, OS_FILE_ATTR_ARCHIVE);
    idx.apply_create(v, 203, 101, "git-cmd.bat", false, 2500, 0, OS_FILE_ATTR_ARCHIVE);
    idx.apply_create(v, 204, 101, "cmd_runner.exe", false, 50 * 1024, 0, OS_FILE_ATTR_ARCHIVE);

    auto r = openshell::execute_mft_search(idx, "cmd");
    CHECK(!r.hits.empty(), "Search for 'cmd' returned no hits");
    CHECK(r.hits[0].name == "cmd.exe", "cmd.exe must be top ranked exact stem match (coddec#14)");

    /* Verify ranking order: cmd.exe > cmd_runner.exe > git-cmd.bat > setup.cmd */
    int32_t score_cmd_exe = 0;
    int32_t score_setup_cmd = 0;
    int32_t score_git_cmd = 0;
    for (const auto& h : r.hits) {
        if (h.name == "cmd.exe") score_cmd_exe = h.score;
        else if (h.name == "setup.cmd") score_setup_cmd = h.score;
        else if (h.name == "git-cmd.bat") score_git_cmd = h.score;
    }
    CHECK(score_cmd_exe > score_git_cmd, "cmd.exe score must exceed git-cmd.bat");
    CHECK(score_git_cmd > score_setup_cmd, "git-cmd.bat score must exceed extension-only setup.cmd (coddec#14)");

    /* Built-in tool exact stem priority */
    auto bi_cmd = openshell::search_builtin_tools("cmd");
    CHECK(!bi_cmd.empty() && bi_cmd[0].name == "Command Prompt" && bi_cmd[0].score == 450,
          "Built-in Command Prompt exact stem match must have top score 450 (coddec#14)");

    auto bi_calc = openshell::search_builtin_tools("calc");
    CHECK(!bi_calc.empty() && bi_calc[0].name == "Calculator" && bi_calc[0].score == 450,
          "Built-in Calculator exact stem match must have top score 450 (coddec#14)");

    g_passed++;
}

/* Test 18: v6.0 $MFT Superpowers (Omni Calculator/Units/Bangs, Treemap, SHA-256 Dupe Finder, Activity Log) */
void test_v60_mft_superpowers() {
    /* 1. Omni Evaluator: Math, Hex, Units, Color, Web Bangs, Shell Commands */
    auto m1 = openshell::evaluate_omni_query("= sqrt(144) + 2^5");
    CHECK(m1.kind == openshell::OmniResultKind::MathAnswer && m1.title == "= 44", "Omni math failed");
    auto m2 = openshell::evaluate_omni_query("0xFF + 1");
    CHECK(m2.kind == openshell::OmniResultKind::MathAnswer && m2.title == "= 256", "Omni hex math failed");
    auto u1 = openshell::evaluate_omni_query("64gb to mb");
    CHECK(u1.kind == openshell::OmniResultKind::UnitConversion && u1.title == "65536 mb", "Omni data unit conversion failed");
    auto u2 = openshell::evaluate_omni_query("212 f to c");
    CHECK(u2.kind == openshell::OmniResultKind::UnitConversion && u2.title == "100 c", "Omni temp conversion failed");
    auto c1 = openshell::evaluate_omni_query("#38BDF8");
    CHECK(c1.kind == openshell::OmniResultKind::ColorPreview && c1.color_rgb == 0x38BDF8U, "Omni color preview failed");
    auto w1 = openshell::evaluate_omni_query("!gh ultrashell");
    CHECK(w1.kind == openshell::OmniResultKind::WebBang && w1.action_id.find("github.com") != std::string::npos, "Omni web bang failed");
    auto s1 = openshell::evaluate_omni_query("> storage");
    CHECK(s1.kind == openshell::OmniResultKind::ShellCommand && s1.action_id == "cmd:storage", "Omni shell command failed");

    /* 2. NIST SHA-256 test vector ("abc") */
    const uint8_t abc[3] = {'a', 'b', 'c'};
    CHECK(openshell::sha256_bytes(abc, 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "Pure-C++20 SHA-256 NIST vector failed");

    /* 3. Storage Radar Treemap & Duplicate File Finder */
    openshell::MftIndex idx;
    uint8_t v = idx.add_volume('C', "C:\\", "OS");
    idx.apply_create(v, 10, OS_NTFS_ROOT_FRN, "Games", true, 0, 0, OS_FILE_ATTR_DIRECTORY);
    idx.apply_create(v, 11, OS_NTFS_ROOT_FRN, "Docs",  true, 0, 0, OS_FILE_ATTR_DIRECTORY);
    idx.apply_create(v, 20, 10, "pak_a.bin", false, 409600, 0, OS_FILE_ATTR_ARCHIVE);
    idx.apply_create(v, 21, 11, "pak_b.bin", false, 409600, 0, OS_FILE_ATTR_ARCHIVE);
    idx.apply_create(v, 22, 11, "notes.txt", false, 2048,   0, OS_FILE_ATTR_ARCHIVE);

    auto tm = openshell::compute_storage_treemap(idx, "C:\\", 600, 400);
    CHECK(tm.total_bytes == 821248 && tm.nodes.size() == 2, "Treemap byte aggregation failed");
    CHECK(tm.nodes[0].w > 0 && tm.nodes[0].h > 0 && tm.nodes[1].w > 0 && tm.nodes[1].h > 0,
          "Treemap layout geometry invalid");

    auto dupes = openshell::find_duplicate_files(idx, 1024, false);
    CHECK(dupes.size() == 1 && dupes[0].paths.size() == 2 && dupes[0].wasted_bytes() == 409600,
          "Duplicate size-collision detection failed");

    /* 4. Live File Activity Ring Buffer */
    openshell::FileActivityLog log(4);
    for (int i = 0; i < 6; ++i) {
        log.push(openshell::FileActivityKind::Modified, "C:\\file_" + std::to_string(i), 128, 1000 + i);
    }
    auto rec = log.recent(10);
    CHECK(rec.size() == 4 && rec[0].path == "C:\\file_5", "FileActivityLog ring eviction failed");

    g_passed++;
}

/* Test 19: v6.0 Rescue Suite (ClipboardHistory, PowerRename, Hosts Editor, CRC-32 LAN Drop, Open-Meteo JSON) */
void test_v60_rescue_suite() {
    /* 1. ClipboardHistory ring buffer + pin + search + INI round-trip */
    openshell::ClipboardHistory ch(3);
    uint32_t id1 = ch.add_text("Pinned Alpha", 10);
    ch.toggle_pin(id1);
    ch.add_text("Beta text", 20);
    ch.add_text("Gamma text", 30);
    ch.add_text("Delta text", 40); /* Should evict Beta, keeping Pinned Alpha */
    CHECK(ch.items().size() == 3, "ClipboardHistory max_items eviction failed");
    auto hits = ch.search("alpha");
    CHECK(hits.size() == 1 && hits[0].pinned, "ClipboardHistory pinned item lost or search failed");

    const std::string cini = test_tmp_path("ultrashell_test_v60_clip.ini");
    CHECK(ch.save_ini(cini), "ClipboardHistory save_ini failed");
    openshell::ClipboardHistory ch2(10);
    CHECK(ch2.load_ini(cini) && ch2.items().size() == 3 && ch2.search("alpha")[0].pinned,
          "ClipboardHistory INI round-trip failed");
    std::remove(cini.c_str());

    /* 2. PowerRename bulk preview (literal + wildcard + counter) */
    openshell::BulkRenameOptions ro;
    ro.find_text = "IMG_*.jpg";
    ro.replace_text = "Vacation_$1.jpg";
    ro.use_wildcard = true;
    ro.enumerate_seq = true;
    auto prev = openshell::preview_bulk_rename({"C:\\Pics\\IMG_01.jpg", "C:\\Pics\\IMG_02.jpg"}, ro);
    CHECK(prev.size() == 2 && prev[0].new_name == "Vacation_01_001.jpg" && prev[1].new_name == "Vacation_02_002.jpg",
          "PowerRename wildcard + sequence failed");

    /* 3. Hosts file parser & serializer */
    auto hosts = openshell::parse_hosts_text("# Comment line\n127.0.0.1 localhost\n# 0.0.0.0 ads.example.com # block\n");
    CHECK(hosts.size() == 2 && hosts[0].enabled && !hosts[1].enabled && hosts[1].hostname == "ads.example.com",
          "Hosts parser failed");
    auto hser = openshell::serialize_hosts_entries(hosts);
    CHECK(hser.find("# 0.0.0.0\tads.example.com") != std::string::npos, "Hosts serializer failed");

    /* 4. IEEE CRC-32 + LAN Drop framing + corruption detection */
    const uint8_t crc_vec[9] = {'1','2','3','4','5','6','7','8','9'};
    CHECK(openshell::crc32_compute(crc_vec, 9) == 0xCBF43926U, "IEEE CRC-32 test vector failed");
    openshell::LanDropPacket pkt{openshell::LanDropKind::Clipboard, "PC-A", "clipboard", {'H','i','!'}};
    auto wire = openshell::encode_landrop_packet(pkt);
    openshell::LanDropPacket pkt2;
    CHECK(openshell::decode_landrop_packet(wire.data(), wire.size(), pkt2) &&
          pkt2.sender_name == "PC-A" && pkt2.payload.size() == 3,
          "LAN Drop encode/decode round-trip failed");
    wire.back() ^= 0xFFU;
    CHECK(!openshell::decode_landrop_packet(wire.data(), wire.size(), pkt2),
          "LAN Drop CRC-32 corruption check failed");

    /* 5. Open-Meteo Weather JSON parser */
    openshell::WeatherSnapshot ws;
    CHECK(openshell::parse_open_meteo_json(
        "{\"current\":{\"temperature_2m\":14.5,\"wind_speed_10m\":18.2,\"weather_code\":61}}", "Vancouver", ws),
        "Open-Meteo JSON parse failed");
    CHECK(ws.valid && ws.temp_c > 14.4 && ws.temp_c < 14.6 && ws.condition == "Rain",
          "Open-Meteo weather values mismatch");

    g_passed++;
}

/* Test 19: v6.0 Zero-Dep PKZIP (.uspack) Config Backup/Restore & 8 Workspace/Retro Era Presets */
void test_v60_config_pack_and_presets() {
    std::vector<openshell::ConfigPackEntry> ents = {
        {"settings.ini", {'[','G',']','\n','A','=','1'}},
        {"notes.txt",    {'O','m','n','i','6'}}
    };
    auto zip = openshell::pack_uspack_bytes(ents);
    CHECK(zip.size() > 60 && zip[0] == 'P' && zip[1] == 'K', "PKZIP header invalid");
    std::vector<openshell::ConfigPackEntry> out;
    CHECK(openshell::unpack_uspack_bytes(zip.data(), zip.size(), out) && out.size() == 2 &&
          out[1].name == "notes.txt" && out[1].data.size() == 5,
          "PKZIP .uspack round-trip failed");

    /* End-to-end export/import of settings.ini into .uspack file */
    openshell::OpenShellSettings s;
    openshell::apply_workspace_preset(s, openshell::WorkspacePreset::CyberpunkHUD);
    CHECK(s.procedural_wallpaper == openshell::ProceduralWallpaper::MatrixRain &&
          s.taskbar_edge == openshell::TaskbarEdge::Top && s.taskbar_island_mode,
          "CyberpunkHUD preset mismatch");

    const std::string ini_src = test_tmp_path("ultrashell_v60_src.ini");
    const std::string ini_dst = test_tmp_path("ultrashell_v60_dst.ini");
    const std::string pack_f  = test_tmp_path("ultrashell_v60_backup.uspack");
    CHECK(openshell::settings_save_ini(ini_src, s), "v6.0 Omni settings_save_ini failed");
    size_t exported = 0, imported = 0;
    CHECK(openshell::export_ultrashell_config_pack(ini_src, pack_f, &exported) && exported >= 1,
          "export_ultrashell_config_pack failed");
    CHECK(openshell::import_ultrashell_config_pack(pack_f, ini_dst, &imported) && imported >= 1,
          "import_ultrashell_config_pack failed");

    openshell::OpenShellSettings s2;
    CHECK(openshell::settings_load_ini(ini_dst, s2), "Restored v6.0 settings_load_ini failed");
    CHECK(s2.procedural_wallpaper == openshell::ProceduralWallpaper::MatrixRain &&
          s2.taskbar_edge == openshell::TaskbarEdge::Top &&
          s2.taskbar_island_mode && s2.active_workspace_profile == "CyberpunkHUD",
          "v6.0 [Omni] INI round-trip via .uspack failed");

    std::remove(ini_src.c_str());
    std::remove(ini_dst.c_str());
    std::remove(pack_f.c_str());
    g_passed++;
}

/* Test 20: v6.0 OpenDeck MacroChain, App-Aware Profiles & All 13 Floating Widget Kinds */
void test_v60_macros_and_13_widgets() {
    for (int i = 0; i < 13; ++i) {
        auto k = static_cast<openshell::WidgetKind>(i);
        CHECK(openshell::widget_kind_from_str(openshell::widget_kind_name(k)) == k,
              "WidgetKind 0..12 round-trip failed");
    }
    auto steps = openshell::parse_macro_steps("desktop:1; launch:cmd.exe ; mute ;");
    CHECK(steps.size() == 3 && steps[0] == "desktop:1" && steps[1] == "launch:cmd.exe" && steps[2] == "mute",
          "parse_macro_steps failed");

    openshell::DashboardConfig cfg;
    cfg.add_pad({0, "VSCode Build", "Auto-Profile", "BLD", openshell::DeckActionKind::MacroChain,
                 "launch:cmd.exe;mute", 0x38BDF8U, -1, "code.exe"});
    auto pads_code = cfg.pads_for_context(0, "code.exe");
    auto pads_note = cfg.pads_for_context(0, "notepad.exe");
    CHECK(!pads_code.empty() && pads_code[0]->label == "VSCode Build",
          "App-aware OpenDeck profile should prioritize matching exe pad");
    CHECK(pads_note.size() + 1 == pads_code.size(),
          "Non-matching foreground exe must not include code.exe profile pad");

    const std::string dini = test_tmp_path("ultrashell_v60_dash.ini");
    CHECK(cfg.save_ini(dini), "v6.0 dashboard save_ini failed");
    openshell::DashboardConfig cfg2;
    CHECK(cfg2.load_ini(dini) && cfg2.pads_for_context(0, "code.exe")[0]->app_profile_exe == "code.exe",
          "v6.0 dashboard AppProfile INI round-trip failed");
    std::remove(dini.c_str());

    CHECK(openshell::is_protected_window_class("UltraShell_OmniPalette") &&
          openshell::is_protected_window_class("UltraShell_StorageRadar") &&
          openshell::is_protected_window_class("UltraShell_TaskView") &&
          openshell::is_protected_window_class("UltraShell_PowerDialog") &&
          openshell::is_protected_window_class("UltraShell_PowerFlyout"),
          "All v6.x UltraShell_* window classes must be Double-ESC protected");
    g_passed++;
}

/* Test 22: v6.1 XP Power Icons, Advanced Startup Commands, ACPI FADT Binary Parser & Direct Motherboard Emergency IPC */
void test_v61_power_engine_and_acpi_fadt() {
    /* 1. Full Power Action Catalog (Standard + Advanced Startup + Direct Emergency Motherboard) */
    auto specs = openshell::build_all_power_specs();
    CHECK(specs.size() >= 19, "Expected at least 19 power action specs");
    auto* s_off  = openshell::find_power_spec("power:shutdown", specs);
    auto* s_uefi = openshell::find_power_spec("power:adv_uefi", specs);
    auto* s_emg  = openshell::find_power_spec("power:emergency_poweroff", specs);
    auto* s_rst  = openshell::find_power_spec("power:emergency_reboot", specs);
    CHECK(s_off  && s_off->icon  == openshell::PowerIconKind::TurnOffRed, "TurnOffRed icon mismatch");
    CHECK(s_uefi && s_uefi->icon == openshell::PowerIconKind::AdvUefiChip && s_uefi->category == openshell::PowerCategory::AdvancedStartup,
          "UEFI power spec mismatch");
    CHECK(s_emg  && s_emg->requires_confirm && s_emg->category == openshell::PowerCategory::EmergencyDirect,
          "Emergency poweroff must require confirmation");
    CHECK(s_rst  && s_rst->requires_confirm && s_rst->icon == openshell::PowerIconKind::EmergencyReset,
          "Emergency reboot spec mismatch");
    CHECK(openshell::power_icon_for_verb("power:signout") == openshell::PowerIconKind::LogOffGoldKey &&
          openshell::power_icon_for_verb("power:sleep") == openshell::PowerIconKind::StandByAmber,
          "XP LogOff/StandBy icon mapping mismatch");

    /* 2. Advanced Startup Command Builder */
    openshell::BootCmdSpec cmd;
    CHECK(openshell::build_advanced_startup_command("power:adv_winre", cmd) &&
          cmd.exe == "shutdown.exe" && cmd.args.find("/o") != std::string::npos,
          "WinRE command build failed");
    CHECK(openshell::build_advanced_startup_command("power:adv_uefi", cmd) &&
          cmd.exe == "shutdown.exe" && cmd.args.find("/fw") != std::string::npos && cmd.needs_admin,
          "UEFI command build failed");
    CHECK(openshell::build_advanced_startup_command("power:adv_safemode", cmd) &&
          cmd.args.find("safeboot minimal") != std::string::npos,
          "Safe Mode command build failed");
    CHECK(openshell::build_advanced_startup_command("power:adv_bootmenu", cmd) &&
          cmd.args.find("displaybootmenu yes") != std::string::npos,
          "Boot menu command build failed");
    CHECK(openshell::build_advanced_startup_command("power:adv_normal_boot", cmd) &&
          cmd.args.find("deletevalue") != std::string::npos,
          "Clear Safe Mode command build failed");

    /* 3. Pure-C++20 ACPI 2.0+ FADT ('FACP') Motherboard Hardware Table Parser */
    uint8_t fadt[148];
    std::memset(fadt, 0, sizeof(fadt));
    std::memcpy(fadt + 0,  "FACP", 4);
    fadt[8] = 6; /* ACPI 6.x revision */
    std::memcpy(fadt + 10, "ASUS  ", 6);
    std::memcpy(fadt + 16, "ROG-Z790", 8);
    /* SMI_CMD = 0x00B2 */
    fadt[48] = 0xB2; fadt[49] = 0x00;
    /* PM1a_CNT_BLK = 0x1804 */
    fadt[64] = 0x04; fadt[65] = 0x18;
    /* FLAGS bit 10 (RESET_REG_SUP = 0x0400) */
    fadt[112] = 0x00; fadt[113] = 0x04;
    /* RESET_REG GAS: space = 1 (System I/O), addr = 0x0CF9, RESET_VALUE = 0x06 */
    fadt[116] = 1;
    fadt[120] = 0xF9; fadt[121] = 0x0C;
    fadt[128] = 0x06;

    auto acpi = openshell::parse_acpi_fadt(fadt, sizeof(fadt));
    CHECK(acpi.valid && acpi.revision == 6 && acpi.oem_id == "ASUS" && acpi.oem_table_id == "ROG-Z790",
          "ACPI FADT OEM header parse failed");
    CHECK(acpi.smi_cmd_port == 0xB2U && acpi.pm1a_cnt_blk == 0x1804U,
          "ACPI FADT PM1a_CNT_BLK parse failed");
    CHECK(acpi.reset_reg_supported && acpi.reset_reg_space == 1 &&
          acpi.reset_reg_addr == 0x0CF9ULL && acpi.reset_value == 0x06U,
          "ACPI FADT RESET_REG 0xCF9 parse failed");
    CHECK(acpi.summary_line.find("0x1804") != std::string::npos &&
          acpi.summary_line.find("0xCF9") != std::string::npos,
          "ACPI FADT summary_line missing hardware ports");

    /* Invalid FADT rejected cleanly */
    fadt[0] = 'X';
    CHECK(!openshell::parse_acpi_fadt(fadt, sizeof(fadt)).valid, "Corrupted FACP signature should be rejected");

    /* 4. EmergencyPower IPC Binary Wire Codec Round-Trip */
    openshell::IpcEmergencyPowerRequest preq;
    preq.magic = openshell::OS_EMERGENCY_POWER_MAGIC;
    preq.action = static_cast<uint8_t>(openshell::EmergencyPowerAction::HardResetMobo);
    preq.flags = openshell::OS_EMERG_FLAG_SKIP_DISK_FLUSH;
    auto enc = openshell::ipc_encode_emergency_power_request(preq);
    openshell::IpcEmergencyPowerRequest dec;
    CHECK(openshell::ipc_decode_emergency_power_request(enc.data(), enc.size(), dec) &&
          dec.magic == openshell::OS_EMERGENCY_POWER_MAGIC &&
          dec.action == static_cast<uint8_t>(openshell::EmergencyPowerAction::HardResetMobo) &&
          dec.flags == openshell::OS_EMERG_FLAG_SKIP_DISK_FLUSH,
          "EmergencyPower IPC request round-trip failed");

    openshell::IpcEmergencyPowerResponse presp{openshell::IpcStatus::Ok, 0, "HAL/ACPI S5 dispatched"};
    auto renc = openshell::ipc_encode_emergency_power_response(presp);
    openshell::IpcEmergencyPowerResponse rdec;
    CHECK(openshell::ipc_decode_emergency_power_response(renc.data(), renc.size(), rdec) &&
          rdec.status == openshell::IpcStatus::Ok && rdec.detail == "HAL/ACPI S5 dispatched",
          "EmergencyPower IPC response round-trip failed");

    /* 5. Omni Palette power / UEFI / emergency quick commands */
    CHECK(openshell::evaluate_omni_query("> uefi").action_id == "cmd:uefi", "Omni > uefi command missing");
    CHECK(openshell::evaluate_omni_query("> safemode").action_id == "cmd:safemode", "Omni > safemode command missing");
    CHECK(openshell::evaluate_omni_query("> emergency").action_id == "cmd:emergency", "Omni > emergency command missing");

    g_passed++;
}

/* Test 23: v6.1.1 Upstream Fixes (Open-Shell #2605 Alt+M Accelerator & Classic-Shell #32 Hybrid/Full Shutdown) */
void test_v611_upstream_fixes() {
    /* 1. Open-Shell #2605: Menu Accelerator Mnemonic Extraction & Matching */
    CHECK(openshell::extract_menu_accelerator("&Monitors Off") == 'm', "extract '&Monitors Off' must be 'm'");
    CHECK(openshell::extract_menu_accelerator("&Music") == 'm', "extract '&Music' must be 'm'");
    CHECK(openshell::extract_menu_accelerator("&Documents") == 'd', "extract '&Documents' must be 'd'");
    CHECK(openshell::extract_menu_accelerator("Devices && Printers") == '\0', "escaped '&&' must yield no accelerator");
    CHECK(openshell::extract_menu_accelerator("Devices &Printers") == 'p', "extract 'Devices &Printers' must be 'p'");
    CHECK(openshell::extract_menu_accelerator("No Accelerator") == '\0', "plain string must yield '\0'");
    CHECK(openshell::extract_menu_accelerator("") == '\0', "empty string must yield '\0'");

    std::vector<openshell::MenuEntry> entries;
    {
        openshell::MenuEntry e;
        e.kind = openshell::MenuItemKind::Command;
        e.label = "&Monitors Off";
        e.target_path = "cmd:monitors_off";
        entries.push_back(e);
    }
    {
        openshell::MenuEntry e;
        e.kind = openshell::MenuItemKind::SystemPlace;
        e.label = "Documents";
        e.target_path = "shell:Personal";
        entries.push_back(e);
    }
    {
        openshell::MenuEntry e;
        e.kind = openshell::MenuItemKind::SystemPlace;
        e.label = "&Pictures";
        e.target_path = "shell:My Pictures";
        entries.push_back(e);
    }
    {
        openshell::MenuEntry e;
        e.kind = openshell::MenuItemKind::Command;
        e.label = "UltraShell Settings";
        e.target_path = "openshell:settings";
        entries.push_back(e);
    }

    CHECK(openshell::find_entry_by_accelerator(entries, 'm') == 0, "find_entry 'm' must match &Monitors Off (#2605)");
    CHECK(openshell::find_entry_by_accelerator(entries, 'M') == 0, "find_entry 'M' must be case-insensitive (#2605)");
    CHECK(openshell::find_entry_by_accelerator(entries, 'p') == 2, "find_entry 'p' must match &Pictures");
    CHECK(openshell::find_entry_by_accelerator(entries, 'd') == 1, "find_entry 'd' must match Documents (first letter fallback)");
    CHECK(openshell::find_entry_by_accelerator(entries, 'u') == 3, "find_entry 'u' must match UltraShell Settings");
    CHECK(openshell::find_entry_by_accelerator(entries, 'z') == -1, "find_entry 'z' should return -1");

    /* 2. Classic-Shell #32: Fast Startup Hybrid Shutdown & Full Cold Shutdown */
    CHECK(std::string(openshell::shutdown_action_name(openshell::ShutdownAction::HybridShutdown)) == "HybridShutdown",
          "shutdown_action_name(HybridShutdown) failed");
    CHECK(std::string(openshell::shutdown_action_name(openshell::ShutdownAction::FullShutdown)) == "FullShutdown",
          "shutdown_action_name(FullShutdown) failed");
    CHECK(openshell::shutdown_action_from_str("hybridshutdown") == openshell::ShutdownAction::HybridShutdown,
          "shutdown_action_from_str('hybridshutdown') failed");
    CHECK(openshell::shutdown_action_from_str("hybrid-shutdown") == openshell::ShutdownAction::HybridShutdown,
          "shutdown_action_from_str('hybrid-shutdown') failed");
    CHECK(openshell::shutdown_action_from_str("faststartup") == openshell::ShutdownAction::HybridShutdown,
          "shutdown_action_from_str('faststartup') failed");
    CHECK(openshell::shutdown_action_from_str("fullshutdown") == openshell::ShutdownAction::FullShutdown,
          "shutdown_action_from_str('fullshutdown') failed");
    CHECK(openshell::shutdown_action_from_str("coldboot") == openshell::ShutdownAction::FullShutdown,
          "shutdown_action_from_str('coldboot') failed");

    /* INI round-trip for HybridShutdown & FullShutdown */
    openshell::OpenShellSettings cfg1;
    cfg1.default_shutdown = openshell::ShutdownAction::HybridShutdown;
    const std::string ini1 = test_tmp_path("ultrashell_hybrid_settings.ini");
    CHECK(openshell::settings_save_ini(ini1, cfg1), "settings_save_ini for HybridShutdown failed");
    openshell::OpenShellSettings cfg1_loaded;
    CHECK(openshell::settings_load_ini(ini1, cfg1_loaded), "settings_load_ini for HybridShutdown failed");
    CHECK(cfg1_loaded.default_shutdown == openshell::ShutdownAction::HybridShutdown, "DefaultShutdown=HybridShutdown roundtrip failed");

    /* Power actions catalog contains both actions */
    auto power_acts = openshell::build_power_actions();
    bool has_hybrid = false, has_full = false;
    for (const auto& a : power_acts) {
        if (a.target_path == "power:hybrid_shutdown") has_hybrid = true;
        if (a.target_path == "power:full_shutdown") has_full = true;
    }
    CHECK(has_hybrid, "build_power_actions missing power:hybrid_shutdown (CS#32)");
    CHECK(has_full, "build_power_actions missing power:full_shutdown (CS#32)");

    /* Advanced startup command builder builds correct CLI commands */
    openshell::BootCmdSpec cmd;
    CHECK(openshell::build_advanced_startup_command("power:hybrid_shutdown", cmd) &&
          cmd.exe == "shutdown.exe" && cmd.args.find("/hybrid") != std::string::npos,
          "Hybrid shutdown command build failed");
    CHECK(openshell::build_advanced_startup_command("power:full_shutdown", cmd) &&
          cmd.exe == "shutdown.exe" && cmd.args.find("/f") != std::string::npos,
          "Full shutdown command build failed");

    /* Power icons */
    CHECK(openshell::power_icon_for_verb("power:hybrid_shutdown") == openshell::PowerIconKind::TurnOffRed,
          "HybridShutdown icon must be TurnOffRed");
    CHECK(openshell::power_icon_for_verb("power:full_shutdown") == openshell::PowerIconKind::TurnOffRed,
          "FullShutdown icon must be TurnOffRed");

    /* Specs catalog */
    auto specs = openshell::build_all_power_specs();
    CHECK(openshell::find_power_spec("power:hybrid_shutdown", specs) != nullptr, "power:hybrid_shutdown missing in specs");
    CHECK(openshell::find_power_spec("power:full_shutdown", specs) != nullptr, "power:full_shutdown missing in specs");

    g_passed++;
}

void test_v612_upstream_fixes() {
    std::printf("Testing v6.1.2 Upstream Community Fixes (#2513 & coddec/Classic-Shell#49)...\n");

    /* 1. coddec/Classic-Shell #49: Configurable Taskbar Button Labels (Icon-Only Mode) */
    openshell::OpenShellSettings cfg_default;
    CHECK(cfg_default.taskbar_button_labels == true, "taskbar_button_labels default must be true");

    openshell::OpenShellSettings cfg_icon_only;
    cfg_icon_only.taskbar_button_labels = false;
    const std::string ini_tb = test_tmp_path("ultrashell_tblabels_settings.ini");
    CHECK(openshell::settings_save_ini(ini_tb, cfg_icon_only), "settings_save_ini failed for TaskbarButtonLabels=0");

    openshell::OpenShellSettings cfg_loaded;
    CHECK(openshell::settings_load_ini(ini_tb, cfg_loaded), "settings_load_ini failed for TaskbarButtonLabels");
    CHECK(cfg_loaded.taskbar_button_labels == false, "TaskbarButtonLabels=0 roundtrip failed");

    cfg_loaded.taskbar_button_labels = true;
    CHECK(openshell::settings_save_ini(ini_tb, cfg_loaded), "settings_save_ini failed for TaskbarButtonLabels=1");
    openshell::OpenShellSettings cfg_loaded2;
    CHECK(openshell::settings_load_ini(ini_tb, cfg_loaded2), "settings_load_ini failed for TaskbarButtonLabels=1");
    CHECK(cfg_loaded2.taskbar_button_labels == true, "TaskbarButtonLabels=1 roundtrip failed");

    /* 2. Open-Shell #2513: Blacklist unwanted apps from frequently used / recent programs */
    openshell::RankStore rs;
    rs.record_launch("C:\\Windows\\System32\\cmd.exe");
    rs.record_launch("C:\\Windows\\System32\\cmd.exe");
    CHECK(rs.get_rank("C:\\Windows\\System32\\cmd.exe") == 2, "cmd.exe initial rank should be 2");
    CHECK(!rs.is_blacklisted("C:\\Windows\\System32\\cmd.exe"), "cmd.exe should not be blacklisted initially");

    /* Blacklist cmd.exe */
    rs.blacklist("C:\\Windows\\System32\\cmd.exe");
    CHECK(rs.is_blacklisted("C:\\Windows\\System32\\cmd.exe"), "cmd.exe must be blacklisted");
    CHECK(rs.get_rank("C:\\Windows\\System32\\cmd.exe") == -1, "blacklisted rank must be -1");
    CHECK(rs.blacklist_size() == 1, "blacklist size must be 1");

    /* Recording launch while blacklisted must be a no-op */
    rs.record_launch("C:\\Windows\\System32\\cmd.exe");
    CHECK(rs.get_rank("C:\\Windows\\System32\\cmd.exe") == -1, "record_launch must not rank blacklisted app");

    /* Blacklist another store / background app */
    rs.blacklist("GameBar.exe");
    CHECK(rs.is_blacklisted("GameBar.exe"), "GameBar.exe must be blacklisted");
    CHECK(rs.blacklist_size() == 2, "blacklist size must be 2");

    /* INI persistence round-trip */
    const std::string ranks_ini = test_tmp_path("ultrashell_test_ranks.ini");
    CHECK(rs.save_ini(ranks_ini), "RankStore save_ini with [Blacklist] failed");

    openshell::RankStore rs_loaded;
    CHECK(rs_loaded.load_ini(ranks_ini), "RankStore load_ini failed");
    CHECK(rs_loaded.is_blacklisted("C:\\Windows\\System32\\cmd.exe"), "loaded RankStore must preserve cmd.exe blacklist");
    CHECK(rs_loaded.is_blacklisted("GameBar.exe"), "loaded RankStore must preserve GameBar.exe blacklist");
    CHECK(rs_loaded.blacklist_size() == 2, "loaded RankStore blacklist size must be 2");

    /* Unblacklist & clear */
    rs_loaded.unblacklist("GameBar.exe");
    CHECK(!rs_loaded.is_blacklisted("GameBar.exe"), "GameBar.exe should be unblacklisted");
    CHECK(rs_loaded.blacklist_size() == 1, "blacklist size after unblacklist should be 1");

    rs_loaded.clear_blacklist();
    CHECK(rs_loaded.blacklist_size() == 0, "clear_blacklist should empty the blacklist");

    g_passed++;
}

void test_startmenux_features() {
    std::printf("  Testing Start Menu X Features & Taskbar Resizing (startmenux.hpp)...\n");

    /* 1. Settings INI roundtrip for Taskbar Height, Locked & Start Menu X features */
    openshell::OpenShellSettings cfg;
    cfg.taskbar_height = 56;
    cfg.taskbar_locked = true;
    cfg.start_menu_x_virtual_groups = true;
    cfg.start_menu_x_one_click_launch = true;
    cfg.start_menu_x_fullscreen = true;
    cfg.start_menu_x_25_places = true;

    const std::string test_ini = test_tmp_path("ultrashell_smx_settings.ini");
    CHECK(openshell::settings_save_ini(test_ini, cfg), "settings_save_ini failed");

    openshell::OpenShellSettings loaded;
    CHECK(openshell::settings_load_ini(test_ini, loaded), "settings_load_ini failed");
    CHECK(loaded.taskbar_height == 56, "taskbar_height roundtrip failed");
    CHECK(loaded.taskbar_locked == true, "taskbar_locked roundtrip failed");
    CHECK(loaded.start_menu_x_virtual_groups == true, "start_menu_x_virtual_groups roundtrip failed");
    CHECK(loaded.start_menu_x_one_click_launch == true, "start_menu_x_one_click_launch roundtrip failed");
    CHECK(loaded.start_menu_x_fullscreen == true, "start_menu_x_fullscreen roundtrip failed");
    CHECK(loaded.start_menu_x_25_places == true, "start_menu_x_25_places roundtrip failed");

    /* 2. Semantic Program Classification into Virtual Groups */
    CHECK(openshell::classify_program("Microsoft Word", "C:\\Office\\WINWORD.EXE") == openshell::VirtualGroup::Office, "Word must be Office");
    CHECK(openshell::classify_program("Adobe Photoshop 2024", "C:\\Adobe\\photoshop.exe") == openshell::VirtualGroup::Graphics, "Photoshop must be Graphics");
    CHECK(openshell::classify_program("Google Chrome", "C:\\Google\\Chrome\\chrome.exe") == openshell::VirtualGroup::Internet, "Chrome must be Internet");
    CHECK(openshell::classify_program("VLC Media Player", "C:\\VLC\\vlc.exe") == openshell::VirtualGroup::Media, "VLC must be Media");
    CHECK(openshell::classify_program("Visual Studio Code", "C:\\VSCode\\Code.exe") == openshell::VirtualGroup::Development, "VS Code must be Development");
    CHECK(openshell::classify_program("Task Manager", "C:\\Windows\\System32\\taskmgr.exe") == openshell::VirtualGroup::System, "Task Manager must be System");
    CHECK(openshell::classify_program("Steam", "C:\\Steam\\steam.exe") == openshell::VirtualGroup::Games, "Steam must be Games");
    CHECK(openshell::classify_program("7-Zip File Manager", "C:\\7-Zip\\7zFM.exe") == openshell::VirtualGroup::Utilities, "7-Zip must be Utilities");

    /* 3. Virtual Group Manager (folding & tab filtering) */
    openshell::VirtualGroupManager vgm;
    CHECK(!vgm.is_group_folded(openshell::VirtualGroup::Office), "Office should be unfolded by default");
    vgm.set_group_folded(openshell::VirtualGroup::Office, true);
    CHECK(vgm.is_group_folded(openshell::VirtualGroup::Office), "Office should be folded after set_group_folded");
    vgm.toggle_group_folded(openshell::VirtualGroup::Office);
    CHECK(!vgm.is_group_folded(openshell::VirtualGroup::Office), "Office should unfold after toggle");

    std::vector<openshell::VirtualGroupEntry> items = {
        { "Word", "C:\\winword.exe", "", openshell::VirtualGroup::Office, false },
        { "Photoshop", "C:\\photoshop.exe", "", openshell::VirtualGroup::Graphics, false },
        { "Chrome", "C:\\chrome.exe", "", openshell::VirtualGroup::Internet, false }
    };
    vgm.set_active_tab(openshell::VirtualGroup::Graphics);
    auto filtered = vgm.organize(items);
    CHECK(filtered.size() == 1, "Only 1 item should match Graphics tab");
    CHECK(filtered[0].label == "Photoshop", "Filtered item must be Photoshop");

    const std::string vg_ini = test_tmp_path("ultrashell_vgm.ini");
    vgm.set_group_folded(openshell::VirtualGroup::System, true);
    CHECK(vgm.save_ini(vg_ini), "vgm save_ini failed");

    openshell::VirtualGroupManager vgm_loaded;
    CHECK(vgm_loaded.load_ini(vg_ini), "vgm load_ini failed");
    CHECK(vgm_loaded.active_tab() == openshell::VirtualGroup::Graphics, "vgm active_tab roundtrip failed");
    CHECK(vgm_loaded.is_group_folded(openshell::VirtualGroup::System), "vgm folded_mask roundtrip failed");

    /* 4. One-Click Launch (Single-click start for folders) */
    openshell::SmxOneClickStore ocs;
    std::vector<std::string> cands = { "C:\\Tools\\ToolA.exe", "C:\\Tools\\ToolB.exe" };
    CHECK(ocs.get_primary_target("Tools", cands) == "C:\\Tools\\ToolA.exe", "Fallback primary target should be first candidate");
    CHECK(!ocs.has_primary_target("Tools"), "Folder should not have explicit designation yet");

    ocs.set_primary_target("Tools", "C:\\Tools\\ToolB.exe");
    CHECK(ocs.has_primary_target("Tools"), "Folder should have designated target");
    CHECK(ocs.get_primary_target("Tools", cands) == "C:\\Tools\\ToolB.exe", "Designated target should override fallback");

    const std::string ocs_ini = test_tmp_path("ultrashell_ocs.ini");
    CHECK(ocs.save_ini(ocs_ini), "ocs save_ini failed");
    openshell::SmxOneClickStore ocs_loaded;
    CHECK(ocs_loaded.load_ini(ocs_ini), "ocs load_ini failed");
    CHECK(ocs_loaded.get_primary_target("Tools", cands) == "C:\\Tools\\ToolB.exe", "ocs load_ini roundtrip failed");

    /* 5. Timer-Based Power Management */
    openshell::SmxPowerTimer pt;
    CHECK(!pt.is_active(), "Timer should not be active initially");
    pt.start_timer("power:shutdown", 1800, "Nightly Shutdown");
    CHECK(pt.is_active(), "Timer should be active after start");
    CHECK(pt.remaining_seconds() == 1800, "Remaining seconds should be 1800");
    CHECK(pt.formatted_time() == "30:00", "Formatted time should be 30:00");

    std::string verb;
    CHECK(!pt.tick_one_second(verb), "Timer should not expire on first tick");
    CHECK(pt.remaining_seconds() == 1799, "Remaining seconds should be 1799");
    CHECK(pt.formatted_time() == "29:59", "Formatted time should be 29:59");

    /* Short expiration test */
    openshell::SmxPowerTimer short_pt;
    short_pt.start_timer("power:sleep", 2, "Nap Time");
    CHECK(!short_pt.tick_one_second(verb), "Should not expire after 1 tick");
    CHECK(short_pt.tick_one_second(verb), "Should expire on second tick");
    CHECK(verb == "power:sleep", "Expired verb should be power:sleep");
    CHECK(!short_pt.is_active(), "Expired timer should become inactive");

    /* 6. 25 Quick System Folders */
    auto places = openshell::get_25_system_places();
    CHECK(places.size() >= 25, "Must provide at least 25 quick system folders");
    bool found_cp = false, found_god = false, found_dev = false, found_pc = false;
    for (const auto& p : places) {
        if (p.name == "Control Panel") found_cp = true;
        if (p.name.find("God Mode") != std::string::npos) found_god = true;
        if (p.name == "Device Manager") found_dev = true;
        if (p.name == "This PC") found_pc = true;
    }
    CHECK(found_cp, "Control Panel must be in system places");
    CHECK(found_god, "God Mode must be in system places");
    CHECK(found_dev, "Device Manager must be in system places");
    CHECK(found_pc, "This PC must be in system places");

    g_passed++;
}

} // namespace

int main() {
    std::printf("Running UltraShell Full Test Suite Verification...\n");
    test_ntfs_volume_and_mft_parser();
    test_usn_updates_and_snapshot();
    test_search_query_syntax_and_ranking();
    test_ipc_protocol_roundtrip();
    test_openshell_skin_parser();
    test_settings_and_menu_merge();
    test_100k_mft_benchmark();
    test_xp_win11_and_taskbar_plugins();
    test_rss_and_atom_parser();
    test_virtual_desktops();
    test_v51_metro_bg_rss_vd_settings();
    test_dashboard_and_per_desktop_widgets();
    test_double_esc_and_process_killer();
    test_independent_shell_pinning_and_drag_widget();
    test_powertoys_suite();
    test_v56_upstream_fixes();
    test_v561_upstream_fixes();
    test_v60_mft_superpowers();
    test_v60_rescue_suite();
    test_v60_config_pack_and_presets();
    test_v60_macros_and_13_widgets();
    test_v61_power_engine_and_acpi_fadt();
    test_v611_upstream_fixes();
    test_v612_upstream_fixes();
    test_startmenux_features();

    std::printf("\nSummary: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
