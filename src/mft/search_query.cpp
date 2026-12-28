/*
 * Open-Shell Zero-Dependency Reimplementation
 * Everything / UltraSearch-Compatible Query Parser, Matcher & Ranker
 */
#include "openshell/search_query.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace openshell {

namespace {

inline std::string to_lower_ascii(const std::string& s) {
    std::string out(s.size(), '\0');
    utf8_ascii_tolower(s.data(), s.size(), out.data());
    return out;
}

inline bool has_wildcards(const std::string& s) {
    return s.find('*') != std::string::npos || s.find('?') != std::string::npos;
}

inline bool is_word_boundary(char c) {
    return c == ' ' || c == '_' || c == '-' || c == '.' || c == '\\' || c == '/' || c == '(' || c == '[';
}

const char* find_extension_lower(const char* lower_name, size_t len) {
    for (size_t i = len; i > 0; --i) {
        if (lower_name[i - 1] == '.') {
            return lower_name + i;
        }
    }
    return nullptr;
}

bool is_program_ext(const char* ext) {
    if (!ext || !*ext) return false;
    return std::strcmp(ext, "exe") == 0 ||
           std::strcmp(ext, "lnk") == 0 ||
           std::strcmp(ext, "msc") == 0 ||
           std::strcmp(ext, "cpl") == 0 ||
           std::strcmp(ext, "bat") == 0 ||
           std::strcmp(ext, "cmd") == 0 ||
           std::strcmp(ext, "com") == 0 ||
           std::strcmp(ext, "appref-ms") == 0;
}

bool parse_single_size(const std::string& s, uint64_t& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    double val = std::strtod(s.c_str(), &end);
    if (end == s.c_str() || val < 0.0) return false;
    std::string unit;
    while (*end) {
        unit.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*end))));
        ++end;
    }
    double mult = 1.0;
    if (unit.empty() || unit == "b") mult = 1.0;
    else if (unit == "k" || unit == "kb" || unit == "kib") mult = 1024.0;
    else if (unit == "m" || unit == "mb" || unit == "mib") mult = 1024.0 * 1024.0;
    else if (unit == "g" || unit == "gb" || unit == "gib") mult = 1024.0 * 1024.0 * 1024.0;
    else if (unit == "t" || unit == "tb" || unit == "tib") mult = 1024.0 * 1024.0 * 1024.0 * 1024.0;
    else return false;

    out = static_cast<uint64_t>(val * mult);
    return true;
}

} // namespace

bool wildcard_match_ci(const char* p, const char* t) {
    const char* star_p = nullptr;
    const char* star_t = nullptr;

    while (*t) {
        if (*p == '?' || *p == *t) {
            ++p;
            ++t;
        } else if (*p == '*') {
            star_p = p++;
            star_t = t;
        } else if (star_p) {
            p = star_p + 1;
            t = ++star_t;
        } else {
            return false;
        }
    }
    while (*p == '*') ++p;
    return *p == '\0';
}

bool parse_size_spec(const std::string& spec, uint64_t& out_min, uint64_t& out_max) {
    out_min = 0;
    out_max = UINT64_MAX;
    if (spec.empty()) return false;

    size_t dots = spec.find("..");
    if (dots != std::string::npos) {
        std::string lo = spec.substr(0, dots);
        std::string hi = spec.substr(dots + 2);
        if (!lo.empty() && !parse_single_size(lo, out_min)) return false;
        if (!hi.empty() && !parse_single_size(hi, out_max)) return false;
        return true;
    }

    if (spec.size() >= 2 && spec[0] == '>' && spec[1] == '=') {
        return parse_single_size(spec.substr(2), out_min);
    }
    if (spec.size() >= 2 && spec[0] == '<' && spec[1] == '=') {
        return parse_single_size(spec.substr(2), out_max);
    }
    if (spec[0] == '>') {
        uint64_t v = 0;
        if (!parse_single_size(spec.substr(1), v)) return false;
        out_min = (v < UINT64_MAX) ? (v + 1) : UINT64_MAX;
        return true;
    }
    if (spec[0] == '<') {
        uint64_t v = 0;
        if (!parse_single_size(spec.substr(1), v)) return false;
        out_max = (v > 0) ? (v - 1) : 0;
        return true;
    }
    if (spec[0] == '=') {
        uint64_t v = 0;
        if (!parse_single_size(spec.substr(1), v)) return false;
        out_min = out_max = v;
        return true;
    }
    uint64_t v = 0;
    if (!parse_single_size(spec, v)) return false;
    out_min = out_max = v;
    return true;
}

