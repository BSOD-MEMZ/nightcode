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

bool hasRow(const std::vector<nc::EmptyGroupRow> &rows, const std::wstring &label,
            const wchar_t *keybinding) {
    for (const nc::EmptyGroupRow &row : rows) {
        if (std::wstring(row.label) == label) {
            return keybinding == nullptr || std::wstring(row.keybinding) == keybinding;
        }
    }
    return false;
}

std::wstring rowSignature(const std::vector<nc::EmptyGroupRow> &rows) {
    std::wstring out;
    for (const nc::EmptyGroupRow &row : rows) {
        out += row.label;
        out += L'\x1f';
        out += row.keybinding;
        out += L'\x1e';
    }
    return out;
}

}  // namespace

int main() {
    // Start entries: gettingStartedContent.ts startEntries is platform based, not
    // workspace based. On a Windows desktop the list is New File, Open File, Open
    // Folder, Clone Git Repository, Connect to... -- always the same five rows.
    // "Open Recent" lives in the Recent section, never in Start.
    for (int workspaceState = 0; workspaceState < 2; ++workspaceState) {
        const bool hasWorkspace = workspaceState != 0;
        auto start = nc::welcomeStartEntries(hasWorkspace);
        check(start.size() == 5, "start: exactly five rows");
        check(hasEntry(start, nc::WelcomeAction::NewFile), "start: New File present");
        check(hasEntry(start, nc::WelcomeAction::OpenFile), "start: Open File present");
        check(hasEntry(start, nc::WelcomeAction::OpenFolder), "start: Open Folder present");
        check(hasEntry(start, nc::WelcomeAction::CloneRepository),
              "start: Clone Git Repository present");
        check(hasEntry(start, nc::WelcomeAction::ConnectTo), "start: Connect to present");
        check(!hasEntry(start, nc::WelcomeAction::OpenRecent),
              "start: Open Recent is never a Start row");

        if (start.size() == 5) {
            check(start[0].action == nc::WelcomeAction::NewFile, "start: New File is first");
            check(start[1].action == nc::WelcomeAction::OpenFile, "start: Open File is second");
            check(start[2].action == nc::WelcomeAction::OpenFolder,
                  "start: Open Folder is third");
            // Keybinding is a tooltip suffix only: VS Code does not draw it inline.
            check(std::wstring(start[0].keybinding).empty(),
                  "start: New File has no Windows keybinding");
            check(std::wstring(start[1].keybinding) == L"Ctrl+O",
                  "start: Open File is Ctrl+O");
            check(std::wstring(start[2].keybinding) == L"Ctrl+K Ctrl+O",
                  "start: Open Folder is Ctrl+K Ctrl+O");
            check(std::wstring(start[3].keybinding).empty(),
                  "start: Clone Git Repository has no keybinding");
            check(std::wstring(start[4].keybinding).empty(),
                  "start: Connect to has no keybinding");
        }

        // Every entry has a label, description and icon; a blank one would render
        // as an empty row.
        for (const nc::WelcomeEntry &entry : start) {
            check(entry.title && entry.title[0] != L'\0', "start: entry has a title");
            check(entry.icon && entry.icon[0] != '\0', "start: entry has an icon");
            check(entry.description && entry.description[0] != L'\0',
                  "start: entry has a description");
        }
    }

    // Empty-group rows: editorGroupWatermark.ts, filtered to the commands this
    // build registers. Empty window = five fixed rows; with a workspace = three
    // fixed rows + two of the three remaining random rows.
    auto emptyWindow = nc::emptyGroupRows(true, 0);
    check(emptyWindow.size() == 5, "watermark: empty window has five rows");
    check(hasRow(emptyWindow, L"Show All Commands", L"Ctrl+Shift+P"),
          "watermark: Show All Commands is Ctrl+Shift+P");
    check(hasRow(emptyWindow, L"Open File", L"Ctrl+O"),
          "watermark: empty window has Open File (Ctrl+O)");
    check(hasRow(emptyWindow, L"Open Folder", L"Ctrl+K Ctrl+O"),
          "watermark: empty window has Open Folder (Ctrl+K Ctrl+O)");
    check(hasRow(emptyWindow, L"Open Recent", L"Ctrl+R"),
          "watermark: empty window has Open Recent (Ctrl+R)");

    const std::wstring labels[] = {L"Find in Files", L"Toggle Terminal", L"Open Settings"};
    const wchar_t *binds[] = {L"Ctrl+Shift+F", L"Ctrl+`", L"Ctrl+,"};
    for (int pick = 0; pick < 3; ++pick) {
        const auto withWorkspace = nc::emptyGroupRows(false, pick);
        check(withWorkspace.size() == 5, "watermark: workspace has five rows");
        check(hasRow(withWorkspace, L"Show All Commands", L"Ctrl+Shift+P"),
              "watermark: workspace first row is Show All Commands");
        check(hasRow(withWorkspace, L"Go to File", L"Ctrl+P"),
              "watermark: workspace set has Go to File (Ctrl+P)");
        for (int offset = 0; offset < 2; ++offset) {
            const int index = (pick + offset) % 3;
            check(hasRow(withWorkspace, labels[index], binds[index]),
                  "watermark: workspace picks the expected random rows");
        }
        check(rowSignature(withWorkspace) == rowSignature(nc::emptyGroupRows(false, pick)),
              "watermark: the same pick is stable");
    }
    check(rowSignature(nc::emptyGroupRows(false, 0)) !=
              rowSignature(nc::emptyGroupRows(false, 1)),
          "watermark: picks rotate the random rows");

    // The recent-empty sentence is the exact 1.104 wording.
    const nc::WelcomeRecentEmpty text = nc::welcomeRecentEmptyText();
    check(std::wstring(text.prefix) == L"You have no recent folders,",
          "recent: empty prefix wording");
    check(std::wstring(text.link) == L"open a folder", "recent: link wording");
    check(std::wstring(text.suffix) == L"to start.", "recent: empty suffix wording");

    // splitRecentLabel mirrors path.dirname/basename: the row shows the folder name
    // followed by its parent directory.
    {
        const nc::RecentLabel a = nc::splitRecentLabel(L"D:\\Dev\\nightcode");
        check(a.name == L"nightcode", "split: name is the last component");
        check(a.parentPath == L"D:\\Dev", "split: parent is the containing folder");
        const nc::RecentLabel b = nc::splitRecentLabel(L"D:\\foo");
        check(b.name == L"foo", "split: drive-root child name");
        check(b.parentPath == L"D:\\", "split: drive root keeps its separator");
        const nc::RecentLabel c = nc::splitRecentLabel(L"D:\\Dev\\nightcode\\");
        check(c.name == L"nightcode", "split: trailing separator is ignored");
        check(c.parentPath == L"D:\\Dev", "split: parent with trailing separator");
        const nc::RecentLabel d = nc::splitRecentLabel(L"nightcode");
        check(d.name == L"nightcode" && d.parentPath.empty(), "split: bare name");
    }

    // The recent list round-trips through its file and de-duplicates.
    const std::wstring path = nc::recentFoldersPath();
    check(!path.empty(), "recent: storage path is defined");
    const std::wstring one = L"D:\\Dev\\__welcome_test_one";
    const std::wstring two = L"D:\\Dev\\__welcome_test_two";
    nc::rememberRecentFolder(one);
    nc::rememberRecentFolder(two);
    nc::rememberRecentFolder(one);
    const std::vector<std::wstring> loaded = nc::loadRecentFolders();
    check(!loaded.empty(), "recent: list is not empty after a write");
    check(loaded.front() == one, "recent: most recent is first");
    check(loaded.size() >= 2, "recent: both folders are kept");
    int ones = 0;
    for (const std::wstring &item : loaded) {
        if (item == one) ++ones;
    }
    check(ones == 1, "recent: duplicate entries collapse");
    // Case-insensitive de-duplication, like Windows paths.
    nc::rememberRecentFolder(L"d:\\dev\\__WELCOME_TEST_ONE");
    const std::vector<std::wstring> again = nc::loadRecentFolders();
    int oneVariants = 0;
    for (const std::wstring &item : again) {
        if (_wcsicmp(item.c_str(), one.c_str()) == 0) ++oneVariants;
    }
    check(oneVariants == 1, "recent: paths differing only in case collapse");

    // welcomeRecentFolders drops the folder that is currently open (case-insensitive)
    // while keeping the rest, like gettingStarted.ts filterRecentlyOpened.
    {
        nc::rememberRecentFolder(one);
        nc::rememberRecentFolder(two);
        const std::vector<std::wstring> filtered =
            nc::welcomeRecentFolders(L"d:\\dev\\__welcome_test_two");
        bool keptOne = false;
        bool keptTwo = false;
        for (const std::wstring &item : filtered) {
            if (_wcsicmp(item.c_str(), one.c_str()) == 0) keptOne = true;
            if (_wcsicmp(item.c_str(), two.c_str()) == 0) keptTwo = true;
        }
        check(keptOne, "recent: filter keeps other folders");
        check(!keptTwo, "recent: filter removes the current workspace");
        const std::vector<std::wstring> unified = nc::welcomeRecentFolders(L"");
        check(unified == nc::loadRecentFolders(),
              "recent: no workspace means the whole list");
    }

    // removeRecentFolder removes exactly the requested folder (case-insensitively)
    // and leaves the others alone.
    {
        nc::rememberRecentFolder(one);
        nc::rememberRecentFolder(two);
        nc::removeRecentFolder(L"d:\\dev\\__WELCOME_TEST_ONE");
        const std::vector<std::wstring> after = nc::loadRecentFolders();
        bool hasOne = false;
        bool hasTwo = false;
        for (const std::wstring &item : after) {
            if (_wcsicmp(item.c_str(), one.c_str()) == 0) hasOne = true;
            if (_wcsicmp(item.c_str(), two.c_str()) == 0) hasTwo = true;
        }
        check(!hasOne, "recent: remove drops the requested folder");
        check(hasTwo, "recent: remove keeps the other folders");
        nc::removeRecentFolder(two);
        nc::removeRecentFolder(one);
    }

    if (failures == 0) {
        std::printf("all welcome page tests passed\n");
        return 0;
    }
    std::printf("%d welcome page check(s) failed\n", failures);
    return 1;
}
