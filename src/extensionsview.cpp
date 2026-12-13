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

}  // namespace

bool extensionMatchesQuery(const Extension &extension, const std::wstring &query) {
    if (query.empty()) return true;
    const std::wstring needle = lowerCase(query);
    const std::wstring id = lowerCase(widenUtf8(extension.id));
    const std::wstring name = lowerCase(widenUtf8(extension.displayName));
    const std::wstring description = lowerCase(widenUtf8(extension.description));
    return contains(id, needle) || contains(name, needle) || contains(description, needle);
}

std::wstring extensionSectionTitle(int section) {
    return nc::T(section == 0 ? nc::Str::ExtensionsInstalledSection
                              : nc::Str::ExtensionsAvailableSection);
}

std::vector<ExtensionRow> buildExtensionRows(const std::vector<Extension> &installed,
                                             const std::vector<Extension> &available,
                                             const std::wstring &query, bool installedExpanded,
                                             bool availableExpanded) {
    std::vector<ExtensionRow> rows;
    const bool searching = !query.empty();

    auto pushExtension = [&](const Extension &extension, int source, int sourceIndex,
                             bool isInstalled) {
        ExtensionRow row;
        row.kind = ExtensionRow::Kind::Extension;
        row.source = source;
        row.sourceIndex = sourceIndex;
        row.name = widenUtf8(extension.displayName);
        row.label = row.name;
        row.description = widenUtf8(extension.description);
        row.version = widenUtf8(extension.version);
        row.error = extension.error;
        row.note = extension.notes.empty() ? std::wstring() : extension.notes.front();
        row.installed = isInstalled;
        row.enabled = extension.enabled;
        rows.push_back(std::move(row));
    };

    auto pushSection = [&](int section, size_t count, bool expanded) {
        ExtensionRow row;
        row.kind = ExtensionRow::Kind::Section;
        row.section = section;
        row.collapsed = !expanded;
        row.count = static_cast<int>(count);
        row.label = extensionSectionTitle(section);
        rows.push_back(std::move(row));
    };

    auto pushMessage = [&](const std::wstring &text) {
        ExtensionRow row;
        row.kind = ExtensionRow::Kind::Message;
        row.label = text;
        rows.push_back(std::move(row));
    };

    std::vector<int> installedMatches;
    for (int i = 0; i < static_cast<int>(installed.size()); ++i) {
        if (extensionMatchesQuery(installed[static_cast<size_t>(i)], query)) {
            installedMatches.push_back(i);
        }
    }
    std::vector<int> availableMatches;
    for (int i = 0; i < static_cast<int>(available.size()); ++i) {
        if (extensionMatchesQuery(available[static_cast<size_t>(i)], query)) {
            availableMatches.push_back(i);
        }
    }

    if (searching) {
        // One flat list, installed entries first so an installed result is not
        // presented as something to install.
        for (int index : installedMatches) {
            pushExtension(installed[static_cast<size_t>(index)], 0, index, true);
        }
        for (int index : availableMatches) {
            pushExtension(available[static_cast<size_t>(index)], 1, index, false);
        }
        if (rows.empty()) pushMessage(nc::T(nc::Str::ExtensionsNoMatch));
        return rows;
    }

    pushSection(0, installedMatches.size(), installedExpanded);
    if (installedExpanded) {
        if (installedMatches.empty()) {
            pushMessage(nc::T(nc::Str::ExtensionsNoInstalled));
        } else {
            for (int index : installedMatches) {
                pushExtension(installed[static_cast<size_t>(index)], 0, index, true);
            }
        }
    }

    pushSection(1, availableMatches.size(), availableExpanded);
    if (availableExpanded) {
        if (availableMatches.empty()) {
            pushMessage(nc::T(nc::Str::ExtensionsNoAvailable));
        } else {
            for (int index : availableMatches) {
                pushExtension(available[static_cast<size_t>(index)], 1, index, false);
            }
        }
    }
    return rows;
}

}  // namespace nc