ParsedQuery parse_search_query(const std::string& raw_query) {
    ParsedQuery pq;
    pq.raw = raw_query;

    /* Tokenize preserving quoted phrases and treating '|' as clause separator */
    std::vector<std::vector<std::string>> raw_clauses;
    raw_clauses.emplace_back();

    size_t i = 0;
    const size_t n = raw_query.size();
    while (i < n) {
        while (i < n && std::isspace(static_cast<unsigned char>(raw_query[i]))) ++i;
        if (i >= n) break;

        if (raw_query[i] == '|') {
            if (!raw_clauses.back().empty()) {
                raw_clauses.emplace_back();
            }
            ++i;
            continue;
        }

        std::string tok;
        bool in_quote = false;
        while (i < n) {
            char c = raw_query[i];
            if (c == '"') {
                in_quote = !in_quote;
                ++i;
                continue;
            }
            if (!in_quote && (std::isspace(static_cast<unsigned char>(c)) || c == '|')) {
                break;
            }
            tok.push_back(c);
            ++i;
        }
        if (!tok.empty()) {
            raw_clauses.back().push_back(std::move(tok));
        }
    }

    for (const auto& tokens : raw_clauses) {
        if (tokens.empty()) continue;
        QueryClause clause;
        for (std::string tok : tokens) {
            QueryTerm term;
            if (!tok.empty() && tok[0] == '!') {
                term.negated = true;
                tok.erase(0, 1);
            }
            if (tok.empty()) continue;

            std::string low = to_lower_ascii(tok);

            if (low == "file:" || low == "files:") {
                term.kind = QueryTerm::Kind::FilesOnly;
            } else if (low == "folder:" || low == "folders:" || low == "dir:" || low == "dirs:") {
                term.kind = QueryTerm::Kind::FoldersOnly;
            } else if (low == "prog:" || low == "program:" || low == "startmenu:") {
                term.kind = QueryTerm::Kind::ProgramsOnly;
            } else if (low.rfind("ext:", 0) == 0 && low.size() > 4) {
                term.kind = QueryTerm::Kind::ExtList;
                std::string list = low.substr(4);
                size_t pos = 0;
                while (pos < list.size()) {
                    size_t sep = list.find_first_of(";,", pos);
                    std::string e = (sep == std::string::npos) ? list.substr(pos) : list.substr(pos, sep - pos);
                    if (!e.empty() && e[0] == '.') e.erase(0, 1);
                    if (!e.empty()) term.exts.push_back(std::move(e));
                    if (sep == std::string::npos) break;
                    pos = sep + 1;
                }
                if (term.exts.empty()) continue;
            } else if (low.rfind("size:", 0) == 0 && low.size() > 5) {
                term.kind = QueryTerm::Kind::SizeRange;
                if (!parse_size_spec(low.substr(5), term.min_size, term.max_size)) {
                    continue;
                }
            } else if (low.rfind("path:", 0) == 0 && low.size() > 5) {
                std::string p = low.substr(5);
                for (char& ch : p) if (ch == '/') ch = '\\';
                term.kind = has_wildcards(p) ? QueryTerm::Kind::PathWildcard : QueryTerm::Kind::PathSubstr;
                term.text = std::move(p);
                clause.needs_full_path = true;
            } else if (low.find('\\') != std::string::npos || low.find('/') != std::string::npos) {
                for (char& ch : low) if (ch == '/') ch = '\\';
                term.kind = has_wildcards(low) ? QueryTerm::Kind::PathWildcard : QueryTerm::Kind::PathSubstr;
                term.text = std::move(low);
                clause.needs_full_path = true;
            } else if (has_wildcards(low)) {
                term.kind = QueryTerm::Kind::NameWildcard;
                term.text = std::move(low);
            } else {
                term.kind = QueryTerm::Kind::NameSubstr;
                term.text = std::move(low);
            }

            clause.terms.push_back(std::move(term));
        }
        if (!clause.terms.empty()) {
            pq.or_clauses.push_back(std::move(clause));
        }
    }

    return pq;
}

/* --- Usage Frequency Rank Store --- */

uint32_t RankStore::hash_key(const std::string& s) {
    /* FNV-1a 32-bit over lowercased string */
    uint32_t h = 2166136261U;
    for (unsigned char c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c + ('a' - 'A'));
        h ^= c;
        h *= 16777619U;
    }
    return h;
}

void RankStore::record_launch(const std::string& full_path_or_name) {
    uint32_t k = hash_key(full_path_or_name);
    if (blacklist_.find(k) != blacklist_.end()) return;
    ranks_[k] += 1;
}

