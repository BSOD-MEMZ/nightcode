#include "autoindent.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>

namespace nc {
namespace {

bool isSpace(char ch) { return ch == ' ' || ch == '\t'; }

std::string trimmedRight(const std::string &text) {
    size_t end = text.size();
    while (end > 0 && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(0, end);
}

std::string trimmedLeft(const std::string &text) {
    size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    return text.substr(begin);
}

bool isHtmlLanguage(LanguageId id) { return id == LanguageId::Html || id == LanguageId::Xml; }

// HTML void elements (extensions/html/language-configuration.json:37 and :50 list
// the same set inside their negative lookahead).
bool isVoidHtmlElement(const std::string &name) {
    static const char *const kVoid[] = {
        "area", "base", "br",   "col",   "embed",  "frame", "hr",    "html",
        "img",  "input", "keygen", "link", "menuitem", "meta", "param", "source",
        "track", "wbr",
    };
    for (const char *voidTag : kVoid) {
        if (name == voidTag) return true;
    }
    return false;
}

// The tag name of the opening tag that ends `text`, or an empty string when the
// text does not end with a complete, non-self-closing, non-void opening tag.
// Mirrors the `beforeText` pattern of the two HTML onEnterRules:
//   <(?!(?:area|base|...))([_:\w][_:\w-.\d]*)(?:(?:[^'"/>]|"[^"]*"|'[^']*')*?(?!\/)>)[^<]*$
std::string openingTagAtEnd(const std::string &text, LanguageId language) {
    const std::string trimmed = trimmedRight(text);
    if (trimmed.size() < 3 || trimmed.back() != '>') return {};
    // The tag must be the last thing on the line; `[^<]*$` in the pattern.
    const size_t lastClose = trimmed.rfind('>');
    if (lastClose == std::string::npos || lastClose + 1 != trimmed.size()) return {};
    // Walk back to the '<' that opens it, ignoring '>' inside quotes. The loop
    // starts before the final '>' so the tag's own terminator is not mistaken for
    // a finished tag standing in the way.
    size_t open = std::string::npos;
    char quote = 0;
    for (size_t i = trimmed.size() - 1; i-- > 0;) {
        const char ch = trimmed[i];
        if (quote) {
            if (ch == quote) quote = 0;
            continue;
        }
        if (ch == '"' || ch == '\'') {
            quote = ch;
            continue;
        }
        if (ch == '<') {
            open = i;
            break;
        }
        if (ch == '>') return {};  // a finished tag stands between us and '<'
    }
    if (open == std::string::npos || open + 1 >= trimmed.size()) return {};
    // `</div>`, `<!--`, `<!DOCTYPE`, `<?xml` never open a block.
    const char first = trimmed[open + 1];
    if (first == '/' || first == '!' || first == '?') return {};
    // Self-closing `<br/>`, `<div />`.
    size_t beforeClose = trimmed.size() - 1;
    while (beforeClose > open && isSpace(trimmed[beforeClose - 1])) --beforeClose;
    if (beforeClose > open + 1 && trimmed[beforeClose - 1] == '/') return {};

    size_t nameEnd = open + 1;
    while (nameEnd < trimmed.size()) {
        const char ch = trimmed[nameEnd];
        if (isSpace(ch) || ch == '>' || ch == '/') break;
        ++nameEnd;
    }
    if (nameEnd == open + 1) return {};
    std::string name = trimmed.substr(open + 1, nameEnd - open - 1);
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    // XML has no void elements (extensions/xml/language-configuration.json).
    if (language == LanguageId::Html && isVoidHtmlElement(name)) return {};
    // `(?!.*<\/\1>)`: an element closed on the same line does not indent.
    const std::string closing = "</" + name;
    if (trimmed.find(closing) != std::string::npos) return {};
    return name;
}

// True when the text that moves to the new line starts a closing tag (the
// `afterText` of the first HTML onEnterRule: ^<\/([_:\\w][_:\\w-.\d]*)\s*>).
bool startsWithClosingHtmlTag(const std::string &text) {
    const std::string trimmed = trimmedLeft(text);
    return trimmed.size() >= 3 && trimmed[0] == '<' && trimmed[1] == '/';
}

// Languages whose blocks are delimited by brackets, and which brackets open them.
// C/C++/C#/Java/JS/TS/Go/Rust/PHP/Dart use `{ ( [`
// (extensions/cpp/language-configuration.json:70-76,
//  extensions/typescript-basics/language-configuration.json:130-136);
// CSS only `{` (extensions/css/language-configuration.json:38-41);
// JSON `{` and `[`.
bool braceLanguage(LanguageId id) {
    switch (id) {
        case LanguageId::C:
        case LanguageId::Cpp:
        case LanguageId::CSharp:
        case LanguageId::Java:
        case LanguageId::JavaScript:
        case LanguageId::TypeScript:
        case LanguageId::Go:
        case LanguageId::Rust:
        case LanguageId::Php:
        case LanguageId::Dart:
        case LanguageId::Shell:
        case LanguageId::PowerShell:
        case LanguageId::Css:
        case LanguageId::Json:
        case LanguageId::CMake:
        case LanguageId::Lua:
            return true;
        default:
            return false;
    }
}

// Opening brackets that increase the indentation for `language`.
std::string increaseBrackets(LanguageId id) {
    switch (id) {
        case LanguageId::Css: return "{";
        case LanguageId::Json: return "{[";
        default: return "{[(";
    }
}

char matchingCloser(char open) {
    if (open == '{') return '}';
    if (open == '[') return ']';
    if (open == '(') return ')';
    return 0;
}

// The last non-space character of `text` when it is an opening bracket that
// increases the indentation. Quote/bracket bookkeeping is deliberately shallow:
// VS Code strips bracket characters that live inside strings and comments before
// matching, which needs the tokenizer; a bracket that is the last character of the
// line is almost never inside a string, and a false negative only means the
// inherited indentation is kept.
char trailingOpeningBracket(const std::string &text, LanguageId id) {
    const std::string trimmed = trimmedRight(text);
    if (trimmed.empty()) return 0;
    const char last = trimmed.back();
    const std::string opens = increaseBrackets(id);
    if (opens.find(last) == std::string::npos) return 0;
    return last;
}

// True when the text that moves down starts with the closer of `open`.
bool startsWithMatchingCloser(const std::string &text, char open) {
    const char close = matchingCloser(open);
    if (!close) return false;
    const std::string trimmed = trimmedLeft(text);
    return !trimmed.empty() && trimmed[0] == close;
}

// `decreaseIndentPattern` for the brace languages, e.g.
// ^\s*[\}\]\)].*$ (cpp) / ^\s*\} (css) / ^\s*[}\]] (json).
bool startsWithClosingBracket(const std::string &text, LanguageId id) {
    const std::string trimmed = trimmedLeft(text);
    if (trimmed.empty()) return false;
    const char first = trimmed[0];
    if (id == LanguageId::Css) return first == '}';
    if (id == LanguageId::Json) return first == '}' || first == ']';
    return first == '}' || first == ']' || first == ')';
}

// Python's only rule is the onEnterRule
//   ^\s*(?:def|class|for|if|elif|else|while|try|with|finally|except|async).*?:\s*$
// (extensions/python/language-configuration.json:57-62).
bool pythonBlockHeader(const std::string &text) {
    const std::string trimmed = trimmedRight(text);
    if (trimmed.empty() || trimmed.back() != ':') return false;
    // A trailing comment means the colon is not the last significant token.
    if (trimmed.find('#') != std::string::npos) {
        const size_t hash = trimmed.find('#');
        if (trimmed.find('"', hash) == std::string::npos &&
            trimmed.find('\'', hash) == std::string::npos) {
            return false;
        }
    }
    const std::string head = trimmedLeft(trimmed);
    static const char *const kBlocks[] = {"def",  "class", "for",   "if",     "elif",
                                          "else", "while", "try",   "with",   "finally",
                                          "except", "async", "match", "case"};
    for (const char *block : kBlocks) {
        const size_t length = std::char_traits<char>::length(block);
        if (head.size() > length && head.compare(0, length, block) == 0 &&
            !std::isalnum(static_cast<unsigned char>(head[length])) &&
            head[length] != '_') {
            return true;
        }
    }
    return false;
}

}  // namespace

namespace {

// One Markdown list/quote line, parsed for Enter continuation. VS Code's built-in
// Markdown support (extensions/markdown-language-features) continues `-`, `*`,
// `+`, `1.`/`1)`, blockquotes and task lists, and ends the list when the item is
// empty.
struct MarkdownListLine {
    bool valid = false;
    std::string indent;   // leading whitespace of the item
    std::string marker;   // continuation marker after the indent ("- ", "2. ", "- [ ] ")
    size_t removeBeforeCaret = 0;  // empty item: marker length to delete
};

MarkdownListLine parseMarkdownListLine(const std::string &line) {
    MarkdownListLine result;
    size_t i = 0;
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    result.indent = line.substr(0, i);
    const size_t markerStart = i;
    std::string marker;

    if (i < line.size() && line[i] == '>') {
        // Blockquote: `>` (one or more) plus an optional space.
        size_t p = i;
        while (p < line.size() && line[p] == '>') ++p;
        if (p < line.size() && line[p] == ' ') ++p;
        marker = line.substr(i, p - i);
        i = p;
    } else if (i < line.size() && (line[i] == '-' || line[i] == '*' || line[i] == '+')) {
        const char bullet = line[i];
        size_t p = i + 1;
        if (p >= line.size() || line[p] != ' ') return result;
        while (p < line.size() && line[p] == ' ') ++p;
        marker = std::string(1, bullet) + " ";
        i = p;
        // Task list checkbox: `- [ ] ` / `- [x] `. A continued item starts
        // unchecked, like VS Code.
        if (i + 2 < line.size() && line[i] == '[' &&
            (line[i + 1] == ' ' || line[i + 1] == 'x' || line[i + 1] == 'X') &&
            line[i + 2] == ']') {
            size_t q = i + 3;
            if (q < line.size() && line[q] == ' ') ++q;
            marker += "[ ] ";
            i = q;
        }
    } else if (i < line.size() && line[i] >= '0' && line[i] <= '9') {
        size_t p = i;
        long number = 0;
        while (p < line.size() && line[p] >= '0' && line[p] <= '9') {
            number = std::min<long>(number * 10 + (line[p] - '0'), 999999);
            ++p;
        }
        if (p >= line.size() || (line[p] != '.' && line[p] != ')')) return result;
        const char delimiter = line[p];
        ++p;
        if (p >= line.size() || line[p] != ' ') return result;
        while (p < line.size() && line[p] == ' ') ++p;
        marker = std::to_string(number + 1) + delimiter + " ";
        i = p;
    } else {
        return result;
    }

    size_t contentEnd = line.size();
    while (contentEnd > i && (line[contentEnd - 1] == ' ' || line[contentEnd - 1] == '\t')) {
        --contentEnd;
    }
    result.valid = true;
    if (contentEnd <= i) {
        // Empty item: Enter ends the list, so delete the marker from this line.
        result.removeBeforeCaret = i - markerStart;
    } else {
        result.marker = marker;
    }
    return result;
}

}  // namespace

std::string leadingWhitespace(const std::string &line) {
    size_t end = 0;
    while (end < line.size() && isSpace(line[end])) ++end;
    return line.substr(0, end);
}

int indentColumns(const std::string &whitespace, int tabSize) {
    const int tab = tabSize > 0 ? tabSize : 4;
    int columns = 0;
    for (const char ch : whitespace) {
        columns = ch == '\t' ? (columns / tab + 1) * tab : columns + 1;
    }
    return columns;
}

std::string indentationText(int columns, int tabSize, bool insertSpaces) {
    if (columns < 0) columns = 0;
    const int tab = tabSize > 0 ? tabSize : 4;
    std::string text;
    if (insertSpaces) {
        text.assign(static_cast<size_t>(columns), ' ');
        return text;
    }
    while (columns >= tab) {
        text.push_back('\t');
        columns -= tab;
    }
    text.append(static_cast<size_t>(columns), ' ');
    return text;
}

EnterEdit computeEnterEdit(LanguageId language, int tabSize, bool insertSpaces,
                           const std::string &previousLine, const std::string &beforeCaret,
                           const std::string &afterCaret) {
    (void)previousLine;  // only onEnterRule.previousLineText uses it, and no
                         // supported language needs it for a plain Enter.
    const std::string baseWhitespace = leadingWhitespace(beforeCaret);
    const int baseColumns = indentColumns(baseWhitespace, tabSize);
    const int step = tabSize > 0 ? tabSize : 4;

    EnterEdit edit;
    edit.action = EnterIndentAction::None;

    // --- Markdown lists/quotes (language-configuration has no rules for these) --
    if (language == LanguageId::Markdown) {
        const MarkdownListLine list = parseMarkdownListLine(beforeCaret);
        if (list.valid) {
            edit.indent = list.indent;
            edit.appendText = list.marker;
            edit.removeBeforeCaret = list.removeBeforeCaret;
            return edit;
        }
    }

    // --- language onEnterRules, first match wins (onEnter.ts:52-107) ----------
    if (isHtmlLanguage(language)) {
        // extensions/html/language-configuration.json:36-48. The first rule also
        // requires the text after the caret to be a closing tag.
        const std::string tag = openingTagAtEnd(beforeCaret, language);
        if (!tag.empty() && startsWithClosingHtmlTag(afterCaret)) {
            edit.action = EnterIndentAction::IndentOutdent;
        } else if (!tag.empty()) {
            edit.action = EnterIndentAction::Indent;
        }
    } else if (language == LanguageId::Python) {
        if (pythonBlockHeader(beforeCaret)) edit.action = EnterIndentAction::Indent;
    } else if (braceLanguage(language)) {
        // cpp/typescript onEnterRules: `<open>|` + `</close>` / `{` + `}` get
        // indentOutdent; a bare trailing opener gets indent.
        const char open = trailingOpeningBracket(beforeCaret, language);
        if (open) {
            edit.action = startsWithMatchingCloser(afterCaret, open)
                              ? EnterIndentAction::IndentOutdent
                              : EnterIndentAction::Indent;
        }
    }

    // --- indentationRules fallback (autoIndent.ts:304-354) -------------------
    //
    // The new line first inherits the entered line's indentation, then the
    // decrease pattern is matched against the text that moves down. When it
    // matches, the new line is one level shallower — this is what makes `}` typed
    // on its own line line up with its block.
    int columns = baseColumns;
    if (edit.action == EnterIndentAction::Indent ||
        edit.action == EnterIndentAction::IndentOutdent) {
        columns += step;
    }
    if (edit.action == EnterIndentAction::None) {
        if (isHtmlLanguage(language)) {
            // extensions/html/language-configuration.json:53 decreaseIndentPattern.
            if (startsWithClosingHtmlTag(afterCaret)) columns -= step;
        } else if (braceLanguage(language)) {
            if (startsWithClosingBracket(afterCaret, language)) columns -= step;
        }
    }
    if (columns < 0) columns = 0;

    edit.indent = indentationText(columns, tabSize, insertSpaces);
    if (edit.action == EnterIndentAction::IndentOutdent) {
        // The trailing text keeps the entered line's own indentation (VS Code's
        // `normalIndent`, cursorTypeEditOperations.ts:553-562).
        edit.trailingIndent = indentationText(baseColumns, tabSize, insertSpaces);
    }
    return edit;
}

}  // namespace nc
