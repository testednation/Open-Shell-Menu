/*
 * Open-Shell Zero-Dependency Reimplementation
 * In-Memory NTFS $MFT Index, Path Reconstructor & Live USN Updater
 */
#include "openshell/mft_index.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <winioctl.h>
#else
#  include <dirent.h>
#  include <sys/stat.h>
#endif

namespace openshell {

/* --- ASCII-fast lowercase fold (preserves UTF-8 continuation/lead bytes) --- */

void utf8_ascii_tolower(const char* src, size_t len, char* dst) {
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = static_cast<unsigned char>(src[i]);
        if (c >= 'A' && c <= 'Z') {
            dst[i] = static_cast<char>(c + ('a' - 'A'));
        } else {
            dst[i] = static_cast<char>(c);
        }
    }
    dst[len] = '\0';
}

/* --- Open-Addressed FRN Hash Table --- */

uint64_t FrnTable::hash64(uint64_t x) {
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebULL;
    x ^= x >> 31;
    return x;
}

void FrnTable::clear() {
    slots_.clear();
    count_ = 0;
}

void FrnTable::reserve(size_t expected_entries) {
    size_t cap = 64;
    while (cap < expected_entries * 2) cap <<= 1;
    if (cap > slots_.size()) {
        rehash(cap);
    }
}

void FrnTable::rehash(size_t new_cap) {
    std::vector<Slot> old = std::move(slots_);
    slots_.assign(new_cap, Slot{});
    count_ = 0;
    size_t mask = new_cap - 1;
    for (const auto& s : old) {
        if (s.state != 1) continue;
        size_t idx = static_cast<size_t>(hash64(s.key)) & mask;
        while (slots_[idx].state == 1) {
            idx = (idx + 1) & mask;
        }
        slots_[idx] = s;
        count_++;
    }
}

void FrnTable::put(uint8_t vol_idx, uint64_t frn, uint32_t rec_idx) {
    if (slots_.empty()) {
        rehash(1024);
    } else if ((count_ + 1) * 10 >= slots_.size() * 7) {
        rehash(slots_.size() * 2);
    }
    uint64_t k = make_key(vol_idx, frn);
    size_t mask = slots_.size() - 1;
    size_t idx = static_cast<size_t>(hash64(k)) & mask;
    size_t first_tomb = static_cast<size_t>(-1);

    for (;;) {
        Slot& s = slots_[idx];
        if (s.state == 0) {
            size_t target = (first_tomb != static_cast<size_t>(-1)) ? first_tomb : idx;
            slots_[target].key = k;
            slots_[target].val = rec_idx;
            slots_[target].state = 1;
            count_++;
            return;
        }
        if (s.state == 1 && s.key == k) {
            s.val = rec_idx;
            return;
        }
        if (s.state == 2 && first_tomb == static_cast<size_t>(-1)) {
            first_tomb = idx;
        }
        idx = (idx + 1) & mask;
    }
}

bool FrnTable::get(uint8_t vol_idx, uint64_t frn, uint32_t& out_rec_idx) const {
    if (slots_.empty()) return false;
    uint64_t k = make_key(vol_idx, frn);
    size_t mask = slots_.size() - 1;
    size_t idx = static_cast<size_t>(hash64(k)) & mask;
    for (;;) {
        const Slot& s = slots_[idx];
        if (s.state == 0) return false;
        if (s.state == 1 && s.key == k) {
            out_rec_idx = s.val;
            return true;
        }
        idx = (idx + 1) & mask;
    }
}

bool FrnTable::erase(uint8_t vol_idx, uint64_t frn) {
    if (slots_.empty()) return false;
    uint64_t k = make_key(vol_idx, frn);
    size_t mask = slots_.size() - 1;
    size_t idx = static_cast<size_t>(hash64(k)) & mask;
    for (;;) {
        Slot& s = slots_[idx];
        if (s.state == 0) return false;
        if (s.state == 1 && s.key == k) {
            s.state = 2;
            count_--;
            return true;
        }
        idx = (idx + 1) & mask;
    }
}

/* --- MftIndex Implementation --- */

MftIndex::MftIndex() {
    name_arena_.push_back('\0');
    lower_arena_.push_back('\0');
}

MftIndex::~MftIndex() = default;

void MftIndex::clear() {
    ScopedLock lock(mtx_);
    volumes_.clear();
    records_.clear();
    name_arena_.assign(1, '\0');
    lower_arena_.assign(1, '\0');
    frn_table_.clear();
    alive_files_ = 0;
    alive_dirs_ = 0;
    last_scan_us_ = 0;
}

