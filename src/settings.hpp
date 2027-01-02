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

#include "context.hpp"
#include "i18n.hpp"

namespace nc {

enum class AutoSaveMode { Off, AfterDelay, OnFocusChange, OnWindowChange };
enum class SaveConflictResolution { AskUser, OverwriteFileOnDisk };
enum class RenderWhitespace { None, Boundary, Selection, Trailing, All };

struct EditorSettings {
    // files.contribution.ts:190-205: both are language-overridable.
    std::string encoding = "utf8";
    bool autoGuessEncoding = false;
    // editor.fontFamily. Default is EDITOR_FONT_DEFAULTS.fontFamily for Windows
    // (editorOptions.ts:5599): 'Consolas, \'Courier New\', monospace'. The value
    // is a CSS-style family list; Scintilla takes one name, so the shell applies
    // the first non-generic family (see applySettingsToTheme).
    std::string fontFamily = "Consolas, 'Courier New', monospace";
    int fontSize = 14;                  // editor.fontSize
    // editor.wordWrap: off | on | wordWrapColumn | bounded. Scintilla can only
    // wrap at the viewport, so wordWrapColumn/bounded behave like "on" (VS Code
    // itself wraps both at the viewport when the column is never reached).
    std::string wordWrap = "off";
    int tabSize = 4;                    // editor.tabSize
    bool insertSpaces = true;           // editor.insertSpaces
    bool detectIndentation = true;       // editor.detectIndentation
    bool trimAutoWhitespace = true;     // editor.trimAutoWhitespace
    bool trimTrailingWhitespace = false;  // editor.trimTrailingWhitespace
    bool insertFinalNewline = false;     // editor.insertFinalNewline
    bool trimFinalNewlines = false;      // editor.trimFinalNewlines
    bool formatOnSave = false;          // editor.formatOnSave
    bool formatOnType = false;          // editor.formatOnType
    bool suggestPreview = false;        // editor.suggest.preview (default false)
    bool renderWhitespace = false;      // editor.renderWhitespace != "none" (coarse)
    RenderWhitespace renderWhitespaceMode = RenderWhitespace::Selection;
    bool folding = true;                // editor.folding
    bool indentationFolding = false;    // editor.foldingStrategy: auto | indentation
    bool foldingHighlight = true;       // editor.foldingHighlight
    // editor.showFoldingControls: always | never | mouseover. mouseover shows
    // the chevrons of expanded fold headers only while the mouse is over the
    // gutter; folded (collapsed) lines always keep theirs, like folding.ts.
    std::string showFoldingControls = "mouseover";
    // editor.guides.indentation
    bool guidesIndentation = true;
    // editor.bracketPairColorization.enabled: brackets are coloured by nesting
    // depth with editorBracketHighlight.foreground1..6.
    bool bracketPairColorization = true;
    // editor.smoothScrolling. Animates wheel/touch scrolling; with the D2D
    // renderer the animation moves in whole pixels, with GDI it stays
    // line-quantised (Scintilla's GDI pipeline cannot shift text by a
    // fraction of a line).
    bool smoothScrolling = false;
    // editor.minimap.*. VS Code defaults (editorOptions.ts minimap registration):
    // enabled true, renderCharacters true, size 'proportional', showSlider
    // 'mouseover'. `minimapSize` is proportional | fill | fit; `minimapShowSlider`
    // is mouseover | always. The minimap context menu writes the same keys.
    bool minimapEnabled = true;               // editor.minimap.enabled
    bool minimapRenderCharacters = true;      // editor.minimap.renderCharacters
    std::string minimapSize = "proportional"; // editor.minimap.size
    std::string minimapShowSlider = "mouseover";  // editor.minimap.showSlider
};

struct Settings {
    EditorSettings editor;
    AutoSaveMode autoSave = AutoSaveMode::Off;            // files.autoSave
    int autoSaveDelay = 1000;                             // files.autoSaveDelay
    SaveConflictResolution saveConflictResolution = SaveConflictResolution::AskUser;
    // workbench.colorTheme. VS Code stores the theme's label here; NightCode
    // accepts either the label or the theme file's base name.
    std::string colorTheme = "Default Dark+";
    // nightcode.useDirectWrite. NightCode-specific: use DirectWrite/Direct2D
    // for the shell and editor text instead of the lower-memory GDI pipeline.
    bool useDirectWrite = false;
    // terminal.integrated.defaultProfile.windows. Empty means automatic:
    // PowerShell 7, then Windows PowerShell, then Command Prompt, then Git Bash.
    std::string terminalDefaultProfile;
    // terminal.integrated.shellIntegration.enabled. PowerShell scripts emit
    // OSC 633 markers for cwd/command tracking.
    bool terminalShellIntegration = true;
    // workbench.tree.indent / workbench.list.scrollbarSize / workbench.editor.tabSizing.
    int treeIndent = 8;
    int listScrollbarSize = 10;
    std::string tabSizing = "fit";
    // search.maxResults. VS Code registers type `number | null`, default 20000;
    // null means unlimited. -1 is the in-memory sentinel for null.
    int searchMaxResults = 20000;
    // `"[python]": { "editor.tabSize": 2 }` — only the keys present override.
    std::map<std::string, EditorSettings> languageOverrides;
    // Raw language-section keys, so an unknown key is kept and not lost on save.
    std::map<std::string, std::map<std::string, std::string>> languageRaw;
    // The complete JSON object as loaded. saveTo() starts from this and overlays
    // the keys this build owns, so settings NightCode does not understand (for
    // example the rest of a user's VS Code settings.json) survive a UI edit.
    std::string rawRoot;

