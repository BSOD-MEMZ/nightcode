// Tests for the workspace-search view model (src/searchview.cpp).
#include <cstdio>
#include <string>
#include <vector>

#include "searchview.hpp"

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL %s\n", what);
        ++failures;
    } else {
        std::printf("ok   %s\n", what);
    }
}

nc::SearchMatch makeMatch(const std::wstring &path, int line, const std::string &preview) {
    nc::SearchMatch match;
    match.path = path;
    match.line = line;
    match.column = 1;
    match.preview = preview;
    return match;
}

}  // namespace

int main() {
    // Include/exclude globs.
    check(nc::globListMatches("*.cpp", L"D:\\proj\\src\\main.cpp"),
          "glob: *.cpp matches main.cpp");
    check(!nc::globListMatches("*.cpp", L"D:\\proj\\src\\main.h"),
          "glob: *.cpp does not match main.h");
    check(nc::globListMatches("*.CPP", L"D:\\proj\\src\\main.cpp"),
          "glob: matching is case-insensitive");
    check(nc::globListMatches("build", L"D:\\proj\\build\\main.cpp"),
          "glob: a bare name excludes a directory");
    check(!nc::globListMatches("build", L"D:\\proj\\sbuild\\main.cpp"),
          "glob: a bare name needs a whole segment");
    check(nc::globListMatches("src/*.cpp", L"D:\\proj\\src\\main.cpp"),
          "glob: a path pattern matches the path");
    check(nc::globListMatches("*.cpp, *.h", L"D:\\proj\\x.h"),
          "glob: comma separated list");
    check(!nc::globListMatches("", L"D:\\proj\\x.h"), "glob: empty list matches nothing");
    check(nc::globListMatches("main.?pp", L"D:\\proj\\main.cpp"), "glob: ? matches one character");

    // Grouping: the engine sorts by path, so groups form in order.
    std::vector<nc::SearchMatch> matches{
        makeMatch(L"D:\\proj\\a.cpp", 3, "alpha beta"),
        makeMatch(L"D:\\proj\\a.cpp", 9, "beta gamma"),
        makeMatch(L"D:\\proj\\b.h", 1, "beta"),
    };
    const std::vector<nc::SearchFileResult> files = nc::groupSearchResults(matches);
    check(files.size() == 2, "group: two files");
    check(files[0].matches.size() == 2, "group: first file has both matches");
    check(files[0].name == L"a.cpp", "group: name is the file name only");
    check(files[1].matches.size() == 1, "group: second file has one match");
    check(nc::totalMatchCount(files) == 3, "group: total is every match");

    // Summary text is VS Code's "N results in M files".
    const std::wstring summary = nc::searchSummary(files, false);
    check(summary == L"3 results in 2 files", "summary: matches VS Code wording");
    const std::wstring truncated = nc::searchSummary(files, true);
    check(truncated.find(L"limited") != std::wstring::npos, "summary: reports truncation");

    // Preview highlight spans.
    nc::SearchQuery query;
    query.text = "beta";
    const nc::PreviewSpan span = nc::findPreviewSpan("alpha beta", query);
    check(span.found, "preview: finds the match");
    check(span.start == 6 && span.length == 4, "preview: span is the matched bytes");

    nc::SearchQuery insensitive;
    insensitive.text = "BETA";
    const nc::PreviewSpan folded = nc::findPreviewSpan("alpha beta", insensitive);
    check(folded.found && folded.start == 6, "preview: case-insensitive by default");

    nc::SearchQuery sensitive;
    sensitive.text = "BETA";
    sensitive.caseSensitive = true;
    check(!nc::findPreviewSpan("alpha beta", sensitive).found,
          "preview: case-sensitive misses the lower-case word");

    nc::SearchQuery regex;
    regex.text = "b.ta";
    regex.useRegex = true;
    const nc::PreviewSpan matched = nc::findPreviewSpan("alpha beta", regex);
    check(matched.found && matched.length == 4, "preview: regex span");

    nc::SearchQuery broken;
    broken.text = "(";
    broken.useRegex = true;
    check(!nc::findPreviewSpan("alpha beta", broken).found,
          "preview: an invalid regex yields no span instead of throwing");

    // applyQueryToRequest turns "*.cpp, *.h" into an extension list.
    nc::SearchRequest request;
    nc::SearchQuery withIncludes;
    withIncludes.text = "needle";
    withIncludes.include = "*.cpp, *.h";
    withIncludes.caseSensitive = true;
    nc::applyQueryToRequest(withIncludes, &request);
    check(request.query == "needle", "request: query copied");
    check(request.caseSensitive, "request: case sensitivity copied");
    check(request.includeExtensions.size() == 2, "request: two extensions");
    check(request.includeExtensions[0] == ".cpp" && request.includeExtensions[1] == ".h",
          "request: extensions normalised");

    if (failures == 0) {
        std::printf("all search view tests passed\n");
        return 0;
    }
    std::printf("%d search view check(s) failed\n", failures);
    return 1;
}
