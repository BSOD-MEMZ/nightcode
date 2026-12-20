// NightCode - AI edit review model (see editreview.hpp).
#include "editreview.hpp"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <utility>

#include "diff.hpp"

namespace nc {
namespace {

// Splits `text` into raw lines that keep their terminator. This is deliberately
// not nc::splitLines(): that one drops EOLs, and the review must put back
// exactly the bytes the proposal had. The line count matches splitLines() (a
// trailing newline adds no empty line), which lets DiffRow line indexes address
// this vector directly.
std::vector<std::string> splitRawLines(const std::string &text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t nl = text.find('\n', start);
        if (nl == std::string::npos) {
            lines.emplace_back(text, start, std::string::npos);
            break;
        }
        lines.emplace_back(text, start, nl - start + 1);
        start = nl + 1;
    }
    return lines;
}

void finishHunk(ReviewHunk &hunk, std::vector<ReviewHunk> &hunks) {
    hunk.oldCount = static_cast<int>(hunk.oldLines.size());
    hunk.newCount = static_cast<int>(hunk.newLines.size());
    hunks.push_back(std::move(hunk));
}

// Turns the diff rows into contiguous hunks of differing raw lines. Rows that
// diffLines() considers equal but whose raw lines differ (EOL change, final
// newline added/removed) are changes too: acceptedText() has to be able to
// apply or roll a proposal back byte for byte.
void buildHunks(const std::string &baseText, const std::string &proposedText,
                std::vector<ReviewHunk> &hunks) {
    hunks.clear();
    const std::vector<std::string> oldRaw = splitRawLines(baseText);
    const std::vector<std::string> newRaw = splitRawLines(proposedText);
    const DiffResult diff = diffLines(baseText, proposedText);

    int oldConsumed = 0;
    int newConsumed = 0;
    ReviewHunk active;
    bool inHunk = false;

    for (const DiffRow &row : diff.rows) {
        bool changed = row.kind != DiffRow::Kind::Equal;
        if (!changed && row.leftLine >= 0 && row.rightLine >= 0) {
            changed = oldRaw[static_cast<std::size_t>(row.leftLine)] !=
                      newRaw[static_cast<std::size_t>(row.rightLine)];
        }
        if (changed) {
            if (!inHunk) {
                active = ReviewHunk{};
                active.oldStart = oldConsumed;
                active.newStart = newConsumed;
                inHunk = true;
            }
            if (row.leftLine >= 0) {
                active.oldLines.push_back(oldRaw[static_cast<std::size_t>(row.leftLine)]);
            }
            if (row.rightLine >= 0) {
                active.newLines.push_back(newRaw[static_cast<std::size_t>(row.rightLine)]);
            }
        } else if (inHunk) {
            finishHunk(active, hunks);
            inHunk = false;
        }
        if (row.leftLine >= 0) ++oldConsumed;
        if (row.rightLine >= 0) ++newConsumed;
    }
    if (inHunk) finishHunk(active, hunks);
}

}  // namespace

bool buildEditReview(const std::vector<ReviewFile> &rawProposals, EditReview &out,
                     std::string *error) {
    // Validate the whole batch first so a bad later file cannot leave `out`
    // half-filled (and cannot leak a hunk from the earlier files).
    std::unordered_map<std::wstring, std::size_t> seenPaths;
    for (std::size_t i = 0; i < rawProposals.size(); ++i) {
        const ReviewFile &file = rawProposals[i];
        const std::string where = "edit review: file " + std::to_string(i);
        std::string message;
        if (file.path.empty()) {
            message = where + " has an empty path";
        } else if (file.isNew && file.isDelete) {
            message = where + " is marked both new and deleted";
        } else if (file.isNew && !file.baseText.empty()) {
            message = where + " is marked new but has base text";
        } else if (file.isDelete && !file.proposedText.empty()) {
            message = where + " is marked deleted but has proposed text";
        } else {
            const auto inserted = seenPaths.emplace(file.path, i);
            if (!inserted.second) {
                message = where + " duplicates the path of file " +
                          std::to_string(inserted.first->second);
            }
        }
        if (!message.empty()) {
            if (error) *error = message;
            return false;
        }
    }

    EditReview result;
    result.files.reserve(rawProposals.size());
    for (const ReviewFile &raw : rawProposals) {
        ReviewFile file;
        file.path = raw.path;
        file.baseText = raw.baseText;
        file.proposedText = raw.proposedText;
        file.isNew = raw.isNew;
        file.isDelete = raw.isDelete;
        file.binary = raw.binary;
        // raw.hunks is intentionally not copied: the input is a raw proposal,
        // and the review always rebuilds the hunks from the two texts.
        if (!file.binary && file.baseText != file.proposedText) {
            buildHunks(file.baseText, file.proposedText, file.hunks);
            for (const ReviewHunk &hunk : file.hunks) {
                result.added += hunk.newCount;
                result.removed += hunk.oldCount;
            }
        }
        result.files.push_back(std::move(file));
    }

    if (error) error->clear();
    out = std::move(result);
    return true;
}

std::string acceptedText(const ReviewFile &file) {
    if (file.binary || file.hunks.empty()) return file.baseText;

    const std::vector<std::string> base = splitRawLines(file.baseText);
    std::string result;
    std::string::size_type expected = file.baseText.size();
    for (const ReviewHunk &hunk : file.hunks) {
        if (!hunk.accepted) continue;
        for (const std::string &line : hunk.newLines) expected += line.size();
    }
    result.reserve(expected);

    const int baseCount = static_cast<int>(base.size());
    int cursor = 0;
    for (const ReviewHunk &hunk : file.hunks) {
        int start = hunk.oldStart < 0 ? 0 : hunk.oldStart;
        if (start < cursor) start = cursor;  // overlapping: never re-emit base lines
        if (start > baseCount) start = baseCount;
        while (cursor < start) {
            result += base[static_cast<std::size_t>(cursor)];
            ++cursor;
        }
        if (hunk.accepted) {
            for (const std::string &line : hunk.newLines) result += line;
        } else {
            for (const std::string &line : hunk.oldLines) result += line;
        }
        const int replaced = hunk.oldCount < 0 ? 0 : hunk.oldCount;
        cursor = start + replaced;
        if (cursor > baseCount) cursor = baseCount;
    }
    while (cursor < baseCount) {
        result += base[static_cast<std::size_t>(cursor)];
        ++cursor;
    }
    return result;
}

}  // namespace nc
