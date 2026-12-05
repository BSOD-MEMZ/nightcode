// NightCode - bracket / quote auto-closing rules.
//
// Mirrors VS Code's `autoClosingBrackets` / `autoClosingQuotes` /
// `autoClosingOvertype` / `autoClosingDelete`, all of which default to
// "languageDefined"/"auto" in the shipped settings. The decision is a pure
// function of the language, the typed character and the text around the caret so
// it can be unit tested without a Scintilla window (tests/autopair_test.cpp).
//
// VS Code's own rule set (src/vs/editor/common/languages/supports/characterPair.ts
// and src/vs/editor/common/cursor/cursorTypeOperations.ts) is what this follows:
//   * an opening bracket pairs only when the next character is whitespace, end of
//     line, or one of `)]}>;,'"`` — typing `(` before a word does not pair,
//   * typing the closing character when it is already next steps over it,
//   * a selection is wrapped instead of inserted next to,
//   * quotes do not pair inside strings or comments (brackets still do),
//   * Backspace between an empty pair deletes both characters.
#pragma once

#include <string>

#include "languages.hpp"
#include "theme.hpp"

namespace nc {

enum class AutoPairAction {
    None,
    InsertPair,    // insert open+close and keep the caret between them
    SkipOver,      // the closing character is already there; move past it
    WrapSelection, // put the pair around the current selection
};

struct AutoPairInput {
    LanguageId language = LanguageId::PlainText;
    char typed = 0;
    std::string before;  // text immediately before the caret (a few chars is enough)
    std::string after;   // text immediately after the caret (a few chars is enough)
    bool hasSelection = false;
    // TokenRole of the character before the caret and of the character at the
    // caret, already mapped through the language's style table by the caller.
    TokenRole beforeRole = TokenRole::Default;
    TokenRole afterRole = TokenRole::Default;
    // `editor.autoClosingOvertype` default is "auto": a closing character is
    // skipped over only when the closer itself was inserted by a pair, never when
    // the user typed it. The caller tracks that (see kAutoCloseMarker in main.cpp).
    bool closingWasAutoInserted = false;
};

// The closing character for `open`, or 0 when this language does not pair it.
char closingFor(LanguageId language, char open);

// True when `c` is one of the closing characters a pair could produce.
bool isClosingChar(char c);

AutoPairAction decideAutoPair(const AutoPairInput &input);

// True when Backspace at the caret (between `open` and `close`, nothing selected)
// should remove both characters.
bool deletesEmptyPair(char open, char close);

// Quotes are only meaningful outside strings and comments.
bool isCodeRole(TokenRole role);

// VS Code's `autoClosingComments` for the HTML/XML language configuration pair
// `{ "open": "<!--", "close": "-->" }`: when the typed text just completed the
// opener (and every earlier opener is already closed), returns the closer to
// insert while keeping the caret inside. Empty otherwise.
std::string commentClosingFor(LanguageId language, const std::string &beforeCaret);

}  // namespace nc
