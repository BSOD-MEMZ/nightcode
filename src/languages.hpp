// NightCode - language registry: file extension -> Lexilla lexer + style roles.
//
// VS Code is driven by language ids (TextMate grammars); NightCode is driven by
// Lexilla lexers (numeric style ids). This table is the single place where the
// two are joined: one entry per language, with the extensions that select it,
// the Lexilla lexer name, the keyword sets that lexer wants, and the function
// that maps *that lexer's* style ids onto the theme's TokenRole values.
//
// Adding a language is meant to be data, not plumbing:
//   1. add an enum value + table row below (extensions, lexer name, keywords),
//   2. add a roleForXxx() switch for its style ids (SciLexer.h has the names),
//   3. nothing else - openFile(), the status bar and the find-in-files filter
//      all read this table.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "theme.hpp"

namespace nc {

enum class LanguageId : unsigned char {
    PlainText,
    C,
    Cpp,
    CSharp,
    Java,
    JavaScript,
    TypeScript,
    Go,
    Python,
    Json,
    Markdown,
    Html,
    Xml,
    Css,
    Yaml,
    Shell,
    PowerShell,
    Batch,
    Sql,
    Rust,
    Toml,
    Ini,
    Diff,
    Makefile,
    CMake,
    Lua,
    Ruby,
    Perl,
    Php,
    Latex,
    Dart,
    Count
};

struct LanguageProperty {
    const char *name = nullptr;
    const char *value = nullptr;
};

struct LanguageDef {
    LanguageId id = LanguageId::PlainText;
    const char *vscodeId = "plaintext";  // VS Code language id (Seti icons, LSP)
    const wchar_t *display = L"Plain Text";
    const char *lexer = nullptr;  // Lexilla CreateLexer() name, null = plain text
    const char *const *extensions = nullptr;  // lower case, without the dot
    std::size_t extensionCount = 0;
    const char *const *fileNames = nullptr;  // exact names, e.g. CMakeLists.txt
    std::size_t fileNameCount = 0;
    const char *keywords[9]{};  // Lexilla keyword sets 0..8
    LanguageProperty properties[4]{};
    TokenRole (*roleForStyle)(int style) = nullptr;
    // Optional LSP server command line ("clangd", "pyright-langserver --stdio").
    // Resolved against PATH plus the npm global bin directories at runtime; when
    // it is null or missing, NightCode keeps the word/keyword completion.
    const char *lspCommand = nullptr;
    // Comment tokens. Built-in rows leave these null and the switches in
    // languages.cpp stay authoritative; extension rows set them.
    const char *lineComment = nullptr;
    const char *blockCommentOpen = nullptr;
    const char *blockCommentClose = nullptr;
};

const LanguageDef &language(LanguageId id);

// Selects a language the way VS Code does for the built-in associations this
// editor supports: exact file name first (Makefile, CMakeLists.txt), then the
// extension. Unknown files are PlainText, never "whatever lexer was last used".
LanguageId languageIdForPath(const std::wstring &path);
const LanguageDef &languageForPath(const std::wstring &path);

// Looks up a language by VS Code id ("python", "cpp", "plaintext"). Returns
// PlainText when the name is unknown.
LanguageId languageIdFromName(const std::string &name);

// Maps a style id from the language's Lexilla lexer to a theme token role.
TokenRole roleForStyle(LanguageId id, int style);

bool isCppLanguage(LanguageId id);

// Extra identifiers for completion when no language server is running: common
// standard-library types/functions (Java JDK, Python stdlib, ...). Space
// separated, may be null. This is API vocabulary, not semantic type information.
const char *languageExtraCompletionWords(LanguageId id);

const wchar_t *languageDisplayName(LanguageId id);

// Comment tokens for the editor's comment commands (Ctrl+/ and Shift+Alt+A), from
// VS Code's language configurations. Empty when the language has no such comment
// form (e.g. JSON has no comments; CSS has no line comment).
const char *lineCommentToken(LanguageId id);
const char *blockCommentOpen(LanguageId id);
const char *blockCommentClose(LanguageId id);

// Every extension the registry knows, as ".cpp" style (UTF-8) strings. Used by
// find in files so a new language is searchable without a second list.
std::vector<std::string> sourceFileExtensions();

// ---------------------------------------------------------------- extensions
//
// A language an installed extension contributes. It is data, with one hard
// boundary: `lexer` must name a Lexilla lexer that is already compiled into the
// editor (a new lexer needs C++, not JSON), and `role` names the built-in
// style-id -> TokenRole map to reuse (that map is a function pointer).
struct ExtensionLanguage {
    std::string vscodeId;
    std::string display;
    std::vector<std::string> extensions;
    std::vector<std::string> filenames;
    std::string lexer;
    std::string role;  // empty = the built-in language that uses the same lexer
    std::vector<std::string> keywords;  // sets 0..8, space separated
    std::vector<std::pair<std::string, std::string>> properties;
    std::string lineComment;
    std::string blockCommentOpen;
    std::string blockCommentClose;
    std::string lspCommand;
    std::string node;  // minimum Node.js major, for the Windows 7 note
};

// Registers one extension language and returns its dynamic id, or PlainText with
// `error` set. Built-in languages always win a collision, so the error says which
// one it hit rather than silently shadowing it.
LanguageId registerExtensionLanguage(const ExtensionLanguage &language, std::wstring *error);

// Drops every extension language (used by the tests and a settings reload).
void clearExtensionLanguages();

// The Node.js requirement the language declares, or an empty string.
const std::string &extensionLanguageNode(LanguageId id);

// How many extension languages are registered (index into the dynamic ids is
// Count + n, see LanguageId).
std::size_t extensionLanguageCount();

}  // namespace nc
