/*
 * Open-Shell Zero-Dependency Reimplementation
 * Everything / UltraSearch-Compatible Query Parser, Matcher & Ranker
 */
#pragma once

#include "openshell/mft_index.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace openshell {

enum class SearchCategory : uint8_t {
    Program      = 1,
    ControlPanel = 2,
    Folder       = 3,
    File         = 4,
    RunCommand   = 5
};

struct SearchHit {
    uint32_t       record_idx = 0;
    SearchCategory category = SearchCategory::File;
    int32_t        score = 0;
    uint64_t       file_size = 0;
    uint64_t       modified_time = 0;
    uint32_t       attributes = 0;
    bool           is_directory = false;
    std::string    name;
    std::string    full_path;
};

struct SearchOptions {
    uint32_t max_results = 100;
    bool     match_path_always = false;
    bool     include_hidden_system = false;
    bool     boost_programs = true;
    bool     exact_stem_priority = true; /* Prioritize exact stem match over extension-only (coddec#14) */
    std::vector<std::string> included_folders; /* Optional folder-prefix filter (#123) */
};

struct SearchOutput {
    std::vector<SearchHit> hits;
    uint64_t total_matches = 0;
    uint64_t elapsed_us = 0;
};

struct QueryTerm {
    enum class Kind : uint8_t {
        NameSubstr,
        NameWildcard,
        PathSubstr,
        PathWildcard,
        ExtList,
        SizeRange,
        FilesOnly,
        FoldersOnly,
        ProgramsOnly
    };
    Kind kind = Kind::NameSubstr;
    bool negated = false;
    std::string text;                /* lowercased pattern */
    std::vector<std::string> exts;   /* lowercased extensions without leading dot */
    uint64_t min_size = 0;
    uint64_t max_size = UINT64_MAX;
};

/* A query is an OR of Clauses; each Clause is an AND of QueryTerms. */
struct QueryClause {
    std::vector<QueryTerm> terms;
    bool needs_full_path = false;
};

struct ParsedQuery {
    std::string raw;
    std::vector<QueryClause> or_clauses;
    bool empty() const { return or_clauses.empty(); }
};

/* Fast O(N+M) non-backtracking wildcard matcher ('*' and '?') */
bool wildcard_match_ci(const char* pattern_lower, const char* text_lower);

/* Parse Everything/UltraSearch query string into structured clauses */
ParsedQuery parse_search_query(const std::string& raw_query);

/* Parse human-readable size strings like "10mb", "512kb", "2gb", "1024" */
bool parse_size_spec(const std::string& spec, uint64_t& out_min, uint64_t& out_max);

/* Usage frequency rank tracker (compatible with Open-Shell AddItemRank) */
class RankStore {
public:
    void record_launch(const std::string& full_path_or_name);
    int32_t get_rank(const std::string& full_path_or_name) const;
    void clear() { ranks_.clear(); }
    size_t size() const { return ranks_.size(); }
    bool save_ini(const std::string& path) const;
    bool load_ini(const std::string& path);
    static uint32_t hash_key(const std::string& s);

    /* Open-Shell #2513: Blacklist unwanted apps from frequently used / recent programs */
    void blacklist(const std::string& full_path_or_name);
    void unblacklist(const std::string& full_path_or_name);
    bool is_blacklisted(const std::string& full_path_or_name) const;
    void clear_blacklist() { blacklist_.clear(); }
    size_t blacklist_size() const { return blacklist_.size(); }

private:
    std::unordered_map<uint32_t, int32_t> ranks_;
    std::unordered_set<uint32_t> blacklist_;
};

/* Execute a query against an MftIndex (thread-safe via index.mutex()) */
SearchOutput execute_mft_search(
    const MftIndex& index,
    const std::string& raw_query,
    const SearchOptions& opts = SearchOptions{},
    const RankStore* ranks = nullptr);

/* Classify a filename/path into Start Menu search categories */
SearchCategory classify_entry(const char* lower_name, size_t name_len, bool is_dir, const std::string* full_path_lower);

} // namespace openshell
