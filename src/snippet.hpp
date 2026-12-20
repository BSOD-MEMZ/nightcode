// NightCode - pure snippet expansion (VS Code / TextMate snippet syntax).
//
// Expands a snippet template into plain text plus the metadata the editor needs
// to turn it into live tabstops. It follows VS Code's
// src/vs/editor/contrib/snippet/browser/snippetParser.ts and snippetSession.ts,
// and is deliberately free of Win32 and of the i18n table so
// tests/snippet_test.cpp can drive it directly.
//
// Syntax:
//   $1  ${1}                        tabstop
//   ${1:default}                    placeholder (the default may nest constructs)
//   ${1|one,two|}                   choice (the first option is inserted)
//   $0  ${0}                        final tabstop
//   $NAME ${NAME} ${NAME:default}   variable with an optional fallback
//   \$ \} \\                        literal '$', '}' and '\'
//
// Semantics worth knowing:
//   * Duplicate indexes mirror the first occurrence that has default content:
//     "${1:hello} $1" inserts "hello hello", and "$1 ${1:bar}" inserts
//     "bar bar". Every occurrence keeps its own range with the shared index.
//     Index 0 is the final tabstop and is never mirrored.
//   * A snippet with placeholders and no explicit $0 gets an empty final
//     tabstop at the very end (VS Code's insertFinalTabstop = true).
//   * Unknown variables insert nothing; ${NAME:default} inserts the expanded
//     default. TM_SELECTED_TEXT and TM_CURRENT_WORD count as unset when empty
//     (so their defaults apply), matching VS Code's variable resolvers; the
//     other known variables are defined even when their value is empty.
//   * Ranges are UTF-8 byte offsets into SnippetExpansion::text. Delimiters
//     are ASCII and non-ASCII bytes are copied through untouched.
//   * Malformed input (an unterminated ${...}, an empty choice option,
//     transformation syntax, a recursive default) makes expandSnippet return
//     false with a message in `error`. On failure `out` is reset.
#pragma once

#include <string>
#include <vector>

namespace nc {

// Editor facts a snippet may refer to (the TM_* variables in VS Code).
struct SnippetContext {
    std::string selectedText;  // TM_SELECTED_TEXT
    std::string currentLine;   // TM_CURRENT_LINE
    std::string currentWord;   // TM_CURRENT_WORD
    std::string filename;      // TM_FILENAME (with extension)
    std::string filenameBase;  // TM_FILENAME_BASE (without the last extension)
    std::string directory;     // TM_DIRECTORY
    std::string filepath;      // TM_FILEPATH
    int lineIndex = 0;         // zero-based line index (TM_LINE_INDEX)
    int lineNumber = 1;        // one-based line number (TM_LINE_NUMBER)
};

// One occurrence of a placeholder/tabstop in the expanded text. `start` and
// `end` are UTF-8 byte offsets into SnippetExpansion::text; an empty tabstop
// has start == end. Mirrored placeholders each get their own range and share
// `index`.
struct SnippetRange {
    int index = 0;
    int start = 0;
    int end = 0;
};

struct SnippetExpansion {
    // The literal text to insert.
    std::string text;
    // Ranges in traversal order (an enclosing placeholder precedes the
    // placeholders nested inside its default).
    std::vector<SnippetRange> ranges;
    // Distinct tabstop indexes in traversal order, with the final tabstop 0
    // moved to the end. Empty when the snippet has no placeholders/tabstops.
    std::vector<int> tabstopOrder;
    // VS Code's final-tabstop index. It is 0 by definition.
    int finalIndex = 0;
};

// Expands `templateText` using `context`. Returns true on success and fills
// `out`. On failure returns false, resets `out`, and, when `error` is not
// null, stores a human-readable reason (syntax errors include the byte offset
// of the construct that failed).
bool expandSnippet(const std::string &templateText, const SnippetContext &context,
                   SnippetExpansion &out, std::string *error = nullptr);

}  // namespace nc
