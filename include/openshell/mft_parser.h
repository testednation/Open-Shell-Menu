/*
 * Open-Shell Zero-Dependency Reimplementation
 * Pure C17 NTFS $MFT Binary & Raw Volume Parser (UltraSearch / Everything style)
 *
 * Zero third-party dependencies. Compiles cleanly on Windows (MSVC / MinGW-w64)
 * and POSIX/Linux (for offline $MFT parsing and automated verification).
 */
#ifndef OPENSHELL_MFT_PARSER_H
#define OPENSHELL_MFT_PARSER_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Standard NTFS constants */
#define OS_NTFS_ROOT_FRN            5ULL
#define OS_NTFS_FRN_MASK            0x0000FFFFFFFFFFFFULL
#define OS_NTFS_MFT_MAGIC           0x454C4946U /* "FILE" little-endian */
#define OS_NTFS_SECTOR_SIZE_FIXUP   512U

/* MFT record header flags */
#define OS_MFT_REC_IN_USE           0x0001U
#define OS_MFT_REC_IS_DIRECTORY     0x0002U
#define OS_MFT_REC_IS_EXTENSION     0x0004U
#define OS_MFT_REC_SPECIAL_INDEX    0x0008U

/* NTFS attribute types */
#define OS_NTFS_ATTR_STANDARD_INFO  0x00000010U
#define OS_NTFS_ATTR_ATTR_LIST      0x00000020U
#define OS_NTFS_ATTR_FILE_NAME      0x00000030U
#define OS_NTFS_ATTR_DATA           0x00000080U
#define OS_NTFS_ATTR_END            0xFFFFFFFFU

/* $FILE_NAME namespace values */
#define OS_NTFS_NS_POSIX            0U
#define OS_NTFS_NS_WIN32            1U
#define OS_NTFS_NS_DOS              2U
#define OS_NTFS_NS_WIN32_AND_DOS    3U

/* Win32 / NTFS standard file attribute bits */
#define OS_FILE_ATTR_READONLY       0x00000001U
#define OS_FILE_ATTR_HIDDEN         0x00000002U
#define OS_FILE_ATTR_SYSTEM         0x00000004U
#define OS_FILE_ATTR_DIRECTORY      0x00000010U
#define OS_FILE_ATTR_ARCHIVE        0x00000020U
#define OS_FILE_ATTR_REPARSE_POINT  0x00000400U
#define OS_FILE_ATTR_COMPRESSED     0x00000800U

typedef enum os_mft_status {
    OS_MFT_OK = 0,
    OS_MFT_ERR_INVALID_ARG = -1,
    OS_MFT_ERR_IO = -2,
    OS_MFT_ERR_ACCESS_DENIED = -3,
    OS_MFT_ERR_NOT_NTFS = -4,
    OS_MFT_ERR_CORRUPT_HEADER = -5,
    OS_MFT_ERR_CORRUPT_FIXUP = -6,
    OS_MFT_ERR_OUT_OF_MEMORY = -7,
    OS_MFT_ERR_CANCELLED = -8,
    OS_MFT_ERR_UNSUPPORTED = -9
} os_mft_status_t;

/* Parsed NTFS Boot Sector (BPB) geometry */
typedef struct os_ntfs_boot_info {
    uint16_t bytes_per_sector;
    uint8_t  sectors_per_cluster;
    uint32_t bytes_per_cluster;
    uint32_t mft_record_size;
    uint32_t index_block_size;
    uint64_t total_sectors;
    uint64_t mft_lcn;
    uint64_t mft_mirr_lcn;
    uint64_t mft_byte_offset;
    uint64_t volume_serial;
} os_ntfs_boot_info_t;

/* Decoded non-resident NTFS data run (extent on disk) */
typedef struct os_ntfs_data_run {
    int64_t  lcn;            /* Starting Logical Cluster Number (-1 for sparse) */
    uint64_t cluster_count;  /* Number of clusters in this run */
    bool     is_sparse;
} os_ntfs_data_run_t;

/* Single extracted file/directory entry from an MFT record */
typedef struct os_mft_entry {
    uint64_t frn;               /* 48-bit File Reference Number (record index) */
    uint64_t parent_frn;        /* 48-bit Parent Directory FRN */
    uint16_t sequence_number;   /* Record reuse sequence number */
    uint64_t file_size;         /* Logical file size in bytes (from $DATA or $FILE_NAME) */
    uint64_t creation_time;     /* Windows FILETIME (100ns ticks since 1601-01-01) */
    uint64_t modified_time;     /* Windows FILETIME */
    uint32_t attributes;        /* NTFS/Win32 file attribute flags */
    uint8_t  name_namespace;    /* OS_NTFS_NS_* */
    bool     is_directory;
    bool     is_extension;      /* True if base_mft_record != 0 */
    uint64_t base_frn;          /* Base FRN if extension record */
    uint16_t name_utf16_len;    /* Length in UTF-16 code units (0..255) */
    uint16_t name_utf16[256];   /* Filename in UTF-16LE (NUL-terminated) */
    char     name_utf8[768];    /* Filename converted to UTF-8 (NUL-terminated) */
    size_t   name_utf8_len;     /* Byte length of name_utf8 */
} os_mft_entry_t;

