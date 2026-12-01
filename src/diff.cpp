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

    if (n == 0 || m == 0 || n * m > maxCells) {
        if (n > 0 && m > 0) result.approximate = true;
        for (size_t i = 0; i < n; ++i) {
            ops.push_back({Op::Kind::Removed, static_cast<int>(prefix + i), -1});
        }
        for (size_t j = 0; j < m; ++j) {
            ops.push_back({Op::Kind::Added, -1, static_cast<int>(prefix + j)});
        }
    } else {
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
