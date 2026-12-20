// Standalone check for the pure snippet expansion engine (src/snippet.cpp).
#include <cstdio>
#include <string>

#include "snippet.hpp"

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

std::string rangesText(const nc::SnippetExpansion &e) {
    std::string text;
    for (size_t i = 0; i < e.ranges.size(); ++i) {
        if (i != 0) text += ' ';
        text += std::to_string(e.ranges[i].index) + "@" + std::to_string(e.ranges[i].start) +
                "-" + std::to_string(e.ranges[i].end);
    }
    return text;
}

std::string orderText(const nc::SnippetExpansion &e) {
    std::string text;
    for (size_t i = 0; i < e.tabstopOrder.size(); ++i) {
        if (i != 0) text += ',';
        text += std::to_string(e.tabstopOrder[i]);
    }
    return text;
}

// Checks the inserted text, every range (index@start-end) and the tabstop order
// in one call. Range strings list occurrences in traversal order.
void checkExpansion(const char *what, const std::string &templ, const std::string &expectedText,
                    const std::string &expectedRanges, const std::string &expectedOrder,
                    const nc::SnippetContext &context = nc::SnippetContext{}) {
    nc::SnippetExpansion out;
    std::string error;
    if (!nc::expandSnippet(templ, context, out, &error)) {
        std::printf("FAIL %s: unexpected error [%s] for [%s]\n", what, error.c_str(),
                    templ.c_str());
        ++failures;
        return;
    }
    if (out.text != expectedText) {
        std::printf("FAIL %s: expected text [%s], got [%s]\n", what, expectedText.c_str(),
                    out.text.c_str());
        ++failures;
    }
    const std::string ranges = rangesText(out);
    if (ranges != expectedRanges) {
        std::printf("FAIL %s: expected ranges [%s], got [%s]\n", what, expectedRanges.c_str(),
                    ranges.c_str());
        ++failures;
    }
    const std::string order = orderText(out);
    if (order != expectedOrder) {
        std::printf("FAIL %s: expected order [%s], got [%s]\n", what, expectedOrder.c_str(),
                    order.c_str());
        ++failures;
    }
    if (out.finalIndex != 0) {
        std::printf("FAIL %s: finalIndex should be 0, got %d\n", what, out.finalIndex);
        ++failures;
    }
}

void checkMalformed(const char *what, const std::string &templ) {
    nc::SnippetExpansion out;
    out.text = "stale";
    out.ranges.push_back(nc::SnippetRange{1, 0, 1});
    out.tabstopOrder.push_back(1);
    out.finalIndex = 7;
    std::string error = "stale error";
    const bool ok = nc::expandSnippet(templ, nc::SnippetContext{}, out, &error);
    if (ok) {
        std::printf("FAIL %s: malformed input [%s] was accepted\n", what, templ.c_str());
        ++failures;
        return;
    }
    if (error.empty() || error == "stale error") {
        std::printf("FAIL %s: no error message for [%s]\n", what, templ.c_str());
        ++failures;
    }
    if (!out.text.empty() || !out.ranges.empty() || !out.tabstopOrder.empty() ||
        out.finalIndex != 0) {
        std::printf("FAIL %s: failure did not reset the output for [%s]\n", what, templ.c_str());
        ++failures;
    }
}

}  // namespace

