#include "applypatch.hpp"

#include <algorithm>
#include <cstring>
#include <map>

namespace nc {
namespace {

constexpr const char *kBeginPatch = "*** Begin Patch";
constexpr const char *kEndPatch = "*** End Patch";
constexpr const char *kAddFile = "*** Add File: ";
constexpr const char *kUpdateFile = "*** Update File: ";
constexpr const char *kDeleteFile = "*** Delete File: ";
constexpr const char *kMoveTo = "*** Move to: ";
constexpr const char *kEndOfFile = "*** End of File";

bool startsWith(const std::string &text, const char *prefix) {
    const size_t length = std::char_traits<char>::length(prefix);
    return text.size() >= length && text.compare(0, length, prefix) == 0;
}

std::string trimTrailingSpace(const std::string &text) {
    size_t end = text.size();
    while (end > 0 && (text[end - 1] == ' ' || text[end - 1] == '\t')) --end;
    return text.substr(0, end);
}

// One hunk inside an Update section. `oldLines` is context plus removals,
// `newLines` is context plus additions, both in file order.
struct Hunk {
    std::string anchor;  // text after "@@"; empty when the hunk is unanchored
    std::vector<std::string> oldLines;
    std::vector<std::string> newLines;
    bool endOfFile = false;
    int patchLine = 0;  // 1-based line in the patch text, for error messages
};

struct Operation {
    PatchOp kind = PatchOp::Update;
    std::string path;
    std::string moveTo;
    std::vector<std::string> added;  // Add File body, already de-prefixed
    std::vector<Hunk> hunks;
    int patchLine = 0;
};

// Computes the line ending a file uses so an update keeps it. The first line
// break decides: a file with no LF at all, or whose first LF is not preceded by
// CR, is treated as LF. Mixed files keep the ending they start with.
std::string lineEndingOf(const std::string &text) {
    const size_t lf = text.find('\n');
    if (lf == std::string::npos) return "\n";
    return lf > 0 && text[lf - 1] == '\r' ? "\r\n" : "\n";
}

bool endsWithNewline(const std::string &text) {
    return !text.empty() && text.back() == '\n';
}

std::string renderLines(const std::vector<std::string> &lines, const std::string &ending,
                        bool trailingNewline) {
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) out += ending;
        out += lines[i];
    }
    if (trailingNewline && !lines.empty()) out += ending;
    return out;
}

// Finds every position of `needle` (as a line sequence) inside `lines`.
std::vector<size_t> findOccurrences(const std::vector<std::string> &lines,
                                    const std::vector<std::string> &needle, size_t from) {
    std::vector<size_t> hits;
    if (needle.empty() || needle.size() > lines.size()) return hits;
    const size_t last = lines.size() - needle.size();
    for (size_t start = from; start <= last; ++start) {
        bool matched = true;
        for (size_t i = 0; i < needle.size(); ++i) {
            if (lines[start + i] != needle[i]) {
                matched = false;
                break;
            }
        }
        if (matched) hits.push_back(start);
    }
    return hits;
}

}  // namespace

std::vector<std::string> patchSplitLines(const std::string &text) {
    std::vector<std::string> lines;
    size_t begin = 0;
    while (begin < text.size()) {
        size_t end = text.find('\n', begin);
        if (end == std::string::npos) {
            lines.push_back(text.substr(begin));
            begin = text.size();
            break;
        }
        std::string line = text.substr(begin, end - begin);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
        begin = end + 1;
    }
    return lines;
}

std::string patchJoinLines(const std::vector<std::string> &lines, bool trailingNewline) {
    return renderLines(lines, "\n", trailingNewline);
}

std::string PatchOutcome::summary() const {
    if (!ok) return "Error: " + error;
    if (changes.empty()) return "No files changed.";
    std::string out;
    for (const std::string &change : changes) {
        if (!out.empty()) out += '\n';
        out += change;
    }
    return out;
}

