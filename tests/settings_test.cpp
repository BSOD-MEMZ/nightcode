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
    check(!defaults.useDirectWrite, "default nightcode.useDirectWrite is false (GDI)");
    check(defaults.searchMaxResults == 20000, "default search.maxResults is 20000");

    wchar_t directory[MAX_PATH]{};
    GetTempPathW(MAX_PATH, directory);
    const std::wstring path = std::wstring(directory) + L"nightcode-settings-test.json";
    const std::string json = R"({
        // a comment, like VS Code's JSONC
        "editor": { "tabSize": 2, "insertSpaces": false, "folding": false },
        "files": { "autoSave": "afterDelay", "autoSaveDelay": 250, "encoding": "gbk" },
        "nightcode.useDirectWrite": true,
        "search.maxResults": 12345,
        "[python]": { "editor.tabSize": 8, "editor.insertFinalNewline": true,
                      "files.encoding": "utf8", "files.autoGuessEncoding": true }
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
    check(settings.useDirectWrite, "nightcode.useDirectWrite parsed");
    check(settings.searchMaxResults == 12345, "search.maxResults parsed");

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
    check(reloaded.useDirectWrite, "round trip keeps nightcode.useDirectWrite");
    check(reloaded.forLanguage("python").tabSize == 8, "round trip keeps [python] override");
    check(defaults.editor.encoding == "utf8" && !defaults.editor.autoGuessEncoding, "encoding defaults");
    check(reloaded.forLanguage("python").encoding == "utf8" && reloaded.forLanguage("python").autoGuessEncoding,
          "language-specific encoding and guessing survive save");
    check(reloaded.forLanguage("cpp").encoding == "gbk" && !reloaded.forLanguage("cpp").autoGuessEncoding,
          "other languages keep the global encoding");

    {
        const std::string flat = R"({"editor":{"tabSize":2},"editor.tabSize":7,"files.encoding":"utf32le","files.autoGuessEncoding":true})";
        HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD written = 0;
        WriteFile(h, flat.data(), static_cast<DWORD>(flat.size()), &written, nullptr);
        CloseHandle(h);
        nc::Settings flatSettings;
        check(flatSettings.loadFrom(path) && flatSettings.editor.tabSize == 7 && flatSettings.editor.autoGuessEncoding &&
              flatSettings.editor.encoding == "utf32le", "VS Code dotted settings override legacy nested keys");
        flatSettings.editor.tabSize = 6;
        nc::Settings roundTrip;
        check(flatSettings.saveTo(path) && roundTrip.loadFrom(path) && roundTrip.editor.tabSize == 6,
              "editing a flat key does not leave a stale duplicate");
    }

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

    // Every row the editor exposes must be readable and have a default; those
    // are the two operations the settings tree uses. Keys that are not wired by
    // the shell must not be exposed (the Folding/Format-On-Type/tab-sizing class
    // of rows used to render but do nothing).
    {
        const char *const removed[] = {
            "editor.bracketPairColorization",  // the real key is .enabled
            "workbench.list.scrollbarSize",
            "workbench.editor.tabSizing", "files.saveConflictResolution",
        };
        for (const char *key : removed) {
            std::string ignored;
            check(!nc::settingGet(defaults, key, &ignored), "dead setting is not exposed");
        }
        nc::Settings formatting;
        check(nc::settingSet(&formatting, "editor.formatOnType", "true") && formatting.editor.formatOnType,
              "input formatting is opt-in");
        check(nc::settingSet(&formatting, "editor.foldingStrategy", "indentation") && formatting.editor.indentationFolding &&
              !nc::settingSet(&formatting, "editor.foldingStrategy", "bogus"), "folding strategy is an enum");
        check(nc::settingSet(&formatting, "nightcode.useDirectWrite", "true") &&
                  formatting.useDirectWrite &&
                  !nc::settingSet(&formatting, "nightcode.useDirectWrite", "sometimes"),
              "DirectWrite mode is a boolean");
        bool allPresent = true;
        for (const nc::SettingDescriptor &descriptor : nc::settingDescriptors()) {
            std::string value;
            std::string fallback;
            if (!nc::settingGet(defaults, descriptor.key, &value) ||
                !nc::settingDefault(descriptor.key, &fallback) ||
                std::wstring(nc::T(descriptor.label)).empty() ||
                std::wstring(nc::T(descriptor.description)).empty()) {
                allPresent = false;
                std::printf("FAIL: descriptor %s is incomplete\n", descriptor.key.c_str());
            }
        }
        check(allPresent, "every descriptor can be read and has a default");
        // files.* belongs to Text Editor / Files in VS Code's TOC, not Features.
        bool filesInTextEditor = false;
        for (const nc::SettingDescriptor &descriptor : nc::settingDescriptors()) {
            if (descriptor.key == "files.autoSave") {
                filesInTextEditor = descriptor.category == "Text Editor" &&
                                    descriptor.subcategory == "Files";
            }
        }
        check(filesInTextEditor, "files.autoSave is under Text Editor / Files");
        // The renderer switch is a NightCode feature, so the user finds it
        // under Workbench / Appearance next to the colour theme.
        bool rendererInWorkbench = false;
        for (const nc::SettingDescriptor &descriptor : nc::settingDescriptors()) {
            if (descriptor.key == "nightcode.useDirectWrite") {
                rendererInWorkbench = descriptor.category == "Workbench" &&
                                      descriptor.subcategory == "Appearance" &&
                                      descriptor.type == nc::SettingBoolean;
            }
        }
        check(rendererInWorkbench,
              "DirectWrite mode is a boolean under Workbench / Appearance");

        // Terminal profile + shell integration: automatic default (auto choice),
        // shell integration on, both in the Terminal TOC group.
        nc::Settings terminalSettings;
        std::string terminalValue;
        check(nc::settingGet(terminalSettings, "terminal.integrated.defaultProfile.windows",
                             &terminalValue) &&
                  terminalValue.empty(),
              "the default terminal profile starts as Automatic");
        check(nc::settingGet(terminalSettings, "terminal.integrated.shellIntegration.enabled",
                             &terminalValue) &&
                  terminalValue == "true",
              "shell integration starts enabled");
        check(nc::settingSet(&terminalSettings, "terminal.integrated.defaultProfile.windows",
                             "PowerShell 7") &&
                  nc::settingGet(terminalSettings,
                                 "terminal.integrated.defaultProfile.windows", &terminalValue) &&
                  terminalValue == "PowerShell 7",
              "the default terminal profile accepts a profile key");
        check(nc::settingSet(&terminalSettings, "terminal.integrated.shellIntegration.enabled",
                             "false") &&
                  !terminalSettings.terminalShellIntegration,
              "shell integration can be disabled");
        bool terminalDescriptor = false;
        for (const nc::SettingDescriptor &descriptor : nc::settingDescriptors()) {
            if (descriptor.key == "terminal.integrated.defaultProfile.windows") {
                terminalDescriptor = descriptor.category == "Terminal" &&
                                     descriptor.type == nc::SettingEnum;
            }
        }
        check(terminalDescriptor, "the terminal profile row is in the Terminal group");

        // search.maxResults: number, default 20000, null unlimited. This is the
        // one VS Code setting whose type is `number | null`, so the row must be
        // able to carry "null" through get/set and the JSON round trip.
        nc::Settings searchLimit;
        std::string searchValue;
        check(nc::settingGet(searchLimit, "search.maxResults", &searchValue) &&
                  searchValue == "20000",
              "search.maxResults defaults to 20000");
        check(nc::settingSet(&searchLimit, "search.maxResults", "null") &&
                  searchLimit.searchMaxResults == -1 &&
                  nc::settingGet(searchLimit, "search.maxResults", &searchValue) &&
                  searchValue == "null",
              "search.maxResults accepts null for unlimited");
        check(nc::settingSet(&searchLimit, "search.maxResults", "750") &&
                  searchLimit.searchMaxResults == 750 &&
                  !nc::settingSet(&searchLimit, "search.maxResults", "-1") &&
                  !nc::settingSet(&searchLimit, "search.maxResults", "lots"),
              "search.maxResults accepts non-negative integers only");
        searchLimit.searchMaxResults = -1;
        check(searchLimit.saveTo(path), "settings with unlimited search results save");
        nc::Settings searchReload;
        check(searchReload.loadFrom(path, &error) &&
                  searchReload.searchMaxResults == -1 &&
                  nc::settingGet(searchReload, "search.maxResults", &searchValue) &&
                  searchValue == "null",
              "null search.maxResults round-trips through JSON");
        bool searchDescriptor = false;
        for (const nc::SettingDescriptor &descriptor : nc::settingDescriptors()) {
            if (descriptor.key == "search.maxResults") {
                searchDescriptor = descriptor.category == "Features" &&
                                   descriptor.subcategory == "Search" &&
                                   descriptor.type == nc::SettingNumber;
            }
        }
        check(searchDescriptor, "the max results row is under Features / Search");

        // editor.fontFamily / editor.wordWrap (restored from VS Code's settings
        // model) plus the editor.minimap.* rows the minimap context menu writes.
        nc::Settings fontWrap;
        std::string fontValue;
        check(nc::settingGet(fontWrap, "editor.fontFamily", &fontValue) &&
                  fontValue == "Consolas, 'Courier New', monospace",
              "editor.fontFamily defaults to the Windows font stack");
        check(nc::settingSet(&fontWrap, "editor.fontFamily", "'Cascadia Code', monospace") &&
                  fontWrap.editor.fontFamily == "'Cascadia Code', monospace",
              "editor.fontFamily accepts a family list");
        check(!nc::settingSet(&fontWrap, "editor.fontFamily", ""),
              "an empty font family is rejected");
        check(nc::settingGet(fontWrap, "editor.wordWrap", &fontValue) && fontValue == "off",
              "editor.wordWrap defaults to off");
        check(nc::settingSet(&fontWrap, "editor.wordWrap", "bounded") &&
                  fontWrap.editor.wordWrap == "bounded" &&
                  !nc::settingSet(&fontWrap, "editor.wordWrap", "maybe"),
              "editor.wordWrap is the four-value enum");
        check(nc::settingGet(fontWrap, "editor.renderWhitespace", &fontValue) &&
                  fontValue == "selection" &&
                  nc::settingSet(&fontWrap, "editor.renderWhitespace", "all") &&
                  fontWrap.editor.renderWhitespaceMode == nc::RenderWhitespace::All &&
                  fontWrap.editor.renderWhitespace,
              "editor.renderWhitespace exposes the honoured modes");
        check(nc::settingGet(fontWrap, "editor.minimap.enabled", &fontValue) &&
                  fontValue == "true" &&
                  nc::settingSet(&fontWrap, "editor.minimap.enabled", "false") &&
                  !fontWrap.editor.minimapEnabled,
              "editor.minimap.enabled is a boolean");
        check(nc::settingSet(&fontWrap, "editor.minimap.size", "fill") &&
                  fontWrap.editor.minimapSize == "fill" &&
                  !nc::settingSet(&fontWrap, "editor.minimap.size", "huge"),
              "editor.minimap.size is the three-value enum");
        check(nc::settingSet(&fontWrap, "editor.minimap.showSlider", "always") &&
                  fontWrap.editor.minimapShowSlider == "always" &&
                  !nc::settingSet(&fontWrap, "editor.minimap.showSlider", "never"),
              "editor.minimap.showSlider is mouseover | always");
        bool minimapGroup = false;
        for (const nc::SettingDescriptor &descriptor : nc::settingDescriptors()) {
            if (descriptor.key == "editor.minimap.size") {
                minimapGroup = descriptor.category == "Text Editor" &&
                               descriptor.subcategory == "Minimap";
            }
        }
        check(minimapGroup, "the minimap rows are under Text Editor / Minimap");

        // The four rows wired up from parsed-only toggles. All defaults match
        // VS Code: foldingHighlight true, showFoldingControls mouseover,
        // trimAutoWhitespace true, bracketPairColorization.enabled true.
        nc::Settings wired;
        std::string wiredValue;
        check(nc::settingGet(wired, "editor.foldingHighlight", &wiredValue) &&
                  wiredValue == "true" &&
                  nc::settingSet(&wired, "editor.foldingHighlight", "false") &&
                  !wired.editor.foldingHighlight,
              "editor.foldingHighlight is a boolean defaulting to true");
        check(nc::settingGet(wired, "editor.showFoldingControls", &wiredValue) &&
                  wiredValue == "mouseover" &&
                  nc::settingSet(&wired, "editor.showFoldingControls", "always") &&
                  wired.editor.showFoldingControls == "always" &&
                  !nc::settingSet(&wired, "editor.showFoldingControls", "sometimes"),
              "editor.showFoldingControls is the three-value enum");
        check(nc::settingGet(wired, "editor.trimAutoWhitespace", &wiredValue) &&
                  wiredValue == "true" &&
                  nc::settingSet(&wired, "editor.trimAutoWhitespace", "false") &&
                  !wired.editor.trimAutoWhitespace,
              "editor.trimAutoWhitespace is a boolean defaulting to true");
        check(nc::settingGet(wired, "editor.bracketPairColorization.enabled", &wiredValue) &&
                  wiredValue == "true" &&
                  nc::settingSet(&wired, "editor.bracketPairColorization.enabled", "false") &&
                  !wired.editor.bracketPairColorization,
              "editor.bracketPairColorization.enabled is a boolean defaulting to true");
        // The old nested shape (VS Code's own file shape) still parses.
        check(nc::settingSet(&wired, "editor.showFoldingControls", "never") &&
                  wired.editor.showFoldingControls == "never",
              "showFoldingControls accepts the never mode");

        // The colour-theme row is an enum. A legacy file-base value still loads
        // and is normalised to the label VS Code shows in the dropdown.
        nc::Settings themeSettings;
        std::string themeValue;
        check(nc::settingSet(&themeSettings, "workbench.colorTheme", "dark_plus"),
              "legacy colour theme base name is accepted");
        check(nc::settingGet(themeSettings, "workbench.colorTheme", &themeValue) &&
                  themeValue == "Default Dark+",
              "colour theme base name normalises to its label");
    }

    // Unknown VS Code settings survive a Settings editor write. Before rawRoot
    // was kept, saving dropped every key NightCode did not describe.
    {
        const std::wstring mergePath = std::wstring(directory) + L"nightcode-settings-merge.json";
        {
            const std::string json = R"({
                "editor": { "tabSize": 2, "wordWrap": "on" },
                "ext.example": { "answer": 42, "list": [1, 2, 3] }
            })";
            HANDLE file = CreateFileW(mergePath.c_str(), GENERIC_WRITE, 0, nullptr,
                                      CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            DWORD written = 0;
            WriteFile(file, json.data(), static_cast<DWORD>(json.size()), &written, nullptr);
            CloseHandle(file);
        }
        nc::Settings merged;
        check(merged.loadFrom(mergePath, &error), "settings with unknown keys load");
        check(merged.editor.tabSize == 2, "known key loads beside unknown keys");
        check(nc::settingSet(&merged, "editor.formatOnSave", "true"),
              "known key can be written beside unknown keys");
        check(merged.saveTo(mergePath), "settings with unknown keys save");
        std::string saved;
        {
            HANDLE file = CreateFileW(mergePath.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
            LARGE_INTEGER size{};
            if (file != INVALID_HANDLE_VALUE && GetFileSizeEx(file, &size)) {
                saved.resize(static_cast<size_t>(size.QuadPart));
                DWORD read = 0;
                ReadFile(file, saved.data(), static_cast<DWORD>(saved.size()), &read, nullptr);
                saved.resize(read);
            }
            if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        }
        check(saved.find("\"wordWrap\"") != std::string::npos,
              "unknown editor.* setting survives save");
        check(saved.find("\"ext.example\"") != std::string::npos,
              "unknown top-level setting survives save");
        DeleteFileW(mergePath.c_str());
    }

    // Workspace .vscode/settings.json overlay overrides values without mutating rawRoot.
    {
        const std::wstring wsPath = nc::Settings::workspaceSettingsPath(L"C:\\repo\\app");
        check(wsPath == L"C:\\repo\\app\\.vscode\\settings.json", "workspaceSettingsPath appends .vscode/settings.json");
        const std::wstring wsPathSlash = nc::Settings::workspaceSettingsPath(L"C:\\repo\\app\\");
        check(wsPathSlash == L"C:\\repo\\app\\.vscode\\settings.json", "workspaceSettingsPath handles trailing slash");

        const std::wstring userPath = std::wstring(directory) + L"nightcode-user-ws-test.json";
        const std::wstring overlayPath = std::wstring(directory) + L"nightcode-overlay-ws-test.json";
        {
            const std::string userJson = R"({"editor.tabSize":4,"ext.userOnly":true})";
            HANDLE file = CreateFileW(userPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
            DWORD written = 0;
            WriteFile(file, userJson.data(), static_cast<DWORD>(userJson.size()), &written, nullptr);
            CloseHandle(file);
        }
        {
            const std::string overlayJson = R"({
                "editor.tabSize": 2,
                "editor.insertSpaces": false,
                "[python]": { "editor.tabSize": 8 },
                "ext.workspaceOnly": 123
            })";
            HANDLE file = CreateFileW(overlayPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
            DWORD written = 0;
            WriteFile(file, overlayJson.data(), static_cast<DWORD>(overlayJson.size()), &written, nullptr);
            CloseHandle(file);
        }
        nc::Settings ws;
        std::string wsErr;
        check(ws.loadFrom(userPath, &wsErr), "user settings load before workspace overlay");
        const std::string origRaw = ws.rawRoot;
        check(ws.applyOverlayFrom(overlayPath + L".missing", &wsErr), "missing workspace overlay succeeds");
        check(ws.applyOverlayFrom(overlayPath, &wsErr), "workspace overlay parses");
        check(ws.editor.tabSize == 2 && !ws.editor.insertSpaces, "workspace overlay overrides base editor settings");
        check(ws.forLanguage("python").tabSize == 8, "workspace overlay applies [language] override");
        check(ws.rawRoot == origRaw, "workspace overlay does not mutate rawRoot");

        // Verify Default Light+ normalization.
        nc::Settings lightTheme;
        std::string lightVal;
        check(nc::settingSet(&lightTheme, "workbench.colorTheme", "light_plus") &&
                  nc::settingGet(lightTheme, "workbench.colorTheme", &lightVal) &&
                  lightVal == "Default Light+",
              "light_plus normalises to Default Light+");

        DeleteFileW(userPath.c_str());
        DeleteFileW(overlayPath.c_str());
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
