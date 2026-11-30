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

}  // namespace nc
