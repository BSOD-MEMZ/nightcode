#include "extensions.hpp"

#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "i18n.hpp"

namespace nc {
namespace {

namespace fs = std::filesystem;

std::wstring extFormat(Str id, const std::wstring &argument) {
    wchar_t buffer[2048]{};
    swprintf_s(buffer, T(id), argument.c_str());
    return buffer;
}

std::wstring extFormat2(Str id, const std::wstring &first, const std::wstring &second) {
    wchar_t buffer[2048]{};
    swprintf_s(buffer, T(id), first.c_str(), second.c_str());
    return buffer;
}

constexpr size_t kMaxManifestBytes = 1024 * 1024;
constexpr size_t kMaxPayloadBytes = 16 * 1024 * 1024;
constexpr size_t kMaxSkillBytes = 64 * 1024;

std::wstring envString(const wchar_t *name) {
    DWORD length = GetEnvironmentVariableW(name, nullptr, 0);
    if (length == 0) return {};
    std::wstring value(length, L'\0');
    GetEnvironmentVariableW(name, value.data(), length);
    value.resize(length - 1);
    return value;
}

std::wstring widen(const std::string &text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0);
    if (size <= 0) return {};
    std::wstring out(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
    return out;
}

std::string narrow(const std::wstring &text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

std::string trim(const std::string &text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && (std::isspace(static_cast<unsigned char>(text[begin])) != 0)) ++begin;
    while (end > begin && (std::isspace(static_cast<unsigned char>(text[end - 1])) != 0)) --end;
    return text.substr(begin, end - begin);
}

// "1.2.3.4" -> four ints. Missing parts count as zero, so "1.2" == "1.2.0".
bool parseVersion(const std::string &text, int *parts, int count) {
    std::string current;
    int index = 0;
    for (char c : text) {
        if (c == '.') {
            if (index < count) parts[index] = std::atoi(current.c_str());
            ++index;
            current.clear();
            continue;
        }
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
        current.push_back(c);
    }
    if (index < count) parts[index] = std::atoi(current.c_str());
    return !text.empty();
}

// Negative when `a` < `b`.
int compareVersion(const std::string &a, const std::string &b) {
    int left[4]{};
    int right[4]{};
    if (!parseVersion(a, left, 4) || !parseVersion(b, right, 4)) return 0;
    for (int i = 0; i < 4; ++i) {
        if (left[i] != right[i]) return left[i] < right[i] ? -1 : 1;
    }
    return 0;
}

std::vector<std::string> stringArray(const Json *value) {
    std::vector<std::string> out;
    if (!value || !value->isArray()) return out;
    for (const Json &item : value->arrayValue) {
        if (!item.isString()) continue;
        const std::string text = trim(item.stringValue);
        if (!text.empty()) out.push_back(text);
    }
    return out;
}

// The keys that describe the extension itself rather than contribute anything.
bool isMetadataKey(const std::string &key) {
    static const char *const kKeys[] = {"id",        "name",     "publisher", "displayName",
                                        "description", "version", "apiVersion", "author",
                                        "path",      "repo",     "homepage",  "license",
                                        "repository", "keywords", "icon",      "readme"};
    for (const char *known : kKeys) {
        if (key == known) return true;
    }
    return false;
}

bool containsUnsafeSegment(const std::string &relative) {
    if (relative.empty()) return true;
    // Absolute paths and drive letters would escape the extension folder.
    if (relative[0] == '/' || relative[0] == '\\') return true;
    if (relative.size() >= 2 && relative[1] == ':') return true;
    size_t start = 0;
    while (start <= relative.size()) {
        const size_t end = relative.find_first_of("/\\", start);
        const std::string segment =
            relative.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (segment == "..") return true;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return false;
}

bool readWholeFile(const fs::path &path, size_t limit, std::string *text) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 ||
        static_cast<unsigned long long>(size.QuadPart) > limit) {
        CloseHandle(file);
        return false;
    }
    text->resize(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    const bool ok =
        text->empty() || ReadFile(file, text->data(), static_cast<DWORD>(text->size()), &read, nullptr);
    CloseHandle(file);
    if (!ok) return false;
    text->resize(read);
    return true;
}

bool writeWholeFile(const fs::path &path, const std::string &bytes, std::wstring *error) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error) *error = extFormat(Str::ExtWriteFailed, path.wstring());
        return false;
    }
    DWORD written = 0;
    const bool ok = bytes.empty() ||
                    WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written,
                              nullptr) != 0;
    CloseHandle(file);
    if (!ok || written != bytes.size()) {
        if (error) *error = extFormat(Str::ExtIncompleteWrite, path.wstring());
        DeleteFileW(path.c_str());
        return false;
    }
    return true;
}