PatchOutcome applyPatchText(const std::string &patch, const PatchFileSystem &fs, bool dryRun) {
    PatchOutcome outcome;

    // ---------------------------------------------------------------- parse
    std::vector<std::string> lines = patchSplitLines(patch);
    size_t cursor = 0;
    while (cursor < lines.size() && trimTrailingSpace(lines[cursor]).empty()) ++cursor;
    if (cursor >= lines.size() || trimTrailingSpace(lines[cursor]) != kBeginPatch) {
        outcome.error = "the patch must start with " + std::string(kBeginPatch);
        return outcome;
    }
    ++cursor;

    // True when the patch ended with "*** End Patch".
    bool sawEnd = false;
    std::vector<Operation> operations;
    Operation *current = nullptr;

    auto closeSection = [&]() { current = nullptr; };

    while (cursor < lines.size()) {
        const std::string raw = lines[cursor];
        const std::string line = trimTrailingSpace(raw);
        const int patchLine = static_cast<int>(cursor) + 1;

        if (line == kEndPatch) {
            sawEnd = true;
            ++cursor;
            break;
        }
        if (line.empty()) {
            // A blank line between sections is tolerated; inside a hunk an empty
            // line is a context line with no content, which arrives as " ".
            ++cursor;
            continue;
        }

        if (startsWith(line, kAddFile) || startsWith(line, kUpdateFile) ||
            startsWith(line, kDeleteFile)) {
            Operation operation;
            operation.patchLine = patchLine;
            if (startsWith(line, kAddFile)) {
                operation.kind = PatchOp::Add;
                operation.path = line.substr(std::char_traits<char>::length(kAddFile));
            } else if (startsWith(line, kUpdateFile)) {
                operation.kind = PatchOp::Update;
                operation.path = line.substr(std::char_traits<char>::length(kUpdateFile));
            } else {
                operation.kind = PatchOp::Delete;
                operation.path = line.substr(std::char_traits<char>::length(kDeleteFile));
            }
            if (operation.path.empty()) {
                outcome.error = "patch line " + std::to_string(patchLine) +
                                ": the section header has no path";
                return outcome;
            }
            operations.push_back(std::move(operation));
            current = &operations.back();
            ++cursor;
            continue;
        }

        if (!current) {
            outcome.error = "patch line " + std::to_string(patchLine) +
                            ": expected a \"*** Add File:\", \"*** Update File:\" or "
                            "\"*** Delete File:\" header";
            return outcome;
        }

        if (startsWith(line, kMoveTo)) {
            if (current->kind != PatchOp::Update) {
                outcome.error = "patch line " + std::to_string(patchLine) +
                                ": \"*** Move to:\" is only valid inside an update";
                return outcome;
            }
            if (!current->hunks.empty()) {
                outcome.error = "patch line " + std::to_string(patchLine) +
                                ": \"*** Move to:\" must come before the hunks";
                return outcome;
            }
            current->moveTo = line.substr(std::char_traits<char>::length(kMoveTo));
            if (current->moveTo.empty()) {
                outcome.error = "patch line " + std::to_string(patchLine) +
                                ": \"*** Move to:\" has no path";
                return outcome;
            }
            ++cursor;
            continue;
        }

        if (startsWith(line, "@@")) {
            if (current->kind != PatchOp::Update) {
                outcome.error = "patch line " + std::to_string(patchLine) +
                                ": hunks are only valid inside an update";
                return outcome;
            }
            std::string anchor = line.substr(2);
            // "@@ context" and "@@ -1,4 +1,5 @@" both occur; only the first is an
            // anchor this format uses, and a numeric range is ignored.
            anchor = trimTrailingSpace(anchor);
            while (!anchor.empty() && anchor.front() == ' ') anchor.erase(0, 1);
            if (!anchor.empty() && anchor.front() == '-') anchor.clear();
            // A "@@" that arrives before any body line refines the hunk it opens;
            // one after a body line starts the next hunk (Codex uses a bare "@@"
            // as a section separator).
            if (!current->hunks.empty() && current->hunks.back().oldLines.empty() &&
                current->hunks.back().newLines.empty()) {
                current->hunks.back().anchor = anchor;
            } else {
                Hunk hunk;
                hunk.patchLine = patchLine;
                hunk.anchor = anchor;
                current->hunks.push_back(std::move(hunk));
            }
            ++cursor;
            continue;
        }

        if (line == kEndOfFile) {
            if (current->kind != PatchOp::Update || current->hunks.empty()) {
                outcome.error = "patch line " + std::to_string(patchLine) +
                                ": \"*** End of File\" must close a hunk";
                return outcome;
            }
            current->hunks.back().endOfFile = true;
            ++cursor;
            continue;
        }

        const char prefix = raw.empty() ? ' ' : raw.front();
        if (prefix != ' ' && prefix != '+' && prefix != '-') {
            outcome.error = std::string("patch line ") + std::to_string(patchLine) +
                            ": every body line must start with ' ', '+' or '-', got \"" +
                            raw.substr(0, 20) + "\"";
            return outcome;
        }
        const std::string body = raw.substr(raw.empty() ? 0 : 1);

        if (current->kind == PatchOp::Add) {
            if (prefix != '+') {
                outcome.error = "patch line " + std::to_string(patchLine) +
                                ": an added file only takes '+' lines";
                return outcome;
            }
            current->added.push_back(body);
            ++cursor;
            continue;
        }
        if (current->kind == PatchOp::Delete) {
            outcome.error = "patch line " + std::to_string(patchLine) +
                            ": a deleted file takes no body lines";
            return outcome;
        }
        // An update body line may open the implicit hunk that follows the
        // "*** Update File:" header directly (Codex allows the "@@" to be
        // omitted); an explicit "@@" fills the same slot.
        if (current->hunks.empty()) {
            Hunk hunk;
            hunk.patchLine = patchLine;
            current->hunks.push_back(std::move(hunk));
        }
        Hunk &hunk = current->hunks.back();
        if (prefix == ' ' || prefix == '-') hunk.oldLines.push_back(body);
        if (prefix == ' ' || prefix == '+') hunk.newLines.push_back(body);
        ++cursor;
    }

    if (!sawEnd) {
        outcome.error = "the patch must end with " + std::string(kEndPatch);
        return outcome;
    }
    if (operations.empty()) {
        outcome.error = "the patch contains no file sections";
        return outcome;
    }

    // ---------------------------------------------------------- validation
    //
    // Every operation is resolved against a simulation that includes the writes
    // of earlier operations, so "add a file, then update it" is legal while a
    // patch that references a file it never adds fails here, before any write.
    std::map<std::string, std::string> simulated;  // path -> content
    std::map<std::string, bool> deleted;
    std::vector<std::string> pendingWrites;
    std::vector<std::pair<std::string, std::string>> orderedWrites;  // path, content
    std::vector<std::string> orderedDeletes;

    auto readFile = [&](const std::string &path, std::string &text) {
        if (deleted[path]) return false;
        const auto pending = simulated.find(path);
        if (pending != simulated.end()) {
            text = pending->second;
            return true;
        }
        return fs.read && fs.read(path, text);
    };

    for (const Operation &operation : operations) {
        const std::string where = "patch line " + std::to_string(operation.patchLine);

        if (operation.kind == PatchOp::Add) {
            std::string existing;
            if (readFile(operation.path, existing)) {
                outcome.error = where + ": cannot add \"" + operation.path +
                                "\" because it already exists";
                return outcome;
            }
            const std::string text = renderLines(operation.added, "\n", true);
            simulated[operation.path] = text;
            deleted[operation.path] = false;
            orderedWrites.emplace_back(operation.path, text);
            outcome.changes.push_back("add " + operation.path);
            continue;
        }

        std::string text;
        if (!readFile(operation.path, text)) {
            outcome.error = where + ": file not found: " + operation.path;
            return outcome;
        }

        if (operation.kind == PatchOp::Delete) {
            simulated.erase(operation.path);
            deleted[operation.path] = true;
            orderedDeletes.push_back(operation.path);
            outcome.changes.push_back("delete " + operation.path);
            continue;
        }

        const std::string ending = lineEndingOf(text);
        const bool trailing = endsWithNewline(text);
        std::vector<std::string> content = patchSplitLines(text);

        for (const Hunk &hunk : operation.hunks) {
            if (hunk.oldLines.empty() && hunk.newLines.empty()) {
                outcome.error = where + ": an empty hunk changes nothing";
                return outcome;
            }
            size_t searchFrom = 0;
            if (!hunk.anchor.empty()) {
                const std::vector<std::string> anchorLines = patchSplitLines(hunk.anchor);
                const std::vector<size_t> anchors =
                    findOccurrences(content, anchorLines, 0);
                if (anchors.empty()) {
                    outcome.error = where + ": the \"@@ " + hunk.anchor +
                                    "\" anchor does not appear in " + operation.path;
                    return outcome;
                }
                if (anchors.size() > 1) {
                    outcome.error = where + ": the \"@@ " + hunk.anchor +
                                    "\" anchor is ambiguous in " + operation.path + " (" +
                                    std::to_string(anchors.size()) +
                                    " places); add more surrounding context";
                    return outcome;
                }
                searchFrom = anchors.front();
            }

            std::vector<size_t> hits;
            if (hunk.oldLines.empty()) {
                // A pure insertion with no context: only valid anchored to the end.
                if (hunk.endOfFile) hits.push_back(content.size());
            } else {
                hits = findOccurrences(content, hunk.oldLines, searchFrom);
            }
            if (hits.empty()) {
                outcome.error = where + ": the hunk does not match " + operation.path +
                                " — re-read the file and rebuild the patch from its"
                                " current content";
                return outcome;
            }
            if (hits.size() > 1) {
                outcome.error = where + ": the hunk matches " + std::to_string(hits.size()) +
                                " places in " + operation.path +
                                "; add more surrounding context lines or an \"@@\" anchor";
                return outcome;
            }
            const size_t at = hits.front();
            if (hunk.endOfFile &&
                at + hunk.oldLines.size() != content.size()) {
                outcome.error = where + ": \"*** End of File\" is set but the hunk does"
                                " not end at the end of " + operation.path;
                return outcome;
            }
            content.erase(content.begin() + static_cast<std::ptrdiff_t>(at),
                          content.begin() +
                              static_cast<std::ptrdiff_t>(at + hunk.oldLines.size()));
            content.insert(content.begin() + static_cast<std::ptrdiff_t>(at),
                           hunk.newLines.begin(), hunk.newLines.end());
        }

        const std::string updated = renderLines(content, ending, trailing || content.empty());
        if (!operation.moveTo.empty()) {
            if (!content.empty() || !updated.empty()) {
                simulated.erase(operation.path);
                deleted[operation.path] = true;
                orderedDeletes.push_back(operation.path);
            }
            simulated[operation.moveTo] = updated;
            deleted[operation.moveTo] = false;
            orderedWrites.emplace_back(operation.moveTo, updated);
            outcome.changes.push_back("move " + operation.path + " -> " + operation.moveTo);
        } else {
            simulated[operation.path] = updated;
            orderedWrites.emplace_back(operation.path, updated);
            outcome.changes.push_back("update " + operation.path);
        }
    }

    outcome.ok = true;
    if (dryRun) return outcome;

    // ------------------------------------------------------------- apply
    //
    // No rollback: the promise is "stop at the first failure", not "atomic".
    // A delete that a later move replaced is already gone from the list.
    for (const auto &write : orderedWrites) {
        if (!fs.write || !fs.write(write.first, write.second)) {
            outcome.ok = false;
            outcome.error = "cannot write " + write.first;
            return outcome;
        }
    }    for (const std::string &path : orderedDeletes) {
        // The move destination is written before its source is removed, so a
        // failed write leaves the original in place.
        bool written = false;
        for (const auto &write : orderedWrites) {
            if (write.first == path) written = true;
        }
        if (written) continue;
        if (fs.remove && !fs.remove(path)) {
            outcome.ok = false;
            outcome.error = "cannot delete " + path;
            return outcome;
        }
    }
    return outcome;
}

}  // namespace nc
