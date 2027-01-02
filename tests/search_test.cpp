// Checks for the find-in-files engine.
#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "../src/search.hpp"

namespace {

int failures = 0;

void expect(bool condition, const char *what) {
    if (!condition) {
        std::printf("  FAIL %s\n", what);
        ++failures;
    } else {
        std::printf("  ok   %s\n", what);
    }
}

std::wstring fixtureDir() {
    wchar_t buffer[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    std::wstring path = buffer;
    const size_t slash = path.find_last_of(L'\\');
    if (slash != std::wstring::npos) path.resize(slash);
    return path + L"\\search-fixture";
}

void writeFile(const std::wstring &path, const std::string &text) {
    std::ofstream out(std::filesystem::path(path), std::ios::binary);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

}  // namespace

int main() {
    const std::wstring dir = fixtureDir();
    CreateDirectoryW(dir.c_str(), nullptr);

    writeFile(dir + L"\\a.cpp", "int cache = 0;\nvoid f() { cache++; }\n");
    writeFile(dir + L"\\b.h", "// Cache is mentioned here too\nint other;\n");
    writeFile(dir + L"\\c.txt", "nothing to see\n");

    std::printf("literal, case-insensitive:\n");
    nc::SearchRequest request;
    expect(request.maxResults == 20000, "default result limit is VS Code's 20000");
    request.root = dir;
    request.query = "CACHE";
    request.includeExtensions = {".cpp", ".h"};
    nc::SearchResult result = nc::findInFiles(request);
    expect(result.matches.size() == 3, "three matches across two files");
    expect(result.filesMatched == 2, "two files matched");
    expect(result.matches[0].line >= 1, "line numbers are 1-based");

    request.maxResults = nc::kUnlimitedSearchResults;
    result = nc::findInFiles(request);
    expect(result.matches.size() == 3 && !result.truncated,
           "unlimited result cap keeps every match");
    request.maxResults = 2;
    result = nc::findInFiles(request);
    expect(result.truncated, "a finite cap reports truncation");
    request.maxResults = nc::kDefaultMaxSearchResults;

    std::printf("literal, case-sensitive:\n");
    request.caseSensitive = true;
    result = nc::findInFiles(request);
    expect(result.matches.size() == 0, "uppercase needle finds nothing");

    std::printf("whole word:\n");
    request.caseSensitive = false;
    request.query = "cach";
    request.wholeWord = true;
    result = nc::findInFiles(request);
    expect(result.matches.empty(), "partial word rejected");

    std::printf("regex:\n");
    request.wholeWord = false;
    request.query = "cach[a-z]+";
    request.useRegex = true;
    result = nc::findInFiles(request);
    expect(result.matches.size() == 3, "regex finds the same three hits");

    std::printf("extension filter:\n");
    request.useRegex = false;
    request.query = "nothing";
    request.includeExtensions = {".cpp"};
    result = nc::findInFiles(request);
    expect(result.matches.empty(), "txt file excluded by extension filter");

    std::printf("helpers:\n");
    const char sample[] = "one\r\ntwo\r\nthree";
    int line = 0, column = 0;
    nc::lineAndColumn(sample, sizeof(sample) - 1, 7, &line, &column);
    expect(line == 2 && column == 3, "lineAndColumn maps offset 7 to 2:3");
    expect(nc::looksBinary("ab\0cd", 5), "NUL byte marks binary");
    expect(!nc::looksBinary("abcd", 4), "plain text is not binary");
    expect(nc::linePreview(sample, sizeof(sample) - 1, 6) == "two", "linePreview trims CRLF");

    std::printf(failures == 0 ? "\nall search tests passed\n" : "\n%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
