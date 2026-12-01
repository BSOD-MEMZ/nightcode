// Settings model: defaults, parsing, per-language overrides, indentation guessing.
#include <cstdio>
#include <string>

#include <windows.h>

#include "settings.hpp"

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

}  // namespace

int main() {
    nc::Settings defaults;
    check(defaults.editor.tabSize == 4, "default tabSize is 4");
    check(defaults.editor.insertSpaces, "default insertSpaces is true");
    check(defaults.editor.detectIndentation, "default detectIndentation is true");
    check(!defaults.editor.trimTrailingWhitespace, "default trimTrailingWhitespace is false");
    check(!defaults.editor.insertFinalNewline, "default insertFinalNewline is false");
    check(defaults.editor.folding, "default folding is true");
    check(defaults.autoSave == nc::AutoSaveMode::Off, "default files.autoSave is off (desktop)");
    check(defaults.autoSaveDelay == 1000, "default files.autoSaveDelay is 1000");
    check(defaults.saveConflictResolution == nc::SaveConflictResolution::AskUser,
          "default saveConflictResolution is askUser");

    wchar_t directory[MAX_PATH]{};
    GetTempPathW(MAX_PATH, directory);
    const std::wstring path = std::wstring(directory) + L"nightcode-settings-test.json";
    const std::string json = R"({
        // a comment, like VS Code's JSONC
        "editor": { "tabSize": 2, "insertSpaces": false, "folding": false },
        "files": { "autoSave": "afterDelay", "autoSaveDelay": 250 },
        "[python]": { "editor.tabSize": 8, "editor.insertFinalNewline": true }
    })";
    {
        HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD written = 0;
        WriteFile(file, json.data(), static_cast<DWORD>(json.size()), &written, nullptr);
        CloseHandle(file);
    }

    nc::Settings settings;
    std::string error;
    check(settings.loadFrom(path, &error), "settings parse (with comments)");
    check(settings.editor.tabSize == 2, "editor.tabSize parsed");
    check(!settings.editor.insertSpaces, "editor.insertSpaces parsed");
    check(!settings.editor.folding, "editor.folding parsed");
    check(settings.autoSave == nc::AutoSaveMode::AfterDelay, "files.autoSave parsed");
    check(settings.autoSaveDelay == 250, "files.autoSaveDelay parsed");

    const nc::EditorSettings python = settings.forLanguage("python");
    check(python.tabSize == 8, "[python].editor.tabSize overrides");
    check(python.insertFinalNewline, "[python].editor.insertFinalNewline overrides");
    check(!python.insertSpaces, "[python] inherits insertSpaces when not overridden");
    const nc::EditorSettings cpp = settings.forLanguage("cpp");
    check(cpp.tabSize == 2, "unlisted language keeps the base tabSize");

    // Round trip: save then reload into a fresh instance.
    check(settings.saveTo(path), "settings save");
    nc::Settings reloaded;
    check(reloaded.loadFrom(path, &error), "saved settings re-parse");
    check(reloaded.editor.tabSize == 2, "round trip keeps editor.tabSize");
    check(reloaded.autoSave == nc::AutoSaveMode::AfterDelay, "round trip keeps files.autoSave");
    check(reloaded.forLanguage("python").tabSize == 8, "round trip keeps [python] override");

    // Missing file is not an error.
    nc::Settings missing;
    check(missing.loadFrom(path + L".nope"), "missing settings file is not an error");

    // VS Code's own JSON files are JSONC: trailing commas and comments are legal.
    // (The bundled themes use both, so a strict parser cannot read them.)
    {
        const std::wstring jsoncPath = std::wstring(directory) + L"nightcode-jsonc-test.json";
        const std::string jsonc = R"({
            "editor": { "tabSize": 3, },
            "files": { "autoSave": "off", },
        })";
        HANDLE file = CreateFileW(jsoncPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD written = 0;
        WriteFile(file, jsonc.data(), static_cast<DWORD>(jsonc.size()), &written, nullptr);
        CloseHandle(file);
        nc::Settings jsoncSettings;
        check(jsoncSettings.loadFrom(jsoncPath, &error), "JSONC trailing commas parse");
        check(jsoncSettings.editor.tabSize == 3, "JSONC value after a trailing comma is read");
        DeleteFileW(jsoncPath.c_str());
    }

    // Indentation guessing.
    int tabSize = 0;
    bool insertSpaces = false;
    check(nc::guessIndentation("def f():\n  return 1\n", 4, true, &tabSize, &insertSpaces),
          "guess: indented content is detected");
    check(insertSpaces && tabSize == 2, "guess: two-space file uses 2 spaces");
    check(nc::guessIndentation("if x:\n    return 1\n", 2, false, &tabSize, &insertSpaces),
          "guess: four-space content is detected");
    check(insertSpaces && tabSize == 4, "guess: four-space file uses 4 spaces");
    check(nc::guessIndentation("if x:\n\treturn 1\n\tpass\n", 4, true, &tabSize, &insertSpaces),
          "guess: tabbed content is detected");
    check(!insertSpaces, "guess: tabbed file uses tabs");
    check(!nc::guessIndentation("one line\n", 4, true, &tabSize, &insertSpaces) && tabSize == 4,
          "guess: no indentation keeps defaults");

    DeleteFileW(path.c_str());
    if (failures == 0) std::printf("all settings tests passed\n");
    return failures == 0 ? 0 : 1;
}