/* Scan statistics reported during / after an MFT parse */
typedef struct os_mft_scan_stats {
    uint64_t records_total;
    uint64_t records_in_use;
    uint64_t files_emitted;
    uint64_t dirs_emitted;
    uint64_t records_skipped_meta;
    uint64_t records_corrupt;
    uint64_t data_runs_count;
    uint64_t bytes_read;
} os_mft_scan_stats_t;

/* Callback invoked for each parsed in-use MFT entry. Return false to cancel scan. */
typedef bool (*os_mft_entry_cb)(const os_mft_entry_t *entry, void *user_data);

/* Scan options */
typedef struct os_mft_scan_options {
    bool     include_system_metafiles; /* Include records 0..15 ($MFT, $LogFile, etc.) */
    bool     include_dos_only_names;   /* Include pure DOS 8.3 names when no Win32 name exists */
    uint32_t chunk_bytes;              /* Read buffer chunk size (0 = default 2 MiB) */
    volatile int *cancel_flag;         /* Optional atomic/volatile cancel flag (non-zero stops) */
} os_mft_scan_options_t;

/* --- Low-level parsing primitives (usable on raw buffers & synthetic tests) --- */

/* Parse a 512-byte NTFS Volume Boot Record (VBR) into os_ntfs_boot_info_t. */
os_mft_status_t os_ntfs_parse_boot_sector(
    const uint8_t *sector,
    size_t sector_len,
    os_ntfs_boot_info_t *out_info);

/* Apply NTFS Update Sequence Array (USA) sector fixups in-place on an MFT record. */
os_mft_status_t os_ntfs_apply_usa_fixup(
    uint8_t *record_buf,
    size_t record_size);

/* Decode NTFS non-resident mapping pairs (data runs) into caller-provided array. */
os_mft_status_t os_ntfs_decode_data_runs(
    const uint8_t *run_bytes,
    size_t run_bytes_len,
    os_ntfs_data_run_t *out_runs,
    size_t max_runs,
    size_t *out_count);

/*
 * Parse a single MFT record buffer (already USA-fixed or raw; if apply_fixup is true,
 * operates on a stack/temp copy so caller's buffer is not mutated).
 * Emits 1 entry for normal files, or multiple entries if the record has hard links
 * (multiple non-DOS $FILE_NAME attributes).
 */
os_mft_status_t os_ntfs_parse_mft_record(
    const uint8_t *record_buf,
    size_t record_size,
    uint64_t fallback_frn,
    bool apply_fixup,
    bool include_dos_only,
    os_mft_entry_cb callback,
    void *user_data,
    bool *out_in_use);

/* Extract non-resident $DATA runs from MFT Record #0 ($MFT itself). */
os_mft_status_t os_ntfs_extract_mft_data_runs(
    const uint8_t *mft0_record,
    size_t record_size,
    os_ntfs_data_run_t *out_runs,
    size_t max_runs,
    size_t *out_count,
    uint64_t *out_mft_real_size);

/* Convert UTF-16LE code units to NUL-terminated UTF-8 string (pure C, zero deps). */
size_t os_utf16le_to_utf8(
    const uint16_t *src,
    size_t src_len,
    char *dst,
    size_t dst_cap);

/* --- High-level scanners --- */

/*
 * Scan a raw NTFS disk image or Windows raw volume file (containing VBR at offset 0
 * followed by NTFS clusters and fragmented $MFT).
 * On Windows, path can be "\\\\.\\C:" (requires elevated/service rights) OR a raw .img file.
 * On Linux/POSIX, path can be a raw NTFS image file or block device.
 */
os_mft_status_t os_mft_scan_raw_volume_file(
    const char *volume_path_utf8,
    const os_mft_scan_options_t *options,
    os_mft_entry_cb callback,
    void *user_data,
    os_mft_scan_stats_t *out_stats);

/*
 * Scan a standalone dumped raw $MFT file (sequence of contiguous 1024-byte or
 * custom-sized FILE records with no boot sector).
 */
os_mft_status_t os_mft_scan_mft_file(
    const char *mft_path_utf8,
    uint32_t record_size, /* 0 = auto-detect from record 0 (default 1024) */
    const os_mft_scan_options_t *options,
    os_mft_entry_cb callback,
    void *user_data,
    os_mft_scan_stats_t *out_stats);

#ifdef _WIN32
/*
 * Windows-native raw volume scanner using CreateFileW("\\\\.\\X:") with aligned
 * ReadFile streaming, plus optional fallback to FSCTL_ENUM_USN_DATA.
 */
os_mft_status_t os_mft_scan_win32_volume(
    wchar_t drive_letter,
    const os_mft_scan_options_t *options,
    os_mft_entry_cb callback,
    void *user_data,
    os_mft_scan_stats_t *out_stats);

/*
 * Windows-native FSCTL_ENUM_USN_DATA scanner (fast kernel MFT enumeration,
 * identical to Voidtools Everything's USN enumeration path).
 */
os_mft_status_t os_mft_scan_win32_usn_enum(
    wchar_t drive_letter,
    const os_mft_scan_options_t *options,
    os_mft_entry_cb callback,
    void *user_data,
    os_mft_scan_stats_t *out_stats);
#endif

const char *os_mft_status_str(os_mft_status_t st);

#ifdef __cplusplus
}
#endif

#endif /* OPENSHELL_MFT_PARSER_H */
