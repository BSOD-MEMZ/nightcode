// Standalone check for the language registry: extension/filename resolution,
// VS Code id lookup, and the per-lexer style -> TokenRole mapping.
#include <cstdio>
#include <string>
#include <vector>

#include "SciLexer.h"
#include "languages.hpp"

int main() {
    int failures = 0;
    auto check = [&](bool condition, const char *what) {
        if (!condition) {
            std::printf("FAIL %s\n", what);
            ++failures;
        }
    };

    // Extension resolution, including the exact file names that have no extension.
    check(nc::languageIdForPath(L"src\\main.cpp") == nc::LanguageId::Cpp, "cpp extension");
    check(nc::languageIdForPath(L"include/vector.h") == nc::LanguageId::Cpp, "h is C++");
    check(nc::languageIdForPath(L"app.py") == nc::LanguageId::Python, "py extension");
    check(nc::languageIdForPath(L"data.JSON") == nc::LanguageId::Json, "extension is case-insensitive");
    check(nc::languageIdForPath(L"Makefile") == nc::LanguageId::Makefile, "Makefile name");
    check(nc::languageIdForPath(L"build\\CMakeLists.txt") == nc::LanguageId::CMake,
          "CMakeLists.txt name");
    check(nc::languageIdForPath(L"Gemfile") == nc::LanguageId::Ruby, "Gemfile name");
    check(nc::languageIdForPath(L"notes.unknown") == nc::LanguageId::PlainText, "unknown is plain");
    check(nc::languageIdForPath(L"") == nc::LanguageId::PlainText, "empty path is plain");

    // Name lookup used by --language and by future settings persistence.
    check(nc::languageIdFromName("python") == nc::LanguageId::Python, "name python");
    check(nc::languageIdFromName("TypeScript") == nc::LanguageId::TypeScript, "name is lowercased");
    check(nc::languageIdFromName("js") == nc::LanguageId::JavaScript, "js alias");
    check(nc::languageIdFromName("c++") == nc::LanguageId::Cpp, "c++ alias");
    check(nc::languageIdFromName("no-such-language") == nc::LanguageId::PlainText, "unknown name");

    // Every table row is in enum order and every extension round-trips.
    for (int i = 0; i < static_cast<int>(nc::LanguageId::Count); ++i) {
        const nc::LanguageId id = static_cast<nc::LanguageId>(i);
        const nc::LanguageDef &def = nc::language(id);
        check(def.id == id, "table row order matches the enum");
        check(def.display != nullptr && def.display[0] != L'\0', "display name present");
        check(def.lexer != nullptr || id == nc::LanguageId::PlainText,
              "every non-plain language has a Lexilla lexer");

        for (size_t e = 0; e < def.extensionCount; ++e) {
            std::wstring path = L"file.";
            for (const char *ch = def.extensions[e]; *ch; ++ch) {
                path.push_back(static_cast<wchar_t>(*ch));
            }
            check(nc::languageIdForPath(path) == id, "extension belongs to its language");
            check(nc::languageIdFromName(def.vscodeId) == id, "vscode id round-trips");
        }
    }

    // A representative style from each family must land on the expected role.
    check(nc::roleForStyle(nc::LanguageId::Cpp, SCE_C_COMMENT) == nc::TokenRole::Comment,
          "C++ comment role");
    check(nc::roleForStyle(nc::LanguageId::Cpp, SCE_C_WORD) == nc::TokenRole::Keyword,
          "C++ keyword role");
    check(nc::roleForStyle(nc::LanguageId::Python, SCE_P_DEFNAME) == nc::TokenRole::Function,
          "Python def name role");
    check(nc::roleForStyle(nc::LanguageId::Python, SCE_P_COMMENTLINE) == nc::TokenRole::Comment,
          "Python comment role");
    check(nc::roleForStyle(nc::LanguageId::Json, SCE_JSON_PROPERTYNAME) ==
              nc::TokenRole::Identifier,
          "JSON property name role");
    check(nc::roleForStyle(nc::LanguageId::Json, SCE_JSON_STRING) == nc::TokenRole::String,
          "JSON string role");
    check(nc::roleForStyle(nc::LanguageId::Html, SCE_H_TAG) == nc::TokenRole::Keyword,
          "HTML tag role");
    check(nc::roleForStyle(nc::LanguageId::Html, SCE_H_COMMENT) == nc::TokenRole::Comment,
          "HTML comment role");
    check(nc::roleForStyle(nc::LanguageId::Markdown, SCE_MARKDOWN_HEADER1) ==
              nc::TokenRole::Keyword,
          "Markdown heading role");
    check(nc::roleForStyle(nc::LanguageId::Rust, SCE_RUST_WORD) == nc::TokenRole::Keyword,
          "Rust keyword role");
    check(nc::roleForStyle(nc::LanguageId::PlainText, SCE_C_COMMENT) == nc::TokenRole::Default,
          "plain text ignores style ids");

    // LSP commands are part of the same row; Plain Text must not start one.
    check(nc::language(nc::LanguageId::Cpp).lspCommand != nullptr &&
              std::string(nc::language(nc::LanguageId::Cpp).lspCommand) == "clangd",
          "C++ uses clangd");
    check(nc::language(nc::LanguageId::Python).lspCommand != nullptr,
          "Python has a language server");
    check(nc::language(nc::LanguageId::PlainText).lspCommand == nullptr,
          "Plain Text has no server");

    const char *javaVocabulary = nc::languageExtraCompletionWords(nc::LanguageId::Java);
    check(javaVocabulary && std::string(javaVocabulary).find("String") != std::string::npos &&
              std::string(javaVocabulary).find("println") != std::string::npos,
          "Java has JDK completion vocabulary");
    const char *pythonVocabulary = nc::languageExtraCompletionWords(nc::LanguageId::Python);
    check(pythonVocabulary && std::string(pythonVocabulary).find("json") != std::string::npos,
          "Python has stdlib completion vocabulary");

    // The find-in-files filter is generated from the same table.
    const std::vector<std::string> extensions = nc::sourceFileExtensions();
    check(!extensions.empty(), "extension list is not empty");
    bool sawPython = false, sawCpp = false;
    for (const std::string &extension : extensions) {
        if (extension == ".py") sawPython = true;
        if (extension == ".cpp") sawCpp = true;
    }
    check(sawPython && sawCpp, "extension list contains the source languages");

    if (failures == 0) {
        std::printf("languages: all checks passed (%zu languages)\n",
                    static_cast<size_t>(nc::LanguageId::Count));
        return 0;
    }
    std::printf("languages: %d check(s) failed\n", failures);
    return 1;
}
