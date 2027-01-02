// Tests for the Search Editor result document (src/searchdocument.cpp).
#include <cstdio>
#include <string>
#include <vector>

#include "searchdocument.hpp"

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

nc::SearchMatch makeMatch(const std::wstring &path, int line, int column, size_t length,
                          const std::string &preview, size_t previewStart) {
    nc::SearchMatch match;
    match.path = path;
    match.line = line;
    match.column = column;
    match.length = length;
    match.preview = preview;
    match.previewStart = previewStart;
    return match;
}

nc::SearchDocumentOptions options(int context) {
    nc::SearchDocumentOptions out;
    out.root = L"C:\\proj";
    out.contextLines = context;
    return out;
}

}  // namespace

int main() {
    nc::SearchFileResult file;
    file.path = L"C:\\proj\\src\\a.cpp";
    file.name = L"a.cpp";
    file.matches.push_back(makeMatch(file.path, 2, 5, 5, "int alpha = 1;", 4));
    file.matches.push_back(makeMatch(file.path, 3, 9, 5, "// beta alpha", 8));
    file.matches.push_back(makeMatch(file.path, 7, 6, 5, "last alpha", 5));

    const std::string source =
        "one line\nint alpha = 1;\n// beta alpha\n\ngap\nmore\nlast alpha\n";
    const auto reader = [&](const std::wstring &path, std::string *text) {
        if (path != file.path) return false;
        *text = source;
        return true;
    };

    // VS Code's Search Editor layout: summary, blank, workspace-relative file
    // header ending in ':', match lines with ": ", context lines with "  ", and
    // a blank line between non-contiguous context blocks and after each file.
    nc::SearchDocument withContext =
        nc::buildSearchDocument({file}, options(1), reader);
    const std::string expectedWithContext =
        "3 results - 1 file\n"
        "\n"
        "src\\a.cpp:\n"
        "  1  one line\n"
        "  2: int alpha = 1;\n"
        "  3: // beta alpha\n"
        "  4  \n"
        "\n"
        "  6  more\n"
        "  7: last alpha\n";
    check(withContext.text == expectedWithContext,
          "document: matches VS Code search-editor serialization with context");
    check(withContext.matches.size() == 3, "document: one highlight per match");

    bool rangesAreAlpha = !withContext.matches.empty();
    for (const nc::SearchDocumentMatch &range : withContext.matches) {
        if (range.offset + range.length > withContext.text.size() ||
            withContext.text.substr(range.offset, range.length) != "alpha") {
            rangesAreAlpha = false;
        }
    }
    check(rangesAreAlpha, "document: highlight ranges point at the matched bytes");

    nc::SearchDocument withoutContext =
        nc::buildSearchDocument({file}, options(0), reader);
    const std::string expectedWithoutContext =
        "3 results - 1 file\n"
        "\n"
        "src\\a.cpp:\n"
        "  2: int alpha = 1;\n"
        "  3: // beta alpha\n"
        "  7: last alpha\n";
    check(withoutContext.text == expectedWithoutContext,
          "document: contextLines 0 omits context and gap blanks");

    // The limit warning is the same sentence the search editor puts under the
    // summary; it is a separate line, followed by a blank before the results.
    nc::SearchFileResult one = file;
    one.matches.resize(1);
    nc::SearchDocumentOptions limited = options(0);
    limited.limitHit = true;
    const nc::SearchDocument limitedDocument =
        nc::buildSearchDocument({one}, limited, reader);
    const std::string expectedLimited =
        "1 result - 1 file\n"
        "The result set only contains a subset of all matches. Be more specific in your search to narrow down the results.\n"
        "\n"
        "src\\a.cpp:\n"
        "  2: int alpha = 1;\n";
    check(limitedDocument.text == expectedLimited,
          "document: limit notification matches VS Code wording");
    check(limitedDocument.matches.size() == 1,
          "document: limit line is not highlighted as a match");

    const nc::SearchDocument noResults =
        nc::buildSearchDocument({}, options(1), reader);
    check(noResults.text == "No Results\n", "document: empty search reads No Results");

    // When the source cannot be read, the engine preview still produces a row
    // rather than dropping the hit.
    const auto missingReader = [](const std::wstring &, std::string *) { return false; };
    const nc::SearchFileResult previewOnly = one;
    const nc::SearchDocument fallback =
        nc::buildSearchDocument({previewOnly}, options(1), missingReader);
    check(fallback.text ==
              "1 result - 1 file\n"
              "\n"
              "src\\a.cpp:\n"
              "  2: int alpha = 1;\n",
          "document: an unreadable source falls back to the engine preview");
    check(fallback.matches.size() == 1 &&
              fallback.text.substr(fallback.matches[0].offset, fallback.matches[0].length) ==
                  "alpha",
          "document: fallback preview keeps the match range");

    // Label formatting follows LabelService on Windows: case-insensitive root
    // comparison, backslash separators, and a workspace-relative path.
    check(nc::searchEditorLocationLabel(L"C:\\PROJ\\", L"c:\\proj\\src\\a.cpp") ==
              L"src\\a.cpp",
          "label: relative to the workspace, case-insensitive");
    check(nc::searchEditorLocationLabel(L"C:\\proj", L"D:\\other\\a.cpp") ==
              L"D:\\other\\a.cpp",
          "label: files outside the workspace stay absolute");
    check(nc::searchEditorLocationLabel(L"", L"C:\\proj\\a.cpp") == L"C:\\proj\\a.cpp",
          "label: no workspace keeps the absolute path");

    // The search-result extension's RESULT_LINE_REGEX: both match lines (": ")
    // and context lines ("  ") map to a source line; headers and summaries do not.
    int parsedLine = 0;
    int meta = 0;
    check(nc::parseSearchEditorResultLine("  12: alpha", &parsedLine, &meta) &&
              parsedLine == 12 && meta == 6,
          "result line: match syntax");
    check(nc::parseSearchEditorResultLine("  12  alpha", &parsedLine, &meta) &&
              parsedLine == 12 && meta == 6,
          "result line: context syntax");
    check(!nc::parseSearchEditorResultLine("src\\a.cpp:", &parsedLine, &meta) &&
              !nc::parseSearchEditorResultLine("2 results - 1 file", &parsedLine, &meta) &&
              !nc::parseSearchEditorResultLine("", &parsedLine, &meta),
          "result line: headers, summaries and blanks are not results");

    check(nc::searchEditorTitle(L"  alpha  ") == L"Search: alpha",
          "title: uses VS Code's Search: query form");
    check(nc::searchEditorTitle(L"123456789012") == L"Search: 123456789...",
          "title: truncates the query at VS Code's 12-character limit");
    check(nc::searchEditorTitle(L"   ") == L"Search", "title: empty query is Search");

    if (failures == 0) std::printf("all search document tests passed\n");
    return failures == 0 ? 0 : 1;
}
