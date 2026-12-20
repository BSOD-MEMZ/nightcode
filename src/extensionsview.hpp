// NightCode - Extensions view model.
//
// The rows the primary side bar's Extensions view draws, and nothing else: the
// paint code in main.cpp owns every pixel, this owns "what is a row". Pure and
// unit tested (tests/extensions_test.cpp).
//
// Shape follows VS Code 1.104.0's `extensionsViews.ts`:
//   * with no query the view is two collapsible view panes: Installed and
//     Marketplace. An installed entry is never duplicated under Marketplace.
//   * a query keeps those panes and filters both lists. A local query
//     (`@installed`, `@enabled`, `@disabled`) shows one pane, like VS Code's
//     dedicated local views.
//   * `@category:themes|languages|skills` narrows by contribution kind,
//     `@id:publisher.name` pins one identity and `@sort:name` sorts by name.
// A row that failed to load is still a row, carrying its reason, because an
// extension that silently vanishes is indistinguishable from one that was never
// published.
#pragma once

#include <string>
#include <vector>

#include "extensions.hpp"

namespace nc {

// The local views VS Code's `ExtensionsListView` exposes through its filter
// menu. NightCode has no remote/web extension hosts, so the local set ends at
// installed / enabled / disabled. The contribution-kind filters below are
// `@category:` tokens, so they can combine with a local filter.
enum class ExtensionFilter {
    All,
    Installed,
    Enabled,
    Disabled,
};

// Contribution masks for `@category:themes|languages|skills`.
inline constexpr int kExtensionCategoryThemes = 1;
inline constexpr int kExtensionCategoryLanguages = 2;
inline constexpr int kExtensionCategorySkills = 4;

struct ExtensionQuery {
    // Free text left after the recognised `@tokens` were removed.
    std::wstring text;
    // Exact identity from `@id:publisher.name`, lower case. Empty when absent.
    std::wstring id;
    ExtensionFilter filter = ExtensionFilter::All;
    int categoryMask = 0;
    bool sortByName = false;

    bool isEmpty() const {
        return text.empty() && id.empty() && filter == ExtensionFilter::All && categoryMask == 0 &&
               !sortByName;
    }
};

// Parses the query typed into / selected for the Extensions search field. Tokens
// are matched case-insensitively; unrecognised words stay in `text`.
ExtensionQuery parseExtensionQuery(const std::wstring &query);

struct ExtensionRow {
    enum class Kind { Section, Extension, Message };
    enum class Severity { Info, Warning, Error, Loading };

    Kind kind = Kind::Extension;
    Severity severity = Severity::Info;
    // Section rows: which pane they head, whether it is collapsed, how many
    // entries it holds (drawn as a count badge) and its title.
    int section = 0;  // 0 = installed, 1 = marketplace
    bool collapsed = false;
    int count = 0;
    std::wstring label;  // section title or message text

    // Extension rows.
    int source = 0;        // 0 = installed, 1 = index
    int sourceIndex = -1;  // into the vector handed to buildExtensionRows()
    std::wstring id;
    std::wstring name;
    std::wstring description;
    std::wstring version;
    std::wstring publisher;
    std::wstring error;
    // A non-fatal remark about this install (a language that was refused, a
    // Node requirement Windows 7 cannot meet). Shown in the row's footer.
    std::wstring note;
    bool installed = false;
    bool enabled = true;
};

// True when `extension` satisfies the parsed query (text, category and local
// filter). Does not check marketplace-vs-installed ownership; the builder does.
bool extensionMatchesQuery(const Extension &extension, const ExtensionQuery &query);

// Builds the visible rows. `available` is the marketplace index; entries whose
// id is already in `installed` are kept out of the Marketplace pane. `marketError`
// and `marketLoading` describe the index fetch so the pane can say why it is
// empty instead of looking dead.
std::vector<ExtensionRow> buildExtensionRows(const std::vector<Extension> &installed,
                                             const std::vector<Extension> &available,
                                             const std::wstring &query, bool installedExpanded,
                                             bool marketExpanded, const std::wstring &marketError,
                                             bool marketLoading = false);

}  // namespace nc
