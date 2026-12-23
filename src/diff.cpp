// NightCode - line diff (see diff.hpp).
#include "diff.hpp"

#include <algorithm>

namespace nc {
namespace {

std::uint64_t hashLine(const std::string &line) {
    // FNV-1a; only used to make the LCS inner loop cheap. A hash match is always
    // confirmed by comparing the bytes, so a collision can never hide a change.
    std::uint64_t hash = 1469598103934665603ull;
    for (char c : line) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 1099511628211ull;
    }
    return hash;
}

struct Op {
    enum class Kind { Equal, Removed, Added } kind;
    int left = -1;
    int right = -1;
};

// Myers' O((N+M)D) line diff for the differing middle of two files. Returns
// false when the edit distance exceeds `maxEdits`; the caller then keeps the
// coarse "everything replaced" fallback instead of allocating a huge trace.
bool myersMiddle(const std::vector<std::string> &a, const std::vector<std::string> &b,
                 size_t prefix, size_t n, size_t m, size_t maxEdits, std::vector<Op> *out) {
    const int N = static_cast<int>(n);
    const int M = static_cast<int>(m);
    const int limit = static_cast<int>(std::min<size_t>(maxEdits, n + m));
    if (limit < 0) return false;
    const int width = 2 * limit + 3;
    const int offset = limit + 1;
    std::vector<int> v(static_cast<size_t>(width), 0);
    std::vector<std::vector<int>> trace;
    trace.reserve(static_cast<size_t>(limit) + 1);
    int done = -1;
    for (int d = 0; d <= limit; ++d) {
        trace.push_back(v);
        for (int k = -d; k <= d; k += 2) {
            int x = 0;
            if (k == -d || (k != d && v[static_cast<size_t>(offset + k - 1)] <
                                         v[static_cast<size_t>(offset + k + 1)])) {
                x = v[static_cast<size_t>(offset + k + 1)];
            } else {
                x = v[static_cast<size_t>(offset + k - 1)] + 1;
            }
            int y = x - k;
            while (x < N && y >= 0 && y < M && a[prefix + static_cast<size_t>(x)] ==
                                                 b[prefix + static_cast<size_t>(y)]) {
                ++x;
                ++y;
            }
            v[static_cast<size_t>(offset + k)] = x;
            if (x >= N && y >= M) {
                done = d;
                break;
            }
        }
        if (done >= 0) break;
    }
    if (done < 0) return false;

    std::vector<Op> reversed;
    int x = N;
    int y = M;
    for (int d = done; d >= 0; --d) {
        const std::vector<int> &pv = trace[static_cast<size_t>(d)];
        const int k = x - y;
        int prevK = 0;
        if (k == -d || (k != d && pv[static_cast<size_t>(offset + k - 1)] <
                                      pv[static_cast<size_t>(offset + k + 1)])) {
            prevK = k + 1;
        } else {
            prevK = k - 1;
        }
        const int prevX = pv[static_cast<size_t>(offset + prevK)];
        const int prevY = prevX - prevK;
        while (x > prevX && y > prevY) {
            --x;
            --y;
            reversed.push_back(
                {Op::Kind::Equal, static_cast<int>(prefix) + x, static_cast<int>(prefix) + y});
        }
        if (d > 0) {
            if (x == prevX) {
                reversed.push_back(
                    {Op::Kind::Added, -1, static_cast<int>(prefix) + prevY});
            } else {
                reversed.push_back(
                    {Op::Kind::Removed, static_cast<int>(prefix) + prevX, -1});
            }
        }
        x = prevX;
        y = prevY;
    }
    out->assign(reversed.rbegin(), reversed.rend());
    return true;
}

struct InlineToken {
    std::string text;
    int start = 0;
    int end = 0;
};

bool isAsciiWordByte(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_';
}

std::vector<InlineToken> tokenizeInline(const std::string &line) {
    std::vector<InlineToken> tokens;
    size_t i = 0;
    while (i < line.size()) {
        const size_t start = i;
        const unsigned char c = static_cast<unsigned char>(line[i]);
        if (isAsciiWordByte(c)) {
            while (i < line.size() && isAsciiWordByte(static_cast<unsigned char>(line[i]))) ++i;
        } else if (c == ' ' || c == '\t') {
            while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        } else if (c >= 0x80) {
            // One UTF-8 code point. Non-ASCII text is common in this codebase;
            // treating each code point as a token avoids splitting a byte
            // sequence into invalid UTF-8 for the indicator range.
            ++i;
            while (i < line.size() &&
                   (static_cast<unsigned char>(line[i]) & 0xC0) == 0x80) {
                ++i;
            }
        } else {
            ++i;
        }
        tokens.push_back(InlineToken{line.substr(start, i - start), static_cast<int>(start),
                                     static_cast<int>(i)});
    }
    return tokens;
}

void mergeSpans(std::vector<DiffSpan> *spans) {
    if (!spans || spans->empty()) return;
    std::sort(spans->begin(), spans->end(),
              [](const DiffSpan &a, const DiffSpan &b) { return a.start < b.start; });
    std::vector<DiffSpan> merged;
    for (const DiffSpan &span : *spans) {
        if (span.end <= span.start) continue;
        if (!merged.empty() && span.start <= merged.back().end) {
            merged.back().end = std::max(merged.back().end, span.end);
        } else {
            merged.push_back(span);
        }
    }
    *spans = std::move(merged);
}

// Character-level (token-level, matching Monaco's word diff closely enough for
// code) spans for a Changed row. Falls back to the changed byte middle when the
// token diff itself would be too large.
void computeInlineSpans(const std::string &left, const std::string &right,
                        std::vector<DiffSpan> *leftSpans, std::vector<DiffSpan> *rightSpans) {
    const std::vector<InlineToken> a = tokenizeInline(left);
    const std::vector<InlineToken> b = tokenizeInline(right);
    std::vector<std::string> aText;
    std::vector<std::string> bText;
    aText.reserve(a.size());
    bText.reserve(b.size());
    for (const InlineToken &token : a) aText.push_back(token.text);
    for (const InlineToken &token : b) bText.push_back(token.text);

    size_t prefix = 0;
    while (prefix < a.size() && prefix < b.size() && aText[prefix] == bText[prefix]) ++prefix;
    size_t suffix = 0;
    while (suffix < a.size() - prefix && suffix < b.size() - prefix &&
           aText[a.size() - 1 - suffix] == bText[b.size() - 1 - suffix]) {
        ++suffix;
    }
    const size_t n = a.size() - prefix - suffix;
    const size_t m = b.size() - prefix - suffix;
    std::vector<Op> ops;
    if (n == 0 || m == 0) {
        // Pure token insertion/deletion within the line.
        auto mark = [](const std::vector<InlineToken> &tokens, size_t start, size_t count,
                       std::vector<DiffSpan> *spans) {
            for (size_t i = start; i < start + count && i < tokens.size(); ++i) {
                spans->push_back(DiffSpan{tokens[i].start, tokens[i].end});
            }
        };
        mark(a, prefix, n, leftSpans);
        mark(b, prefix, m, rightSpans);
        mergeSpans(leftSpans);
        mergeSpans(rightSpans);
        return;
    }
    if (!myersMiddle(aText, bText, prefix, n, m, 1024, &ops)) {
        // Whole changed middle (after the common byte prefix/suffix).
        size_t bytePrefix = 0;
        while (bytePrefix < left.size() && bytePrefix < right.size() &&
               left[bytePrefix] == right[bytePrefix]) {
            ++bytePrefix;
        }
        size_t byteSuffix = 0;
        while (byteSuffix < left.size() - bytePrefix &&
               byteSuffix < right.size() - bytePrefix &&
               left[left.size() - 1 - byteSuffix] == right[right.size() - 1 - byteSuffix]) {
            ++byteSuffix;
        }
        if (left.size() > bytePrefix + byteSuffix) {
            leftSpans->push_back(DiffSpan{static_cast<int>(bytePrefix),
                                          static_cast<int>(left.size() - byteSuffix)});
        }
        if (right.size() > bytePrefix + byteSuffix) {
            rightSpans->push_back(DiffSpan{static_cast<int>(bytePrefix),
                                           static_cast<int>(right.size() - byteSuffix)});
        }
        return;
    }
    for (const Op &op : ops) {
        if (op.kind == Op::Kind::Removed && op.left >= 0 &&
            op.left < static_cast<int>(a.size())) {
            leftSpans->push_back(DiffSpan{a[static_cast<size_t>(op.left)].start,
                                          a[static_cast<size_t>(op.left)].end});
        } else if (op.kind == Op::Kind::Added && op.right >= 0 &&
                   op.right < static_cast<int>(b.size())) {
            rightSpans->push_back(DiffSpan{b[static_cast<size_t>(op.right)].start,
                                           b[static_cast<size_t>(op.right)].end});
        }
    }
    mergeSpans(leftSpans);
    mergeSpans(rightSpans);
}

}  // namespace