int32_t RankStore::get_rank(const std::string& full_path_or_name) const {
    uint32_t k = hash_key(full_path_or_name);
    if (blacklist_.find(k) != blacklist_.end()) return -1;
    auto it = ranks_.find(k);
    return (it == ranks_.end()) ? 0 : it->second;
}

void RankStore::blacklist(const std::string& full_path_or_name) {
    uint32_t k = hash_key(full_path_or_name);
    blacklist_.insert(k);
    ranks_.erase(k);
}

void RankStore::unblacklist(const std::string& full_path_or_name) {
    blacklist_.erase(hash_key(full_path_or_name));
}

bool RankStore::is_blacklisted(const std::string& full_path_or_name) const {
    if (blacklist_.empty()) return false;
    return blacklist_.find(hash_key(full_path_or_name)) != blacklist_.end();
}

bool RankStore::save_ini(const std::string& path) const {
    FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;
    std::fprintf(fp, "[Ranks]\n");
    for (const auto& kv : ranks_) {
        std::fprintf(fp, "%08X=%d\n", kv.first, kv.second);
    }
    if (!blacklist_.empty()) {
        std::fprintf(fp, "\n[Blacklist]\n");
        for (uint32_t bk : blacklist_) {
            std::fprintf(fp, "%08X=1\n", bk);
        }
    }
    std::fclose(fp);
    return true;
}

bool RankStore::load_ini(const std::string& path) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;
    ranks_.clear();
    blacklist_.clear();
    char line[256];
    bool in_blacklist = false;
    while (std::fgets(line, sizeof(line), fp)) {
        if (line[0] == '[') {
            in_blacklist = (std::strstr(line, "[Blacklist]") != nullptr);
            continue;
        }
        unsigned int key = 0;
        int val = 0;
        if (std::sscanf(line, "%8X=%d", &key, &val) == 2 && val > 0) {
            if (in_blacklist) {
                blacklist_.insert(static_cast<uint32_t>(key));
            } else {
                ranks_[static_cast<uint32_t>(key)] = val;
            }
        }
    }
    std::fclose(fp);
    return true;
}

/* --- Entry Classification --- */

SearchCategory classify_entry(const char* lower_name, size_t name_len, bool is_dir, const std::string* full_path_lower) {
    if (is_dir) return SearchCategory::Folder;
    const char* ext = find_extension_lower(lower_name, name_len);
    if (ext) {
        if (std::strcmp(ext, "cpl") == 0 || std::strcmp(ext, "msc") == 0) {
            return SearchCategory::ControlPanel;
        }
        if (std::strcmp(ext, "lnk") == 0 && full_path_lower) {
            if (full_path_lower->find("\\start menu\\") != std::string::npos ||
                full_path_lower->find("/start menu/") != std::string::npos) {
                return SearchCategory::Program;
            }
        }
        if (std::strcmp(ext, "exe") == 0 || std::strcmp(ext, "appref-ms") == 0 || std::strcmp(ext, "lnk") == 0) {
            return SearchCategory::Program;
        }
    }
    return SearchCategory::File;
}

/* --- Core Search Execution --- */

