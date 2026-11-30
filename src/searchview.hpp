// NightCode - workspace search view model.
//
// The engine (src/search.*) already does the scanning; this is the layer VS Code
// puts on top of it: the include/exclude globs, the result tree grouped by file,
// and the per-file match count. It has no Win32 dependency and is unit tested
// (tests/searchview_test.cpp).
//
// VS Code's defaults (search.exclude / files.exclude in 1.104) are the reason
// node_modules and .git never appear in results, so the same exclusion list lives
// here rather than in the scanner.
#pragma once

#include <string>
#include <vector>

#include "search.hpp"

namespace nc {

// One file in the result tree, with the matches that belong to it. VS Code shows
// files as collapsible rows with their match count, and the matches underneath.
struct SearchFileResult {
    std::wstring path;
    std::wstring name;  // file name only, as painted in the tree
    std::vector<SearchMatch> matches;
    bool expanded = true;
};

struct SearchQuery {
    std::string text;
    bool caseSensitive = false;
    bool wholeWord = false;
    bool useRegex = false;
    std::string include;  // e.g. "*.cpp, *.h" (comma or space separated)
    std::string exclude;  // e.g. "build, *.min.js"
};

// True when the pattern list (`*.cpp, src/*.h`) matches `path`. An empty pattern
// list matches everything. Supports `*`, `?` and a leading `!` for negation.
bool globListMatches(const std::string &patterns, const std::wstring &path);

// Fills the SearchRequest's filters from a SearchQuery, keeping the root and the
// extension list the caller already set.
void applyQueryToRequest(const SearchQuery &query, SearchRequest *request);

// Groups a flat match list into per-file results, preserving the engine's
// path-then-line order. Empty matches are dropped, so a search that matched only
// excluded files produces no rows.
std::vector<SearchFileResult> groupSearchResults(const std::vector<SearchMatch> &matches);

// Total number of matches across every file group.
int totalMatchCount(const std::vector<SearchFileResult> &files);

// Formats the "N results in M files" summary VS Code shows above the tree.
std::wstring searchSummary(const std::vector<SearchFileResult> &files, bool truncated);

// The match highlight inside a preview line: prefix [start, start+length) suffix.
// Byte offsets into `preview`, so the painter can colour the matched span exactly
// like VS Code's search result preview does.
struct PreviewSpan {
    int start = 0;
    int length = 0;
    bool found = false;
};
PreviewSpan findPreviewSpan(const std::string &preview, const SearchQuery &query);

}  // namespace nc