uint8_t MftIndex::add_volume(char drive_letter, const std::string& root_prefix, const std::string& mode) {
    ScopedLock lock(mtx_);
    VolumeInfo vi;
    vi.drive_letter = drive_letter;
    vi.root_prefix = root_prefix;
    vi.source_mode = mode;
    uint8_t idx = static_cast<uint8_t>(volumes_.size());
    volumes_.push_back(vi);
    return idx;
}

uint32_t MftIndex::append_name_pair(const char* name_utf8, size_t len, uint32_t& out_lower_off) {
    uint32_t off = static_cast<uint32_t>(name_arena_.size());
    name_arena_.insert(name_arena_.end(), name_utf8, name_utf8 + len);
    name_arena_.push_back('\0');

    out_lower_off = static_cast<uint32_t>(lower_arena_.size());
    lower_arena_.resize(out_lower_off + len + 1);
    utf8_ascii_tolower(name_utf8, len, lower_arena_.data() + out_lower_off);
    return off;
}

void MftIndex::upsert_unlocked(uint8_t volume_idx, const os_mft_entry_t& entry) {
    if (volume_idx >= volumes_.size()) return;

    uint32_t lower_off = 0;
    uint32_t name_off = append_name_pair(entry.name_utf8, entry.name_utf8_len, lower_off);

    IndexRecord rec;
    rec.frn = entry.frn;
    rec.parent_frn = entry.parent_frn;
    rec.file_size = entry.file_size;
    rec.modified_time = entry.modified_time;
    rec.attributes = entry.attributes;
    rec.name_offset = name_off;
    rec.lower_offset = lower_off;
    rec.name_len = static_cast<uint16_t>(entry.name_utf8_len);
    rec.volume_idx = volume_idx;
    rec.flags = static_cast<uint8_t>(0x01U | (entry.is_directory ? 0x02U : 0x00U));

    /* Check if this FRN is already present (e.g. hard link or update) */
    uint32_t existing = 0;
    bool found = frn_table_.get(volume_idx, entry.frn, existing);
    if (found && existing < records_.size()) {
        IndexRecord& old = records_[existing];
        /* If same parent & same name, update in-place; if hard link (different parent/name), add new record */
        const char* old_name = name_arena_.data() + old.name_offset;
        if (old.parent_frn == entry.parent_frn &&
            old.name_len == rec.name_len &&
            std::memcmp(old_name, entry.name_utf8, rec.name_len) == 0) {
            if (!old.alive()) {
                if (rec.is_directory()) { alive_dirs_++; volumes_[volume_idx].total_dirs++; }
                else { alive_files_++; volumes_[volume_idx].total_files++; }
            }
            old = rec;
            return;
        }
        /* Hard link: keep primary in frn_table_ (important for directories), still append link */
        records_.push_back(rec);
        if (rec.is_directory()) { alive_dirs_++; volumes_[volume_idx].total_dirs++; }
        else { alive_files_++; volumes_[volume_idx].total_files++; }
        return;
    }

    uint32_t new_idx = static_cast<uint32_t>(records_.size());
    records_.push_back(rec);
    frn_table_.put(volume_idx, entry.frn, new_idx);
    if (rec.is_directory()) {
        alive_dirs_++;
        volumes_[volume_idx].total_dirs++;
    } else {
        alive_files_++;
        volumes_[volume_idx].total_files++;
    }
}

void MftIndex::upsert_entry(uint8_t volume_idx, const os_mft_entry_t& entry) {
    ScopedLock lock(mtx_);
    upsert_unlocked(volume_idx, entry);
}

void MftIndex::apply_create(
    uint8_t volume_idx,
    uint64_t frn,
    uint64_t parent_frn,
    const char* name_utf8,
    bool is_dir,
    uint64_t file_size,
    uint64_t modified_time,
    uint32_t attributes)
{
    if (!name_utf8 || !name_utf8[0]) return;
    os_mft_entry_t e;
    std::memset(&e, 0, sizeof(e));
    e.frn = frn & OS_NTFS_FRN_MASK;
    e.parent_frn = parent_frn & OS_NTFS_FRN_MASK;
    e.file_size = is_dir ? 0 : file_size;
    e.modified_time = modified_time;
    e.attributes = attributes | (is_dir ? OS_FILE_ATTR_DIRECTORY : 0U);
    e.is_directory = is_dir;
    size_t len = std::strlen(name_utf8);
    if (len >= sizeof(e.name_utf8)) len = sizeof(e.name_utf8) - 1;
    std::memcpy(e.name_utf8, name_utf8, len);
    e.name_utf8[len] = '\0';
    e.name_utf8_len = len;

    ScopedLock lock(mtx_);
    upsert_unlocked(volume_idx, e);
}

