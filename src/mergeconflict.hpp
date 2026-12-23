// Native model of VS Code's extensions/merge-conflict. Offsets are half-open
// UTF-8 byte ranges for Scintilla; no implicit conversion of line endings.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace nc {

enum class MergeChoice { Current, Incoming, Both };

struct MergeAncestor {
    size_t headerStart = 0, start = 0, end = 0;
    std::string name;
};

struct MergeConflict {
    size_t start = 0, end = 0; // includes the footer's line terminator if present
    size_t currentStart = 0, currentEnd = 0;
    size_t splitter = 0, incomingStart = 0, incomingEnd = 0;
    std::string currentName, incomingName;
    std::vector<MergeAncestor> ancestors;
};

std::vector<MergeConflict> parseMergeConflicts(std::string_view text);
// Pass a descriptor from the same immutable snapshot. An empty replacement is
// valid: accepting an empty side removes the entire conflict.
std::string mergeReplacement(std::string_view text, const MergeConflict &conflict, MergeChoice choice);
std::string resolveMergeConflicts(std::string_view text, MergeChoice choice);

} // namespace nc
