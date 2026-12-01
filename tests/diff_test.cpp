// Line diff: alignment, counts and the coarse fallback.
#include <cstdio>
#include <string>

#include "diff.hpp"

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

}  // namespace

int main() {
    using nc::diffLines;
    using nc::splitLines;

    {
        const std::vector<std::string> lines = splitLines("a\nb\nc\n");
        check(lines.size() == 3, "a trailing newline does not add a blank line");
        check(lines[0] == "a" && lines[2] == "c", "lines have no terminator");
    }
    check(splitLines("").empty(), "an empty text has no lines");
    check(splitLines("x").size() == 1, "a final line without newline is kept");
    {
        const std::vector<std::string> crlf = splitLines("a\r\nb\r\n");
        check(crlf.size() == 2 && crlf[0] == "a" && crlf[1] == "b",
              "CRLF is stripped from both lines");
    }

    {
        const nc::DiffResult same = diffLines("a\nb\n", "a\nb\n");
        check(same.identical(), "identical texts are identical");
        check(same.rows.size() == 2, "identical texts keep both rows");
        check(same.rows[0].leftLine == 0 && same.rows[0].rightLine == 0,
              "identical rows carry both line numbers");
    }

    {
        // One changed line in the middle: the row pairs both sides.
        const nc::DiffResult diff = diffLines("a\nb\nc\n", "a\nB\nc\n");
        check(diff.added == 1 && diff.removed == 1, "a changed line counts 1/1");
        check(diff.rows.size() == 3, "a changed line keeps the row count");
        check(diff.rows[1].kind == nc::DiffRow::Kind::Changed, "the middle row is changed");
        check(diff.rows[1].text == "b" && diff.rows[1].rightText == "B",
              "a changed row carries both texts");
        check(diff.rows[2].kind == nc::DiffRow::Kind::Equal, "the tail is equal");
    }

    {
        // Pure addition.
        const nc::DiffResult diff = diffLines("a\nc\n", "a\nb\nc\n");
        check(diff.added == 1 && diff.removed == 0, "an insertion counts 1/0");
        bool sawAdded = false;
        for (const nc::DiffRow &row : diff.rows) {
            if (row.kind == nc::DiffRow::Kind::Added) {
                sawAdded = true;
                check(row.leftLine == -1 && row.rightLine == 1, "the added row has only a right line");
            }
        }
        check(sawAdded, "an insertion produces an Added row");
    }

    {
        // Pure deletion.
        const nc::DiffResult diff = diffLines("a\nb\nc\n", "a\nc\n");
        check(diff.removed == 1 && diff.added == 0, "a deletion counts 0/1");
        bool sawRemoved = false;
        for (const nc::DiffRow &row : diff.rows) {
            if (row.kind == nc::DiffRow::Kind::Removed) {
                sawRemoved = true;
                check(row.leftLine == 1 && row.rightLine == -1,
                      "the removed row has only a left line");
            }
        }
        check(sawRemoved, "a deletion produces a Removed row");
    }

    {
        // Empty against content: everything is an addition (a new file).
        const nc::DiffResult diff = diffLines("", "a\nb\n");
        check(diff.added == 2 && diff.removed == 0, "a new file is all additions");
    }
    {
        const nc::DiffResult diff = diffLines("a\nb\n", "");
        check(diff.removed == 2 && diff.added == 0, "a deleted file is all removals");
    }

    {
        // Two removals against three additions: rows pair where they can.
        const nc::DiffResult diff = diffLines("a\nx\ny\nz\n", "a\np\nq\nr\ns\nz\n");
        check(diff.removed == 2 && diff.added == 4, "runs of unequal length keep their counts");
        for (const nc::DiffRow &row : diff.rows) {
            check(!(row.kind == nc::DiffRow::Kind::Changed && (row.leftLine < 0 || row.rightLine < 0)),
                  "a Changed row always has both lines");
        }
    }

    {
        // The fallback path: a table larger than allowed reports approximate.
        const std::string big(4000, 'x');
        std::string left;
        std::string right;
        for (int i = 0; i < 4000; ++i) {
            left += "line-" + std::to_string(i) + "\n";
            right += "other-" + std::to_string(i) + "\n";
        }
        const nc::DiffResult diff = diffLines(left, right, 1000);
        check(diff.approximate, "a diff past the cell budget is marked approximate");
        check(diff.removed == 4000 && diff.added == 4000, "the fallback still counts every line");
        (void)big;
    }

    if (failures == 0) {
        std::printf("all diff tests passed\n");
        return 0;
    }
    std::printf("%d diff test(s) failed\n", failures);
    return 1;
}
