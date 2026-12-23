#include "lspmodel.hpp"
#include "fileencoding.hpp"
#include <algorithm>

namespace nc {
bool planModelChanges(std::string_view source, const std::vector<LspTextEdit> &edits,
                      std::vector<ModelChange> &descending) {
    descending.clear();
    if (edits.empty()) return true;
    if (!isValidUtf8(source.data(), source.size())) return false;
    std::vector<size_t> starts{0};
    for (size_t i = 0; i < source.size(); ++i) {
        if (source[i] == '\r' && i + 1 < source.size() && source[i + 1] == '\n') ++i;
        if (source[i] == '\r' || source[i] == '\n') starts.push_back(i + 1);
    }
    auto offset = [&](int line, int column, size_t &at) {
        if (line < 0 || static_cast<size_t>(line) >= starts.size() || column < 0) return false;
        at = starts[line];
        while (column > 0) {
            if (at == source.size() || source[at] == '\r' || source[at] == '\n') return false;
            const unsigned char c = source[at];
            at += c < 128 ? 1 : c < 224 ? 2 : c < 240 ? 3 : 4;
            column -= c >= 240 ? 2 : 1;
        }
        return column == 0;
    };
    std::vector<ModelChange> plan;
    for (const auto &e : edits) {
        size_t a, b;
        if (!offset(e.startLine, e.startChar, a) || !offset(e.endLine, e.endChar, b) || b < a ||
            !isValidUtf8(e.newText.data(), e.newText.size())) return false;
        plan.push_back({a, b, e.newText});
    }
    // Apply inserts at the same position in reverse server order so the final
    // document contains them in the order specified by the LSP TextEdit array.
    std::stable_sort(plan.begin(), plan.end(), [](const auto &a, const auto &b) {
        return a.start == b.start ? a.end < b.end : a.start < b.start;
    });
    for (size_t i = 1; i < plan.size(); ++i) if (plan[i].start < plan[i - 1].end) return false;
    std::reverse(plan.begin(), plan.end());
    descending = std::move(plan);
    return true;
}

std::vector<ModelFold> modelFolds(int lines, std::vector<LspFoldingRange> ranges) {
    if (lines <= 0 || ranges.empty()) return {};
    std::stable_sort(ranges.begin(), ranges.end(), [](const auto &a, const auto &b) {
        return a.startLine < b.startLine;
    });
    std::vector<ModelFold> result(lines);
    std::vector<int> ends;
    size_t next = 0;
    bool any = false;
    for (int line = 0; line < lines; ++line) {
        while (!ends.empty() && ends.back() < line) ends.pop_back();
        auto &fold = result[line];
        fold.depth = static_cast<int>(ends.size());
        while (next < ranges.size() && ranges[next].startLine <= line) {
            const auto &r = ranges[next++];
            if (fold.header || r.startLine != line || r.endLine <= line || r.endLine >= lines ||
                (!ends.empty() && r.endLine > ends.back())) continue;
            ends.push_back(r.endLine);
            any = fold.header = true;
        }
    }
    if (!any) return {};
    return result;
}
} // namespace nc