void MftIndex::apply_rename(
    uint8_t volume_idx,
    uint64_t frn,
    uint64_t new_parent_frn,
    const char* new_name_utf8,
    uint64_t modified_time)
{
    if (!new_name_utf8 || !new_name_utf8[0]) return;
    ScopedLock lock(mtx_);
    uint32_t idx = 0;
    if (!frn_table_.get(volume_idx, frn & OS_NTFS_FRN_MASK, idx) || idx >= records_.size()) {
        return;
    }
    IndexRecord& rec = records_[idx];
    size_t len = std::strlen(new_name_utf8);
    uint32_t lower_off = 0;
    uint32_t name_off = append_name_pair(new_name_utf8, len, lower_off);
    rec.parent_frn = new_parent_frn & OS_NTFS_FRN_MASK;
    rec.name_offset = name_off;
    rec.lower_offset = lower_off;
    rec.name_len = static_cast<uint16_t>(len);
    if (modified_time != 0) rec.modified_time = modified_time;
    if (!rec.alive()) {
        rec.flags |= 0x01U;
        if (rec.is_directory()) { alive_dirs_++; volumes_[volume_idx].total_dirs++; }
        else { alive_files_++; volumes_[volume_idx].total_files++; }
    }
}

void MftIndex::apply_delete(uint8_t volume_idx, uint64_t frn) {
    ScopedLock lock(mtx_);
    uint32_t idx = 0;
    if (!frn_table_.get(volume_idx, frn & OS_NTFS_FRN_MASK, idx) || idx >= records_.size()) {
        return;
    }
    IndexRecord& rec = records_[idx];
    if (rec.alive()) {
        rec.flags &= static_cast<uint8_t>(~0x01U);
        if (rec.is_directory()) {
            if (alive_dirs_ > 0) alive_dirs_--;
            if (volumes_[volume_idx].total_dirs > 0) volumes_[volume_idx].total_dirs--;
        } else {
            if (alive_files_ > 0) alive_files_--;
            if (volumes_[volume_idx].total_files > 0) volumes_[volume_idx].total_files--;
        }
    }
    frn_table_.erase(volume_idx, frn & OS_NTFS_FRN_MASK);
}

/* --- Path Reconstruction (Parent FRN Chain) --- */

std::string MftIndex::build_parent_path(uint32_t record_idx) const {
    if (record_idx >= records_.size()) return {};
    const IndexRecord& start = records_[record_idx];
    if (start.volume_idx >= volumes_.size()) return {};
    const VolumeInfo& vol = volumes_[start.volume_idx];

    /* Collect ancestor components bottom-up with cycle guard (max 128 levels) */
    const char* parts[128];
    uint16_t lens[128];
    int depth = 0;

    uint64_t cur_parent = start.parent_frn;
    while (cur_parent != OS_NTFS_ROOT_FRN && cur_parent != 0 && depth < 128) {
        uint32_t pidx = 0;
        if (!frn_table_.get(start.volume_idx, cur_parent, pidx) || pidx >= records_.size()) {
            break;
        }
        const IndexRecord& prec = records_[pidx];
        if (prec.frn == OS_NTFS_ROOT_FRN || prec.frn == prec.parent_frn) {
            break;
        }
        /* Guard against self/short cycles */
        parts[depth] = name_arena_.data() + prec.name_offset;
        lens[depth] = prec.name_len;
        depth++;
        if (prec.parent_frn == cur_parent) break;
        cur_parent = prec.parent_frn;
    }

    size_t total_len = vol.root_prefix.size();
    for (int i = 0; i < depth; ++i) total_len += lens[i] + 1;

    std::string out;
    out.reserve(total_len);
    out.append(vol.root_prefix);
    char sep = (vol.root_prefix.find('/') != std::string::npos && vol.root_prefix.find('\\') == std::string::npos) ? '/' : '\\';
    if (!out.empty() && out.back() != '\\' && out.back() != '/') {
        out.push_back(sep);
    }
    for (int i = depth - 1; i >= 0; --i) {
        out.append(parts[i], lens[i]);
        if (i > 0) out.push_back(sep);
    }
    return out;
}