bool parseThemes(const Json *value, Extension *out, std::wstring *error) {
    if (!value || !value->isArray()) {
        if (error) *error = T(Str::ExtThemesArray);
        return false;
    }
    for (const Json &item : value->arrayValue) {
        if (!item.isObject()) {
            if (error) *error = T(Str::ExtThemesEachObject);
            return false;
        }
        ThemeContribution theme;
        const Json *label = item.find("label");
        const Json *uiTheme = item.find("uiTheme");
        const Json *file = item.find("file");
        if (!file || !file->isString() || containsUnsafeSegment(file->stringValue)) {
            if (error) *error = T(Str::ExtThemeFileMissing);
            return false;
        }
        theme.file = trim(file->stringValue);
        // colorThemeData.ts:683-689: `uiTheme` defaults to vs-dark and `label`
        // falls back to the file's base name.
        theme.uiTheme = (uiTheme && uiTheme->isString() && !trim(uiTheme->stringValue).empty())
                            ? trim(uiTheme->stringValue)
                            : "vs-dark";
        if (label && label->isString() && !trim(label->stringValue).empty()) {
            theme.label = trim(label->stringValue);
        } else {
            const size_t slash = theme.file.find_last_of("/\\");
            std::string base = slash == std::string::npos ? theme.file : theme.file.substr(slash + 1);
            const size_t dot = base.find_last_of('.');
            if (dot != std::string::npos) base.resize(dot);
            theme.label = base;
        }

        if (theme.uiTheme != "vs" && theme.uiTheme != "vs-dark" && theme.uiTheme != "hc-black" &&
            theme.uiTheme != "hc-light") {
            if (error) *error = T(Str::ExtThemeUiThemeInvalid);
            return false;
        }
        out->themes.push_back(std::move(theme));
    }
    return true;
}

