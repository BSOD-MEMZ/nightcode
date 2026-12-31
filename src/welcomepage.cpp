#include "welcomepage.hpp"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <iterator>
#include <string>

#include "i18n.hpp"

namespace nc {
namespace {

// One "Start" entry per gettingStartedContent.ts row that can appear on a Windows
// desktop. The labels and descriptions come from the display-string table, so
// they follow the active language rather than being frozen English constants.
WelcomeEntry makeEntry(Str title, Str description, WelcomeAction action, const char *icon,
                       const wchar_t *keybinding) {
    WelcomeEntry entry;
    entry.title = T(title);
    entry.description = T(description);
    entry.action = action;
    entry.icon = icon;
    entry.keybinding = keybinding;
    return entry;
}

// The window state is not persisted across launches yet, so a folder is "open"
// only when the caller says so.
bool samePath(const std::wstring &a, const std::wstring &b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

std::wstring expand(const std::wstring &path) {
    wchar_t buffer[MAX_PATH * 4]{};
    if (ExpandEnvironmentStringsW(path.c_str(), buffer,
                                  static_cast<DWORD>(std::size(buffer))) == 0) {
        return path;
    }
    return buffer;
}

}  // namespace

std::wstring recentFoldersPath() {
    const std::wstring appData = expand(L"%APPDATA%");
    if (!appData.empty() && appData != L"%APPDATA%") {
        return appData + L"\\NightCode\\recent.json";
    }
    wchar_t module[MAX_PATH]{};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    std::wstring directory = module;
    const size_t slash = directory.find_last_of(L"\\/");
    if (slash != std::wstring::npos) directory.resize(slash);
    return directory + L"\\recent.json";
}

static std::wstring recentFilesPath() {
    const auto folders = recentFoldersPath();
    return folders.substr(0, folders.find_last_of(L"\\/") + 1) + L"recent-files.txt";
}

static std::vector<std::wstring> readRecent(const std::wstring &source) {
    std::vector<std::wstring> cache;
    HANDLE file = CreateFileW(source.c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return cache;

    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    if (size.QuadPart <= 0 || size.QuadPart > 64 * 1024) {
        CloseHandle(file);
        return cache;
    }
    std::string text(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &read, nullptr);
    CloseHandle(file);
    text.resize(read);

    // One path per line, UTF-8. Newlines cannot appear in a Windows path.
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) {
            const int needed =
                MultiByteToWideChar(CP_UTF8, 0, line.c_str(), static_cast<int>(line.size()),
                                    nullptr, 0);
            std::wstring wide(static_cast<size_t>(needed), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, line.c_str(), static_cast<int>(line.size()),
                                wide.data(), needed);
            cache.push_back(std::move(wide));
        }
        if (end == text.size()) break;
        start = end + 1;
    }
    return cache;
}

std::vector<std::wstring> loadRecentFolders() { return readRecent(recentFoldersPath()); }
std::vector<std::wstring> loadRecentFiles() { return readRecent(recentFilesPath()); }

static void writeRecent(const std::wstring &target, const std::vector<std::wstring> &cache) {
    std::string text;
    for (const std::wstring &item : cache) {
        const int needed =
            WideCharToMultiByte(CP_UTF8, 0, item.c_str(), static_cast<int>(item.size()),
                                nullptr, 0, nullptr, nullptr);
        std::string utf8(static_cast<size_t>(needed), '\0');
        WideCharToMultiByte(CP_UTF8, 0, item.c_str(), static_cast<int>(item.size()), utf8.data(),
                            needed, nullptr, nullptr);
        text += utf8;
        text.push_back('\n');
    }

    const size_t slash = target.find_last_of(L'\\');
    if (slash != std::wstring::npos) CreateDirectoryW(target.substr(0, slash).c_str(), nullptr);
    HANDLE file = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    CloseHandle(file);
}

static void remember(const std::wstring &target, const std::wstring &path) {
    if (path.empty()) return;
    auto cache = readRecent(target);
    if (!cache.empty() && cache.front() == path) return;
    cache.erase(std::remove_if(cache.begin(), cache.end(),
                               [&](const std::wstring &item) { return samePath(item, path); }),
                cache.end());
    cache.insert(cache.begin(), path);
    // VS Code keeps a bounded recent list; 20 matches the "recently opened" view.
    if (cache.size() > 20) cache.resize(20);
    writeRecent(target, cache);
}

void rememberRecentFolder(const std::wstring &path) { remember(recentFoldersPath(), path); }
void rememberRecentFile(const std::wstring &path) { remember(recentFilesPath(), path); }

void removeRecentFolder(const std::wstring &path) {
    if (path.empty()) return;
    auto cache = readRecent(recentFoldersPath());
    const size_t before = cache.size();
    cache.erase(std::remove_if(cache.begin(), cache.end(),
                               [&](const std::wstring &item) { return samePath(item, path); }),
                cache.end());
    if (cache.size() != before) writeRecent(recentFoldersPath(), cache);
}

RecentLabel splitRecentLabel(const std::wstring &fullPath) {
    RecentLabel label;
    std::wstring path = fullPath;
    // Trailing separators belong to the directory, not the name.
    while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/')) path.pop_back();
    const size_t sep = path.find_last_of(L"\\/");
    if (sep == std::wstring::npos) {
        label.name = path;
        return label;
    }
    // A folder directly under a drive root keeps the root separator as its parent
    // ("D:\foo" -> "foo" + "D:\"), matching path.dirname.
    const std::wstring prefix = path.substr(0, sep);
    label.name = path.substr(sep + 1);
    label.parentPath = prefix;
    if (prefix.size() == 2 && prefix[1] == L':') {
        label.parentPath = prefix + L"\\";
    } else if (prefix.size() == 1 && (prefix[0] == L'\\' || prefix[0] == L'/')) {
        label.parentPath = prefix;
    }
    if (label.name.empty()) {
        label.name = path;
        label.parentPath.clear();
    }
    return label;
}

std::vector<std::wstring> welcomeRecentFolders(const std::wstring &currentWorkspace) {
    std::vector<std::wstring> result;
    for (const std::wstring &folder : loadRecentFolders()) {
        if (!currentWorkspace.empty() && samePath(folder, currentWorkspace)) continue;
        if (folder.empty()) continue;
        result.push_back(folder);
    }
    return result;
}

std::vector<WelcomeEntry> welcomeStartEntries(bool hasWorkspace) {
    // gettingStartedContent.ts startEntries (1.104/1.148). The `when` clauses are
    // platform/extension based (New File always, Open File `isWeb || !isMac`,
    // Open Folder `!isWeb && !isMac`, Clone `config.git.enabled && !git.missing`,
    // Connect `!isWeb`), not workspace based, so the list is the same whether or
    // not a folder is open. "Open Recent" is not a Start row: VS Code keeps it in
    // the Recent section.
    (void)hasWorkspace;
    std::vector<WelcomeEntry> entries;
    entries.push_back(makeEntry(Str::WelcomeNewFileTitle, Str::WelcomeNewFileDescription,
                                WelcomeAction::NewFile, "file-add", L""));
    entries.push_back(makeEntry(Str::WelcomeOpenFileTitle, Str::WelcomeOpenFileDescription,
                                WelcomeAction::OpenFile, "go-to-file", L"Ctrl+O"));
    entries.push_back(makeEntry(Str::WelcomeOpenFolderTitle, Str::WelcomeOpenFolderDescription,
                                WelcomeAction::OpenFolder, "folder-opened", L"Ctrl+K Ctrl+O"));
    entries.push_back(makeEntry(Str::WelcomeCloneRepoTitle, Str::WelcomeCloneRepoDescription,
                                WelcomeAction::CloneRepository, "source-control", L""));
    entries.push_back(makeEntry(Str::WelcomeConnectTitle, Str::WelcomeConnectDescription,
                                WelcomeAction::ConnectTo, "remote", L""));
    return entries;
}

WelcomeRecentEmpty welcomeRecentEmptyText() {
    WelcomeRecentEmpty text;
    text.prefix = T(Str::WelcomeRecentEmptyPrefix);
    text.link = T(Str::WelcomeRecentEmptyLink);
    text.suffix = T(Str::WelcomeRecentEmptySuffix);
    return text;
}

std::vector<EmptyGroupRow> emptyGroupRows(bool emptyWindow, int randomPick) {
    // editorGroupWatermark.ts: the block is capped at 5 rows and every row is
    // filtered by CommandsRegistry + lookupKeybinding, so this is the filtered
    // result for a Windows desktop build.
    std::vector<EmptyGroupRow> rows;
    rows.push_back({T(Str::EmptyShowAllCommands), L"Ctrl+Shift+P"});
    if (emptyWindow) {
        // emptyWindowEntries: showCommands, openFile, openFolder, openRecent,
        // openChat (macOS adds openFileOrFolder/newUntitledFile instead).
        rows.push_back({T(Str::EmptyOpenFile), L"Ctrl+O"});
        rows.push_back({T(Str::EmptyOpenFolder), L"Ctrl+K Ctrl+O"});
        rows.push_back({T(Str::EmptyOpenRecent), L"Ctrl+R"});
        rows.push_back({T(Str::ChatSessionOpen), L"Ctrl+Alt+I"});
    } else {
        // workspaceEntries (showCommands, gotoFile, openChat) plus
        // randomWorkspaceEntries shuffled and sliced to 5 - 3 = 2 rows. The pool
        // is findInFiles, startDebugging, toggleTerminal, openSettings; this build
        // has no debugger command, so startDebugging is filtered out (no command
        // registered) and the pick is two of the remaining three. randomPick
        // rotates which two, so the rows stay stable for a given launch.
        rows.push_back({T(Str::EmptyGoToFile), L"Ctrl+P"});
        rows.push_back({T(Str::ChatSessionOpen), L"Ctrl+Alt+I"});
        const EmptyGroupRow randomRows[] = {
            {T(Str::EmptyFindInFiles), L"Ctrl+Shift+F"},
            {T(Str::EmptyToggleTerminal), L"Ctrl+`"},
            {T(Str::EmptyOpenSettings), L"Ctrl+,"},
        };
        const int count = static_cast<int>(std::size(randomRows));
        int start = randomPick % count;
        if (start < 0) start += count;
        for (int offset = 0; offset < 2 && offset < count; ++offset) {
            rows.push_back(randomRows[(start + offset) % count]);
        }
    }
    if (rows.size() > 5) rows.resize(5);
    return rows;
}

}  // namespace nc