std::string MftIndex::build_full_path(uint32_t record_idx) const {
    if (record_idx >= records_.size()) return {};
    const IndexRecord& rec = records_[record_idx];
    if (rec.frn == OS_NTFS_ROOT_FRN && rec.volume_idx < volumes_.size()) {
        return volumes_[rec.volume_idx].root_prefix;
    }
    std::string parent = build_parent_path(record_idx);
    char sep = (!parent.empty() && parent.find('/') != std::string::npos && parent.find('\\') == std::string::npos) ? '/' : '\\';
    if (!parent.empty() && parent.back() != '\\' && parent.back() != '/') {
        parent.push_back(sep);
    }
    parent.append(name_arena_.data() + rec.name_offset, rec.name_len);
    return parent;
}

IndexStats MftIndex::stats() const {
    ScopedLock lock(mtx_);
    IndexStats s;
    s.volume_count = volumes_.size();
    s.total_records = records_.size();
    s.alive_files = alive_files_;
    s.alive_dirs = alive_dirs_;
    s.arena_bytes = name_arena_.size() + lower_arena_.size();
    s.last_scan_us = last_scan_us_;
    return s;
}

/* --- Callback glue for C MFT parser --- */

namespace {
struct LoaderBind {
    MftIndex* self;
    uint8_t vol_idx;
    std::vector<os_mft_entry_t> batch;
};

static bool loader_cb(const os_mft_entry_t* entry, void* ud) {
    auto* b = static_cast<LoaderBind*>(ud);
    b->batch.push_back(*entry);
    if (b->batch.size() >= 4096) {
        for (const auto& e : b->batch) {
            b->self->upsert_entry(b->vol_idx, e);
        }
        b->batch.clear();
    }
    return true;
}
} // namespace

os_mft_status_t MftIndex::load_from_raw_volume_file(
    char drive_letter,
    const std::string& volume_path,
    const os_mft_scan_options_t* opts)
{
    uint64_t t0 = monotonic_us();
    std::string root;
    root.push_back(drive_letter);
    root.append(":\\");
    uint8_t vidx = add_volume(drive_letter, root, "MFT_RAW");

    LoaderBind bind{this, vidx, {}};
    bind.batch.reserve(4096);
    os_mft_scan_stats_t st_stats{};
    os_mft_status_t st = os_mft_scan_raw_volume_file(volume_path.c_str(), opts, loader_cb, &bind, &st_stats);
    for (const auto& e : bind.batch) {
        upsert_entry(vidx, e);
    }

    uint64_t elapsed = monotonic_us() - t0;
    ScopedLock lock(mtx_);
    volumes_[vidx].scan_time_us = elapsed;
    last_scan_us_ = elapsed;
    return st;
}

os_mft_status_t MftIndex::load_from_mft_file(
    char drive_letter,
    const std::string& mft_path,
    uint32_t record_size,
    const os_mft_scan_options_t* opts)
{
    uint64_t t0 = monotonic_us();
    std::string root;
    root.push_back(drive_letter);
    root.append(":\\");
    uint8_t vidx = add_volume(drive_letter, root, "MFT_FILE");

    LoaderBind bind{this, vidx, {}};
    bind.batch.reserve(4096);
    os_mft_scan_stats_t st_stats{};
    os_mft_status_t st = os_mft_scan_mft_file(mft_path.c_str(), record_size, opts, loader_cb, &bind, &st_stats);
    for (const auto& e : bind.batch) {
        upsert_entry(vidx, e);
    }

    uint64_t elapsed = monotonic_us() - t0;
    ScopedLock lock(mtx_);
    volumes_[vidx].scan_time_us = elapsed;
    last_scan_us_ = elapsed;
    return st;
}

/* --- Cross-Platform Directory Walker Fallback (Unprivileged) --- */

