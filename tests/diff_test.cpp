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
        check(diff.rows[1].leftSpans.size() == 1 && diff.rows[1].leftSpans[0].start == 0 &&
                  diff.rows[1].leftSpans[0].end == 1,
              "the changed row marks the left word span");
        check(diff.rows[1].rightSpans.size() == 1 && diff.rows[1].rightSpans[0].start == 0 &&
                  diff.rows[1].rightSpans[0].end == 1,
              "the changed row marks the right word span");
    }

    {
        // Word-level highlighting marks only the changed token, not the whole line.
        const nc::DiffResult diff = diffLines("foo bar\n", "foo baz\n");
        check(diff.rows.size() == 1 && diff.rows[0].kind == nc::DiffRow::Kind::Changed,
              "a word change is one Changed row");
        check(diff.rows[0].leftSpans.size() == 1 && diff.rows[0].leftSpans[0].start == 4 &&
                  diff.rows[0].leftSpans[0].end == 7,
              "the left span covers only the changed word");
        check(diff.rows[0].rightSpans.size() == 1 && diff.rows[0].rightSpans[0].start == 4 &&
                  diff.rows[0].rightSpans[0].end == 7,
              "the right span covers only the changed word");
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
        // A large middle with only a few edits: the LCS table would be too big
        // for the supplied budget, but the edit distance is tiny, so Myers must
        // still align the unchanged lines instead of reporting every line changed.
        std::string left;
        std::string right;
        for (int i = 0; i < 100; ++i) {
            const std::string line = "line-" + std::to_string(i) + "\n";
            left += line;
            right += (i == 10 || i == 90) ? "changed-" + std::to_string(i) + "\n" : line;
        }
        const nc::DiffResult diff = diffLines(left, right, 100);
        check(!diff.approximate, "a large middle with two edits uses Myers, not the fallback");
        check(diff.added == 2 && diff.removed == 2, "Myers reports just the two edited lines");
        check(diff.rows.size() == 100, "Myers rows keep the paired line count");
        check(diff.rows[10].kind == nc::DiffRow::Kind::Changed &&
                  diff.rows[90].kind == nc::DiffRow::Kind::Changed,
              "Myers marks the edited lines as changed");
        check(diff.rows[11].kind == nc::DiffRow::Kind::Equal,
              "Myers keeps unchanged lines equal");
    }

    {
        // The fallback path: even the edit distance budget is too small.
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
