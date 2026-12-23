#include "mergeconflict.hpp"

#include <utility>

namespace nc {
namespace {

// mergeConflictParser.ts:10-13,44-79: tokens at column zero and an exact
// seven-equals separator. Headers without a label are valid too.
std::string label(std::string_view line) {
    return line.size() > 8 ? std::string(line.substr(8)) : std::string();
}

} // namespace

std::vector<MergeConflict> parseMergeConflicts(std::string_view text) {
    std::vector<MergeConflict> conflicts;
    if (text.find("<<<<<<<") == std::string_view::npos) return conflicts;
    MergeConflict block;
    bool inside = false;
    size_t next = 0;
    while (next < text.size()) {
        const size_t begin = next;
        const size_t eol = text.find_first_of("\r\n", begin);
        const auto line = text.substr(begin, eol - begin);
        next = eol == std::string_view::npos ? text.size() : eol + 1;
        if (next < text.size() && text[eol] == '\r' && text[next] == '\n') ++next;

        if (line.starts_with("<<<<<<<")) {
            // As in VS Code, retain prior complete matches, but do not guess
            // which side of a nested or truncated block the following lines belong to.
            if (inside) break;
            inside = true;
            block = {};
            block.start = begin;
            block.currentStart = next;
            block.currentName = label(line);
        } else if (inside && !block.incomingStart && line.starts_with("|||||||")) {
            if (block.ancestors.empty()) block.currentEnd = begin;
            else block.ancestors.back().end = begin;
            block.ancestors.push_back({begin, next, 0, label(line)});
        } else if (inside && !block.incomingStart && line == "=======") {
            if (block.ancestors.empty()) block.currentEnd = begin;
            else block.ancestors.back().end = begin;
            block.splitter = begin;
            block.incomingStart = next;
        } else if (inside && line.starts_with(">>>>>>>")) {
            if (block.incomingStart) {
                block.incomingEnd = begin;
                block.incomingName = label(line);
                block.end = next;
                conflicts.push_back(std::move(block));
            }
            inside = false;
        }
    }
    return conflicts;
}

std::string mergeReplacement(std::string_view text, const MergeConflict &block, MergeChoice choice) {
    const auto current = text.substr(block.currentStart, block.currentEnd - block.currentStart);
    const auto incoming = text.substr(block.incomingStart, block.incomingEnd - block.incomingStart);
    // documentMergeConflict.ts:71-102: Both concatenates the two exact ranges;
    // single-side acceptance treats a lone LF or CRLF as an empty change.
    if (choice == MergeChoice::Both) return std::string(current).append(incoming);
    const auto side = choice == MergeChoice::Current ? current : incoming;
    if (side == "\n" || side == "\r\n") return {};
    return std::string(side);
}

std::string resolveMergeConflicts(std::string_view text, MergeChoice choice) {
    std::string result;
    result.reserve(text.size());
    size_t from = 0;
    for (const auto &block : parseMergeConflicts(text)) {
        result.append(text.substr(from, block.start - from));
        result += mergeReplacement(text, block, choice);
        from = block.end;
    }
    result.append(text.substr(from));
    return result;
}

} // namespace nc
