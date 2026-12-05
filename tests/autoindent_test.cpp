// Standalone check for VS Code's Enter indentation rules (src/autoindent.cpp).
//
// The expected values are the ones VS Code 1.104.0 produces with the defaults
// editor.tabSize = 4 / editor.insertSpaces = true and editor.autoIndent = "full".
#include <cstdio>
#include <string>

#include "autoindent.hpp"

int main() {
    int failures = 0;
    auto check = [&](bool condition, const char *what) {
        if (!condition) {
            std::printf("FAIL %s\n", what);
            ++failures;
        }
    };
    auto run = [](nc::LanguageId language, const char *before, const char *after,
                  int tabSize = 4, bool insertSpaces = true) {
        return nc::computeEnterEdit(language, tabSize, insertSpaces, "", before, after);
    };

    // --- helpers ------------------------------------------------------------
    check(nc::leadingWhitespace("    foo") == "    ", "leadingWhitespace spaces");
    check(nc::leadingWhitespace("\t\tfoo") == "\t\t", "leadingWhitespace tabs");
    check(nc::leadingWhitespace("foo") == "", "leadingWhitespace none");
    check(nc::indentColumns("\t", 4) == 4, "indentColumns one tab");
    check(nc::indentColumns("  ", 4) == 2, "indentColumns two spaces");
    check(nc::indentColumns("\t ", 4) == 5, "indentColumns tab then space");
    check(nc::indentationText(4, 4, true) == "    ", "indentationText spaces");
    check(nc::indentationText(4, 4, false) == "\t", "indentationText tab");
    check(nc::indentationText(6, 4, false) == "\t  ", "indentationText tab+spaces");

    // --- HTML: an opening tag indents (onEnterRules rule 2) ------------------
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Html, "<div>", "");
        check(edit.action == nc::EnterIndentAction::Indent, "html <div> indents");
        check(edit.indent == "    ", "html <div> indent is one level");
        check(edit.trailingIndent.empty(), "html <div> has no trailing indent");
    }
    {
        // Inside an already indented block the indentation accumulates.
        const nc::EnterEdit edit = run(nc::LanguageId::Html, "    <p>", "");
        check(edit.indent == "        ", "html nested indent accumulates");
    }
    // Tags with attributes, quoted '>' and custom elements behave the same.
    check(run(nc::LanguageId::Html, "<div class=\"a\">", "").action ==
              nc::EnterIndentAction::Indent,
          "html tag with attributes indents");
    check(run(nc::LanguageId::Html, "<div title=\"a > b\">", "").action ==
              nc::EnterIndentAction::Indent,
          "html '>' inside an attribute still indents");
    check(run(nc::LanguageId::Html, "<my-element>", "").action ==
              nc::EnterIndentAction::Indent,
          "html custom element indents");
    // Void, self-closing, closing, comment and doctype tags do not indent.
    check(run(nc::LanguageId::Html, "<br>", "").action == nc::EnterIndentAction::None,
          "html void element does not indent");
    check(run(nc::LanguageId::Html, "<img src=\"a.png\">", "").action ==
              nc::EnterIndentAction::None,
          "html img does not indent");
    check(run(nc::LanguageId::Html, "<div />", "").action == nc::EnterIndentAction::None,
          "html self-closing tag does not indent");
    check(run(nc::LanguageId::Html, "</div>", "").action == nc::EnterIndentAction::None,
          "html closing tag does not indent");
    check(run(nc::LanguageId::Html, "<!-- x -->", "").action == nc::EnterIndentAction::None,
          "html comment does not indent");
    check(run(nc::LanguageId::Html, "<div></div>", "").action == nc::EnterIndentAction::None,
          "html element closed on the same line does not indent");
    // XML has no void elements, so <br> closes.
    check(run(nc::LanguageId::Xml, "<br>", "").action == nc::EnterIndentAction::Indent,
          "xml <br> indents");

    // --- HTML: Enter between <div>|</div> is indentOutdent -------------------
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Html, "<div>", "</div>");
        check(edit.action == nc::EnterIndentAction::IndentOutdent,
              "html <div>|</div> is indentOutdent");
        check(edit.indent == "    ", "html indentOutdent middle line indented");
        check(edit.trailingIndent == "", "html indentOutdent closing tag at base");
    }
    {
        // Nested: both lines shift with the block.
        const nc::EnterEdit edit = run(nc::LanguageId::Html, "  <div>", "</div>");
        check(edit.indent == "      ", "html indentOutdent middle keeps base");
        check(edit.trailingIndent == "  ", "html indentOutdent trailing keeps base");
    }

    // --- HTML: a closing tag typed on its own line outdents ------------------
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Html, "", "</div>");
        check(edit.action == nc::EnterIndentAction::None, "html closing tag Enter is plain");
        check(edit.indent.empty(), "html unindented closing tag stays at column 0");
    }
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Html, "    ", "</div>");
        check(edit.indent.empty(), "html indented closing tag outdents one level");
    }

    // --- C-like braces ------------------------------------------------------
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Cpp, "void f() {", "");
        check(edit.action == nc::EnterIndentAction::Indent, "cpp '{' indents");
        check(edit.indent == "    ", "cpp '{' indent is one level");
    }
    {
        const nc::EnterEdit edit = run(nc::LanguageId::JavaScript, "if (x) {", "}");
        check(edit.action == nc::EnterIndentAction::IndentOutdent,
              "js '{' + '}' is indentOutdent");
        check(edit.indent == "    ", "js indentOutdent middle");
        check(edit.trailingIndent.empty(), "js indentOutdent closing brace at base");
    }
    {
        // '}' typed on an already indented line goes back one level.
        const nc::EnterEdit edit = run(nc::LanguageId::Cpp, "    ", "}");
        check(edit.indent.empty(), "cpp '}' outdents");
    }
    {
        // A line that opens a paren indents too (cpp increaseIndentPattern).
        check(run(nc::LanguageId::Cpp, "foo(", "").action == nc::EnterIndentAction::Indent,
              "cpp '(' indents");
        check(run(nc::LanguageId::Cpp, "a[", "").action == nc::EnterIndentAction::Indent,
              "cpp '[' indents");
    }
    {
        // CSS only treats '{' as an increase trigger.
        check(run(nc::LanguageId::Css, ".a {", "").action == nc::EnterIndentAction::Indent,
              "css '{' indents");
        check(run(nc::LanguageId::Css, "a(", "").action == nc::EnterIndentAction::None,
              "css '(' does not indent");
    }

    // --- Python -------------------------------------------------------------
    check(run(nc::LanguageId::Python, "def f():", "").action ==
              nc::EnterIndentAction::Indent,
          "python def indents");
    check(run(nc::LanguageId::Python, "    if x:", "").action ==
              nc::EnterIndentAction::Indent,
          "python if indents from its own level");
    check(run(nc::LanguageId::Python, "    return x", "").action ==
              nc::EnterIndentAction::None,
          "python ordinary line does not indent");
    check(run(nc::LanguageId::Python, "x = 1  # note:", "").action ==
              nc::EnterIndentAction::None,
          "python comment colon does not indent");

    // --- languages with no rules keep the indentation -----------------------
    check(run(nc::LanguageId::Markdown, "  text", "").indent == "  ",
          "markdown keeps indentation");
    check(run(nc::LanguageId::PlainText, "    x", "").indent == "    ",
          "plain text keeps indentation");
    check(run(nc::LanguageId::Yaml, "  key: v", "").indent == "  ",
          "yaml keeps indentation");

    // --- Markdown lists/quotes continue, empty items end the list -----------
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Markdown, "- foo", "");
        check(edit.indent.empty() && edit.appendText == "- ",
              "markdown bullet continues");
        check(edit.removeBeforeCaret == 0, "markdown bullet keeps its marker");
    }
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Markdown, "  * item", "");
        check(edit.indent == "  " && edit.appendText == "* ",
              "markdown nested bullet keeps indentation");
    }
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Markdown, "2. foo", "");
        check(edit.appendText == "3. ", "markdown ordered list increments");
    }
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Markdown, "9) foo", "");
        check(edit.appendText == "10) ", "markdown ordered list keeps the delimiter");
    }
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Markdown, "- [x] done", "");
        check(edit.appendText == "- [ ] ", "markdown task list continues unchecked");
    }
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Markdown, "> quote", "");
        check(edit.appendText == "> ", "markdown blockquote continues");
    }
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Markdown, "- foo", "bar");
        check(edit.appendText == "- ", "markdown continuation ignores text after the caret");
    }
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Markdown, "- ", "");
        check(edit.appendText.empty() && edit.removeBeforeCaret == 2,
              "markdown empty item ends the list");
    }
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Markdown, "- [ ] ", "");
        check(edit.appendText.empty() && edit.removeBeforeCaret == 6,
              "markdown empty task item ends the list");
    }
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Markdown, "plain", "");
        check(edit.appendText.empty() && edit.removeBeforeCaret == 0,
              "markdown ordinary line has no marker");
    }

    // --- tabs instead of spaces --------------------------------------------
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Cpp, "\tif (x) {", "", 4, false);
        check(edit.indent == "\t\t", "cpp tabs indent with a tab");
    }
    {
        const nc::EnterEdit edit = run(nc::LanguageId::Html, "<div>", "", 2, true);
        check(edit.indent == "  ", "html honours the tab size");
    }

    if (failures == 0) {
        std::printf("autoindent_test: all checks passed\n");
        return 0;
    }
    std::printf("autoindent_test: %d failure(s)\n", failures);
    return 1;
}