int main() {
    // ---- plain text, basic tabstops, stable order -------------------------
    checkExpansion("empty template", "", "", "", "");
    checkExpansion("plain text", "plain text", "plain text", "", "");
    checkExpansion("bare $1 gets a final tabstop", "$1", "", "1@0-0 0@0-0", "1,0");
    checkExpansion("tabstop in the middle", "a $1 b", "a  b", "1@2-2 0@4-4", "1,0");
    checkExpansion("braced ${1}", "${1}", "", "1@0-0 0@0-0", "1,0");
    checkExpansion("traversal order is not numeric", "$2 ${1:x}", " x", "2@0-0 1@1-2 0@2-2",
                   "2,1,0");
    checkExpansion("several empty tabstops", "x$1y$2z", "xyz", "1@1-1 2@2-2 0@3-3", "1,2,0");
    checkExpansion("leading zeros mean the same index", "$01", "", "1@0-0 0@0-0", "1,0");
    checkExpansion("digits end at the first non-digit", "$2a", "a", "2@0-0 0@1-1", "2,0");
    checkExpansion("dollar text before a tabstop", "$$1", "$", "1@1-1 0@1-1", "1,0");

    // ---- placeholders with defaults and nested placeholders ---------------
    checkExpansion("simple default", "${1:hello}", "hello", "1@0-5 0@5-5", "1,0");
    checkExpansion("default in context", "x${1:hello}y", "xhelloy", "1@1-6 0@7-7", "1,0");
    checkExpansion("nested defaults", "${1:${2:inner} outer}", "inner outer",
                   "1@0-11 2@0-5 0@11-11", "1,2,0");
    checkExpansion("nested default with siblings", "${1:a ${2:b} c}", "a b c",
                   "1@0-5 2@2-3 0@5-5", "1,2,0");
    checkExpansion("nested empty placeholder", "${1:${2:}}", "", "1@0-0 2@0-0 0@0-0", "1,2,0");
    checkExpansion("empty default counts as a placeholder", "${1:}", "", "1@0-0 0@0-0", "1,0");

    // ---- choices -----------------------------------------------------------
    checkExpansion("choice inserts its first option", "${1|one,two,three|}", "one",
                   "1@0-3 0@3-3", "1,0");
    checkExpansion("choice escapes comma, pipe and backslash",
                   "${1|a\\,b,c\\|d,e\\\\f|}", "a,b", "1@0-3 0@3-3", "1,0");
    checkExpansion("escaped backslash inside an option", "${1|a\\\\b,c|}", "a\\b",
                   "1@0-3 0@3-3", "1,0");
    checkExpansion("single-option choice", "${1|only|}", "only", "1@0-4 0@4-4", "1,0");
    checkExpansion("choice nested in a placeholder default", "${1:pre ${2|x,y|} post}",
                   "pre x post", "1@0-10 2@4-5 0@10-10", "1,2,0");
    {
        nc::SnippetContext ctx;
        ctx.filename = "main.cpp";
        checkExpansion("choice options are not parsed for variables",
                       "${1|$TM_FILENAME,other|}", "$TM_FILENAME", "1@0-12 0@12-12", "1,0", ctx);
    }

    // ---- duplicated indexes mirror the first default with children ---------
    checkExpansion("mirrored placeholder", "${1:hello} $1", "hello hello",
                   "1@0-5 1@6-11 0@11-11", "1,0");
    checkExpansion("an earlier empty occurrence takes the later default", "$1 ${1:bar}",
                   "bar bar", "1@0-3 1@4-7 0@7-7", "1,0");
    checkExpansion("first default wins over a second one", "${1:first} ${1:second}",
                   "first first", "1@0-5 1@6-11 0@11-11", "1,0");
    checkExpansion("mirror copies nested placeholders", "${1:a ${2:b}} ${1:x}", "a b a b",
                   "1@0-3 2@2-3 1@4-7 2@6-7 0@7-7", "1,2,0");
    checkExpansion("empty first default uses a later default", "${1:} ${1:bar}", "bar bar",
                   "1@0-3 1@4-7 0@7-7", "1,0");
    checkExpansion("mirror next to its master", "$1${1:z}", "zz", "1@0-1 1@1-2 0@2-2", "1,0");
    checkExpansion("three occurrences share one value", "${1:x} $1 ${1:y}", "x x x",
                   "1@0-1 1@2-3 1@4-5 0@5-5", "1,0");
    checkExpansion("two empty mirrors", "${1:} $1", " ", "1@0-0 1@1-1 0@1-1", "1,0");
    checkExpansion("choice mirrors its first option", "${1|x,y|} $1", "x x",
                   "1@0-1 1@2-3 0@3-3", "1,0");

    // ---- variables ---------------------------------------------------------
    nc::SnippetContext ctx;
    ctx.selectedText = "SEL";
    ctx.currentLine = "int main() {";
    ctx.currentWord = "main";
    ctx.filename = "main.cpp";
    ctx.filenameBase = "main";
    ctx.directory = "C:\\src";
    ctx.filepath = "C:\\src\\main.cpp";
    ctx.lineIndex = 4;
    ctx.lineNumber = 5;

    const std::string allVariables =
        "$TM_SELECTED_TEXT|$TM_CURRENT_LINE|$TM_CURRENT_WORD|$TM_FILENAME|$TM_FILENAME_BASE|"
        "$TM_DIRECTORY|$TM_FILEPATH|$TM_LINE_INDEX|$TM_LINE_NUMBER";
    const std::string allValues =
        "SEL|int main() {|main|main.cpp|main|C:\\src|C:\\src\\main.cpp|4|5";
    checkExpansion("all bare variables", allVariables, allValues, "", "", ctx);
    checkExpansion("all braced variables",
                   "${TM_SELECTED_TEXT}|${TM_CURRENT_LINE}|${TM_CURRENT_WORD}|${TM_FILENAME}|"
                   "${TM_FILENAME_BASE}|${TM_DIRECTORY}|${TM_FILEPATH}|${TM_LINE_INDEX}|"
                   "${TM_LINE_NUMBER}",
                   allValues, "", "", ctx);
    checkExpansion("unknown variables and defaults", "[$UNKNOWN][${UNKNOWN}][${UNKNOWN:fallback}]",
                   "[][][fallback]", "", "");
    checkExpansion("known variable ignores its default", "${TM_FILENAME:fallback}", "main.cpp",
                   "", "", ctx);
    checkExpansion("default may contain another variable",
                   "${UNKNOWN:${TM_FILENAME:fallback}}", "main.cpp", "", "", ctx);
    checkExpansion("empty selection uses the default", "${TM_SELECTED_TEXT:fallback}",
                   "fallback", "", "");
    checkExpansion("selected text wins over the default", "${TM_SELECTED_TEXT:fallback}", "SEL",
                   "", "", ctx);
    checkExpansion("empty current word uses the default", "${TM_CURRENT_WORD:fallback}",
                   "fallback", "", "");
    checkExpansion("current word wins over the default", "${TM_CURRENT_WORD:fallback}", "main",
                   "", "", ctx);
    checkExpansion("current line is defined even when empty", "${TM_CURRENT_LINE:fallback}", "",
                   "", "");
    checkExpansion("current line is available", "${TM_CURRENT_LINE:fallback}", "int main() {",
                   "", "", ctx);
    checkExpansion("default line numbers", "$TM_LINE_INDEX/$TM_LINE_NUMBER", "0/1", "", "");
    checkExpansion("unknown variable next to text", "a${NOPE}b", "ab", "", "");
    checkExpansion("variable inside a placeholder default", "${1:file $TM_FILENAME}",
                   "file main.cpp", "1@0-13 0@13-13", "1,0", ctx);
    checkExpansion("placeholder inside an unknown variable's default",
                   "${UNKNOWN:${1:x}}", "x", "1@0-1 0@1-1", "1,0");
    checkExpansion("placeholder inside an unresolved default stays",
                   "${TM_SELECTED_TEXT:${1:x}}", "x", "1@0-1 0@1-1", "1,0");
    checkExpansion("placeholder inside a resolved variable's default disappears",
                   "${TM_SELECTED_TEXT:${1:x}}", "SEL", "0@3-3", "0", ctx);
    checkExpansion("choice placeholder inside a variable default",
                   "${UNKNOWN:${1|a,b|}}", "a", "1@0-1 0@1-1", "1,0");
    checkExpansion("current-word default can hold a placeholder",
                   "${TM_CURRENT_WORD:${1:x}}", "x", "1@0-1 0@1-1", "1,0");
    checkExpansion("resolved current word hides its placeholder default",
                   "${TM_CURRENT_WORD:${1:x}}", "main", "0@4-4", "0", ctx);
    {
        nc::SnippetContext literal;
        literal.selectedText = "${1:literal} $TM_FILENAME";
        checkExpansion("variable values are inserted literally", "$TM_SELECTED_TEXT",
                       "${1:literal} $TM_FILENAME", "", "", literal);
    }

    // ---- final tabstop -----------------------------------------------------
    checkExpansion("explicit final tabstop at the end", "${1:foo} $0", "foo ",
                   "1@0-3 0@4-4", "1,0");
    checkExpansion("explicit final tabstop at the start", "$0${1:foo}", "foo",
                   "0@0-0 1@0-3", "1,0");
    checkExpansion("only a final tabstop", "$0", "", "0@0-0", "0");
    checkExpansion("final tabstop with default", "${0:done}", "done", "0@0-4", "0");
    checkExpansion("explicit zero is not appended twice", "$2 $1 $0", "  ",
                   "2@0-0 1@1-1 0@2-2", "2,1,0");
    checkExpansion("zero moves to the end of the order", "$0$2$1", "",
                   "0@0-0 2@0-0 1@0-0", "2,1,0");
    checkExpansion("final tabstop is inserted after trailing text", "${1:foo} tail", "foo tail",
                   "1@0-3 0@8-8", "1,0");
    checkExpansion("no placeholder means no final tabstop", "plain", "plain", "", "");
    checkExpansion("a variable alone adds no final tabstop", "$UNKNOWN", "", "", "");
    checkExpansion("a known variable alone adds no final tabstop", "${TM_FILENAME}", "main.cpp",
                   "", "", ctx);
    checkExpansion("final tabstop counts a placeholder lost to a variable",
                   "${TM_FILENAME:$1}", "main.cpp", "0@8-8", "0", ctx);
    checkExpansion("duplicate final tabstops are not mirrored", "$0 $0", " ",
                   "0@0-0 0@1-1", "0");
    checkExpansion("duplicate final tabstop defaults are not mirrored", "${0:a} ${0:b}",
                   "a b", "0@0-1 0@2-3", "0");

    // ---- escaping ----------------------------------------------------------
    checkExpansion("escaped dollar", "\\$1", "$1", "", "");
    checkExpansion("escaped placeholder", "\\${1:x}", "${1:x}", "", "");
    checkExpansion("escaped closing brace", "a\\}b", "a}b", "", "");
    checkExpansion("escaped backslash", "\\\\", "\\", "", "");
    checkExpansion("escaped backslash then tabstop", "\\\\$1", "\\", "1@1-1 0@1-1", "1,0");
    checkExpansion("two escaped dollars", "\\$1 \\$2", "$1 $2", "", "");
    checkExpansion("trailing backslash is literal", "abc\\", "abc\\", "", "");
    checkExpansion("only $, } and \\ are escapable", "\\n", "\\n", "", "");
    checkExpansion("escaped opening brace keeps the backslash", "\\{", "\\{", "", "");
    checkExpansion("escaped closing brace inside a default", "${1:a\\}b}", "a}b",
                   "1@0-3 0@3-3", "1,0");
    checkExpansion("escaped dollar inside a default", "${1:\\$1}", "$1", "1@0-2 0@2-2", "1,0");
    checkExpansion("escaped backslash inside a default", "${1:a\\\\b}", "a\\b",
                   "1@0-3 0@3-3", "1,0");
    checkExpansion("escaped dollar at the end", "\\$", "$", "", "");
    checkExpansion("lone dollar is literal", "$", "$", "", "");
    checkExpansion("dollar before space is literal", "$ x", "$ x", "", "");
    checkExpansion("stray closing brace is literal text", "${1:foo} }", "foo }",
                   "1@0-3 0@5-5", "1,0");
    checkExpansion("escaped variable name", "\\$TM_FILENAME", "$TM_FILENAME", "", "", ctx);
    checkExpansion("brace after a variable", "$TM_FILENAME\\}", "main.cpp}", "", "", ctx);

    // ---- malformed input ---------------------------------------------------
    checkMalformed("unterminated default", "${1:foo");
    checkMalformed("unterminated placeholder index", "${1");
    checkMalformed("unterminated dollar brace", "${");
    checkMalformed("empty braces", "${}");
    checkMalformed("junk after the index", "${1a}");
    checkMalformed("junk after a variable name", "${FOO-BAR}");
    checkMalformed("unterminated choice", "${1|a,b");
    checkMalformed("choice without its closing brace", "${1|a,b|");
    checkMalformed("empty trailing choice option", "${1|a,|}");
    checkMalformed("empty choice", "${1||}");
    checkMalformed("empty leading choice option", "${1|,a|}");
    checkMalformed("empty choice option in the middle", "${1|a,,b|}");
    checkMalformed("backslash at end of choice", "${1|a\\");
    checkMalformed("unterminated nested default", "${1:${2:x}");
    checkMalformed("escaped brace does not close the default", "${1:foo\\}");
    checkMalformed("unterminated variable default", "${UNKNOWN:${1:foo}");
    checkMalformed("unterminated variable", "${TM_FILENAME");
    checkMalformed("unterminated variable default after colon", "${TM_FILENAME:");
    checkMalformed("placeholder transformation is unsupported", "${1/foo/bar/}");
    checkMalformed("variable transformation is unsupported", "${FOO/upcase/}");
    checkMalformed("choice on the final tabstop", "${0|a,b|}");
    checkMalformed("recursive placeholder default", "${1:a $1}");
    checkMalformed("recursive nested placeholder default", "${1:${1:x}}");
    checkMalformed("cycle between defaults", "${1:${2:${1:x}}}");
    {
        std::string deep;
        for (int i = 0; i < 300; ++i) deep += "${1:";
        deep += "x";
        deep.append(300, '}');
        checkMalformed("nesting depth limit", deep);
    }

    // ---- non-ASCII bytes ---------------------------------------------------
    checkExpansion("UTF-8 around a default",
                   "\xE4\xBD\xA0" "\xE5\xA5\xBD" "${1:" "\xE4\xB8\x96" "\xE7\x95\x8C" "}!",
                   "\xE4\xBD\xA0" "\xE5\xA5\xBD" "\xE4\xB8\x96" "\xE7\x95\x8C" "!",
                   "1@6-12 0@13-13", "1,0");
    checkExpansion("4-byte UTF-8 prefix", "\xF0\x9F\x98\x80" "$1", "\xF0\x9F\x98\x80",
                   "1@4-4 0@4-4", "1,0");
    checkExpansion("non-ASCII byte after a dollar is literal",
                   "$" "\xE5\x8F\x98" "\xE9\x87\x8F", "$" "\xE5\x8F\x98" "\xE9\x87\x8F", "", "");
    checkExpansion("UTF-8 choice option", "${1|" "\xE4\xB8\xAD" "," "\xE6\x96\x87" "|}",
                   "\xE4\xB8\xAD", "1@0-3 0@3-3", "1,0");

    // ---- API behaviour -----------------------------------------------------
    {
        nc::SnippetExpansion out;
        out.text = "stale";
        out.ranges.push_back(nc::SnippetRange{9, 1, 2});
        std::string error = "stale";
        const bool ok = nc::expandSnippet("$1", nc::SnippetContext{}, out, &error);
        check(ok, "successful expansion with a pre-filled result");
        check(error.empty(), "success clears the error string");
        check(out.text.empty() && rangesText(out) == "1@0-0 0@0-0" &&
                  orderText(out) == "1,0",
              "success replaces the previous result");
        check(!nc::expandSnippet("${1:oops", nc::SnippetContext{}, out, nullptr),
              "failure with a null error slot returns false");
        check(out.text.empty() && out.ranges.empty() && out.tabstopOrder.empty() &&
                  out.finalIndex == 0,
              "a failed expansion resets the result");
    }

    if (failures == 0) {
        std::printf("snippet: all checks passed\n");
        return 0;
    }
    std::printf("snippet: %d check(s) failed\n", failures);
    return 1;
}
