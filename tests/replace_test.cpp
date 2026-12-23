// Replace in files: matching parity with findInFiles, rewrite rules and the
// preserve-case behaviour.
//
// deps: search.cpp
#include <cstdio>
#include <string>
#include <vector>

#include <windows.h>

#include "search.hpp"

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

std::wstring widen(const std::string &text) {
    if (text.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                           static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(),
                        needed);
    return out;
}

bool writeFile(const std::wstring &path, const std::string &text) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = text.empty() || WriteFile(file, text.data(),
                                             static_cast<DWORD>(text.size()), &written, nullptr);
    CloseHandle(file);
    return ok == TRUE && written == text.size();
}

std::string readFile(const std::wstring &path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    std::string text(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &read, nullptr);
    CloseHandle(file);
    text.resize(read);
    return text;
}

nc::SearchRequest requestFor(const std::wstring &root, const std::string &query) {
    nc::SearchRequest request;
    request.root = root;
    request.query = query;
    request.maxResults = 500;
    return request;
}

}  // namespace

int main() {
    {
        // findMatchesInBuffer: literal, case-insensitive, whole word.
        nc::SearchRequest request = requestFor(L".", "foo");
        const std::string buffer = "foo Foo food\nfoo";
        std::vector<std::pair<size_t, size_t>> hits;
        check(nc::findMatchesInBuffer(request, buffer.data(), buffer.size(), &hits),
              "literal match runs");
        check(hits.size() == 4, "case-insensitive literal finds four 'foo'");
        check(hits[0].first == 0 && hits[0].second == 3, "the first hit is at offset 0");

        request.wholeWord = true;
        check(nc::findMatchesInBuffer(request, buffer.data(), buffer.size(), &hits),
              "whole-word match runs");
        check(hits.size() == 3, "whole word drops 'food'");

        request.caseSensitive = true;
        check(nc::findMatchesInBuffer(request, buffer.data(), buffer.size(), &hits),
              "case-sensitive match runs");
        check(hits.size() == 2, "case-sensitive keeps two lowercase 'foo'");

        // Regex with the whole-word wrapper, and an invalid pattern.
        nc::SearchRequest regex = requestFor(L".", "f(o+)");
        regex.useRegex = true;
        check(nc::findMatchesInBuffer(regex, buffer.data(), buffer.size(), &hits),
              "regex match runs");
        check(!hits.empty() && hits[0].second == 3, "regex hit covers the whole match");
        nc::SearchRequest broken = requestFor(L".", "(");
        broken.useRegex = true;
        check(!nc::findMatchesInBuffer(broken, buffer.data(), buffer.size(), &hits),
              "an invalid regex reports failure instead of matching nothing");
    }

    // A throwaway tree for the rewrite tests.
    wchar_t tempRoot[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tempRoot);
    wchar_t repoBuffer[MAX_PATH]{};
    swprintf_s(repoBuffer, L"%snc-replace-test-%lu", tempRoot, GetCurrentProcessId());
    const std::wstring root = repoBuffer;
    CreateDirectoryW(root.c_str(), nullptr);
    CreateDirectoryW((root + L"\\sub").c_str(), nullptr);

    writeFile(root + L"\\a.txt", "alpha beta alpha\n");
    writeFile(root + L"\\b.txt", "nothing here\n");
    writeFile(root + L"\\sub\\c.txt", "alpha\n");
    writeFile(root + L"\\bin.dat", std::string("\0alpha", 6));  // NUL byte: binary

    {
        nc::SearchRequest request = requestFor(root, "alpha");
        request.includeExtensions = {".txt"};
        const nc::SearchResult found = nc::findInFiles(request);
        check(found.matches.size() == 3, "findInFiles sees three matches in two files");

        const nc::ReplaceResult replaced = nc::replaceInFiles(request, "ALPHA");
        check(replaced.replaced == 3, "replace rewrites every match");
        check(replaced.filesChanged == 2, "replace reports two changed files");
        check(replaced.failed.empty(), "replace reports no failures");
        check(readFile(root + L"\\a.txt") == "ALPHA beta ALPHA\n", "a.txt was rewritten");
        check(readFile(root + L"\\sub\\c.txt") == "ALPHA\n", "the nested file was rewritten");
        check(readFile(root + L"\\b.txt") == "nothing here\n", "a file without a match is untouched");
        check(readFile(root + L"\\bin.dat").size() == 6, "a binary file is left alone");
    }

    {
        // preserveCase applies the match's capitalisation to the replacement.
        writeFile(root + L"\\case.txt", "FOO Foo foo foobar\n");
        nc::SearchRequest request = requestFor(root, "foo");
        request.includeExtensions = {".txt"};
        request.wholeWord = true;
        nc::ReplaceOptions options;
        options.preserveCase = true;
        const nc::ReplaceResult replaced = nc::replaceInFiles(request, "baz", options);
        check(replaced.replaced == 3, "preserve-case replaces three whole words");
        check(readFile(root + L"\\case.txt") == "BAZ Baz baz foobar\n",
              "preserve-case follows the matched text's shape");
    }

    {
        // Regex replacement expands capture groups.
        writeFile(root + L"\\regex.txt", "user=alice\nuser=bob\n");
        nc::SearchRequest request = requestFor(root, "user=(\\w+)");
        request.includeExtensions = {".txt"};
        request.useRegex = true;
        const nc::ReplaceResult replaced = nc::replaceInFiles(request, "name=$1");
        check(replaced.replaced == 2, "regex replace rewrites both lines");
        check(readFile(root + L"\\regex.txt") == "name=alice\nname=bob\n",
              "regex replace expands $1");
    }

    {
        // An invalid pattern must not touch a file.
        writeFile(root + L"\\guard.txt", "alpha\n");
        nc::SearchRequest request = requestFor(root, "(");
        request.includeExtensions = {".txt"};
        request.useRegex = true;
        const nc::ReplaceResult replaced = nc::replaceInFiles(request, "x");
        check(replaced.patternInvalid, "an invalid pattern is reported");
        check(replaced.replaced == 0, "an invalid pattern replaces nothing");
        check(readFile(root + L"\\guard.txt") == "alpha\n", "the file is unchanged");
    }

    {
        // Nothing to match: no rewrites, no failures.
        nc::SearchRequest request = requestFor(root, "zzz-not-present");
        request.includeExtensions = {".txt"};
        const nc::ReplaceResult replaced = nc::replaceInFiles(request, "x");
        check(replaced.replaced == 0 && replaced.filesChanged == 0,
              "a query with no match leaves everything alone");
    }

    {
        const auto path = root + L"\\review.txt";
        const std::string original = "foo Foo FOO\r\n";
        writeFile(path, original);
        auto request = requestFor(root, "(foo)");
        request.useRegex = true;
        std::vector<nc::SearchMatch> rows;
        check(nc::searchBuffer(request, path, original, &rows, 10) && rows.size() == 3,
              "collect source ranges and captures");
        if (rows.size() == 3) {
            check(rows[1].previewStart == 4 && rows[2].offset == 8, "same-line ranges are distinct");
            rows.erase(rows.begin() + 1);
            int count = 0;
            check(nc::applySearchEditsToFile(path, rows, "$1bar", true, true, &count) && count == 2,
                  "replace only reviewed hits with both captures and preserve case");
            check(readFile(path) == "foobar Foo FOOBAR\r\n", "preserve dismissed hit and EOL");
            writeFile(path, original + "external change");
            check(!nc::applySearchEditsToFile(path, rows, "x", true, false, &count) && count == 0 &&
                  readFile(path) == original + "external change", "refuse stale disk results");
            std::vector<nc::SearchEdit> edits;
            check(!nc::planSearchEdits(original + "unsaved", rows, "x", true, false, &edits) &&
                  edits.empty(), "refuse stale editor results without partial edits");
        }
        request.query = "(";
        check(!nc::searchBuffer(request, {}, {}, &rows, 0), "reject invalid regex before enumeration");
        request.query = "(?=Foo)";
        request.caseSensitive = true;
        rows.clear();
        check(nc::searchBuffer(request, path, original, &rows, 10) && rows.size() == 1 &&
              rows[0].offset == 4 && rows[0].length == 0, "zero-width assertions advance once");
        request.query = "foo";
        request.acceptPath = [&](const auto &p) { return p == path; };
        const auto filtered = nc::findInFiles(request);
        check(filtered.matches.size() == 1 && filtered.matches[0].path == path, "apply path filter before scanning");
    }

    // Clean up.
    std::wstring cleanup = L"cmd.exe /c rmdir /s /q \"" + root + L"\"";
    {
        STARTUPINFOW startup{sizeof(startup)};
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION process{};
        std::vector<wchar_t> writable(cleanup.begin(), cleanup.end());
        writable.push_back(L'\0');
        if (CreateProcessW(nullptr, writable.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                           nullptr, nullptr, &startup, &process)) {
            WaitForSingleObject(process.hProcess, 15000);
            CloseHandle(process.hProcess);
            CloseHandle(process.hThread);
        }
    }
    (void)widen;

    if (failures == 0) {
        std::printf("all replace tests passed\n");
        return 0;
    }
    std::printf("%d replace test(s) failed\n", failures);
    return 1;
}
