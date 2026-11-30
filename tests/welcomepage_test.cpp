// Tests for the welcome page / empty editor group model (src/welcomepage.cpp).
#include <cstdio>
#include <string>
#include <vector>

#include "welcomepage.hpp"

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL %s\n", what);
        ++failures;
    } else {
        std::printf("ok   %s\n", what);
    }
}

bool hasEntry(const std::vector<nc::WelcomeEntry> &entries, nc::WelcomeAction action) {
    for (const nc::WelcomeEntry &entry : entries) {
        if (entry.action == action) return true;
    }
    return false;
}

}  // namespace

int main() {
    // The Start list on a Windows desktop: no git extension, no remote menu.
    auto start = nc::welcomeStartEntries(false);
    check(hasEntry(start, nc::WelcomeAction::NewFile), "start: New File present");
    check(hasEntry(start, nc::WelcomeAction::OpenFile), "start: Open File present");
    check(hasEntry(start, nc::WelcomeAction::OpenFolder), "start: Open Folder present");
    check(!hasEntry(start, nc::WelcomeAction::OpenRecent),
          "start: Open Recent only with a workspace");

    auto workspace = nc::welcomeStartEntries(true);
    check(hasEntry(workspace, nc::WelcomeAction::OpenRecent),
          "start: Open Recent appears with a workspace");

    // Every entry has a label and an icon; a blank one would render as an empty row.
    for (const nc::WelcomeEntry &entry : start) {
        check(entry.title && entry.title[0] != L'\0', "start: entry has a title");
        check(entry.icon && entry.icon[0] != '\0', "start: entry has an icon");
        check(entry.description && entry.description[0] != L'\0',
              "start: entry has a description");
    }

    // Keybinding is a tooltip suffix only: VS Code does not draw it inline. Check
    // the one command that actually has a default on Windows.
    for (const nc::WelcomeEntry &entry : start) {
        if (entry.action == nc::WelcomeAction::OpenFile) {
            check(std::wstring(entry.keybinding) == L"Ctrl+O", "start: Open File is Ctrl+O");
        }
        if (entry.action == nc::WelcomeAction::NewFile) {
            check(std::wstring(entry.keybinding).empty(),
                  "start: New File has no Windows keybinding");
        }
    }

    // Empty-group rows: five at most, and the empty-window set starts with the
    // command palette exactly like editorGroupWatermark.ts.
    auto emptyWindow = nc::emptyGroupRows(true);
    check(!emptyWindow.empty(), "watermark: empty-window rows are not empty");
    check(emptyWindow.size() <= 5, "watermark: never more than five rows");
    check(std::wstring(emptyWindow[0].label) == L"Show All Commands",
          "watermark: first row is Show All Commands");
    check(std::wstring(emptyWindow[0].keybinding) == L"Ctrl+Shift+P",
          "watermark: Show All Commands is Ctrl+Shift+P");

    auto withWorkspace = nc::emptyGroupRows(false);
    check(withWorkspace.size() <= 5, "watermark: workspace rows also capped");
    bool sawGoToFile = false;
    for (const nc::EmptyGroupRow &row : withWorkspace) {
        if (std::wstring(row.label) == L"Go to File") {
            sawGoToFile = true;
            check(std::wstring(row.keybinding) == L"Ctrl+P", "watermark: Go to File is Ctrl+P");
        }
    }
    check(sawGoToFile, "watermark: workspace set has Go to File");

    // The recent-empty sentence is the exact 1.104 wording.
    const nc::WelcomeRecentEmpty text = nc::welcomeRecentEmptyText();
    check(std::wstring(text.prefix) == L"You have no recent folders,",
          "recent: empty prefix wording");
    check(std::wstring(text.link) == L"open a folder", "recent: link wording");
    check(std::wstring(text.suffix) == L"to start.", "recent: empty suffix wording");

    // The recent list round-trips through its file and de-duplicates.
    const std::wstring path = nc::recentFoldersPath();
    check(!path.empty(), "recent: storage path is defined");
    nc::rememberRecentFolder(L"D:\\Dev\\one");
    nc::rememberRecentFolder(L"D:\\Dev\\two");
    nc::rememberRecentFolder(L"D:\\Dev\\one");
    const std::vector<std::wstring> loaded = nc::loadRecentFolders();
    check(!loaded.empty(), "recent: list is not empty after a write");
    check(loaded.front() == L"D:\\Dev\\one", "recent: most recent is first");
    check(loaded.size() >= 2, "recent: both folders are kept");
    int ones = 0;
    for (const std::wstring &item : loaded) {
        if (item == L"D:\\Dev\\one") ++ones;
    }
    check(ones == 1, "recent: duplicate entries collapse");
    // Case-insensitive de-duplication, like Windows paths.
    nc::rememberRecentFolder(L"d:\\dev\\ONE");
    const std::vector<std::wstring> again = nc::loadRecentFolders();
    int oneVariants = 0;
    for (const std::wstring &item : again) {
        if (_wcsicmp(item.c_str(), L"D:\\Dev\\one") == 0) ++oneVariants;
    }
    check(oneVariants == 1, "recent: paths differing only in case collapse");

    if (failures == 0) {
        std::printf("all welcome page tests passed\n");
        return 0;
    }
    std::printf("%d welcome page check(s) failed\n", failures);
    return 1;
}