bool MftIndex::load_from_directory_walk(
    char drive_letter,
    const std::string& root_dir,
    size_t max_entries)
{
    uint64_t t0 = monotonic_us();
    std::string prefix = root_dir;
    if (prefix.empty()) return false;
    uint8_t vidx = add_volume(drive_letter, prefix, "FS_WALK");

    struct WalkItem {
        std::string path;
        uint64_t frn;
    };
    std::vector<WalkItem> stack;
    stack.push_back({prefix, OS_NTFS_ROOT_FRN});

    uint64_t next_frn = 100;
    size_t count = 0;

    while (!stack.empty() && count < max_entries) {
        WalkItem cur = std::move(stack.back());
        stack.pop_back();

#ifdef _WIN32
        std::string pattern = cur.path;
        if (!pattern.empty() && pattern.back() != '\\' && pattern.back() != '/') {
            pattern.push_back('\\');
        }
        pattern.push_back('*');

        int wlen = MultiByteToWideChar(CP_UTF8, 0, pattern.c_str(), -1, nullptr, 0);
        if (wlen <= 0) continue;
        std::wstring wpat(static_cast<size_t>(wlen), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, pattern.c_str(), -1, &wpat[0], wlen);

        WIN32_FIND_DATAW fd{};
        HANDLE hFind = FindFirstFileExW(
            wpat.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (hFind == INVALID_HANDLE_VALUE) {
            hFind = FindFirstFileW(wpat.c_str(), &fd);
        }
        if (hFind == INVALID_HANDLE_VALUE) continue;

        do {
            if (fd.cFileName[0] == L'.' &&
                (fd.cFileName[1] == L'\0' || (fd.cFileName[1] == L'.' && fd.cFileName[2] == L'\0'))) {
                continue;
            }
            char name_utf8[768];
            int ulen = WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name_utf8, sizeof(name_utf8), nullptr, nullptr);
            if (ulen <= 1) continue;

            bool is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            bool is_reparse = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
            uint64_t fsz = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
            uint64_t mtime = (static_cast<uint64_t>(fd.ftLastWriteTime.dwHighDateTime) << 32) |
                             fd.ftLastWriteTime.dwLowDateTime;
            uint64_t my_frn = next_frn++;
            apply_create(vidx, my_frn, cur.frn, name_utf8, is_dir, fsz, mtime, fd.dwFileAttributes);
            count++;

            if (is_dir && !is_reparse && count < max_entries) {
                std::string child = cur.path;
                if (!child.empty() && child.back() != '\\' && child.back() != '/') child.push_back('\\');
                child.append(name_utf8);
                stack.push_back({std::move(child), my_frn});
            }
        } while (count < max_entries && FindNextFileW(hFind, &fd));
        FindClose(hFind);
#else
        DIR* dir = opendir(cur.path.c_str());
        if (!dir) continue;
        struct dirent* de = nullptr;
        while (count < max_entries && (de = readdir(dir)) != nullptr) {
            if (de->d_name[0] == '.' &&
                (de->d_name[1] == '\0' || (de->d_name[1] == '.' && de->d_name[2] == '\0'))) {
                continue;
            }
            std::string child = cur.path;
            if (!child.empty() && child.back() != '/') child.push_back('/');
            child.append(de->d_name);

            struct stat st{};
            if (lstat(child.c_str(), &st) != 0) continue;
            bool is_dir = S_ISDIR(st.st_mode);
            bool is_link = S_ISLNK(st.st_mode);
            uint64_t fsz = is_dir ? 0 : static_cast<uint64_t>(st.st_size);
            /* Convert POSIX epoch seconds to Windows FILETIME */
            uint64_t mtime = (static_cast<uint64_t>(st.st_mtime) + 11644473600ULL) * 10000000ULL;
            uint64_t my_frn = next_frn++;
            apply_create(vidx, my_frn, cur.frn, de->d_name, is_dir, fsz, mtime,
                         is_dir ? OS_FILE_ATTR_DIRECTORY : OS_FILE_ATTR_ARCHIVE);
            count++;

            if (is_dir && !is_link && count < max_entries) {
                stack.push_back({std::move(child), my_frn});
            }
        }
        closedir(dir);
#endif
    }

    uint64_t elapsed = monotonic_us() - t0;
    ScopedLock lock(mtx_);
    volumes_[vidx].scan_time_us = elapsed;
    last_scan_us_ = elapsed;
    return count > 0;
}

/* --- Windows Live NTFS Volume Scanner & USN Journal Poller --- */

#ifdef _WIN32

