#include "autopair.hpp"

#include <cstring>

namespace nc {
namespace {

// VS Code 1.104.0, src/vs/editor/common/languages/supports/characterPair.ts:
//   DEFAULT_AUTOCLOSE_BEFORE_LANGUAGE_DEFINED_QUOTES   = ";:.,=}])> \n\t"
//   DEFAULT_AUTOCLOSE_BEFORE_LANGUAGE_DEFINED_BRACKETS = "'\"`;:.,=}])> \n\t"
// The typed pair is only inserted when the character after the caret is in the
// matching set; typing `(` right before a word must not close it.
constexpr const char *kAutoCloseBeforeQuotes = ";:.,=}])> \n\t\r";
constexpr const char *kAutoCloseBeforeBrackets = "'\"`;:.,=}])> \n\t\r";

bool inSet(const char *set, char c) { return c != '\0' && std::strchr(set, c) != nullptr; }

// A language that only gets the brackets and double quotes (Markdown, diff,
// plain text and the config formats), and one that also gets single quotes and
// backticks. Kept as a switch so adding a language stays a one-line change.
struct PairSet {
    bool brackets = true;      // () [] {}
    bool singleQuote = true;   // '
    bool doubleQuote = true;   // "
    bool backtick = false;     // `
};

PairSet pairsFor(LanguageId language) {
    PairSet set;
    switch (language) {
        case LanguageId::PlainText:
        case LanguageId::Ini:
        case LanguageId::Diff:
            set.brackets = false;
            set.singleQuote = false;
            set.doubleQuote = false;
            break;
        case LanguageId::Json:
            // JSON has no single-quoted strings.
            set.singleQuote = false;
            break;
        case LanguageId::Markdown:
        case LanguageId::JavaScript:
        case LanguageId::TypeScript:
        case LanguageId::Shell:
        case LanguageId::PowerShell:
            set.backtick = true;
            break;
        case LanguageId::C:
        case LanguageId::Cpp:
        case LanguageId::CSharp:
        case LanguageId::Java:
        case LanguageId::Go:
        case LanguageId::Rust:
        case LanguageId::Php:
        case LanguageId::Sql:
        case LanguageId::Python:
        case LanguageId::Ruby:
        case LanguageId::Perl:
        case LanguageId::Lua:
        case LanguageId::Dart:
        case LanguageId::Yaml:
        case LanguageId::Toml:
        case LanguageId::Css:
        case LanguageId::Html:
        case LanguageId::Xml:
        case LanguageId::Latex:
        case LanguageId::Batch:
        case LanguageId::Makefile:
        case LanguageId::CMake:
        default:
            break;
    }
    return set;
}

}  // namespace

char closingFor(LanguageId language, char open) {
    const PairSet set = pairsFor(language);
    if (set.brackets) {
        switch (open) {
            case '(': return ')';
            case '[': return ']';
            case '{': return '}';
            default: break;
        }
    }
    if (open == '"' && set.doubleQuote) return '"';
    if (open == '\'' && set.singleQuote) return '\'';
    if (open == '`' && set.backtick) return '`';
    return 0;
}

bool isClosingChar(char c) { return c == ')' || c == ']' || c == '}' || c == '"' || c == '\'' || c == '`'; }

bool isCodeRole(TokenRole role) {
    switch (role) {
        case TokenRole::Comment:
        case TokenRole::DocComment:
        case TokenRole::String:
        case TokenRole::Escape:
            return false;
        default:
            return true;
    }
}

bool deletesEmptyPair(char open, char close) {
    switch (open) {
        case '(': return close == ')';
        case '[': return close == ']';
        case '{': return close == '}';
        case '"': return close == '"';
        case '\'': return close == '\'';
        case '`': return close == '`';
        default: return false;
    }
}

AutoPairAction decideAutoPair(const AutoPairInput &input) {
    const char open = input.typed;
    if (open == 0) return AutoPairAction::None;
    const bool isQuote = (open == '"' || open == '\'' || open == '`');

    // Overtype: the typed character is itself a closing character that the pair
    // logic inserted a moment ago, so the caret sits right before it. Stepping
    // over it is `autoClosingOvertype: "auto"`; a closer the user typed is a
    // normal insertion.
    if (input.closingWasAutoInserted && !input.hasSelection && !input.after.empty() &&
        input.after[0] == open && isClosingChar(open)) {
        return AutoPairAction::SkipOver;
    }

    const char close = closingFor(input.language, open);

    // A quote inside a string or a comment must stay literal: pairing there is
    // what makes `"` in `"a\"b"` insert a second quote in VS Code's editor.
    if (isQuote && (!isCodeRole(input.beforeRole) || !isCodeRole(input.afterRole))) {
        return AutoPairAction::None;
    }

    if (close == 0) return AutoPairAction::None;

    if (input.hasSelection) {
        // Surrounding pairs are offered for every character that has a closing
        // pair, quotes included: typing `"` over a selection wraps it.
        return AutoPairAction::WrapSelection;
    }

    const char next = input.after.empty() ? '\0' : input.after[0];
    const char *set = isQuote ? kAutoCloseBeforeQuotes : kAutoCloseBeforeBrackets;
    // End of document behaves like end of line: none of VS Code's autoCloseBefore
    // sets contain NUL, but nothing follows, so a pair is inserted.
    if (next == '\0' || inSet(set, next)) return AutoPairAction::InsertPair;
    return AutoPairAction::None;
}

std::string commentClosingFor(LanguageId language, const std::string &beforeCaret) {
    if (language != LanguageId::Html && language != LanguageId::Xml) return {};
    if (beforeCaret.size() < 4 || beforeCaret.compare(beforeCaret.size() - 4, 4, "<!--") != 0) {
        return {};
    }
    // Only a new comment is opened when every earlier opener is already closed;
    // otherwise the caret is inside an existing comment and the pair is noise.
    size_t opens = 0;
    size_t closes = 0;
    for (size_t pos = 0; (pos = beforeCaret.find("<!--", pos)) != std::string::npos; pos += 4) {
        ++opens;
    }
    for (size_t pos = 0; (pos = beforeCaret.find("-->", pos)) != std::string::npos; pos += 3) {
        ++closes;
    }
    if (opens != closes + 1) return {};
    return "-->";
}

}  // namespace nc
