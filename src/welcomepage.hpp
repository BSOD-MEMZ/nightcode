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

// The "Start" list. VS Code filters its 10 entries by a `when` clause; on a
// Windows desktop with no git extension and no remote the visible set is
// New File / Open File / Open Folder / Clone / Connect / Generate Workspace.
// `hasWorkspace` is true once a folder is open (VS Code's WorkbenchState).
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
// Where the list is stored; exposed for the tests and for --diag.
std::wstring recentFoldersPath();

// One row of the empty editor group: a command name and its keybinding. VS Code
// renders these as a two-column table with the label right-aligned.
struct EmptyGroupRow {
    const wchar_t *label = L"";
    const wchar_t *keybinding = L"";
};

// The example says "max 5 rows"; `emptyWindow` selects the empty-window set
// (editorGroupWatermark.ts:45-51) instead of the workspace set (:57-61).
std::vector<EmptyGroupRow> emptyGroupRows(bool emptyWindow);

}  // namespace nc