os_mft_status_t MftIndex::index_win32_drive(
    char drive_letter,
    bool prefer_raw_mft,
    const os_mft_scan_options_t* opts)
{
    uint64_t t0 = monotonic_us();
    char upper = (drive_letter >= 'a' && drive_letter <= 'z')
        ? static_cast<char>(drive_letter - 'a' + 'A') : drive_letter;

    std::string root;
    root.push_back(upper);
    root.append(":\\");

    /* Query current USN Journal cursor BEFORE scanning so we never miss concurrent changes */
    uint64_t j_id = 0;
    int64_t j_next_usn = 0;
    {
        wchar_t vol_path[16] = { L'\\', L'\\', L'.', L'\\', static_cast<wchar_t>(upper), L':', L'\0' };
        HANDLE hVol = CreateFileW(vol_path, GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, 0, nullptr);
        if (hVol != INVALID_HANDLE_VALUE) {
            USN_JOURNAL_DATA jd{};
            DWORD br = 0;
            if (DeviceIoControl(hVol, FSCTL_QUERY_USN_JOURNAL, nullptr, 0, &jd, sizeof(jd), &br, nullptr)) {
                j_id = jd.UsnJournalID;
                j_next_usn = jd.NextUsn;
            }
            CloseHandle(hVol);
        }
    }

    uint8_t vidx = add_volume(upper, root, prefer_raw_mft ? "MFT_RAW" : "USN_ENUM");

    LoaderBind bind{this, vidx, {}};
    bind.batch.reserve(4096);
    os_mft_scan_stats_t st_stats{};
    os_mft_status_t st = OS_MFT_ERR_IO;

    if (prefer_raw_mft) {
        st = os_mft_scan_win32_volume(static_cast<wchar_t>(upper), opts, loader_cb, &bind, &st_stats);
        if (st != OS_MFT_OK && st != OS_MFT_ERR_CANCELLED) {
            bind.batch.clear();
            {
                ScopedLock lock(mtx_);
                volumes_[vidx].source_mode = "USN_ENUM";
            }
            st = os_mft_scan_win32_usn_enum(static_cast<wchar_t>(upper), opts, loader_cb, &bind, &st_stats);
        }
    } else {
        st = os_mft_scan_win32_usn_enum(static_cast<wchar_t>(upper), opts, loader_cb, &bind, &st_stats);
        if (st != OS_MFT_OK && st != OS_MFT_ERR_CANCELLED) {
            bind.batch.clear();
            {
                ScopedLock lock(mtx_);
                volumes_[vidx].source_mode = "MFT_RAW";
            }
            st = os_mft_scan_win32_volume(static_cast<wchar_t>(upper), opts, loader_cb, &bind, &st_stats);
        }
    }

    for (const auto& e : bind.batch) {
        upsert_entry(vidx, e);
    }

    uint64_t elapsed = monotonic_us() - t0;
    ScopedLock lock(mtx_);
    volumes_[vidx].scan_time_us = elapsed;
    volumes_[vidx].usn_journal_id = j_id;
    volumes_[vidx].last_usn = j_next_usn;
    last_scan_us_ = elapsed;
    return st;
}

size_t MftIndex::index_all_win32_ntfs_drives(bool prefer_raw_mft, const os_mft_scan_options_t* opts) {
    wchar_t drives[512] = {};
    DWORD len = GetLogicalDriveStringsW(511, drives);
    size_t indexed = 0;
    for (wchar_t* p = drives; p < drives + len && *p; p += wcslen(p) + 1) {
        UINT dtype = GetDriveTypeW(p);
        if (dtype != DRIVE_FIXED && dtype != DRIVE_REMOVABLE) continue;
        wchar_t fs_name[32] = {};
        if (!GetVolumeInformationW(p, nullptr, 0, nullptr, nullptr, nullptr, fs_name, 31)) {
            continue;
        }
        if (_wcsicmp(fs_name, L"NTFS") != 0) continue;
        char letter = static_cast<char>(p[0]);
        if (index_win32_drive(letter, prefer_raw_mft, opts) == OS_MFT_OK) {
            indexed++;
        }
    }
    return indexed;
}

