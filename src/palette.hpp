// NightCode - command palette model.
//
// The palette is the quick-input widget from VS Code: every menu command in one
// list, fuzzy filtered as you type, Enter runs the selected entry. The drawing
// lives in main.cpp (it shares the Direct2D chrome helpers); this file is the
// pure model so the scoring can be tested without a window.
#pragma once

#include <string>
#include <vector>

#include "i18n.hpp"

namespace nc {

struct PaletteItem {
    int command = 0;
    Str label = Str::AppName;
    Str category = Str::AppName;
    const wchar_t *shortcut = L"";
    // Literal label for entries that are not i18n enum values (the language
    // picker). When set it is used for filtering and painting instead of `label`.
    std::wstring text;
    // Optional asset icon drawn before the label (a name from assets/icons, e.g.
    // "eye", "eye-closed", "check"). This is how the layout quick pick renders
    // VS Code's toggle state buttons; the label stays clean so filtering is not
    // affected by the icon markup.
    std::string icon;
    // Right-aligned description column (quick pick `description`, e.g. a ref's
    // short hash). Not part of the match; the label alone is filtered.
    std::wstring detail;
    // Quick pick separator (`IQuickPickSeparator`): a non-selectable group header
    // that carries its label in `text` and disappears while a filter is typed.
    bool separator = false;
};

// Returns a score for matching `query` against `text`, or -1 when `query` is not
// a subsequence of `text`. Higher is better. Case-insensitive; rewards
// consecutive runs, word boundaries and a prefix match, the way VS Code's
// picker ranks "cl" above "c...l".
int fuzzyScore(const std::wstring &query, const std::wstring &text);

class PaletteModel {
public:
    void setItems(std::vector<PaletteItem> items);
    void setQuery(const std::wstring &query);
    void moveSelection(int delta);

    const std::wstring &query() const { return query_; }
    const std::vector<const PaletteItem *> &results() const { return results_; }
    int selection() const { return selection_; }
    void setSelection(int index);
    const PaletteItem *selected() const;

private:
    void refilter();

    std::vector<PaletteItem> items_;
    std::vector<const PaletteItem *> results_;
    std::wstring query_;
    int selection_ = 0;
};

}  // namespace nc
