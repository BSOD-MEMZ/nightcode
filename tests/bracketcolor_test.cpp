// Tests for src/bracketcolor.cpp: depth tracking, comment/string exclusion.
// deps: languages.cpp
#include "../src/bracketcolor.hpp"

#include <cstdio>
#include <string>
#include <vector>

#include "../src/languages.hpp"

static int failures = 0;

void check(bool ok, const char *what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL: %s\n", what);
    }
}

int main() {
    // C++ is the reference lexer: SCE_C_OPERATOR covers brackets, comments and
    // strings have their own styles.
    const nc::LanguageId cpp = nc::LanguageId::Cpp;

    {
        // Nesting depth: a(b[c]{d})e -> '(' depth 1, '[' depth 2, ']' shrinks,
        // then '{' depth 2 again; closers bring it back to 0.
        const std::string text = "a(b[c]{d})e";
        const unsigned char styles[] = {0, 16, 0, 16, 0, 16, 16, 16, 16, 16, 0};
        std::vector<nc::BracketSpan> spans;
        const long long end =
            nc::collectBracketSpans(cpp, text.data(), styles, text.size(), 0, &spans);
        check(end == 0, "balanced brackets return depth 0");
        check(spans.size() == 3, "three openers are emitted");
        if (spans.size() == 3) {
            check(spans[0].position == 1 && spans[0].depth == 1, "first opener depth 1");
            check(spans[1].position == 3 && spans[1].depth == 2, "second opener depth 2");
            check(spans[2].position == 6 && spans[2].depth == 2, "third opener depth 2");
        }
    }

    {
        // Unbalanced closer clamps at 0 instead of going negative.
        const std::string text = "})";
        const unsigned char styles[] = {16, 16};
        std::vector<nc::BracketSpan> spans;
        const long long end =
            nc::collectBracketSpans(cpp, text.data(), styles, text.size(), 0, &spans);
        check(end == 0 && spans.empty(), "unbalanced closers clamp at depth 0");
    }

    {
        // Brackets inside comments and strings are skipped (VS Code's AST
        // behaviour), and they do not change the running depth.
        const std::string text = "{ // ) [ ( \n a \"x}\" b";
        // Styles: { op, comment chars, a, x, } string, b.
        std::vector<unsigned char> styles(text.size(), 16);
        // Line comment from after '{' to the newline.
        for (size_t i = 2; i < 11; ++i) styles[i] = 1;   // SCE_C_COMMENTLINE
        styles[11] = 0;                                  // \n
        // String \"x}\" at 15..18.
        for (size_t i = 15; i <= 18; ++i) styles[i] = 6;  // SCE_C_STRING
        std::vector<nc::BracketSpan> spans;
        const long long end =
            nc::collectBracketSpans(cpp, text.data(), styles.data(), text.size(), 0, &spans);
        check(end == 1, "comment/string brackets do not change depth (the { stays open)");
        check(spans.size() == 1 && spans[0].position == 0 && spans[0].depth == 1,
              "only the real opener is emitted");
    }

    {
        // Depth carries across calls: a buffer split in the middle of nesting.
        const std::string first = "if (x) {";
        std::vector<unsigned char> firstStyles(first.size(), 16);
        std::vector<nc::BracketSpan> spans;
        long long depth = nc::collectBracketSpans(cpp, first.data(), firstStyles.data(),
                                                  first.size(), 0, &spans);
        check(depth == 1, "depth 1 after an open block");
        const std::string second = " } f()";
        std::vector<unsigned char> secondStyles(second.size(), 16);
        depth = nc::collectBracketSpans(cpp, second.data(), secondStyles.data(), second.size(),
                                        depth, &spans);
        check(depth == 0, "depth returns to 0 across the split");
        check(spans.size() == 1 && spans[0].position == 4 && spans[0].depth == 1,
              "the split emits only the second buffer's opener");
    }

    if (failures == 0) {
        std::printf("all bracketcolor tests passed\n");
        return 0;
    }
    std::printf("%d bracketcolor test(s) failed\n", failures);
    return 1;
}
