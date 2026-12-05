// NightCode - VS Code settings model
//
// Mirrors the subset of VS Code's configuration that NightCode can honour, with
// the same keys, the same defaults and the same per-language override shape
// (`"[python]": { "editor.tabSize": 4 }`). Values live in
// `%APPDATA%\NightCode\settings.json` (exe-dir and cwd fallbacks, like
// models.json) and are read at startup; the shell re-applies them when the file
// is saved from inside NightCode.
//
// Defaults are the VS Code 1.104 desktop values (files.autoSave is "off" on
// desktop, "afterDelay" only on web; files.autoSaveDelay is 1000 ms,
// files.saveConflictResolution is "askUser"; see
// src/vs/workbench/contrib/files/browser/files.contribution.ts). Editor
// defaults follow src/vs/editor/common/config/editorOptions.ts:
// EDITOR_MODEL_DEFAULTS (tabSize 4, insertSpaces true, detectIndentation
// true, trimAutoWhitespace true) and the registered editor.* options
// (trimTrailingWhitespace false, insertFinalNewline false, trimFinalNewlines
// false, formatOnSave false, folding true, foldingStrategy "auto",
// foldingHighlight true, showFoldingControls "mouseover", renderWhitespace
// "selection", guides.indentation true, bracketPairColorization "enabled").
#pragma once

#include <map>
#include <string>
#include <vector>

namespace nc {

enum class AutoSaveMode { Off, AfterDelay, OnFocusChange, OnWindowChange };
enum class SaveConflictResolution { AskUser, OverwriteFileOnDisk };
enum class RenderWhitespace { None, Boundary, Selection, Trailing, All };

struct EditorSettings {
    int tabSize = 4;                    // editor.tabSize
    bool insertSpaces = true;           // editor.insertSpaces
    bool detectIndentation = true;       // editor.detectIndentation
    bool trimAutoWhitespace = true;     // editor.trimAutoWhitespace (Scintilla: SCI_SETAUTOTAB?)
    bool trimTrailingWhitespace = false;  // editor.trimTrailingWhitespace
    bool insertFinalNewline = false;     // editor.insertFinalNewline
    bool trimFinalNewlines = false;      // editor.trimFinalNewlines
    bool formatOnSave = false;          // editor.formatOnSave
    bool formatOnType = false;          // editor.formatOnType
    bool suggestPreview = false;        // editor.suggest.preview (default false)
    bool renderWhitespace = false;      // editor.renderWhitespace != "none" (coarse)
    RenderWhitespace renderWhitespaceMode = RenderWhitespace::Selection;
    bool folding = true;                // editor.folding
    bool foldingHighlight = true;       // editor.foldingHighlight
    bool guidesIndentation = true;      // editor.guides.indentation
    bool bracketPairColorization = true;  // editor.bracketPairColorization.enabled
    bool showFoldingControlsOnHover = true;  // editor.showFoldingControls == "mouseover"
};

struct Settings {
    EditorSettings editor;
    AutoSaveMode autoSave = AutoSaveMode::Off;            // files.autoSave
    int autoSaveDelay = 1000;                             // files.autoSaveDelay
    SaveConflictResolution saveConflictResolution = SaveConflictResolution::AskUser;
    // workbench.colorTheme. VS Code stores the theme's label here; NightCode
    // accepts either the label or the theme file's base name.
    std::string colorTheme = "Default Dark+";
    // `"[python]": { "editor.tabSize": 2 }` — only the keys present override.
    std::map<std::string, EditorSettings> languageOverrides;
    // Raw language-section keys, so an unknown key is kept and not lost on save.
    std::map<std::string, std::map<std::string, std::string>> languageRaw;

    // Applies the `[languageId]` section, if any. Unset keys keep `editor`.
    EditorSettings forLanguage(const std::string &vscodeLanguageId) const;

    // Path resolution: APPDATA first, then <exe>\settings.json, then cwd.
    static std::wstring settingsPath();
    // Loads from settingsPath(). Missing file is not an error. Returns false and
    // sets `error` only when the file exists and cannot be parsed.
    bool load(std::string *error = nullptr);
    bool loadFrom(const std::wstring &path, std::string *error = nullptr);
    // Writes the current values as JSONC-free JSON. Returns false on I/O error.
    bool save() const;
    bool saveTo(const std::wstring &path) const;
};

// Guesses the indentation of `text` the way VS Code's guessIndentation does:
// look at the start of up to the first 1000 lines, count the indentation
// characters, and pick the smallest tab size (2..8) that divides every space
// run, or tabs when tabs win. Returns false when nothing was found (then the
// defaults apply).
bool guessIndentation(const std::string &text, int defaultTabSize, bool defaultInsertSpaces,
                       int *tabSize, bool *insertSpaces);

}  // namespace nc
