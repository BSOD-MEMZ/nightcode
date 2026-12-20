#include "extensionsview.hpp"

#include <windows.h>

#include <algorithm>
#include <cwchar>
#include <cwctype>

#include "i18n.hpp"

namespace nc {
namespace {

// Manifests are UTF-8 ("示例插件" is a real display name), so a byte-to-wchar cast
// turned every non-ASCII name into mojibake. Convert properly.
std::wstring widenUtf8(const std::string &text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()), nullptr, 0);
    if (size <= 0) return {};
    std::wstring out(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
    return out;
}

std::wstring lowerCase(std::wstring text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
    return text;
}

bool contains(const std::wstring &haystack, const std::wstring &needle) {
    return haystack.find(needle) != std::wstring::npos;
}

bool startsWith(const std::wstring &text, const std::wstring &prefix) {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

std::vector<std::wstring> words(const std::wstring &text) {
    std::vector<std::wstring> out;
    size_t index = 0;
    while (index < text.size()) {
        while (index < text.size() && std::iswspace(text[index])) ++index;
        const size_t start = index;
        while (index < text.size() && !std::iswspace(text[index])) ++index;
        if (index > start) out.push_back(lowerCase(text.substr(start, index - start)));
    }
    return out;
}

int categoriesOf(const Extension &extension) {
    int mask = 0;
    if (!extension.themes.empty()) mask |= kExtensionCategoryThemes;
    if (!extension.languages.empty()) mask |= kExtensionCategoryLanguages;
    if (!extension.skills.empty()) mask |= kExtensionCategorySkills;
    return mask;
}

// The row footer shows the publisher, the same field VS Code puts there. This
// client has no separate publisher display name in the manifest, so `author`
// wins when present and the identity's publisher segment is the fallback.
std::wstring publisherOf(const Extension &extension) {
    if (!extension.author.empty()) return widenUtf8(extension.author);
    const size_t dot = extension.id.find('.');
    return widenUtf8(dot == std::string::npos ? extension.id : extension.id.substr(0, dot));
}

bool isInstalled(const std::vector<Extension> &installed, const std::string &id) {
    const std::wstring wanted = lowerCase(widenUtf8(id));
    return std::any_of(installed.begin(), installed.end(),
                       [&](const Extension &extension) {
                           return lowerCase(widenUtf8(extension.id)) == wanted;
                       });
}

}  // namespace

ExtensionQuery parseExtensionQuery(const std::wstring &query) {
    ExtensionQuery parsed;
    std::wstring remaining;
    size_t index = 0;
    auto appendRemaining = [&](const std::wstring &token) {
        if (!remaining.empty()) remaining.push_back(L' ');
        remaining += token;
    };
    while (index < query.size()) {
        while (index < query.size() && std::iswspace(query[index])) ++index;
        const size_t start = index;
        while (index < query.size() && !std::iswspace(query[index])) ++index;
        if (index == start) break;
        const std::wstring token = query.substr(start, index - start);
        const std::wstring lower = lowerCase(token);
        if (lower == L"@installed") {
            parsed.filter = ExtensionFilter::Installed;
        } else if (lower == L"@enabled") {
            parsed.filter = ExtensionFilter::Enabled;
        } else if (lower == L"@disabled") {
            parsed.filter = ExtensionFilter::Disabled;
        } else if (startsWith(lower, L"@category:")) {
            const std::wstring value = lower.substr(10);
            if (value == L"themes" || value == L"theme") {
                parsed.categoryMask |= kExtensionCategoryThemes;
            } else if (value == L"languages" || value == L"language") {
                parsed.categoryMask |= kExtensionCategoryLanguages;
            } else if (value == L"skills" || value == L"skill") {
                parsed.categoryMask |= kExtensionCategorySkills;
            } else {
                appendRemaining(token);
            }
        } else if (startsWith(lower, L"@id:")) {
            parsed.id = lower.substr(4);
        } else if (startsWith(lower, L"@sort:")) {
            // This client has no install counts or ratings, so only the name
            // order is real; every other `@sort:` value is consumed and ignored.
            const std::wstring value = lower.substr(6);
            parsed.sortByName = value == L"name" || value == L"displayname";
        } else {
            appendRemaining(token);
        }
    }
    parsed.text = remaining;
    return parsed;
}

bool extensionMatchesQuery(const Extension &extension, const ExtensionQuery &query) {
    if (!query.id.empty() && lowerCase(widenUtf8(extension.id)) != query.id) return false;

    const int categories = categoriesOf(extension);
    if (query.categoryMask != 0 && (categories & query.categoryMask) == 0) return false;

    switch (query.filter) {
        case ExtensionFilter::All: break;
        case ExtensionFilter::Installed:
            if (!extension.installed) return false;
            break;
        case ExtensionFilter::Enabled:
            if (!extension.installed || !extension.enabled) return false;
            break;
        case ExtensionFilter::Disabled:
            if (!extension.installed || extension.enabled) return false;
            break;
    }

    const std::vector<std::wstring> needles = words(query.text);
    if (needles.empty()) return true;
    const std::wstring haystack =
        lowerCase(widenUtf8(extension.id) + L"\n" + widenUtf8(extension.displayName) + L"\n" +
                  widenUtf8(extension.description) + L"\n" + widenUtf8(extension.author) + L"\n" +
                  publisherOf(extension));
    return std::all_of(needles.begin(), needles.end(),
                       [&](const std::wstring &needle) { return contains(haystack, needle); });
}

std::vector<ExtensionRow> buildExtensionRows(const std::vector<Extension> &installed,
                                             const std::vector<Extension> &available,
                                             const std::wstring &query, bool installedExpanded,
                                             bool marketExpanded, const std::wstring &marketError,
                                             bool marketLoading) {
    const ExtensionQuery parsed = parseExtensionQuery(query);
    const bool localOnly = parsed.filter != ExtensionFilter::All;
    const bool filtering = !parsed.isEmpty();

    auto pushExtension = [&](const Extension &extension, int source, int sourceIndex,
                             bool isInstalled) {
        ExtensionRow row;
        row.kind = ExtensionRow::Kind::Extension;
        row.source = source;
        row.sourceIndex = sourceIndex;
        row.id = widenUtf8(extension.id);
        row.name = widenUtf8(extension.displayName);
        row.label = row.name;
        row.description = widenUtf8(extension.description);
        row.version = widenUtf8(extension.version);
        row.publisher = publisherOf(extension);
        row.error = extension.error;
        row.note = extension.notes.empty() ? std::wstring() : extension.notes.front();
        row.installed = isInstalled;
        row.enabled = extension.enabled;
        // A refusal must not look like an ordinary filterable extension. The
        // error text stays on the row; sourceIndex still points at the manifest.
        if (row.name.empty()) row.name = row.id;
        return row;
    };

    auto pushMessage = [&](std::vector<ExtensionRow> &rows, const std::wstring &text,
                           ExtensionRow::Severity severity) {
        ExtensionRow row;
        row.kind = ExtensionRow::Kind::Message;
        row.label = text;
        row.severity = severity;
        rows.push_back(std::move(row));
    };

    std::vector<int> installedMatches;
    for (int i = 0; i < static_cast<int>(installed.size()); ++i) {
        if (extensionMatchesQuery(installed[static_cast<size_t>(i)], parsed)) {
            installedMatches.push_back(i);
        }
    }
    std::vector<int> marketMatches;
    if (!localOnly) {
        for (int i = 0; i < static_cast<int>(available.size()); ++i) {
            const Extension &extension = available[static_cast<size_t>(i)];
            if (isInstalled(installed, extension.id)) continue;
            if (extensionMatchesQuery(extension, parsed)) marketMatches.push_back(i);
        }
    }

    if (parsed.sortByName) {
        auto nameOf = [&](const Extension &extension) {
            return lowerCase(widenUtf8(extension.displayName));
        };
        std::sort(installedMatches.begin(), installedMatches.end(), [&](int a, int b) {
            return nameOf(installed[static_cast<size_t>(a)]) <
                   nameOf(installed[static_cast<size_t>(b)]);
        });
        std::sort(marketMatches.begin(), marketMatches.end(), [&](int a, int b) {
            return nameOf(available[static_cast<size_t>(a)]) <
                   nameOf(available[static_cast<size_t>(b)]);
        });
    }

    std::vector<ExtensionRow> rows;

    if (localOnly) {
        ExtensionRow header;
        header.kind = ExtensionRow::Kind::Section;
        header.section = 0;
        header.collapsed = !installedExpanded;
        header.count = static_cast<int>(installedMatches.size());
        switch (parsed.filter) {
            case ExtensionFilter::Installed:
                header.label = T(Str::ExtensionsInstalledSection);
                break;
            case ExtensionFilter::Enabled:
                header.label = T(Str::ExtensionsEnabledSection);
                break;
            case ExtensionFilter::Disabled:
                header.label = T(Str::ExtensionsDisabled);
                break;
            case ExtensionFilter::All: break;
        }
        rows.push_back(header);
        if (installedExpanded) {
            if (installedMatches.empty()) {
                if (filtering && !parsed.text.empty()) {
                    pushMessage(rows, T(Str::ExtensionsNoMatch), ExtensionRow::Severity::Info);
                } else if (parsed.filter == ExtensionFilter::Installed) {
                    pushMessage(rows, T(Str::ExtensionsNoInstalled), ExtensionRow::Severity::Info);
                } else if (parsed.filter == ExtensionFilter::Enabled) {
                    pushMessage(rows, T(Str::ExtensionsNoEnabled), ExtensionRow::Severity::Info);
                } else {
                    pushMessage(rows, T(Str::ExtensionsNoDisabled), ExtensionRow::Severity::Info);
                }
            } else {
                for (int index : installedMatches) {
                    rows.push_back(pushExtension(installed[static_cast<size_t>(index)], 0, index,
                                                 true));
                }
            }
        }
        return rows;
    }

    // Installed pane. With an active query an empty Installed pane is noise; a
    // completely empty result falls through to the Marketplace pane's message.
    if (!filtering || !installedMatches.empty()) {
        ExtensionRow header;
        header.kind = ExtensionRow::Kind::Section;
        header.section = 0;
        header.collapsed = !installedExpanded;
        header.count = static_cast<int>(installedMatches.size());
        header.label = T(Str::ExtensionsInstalledSection);
        rows.push_back(header);
        if (installedExpanded) {
            if (installedMatches.empty()) {
                pushMessage(rows, T(Str::ExtensionsNoInstalled), ExtensionRow::Severity::Info);
            } else {
                for (int index : installedMatches) {
                    rows.push_back(pushExtension(installed[static_cast<size_t>(index)], 0, index,
                                                 true));
                }
            }
        }
    }

    const bool showMarketPane =
        !filtering || !marketMatches.empty() || installedMatches.empty() || !marketError.empty() ||
        marketLoading;
    if (showMarketPane) {
        ExtensionRow header;
        header.kind = ExtensionRow::Kind::Section;
        header.section = 1;
        header.collapsed = !marketExpanded;
        header.count = static_cast<int>(marketMatches.size());
        header.label = T(Str::ExtensionsMarketplaceSection);
        rows.push_back(header);
        if (marketExpanded) {
            if (!marketMatches.empty()) {
                for (int index : marketMatches) {
                    rows.push_back(pushExtension(available[static_cast<size_t>(index)], 1, index,
                                                 false));
                }
            } else if (!marketError.empty()) {
                pushMessage(rows, marketError, ExtensionRow::Severity::Error);
            } else if (marketLoading) {
                pushMessage(rows, T(Str::ExtensionsLoading), ExtensionRow::Severity::Loading);
            } else if (filtering) {
                pushMessage(rows, T(Str::ExtensionsNotFound), ExtensionRow::Severity::Info);
            } else if (available.empty()) {
                pushMessage(rows, T(Str::ExtensionsNoAvailable), ExtensionRow::Severity::Info);
            } else {
                // Every index entry is already installed; do not claim the
                // marketplace is empty or duplicate the Installed pane.
                rows.pop_back();
            }
        }
    }
    return rows;
}

}  // namespace nc