namespace {

bool match_term_fast_no_path(
    const QueryTerm& term,
    const IndexRecord& rec,
    const char* lower_name,
    int32_t& score_accum)
{
    bool matched = false;
    switch (term.kind) {
        case QueryTerm::Kind::FilesOnly:
            matched = !rec.is_directory();
            break;
        case QueryTerm::Kind::FoldersOnly:
            matched = rec.is_directory();
            break;
        case QueryTerm::Kind::ProgramsOnly: {
            if (rec.is_directory()) {
                matched = false;
            } else {
                const char* ext = find_extension_lower(lower_name, rec.name_len);
                matched = is_program_ext(ext);
            }
            break;
        }
        case QueryTerm::Kind::SizeRange:
            if (rec.is_directory()) {
                matched = false;
            } else {
                matched = (rec.file_size >= term.min_size && rec.file_size <= term.max_size);
            }
            break;
        case QueryTerm::Kind::ExtList: {
            if (rec.is_directory()) {
                matched = false;
            } else {
                const char* ext = find_extension_lower(lower_name, rec.name_len);
                if (ext) {
                    for (const auto& want : term.exts) {
                        if (std::strcmp(ext, want.c_str()) == 0) {
                            matched = true;
                            break;
                        }
                    }
                }
            }
            break;
        }
        case QueryTerm::Kind::NameWildcard:
            matched = wildcard_match_ci(term.text.c_str(), lower_name);
            if (matched && !term.negated) score_accum += 40;
            break;
        case QueryTerm::Kind::NameSubstr: {
            const char* hit = std::strstr(lower_name, term.text.c_str());
            matched = (hit != nullptr);
            if (matched && !term.negated) {
                size_t pos = static_cast<size_t>(hit - lower_name);
                const char* ext_ptr = find_extension_lower(lower_name, rec.name_len);

                if (pos == 0 && rec.name_len == term.text.size()) {
                    score_accum += 280; /* Exact full filename match (coddec#14) */
                } else if (pos == 0 && lower_name[term.text.size()] == '.') {
                    score_accum += 250; /* Exact stem match (e.g. "cmd" -> "cmd.exe") (coddec#14) */
                    if (ext_ptr && is_program_ext(ext_ptr)) {
                        score_accum += 50; /* Bonus for exact executable program stem */
                    }
                } else if (ext_ptr && hit >= (ext_ptr - 1)) {
                    /* Hit is solely within or on the file extension (e.g. searching "cmd" hitting "setup.cmd") */
                    /* Deprioritize extension-only hits so they do not outrank stem matches (coddec#14) */
                    score_accum += 15;
                } else if (pos == 0) {
                    score_accum += 110; /* Prefix match */
                } else if (is_word_boundary(lower_name[pos - 1])) {
                    score_accum += 70;  /* Word-boundary match */
                } else {
                    score_accum += 30;  /* Substring match */
                }
            }
            break;
        }
        case QueryTerm::Kind::PathSubstr:
        case QueryTerm::Kind::PathWildcard:
            return true; /* Handled in path pass */
    }
    return term.negated ? !matched : matched;
}

bool match_term_path(
    const QueryTerm& term,
    const std::string& lower_path,
    int32_t& score_accum)
{
    bool matched = false;
    if (term.kind == QueryTerm::Kind::PathSubstr) {
        matched = (lower_path.find(term.text) != std::string::npos);
        if (matched && !term.negated) score_accum += 35;
    } else if (term.kind == QueryTerm::Kind::PathWildcard) {
        matched = wildcard_match_ci(term.text.c_str(), lower_path.c_str());
        if (matched && !term.negated) score_accum += 30;
    } else {
        return true;
    }
    return term.negated ? !matched : matched;
}

} // namespace

