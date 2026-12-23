#pragma once
#include "lsp.hpp"
#include <string_view>

namespace nc {
struct ModelChange {
    size_t start, end;
    std::string text;
};

// Resolve all UTF-16 coordinates on the same snapshot. Reject overlapping edits
// and half-surrogates instead of clamping them to unrelated source text.
bool planModelChanges(std::string_view source, const std::vector<LspTextEdit> &edits,
                      std::vector<ModelChange> &descending);

struct ModelFold { int depth = 0; bool header = false; };
// syntaxRangeProvider.ts: order by start line and ignore crossing ranges. The
// first line of each fold belongs to its parent, the last line to its body.
std::vector<ModelFold> modelFolds(int lines, std::vector<LspFoldingRange> ranges);
} // namespace nc
