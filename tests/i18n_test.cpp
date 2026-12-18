// Display-language table and locale detection: every Str must resolve in all
// four languages, and the dispatcher must not lose the Windows fallback.
#include <cstdio>
#include <string>

#include <windows.h>

#include "i18n.hpp"

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

}  // namespace

int main() {
    const nc::Language languages[] = {nc::Language::English,
                                      nc::Language::SimplifiedChinese,
                                      nc::Language::TraditionalChinese,
                                      nc::Language::Japanese};
    for (nc::Language language : languages) {
        nc::setLanguage(language);
        bool complete = true;
        for (int i = 0; i < static_cast<int>(nc::Str::Count); ++i) {
            if (std::wstring(nc::T(static_cast<nc::Str>(i))).empty()) {
                complete = false;
                std::printf("FAIL: empty string id %d in language %d\n", i,
                            static_cast<int>(language));
                break;
            }
        }
        check(complete, "every string resolves in every language");
    }

    nc::setLanguage(nc::Language::SimplifiedChinese);
    check(std::wstring(nc::T(nc::Str::MenuFile)) == L"文件", "sc menu labels");
    check(nc::isChinese(), "sc is Chinese");
    check(std::wstring(nc::uiFontFamily()) == L"Microsoft YaHei UI", "sc UI font");
    nc::setLanguage(nc::Language::TraditionalChinese);
    check(std::wstring(nc::T(nc::Str::MenuFile)) == L"檔案", "tc menu labels");
    check(nc::isChinese(), "tc counts as Chinese");
    nc::setLanguage(nc::Language::Japanese);
    check(std::wstring(nc::T(nc::Str::MenuFile)) == L"ファイル", "ja menu labels");
    check(nc::isJapanese(), "ja is Japanese");
    check(!nc::isChinese(), "ja is not Chinese");
    check(std::wstring(nc::uiFontFamily()) == L"Yu Gothic UI", "ja UI font");
    nc::setLanguage(nc::Language::English);
    check(std::wstring(nc::T(nc::Str::MenuFile)) == L"File", "en menu labels");
    check(std::wstring(nc::TEnglish(nc::Str::SettingsFilterModified)) == L"Modified",
          "TEnglish ignores the active language");

    check(nc::languageFromTag(L"zh-Hant-TW") == nc::Language::TraditionalChinese,
          "zh-Hant-TW is Traditional Chinese");
    check(nc::languageFromTag(L"zh-CN") == nc::Language::SimplifiedChinese,
          "zh-CN is Simplified Chinese");
    check(nc::languageFromTag(L"zh_Hans_SG") == nc::Language::SimplifiedChinese,
          "zh_Hans_SG is Simplified Chinese");
    check(nc::languageFromTag(L"ja-JP") == nc::Language::Japanese, "ja-JP is Japanese");
    check(nc::languageFromTag(L"en-US") == nc::Language::English, "en-US is English");
    check(nc::languageFromTag(L"sc") == nc::Language::SimplifiedChinese, "sc tag");
    check(nc::languageFromTag(L"tc") == nc::Language::TraditionalChinese, "tc tag");
    check(nc::languageFromTag(L"fr-FR") == nc::Language::English,
          "unsupported locale falls back to English");

    check(nc::languageFromLangId(
              static_cast<unsigned short>(MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL))) ==
              nc::Language::TraditionalChinese,
          "LANGID traditional Chinese");
    check(nc::languageFromLangId(
              static_cast<unsigned short>(MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED))) ==
              nc::Language::SimplifiedChinese,
          "LANGID simplified Chinese");
    check(nc::languageFromLangId(
              static_cast<unsigned short>(MAKELANGID(LANG_JAPANESE, SUBLANG_JAPANESE_JAPAN))) ==
              nc::Language::Japanese,
          "LANGID Japanese");

    // Persistence: point APPDATA at a temp folder, save Japanese, then read it
    // back through the real locale.json path.
    wchar_t oldAppData[1024]{};
    const DWORD oldLength = GetEnvironmentVariableW(L"APPDATA", oldAppData, 1024);
    const std::wstring oldValue =
        oldLength > 0 && oldLength < 1024 ? std::wstring(oldAppData, oldLength) : std::wstring();
    wchar_t directory[MAX_PATH]{};
    GetTempPathW(MAX_PATH, directory);
    const std::wstring tempRoot = std::wstring(directory) + L"nightcode-i18n-test";
    CreateDirectoryW(tempRoot.c_str(), nullptr);
    _wputenv_s(L"APPDATA", tempRoot.c_str());
    const bool saved = nc::saveLanguagePreference(nc::Language::Japanese);
    nc::Language loaded = nc::Language::English;
    const bool loadedOk = nc::loadLanguagePreference(&loaded);
    check(saved, "language preference is written");
    check(loadedOk && loaded == nc::Language::Japanese, "language preference round-trips");
    nc::setLanguage(nc::Language::Japanese);
    check(std::wstring(nc::T(nc::Str::SettingsTitle)) == L"設定", "japanese settings title");
    DeleteFileW((tempRoot + L"\\NightCode\\locale.json").c_str());
    RemoveDirectoryW((tempRoot + L"\\NightCode").c_str());
    RemoveDirectoryW(tempRoot.c_str());
    _wputenv_s(L"APPDATA", oldValue.empty() ? L"" : oldValue.c_str());
    nc::setLanguage(nc::Language::English);

    if (failures == 0) std::printf("all i18n tests passed\n");
    return failures == 0 ? 0 : 1;
}
