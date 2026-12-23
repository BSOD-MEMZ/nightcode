// NightCode - line diff for the side-by-side diff editor.
//
// VS Code's diff editor shows two text models aligned row by row: an unchanged
// line pairs up, a removed line has an empty right side, an added line an empty
// left side. This module produces exactly that alignment from two byte strings.
//
// The algorithm is a plain longest-common-subsequence over line hashes after the
// common prefix and suffix are stripped. That is O(n*m) in the *differing* middle
// only, which is what keeps a 20 000-line file with a small edit cheap; a diff
// whose middle is too large for the table falls back to "everything removed, then
// everything added" rather than allocating gigabytes.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nc {

// A byte range inside one line that differs word-by-word. The diff viewer paints
// these with diffEditor.insertedTextBackground / removedTextBackground, like
// Monaco's character-level diff.
struct DiffSpan {
    int start = 0;
    int end = 0;
};

struct DiffRow {
    enum class Kind {
        Equal,    // same line on both sides
        Changed,  // both sides have a line (a paired removal + addition)
        Added,    // right side only
        Removed   // left side only
    };
    Kind kind = Kind::Equal;
    // 0-based line numbers in each side; -1 when the row has no line there.
    int leftLine = -1;
    int rightLine = -1;
    // The text of each side without its EOL (empty string for the missing side).
    std::string text;
    std::string rightText;
    // Byte ranges of the word-level differences within Changed rows.
    std::vector<DiffSpan> leftSpans;
    std::vector<DiffSpan> rightSpans;
};

struct DiffResult {
    std::vector<DiffRow> rows;
    int added = 0;
    int removed = 0;
    // True when the table was too large and the result is the coarse fallback.
    bool approximate = false;

    bool identical() const { return added == 0 && removed == 0; }
};

// Splits `text` into lines without their EOL. A trailing newline does not produce
// an extra empty line (the file "a\n" has one line, matching how editors count).
std::vector<std::string> splitLines(const std::string &text);

// Aligns the two texts. `maxCells` bounds the LCS table; a diff that would need
// more cells takes the coarse path.
DiffResult diffLines(const std::string &left, const std::string &right,
                     std::size_t maxCells = 4u * 1024u * 1024u);

}  // namespace nc