size_t MftIndex::poll_win32_usn_updates(uint8_t volume_idx) {
    char letter = 0;
    uint64_t j_id = 0;
    int64_t start_usn = 0;
    {
        ScopedLock lock(mtx_);
        if (volume_idx >= volumes_.size()) return 0;
        if (volumes_[volume_idx].usn_journal_id == 0) return 0;
        letter = volumes_[volume_idx].drive_letter;
        j_id = volumes_[volume_idx].usn_journal_id;
        start_usn = volumes_[volume_idx].last_usn;
    }

    wchar_t vol_path[16] = { L'\\', L'\\', L'.', L'\\', static_cast<wchar_t>(letter), L':', L'\0' };
    HANDLE hVol = CreateFileW(vol_path, GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, 0, nullptr);
    if (hVol == INVALID_HANDLE_VALUE) return 0;

    READ_USN_JOURNAL_DATA ruj{};
    ruj.StartUsn = start_usn;
    ruj.ReasonMask = USN_REASON_FILE_CREATE | USN_REASON_FILE_DELETE |
                     USN_REASON_RENAME_NEW_NAME | USN_REASON_DATA_EXTEND |
                     USN_REASON_DATA_TRUNCATION | USN_REASON_CLOSE;
    ruj.ReturnOnlyOnClose = 0;
    ruj.Timeout = 0;
    ruj.BytesToWaitFor = 0;
    ruj.UsnJournalID = j_id;

    uint8_t buf[65536];
    DWORD br = 0;
    size_t events = 0;

    while (DeviceIoControl(hVol, FSCTL_READ_USN_JOURNAL, &ruj, sizeof(ruj), buf, sizeof(buf), &br, nullptr)) {
        if (br <= sizeof(USN)) break;
        USN next_usn = *reinterpret_cast<const USN*>(buf);
        DWORD off = sizeof(USN);
        while (off + sizeof(USN_RECORD) <= br) {
            const auto* rec = reinterpret_cast<const USN_RECORD*>(buf + off);
            if (rec->RecordLength == 0 || off + rec->RecordLength > br) break;
            if (rec->MajorVersion == 2 && rec->FileNameLength > 0) {
                uint64_t frn = rec->FileReferenceNumber & OS_NTFS_FRN_MASK;
                uint64_t pfrn = rec->ParentFileReferenceNumber & OS_NTFS_FRN_MASK;
                bool is_dir = (rec->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                uint64_t ts = static_cast<uint64_t>(rec->TimeStamp.QuadPart);

                char name_utf8[768];
                size_t chars = rec->FileNameLength / 2;
                if (chars > 255) chars = 255;
                uint16_t u16[256];
                std::memcpy(u16, reinterpret_cast<const uint8_t*>(rec) + rec->FileNameOffset, chars * 2);
                os_utf16le_to_utf8(u16, chars, name_utf8, sizeof(name_utf8));

                if (rec->Reason & USN_REASON_FILE_DELETE) {
                    apply_delete(volume_idx, frn);
                    events++;
                } else if (rec->Reason & USN_REASON_RENAME_NEW_NAME) {
                    apply_rename(volume_idx, frn, pfrn, name_utf8, ts);
                    events++;
                } else if (rec->Reason & USN_REASON_FILE_CREATE) {
                    apply_create(volume_idx, frn, pfrn, name_utf8, is_dir, 0, ts, rec->FileAttributes);
                    events++;
                }
            }
            off += rec->RecordLength;
        }
        if (next_usn == ruj.StartUsn) break;
        ruj.StartUsn = next_usn;
        ScopedLock lock(mtx_);
        volumes_[volume_idx].last_usn = next_usn;
    }

    CloseHandle(hVol);
    return events;
}

#endif /* _WIN32 */

/* --- Binary Snapshot Persistence (.osdb) --- */

namespace {
struct SnapshotHeader {
    uint32_t magic;       /* 'OSDB' = 0x4244534F */
    uint32_t version;     /* 1 */
    uint32_t vol_count;
    uint32_t rec_count;
    uint64_t name_arena_sz;
    uint64_t lower_arena_sz;
};
constexpr uint32_t OSDB_MAGIC = 0x4244534FU;
constexpr uint32_t OSDB_VERSION = 1U;
} // namespace

bool MftIndex::save_snapshot(const std::string& path) const {
    ScopedLock lock(mtx_);
    FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;

    SnapshotHeader hdr{};
    hdr.magic = OSDB_MAGIC;
    hdr.version = OSDB_VERSION;
    hdr.vol_count = static_cast<uint32_t>(volumes_.size());
    hdr.rec_count = static_cast<uint32_t>(records_.size());
    hdr.name_arena_sz = name_arena_.size();
    hdr.lower_arena_sz = lower_arena_.size();

    if (std::fwrite(&hdr, sizeof(hdr), 1, fp) != 1) { std::fclose(fp); return false; }

    for (const auto& v : volumes_) {
        uint8_t dl = static_cast<uint8_t>(v.drive_letter);
        uint32_t plen = static_cast<uint32_t>(v.root_prefix.size());
        uint32_t mlen = static_cast<uint32_t>(v.source_mode.size());
        std::fwrite(&dl, 1, 1, fp);
        std::fwrite(&plen, sizeof(plen), 1, fp);
        std::fwrite(v.root_prefix.data(), 1, plen, fp);
        std::fwrite(&mlen, sizeof(mlen), 1, fp);
        std::fwrite(v.source_mode.data(), 1, mlen, fp);
        std::fwrite(&v.usn_journal_id, sizeof(v.usn_journal_id), 1, fp);
        std::fwrite(&v.last_usn, sizeof(v.last_usn), 1, fp);
    }

    if (!records_.empty()) {
        if (std::fwrite(records_.data(), sizeof(IndexRecord), records_.size(), fp) != records_.size()) {
            std::fclose(fp); return false;
        }
    }
    if (!name_arena_.empty()) {
        if (std::fwrite(name_arena_.data(), 1, name_arena_.size(), fp) != name_arena_.size()) {
            std::fclose(fp); return false;
        }
    }
    if (!lower_arena_.empty()) {
        if (std::fwrite(lower_arena_.data(), 1, lower_arena_.size(), fp) != lower_arena_.size()) {
            std::fclose(fp); return false;
        }
    }
    std::fclose(fp);
    return true;
}

bool MftIndex::load_snapshot(const std::string& path) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;

    SnapshotHeader hdr{};
    if (std::fread(&hdr, sizeof(hdr), 1, fp) != 1 ||
        hdr.magic != OSDB_MAGIC || hdr.version != OSDB_VERSION ||
        hdr.vol_count > 64 || hdr.rec_count > 50000000U) {
        std::fclose(fp);
        return false;
    }

    std::vector<VolumeInfo> vols(hdr.vol_count);
    for (uint32_t i = 0; i < hdr.vol_count; ++i) {
        uint8_t dl = 0;
        uint32_t plen = 0, mlen = 0;
        if (std::fread(&dl, 1, 1, fp) != 1) { std::fclose(fp); return false; }
        if (std::fread(&plen, sizeof(plen), 1, fp) != 1 || plen > 1024) { std::fclose(fp); return false; }
        vols[i].drive_letter = static_cast<char>(dl);
        vols[i].root_prefix.resize(plen);
        if (plen && std::fread(&vols[i].root_prefix[0], 1, plen, fp) != plen) { std::fclose(fp); return false; }
        if (std::fread(&mlen, sizeof(mlen), 1, fp) != 1 || mlen > 64) { std::fclose(fp); return false; }
        vols[i].source_mode.resize(mlen);
        if (mlen && std::fread(&vols[i].source_mode[0], 1, mlen, fp) != mlen) { std::fclose(fp); return false; }
        if (std::fread(&vols[i].usn_journal_id, sizeof(uint64_t), 1, fp) != 1) { std::fclose(fp); return false; }
        if (std::fread(&vols[i].last_usn, sizeof(int64_t), 1, fp) != 1) { std::fclose(fp); return false; }
    }

    std::vector<IndexRecord> recs(hdr.rec_count);
    if (hdr.rec_count && std::fread(recs.data(), sizeof(IndexRecord), hdr.rec_count, fp) != hdr.rec_count) {
        std::fclose(fp); return false;
    }
    std::vector<char> na(static_cast<size_t>(hdr.name_arena_sz));
    if (hdr.name_arena_sz && std::fread(na.data(), 1, na.size(), fp) != na.size()) {
        std::fclose(fp); return false;
    }
    std::vector<char> la(static_cast<size_t>(hdr.lower_arena_sz));
    if (hdr.lower_arena_sz && std::fread(la.data(), 1, la.size(), fp) != la.size()) {
        std::fclose(fp); return false;
    }
    std::fclose(fp);

    ScopedLock lock(mtx_);
    volumes_ = std::move(vols);
    records_ = std::move(recs);
    name_arena_ = std::move(na);
    lower_arena_ = std::move(la);
    frn_table_.clear();
    frn_table_.reserve(records_.size());
    alive_files_ = 0;
    alive_dirs_ = 0;

    for (uint32_t i = 0; i < records_.size(); ++i) {
        const auto& r = records_[i];
        if (!r.alive()) continue;
        uint32_t tmp = 0;
        if (!frn_table_.get(r.volume_idx, r.frn, tmp)) {
            frn_table_.put(r.volume_idx, r.frn, i);
        }
        if (r.is_directory()) {
            alive_dirs_++;
            if (r.volume_idx < volumes_.size()) volumes_[r.volume_idx].total_dirs++;
        } else {
            alive_files_++;
            if (r.volume_idx < volumes_.size()) volumes_[r.volume_idx].total_files++;
        }
    }
    return true;
}

} // namespace openshell
