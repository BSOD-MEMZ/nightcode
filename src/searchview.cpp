#include "searchview.hpp"

#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <cctype>
#include <cwchar>
#include <regex>

namespace nc {
namespace {

std::string lowerAscii(std::string text) {
    for (char &c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string wideToUtf8(const std::wstring &text) {
    if (text.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                                          static_cast<int>(text.size()), nullptr, 0, nullptr,
                                          nullptr);
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), needed,
                        nullptr, nullptr);
    return out;
}

// Splits on commas and whitespace; a pattern may itself contain spaces, but VS
// Code's search box uses comma separated lists, so both are accepted.
std::vector<std::string> splitPatterns(const std::string &text) {
    std::vector<std::string> out;
    std::string current;
    for (char c : text) {
        if (c == ',' || c == ' ' || c == '\t') {
            if (!current.empty()) out.push_back(current);
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    if (!current.empty()) out.push_back(current);
    return out;
}

// Wildcard match: `*` any run, `?` one character. Case-insensitive, like VS Code's
// glob matching on Windows.
bool wildcardMatch(const std::string &pattern, const std::string &text) {
    size_t p = 0;
    size_t t = 0;
    size_t starP = std::string::npos;
    size_t starT = 0;
    while (t < text.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == text[t])) {
            ++p;
            ++t;
        } else if (p < pattern.size() && pattern[p] == '*') {
            starP = p++;
            starT = t;
        } else if (starP != std::string::npos) {
            p = starP + 1;
            t = ++starT;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

bool matchesOne(const std::string &pattern, const std::string &path, const std::string &name) {
    if (pattern.find('/') != std::string::npos || pattern.find('\\') != std::string::npos) {
        // A path pattern is matched against the whole path, and also as a suffix so
        // "src/*.cpp" finds files in a nested src directory.
        std::string normalised = pattern;
        std::replace(normalised.begin(), normalised.end(), '\\', '/');
        std::string candidate = path;
        std::replace(candidate.begin(), candidate.end(), '\\', '/');
        if (wildcardMatch(normalised, candidate)) return true;
        const size_t slash = candidate.find('/');
        while (slash != std::string::npos) {
            if (wildcardMatch(normalised, candidate.substr(slash + 1))) return true;
            const size_t next = candidate.find('/', slash + 1);
            if (next == std::string::npos) break;
            // Keep descending.
            candidate = candidate.substr(next + 1);
            if (wildcardMatch(normalised, candidate)) return true;
            break;
        }
        return false;
    }
    // A bare name or pattern matches the file name, and also any path segment, so
    // "build" excludes the whole build directory.
    if (wildcardMatch(pattern, name)) return true;
    std::string candidate = path;
    std::replace(candidate.begin(), candidate.end(), '\\', '/');
    size_t start = 0;
    while (start <= candidate.size()) {
        size_t end = candidate.find('/', start);
        if (end == std::string::npos) end = candidate.size();
        if (wildcardMatch(pattern, candidate.substr(start, end - start))) return true;
        start = end + 1;
    }
    return false;
}

}  // namespace

bool globListMatches(const std::string &patterns, const std::wstring &path) {
    if (patterns.empty()) return false;
    const std::string lowerPatterns = lowerAscii(patterns);
    const std::string utf8Path = lowerAscii(wideToUtf8(path));
    std::string name = utf8Path;
    const size_t slash = name.find_last_of("/\\");
    if (slash != std::string::npos) name = name.substr(slash + 1);

    for (const std::string &raw : splitPatterns(lowerPatterns)) {
        if (raw.empty()) continue;
        if (matchesOne(raw, utf8Path, name)) return true;
    }
    return false;
}

void applyQueryToRequest(const SearchQuery &query, SearchRequest *request) {
    if (!request) return;
    request->query = query.text;
    request->caseSensitive = query.caseSensitive;
    request->wholeWord = query.wholeWord;
    request->useRegex = query.useRegex;

    // The engine filters by extension only; a path glob is applied afterwards by the
    // caller through globListMatches, because a pattern like "src/*.cpp" cannot be
    // expressed as an extension list.
    if (!query.include.empty()) {
        std::vector<std::string> extensions;
        for (const std::string &pattern : splitPatterns(lowerAscii(query.include))) {
            // "*.cpp" -> ".cpp"; "cpp" -> ".cpp"; anything with a separator is not an
            // extension filter and is left to the path glob.
            std::string value = pattern;
            if (value.rfind("*.", 0) == 0) value = value.substr(1);
            if (!value.empty() && value[0] == '.') {
                extensions.push_back(value);
            } else if (!value.empty() && value.find('/') == std::string::npos &&
                       value.find('\\') == std::string::npos) {
                extensions.push_back("." + value);
            }
        }
        if (!extensions.empty()) request->includeExtensions = extensions;
    }
}

std::vector<SearchFileResult> groupSearchResults(const std::vector<SearchMatch> &matches) {
    std::vector<SearchFileResult> files;
    for (const SearchMatch &match : matches) {
        if (!files.empty() && files.back().path == match.path) {
            files.back().matches.push_back(match);
            continue;
        }
        // The engine sorts by path, so a new path only ever starts a new group.
        SearchFileResult file;
        file.path = match.path;
        const wchar_t *base = PathFindFileNameW(match.path.c_str());
        file.name = base ? base : match.path;
        file.matches.push_back(match);
        files.push_back(std::move(file));
    }
    return files;
}

int totalMatchCount(const std::vector<SearchFileResult> &files) {
    int total = 0;
    for (const SearchFileResult &file : files) total += static_cast<int>(file.matches.size());
    return total;
}

std::wstring searchSummary(const std::vector<SearchFileResult> &files, bool truncated) {
    const int matches = totalMatchCount(files);
    const int fileCount = static_cast<int>(files.size());
    // VS Code's wording: "N results in M files".
    std::wstring text = std::to_wstring(matches) + L" results in " + std::to_wstring(fileCount) +
                        (fileCount == 1 ? L" file" : L" files");
    if (truncated) text += L" (limited)";
    return text;
}

PreviewSpan findPreviewSpan(const std::string &preview, const SearchQuery &query) {
    PreviewSpan span;
    if (query.text.empty() || preview.empty()) return span;

    if (query.useRegex) {
        std::regex re;
        auto flags = std::regex::ECMAScript;
        if (!query.caseSensitive) flags |= std::regex::icase;
        try {
            re = std::regex(query.text, flags);
        } catch (const std::regex_error &) {
            return span;
        }
        std::smatch match;
        if (std::regex_search(preview, match, re) && match.length() > 0) {
            span.start = static_cast<int>(match.position());
            span.length = static_cast<int>(match.length());
            span.found = true;
        }
        return span;
    }

    if (query.caseSensitive) {
        const size_t position = preview.find(query.text);
        if (position == std::string::npos) return span;
        span.start = static_cast<int>(position);
        span.length = static_cast<int>(query.text.size());
        span.found = true;
        return span;
    }

    const std::string haystack = lowerAscii(preview);
    const std::string needle = lowerAscii(query.text);
    const size_t position = haystack.find(needle);
    if (position == std::string::npos) return span;
    span.start = static_cast<int>(position);
    span.length = static_cast<int>(needle.size());
    span.found = true;
    return span;
}

}  // namespace nc