    // Applies the `[languageId]` section, if any. Unset keys keep `editor`.
    EditorSettings forLanguage(const std::string &vscodeLanguageId) const;

    // Path resolution: APPDATA first, then <exe>\settings.json, then cwd.
    static std::wstring settingsPath();
    // Workspace-scoped settings file: <workspace>\.vscode\settings.json.
    static std::wstring workspaceSettingsPath(const std::wstring &workspaceDir);
    // Loads from settingsPath(). Missing file is not an error. Returns false and
    // sets `error` only when the file exists and cannot be parsed.
    bool load(std::string *error = nullptr);
    bool loadFrom(const std::wstring &path, std::string *error = nullptr);
    // Overlays recognized settings from a workspace JSONC file onto `*this`
    // without touching `rawRoot`, so User saveTo() never leaks workspace overrides.
    bool applyOverlayFrom(const std::wstring &path, std::string *error = nullptr);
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

// ---------------------------------------------------------------- key access
//
// The Settings editor is driven by these two functions so the UI can only ever
// show a setting NightCode actually honours: `settingKeys()` is the complete list
// of what this editor understands, and `settingGet`/`settingSet` translate the
// dotted key to the struct field. Adding a row to the editor means adding it
// here, which is also what the settings.json writer already handles.

// One editable setting, as the editor needs it.
struct SettingDescriptor {
    std::string key;                // "editor.tabSize", exactly VS Code's key
    int type = 0;                   // SettingValueType
    Str label;                      // string-table id: "Tab Size"
    Str description;                // string-table id: the row's help text
    std::vector<std::wstring> choices;   // Enum only, the labels
    std::vector<std::string> values;     // Enum only, the stored values
    std::string category;           // TOC top level, e.g. "Text Editor"
    std::string subcategory;        // TOC child, e.g. "Font"; empty for none
};

enum SettingValueType { SettingBoolean = 0, SettingText = 1, SettingNumber = 2, SettingEnum = 3 };

// The settings this build exposes, in VS Code's own TOC order.
const std::vector<SettingDescriptor> &settingDescriptors();

// Reads the current value of `key` as the string the editor stores (a JSON
// scalar). Returns false when the key is unknown.
bool settingGet(const Settings &settings, const std::string &key, std::string *value);
// Applies `value` to `settings`. Returns false when the key is unknown or the
// value cannot be parsed for that key's type.
bool settingSet(Settings *settings, const std::string &key, const std::string &value);
// The default value of `key`, for the "modified" comparison.
bool settingDefault(const std::string &key, std::string *value);
// True when the current value differs from the default, i.e. the row shows the
// 2 px modified rail (settingsEditorColorRegistry.ts modifiedItemIndicator).
bool settingModified(const Settings &settings, const std::string &key);

// The process-wide compaction policy the Settings editor edits and the KanadeAI
// backend reads. Defaults are dsh-compaction-basic's (thresholdRatio 0.8,
// headroomTokens 65536, retainRatio 0.16, auto true).
CompactPolicy aiCompactPolicy();
void setAiCompactPolicy(const CompactPolicy &policy);

}  // namespace nc