SearchOutput execute_mft_search(
    const MftIndex& index,
    const std::string& raw_query,
    const SearchOptions& opts,
    const RankStore* ranks)
{
    SearchOutput out;
    uint64_t t0 = monotonic_us();

    ParsedQuery pq = parse_search_query(raw_query);
    if (pq.empty()) {
        out.elapsed_us = monotonic_us() - t0;
        return out;
    }

    ScopedLock lock(index.mutex());
    const auto& recs = index.records();
    const uint32_t cap = opts.max_results > 0 ? opts.max_results : 100;
    const size_t collect_limit = static_cast<size_t>(cap) * 8; /* Collect top pool before final sort */

    std::vector<std::string> lower_folders;
    for (const auto& f : opts.included_folders) {
        if (f.empty()) continue;
        std::string lf(f.size(), '\0');
        utf8_ascii_tolower(f.data(), f.size(), lf.data());
        for (char& ch : lf) if (ch == '/') ch = '\\';
        while (lf.size() > 3 && lf.back() == '\\') lf.pop_back();
        lower_folders.push_back(std::move(lf));
    }

    std::vector<SearchHit> pool;
    pool.reserve(std::min<size_t>(collect_limit, 1024));

    std::string cached_full_path;
    std::string cached_lower_path;

    for (uint32_t idx = 0; idx < recs.size(); ++idx) {
        const IndexRecord& rec = recs[idx];
        if (!rec.alive()) continue;
        if (rec.frn == OS_NTFS_ROOT_FRN) continue;
        if (!opts.include_hidden_system) {
            if ((rec.attributes & (OS_FILE_ATTR_HIDDEN | OS_FILE_ATTR_SYSTEM)) ==
                (OS_FILE_ATTR_HIDDEN | OS_FILE_ATTR_SYSTEM)) {
                continue;
            }
        }

        const char* lower_name = index.lower_at(rec.lower_offset);

        bool any_clause_matched = false;
        int32_t best_clause_score = -100000;
        bool built_path = false;

        for (const auto& clause : pq.or_clauses) {
            int32_t score = 0;
            bool ok = true;

            /* Fast pass: evaluate all non-path terms directly against MFT record & arena */
            for (const auto& term : clause.terms) {
                if (term.kind == QueryTerm::Kind::PathSubstr || term.kind == QueryTerm::Kind::PathWildcard) {
                    continue;
                }
                if (opts.match_path_always && term.kind == QueryTerm::Kind::NameSubstr) {
                    continue;
                }
                if (!match_term_fast_no_path(term, rec, lower_name, score)) {
                    ok = false;
                    break;
                }
            }
            if (!ok) continue;

            /* Path pass (only when query actually constrains path or match_path_always is set) */
            if (clause.needs_full_path || opts.match_path_always) {
                if (!built_path) {
                    cached_full_path = index.build_full_path(idx);
                    cached_lower_path.resize(cached_full_path.size());
                    utf8_ascii_tolower(cached_full_path.data(), cached_full_path.size(), cached_lower_path.data());
                    for (char& ch : cached_lower_path) if (ch == '/') ch = '\\';
                    built_path = true;
                }
                for (const auto& term : clause.terms) {
                    if (term.kind == QueryTerm::Kind::PathSubstr || term.kind == QueryTerm::Kind::PathWildcard) {
                        if (!match_term_path(term, cached_lower_path, score)) {
                            ok = false;
                            break;
                        }
                    } else if (opts.match_path_always && term.kind == QueryTerm::Kind::NameSubstr) {
                        bool m = (cached_lower_path.find(term.text) != std::string::npos);
                        if (term.negated ? m : !m) {
                            ok = false;
                            break;
                        }
                        if (!term.negated) {
                            /* Still bonus if it matched the filename directly */
                            match_term_fast_no_path(term, rec, lower_name, score);
                        }
                    }
                }
            }

            if (ok) {
                any_clause_matched = true;
                if (score > best_clause_score) best_clause_score = score;
            }
        }

        if (!any_clause_matched) continue;

        /* Optional custom target-folder scoping (#123) */
        if (!lower_folders.empty()) {
            if (!built_path) {
                cached_full_path = index.build_full_path(idx);
                cached_lower_path.resize(cached_full_path.size());
                utf8_ascii_tolower(cached_full_path.data(), cached_full_path.size(), cached_lower_path.data());
                for (char& ch : cached_lower_path) if (ch == '/') ch = '\\';
                built_path = true;
            }
            bool in_folder = false;
            for (const auto& f : lower_folders) {
                if (cached_lower_path.size() >= f.size() &&
                    cached_lower_path.compare(0, f.size(), f) == 0 &&
                    (cached_lower_path.size() == f.size() || cached_lower_path[f.size()] == '\\' || f.back() == '\\')) {
                    in_folder = true;
                    break;
                }
            }
            if (!in_folder) continue;
        }

        out.total_matches++;
        if (pool.size() >= collect_limit && best_clause_score < 60) {
            continue;
        }

        if (!built_path) {
            cached_full_path = index.build_full_path(idx);
            cached_lower_path.resize(cached_full_path.size());
            utf8_ascii_tolower(cached_full_path.data(), cached_full_path.size(), cached_lower_path.data());
        }

        SearchCategory cat = classify_entry(lower_name, rec.name_len, rec.is_directory(), &cached_lower_path);
        int32_t final_score = best_clause_score;
        if (opts.boost_programs) {
            if (cat == SearchCategory::Program) final_score += 90;
            else if (cat == SearchCategory::ControlPanel) final_score += 75;
            if (cached_lower_path.find("\\start menu\\") != std::string::npos) {
                final_score += 60;
            }
        }
        /* Shorter paths slightly preferred when scores tie */
        final_score -= static_cast<int32_t>(std::min<size_t>(cached_full_path.size() / 16, 20));
        if (ranks) {
            int32_t r = ranks->get_rank(cached_full_path);
            if (r > 0) final_score += std::min<int32_t>(r * 25, 250);
        }

        SearchHit hit;
        hit.record_idx = idx;
        hit.category = cat;
        hit.score = final_score;
        hit.file_size = rec.file_size;
        hit.modified_time = rec.modified_time;
        hit.attributes = rec.attributes;
        hit.is_directory = rec.is_directory();
        hit.name.assign(index.name_at(rec.name_offset), rec.name_len);
        hit.full_path = cached_full_path;
        pool.push_back(std::move(hit));
    }

    std::sort(pool.begin(), pool.end(), [](const SearchHit& a, const SearchHit& b) {
        if (a.score != b.score) return a.score > b.score;
        if (a.category != b.category) return static_cast<uint8_t>(a.category) < static_cast<uint8_t>(b.category);
        return a.name < b.name;
    });

    if (pool.size() > cap) {
        pool.resize(cap);
    }
    out.hits = std::move(pool);
    out.elapsed_us = monotonic_us() - t0;
    return out;
}

} // namespace openshell
