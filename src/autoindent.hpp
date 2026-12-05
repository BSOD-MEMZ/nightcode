// NightCode - VS Code's automatic indentation for the Enter key.
//
// Scintilla's `NewLine` inserts the end-of-line sequence and nothing else: unlike
// VS Code it has no `indentationRules` / `onEnterRules` engine, so pressing Enter
// at the end of `<div>` produced a line at column 0. This module reproduces
// VS Code's decision (editor.autoIndent default "full") without any Win32 so the
// rules are unit-tested directly.
//
// Sources, all VS Code 1.104.0 unless noted:
//   * src/vs/editor/common/languages/enterAction.ts            (appendText/removeText)
//   * src/vs/editor/common/cursor/cursorTypeEditOperations.ts  (EnterOperation)
//   * src/vs/editor/common/languages/supports/onEnter.ts       (onEnterRules)
//   * src/vs/editor/common/languages/autoIndent.ts             (increase/decrease)
//   * extensions/html/language-configuration.json              (HTML rules)
//   * extensions/css/language-configuration.json               (CSS rules)
//   * extensions/cpp/language-configuration.json               (C-like rules)
//   * extensions/python/language-configuration.json            (Python rules)
//   * extensions/typescript-basics/language-configuration.json (JS/TS rules)
//
// The rules here are implemented structurally rather than by running the upstream
// JavaScript regular expressions: the patterns are re-stated as the bracket/tag
// checks they express, which keeps the Enter path free of a regex engine. Each
// rule cites the JSON entry it mirrors.
#pragma once

#include <string>

#include "languages.hpp"

namespace nc {

// What VS Code does with the new line, from languageConfiguration.ts IndentAction.
enum class EnterIndentAction {
    None,          // keep the entered line's indentation
    Indent,        // one level deeper
    IndentOutdent, // deeper, and the text that moved down goes one level back
    Outdent,       // one level shallower
};

struct EnterEdit {
    EnterIndentAction action = EnterIndentAction::None;
    // Indentation of the new (middle) line, already materialised as spaces/tabs.
    std::string indent;
    // Text appended right after that indentation (VS Code `appendText`, e.g. " * ").
    std::string appendText;
    // IndentOutdent only: the text that followed the caret moves to its own line
    // with this indentation.
    std::string trailingIndent;
    // Markdown lists only: number of characters immediately before the caret (on
    // the line being left) to delete, which is how pressing Enter on an empty
    // list item ends the list instead of leaving a bare marker behind.
    size_t removeBeforeCaret = 0;
};

// Leading run of spaces and tabs.
std::string leadingWhitespace(const std::string &line);

// Width of a whitespace prefix in columns, with tab stops every `tabSize`.
int indentColumns(const std::string &whitespace, int tabSize);

// `columns` worth of indentation, as tabs (insertSpaces == false) or spaces.
std::string indentationText(int columns, int tabSize, bool insertSpaces);

// Computes what Enter does, mirroring VS Code's getEnterAction + the
// `indentationRules` fallback:
//
//   previousLine  the line above the caret's line (may be empty)
//   beforeCaret   the caret's line up to the caret
//   afterCaret    the caret's line after the caret
//
// `beforeCaret` is the line being left behind, so its leading whitespace is the
// inherited indentation, exactly like `getIndentationAtPosition` (which truncates
// the run at the caret column).
EnterEdit computeEnterEdit(LanguageId language, int tabSize, bool insertSpaces,
                           const std::string &previousLine, const std::string &beforeCaret,
                           const std::string &afterCaret);

}  // namespace nc
