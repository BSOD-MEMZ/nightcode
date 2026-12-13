// NightCode - Extensions view model.
//
// The rows the primary side bar's Extensions view draws, and nothing else: the
// paint code in main.cpp owns every pixel, this owns "what is a row". Pure and
// unit tested (tests/extensionsview_test.cpp).
//
// Shape follows VS Code's `extensionsViews.ts`:
//   * with an empty query the view is two collapsible sections - Installed, then
//     the market ("Available"), and installing an entry moves it out of the
//     second list.
//   * with a query the sections disappear and the matches are one flat list.
// A row that failed to load is still a row, carrying its reason, because an
// extension that silently vanishes is indistinguishable from one that was never
// published.
#pragma once

#include <string>
#include <vector>

#include "extensions.hpp"

namespace nc {

struct ExtensionRow {
    enum class Kind { Section, Extension, Message };

    Kind kind = Kind::Extension;
    // Section rows: which list they open, whether it is collapsed, and how many
    // entries it holds (drawn as the count badge the way VS Code does it).
    int section = 0;  // 0 = installed, 1 = market
    bool collapsed = false;
    int count = 0;
    std::wstring label;  // section title or message text

    // Extension rows.
    int source = 0;       // 0 = installed, 1 = index
    int sourceIndex = -1;  // into the vector handed to buildExtensionRows()
    std::wstring name;
    std::wstring description;
    std::wstring version;
    std::wstring error;
    // A non-fatal remark about this install (a language that was refused, a
    // Node requirement Windows 7 cannot meet). Shown in the row's footer.
    std::wstring note;
    bool installed = false;
    bool enabled = true;
    bool updateAvailable = false;
};

// Case-insensitive substring match over the name, id and description. An empty
// query matches everything.
bool extensionMatchesQuery(const Extension &extension, const std::wstring &query);

// Builds the visible rows. `installed` are the extensions on disk, `available`
// the index entries; both are filtered by `query`. Collapsed state comes from the
// caller so the view keeps it across rebuilds.
std::vector<ExtensionRow> buildExtensionRows(const std::vector<Extension> &installed,
                                             const std::vector<Extension> &available,
                                             const std::wstring &query, bool installedExpanded,
                                             bool availableExpanded);

// "Installed" / "Available" - the section title. The count travels in
// ExtensionRow::count so the label and the badge cannot disagree.
std::wstring extensionSectionTitle(int section);

}  // namespace nc