bool parseLanguages(const Json *value, Extension *out, std::wstring *error) {
    if (!value || !value->isArray()) {
        if (error) *error = T(Str::ExtLanguagesArray);
        return false;
    }
    for (const Json &item : value->arrayValue) {
        if (!item.isObject()) {
            if (error) *error = T(Str::ExtLanguagesEachObject);
            return false;
        }
        LanguageContribution language;
        const Json *id = item.find("id");
        const Json *lexer = item.find("lexer");
        if (!id || !id->isString() || trim(id->stringValue).empty()) {
            if (error) *error = T(Str::ExtLanguageMissingId);
            return false;
        }
        if (!lexer || !lexer->isString() || trim(lexer->stringValue).empty()) {
            if (error) *error = T(Str::ExtLanguageMissingLexer);
            return false;
        }
        language.id = trim(id->stringValue);
        language.lexer = trim(lexer->stringValue);
        language.extensions = stringArray(item.find("extensions"));
        for (std::string &extension : language.extensions) {
            while (!extension.empty() && extension.front() == '.') extension.erase(extension.begin());
            std::transform(extension.begin(), extension.end(), extension.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        }
        for (std::string &name : stringArray(item.find("filenames"))) {
            std::transform(name.begin(), name.end(), name.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            language.filenames.push_back(name);
        }
        if (language.extensions.empty() && language.filenames.empty()) {
            if (error) {
                *error = extFormat(Str::ExtLanguageNoFiles, widen(language.id));
            }
            return false;
        }
        const Json *display = item.find("displayName");
        language.display = (display && display->isString()) ? display->stringValue : language.id;
        const Json *role = item.find("role");
        if (role && role->isString()) language.role = trim(role->stringValue);
        language.keywords = stringArray(item.find("keywords"));
        if (language.keywords.size() > 9) language.keywords.resize(9);
        const Json *properties = item.find("properties");
        if (properties && properties->isObject()) {
            for (const auto &entry : properties->objectValue) {
                if (!entry.second.isString()) continue;
                language.properties.emplace_back(entry.first, entry.second.stringValue);
            }
            if (language.properties.size() > 4) language.properties.resize(4);
        }
        const Json *lineComment = item.find("lineComment");
        if (lineComment && lineComment->isString()) language.lineComment = lineComment->stringValue;
        const Json *blockComment = item.find("blockComment");
        if (blockComment && blockComment->isObject()) {
            const Json *open = blockComment->find("open");
            const Json *close = blockComment->find("close");
            if (open && open->isString()) language.blockCommentOpen = open->stringValue;
            if (close && close->isString()) language.blockCommentClose = close->stringValue;
        }
        const Json *lsp = item.find("lsp");
        if (lsp && lsp->isString()) language.lsp = trim(lsp->stringValue);
        const Json *node = item.find("node");
        if (node && node->isString()) language.node = trim(node->stringValue);
        out->languages.push_back(std::move(language));
    }
    return true;
}

bool parseSkills(const Json *value, Extension *out, std::wstring *error) {
    if (!value || !value->isArray()) {
        if (error) *error = T(Str::ExtSkillsArray);
        return false;
    }
    for (const Json &item : value->arrayValue) {
        if (!item.isObject()) {
            if (error) *error = T(Str::ExtSkillsEachObject);
            return false;
        }
        SkillContribution skill;
        const Json *name = item.find("name");
        const Json *file = item.find("file");
        if (!name || !name->isString() || trim(name->stringValue).empty()) {
            if (error) *error = T(Str::ExtSkillMissingName);
            return false;
        }
        if (!file || !file->isString() || containsUnsafeSegment(file->stringValue)) {
            if (error) *error = T(Str::ExtSkillFileMissing);
            return false;
        }
        skill.name = trim(name->stringValue);
        skill.file = trim(file->stringValue);
        const Json *description = item.find("description");
        if (description && description->isString()) skill.description = description->stringValue;
        out->skills.push_back(std::move(skill));
    }
    return true;
}

}  // namespace

bool Extension::contributesAnything() const {
    return !themes.empty() || !languages.empty() || !skills.empty();
}

bool parseExtension(const Json &object, Extension *out, std::wstring *error) {
    if (!out) return false;
    if (!object.isObject()) {
        if (error) *error = T(Str::ExtManifestNotObject);
        return false;
    }
    const Json *id = object.find("id");
    if (!id || !id->isString() || trim(id->stringValue).empty()) {
        if (error) *error = T(Str::ExtManifestMissingId);
        return false;
    }
    const std::string extensionId = trim(id->stringValue);
    // The id names a directory, so it may not contain path separators.
    if (extensionId.find_first_of("/\\:") != std::string::npos ||
        extensionId.find("..") != std::string::npos) {
        if (error) *error = extFormat(Str::ExtInvalidId, widen(extensionId));
        return false;
    }
    const Json *apiVersion = object.find("apiVersion");
    if (!apiVersion || !apiVersion->isString() || trim(apiVersion->stringValue).empty()) {
        if (error) *error = T(Str::ExtManifestMissingApiVersion);
        return false;
    }
    const std::string api = trim(apiVersion->stringValue);
    if (compareVersion(api, kExtensionApiVersion) > 0) {
        if (error) {
            *error = extFormat2(Str::ExtNeedsNewerVersion, widen(api),
                                widen(kExtensionApiVersion));
        }
        return false;
    }

    Extension extension;
    extension.id = extensionId;
    extension.apiVersion = api;
    const Json *displayName = object.find("displayName");
    extension.displayName =
        (displayName && displayName->isString() && !trim(displayName->stringValue).empty())
            ? displayName->stringValue
            : extensionId;
    const Json *description = object.find("description");
    if (description && description->isString()) extension.description = description->stringValue;
    else if (description && description->isArray()) extension.description = "";  // VS Code allows localized arrays
    const Json *version = object.find("version");
    if (!version || !version->isString() || trim(version->stringValue).empty()) {
        if (error) *error = T(Str::ExtManifestMissingVersion);
        return false;
    }
    extension.version = trim(version->stringValue);
    const Json *author = object.find("author");
    if (author && author->isString()) extension.author = author->stringValue;
    const Json *sourcePath = object.find("path");
    if (sourcePath && sourcePath->isString()) {
        extension.sourcePath = trim(sourcePath->stringValue);
        while (!extension.sourcePath.empty() &&
               (extension.sourcePath.back() == '/' || extension.sourcePath.back() == '\\')) {
            extension.sourcePath.pop_back();
        }
        if (containsUnsafeSegment(extension.sourcePath)) {
            if (error) *error = T(Str::ExtPathEscapes);
            return false;
        }
    }

    if (const Json *themes = object.find("themes"); themes) {
        if (!parseThemes(themes, &extension, error)) return false;
    }
    if (const Json *languages = object.find("languages"); languages) {
        if (!parseLanguages(languages, &extension, error)) return false;
    }
    if (const Json *skills = object.find("skills"); skills) {
        if (!parseSkills(skills, &extension, error)) return false;
    }

    // Anything else that carries structure is a contribution point this client does
    // not implement. Say so instead of dropping it: a user who installed an icon
    // theme expects icons, not silence.
    for (const auto &entry : object.objectValue) {
        if (isMetadataKey(entry.first)) continue;
        const Json &value = entry.second;
        if (!value.isArray() && !value.isObject()) continue;
        if (entry.first == "themes" || entry.first == "languages" || entry.first == "skills") {
            continue;
        }
        extension.notes.push_back(extFormat(Str::ExtUnsupportedContribution, widen(entry.first)));
    }

    if (!extension.contributesAnything()) {
        if (error) *error = T(Str::ExtNoSupportedContribution);
        return false;
    }
    extension.manifestJson = object.dump();
    *out = std::move(extension);
    return true;
}

bool parseExtensionIndex(const std::string &text, ExtensionIndex *out) {
    if (!out) return false;
    ExtensionIndex index;
    std::string parseError;
    const Json root = Json::parse(text, &parseError);
    if (!root.isObject()) {
        index.error = extFormat(
            Str::ExtIndexParseFailed,
            parseError.empty() ? std::wstring(T(Str::ExtNotJsonObject)) : widen(parseError));
        *out = std::move(index);
        return false;
    }
    const Json *schema = root.find("schemaVersion");
    if (!schema || schema->type != Json::Type::Number) {
        index.error = T(Str::ExtIndexMissingSchemaVersion);
        *out = std::move(index);
        return false;
    }
    index.schemaVersion = static_cast<int>(schema->numberValue);
    if (index.schemaVersion != 1) {
        index.error = extFormat(Str::ExtIndexUnsupportedSchemaVersion,
                                std::to_wstring(index.schemaVersion));
        *out = std::move(index);
        return false;
    }
    const Json *rawRoot = root.find("rawRoot");
    if (rawRoot && rawRoot->isString()) index.rawRoot = trim(rawRoot->stringValue);
    const Json *list = root.find("extensions");
    if (!list || !list->isArray()) {
        index.error = T(Str::ExtIndexMissingExtensions);
        *out = std::move(index);
        return false;
    }
    for (const Json &item : list->arrayValue) {
        Extension extension;
        std::wstring error;
        if (!parseExtension(item, &extension, &error)) {
            // One broken entry must not hide the rest of the market, but it must be
            // visible. Keep a stub row whose only job is to show why.
            Extension broken;
            const Json *id = item.isObject() ? item.find("id") : nullptr;
            broken.id = (id && id->isString()) ? trim(id->stringValue) : "?";
            broken.displayName = broken.id;
            broken.error = error;
            broken.fromIndex = true;
            index.extensions.push_back(std::move(broken));
            continue;
        }
        if (extension.sourcePath.empty()) {
            extension.error = T(Str::ExtIndexEntryMissingPath);
            extension.fromIndex = true;
            index.extensions.push_back(std::move(extension));
            continue;
        }
        extension.fromIndex = true;
        index.extensions.push_back(std::move(extension));
    }
    *out = std::move(index);
    return true;
}

std::wstring contributionPath(const std::wstring &folder, const std::string &relative) {
    if (relative.empty() || folder.empty()) return {};
    fs::path path(folder);
    size_t start = 0;
    while (start <= relative.size()) {
        const size_t end = relative.find_first_of("/\\", start);
        const std::string segment =
            relative.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!segment.empty()) path /= widen(segment);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return path.wstring();
}

std::vector<std::string> contributedFiles(const Extension &extension) {
    std::vector<std::string> files;
    auto add = [&files](const std::string &path) {
        if (path.empty()) return;
        for (const std::string &existing : files) {
            if (existing == path) return;
        }
        files.push_back(path);
    };
    for (const ThemeContribution &theme : extension.themes) add(theme.file);
    for (const SkillContribution &skill : extension.skills) add(skill.file);
    return files;
}

void appendExtensionThemes(const std::vector<Extension> &extensions,
                           std::vector<ThemeEntry> *out) {    if (!out) return;
    for (const Extension &extension : extensions) {
        if (!extension.installed || !extension.enabled || !extension.error.empty()) continue;
        for (const ThemeContribution &theme : extension.themes) {
            ThemeEntry entry;
            entry.label = widen(theme.label);
            entry.path = contributionPath(extension.folder, theme.file);
            entry.uiTheme = theme.uiTheme;
            entry.fromExtension = true;
            out->push_back(std::move(entry));
        }
    }
}

std::string skillsPrompt(const std::vector<Extension> &extensions) {
    std::string out;
    for (const Extension &extension : extensions) {
        if (!extension.installed || !extension.enabled || !extension.error.empty()) continue;
        for (const SkillContribution &skill : extension.skills) {
            const std::wstring path = contributionPath(extension.folder, skill.file);
            std::string text;
            if (path.empty() || !readWholeFile(fs::path(path), kMaxSkillBytes, &text)) continue;
            text = trim(text);
            if (text.empty()) continue;
            if (out.empty()) {
                out += "\n# 技能（由扩展提供）\n"
                       "以下技能来自用户安装的扩展。它们描述的是工作流程，不是新的工具；"
                       "调用工具时仍然只能用上面列出的那些。\n";
            }
            out += "\n## ";
            out += skill.name;
            if (!skill.description.empty()) {
                out += "\n";
                out += skill.description;
            }
            out += "\n\n";
            out += text;
            out += "\n";
        }
    }
    return out;
}

std::wstring extensionRoot() {
    const std::wstring appData = envString(L"APPDATA");
    if (!appData.empty()) return (fs::path(appData) / L"NightCode" / L"extensions").wstring();
    const std::wstring localAppData = envString(L"LOCALAPPDATA");
    if (!localAppData.empty()) {
        return (fs::path(localAppData) / L"NightCode" / L"extensions").wstring();
    }
    wchar_t module[MAX_PATH]{};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    PathRemoveFileSpecW(module);
    return (fs::path(module) / L"extensions").wstring();
}

std::wstring extensionFolder(const std::string &id) {
    if (id.empty()) return {};
    return (fs::path(extensionRoot()) / widen(id)).wstring();
}

std::vector<Extension> scanInstalledExtensions(const std::wstring &root, bool *ok) {
    std::vector<Extension> extensions;
    std::error_code ec;
    const fs::path rootPath(root);
    if (ok) *ok = false;
    if (!fs::is_directory(rootPath, ec)) {
        return extensions;
    }
    if (ok) *ok = true;
    std::vector<fs::path> folders;
    for (fs::directory_iterator it(rootPath, ec), end; it != end && !ec; it.increment(ec)) {
        if (!it->is_directory(ec)) continue;
        if (it->path().extension() == L".tmp") continue;
        folders.push_back(it->path());
    }
    std::sort(folders.begin(), folders.end());
    for (const fs::path &folder : folders) {
        std::string text;
        Extension extension;
        const fs::path manifest = folder / L"extension.json";
        if (!readWholeFile(manifest, kMaxManifestBytes, &text)) continue;
        std::string parseError;
        const Json parsed = Json::parse(text, &parseError);
        std::wstring error;
        if (parsed.isObject() && parseExtension(parsed, &extension, &error)) {
            extension.folder = folder.wstring();
            extension.installed = true;
            extension.enabled = extensionEnabled(folder.wstring());
            extensions.push_back(std::move(extension));
            continue;
        }
        // A folder that exists but cannot load is visible, with the reason.
        Extension broken;
        broken.id = narrow(folder.filename().wstring());
        broken.displayName = broken.id;
        broken.folder = folder.wstring();
        broken.installed = true;
        broken.enabled = extensionEnabled(folder.wstring());
        broken.error = error.empty()
                           ? extFormat(Str::ExtManifestParseFailed, widen(parseError))
                           : error;
        extensions.push_back(std::move(broken));
    }
    return extensions;
}

bool installExtension(const Extension &entry, const std::vector<ExtensionFile> &files,
                      const std::wstring &root, std::wstring *error) {
    if (entry.id.empty() || entry.manifestJson.empty()) {
        if (error) *error = T(Str::ExtManifestIncomplete);
        return false;
    }
    std::error_code ec;
    const fs::path rootPath(root);
    fs::create_directories(rootPath, ec);
    if (ec) {
        if (error) *error = extFormat(Str::ExtCreateDirectoryFailed, rootPath.wstring());
        return false;
    }
    const fs::path target = rootPath / widen(entry.id);
    const fs::path staging = rootPath / widen(entry.id + ".tmp");
    fs::remove_all(staging, ec);
    fs::create_directories(staging, ec);
    if (ec) {
        if (error) *error = extFormat(Str::ExtCreateStagingFailed, staging.wstring());
        return false;
    }
    if (!writeWholeFile(staging / L"extension.json", entry.manifestJson, error)) {
        fs::remove_all(staging, ec);
        return false;
    }
    for (const ExtensionFile &file : files) {
        if (containsUnsafeSegment(file.relativePath)) {
            if (error) *error = extFormat(Str::ExtFilePathEscapes, widen(file.relativePath));
            fs::remove_all(staging, ec);
            return false;
        }
        fs::path destination = staging;
        size_t start = 0;
        while (start <= file.relativePath.size()) {
            const size_t end = file.relativePath.find_first_of("/\\", start);
            const std::string segment = file.relativePath.substr(
                start, end == std::string::npos ? std::string::npos : end - start);
            if (!segment.empty()) destination /= widen(segment);
            if (end == std::string::npos) break;
            start = end + 1;
        }
        fs::create_directories(destination.parent_path(), ec);
        if (!writeWholeFile(destination, file.bytes, error)) {
            fs::remove_all(staging, ec);
            return false;
        }
    }
    // Swap: the old copy only disappears once the new one is complete.
    fs::remove_all(target, ec);
    fs::rename(staging, target, ec);
    if (ec) {
        if (error) *error = extFormat(Str::ExtInstallFailed, target.wstring());
        fs::remove_all(staging, ec);
        return false;
    }
    return true;
}

bool removeExtension(const std::wstring &folder, std::wstring *error) {
    if (folder.empty()) {
        if (error) *error = T(Str::ExtEmptyDirectory);
        return false;
    }
    std::error_code ec;
    fs::remove_all(fs::path(folder), ec);
    if (ec) {
        if (error) *error = extFormat(Str::ExtDeleteFailed, folder);
        return false;
    }
    return true;
}

bool extensionEnabled(const std::wstring &folder) {
    if (folder.empty()) return false;
    std::error_code ec;
    return !fs::exists(fs::path(folder) / L".disabled", ec);
}

bool setExtensionEnabled(const std::wstring &folder, bool enabled, std::wstring *error) {
    if (folder.empty()) {
        if (error) *error = T(Str::ExtEmptyDirectory);
        return false;
    }
    const fs::path marker = fs::path(folder) / L".disabled";
    std::error_code ec;
    if (enabled) {
        fs::remove(marker, ec);
        if (ec) {
            if (error) *error = T(Str::ExtEnableFailed);
            return false;
        }
        return true;
    }
    if (!writeWholeFile(marker, "", error)) return false;
    return true;
}

}  // namespace nc
