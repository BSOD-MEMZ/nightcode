// NightCode - Welcome page and empty-editor-group models.
//
// Both surfaces are VS Code 1.104.0's, and their content is data rather than
// drawing code, so it lives here with no Win32 dependency and is unit tested
// (tests/welcomepage_test.cpp).
//
// Sources:
//   src/vs/workbench/contrib/welcomeGettingStarted/common/gettingStartedContent.ts
//     - the "Start" list and its `when` clauses
//   src/vs/workbench/contrib/welcomeGettingStarted/browser/gettingStarted.ts
//     - the header, the footer checkbox and the section titles
//   src/vs/workbench/browser/parts/editor/editorGroupWatermark.ts
//     - the empty-group rows, their keybindings and the 5-row cap
#pragma once

#include <string>
#include <vector>

namespace nc {

// Commands the welcome page can dispatch. `main.cpp` maps these onto its own
// Command enum; keeping them separate means this file stays a pure model.
enum class WelcomeAction {
    None,
    NewFile,
    OpenFile,
    OpenFolder,
    OpenRecent,
    CloneRepository,
    ConnectTo,
    GenerateWorkspace,
    SearchInFiles,
    ShowAllCommands,
    GoToFile,
    ToggleTerminal,
    OpenSettings,
    StartDebugging,
    OpenChat,
    ShowWelcomePage,
};

struct WelcomeEntry {
    const wchar_t *title = L"";
    const wchar_t *description = L"";
    WelcomeAction action = WelcomeAction::None;
    const char *icon = nullptr;      // codicon name, rasterised in assets/icons
    const wchar_t *keybinding = L"";  // shown in the tooltip only, like VS Code
};

struct WelcomeSection {
    const wchar_t *title = L"";
    std::vector<WelcomeEntry> entries;
    bool showMore = false;  // VS Code's "More..." footer link
};

// The "Start" list. VS Code filters its entries by platform/extension `when`
// clauses, not by workspace state: on a Windows desktop the rows are always
// New File / Open File / Open Folder / Clone Git Repository / Connect to...
// ("Open Recent" lives in the Recent section). `hasWorkspace` is kept for the
// shell's call sites and does not change the rows.
std::vector<WelcomeEntry> welcomeStartEntries(bool hasWorkspace);

// "You have no recent folders, open a folder to start." -- the exact wording of
// gettingStarted.ts:1013-1016, split so the link can be painted separately.
struct WelcomeRecentEmpty {
    const wchar_t *prefix = L"You have no recent folders,";
    const wchar_t *link = L"open a folder";
    const wchar_t *suffix = L"to start.";
};
WelcomeRecentEmpty welcomeRecentEmptyText();

// Recent folders, most recent first. Empty when the file does not exist yet.
std::vector<std::wstring> loadRecentFolders();
std::vector<std::wstring> loadRecentFiles();
void rememberRecentFile(const std::wstring &path);
// Moves `path` to the front (de-duplicated, case-insensitive) and persists it.
void rememberRecentFolder(const std::wstring &path);
// Removes one entry (case-insensitive) and persists the shortened list.
// recently-opened-delete-button in gettingStarted.ts calls
// workspacesService.removeRecentlyOpened, which is this.
void removeRecentFolder(const std::wstring &path);
// Where the list is stored; exposed for the tests and for --diag.
std::wstring recentFoldersPath();

// VS Code's splitRecentLabel (base/common/labels.ts): a recent row is the last
// path segment in textLink.foreground plus the parent directory in an indented
// `.path.detail` span. "D:\Dev\nightcode" -> { "nightcode", "D:\Dev" }.
struct RecentLabel {
    std::wstring name;
    std::wstring parentPath;
};
RecentLabel splitRecentLabel(const std::wstring &fullPath);

// The Recent list's entries: loadRecentFolders() with the current workspace
// filtered out (gettingStarted.ts filterRecentlyOpened).
std::vector<std::wstring> welcomeRecentFolders(const std::wstring &currentWorkspace);

// One row of the empty editor group: a command name and its keybinding. VS Code
// renders these as a two-column table with the label right-aligned.
struct EmptyGroupRow {
    const wchar_t *label = L"";
    const wchar_t *keybinding = L"";
};

// `emptyWindow` selects the empty-window set (editorGroupWatermark.ts:45-51)
// instead of the workspace set (:57-61). Both are capped at 5 rows: the empty
// window has 5 fixed rows, the workspace has 3 fixed rows plus 2 shuffled rows
// from randomWorkspaceEntries; `randomPick` selects which pair (the shell
// randomises once per launch, tests pass a fixed index).
std::vector<EmptyGroupRow> emptyGroupRows(bool emptyWindow, int randomPick = 0);

}  // namespace nc
