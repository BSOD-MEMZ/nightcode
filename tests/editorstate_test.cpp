#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <string>

#include "editorstate.hpp"

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        ++failures;
        std::printf("FAIL %s\n", what);
    } else {
        std::printf("ok   %s\n", what);
    }
}

}  // namespace

int main() {
    nc::EditorSessionState state;
    state.version = 1;
    state.splitRatio = 0.375;
    state.activeGroup = 1;
    state.searchHistory = {L"alpha", L"beta"};
    state.replaceHistory = {L"gamma"};
    state.includeHistory = {L"*.cpp"};
    state.excludeHistory = {L"build/**"};
    state.groups.resize(2);

    nc::EditorSessionTab cpp;
    cpp.path = L"D:\\work\\src\\main.cpp";
    cpp.title = L"main.cpp";
    cpp.mode = 0;
    cpp.language = 3;
    cpp.languagePinned = true;
    cpp.encoding = 1;
    cpp.eol = 1;
    cpp.tabSize = 2;
    cpp.insertSpaces = false;
    cpp.pinned = true;
    cpp.preview = false;
    cpp.dirty = true;
    cpp.caret = 1234;
    cpp.anchor = 1200;
    cpp.firstVisibleLine = 77;
    cpp.xOffset = 19;
    cpp.foldedLines = {4, 9, 15};
    cpp.content = "int main() {\r\n\treturn 0;\r\n}\r\n";
    state.groups[0].tabs.push_back(cpp);

    nc::EditorSessionTab markdown;
    markdown.path = L"D:\\work\\README.md";
    markdown.title = L"README.md";
    markdown.mode = 2;
    markdown.language = 20;
    markdown.tabSize = 4;
    markdown.insertSpaces = true;
    markdown.preview = true;
    markdown.caret = 8;
    markdown.anchor = 8;
    markdown.foldedLines = {0};
    state.groups[0].active = 0;

    nc::EditorSessionTab untitled;
    untitled.title = L"Untitled-1";
    untitled.searchEditor = true;
    untitled.dirty = true;
    untitled.content = "hello\r\nworld";
    untitled.caret = 5;
    untitled.anchor = 2;
    state.groups[1].tabs = {markdown, untitled};
    state.groups[1].active = 1;

    const std::string json = nc::serializeEditorSession(state);
    nc::EditorSessionState parsed;
    std::string error;
    check(nc::parseEditorSession(json, parsed, &error), "session parses");
    check(parsed.version == 1, "version round trips");
    check(parsed.groups.size() == 2, "groups round trip");
    check(parsed.splitRatio == 0.375, "split ratio round trips");
    check(parsed.activeGroup == 1, "active group round trips");
    check(parsed.groups[0].active == 0, "group active index round trips");
    const nc::EditorSessionTab &round = parsed.groups[0].tabs[0];
    check(round.path == cpp.path, "path round trips");
    check(round.title == cpp.title, "title round trips");
    check(round.language == 3 && round.languagePinned, "language and pin round trip");
    check(round.encoding == 1 && round.eol == 1, "encoding and EOL round trip");
    check(round.tabSize == 2 && !round.insertSpaces, "indentation round trips");
    check(round.pinned, "pinned round trips");
    check(round.dirty, "dirty round trips");
    check(round.caret == 1234 && round.anchor == 1200, "selection round trips");
    check(round.firstVisibleLine == 77 && round.xOffset == 19, "scroll round trips");
    check(round.foldedLines.size() == 3 && round.foldedLines[1] == 9, "folds round trip");
    check(round.content == cpp.content, "dirty content round trips");
    check(parsed.groups[1].tabs[0].mode == 2 && parsed.groups[1].tabs[0].preview,
          "markdown mode and preview round trip");
    check(parsed.groups[1].tabs[1].path.empty() && parsed.groups[1].tabs[1].dirty,
          "untitled tab round trips");
    check(parsed.groups[1].tabs[1].content == "hello\r\nworld", "untitled content round trips");
    check(parsed.groups[1].tabs[1].searchEditor, "search editor marker round trips");
    check(parsed.groups[1].active == 1, "group active index round trips");
    check(parsed.searchHistory.size() == 2 && parsed.searchHistory[1] == L"beta",
          "search history round trips");
    check(parsed.replaceHistory.size() == 1 && parsed.replaceHistory[0] == L"gamma",
          "replace history round trips");
    check(parsed.includeHistory.size() == 1 && parsed.includeHistory[0] == L"*.cpp",
          "include history round trips");
    check(parsed.excludeHistory.size() == 1 && parsed.excludeHistory[0] == L"build/**",
          "exclude history round trips");

    // Case-only differences address the same workspace session; different
    // directories do not. This mirrors VS Code's per-folder workspace storage.
    check(nc::editorSessionKey(L"D:\\Work\\Project") == nc::editorSessionKey(L"d:/work/project/"),
          "workspace key is case/separator insensitive");
    check(nc::editorSessionKey(L"D:\\work\\a") != nc::editorSessionKey(L"D:\\work\\b"),
          "different workspaces have different keys");
    check(nc::editorSessionKey(L"") == L"empty", "empty workspace key");

    // A partial/older file keeps defaults instead of rejecting the whole session.
    nc::EditorSessionState partial;
    check(nc::parseEditorSession(
              "{\"version\":1,\"groups\":[{\"active\":0,\"tabs\":[{\"path\":\"a.txt\"}]}]}",
              partial),
          "partial session parses");
    check(partial.groups.size() == 1 && partial.groups[0].tabs[0].tabSize == 4 &&
              partial.groups[0].tabs[0].insertSpaces,
          "partial session keeps defaults");
    check(partial.searchHistory.empty(), "partial session starts with empty history");
    check(!nc::parseEditorSession("not json", partial), "invalid JSON is rejected");
    check(!nc::parseEditorSession("{\"version\":99}", partial),
          "unsupported version is rejected");

    // File round trip (the real save path).
    const std::filesystem::path temp = std::filesystem::temp_directory_path() /
                                       L"nightcode-editorstate-test.json";
    std::string fileError;
    check(nc::saveEditorSessionFile(temp.wstring(), state, &fileError), "session file saves");
    nc::EditorSessionState loaded;
    check(nc::loadEditorSessionFile(temp.wstring(), loaded, &fileError), "session file loads");
    check(loaded.groups.size() == 2 && loaded.groups[1].tabs.size() == 2,
          "session file round trips");
    std::error_code ec;
    std::filesystem::remove(temp, ec);

    if (failures == 0) {
        std::printf("editorstate: all checks passed\n");
        return 0;
    }
    std::printf("editorstate: %d checks failed\n", failures);
    return 1;
}
