// NightCode - editor session restore model.
//
// VS Code persists the open editors (per group), each editor's view state
// (cursor/anchor, scroll, folded ranges) and the editor layout under the
// workspace's storage. NightCode cannot use VS Code's IndexedDB, so the same
// information is written as JSON under
//   %APPDATA%\NightCode\workspaceState\workspace-<hash>.json
// (with the usual AppData -> LocalAppData -> profile -> exe fallback).
//
// The model is Win32-free so the JSON round trip and the workspace key can be
// unit tested (tests/editorstate_test.cpp). `dirty` tabs keep their buffer text
// in the same file; on the next start that text is restored and the tab stays
// dirty instead of silently loading the stale bytes from disk.
#pragma once

#include <string>
#include <vector>

namespace nc {

struct EditorSessionTab {
    std::wstring path;        // empty for an untitled buffer
    std::wstring title;
    int mode = 0;             // EditorMode from main.cpp (0 text, 1/2 Markdown, 3/4 viewers)
    int language = -1;        // LanguageId, -1 = infer from the path
    bool languagePinned = false;
    int encoding = 0;
    int eol = 0;
    int tabSize = 4;
    bool insertSpaces = true;
    bool pinned = false;
    bool preview = false;     // VS Code preview tab (italic label, replaced on single click)
    // Search Editor tab (search.action.openInEditor): its title/body are the
    // Search Editor, not an ordinary untitled buffer. Restore the marker so the
    // reopened tab keeps result-line navigation.
    bool searchEditor = false;
    bool dirty = false;
    long long caret = 0;
    long long anchor = 0;
    long long firstVisibleLine = 0;
    int xOffset = 0;
    std::vector<int> foldedLines;  // header line numbers that were contracted
    std::string content;           // UTF-8, only stored for dirty / untitled buffers
};

struct EditorSessionGroup {
    std::vector<EditorSessionTab> tabs;
    int active = -1;  // index into tabs, -1 = empty group
};

struct EditorSessionState {
    int version = 1;
    double splitRatio = 0.5;
    int activeGroup = 0;
    std::vector<EditorSessionGroup> groups;
    // Search view history (searchHistoryService.ts). VS Code keeps these four
    // lists in the workspace storage, next to the editor layout restored here.
    std::vector<std::wstring> searchHistory;
    std::vector<std::wstring> replaceHistory;
    std::vector<std::wstring> includeHistory;
    std::vector<std::wstring> excludeHistory;
};

// Serialises every field above. Strings are UTF-8 JSON strings; `content` is
// escaped by the JSON writer, so arbitrary text (including NUL-free binary-ish
// content) round-trips.
std::string serializeEditorSession(const EditorSessionState &state);

// Parses the JSON written by serializeEditorSession(). Returns false and sets
// `error` (UTF-8) when the top-level shape is not a session. Missing fields use
// the defaults above, so older/partial files still restore what they contain.
bool parseEditorSession(const std::string &json, EditorSessionState &out,
                        std::string *error = nullptr);

// Stable FNV-1a hash of the normalised workspace root: lower case, forward
// slashes, no trailing slash. The empty root (no folder open) uses "empty".
// Tests pin that case-only path differences address the same session.
std::wstring editorSessionKey(const std::wstring &workspaceRoot);

// Directory used for workspace-state files. `NIGHTCODE_SESSION_DIR` overrides
// it (probes write into build\), then the AppData/LocalAppData/profile/exe
// candidates, mirroring ChatSessionStore::directory().
const std::wstring &editorSessionDirectory();
std::wstring editorSessionPath(const std::wstring &workspaceRoot);

bool saveEditorSessionFile(const std::wstring &path, const EditorSessionState &state,
                           std::string *error = nullptr);
bool loadEditorSessionFile(const std::wstring &path, EditorSessionState &out,
                           std::string *error = nullptr);

}  // namespace nc
