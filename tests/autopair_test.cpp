// Tests for the bracket/quote auto-closing rules (src/autopair.cpp).
//
// These are the cases the editor hit in practice: typing `(` after an identifier
// must not close it, `print(` must produce `print()`, and a quote inside a string
// must stay literal.
#include <cstdio>
#include <string>

#include "autopair.hpp"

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

nc::AutoPairInput make(nc::LanguageId language, char typed, const std::string &before,
                       const std::string &after) {
    nc::AutoPairInput input;
    input.language = language;
    input.typed = typed;
    input.before = before;
    input.after = after;
    return input;
}

}  // namespace

int main() {
    using nc::AutoPairAction;
    using nc::LanguageId;

    // The user's original complaint: `print(` should become `print()`.
    check(nc::decideAutoPair(make(LanguageId::Python, '(', "print", "")) ==
              AutoPairAction::InsertPair,
          "python: ( at end of document pairs");

    // But not in front of a word: `(x` is not `()x`.
    check(nc::decideAutoPair(make(LanguageId::Cpp, '(', "", "x")) == AutoPairAction::None,
          "cpp: ( before an identifier does not pair");

    check(nc::decideAutoPair(make(LanguageId::Cpp, '(', "", ")")) ==
              AutoPairAction::InsertPair,
          "cpp: ( before ) pairs");

    check(nc::decideAutoPair(make(LanguageId::Cpp, '[', "", " ")) ==
              AutoPairAction::InsertPair,
          "cpp: [ before a space pairs");

    check(nc::decideAutoPair(make(LanguageId::Cpp, '{', "", "\r\n")) ==
              AutoPairAction::InsertPair,
          "cpp: { at end of line pairs");

    // Wrapping a selection works for brackets and quotes.
    auto selected = make(LanguageId::Cpp, '(', "", "");
    selected.hasSelection = true;
    check(nc::decideAutoPair(selected) == AutoPairAction::WrapSelection,
          "cpp: ( with a selection wraps it");

    auto selectedQuote = make(LanguageId::Cpp, '"', "", "");
    selectedQuote.hasSelection = true;
    check(nc::decideAutoPair(selectedQuote) == AutoPairAction::WrapSelection,
          "cpp: \" with a selection wraps it");

    // Overtype only applies to a closer the pair logic inserted.
    auto overtype = make(LanguageId::Cpp, ')', "(", ")");
    overtype.closingWasAutoInserted = true;
    check(nc::decideAutoPair(overtype) == AutoPairAction::SkipOver,
          "cpp: typing the auto-inserted closer steps over it");

    auto typedCloser = make(LanguageId::Cpp, ')', "(", ")");
    check(nc::decideAutoPair(typedCloser) == AutoPairAction::None,
          "cpp: a closer the user typed is inserted normally");

    // Quotes inside a string or a comment stay literal.
    auto inString = make(LanguageId::Cpp, '"', "std::string s = ", "");
    inString.beforeRole = nc::TokenRole::String;
    check(nc::decideAutoPair(inString) == AutoPairAction::None,
          "cpp: a quote inside a string is not paired");

    auto afterString = make(LanguageId::Cpp, '"', "", "");
    afterString.afterRole = nc::TokenRole::Comment;
    check(nc::decideAutoPair(afterString) == AutoPairAction::None,
          "cpp: a quote at a comment start is not paired");

    // Plain text has no pairs at all; Markdown pairs brackets and quotes.
    check(nc::decideAutoPair(make(LanguageId::PlainText, '(', "", "")) == AutoPairAction::None,
          "plain text: ( does not pair");
    check(nc::decideAutoPair(make(LanguageId::Markdown, '[', "", "")) ==
              AutoPairAction::InsertPair,
          "markdown: [ pairs");
    check(nc::decideAutoPair(make(LanguageId::JavaScript, '`', "", "")) ==
              AutoPairAction::InsertPair,
          "javascript: backtick pairs");
    check(nc::decideAutoPair(make(LanguageId::Cpp, '`', "", "")) == AutoPairAction::None,
          "cpp: backtick does not pair");

    // JSON has no single-quoted strings.
    check(nc::closingFor(LanguageId::Json, '\'') == 0, "json: single quote has no closer");
    check(nc::closingFor(LanguageId::Json, '"') == '"', "json: double quote closes");

    // Backspace between an empty pair deletes both characters.
    check(nc::deletesEmptyPair('(', ')'), "backspace: () deletes both");
    check(nc::deletesEmptyPair('{', '}'), "backspace: {} deletes both");
    check(nc::deletesEmptyPair('"', '"'), "backspace: \"\" deletes both");
    check(!nc::deletesEmptyPair('(', ']'), "backspace: (] is not a pair");
    check(!nc::deletesEmptyPair('a', 'b'), "backspace: letters are not a pair");

    // autoClosingComments: the HTML/XML `<!--` / `-->` pair.
    check(nc::commentClosingFor(nc::LanguageId::Html, "<!--") == "-->",
          "html comment opener closes");
    check(nc::commentClosingFor(nc::LanguageId::Xml, "  <!--") == "-->",
          "xml comment opener closes");
    check(nc::commentClosingFor(nc::LanguageId::Html, "<!-- x --><!--") == "-->",
          "a second comment closes");
    check(nc::commentClosingFor(nc::LanguageId::Html, "<!-- x ").empty(),
          "inside a comment does not close again");
    check(nc::commentClosingFor(nc::LanguageId::Html, "<!-").empty(),
          "an incomplete opener does not close");
    check(nc::commentClosingFor(nc::LanguageId::Cpp, "/*").empty(),
          "other languages have no comment pair");
    check(nc::commentClosingFor(nc::LanguageId::Html, "<div>").empty(),
          "a normal tag is not a comment");

    if (failures == 0) {
        std::printf("all autopair tests passed\n");
        return 0;
    }
    std::printf("%d autopair check(s) failed\n", failures);
    return 1;
}