std::vector<std::string> splitLines(const std::string &text) {
    std::vector<std::string> lines;
    if (text.empty()) return lines;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            lines.emplace_back(text, start, text.size() - start);
            break;
        }
        size_t length = end - start;
        if (length > 0 && text[start + length - 1] == '\r') --length;
        lines.emplace_back(text, start, length);
        start = end + 1;
    }
    return lines;
}

DiffResult diffLines(const std::string &left, const std::string &right, std::size_t maxCells) {
    DiffResult result;
    const std::vector<std::string> a = splitLines(left);
    const std::vector<std::string> b = splitLines(right);

    size_t prefix = 0;
    while (prefix < a.size() && prefix < b.size() && a[prefix] == b[prefix]) ++prefix;
    size_t suffix = 0;
    while (suffix < a.size() - prefix && suffix < b.size() - prefix &&
           a[a.size() - 1 - suffix] == b[b.size() - 1 - suffix]) {
        ++suffix;
    }

    const size_t aEnd = a.size() - suffix;
    const size_t bEnd = b.size() - suffix;
    const size_t n = aEnd - prefix;
    const size_t m = bEnd - prefix;

    std::vector<Op> ops;
    ops.reserve(a.size() + b.size());
    for (size_t i = 0; i < prefix; ++i) {
        ops.push_back({Op::Kind::Equal, static_cast<int>(i), static_cast<int>(i)});
    }

    if (n == 0 || m == 0) {
        for (size_t i = 0; i < n; ++i) {
            ops.push_back({Op::Kind::Removed, static_cast<int>(prefix + i), -1});
        }
        for (size_t j = 0; j < m; ++j) {
            ops.push_back({Op::Kind::Added, -1, static_cast<int>(prefix + j)});
        }
    } else if (n * m <= maxCells) {
        // LCS lengths for the differing middle, filled bottom-up so the walk can
        // run forward and emit the ops in document order.
        std::vector<int> table((n + 1) * (m + 1), 0);
        auto at = [&table, m](size_t i, size_t j) -> int & { return table[i * (m + 1) + j]; };
        std::vector<std::uint64_t> hashA(n), hashB(m);
        for (size_t i = 0; i < n; ++i) hashA[i] = hashLine(a[prefix + i]);
        for (size_t j = 0; j < m; ++j) hashB[j] = hashLine(b[prefix + j]);
        auto same = [&](size_t i, size_t j) {
            return hashA[i] == hashB[j] && a[prefix + i] == b[prefix + j];
        };
        for (size_t i = n; i-- > 0;) {
            for (size_t j = m; j-- > 0;) {
                at(i, j) = same(i, j) ? at(i + 1, j + 1) + 1
                                      : std::max(at(i + 1, j), at(i, j + 1));
            }
        }
        size_t i = 0;
        size_t j = 0;
        while (i < n && j < m) {
            if (same(i, j)) {
                ops.push_back({Op::Kind::Equal, static_cast<int>(prefix + i),
                               static_cast<int>(prefix + j)});
                ++i;
                ++j;
            } else if (at(i + 1, j) >= at(i, j + 1)) {
                ops.push_back({Op::Kind::Removed, static_cast<int>(prefix + i), -1});
                ++i;
            } else {
                ops.push_back({Op::Kind::Added, -1, static_cast<int>(prefix + j)});
                ++j;
            }
        }
        for (; i < n; ++i) {
            ops.push_back({Op::Kind::Removed, static_cast<int>(prefix + i), -1});
        }
        for (; j < m; ++j) {
            ops.push_back({Op::Kind::Added, -1, static_cast<int>(prefix + j)});
        }
    } else {
        // The LCS table would be too large, but the edit distance can still be
        // small: a large file with a few dozen scattered hunks has a huge middle
        // and only O(changes) edits. Myers' O((N+M)D) algorithm handles exactly
        // that; the old coarse fallback turned every such file into "all removed,
        // all added" (a 24k-line file with ten hunks reported 20k changed lines).
        const size_t maxEdits = std::min<size_t>(maxCells, 2048);
        std::vector<Op> middle;
        if (!myersMiddle(a, b, prefix, n, m, maxEdits, &middle)) {
            result.approximate = true;
            for (size_t i = 0; i < n; ++i) {
                ops.push_back({Op::Kind::Removed, static_cast<int>(prefix + i), -1});
            }
            for (size_t j = 0; j < m; ++j) {
                ops.push_back({Op::Kind::Added, -1, static_cast<int>(prefix + j)});
            }
        } else {
            ops.insert(ops.end(), middle.begin(), middle.end());
        }
    }
    for (size_t k = 0; k < suffix; ++k) {
        ops.push_back({Op::Kind::Equal, static_cast<int>(aEnd + k), static_cast<int>(bEnd + k)});
    }

    // Turn the op stream into display rows. A run of removals followed by a run of
    // additions is paired one-to-one (a "changed" row shows both sides, like VS
    // Code's side-by-side view); whatever is left over keeps a single side.
    auto lineText = [&a](int line) { return line >= 0 && line < static_cast<int>(a.size())
                                                 ? a[static_cast<size_t>(line)]
                                                 : std::string(); };
    auto lineTextB = [&b](int line) { return line >= 0 && line < static_cast<int>(b.size())
                                                  ? b[static_cast<size_t>(line)]
                                                  : std::string(); };

    for (size_t index = 0; index < ops.size();) {
        const Op &op = ops[index];
        if (op.kind == Op::Kind::Equal) {
            DiffRow row;
            row.kind = DiffRow::Kind::Equal;
            row.leftLine = op.left;
            row.rightLine = op.right;
            row.text = lineText(op.left);
            row.rightText = row.text;
            result.rows.push_back(std::move(row));
            ++index;
            continue;
        }
        // Collect the removal run and the addition run that follows it.
        size_t removedEnd = index;
        while (removedEnd < ops.size() && ops[removedEnd].kind == Op::Kind::Removed) ++removedEnd;
        size_t addedEnd = removedEnd;
        while (addedEnd < ops.size() && ops[addedEnd].kind == Op::Kind::Added) ++addedEnd;
        const size_t removedCount = removedEnd - index;
        const size_t addedCount = addedEnd - removedEnd;
        if (removedCount == 0 && addedCount == 0) {
            // Only an addition run here (no preceding removals).
            ++index;
            continue;
        }
        for (size_t k = 0; k < removedCount || k < addedCount; ++k) {
            DiffRow row;
            if (k < removedCount) row.leftLine = ops[index + k].left;
            if (k < addedCount) row.rightLine = ops[removedEnd + k].right;
            row.text = lineText(row.leftLine);
            row.rightText = lineTextB(row.rightLine);
            if (row.leftLine >= 0 && row.rightLine >= 0) {
                row.kind = DiffRow::Kind::Changed;
                computeInlineSpans(row.text, row.rightText, &row.leftSpans, &row.rightSpans);
            } else if (row.leftLine >= 0) {
                row.kind = DiffRow::Kind::Removed;
            } else {
                row.kind = DiffRow::Kind::Added;
            }
            result.rows.push_back(std::move(row));
        }
        result.removed += static_cast<int>(removedCount);
        result.added += static_cast<int>(addedCount);
        index = addedEnd;
    }
    return result;
}

}  // namespace nc
