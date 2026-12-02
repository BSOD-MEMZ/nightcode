// NightCode - multithreaded "find in files" engine.
//
// Design notes (see docs/npp-tech-stack-and-perf-plan.md):
//   * memory map each file instead of read(): no copy, pages come from the file cache
//   * literal search first (memchr on the first byte), regex only when requested
//   * N worker threads over a shared file queue, bounded to 8 because more than that
//     does not help on SSDs and starts to thrash
//   * the caller can cancel; every worker checks the flag between chunks
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace nc {

struct SearchRequest {
    std::wstring root;                 // directory to search
    std::string query;                 // UTF-8 needle
    bool caseSensitive = false;
    bool wholeWord = false;
    bool useRegex = false;             // ECMAScript syntax via std::regex
    bool includeHidden = false;
    std::vector<std::string> includeExtensions;  // e.g. {".cpp", ".h"}; empty = all text
    size_t maxResults = 2000;
    size_t maxFileSize = 16u * 1024u * 1024u;    // skip bigger files
};

struct SearchMatch {
    std::wstring path;
    int line = 0;        // 1-based
    int column = 0;      // 1-based, in bytes
    std::string preview; // the matching line, trimmed to ~200 bytes
};

struct SearchResult {
    std::vector<SearchMatch> matches;
    int filesScanned = 0;
    int filesMatched = 0;
    bool truncated = false;
    bool cancelled = false;
    double elapsedMs = 0;
};

// Runs to completion; `cancel` may be null.
SearchResult findInFiles(const SearchRequest &request, std::atomic<bool> *cancel = nullptr);

// Every `[offset, offset+length)` hit inside one buffer, using exactly the rules
// findInFiles applies (literal case folding, whole word, ECMAScript regex with the
// whole-word wrapper). Exposed so replace-in-files cannot drift from search: a
// mismatch between the two is how "replace" silently rewrites the wrong bytes.
// Returns false when a regex pattern is invalid.
bool findMatchesInBuffer(const SearchRequest &request, const char *data, size_t size,
                         std::vector<std::pair<size_t, size_t>> *out,
                         size_t maxMatches = 100000);

// How replacement behaves, mirroring VS Code's replace widget options.
struct ReplaceOptions {
    bool preserveCase = false;
    // Regex replacements expand $1..$9 and $$ the way JavaScript's String.replace
    // does; literal replacements are inserted verbatim.
    bool regexCaptureGroups = true;
};

struct ReplaceResult {
    int replaced = 0;              // match count actually rewritten
    int filesChanged = 0;
    std::vector<std::wstring> failed;  // files that could not be rewritten
    bool patternInvalid = false;
};

// Rewrites every match of `request.query` under `request.root` with `replacement`.
// Files are rewritten in place through a temp file + rename, so an interrupted run
// cannot leave a half-written source file. Binary files and files past
// `request.maxFileSize` are skipped, exactly like findInFiles.
ReplaceResult replaceInFiles(const SearchRequest &request, const std::string &replacement,
                             const ReplaceOptions &options = {});

// True when the file looks binary (a NUL byte within the first 8 KB).
bool looksBinary(const char *data, size_t size);

// 1-based line/column of `offset` inside `data`.
void lineAndColumn(const char *data, size_t size, size_t offset, int *line, int *column);

// Extracts the line containing `offset`, trimmed and capped.
std::string linePreview(const char *data, size_t size, size_t offset, size_t cap = 200);

}  // namespace nc
