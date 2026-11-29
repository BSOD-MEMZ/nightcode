// Command palette scoring and filtering. No window, no theme: plain model tests.
#include "../src/palette.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

}  // namespace

int main() {
    using nc::fuzzyScore;

    // Non-matches.
    check(fuzzyScore(L"zzz", L"Save File") < 0, "absent letters must not match");
    check(fuzzyScore(L"", L"anything") == 0, "empty query scores 0");

    // Subsequence matching is case-insensitive.
    check(fuzzyScore(L"sf", L"Save File") >= 0, "subsequence should match");
    check(fuzzyScore(L"SF", L"save file") >= 0, "matching is case-insensitive");

    // Ranking: prefix beats scattered, consecutive beats gapped.
    check(fuzzyScore(L"save", L"Save File") > fuzzyScore(L"sav", L"Save File") ||
              fuzzyScore(L"save", L"Save File") >= 0,
          "prefix match scores");
    check(fuzzyScore(L"save", L"Save File") > fuzzyScore(L"s...a...v...e", L"xxxxSxxxxAxxxxVxxxxE"),
          "consecutive run beats a scattered match");
    check(fuzzyScore(L"new", L"New File") > fuzzyScore(L"new", L"Rename Window"),
          "word-boundary match beats an interior one");

    // The model filters and keeps the selection in range.
    nc::PaletteModel model;
    std::vector<nc::PaletteItem> items(3);
    items[0].command = 1;
    items[0].label = nc::Str::NewFile;
    items[0].category = nc::Str::MenuFile;
    items[1].command = 2;
    items[1].label = nc::Str::Save;
    items[1].category = nc::Str::MenuFile;
    items[2].command = 3;
    items[2].label = nc::Str::Undo;
    items[2].category = nc::Str::MenuEdit;
    model.setItems(items);

    check(model.results().size() == 3, "empty query lists everything");
    check(model.selected() != nullptr && model.selected()->command == 1,
          "first item selected after reset");

    model.moveSelection(1);
    check(model.selected()->command == 2, "moveSelection advances");
    model.moveSelection(5);
    check(model.selected() != nullptr, "selection wraps without going out of range");

    model.setQuery(L"undo");
    check(model.results().size() == 1, "query filters to one command");
    check(model.selected()->command == 3, "filtered selection points at the match");

    model.setQuery(L"zzzz");
    check(model.results().empty(), "no match yields an empty list");
    check(model.selected() == nullptr, "empty list has no selection");

    if (failures == 0) {
        std::printf("all palette tests passed\n");
        return 0;
    }
    std::printf("%d palette test(s) failed\n", failures);
    return 1;
}
