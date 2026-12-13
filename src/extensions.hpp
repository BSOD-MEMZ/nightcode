// NightCode - extension registry.
//
// Three contribution kinds are supported, and all three are **data**: a colour
// theme is a VS Code theme JSON, a language is a row in the language registry
// plus an LSP command, and a Kanade skill is a Markdown prompt fragment. None of
// them loads a DLL, so installing one cannot crash the editor or move its idle
// working set.
//
// The marketplace is a Git repository (BSOD-MEMZ/nightcode-plugin-index) holding
// a single `index.json`. Following ClassIsland's design, the index carries
// **pointers, not payloads**: every extension names a `path` inside the index
// repository and the client fetches each contributed file from there. That keeps
// the backend free: a static file and nothing else.
//
// Everything here except the store is pure and unit tested
// (tests/extensions_test.cpp).
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "json.hpp"

namespace nc {

// The manifest shape this client understands. An extension declaring a higher
// major version is refused with a reason instead of being half-loaded - the
// ClassIsland lesson: a missing `apiVersion` there made plugins vanish from its
// market with no error at all.
inline constexpr const char *kExtensionApiVersion = "1.0.0";

// One colour theme file inside an extension.
struct ThemeContribution {
    std::string label;    // the name `workbench.colorTheme` stores
    std::string uiTheme;  // "vs" | "vs-dark" | "hc-black" | "hc-light"
    std::string file;     // path relative to the extension folder
};

// One language: a file-name association plus the Lexilla lexer that colours it
// and the language server that answers for it.
struct LanguageContribution {
    std::string id;       // VS Code language id (Seti icons, LSP languageId)
    std::string display;  // shown in the language picker and the status bar
    std::vector<std::string> extensions;  // lower case, without the dot
    std::vector<std::string> filenames;   // exact names, compared lower case
    std::string lexer;    // Lexilla CreateLexer() name; must be one NightCode has
    // Which built-in style-id -> TokenRole map to reuse. Empty = the built-in
    // language that already uses this lexer. The map is a C++ function pointer, so
    // it cannot come from JSON - naming an existing one is the honest ceiling.
    std::string role;
    std::vector<std::string> keywords;  // Lexilla keyword sets 0..8, space separated
    std::vector<std::pair<std::string, std::string>> properties;
    std::string lineComment;
    std::string blockCommentOpen;
    std::string blockCommentClose;
    std::string lsp;   // command line, e.g. "gopls" or "pyright-langserver --stdio"
    std::string node;  // minimum Node.js major this server needs ("14", "18", ...)
};

// One Kanade skill: a Markdown fragment appended to the system prompt.
struct SkillContribution {
    std::string name;
    std::string description;
    std::string file;
};

struct Extension {
    std::string id;           // "publisher.name", the identity everywhere
    std::string displayName;
    std::string description;
    std::string version;
    std::string apiVersion;
    std::string author;
    // Directory of the manifest inside the index repository (`path` in index.json).
    // The client fetches each contributed file from `<rawRoot>/<sourcePath>/<file>`.
    std::string sourcePath;
    // Canonical JSON of the manifest. Written to `<folder>/extension.json` on
    // install so the installed copy is self-contained; the index is only the
    // "available" side of the story.
    std::string manifestJson;
    std::wstring folder;  // absolute install directory, empty for index-only rows
    bool installed = false;
    bool enabled = true;
    bool fromIndex = false;  // present in the fetched index
    // Non-empty when the manifest was refused or the extension cannot load.
    // Always shown in the view: a silently absent extension is indistinguishable
    // from one that was never published.
    std::wstring error;
    // Non-fatal problems (an unknown contribution key, a missing optional file).
    std::vector<std::wstring> notes;
    std::vector<ThemeContribution> themes;
    std::vector<LanguageContribution> languages;
    std::vector<SkillContribution> skills;

    bool contributesAnything() const;
};

// Parses one manifest object. Returns false and fills `error` for a missing
// required field, an unsupported apiVersion, or an unknown contribution key.
bool parseExtension(const Json &object, Extension *out, std::wstring *error);

// `index.json`: { "schemaVersion": 1, "rawRoot": "https://...", "extensions": [ … ] }
struct ExtensionIndex {
    int schemaVersion = 0;
    std::string rawRoot;
    std::vector<Extension> extensions;
    std::wstring error;
};

bool parseExtensionIndex(const std::string &text, ExtensionIndex *out);

// Resolves one contributed file's absolute path. Empty when `relative` is empty.
std::wstring contributionPath(const std::wstring &folder, const std::string &relative);

// The payload an extension needs on disk: the `file` of every theme and skill.
// languages carry their keywords inline, so they add no file.
std::vector<std::string> contributedFiles(const Extension &extension);

// Every theme the picker should list: each extension's contributions in
// installation order. The caller draws bundled themes first.
struct ThemeEntry {
    std::wstring label;
    std::wstring path;
    std::string uiTheme;
    bool fromExtension = false;
};
void appendExtensionThemes(const std::vector<Extension> &extensions,
                           std::vector<ThemeEntry> *out);

// The `# 技能` block appended to Kanade's system prompt. Empty when no enabled
// extension contributes a skill or none of the files can be read.
std::string skillsPrompt(const std::vector<Extension> &extensions);

// ---------------------------------------------------------------- on disk
//
// `<APPDATA>\NightCode\extensions\<publisher>.<name>\extension.json` plus the
// contributed files. Disable is a `.disabled` marker (like ClassIsland), so the
// toggle never has to rewrite a folder while the app is running.

std::wstring extensionRoot();
std::wstring extensionFolder(const std::string &id);

// Scans `root` (which defaults to extensionRoot()) and returns the installed
// extensions in directory order. A folder without a readable manifest is skipped.
std::vector<Extension> scanInstalledExtensions(const std::wstring &root, bool *ok = nullptr);

struct ExtensionFile {
    std::string relativePath;
    std::string bytes;
};

// Writes a manifest + payload into `<root>/<id>` and enables it. The folder is
// replaced atomically-ish: everything is written under `<id>.tmp` and then
// renamed, so an interrupted install cannot leave a half extension behind.
bool installExtension(const Extension &entry, const std::vector<ExtensionFile> &files,
                      const std::wstring &root, std::wstring *error);

bool removeExtension(const std::wstring &folder, std::wstring *error);

bool setExtensionEnabled(const std::wstring &folder, bool enabled, std::wstring *error);

bool extensionEnabled(const std::wstring &folder);

}  // namespace nc
