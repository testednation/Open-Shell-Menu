/*
 * Open-Shell Zero-Dependency Reimplementation
 * Pure C17 NTFS $MFT Binary & Raw Volume Parser
 *
 * Implements direct local NTFS $MFT reading (like JAM UltraSearch & Voidtools
 * Everything): parses the NTFS BPB boot sector, extracts MFT Record #0's
 * non-resident $DATA runs (supporting arbitrary $MFT fragmentation), streams
 * aligned disk chunks, applies USA sector fixups, decodes $STANDARD_INFORMATION,
 * $FILE_NAME (with Win32/POSIX/DOS namespace priority and hard-link support),
 * and $DATA logical sizes.
 */
#include "openshell/mft_parser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <winioctl.h>
#else
#  include <errno.h>
#endif

/* --- Little-endian unaligned safe readers --- */

static inline uint16_t rd_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static inline uint32_t rd_u32(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static inline uint64_t rd_u64(const uint8_t *p) {
    return (uint64_t)rd_u32(p) | ((uint64_t)rd_u32(p + 4) << 32);
}

static inline void wr_u16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

/* --- UTF-16LE -> UTF-8 pure-C converter --- */

size_t os_utf16le_to_utf8(
    const uint16_t *src,
    size_t src_len,
    char *dst,
    size_t dst_cap)
{
    if (!dst || dst_cap == 0) return 0;
    size_t out = 0;
    size_t i = 0;
    while (i < src_len) {
        uint32_t cp = src[i++];
        if (cp >= 0xD800U && cp <= 0xDBFFU && i < src_len) {
            uint32_t lo = src[i];
            if (lo >= 0xDC00U && lo <= 0xDFFFU) {
                i++;
                cp = 0x10000U + (((cp - 0xD800U) << 10) | (lo - 0xDC00U));
            }
        }
        if (cp < 0x80U) {
            if (out + 1 >= dst_cap) break;
            dst[out++] = (char)cp;
        } else if (cp < 0x800U) {
            if (out + 2 >= dst_cap) break;
            dst[out++] = (char)(0xC0U | (cp >> 6));
            dst[out++] = (char)(0x80U | (cp & 0x3FU));
        } else if (cp < 0x10000U) {
            if (out + 3 >= dst_cap) break;
            dst[out++] = (char)(0xE0U | (cp >> 12));
            dst[out++] = (char)(0x80U | ((cp >> 6) & 0x3FU));
            dst[out++] = (char)(0x80U | (cp & 0x3FU));
        } else {
            if (out + 4 >= dst_cap) break;
            dst[out++] = (char)(0xF0U | (cp >> 18));
            dst[out++] = (char)(0x80U | ((cp >> 12) & 0x3FU));
            dst[out++] = (char)(0x80U | ((cp >> 6) & 0x3FU));
            dst[out++] = (char)(0x80U | (cp & 0x3FU));
        }
    }
    dst[out] = '\0';
    return out;
}

const char *os_mft_status_str(os_mft_status_t st) {
    switch (st) {
        case OS_MFT_OK:                 return "OK";
        case OS_MFT_ERR_INVALID_ARG:    return "Invalid argument";
        case OS_MFT_ERR_IO:             return "I/O error";
        case OS_MFT_ERR_ACCESS_DENIED:  return "Access denied (Administrator or MFT Service required)";
        case OS_MFT_ERR_NOT_NTFS:       return "Volume is not NTFS";
        case OS_MFT_ERR_CORRUPT_HEADER: return "Corrupt NTFS header";
        case OS_MFT_ERR_CORRUPT_FIXUP:  return "Corrupt NTFS USA fixup";
        case OS_MFT_ERR_OUT_OF_MEMORY:  return "Out of memory";
        case OS_MFT_ERR_CANCELLED:      return "Scan cancelled";
        case OS_MFT_ERR_UNSUPPORTED:    return "Unsupported NTFS layout";
        default:                        return "Unknown error";
    }
}

/* --- NTFS Boot Sector (VBR) Parser --- */

os_mft_status_t os_ntfs_parse_boot_sector(
    const uint8_t *sector,
    size_t sector_len,
    os_ntfs_boot_info_t *out_info)
{
    if (!sector || !out_info || sector_len < 512) {
        return OS_MFT_ERR_INVALID_ARG;
    }
    if (memcmp(sector + 3, "NTFS    ", 8) != 0) {
        return OS_MFT_ERR_NOT_NTFS;
    }

    uint16_t bps = rd_u16(sector + 11);
    uint8_t spc = sector[13];
    if (bps < 512 || (bps & (bps - 1)) != 0) {
        return OS_MFT_ERR_CORRUPT_HEADER;
    }
    if (spc == 0 || (spc & (spc - 1)) != 0) {
        return OS_MFT_ERR_CORRUPT_HEADER;
    }

    uint32_t bpc = (uint32_t)bps * (uint32_t)spc;
    int8_t raw_mft_rec = (int8_t)sector[64];
    int8_t raw_idx_blk = (int8_t)sector[68];

    uint32_t mft_rec_size = 0;
    if (raw_mft_rec > 0) {
        mft_rec_size = (uint32_t)raw_mft_rec * bpc;
    } else if (raw_mft_rec < 0 && (-raw_mft_rec) <= 16) {
        mft_rec_size = 1U << (uint32_t)(-raw_mft_rec);
    } else {
        return OS_MFT_ERR_CORRUPT_HEADER;
    }

    if (mft_rec_size < 512 || mft_rec_size > 65536) {
        return OS_MFT_ERR_UNSUPPORTED;
    }

    uint32_t idx_blk_size = 4096;
    if (raw_idx_blk > 0) {
        idx_blk_size = (uint32_t)raw_idx_blk * bpc;
    } else if (raw_idx_blk < 0 && (-raw_idx_blk) <= 16) {
        idx_blk_size = 1U << (uint32_t)(-raw_idx_blk);
    }

    memset(out_info, 0, sizeof(*out_info));
    out_info->bytes_per_sector = bps;
    out_info->sectors_per_cluster = spc;
    out_info->bytes_per_cluster = bpc;
    out_info->mft_record_size = mft_rec_size;
    out_info->index_block_size = idx_blk_size;
    out_info->total_sectors = rd_u64(sector + 40);
    out_info->mft_lcn = rd_u64(sector + 48);
    out_info->mft_mirr_lcn = rd_u64(sector + 56);
    out_info->mft_byte_offset = out_info->mft_lcn * (uint64_t)bpc;
    out_info->volume_serial = rd_u64(sector + 72);

    return OS_MFT_OK;
}

/* --- Update Sequence Array (USA) Sector Fixups --- */

os_mft_status_t os_ntfs_apply_usa_fixup(
    uint8_t *record_buf,
    size_t record_size)
{
    if (!record_buf || record_size < 512) {
        return OS_MFT_ERR_INVALID_ARG;
    }
    if (rd_u32(record_buf) != OS_NTFS_MFT_MAGIC) {
        return OS_MFT_ERR_CORRUPT_HEADER;
    }

    uint16_t usa_offset = rd_u16(record_buf + 4);
    uint16_t usa_count = rd_u16(record_buf + 6);
    if (usa_count < 2) {
        return OS_MFT_OK; /* No sectors to fix up */
    }
    if ((size_t)usa_offset + (size_t)usa_count * 2 > record_size) {
        return OS_MFT_ERR_CORRUPT_FIXUP;
    }

    uint16_t usn = rd_u16(record_buf + usa_offset);
    for (uint16_t s = 1; s < usa_count; ++s) {
        size_t sector_end = (size_t)s * OS_NTFS_SECTOR_SIZE_FIXUP - 2;
        if (sector_end + 2 > record_size) {
            return OS_MFT_ERR_CORRUPT_FIXUP;
        }
        uint16_t actual = rd_u16(record_buf + sector_end);
        if (actual != usn) {
            return OS_MFT_ERR_CORRUPT_FIXUP;
        }
        uint16_t orig = rd_u16(record_buf + usa_offset + (size_t)s * 2);
        wr_u16(record_buf + sector_end, orig);
    }
    return OS_MFT_OK;
}

/* --- Non-Resident Mapping Pairs (Data Runs) Decoder --- */

os_mft_status_t os_ntfs_decode_data_runs(
    const uint8_t *run_bytes,
    size_t run_bytes_len,
    os_ntfs_data_run_t *out_runs,
    size_t max_runs,
    size_t *out_count)
{
    if (!run_bytes || !out_runs || !out_count) {
        return OS_MFT_ERR_INVALID_ARG;
    }
    size_t pos = 0;
    size_t count = 0;
    int64_t current_lcn = 0;

    while (pos < run_bytes_len) {
        uint8_t hdr = run_bytes[pos++];
        if (hdr == 0) {
            break; /* End of mapping pairs */
        }
        uint8_t len_sz = hdr & 0x0FU;
        uint8_t off_sz = (hdr >> 4) & 0x0FU;
        if (len_sz == 0 || len_sz > 8 || off_sz > 8) {
            return OS_MFT_ERR_CORRUPT_HEADER;
        }
        if (pos + len_sz + off_sz > run_bytes_len) {
            return OS_MFT_ERR_CORRUPT_HEADER;
        }

        uint64_t clusters = 0;
        for (uint8_t i = 0; i < len_sz; ++i) {
            clusters |= ((uint64_t)run_bytes[pos + i]) << (8U * i);
        }
        pos += len_sz;

        bool is_sparse = (off_sz == 0);
        int64_t lcn_delta = 0;
        if (!is_sparse) {
            uint64_t raw = 0;
            for (uint8_t i = 0; i < off_sz; ++i) {
                raw |= ((uint64_t)run_bytes[pos + i]) << (8U * i);
            }
            /* Sign-extend from the highest bit of the off_sz-byte signed integer */
            if (off_sz < 8 && (run_bytes[pos + off_sz - 1] & 0x80U)) {
                raw |= (~0ULL) << (8U * off_sz);
            }
            lcn_delta = (int64_t)raw;
            pos += off_sz;
            current_lcn += lcn_delta;
            if (current_lcn < 0) {
                return OS_MFT_ERR_CORRUPT_HEADER;
            }
        }

        if (count < max_runs) {
            out_runs[count].lcn = is_sparse ? -1 : current_lcn;
            out_runs[count].cluster_count = clusters;
            out_runs[count].is_sparse = is_sparse;
            count++;
        } else {
            break;
        }
    }

    *out_count = count;
    return OS_MFT_OK;
}

/* --- Extract $DATA Runs from MFT Record #0 ($MFT itself) --- */

os_mft_status_t os_ntfs_extract_mft_data_runs(
    const uint8_t *mft0_record,
    size_t record_size,
    os_ntfs_data_run_t *out_runs,
    size_t max_runs,
    size_t *out_count,
    uint64_t *out_mft_real_size)
{
    if (!mft0_record || !out_runs || !out_count || record_size < 512 || record_size > 65536) {
        return OS_MFT_ERR_INVALID_ARG;
    }

    uint8_t tmp[4096];
    uint8_t *buf = tmp;
    uint8_t *heap_buf = NULL;
    if (record_size > sizeof(tmp)) {
        heap_buf = (uint8_t *)malloc(record_size);
        if (!heap_buf) return OS_MFT_ERR_OUT_OF_MEMORY;
        buf = heap_buf;
    }
    memcpy(buf, mft0_record, record_size);

    os_mft_status_t st = os_ntfs_apply_usa_fixup(buf, record_size);
    if (st != OS_MFT_OK) {
        free(heap_buf);
        return st;
    }

    uint16_t attr_off = rd_u16(buf + 20);
    uint32_t bytes_used = rd_u32(buf + 24);
    if (bytes_used > record_size) bytes_used = (uint32_t)record_size;

    *out_count = 0;
    if (out_mft_real_size) *out_mft_real_size = 0;

    size_t off = attr_off;
    while (off + 16 <= bytes_used) {
        uint32_t attr_type = rd_u32(buf + off);
        if (attr_type == OS_NTFS_ATTR_END) break;
        uint32_t attr_len = rd_u32(buf + off + 4);
        if (attr_len < 16 || off + attr_len > bytes_used) break;

        uint8_t non_resident = buf[off + 8];
        uint8_t name_len = buf[off + 9];

        if (attr_type == OS_NTFS_ATTR_DATA && name_len == 0 && non_resident != 0) {
            if (attr_len >= 64) {
                uint16_t runs_off = rd_u16(buf + off + 32);
                uint64_t real_size = rd_u64(buf + off + 48);
                if (out_mft_real_size) *out_mft_real_size = real_size;
                if (runs_off < attr_len) {
                    st = os_ntfs_decode_data_runs(
                        buf + off + runs_off,
                        attr_len - runs_off,
                        out_runs,
                        max_runs,
                        out_count);
                    free(heap_buf);
                    return st;
                }
            }
        }
        off += attr_len;
    }

    free(heap_buf);
    return OS_MFT_ERR_CORRUPT_HEADER;
}

/* --- Single MFT Record Parser --- */

typedef struct parsed_fname {
    uint64_t parent_frn;
    uint64_t creation_time;
    uint64_t modified_time;
    uint64_t real_size;
    uint32_t flags;
    uint8_t  ns;
    uint8_t  name_len;
    uint16_t name[256];
} parsed_fname_t;

os_mft_status_t os_ntfs_parse_mft_record(
    const uint8_t *record_buf,
    size_t record_size,
    uint64_t fallback_frn,
    bool apply_fixup,
    bool include_dos_only,
    os_mft_entry_cb callback,
    void *user_data,
    bool *out_in_use)
{
    if (out_in_use) *out_in_use = false;
    if (!record_buf || record_size < 512 || record_size > 65536) {
        return OS_MFT_ERR_INVALID_ARG;
    }

    if (rd_u32(record_buf) != OS_NTFS_MFT_MAGIC) {
        return OS_MFT_ERR_CORRUPT_HEADER;
    }

    uint8_t stack_buf[4096];
    uint8_t *heap_buf = NULL;
    const uint8_t *buf = record_buf;

    if (apply_fixup) {
        uint8_t *work = stack_buf;
        if (record_size > sizeof(stack_buf)) {
            heap_buf = (uint8_t *)malloc(record_size);
            if (!heap_buf) return OS_MFT_ERR_OUT_OF_MEMORY;
            work = heap_buf;
        }
        memcpy(work, record_buf, record_size);
        os_mft_status_t fx = os_ntfs_apply_usa_fixup(work, record_size);
        if (fx != OS_MFT_OK) {
            free(heap_buf);
            return fx;
        }
        buf = work;
    }

    uint16_t flags = rd_u16(buf + 22);
    if ((flags & OS_MFT_REC_IN_USE) == 0) {
        free(heap_buf);
        return OS_MFT_OK;
    }
    if (out_in_use) *out_in_use = true;

    uint16_t seq_num = rd_u16(buf + 16);
    uint16_t attr_off = rd_u16(buf + 20);
    uint32_t bytes_used = rd_u32(buf + 24);
    if (bytes_used > record_size) bytes_used = (uint32_t)record_size;

    uint64_t base_rec_raw = rd_u64(buf + 32);
    uint64_t base_frn = base_rec_raw & OS_NTFS_FRN_MASK;
    bool is_extension = (base_frn != 0);

    uint64_t frn = fallback_frn;
    if (attr_off >= 48) {
        uint32_t rec_num = rd_u32(buf + 44);
        /* NTFS 3.1 stores the 32-bit record index at offset 44; trust fallback if > 32-bit */
        if (fallback_frn <= 0xFFFFFFFFULL && rec_num != 0) {
            frn = (uint64_t)rec_num;
        }
    }

    bool is_dir = (flags & OS_MFT_REC_IS_DIRECTORY) != 0;

    bool has_std_info = false;
    uint64_t si_ctime = 0;
    uint64_t si_mtime = 0;
    uint32_t si_attrs = 0;

    bool has_data_size = false;
    uint64_t data_size = 0;

    /* Support up to 8 $FILE_NAME attributes per record (Win32 + DOS + hard links) */
    parsed_fname_t names[8];
    size_t name_count = 0;

    size_t off = attr_off;
    while (off + 16 <= bytes_used) {
        uint32_t attr_type = rd_u32(buf + off);
        if (attr_type == OS_NTFS_ATTR_END) break;
        uint32_t attr_len = rd_u32(buf + off + 4);
        if (attr_len < 16 || off + attr_len > bytes_used) break;

        uint8_t non_resident = buf[off + 8];
        uint8_t attr_name_len = buf[off + 9];

        if (attr_type == OS_NTFS_ATTR_STANDARD_INFO && non_resident == 0) {
            uint32_t val_len = rd_u32(buf + off + 16);
            uint16_t val_off = rd_u16(buf + off + 20);
            if ((size_t)val_off + 36 <= attr_len && val_len >= 36) {
                const uint8_t *v = buf + off + val_off;
                si_ctime = rd_u64(v + 0);
                si_mtime = rd_u64(v + 8);
                si_attrs = rd_u32(v + 32);
                has_std_info = true;
            }
        } else if (attr_type == OS_NTFS_ATTR_FILE_NAME && non_resident == 0) {
            uint32_t val_len = rd_u32(buf + off + 16);
            uint16_t val_off = rd_u16(buf + off + 20);
            if ((size_t)val_off + 66 <= attr_len && val_len >= 66 && name_count < 8) {
                const uint8_t *v = buf + off + val_off;
                uint8_t fn_len = v[64];
                if ((size_t)val_off + 66 + (size_t)fn_len * 2 <= attr_len) {
                    parsed_fname_t *fn = &names[name_count++];
                    fn->parent_frn = rd_u64(v + 0) & OS_NTFS_FRN_MASK;
                    fn->creation_time = rd_u64(v + 8);
                    fn->modified_time = rd_u64(v + 16);
                    fn->real_size = rd_u64(v + 48);
                    fn->flags = rd_u32(v + 56);
                    fn->ns = v[65];
                    fn->name_len = fn_len;
                    for (uint8_t k = 0; k < fn_len; ++k) {
                        fn->name[k] = rd_u16(v + 66 + (size_t)k * 2);
                    }
                    fn->name[fn_len] = 0;
                }
            }
        } else if (attr_type == OS_NTFS_ATTR_DATA && attr_name_len == 0) {
            if (non_resident == 0) {
                uint32_t val_len = rd_u32(buf + off + 16);
                data_size = val_len;
                has_data_size = true;
            } else if (attr_len >= 56) {
                uint64_t lowest_vcn = rd_u64(buf + off + 16);
                if (lowest_vcn == 0) {
                    data_size = rd_u64(buf + off + 48);
                    has_data_size = true;
                }
            }
        }

        off += attr_len;
    }

    /* Emit entries: skip DOS-only 8.3 aliases if a non-DOS name exists for same parent */
    bool has_non_dos = false;
    for (size_t i = 0; i < name_count; ++i) {
        if (names[i].ns != OS_NTFS_NS_DOS) {
            has_non_dos = true;
            break;
        }
    }

    os_mft_status_t ret = OS_MFT_OK;
    if (callback) {
        for (size_t i = 0; i < name_count; ++i) {
            const parsed_fname_t *fn = &names[i];
            if (fn->ns == OS_NTFS_NS_DOS) {
                if (has_non_dos || !include_dos_only) {
                    continue;
                }
            }
            if (fn->name_len == 0) continue;

            os_mft_entry_t entry;
            memset(&entry, 0, sizeof(entry));
            entry.frn = frn;
            entry.parent_frn = fn->parent_frn;
            entry.sequence_number = seq_num;
            entry.file_size = has_data_size ? data_size : fn->real_size;
            entry.creation_time = has_std_info ? si_ctime : fn->creation_time;
            entry.modified_time = has_std_info ? si_mtime : fn->modified_time;
            entry.attributes = has_std_info ? si_attrs : fn->flags;
            if (is_dir) {
                entry.attributes |= OS_FILE_ATTR_DIRECTORY;
                entry.file_size = 0;
            }
            entry.name_namespace = fn->ns;
            entry.is_directory = is_dir;
            entry.is_extension = is_extension;
            entry.base_frn = base_frn;
            entry.name_utf16_len = fn->name_len;
            memcpy(entry.name_utf16, fn->name, ((size_t)fn->name_len + 1) * sizeof(uint16_t));
            entry.name_utf8_len = os_utf16le_to_utf8(
                entry.name_utf16, entry.name_utf16_len,
                entry.name_utf8, sizeof(entry.name_utf8));

            if (!callback(&entry, user_data)) {
                ret = OS_MFT_ERR_CANCELLED;
                break;
            }
        }
    }

    free(heap_buf);
    return ret;
}

/* --- Internal helper to filter & account emitted entries --- */

typedef struct scan_ctx {
    os_mft_entry_cb user_cb;
    void *user_data;
    bool include_meta;
    os_mft_scan_stats_t *stats;
} scan_ctx_t;

static bool scan_trampoline(const os_mft_entry_t *entry, void *ud) {
    scan_ctx_t *ctx = (scan_ctx_t *)ud;
    /* Keep root FRN 5 (".") for directory tree anchoring; optionally filter other system records < 16 */
    if (!ctx->include_meta && entry->frn != OS_NTFS_ROOT_FRN) {
        if (entry->frn < 16 || (entry->name_utf8_len > 0 && entry->name_utf8[0] == '$' && entry->parent_frn == OS_NTFS_ROOT_FRN && entry->frn < 24)) {
            if (ctx->stats) ctx->stats->records_skipped_meta++;
            return true;
        }
    }
    if (ctx->stats) {
        if (entry->is_directory) ctx->stats->dirs_emitted++;
        else ctx->stats->files_emitted++;
    }
    return ctx->user_cb ? ctx->user_cb(entry, ctx->user_data) : true;
}

/* Cross-platform 64-bit file seek */
static int file_seek64(FILE *fp, uint64_t offset) {
#ifdef _WIN32
    return _fseeki64(fp, (long long)offset, SEEK_SET);
#else
    return fseeko(fp, (off_t)offset, SEEK_SET);
#endif
}

/* --- Scan a Raw NTFS Disk Image / Volume File --- */

os_mft_status_t os_mft_scan_raw_volume_file(
    const char *volume_path_utf8,
    const os_mft_scan_options_t *options,
    os_mft_entry_cb callback,
    void *user_data,
    os_mft_scan_stats_t *out_stats)
{
    if (!volume_path_utf8) return OS_MFT_ERR_INVALID_ARG;

    os_mft_scan_stats_t stats;
    memset(&stats, 0, sizeof(stats));

    bool include_meta = options ? options->include_system_metafiles : false;
    bool include_dos = options ? options->include_dos_only_names : false;
    uint32_t chunk_sz = (options && options->chunk_bytes >= 65536) ? options->chunk_bytes : (2U * 1024U * 1024U);
    volatile int *cancel = options ? options->cancel_flag : NULL;

    FILE *fp = fopen(volume_path_utf8, "rb");
    if (!fp) {
        return OS_MFT_ERR_IO;
    }

    uint8_t boot[512];
    if (fread(boot, 1, sizeof(boot), fp) != sizeof(boot)) {
        fclose(fp);
        return OS_MFT_ERR_IO;
    }
    stats.bytes_read += sizeof(boot);

    os_ntfs_boot_info_t info;
    os_mft_status_t st = os_ntfs_parse_boot_sector(boot, sizeof(boot), &info);
    if (st != OS_MFT_OK) {
        fclose(fp);
        return st;
    }

    /* Read MFT Record #0 ($MFT) to retrieve the complete data-run map */
    uint8_t *mft0 = (uint8_t *)malloc(info.mft_record_size);
    if (!mft0) {
        fclose(fp);
        return OS_MFT_ERR_OUT_OF_MEMORY;
    }
    if (file_seek64(fp, info.mft_byte_offset) != 0 ||
        fread(mft0, 1, info.mft_record_size, fp) != info.mft_record_size) {
        free(mft0);
        fclose(fp);
        return OS_MFT_ERR_IO;
    }
    stats.bytes_read += info.mft_record_size;

    os_ntfs_data_run_t runs[512];
    size_t run_count = 0;
    uint64_t mft_real_size = 0;
    st = os_ntfs_extract_mft_data_runs(mft0, info.mft_record_size, runs, 512, &run_count, &mft_real_size);
    free(mft0);
    if (st != OS_MFT_OK || run_count == 0) {
        fclose(fp);
        return st != OS_MFT_OK ? st : OS_MFT_ERR_CORRUPT_HEADER;
    }
    stats.data_runs_count = run_count;

    /* Align chunk size to mft_record_size */
    chunk_sz = (chunk_sz / info.mft_record_size) * info.mft_record_size;
    if (chunk_sz < info.mft_record_size) chunk_sz = info.mft_record_size;

    uint8_t *buf = (uint8_t *)malloc(chunk_sz);
    if (!buf) {
        fclose(fp);
        return OS_MFT_ERR_OUT_OF_MEMORY;
    }

    scan_ctx_t ctx;
    ctx.user_cb = callback;
    ctx.user_data = user_data;
    ctx.include_meta = include_meta;
    ctx.stats = &stats;

    uint64_t current_frn = 0;
    uint64_t remaining_mft_bytes = mft_real_size;
    st = OS_MFT_OK;

    for (size_t r = 0; r < run_count && st == OS_MFT_OK; ++r) {
        uint64_t run_bytes = runs[r].cluster_count * (uint64_t)info.bytes_per_cluster;
        if (mft_real_size > 0 && run_bytes > remaining_mft_bytes) {
            run_bytes = remaining_mft_bytes;
        }
        if (runs[r].is_sparse) {
            current_frn += run_bytes / info.mft_record_size;
            if (mft_real_size > 0) remaining_mft_bytes -= run_bytes;
            continue;
        }

        uint64_t disk_off = (uint64_t)runs[r].lcn * (uint64_t)info.bytes_per_cluster;
        if (file_seek64(fp, disk_off) != 0) {
            st = OS_MFT_ERR_IO;
            break;
        }

        uint64_t run_left = run_bytes;
        while (run_left >= info.mft_record_size && st == OS_MFT_OK) {
            if (cancel && *cancel) {
                st = OS_MFT_ERR_CANCELLED;
                break;
            }
            size_t to_read = (run_left > chunk_sz) ? (size_t)chunk_sz : (size_t)run_left;
            to_read = (to_read / info.mft_record_size) * info.mft_record_size;
            size_t got = fread(buf, 1, to_read, fp);
            stats.bytes_read += got;
            size_t recs = got / info.mft_record_size;
            if (recs == 0) {
                st = OS_MFT_ERR_IO;
                break;
            }

            for (size_t k = 0; k < recs; ++k) {
                if (cancel && *cancel) {
                    st = OS_MFT_ERR_CANCELLED;
                    break;
                }
                const uint8_t *rec = buf + k * info.mft_record_size;
                stats.records_total++;
                bool in_use = false;
                os_mft_status_t rst = os_ntfs_parse_mft_record(
                    rec, info.mft_record_size, current_frn, true, include_dos,
                    scan_trampoline, &ctx, &in_use);
                if (in_use) stats.records_in_use++;
                if (rst == OS_MFT_ERR_CANCELLED) {
                    st = OS_MFT_ERR_CANCELLED;
                    break;
                } else if (rst != OS_MFT_OK) {
                    stats.records_corrupt++;
                }
                current_frn++;
            }

            run_left -= (uint64_t)recs * info.mft_record_size;
            if (mft_real_size > 0) {
                uint64_t consumed = (uint64_t)recs * info.mft_record_size;
                remaining_mft_bytes = (remaining_mft_bytes > consumed) ? (remaining_mft_bytes - consumed) : 0;
            }
        }
    }

    free(buf);
    fclose(fp);
    if (out_stats) *out_stats = stats;
    return st;
}

/* --- Scan a Standalone Raw $MFT Binary File --- */

os_mft_status_t os_mft_scan_mft_file(
    const char *mft_path_utf8,
    uint32_t record_size,
    const os_mft_scan_options_t *options,
    os_mft_entry_cb callback,
    void *user_data,
    os_mft_scan_stats_t *out_stats)
{
    if (!mft_path_utf8) return OS_MFT_ERR_INVALID_ARG;

    os_mft_scan_stats_t stats;
    memset(&stats, 0, sizeof(stats));

    bool include_meta = options ? options->include_system_metafiles : false;
    bool include_dos = options ? options->include_dos_only_names : false;
    uint32_t chunk_sz = (options && options->chunk_bytes >= 65536) ? options->chunk_bytes : (2U * 1024U * 1024U);
    volatile int *cancel = options ? options->cancel_flag : NULL;

    FILE *fp = fopen(mft_path_utf8, "rb");
    if (!fp) return OS_MFT_ERR_IO;

    /* Auto-detect record size from record #0 bytes_allocated if caller passed 0 */
    if (record_size == 0) {
        uint8_t hdr[48];
        if (fread(hdr, 1, sizeof(hdr), fp) != sizeof(hdr)) {
            fclose(fp);
            return OS_MFT_ERR_IO;
        }
        if (rd_u32(hdr) == OS_NTFS_MFT_MAGIC) {
            uint32_t alloc = rd_u32(hdr + 28);
            if (alloc >= 512 && alloc <= 65536 && (alloc & (alloc - 1)) == 0) {
                record_size = alloc;
            }
        }
        if (record_size == 0) record_size = 1024;
        rewind(fp);
    }

    chunk_sz = (chunk_sz / record_size) * record_size;
    if (chunk_sz < record_size) chunk_sz = record_size;

    uint8_t *buf = (uint8_t *)malloc(chunk_sz);
    if (!buf) {
        fclose(fp);
        return OS_MFT_ERR_OUT_OF_MEMORY;
    }

    scan_ctx_t ctx;
    ctx.user_cb = callback;
    ctx.user_data = user_data;
    ctx.include_meta = include_meta;
    ctx.stats = &stats;

    uint64_t current_frn = 0;
    os_mft_status_t st = OS_MFT_OK;

    for (;;) {
        if (cancel && *cancel) {
            st = OS_MFT_ERR_CANCELLED;
            break;
        }
        size_t got = fread(buf, 1, chunk_sz, fp);
        if (got < record_size) break;
        stats.bytes_read += got;
        size_t recs = got / record_size;

        for (size_t k = 0; k < recs; ++k) {
            if (cancel && *cancel) {
                st = OS_MFT_ERR_CANCELLED;
                break;
            }
            const uint8_t *rec = buf + k * record_size;
            stats.records_total++;
            bool in_use = false;
            os_mft_status_t rst = os_ntfs_parse_mft_record(
                rec, record_size, current_frn, true, include_dos,
                scan_trampoline, &ctx, &in_use);
            if (in_use) stats.records_in_use++;
            if (rst == OS_MFT_ERR_CANCELLED) {
                st = OS_MFT_ERR_CANCELLED;
                break;
            } else if (rst != OS_MFT_OK) {
                stats.records_corrupt++;
            }
            current_frn++;
        }
        if (st != OS_MFT_OK) break;
    }

    free(buf);
    fclose(fp);
    if (out_stats) *out_stats = stats;
    return st;
}

/* --- Windows-Native Raw Volume ($MFT) & FSCTL_ENUM_USN_DATA Scanners --- */

#ifdef _WIN32

static os_mft_status_t win32_read_exact_at(HANDLE hVol, uint64_t offset, void *buf, DWORD len) {
    LARGE_INTEGER li;
    li.QuadPart = (LONGLONG)offset;
    if (!SetFilePointerEx(hVol, li, NULL, FILE_BEGIN)) {
        return OS_MFT_ERR_IO;
    }
    DWORD got = 0;
    if (!ReadFile(hVol, buf, len, &got, NULL) || got < len) {
        return OS_MFT_ERR_IO;
    }
    return OS_MFT_OK;
}

os_mft_status_t os_mft_scan_win32_volume(
    wchar_t drive_letter,
    const os_mft_scan_options_t *options,
    os_mft_entry_cb callback,
    void *user_data,
    os_mft_scan_stats_t *out_stats)
{
    os_mft_scan_stats_t stats;
    memset(&stats, 0, sizeof(stats));

    bool include_meta = options ? options->include_system_metafiles : false;
    bool include_dos = options ? options->include_dos_only_names : false;
    uint32_t chunk_sz = (options && options->chunk_bytes >= 65536) ? options->chunk_bytes : (4U * 1024U * 1024U);
    volatile int *cancel = options ? options->cancel_flag : NULL;

    wchar_t vol_path[16];
    vol_path[0] = L'\\'; vol_path[1] = L'\\'; vol_path[2] = L'.'; vol_path[3] = L'\\';
    vol_path[4] = drive_letter; vol_path[5] = L':'; vol_path[6] = L'\0';

    HANDLE hVol = CreateFileW(
        vol_path,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        OPEN_EXISTING,
        FILE_FLAG_SEQUENTIAL_SCAN,
        NULL);
    if (hVol == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        return (err == ERROR_ACCESS_DENIED) ? OS_MFT_ERR_ACCESS_DENIED : OS_MFT_ERR_IO;
    }

    /* Sector-aligned 4096-byte buffer for VBR read (works on both 512B and 4KB sector drives) */
    uint8_t *boot_buf = (uint8_t *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!boot_buf) {
        CloseHandle(hVol);
        return OS_MFT_ERR_OUT_OF_MEMORY;
    }

    DWORD got = 0;
    if (!ReadFile(hVol, boot_buf, 4096, &got, NULL) || got < 512) {
        VirtualFree(boot_buf, 0, MEM_RELEASE);
        CloseHandle(hVol);
        return OS_MFT_ERR_IO;
    }
    stats.bytes_read += got;

    os_ntfs_boot_info_t info;
    os_mft_status_t st = os_ntfs_parse_boot_sector(boot_buf, 512, &info);
    VirtualFree(boot_buf, 0, MEM_RELEASE);
    if (st != OS_MFT_OK) {
        CloseHandle(hVol);
        return st;
    }

    /* Read MFT Record #0 (aligned to cluster/sector size) */
    DWORD mft0_read_sz = (info.bytes_per_cluster > info.mft_record_size)
        ? info.bytes_per_cluster : info.mft_record_size;
    uint8_t *mft0_buf = (uint8_t *)VirtualAlloc(NULL, mft0_read_sz, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!mft0_buf) {
        CloseHandle(hVol);
        return OS_MFT_ERR_OUT_OF_MEMORY;
    }

    st = win32_read_exact_at(hVol, info.mft_byte_offset, mft0_buf, mft0_read_sz);
    if (st != OS_MFT_OK) {
        VirtualFree(mft0_buf, 0, MEM_RELEASE);
        CloseHandle(hVol);
        return st;
    }
    stats.bytes_read += mft0_read_sz;

    os_ntfs_data_run_t runs[1024];
    size_t run_count = 0;
    uint64_t mft_real_size = 0;
    st = os_ntfs_extract_mft_data_runs(mft0_buf, info.mft_record_size, runs, 1024, &run_count, &mft_real_size);
    VirtualFree(mft0_buf, 0, MEM_RELEASE);
    if (st != OS_MFT_OK || run_count == 0) {
        CloseHandle(hVol);
        return st != OS_MFT_OK ? st : OS_MFT_ERR_CORRUPT_HEADER;
    }
    stats.data_runs_count = run_count;

    /* Align chunk size to bytes_per_cluster & mft_record_size */
    uint32_t align = (info.bytes_per_cluster > info.mft_record_size)
        ? info.bytes_per_cluster : info.mft_record_size;
    chunk_sz = (chunk_sz / align) * align;
    if (chunk_sz < align) chunk_sz = align;

    uint8_t *buf = (uint8_t *)VirtualAlloc(NULL, chunk_sz, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!buf) {
        CloseHandle(hVol);
        return OS_MFT_ERR_OUT_OF_MEMORY;
    }

    scan_ctx_t ctx;
    ctx.user_cb = callback;
    ctx.user_data = user_data;
    ctx.include_meta = include_meta;
    ctx.stats = &stats;

    uint64_t current_frn = 0;
    uint64_t remaining_mft_bytes = mft_real_size;
    st = OS_MFT_OK;

    for (size_t r = 0; r < run_count && st == OS_MFT_OK; ++r) {
        uint64_t run_bytes = runs[r].cluster_count * (uint64_t)info.bytes_per_cluster;
        if (mft_real_size > 0 && run_bytes > remaining_mft_bytes) {
            run_bytes = remaining_mft_bytes;
        }
        if (runs[r].is_sparse) {
            current_frn += run_bytes / info.mft_record_size;
            if (mft_real_size > 0) remaining_mft_bytes -= run_bytes;
            continue;
        }

        LARGE_INTEGER li;
        li.QuadPart = (LONGLONG)((uint64_t)runs[r].lcn * (uint64_t)info.bytes_per_cluster);
        if (!SetFilePointerEx(hVol, li, NULL, FILE_BEGIN)) {
            st = OS_MFT_ERR_IO;
            break;
        }

        uint64_t run_left = run_bytes;
        while (run_left >= info.mft_record_size && st == OS_MFT_OK) {
            if (cancel && *cancel) {
                st = OS_MFT_ERR_CANCELLED;
                break;
            }
            DWORD to_read = (run_left > chunk_sz) ? (DWORD)chunk_sz : (DWORD)run_left;
            /* Ensure sector alignment for raw volume ReadFile */
            DWORD rem = to_read % info.bytes_per_sector;
            if (rem != 0) to_read += (info.bytes_per_sector - rem);
            if (to_read > chunk_sz) to_read = chunk_sz;

            DWORD bytes_got = 0;
            if (!ReadFile(hVol, buf, to_read, &bytes_got, NULL) || bytes_got < info.mft_record_size) {
                st = OS_MFT_ERR_IO;
                break;
            }
            stats.bytes_read += bytes_got;

            uint64_t valid_bytes = (bytes_got > run_left) ? run_left : (uint64_t)bytes_got;
            size_t recs = (size_t)(valid_bytes / info.mft_record_size);
            for (size_t k = 0; k < recs; ++k) {
                if (cancel && *cancel) {
                    st = OS_MFT_ERR_CANCELLED;
                    break;
                }
                const uint8_t *rec = buf + k * info.mft_record_size;
                stats.records_total++;
                bool in_use = false;
                os_mft_status_t rst = os_ntfs_parse_mft_record(
                    rec, info.mft_record_size, current_frn, true, include_dos,
                    scan_trampoline, &ctx, &in_use);
                if (in_use) stats.records_in_use++;
                if (rst == OS_MFT_ERR_CANCELLED) {
                    st = OS_MFT_ERR_CANCELLED;
                    break;
                } else if (rst != OS_MFT_OK) {
                    stats.records_corrupt++;
                }
                current_frn++;
            }

            uint64_t consumed = (uint64_t)recs * info.mft_record_size;
            run_left -= consumed;
            if (mft_real_size > 0) {
                remaining_mft_bytes = (remaining_mft_bytes > consumed) ? (remaining_mft_bytes - consumed) : 0;
            }
        }
    }

    VirtualFree(buf, 0, MEM_RELEASE);
    CloseHandle(hVol);
    if (out_stats) *out_stats = stats;
    return st;
}

/* Kernel-assisted FSCTL_ENUM_USN_DATA MFT enumeration (Voidtools Everything fast path) */
os_mft_status_t os_mft_scan_win32_usn_enum(
    wchar_t drive_letter,
    const os_mft_scan_options_t *options,
    os_mft_entry_cb callback,
    void *user_data,
    os_mft_scan_stats_t *out_stats)
{
    os_mft_scan_stats_t stats;
    memset(&stats, 0, sizeof(stats));

    bool include_meta = options ? options->include_system_metafiles : false;
    volatile int *cancel = options ? options->cancel_flag : NULL;

    wchar_t vol_path[16];
    vol_path[0] = L'\\'; vol_path[1] = L'\\'; vol_path[2] = L'.'; vol_path[3] = L'\\';
    vol_path[4] = drive_letter; vol_path[5] = L':'; vol_path[6] = L'\0';

    HANDLE hVol = CreateFileW(
        vol_path,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        OPEN_EXISTING,
        0,
        NULL);
    if (hVol == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        return (err == ERROR_ACCESS_DENIED) ? OS_MFT_ERR_ACCESS_DENIED : OS_MFT_ERR_IO;
    }

    /* Query journal to obtain max USN (if absent, MAXLONGLONG still works for FSCTL_ENUM_USN_DATA) */
    USN_JOURNAL_DATA journal;
    memset(&journal, 0, sizeof(journal));
    DWORD br = 0;
    USN high_usn = 0x7FFFFFFFFFFFFFFFLL;
    if (DeviceIoControl(hVol, FSCTL_QUERY_USN_JOURNAL, NULL, 0, &journal, sizeof(journal), &br, NULL)) {
        high_usn = journal.NextUsn;
    }

    const DWORD BUF_SZ = 256U * 1024U;
    uint8_t *buf = (uint8_t *)VirtualAlloc(NULL, BUF_SZ, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!buf) {
        CloseHandle(hVol);
        return OS_MFT_ERR_OUT_OF_MEMORY;
    }

    MFT_ENUM_DATA med;
    memset(&med, 0, sizeof(med));
    med.StartFileReferenceNumber = 0;
    med.LowUsn = 0;
    med.HighUsn = high_usn;

    scan_ctx_t ctx;
    ctx.user_cb = callback;
    ctx.user_data = user_data;
    ctx.include_meta = include_meta;
    ctx.stats = &stats;

    os_mft_status_t st = OS_MFT_OK;

    while (DeviceIoControl(hVol, FSCTL_ENUM_USN_DATA, &med, sizeof(med), buf, BUF_SZ, &br, NULL)) {
        if (cancel && *cancel) {
            st = OS_MFT_ERR_CANCELLED;
            break;
        }
        stats.bytes_read += br;
        if (br <= sizeof(USN)) break;

        DWORD offset = sizeof(USN);
        while (offset + sizeof(USN_RECORD) <= br) {
            const USN_RECORD *rec = (const USN_RECORD *)(buf + offset);
            if (rec->RecordLength == 0 || offset + rec->RecordLength > br) break;

            stats.records_total++;
            stats.records_in_use++;

            if (rec->MajorVersion == 2 && rec->FileNameLength > 0) {
                os_mft_entry_t entry;
                memset(&entry, 0, sizeof(entry));
                entry.frn = rec->FileReferenceNumber & OS_NTFS_FRN_MASK;
                entry.parent_frn = rec->ParentFileReferenceNumber & OS_NTFS_FRN_MASK;
                entry.sequence_number = (uint16_t)(rec->FileReferenceNumber >> 48);
                entry.attributes = rec->FileAttributes;
                entry.is_directory = (rec->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                entry.modified_time = (uint64_t)rec->TimeStamp.QuadPart;
                entry.name_namespace = OS_NTFS_NS_WIN32;

                size_t chars = rec->FileNameLength / 2;
                if (chars > 255) chars = 255;
                entry.name_utf16_len = (uint16_t)chars;
                const uint8_t *fn_ptr = (const uint8_t *)rec + rec->FileNameOffset;
                for (size_t c = 0; c < chars; ++c) {
                    entry.name_utf16[c] = rd_u16(fn_ptr + c * 2);
                }
                entry.name_utf16[chars] = 0;
                entry.name_utf8_len = os_utf16le_to_utf8(
                    entry.name_utf16, entry.name_utf16_len,
                    entry.name_utf8, sizeof(entry.name_utf8));

                if (!scan_trampoline(&entry, &ctx)) {
                    st = OS_MFT_ERR_CANCELLED;
                    break;
                }
            }
            offset += rec->RecordLength;
        }
        if (st != OS_MFT_OK) break;

        med.StartFileReferenceNumber = *(const DWORDLONG *)buf;
    }

    VirtualFree(buf, 0, MEM_RELEASE);
    CloseHandle(hVol);
    if (out_stats) *out_stats = stats;
    return st;
}

#endif /* _WIN32 */
