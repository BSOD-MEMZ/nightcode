#include "palette.hpp"

#include <algorithm>
#include <cwctype>

namespace nc {
namespace {

bool isBoundary(const std::wstring &text, size_t index) {
    if (index == 0) return true;
    const wchar_t previous = text[index - 1];
    if (previous == L' ' || previous == L'_' || previous == L'-' || previous == L'.' ||
        previous == L':' || previous == L'/') {
        return true;
    }
    // camelCase hump: "SaveAs" matches "sa"
    return std::iswlower(previous) && std::iswupper(text[index]);
}

}  // namespace

int fuzzyScore(const std::wstring &query, const std::wstring &text) {
    if (query.empty()) return 0;
    if (text.empty()) return -1;

    int score = 0;
    size_t textIndex = 0;
    size_t previousMatch = std::wstring::npos;

    for (size_t q = 0; q < query.size(); ++q) {
        const wchar_t wanted = static_cast<wchar_t>(std::towlower(query[q]));
        if (wanted == L' ') continue;

        bool matched = false;
        while (textIndex < text.size()) {
            const wchar_t candidate = static_cast<wchar_t>(std::towlower(text[textIndex]));
            if (candidate == wanted) {
                matched = true;
                break;
            }
            ++textIndex;
        }
        if (!matched) return -1;

        score += 1;
        if (isBoundary(text, textIndex)) score += 3;
        if (previousMatch != std::wstring::npos) {
            if (textIndex == previousMatch + 1) {
                score += 2;  // consecutive run
            } else {
                // Gap penalty, capped so one long gap cannot erase a good match.
                const int gap = static_cast<int>(textIndex - previousMatch - 1);
                score -= std::min(gap, 4);
            }
        }
        if (textIndex == q) score += 2;  // query lines up with the prefix

        previousMatch = textIndex;
        ++textIndex;
    }

    // Prefer shorter titles when the scores are otherwise equal.
    score -= static_cast<int>(text.size()) / 16;
    return score;
}

void PaletteModel::setItems(std::vector<PaletteItem> items) {
    items_ = std::move(items);
    refilter();
}

void PaletteModel::setQuery(const std::wstring &query) {
    query_ = query;
    refilter();
}

void PaletteModel::setSelection(int index) {
    if (results_.empty()) {
        selection_ = 0;
        return;
    }
    selection_ = std::max(0, std::min(index, static_cast<int>(results_.size()) - 1));
}

void PaletteModel::moveSelection(int delta) {
    if (results_.empty()) return;
    const int count = static_cast<int>(results_.size());
    selection_ = ((selection_ + delta) % count + count) % count;
}

const PaletteItem *PaletteModel::selected() const {
    if (selection_ < 0 || selection_ >= static_cast<int>(results_.size())) return nullptr;
    return results_[selection_];
}

void PaletteModel::refilter() {
    results_.clear();
    selection_ = 0;
    if (query_.empty()) {
        for (const PaletteItem &item : items_) results_.push_back(&item);
        return;
    }

    std::vector<std::pair<int, const PaletteItem *>> scored;
    for (const PaletteItem &item : items_) {
        // Match the localised label, the English label and the category, and keep
        // the best score. Without the English pass, typing "save" in the Chinese
        // UI would never find 保存.
        int best = -1;
        if (!item.text.empty()) {
            // Language names are literal strings, not Str rows: no English pass
            // and no category ("C++ Python" style matches would be noise).
            const int score = fuzzyScore(query_, item.text);
            if (score >= 0) scored.emplace_back(score, &item);
            continue;
        }
        const std::wstring label = T(item.label);
        const std::wstring category = T(item.category);
        const std::wstring englishLabel = TEnglish(item.label);
        const std::wstring englishCategory = TEnglish(item.category);

        const std::wstring labels[] = {label, englishLabel};
        const std::wstring categories[] = {category, englishCategory};
        for (int i = 0; i < 2; ++i) {
            const int labelScore = fuzzyScore(query_, labels[i]);
            const int categoryScore = fuzzyScore(query_, labels[i] + L" " + categories[i]);
            // Careful: integer division truncates toward zero, so -1 / 2 is 0 —
            // which would turn a non-match into a match. Keep the failure explicit.
            const int combined = categoryScore < 0 ? -1 : categoryScore / 2;
            best = std::max(best, std::max(labelScore, combined));
        }
        if (best >= 0) scored.emplace_back(best, &item);
    }

    std::stable_sort(scored.begin(), scored.end(),
                     [](const auto &a, const auto &b) { return a.first > b.first; });
    for (const auto &entry : scored) results_.push_back(entry.second);
}

}  // namespace nc
