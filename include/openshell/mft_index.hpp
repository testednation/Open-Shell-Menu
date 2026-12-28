/*
 * Open-Shell Zero-Dependency Reimplementation
 * In-Memory NTFS $MFT Index, Path Reconstructor & Live USN Updater
 *
 * Designed for Everything / UltraSearch-class memory efficiency and speed:
 *  - Compact flat record array + contiguous UTF-8 lowercase/original string arenas
 *  - Open-addressed FRN -> record index hash table (zero per-node heap allocations)
 *  - On-demand full path reconstruction via parent FRN chain with cycle protection
 *  - Incremental USN create / delete / rename updates without full re-scan
 *  - Optional binary index snapshot (.osdb) save & load
 */
#pragma once

#include "openshell/mft_parser.h"
#include "openshell/os_sync.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace openshell {

struct IndexRecord {
    uint64_t frn = 0;
    uint64_t parent_frn = 0;
    uint64_t file_size = 0;
    uint64_t modified_time = 0;
    uint32_t attributes = 0;
    uint32_t name_offset = 0;       /* Offset into name_arena_ (original UTF-8, NUL-terminated) */
    uint32_t lower_offset = 0;      /* Offset into lower_arena_ (ASCII-folded lowercase UTF-8) */
    uint16_t name_len = 0;          /* UTF-8 byte length */
    uint8_t  volume_idx = 0;        /* Index into VolumeIndex vector */
    uint8_t  flags = 0;             /* bit 0 = alive, bit 1 = directory */

    bool alive() const { return (flags & 0x01U) != 0; }
    bool is_directory() const { return (flags & 0x02U) != 0; }
};

struct VolumeInfo {
    char     drive_letter = 'C';    /* 'C', 'D', ... */
    std::string root_prefix;        /* e.g. "C:\\" or "/mnt/c/" */
    uint64_t total_files = 0;
    uint64_t total_dirs = 0;
    uint64_t scan_time_us = 0;
    uint64_t usn_journal_id = 0;
    int64_t  last_usn = 0;
    std::string source_mode;        /* "MFT_RAW", "USN_ENUM", "MFT_FILE", "FS_WALK" */
};

struct IndexStats {
    uint64_t volume_count = 0;
    uint64_t total_records = 0;
    uint64_t alive_files = 0;
    uint64_t alive_dirs = 0;
    uint64_t arena_bytes = 0;
    uint64_t last_scan_us = 0;
};

/* Compact open-addressed hash table mapping (volume_idx, frn) -> record slot */
class FrnTable {
public:
    void clear();
    void reserve(size_t expected_entries);
    void put(uint8_t vol_idx, uint64_t frn, uint32_t rec_idx);
    bool get(uint8_t vol_idx, uint64_t frn, uint32_t& out_rec_idx) const;
    bool erase(uint8_t vol_idx, uint64_t frn);
    size_t size() const { return count_; }

private:
    struct Slot {
        uint64_t key = 0;      /* (vol_idx << 56) | (frn & 0x00FFFFFFFFFFFFFF) */
        uint32_t val = 0;
        uint8_t  state = 0;    /* 0 = empty, 1 = occupied, 2 = tombstone */
    };
    static uint64_t make_key(uint8_t vol_idx, uint64_t frn) {
        return (static_cast<uint64_t>(vol_idx) << 56) | (frn & 0x00FFFFFFFFFFFFFFULL);
    }
    static uint64_t hash64(uint64_t x);
    void rehash(size_t new_cap);

    std::vector<Slot> slots_;
    size_t count_ = 0;
};

class MftIndex {
public:
    MftIndex();
    ~MftIndex();

    void clear();

    /* Register a volume and return its volume_idx (0..254) */
    uint8_t add_volume(char drive_letter, const std::string& root_prefix, const std::string& mode);

    /* Ingest a single entry from os_mft_parser or USN journal */
    void upsert_entry(uint8_t volume_idx, const os_mft_entry_t& entry);

    /* Apply incremental USN-style events */
    void apply_create(
        uint8_t volume_idx,
        uint64_t frn,
        uint64_t parent_frn,
        const char* name_utf8,
        bool is_dir,
        uint64_t file_size,
        uint64_t modified_time,
        uint32_t attributes);

    void apply_rename(
        uint8_t volume_idx,
        uint64_t frn,
        uint64_t new_parent_frn,
        const char* new_name_utf8,
        uint64_t modified_time);

    void apply_delete(uint8_t volume_idx, uint64_t frn);

    /* High-level loaders */
    os_mft_status_t load_from_raw_volume_file(
        char drive_letter,
        const std::string& volume_path,
        const os_mft_scan_options_t* opts = nullptr);

    os_mft_status_t load_from_mft_file(
        char drive_letter,
        const std::string& mft_path,
        uint32_t record_size = 0,
        const os_mft_scan_options_t* opts = nullptr);

    /* Cross-platform directory walker fallback (works unprivileged on Windows & Linux) */
    bool load_from_directory_walk(
        char drive_letter,
        const std::string& root_dir,
        size_t max_entries = 500000);

#ifdef _WIN32
    /*
     * Indexes a live NTFS drive on Windows:
     *  prefer_raw_mft=true  -> tries direct raw \\.\X: $MFT read first, falls back to FSCTL_ENUM_USN_DATA
     *  prefer_raw_mft=false -> tries FSCTL_ENUM_USN_DATA first, falls back to raw $MFT read
     */
    os_mft_status_t index_win32_drive(
        char drive_letter,
        bool prefer_raw_mft = true,
        const os_mft_scan_options_t* opts = nullptr);

    /* Indexes all fixed NTFS drives on the local Windows machine */
    size_t index_all_win32_ntfs_drives(
        bool prefer_raw_mft = true,
        const os_mft_scan_options_t* opts = nullptr);

    /* Poll USN Journal for incremental updates on a specific volume (returns events processed) */
    size_t poll_win32_usn_updates(uint8_t volume_idx);
#endif

    /* Reconstruct full path (e.g. "C:\\Windows\\System32\\notepad.exe") for record index */
    std::string build_full_path(uint32_t record_idx) const;
    std::string build_parent_path(uint32_t record_idx) const;

    /* Fast read-only accessors (caller holds lock() or calls locked helpers) */
    const std::vector<IndexRecord>& records() const { return records_; }
    const std::vector<VolumeInfo>& volumes() const { return volumes_; }
    const char* name_at(uint32_t offset) const { return name_arena_.data() + offset; }
    const char* lower_at(uint32_t offset) const { return lower_arena_.data() + offset; }
    IndexStats stats() const;

    /* Binary snapshot persistence (.osdb) */
    bool save_snapshot(const std::string& path) const;
    bool load_snapshot(const std::string& path);

    Mutex& mutex() const { return mtx_; }

private:
    uint32_t append_name_pair(const char* name_utf8, size_t len, uint32_t& out_lower_off);
    void upsert_unlocked(uint8_t volume_idx, const os_mft_entry_t& entry);

    mutable Mutex mtx_;
    std::vector<VolumeInfo> volumes_;
    std::vector<IndexRecord> records_;
    std::vector<char> name_arena_;
    std::vector<char> lower_arena_;
    FrnTable frn_table_;
    uint64_t alive_files_ = 0;
    uint64_t alive_dirs_ = 0;
    uint64_t last_scan_us_ = 0;
};

/* Helper: ASCII-fast lowercase fold (safe for UTF-8 multibyte bytes) */
void utf8_ascii_tolower(const char* src, size_t len, char* dst);

} // namespace openshell
