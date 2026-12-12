// glob matcher tests. Pure: no filesystem walk, only the pattern rules
// (basename-at-any-depth, anchored depth, **, ?, classes, {a,b}).
#include "../src/glob.hpp"

#include <cstdio>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

bool match(const char *pattern, const char *path) {
    nc::GlobPattern compiled;
    std::string error;
    if (!compiled.compile(pattern, error)) {
        std::printf("FAIL: pattern %s did not compile: %s\n", pattern, error.c_str());
        ++failures;
        return false;
    }
    return compiled.matches(path);
}

}  // namespace

int main() {
    // ---- a pattern with no "/" matches the basename at any depth ---------
    check(match("*.cpp", "main.cpp"), "basename: shallow");
    check(match("*.cpp", "src/app/main.cpp"), "basename: nested");
    check(!match("*.cpp", "src/app/main.h"), "basename: wrong extension");
    check(match("*", "src/app/main.cpp"), "basename: bare star spans a whole name");

    // ---- an anchored pattern keeps the depth -----------------------------
    check(match("src/*.cpp", "src/main.cpp"), "anchored: one level");
    check(!match("src/*.cpp", "src/app/main.cpp"), "anchored: a star does not cross /");
    check(!match("src/*.cpp", "main.cpp"), "anchored: needs the directory");

    // ---- ** spans directories, including none ---------------------------
    check(match("**/*.cpp", "main.cpp"), "doublestar: zero directories");
    check(match("**/*.cpp", "a/b/main.cpp"), "doublestar: many directories");
    check(match("src/**/*.cpp", "src/main.cpp"), "doublestar: exactly the prefix");
    check(match("src/**/*.cpp", "src/a/b/main.cpp"), "doublestar: below the prefix");
    check(!match("src/**/*.cpp", "tests/main.cpp"), "doublestar: outside the prefix");

    // ---- ? and character classes -----------------------------------------
    check(match("file?.txt", "file1.txt"), "question: one character");
    check(!match("file?.txt", "file12.txt"), "question: not two");
    check(match("[abc].txt", "b.txt"), "class: a member");
    check(!match("[abc].txt", "d.txt"), "class: a non-member");
    check(match("[a-z0-9].txt", "7.txt"), "class: range");
    check(match("[!a-z].txt", "7.txt"), "class: negated");
    check(!match("[!a-z].txt", "q.txt"), "class: negated rejects a member");

    // ---- brace alternatives ---------------------------------------------
    check(match("*.{js,ts}", "a.js"), "braces: first alternative");
    check(match("*.{js,ts}", "a.ts"), "braces: second alternative");
    check(!match("*.{js,ts}", "a.rs"), "braces: no match");
    check(match("src/*.{cpp,h}", "src/x.h"), "braces: with a directory");
    check(match("{x}.txt", "{x}.txt"), "braces: a single item is literal");

    // ---- malformed patterns are rejected --------------------------------
    {
        nc::GlobPattern compiled;
        std::string error;
        check(!compiled.compile("[abc", error), "compile: unterminated class fails");
        check(!error.empty(), "compile: the failure carries a message");
        check(!compiled.compile("", error), "compile: an empty pattern fails");
        check(compiled.compile("*.cpp", error), "compile: a good pattern succeeds");
    }

    // ---- prefix and anchor hints ----------------------------------------
    {
        nc::GlobPattern compiled;
        std::string error;
        compiled.compile("src/app/**/*.cpp", error);
        check(compiled.prefix() == "src/app", "prefix: the literal leading segments");
        check(compiled.anchored(), "prefix: an anchored pattern reports it");
        compiled.compile("*.cpp", error);
        check(compiled.prefix().empty(), "prefix: a basename pattern has none");
        check(!compiled.anchored(), "prefix: a basename pattern is not anchored");
    }

    if (failures == 0) {
        std::printf("glob_test: all checks passed\n");
        return 0;
    }
    std::printf("glob_test: %d failure(s)\n", failures);
    return 1;
}
