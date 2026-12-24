#include "editorstate.hpp"

#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <vector>

#include "json.hpp"

namespace nc {
namespace {

std::wstring widenUtf8(const std::string &text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(),
                        length);
    return wide;
}

std::string narrowUtf8(const std::wstring &text) {
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (length <= 0) return {};
    std::string out(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(),
                        length, nullptr, nullptr);
    return out;
}

std::wstring envString(const wchar_t *name) {
    const DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
    if (needed == 0) return {};
    std::wstring value(needed, L'\0');
    const DWORD written = GetEnvironmentVariableW(name, value.data(), needed);
    if (written == 0) return {};
    value.resize(written);
    return value;
}

std::filesystem::path executableDirectory() {
    wchar_t module[MAX_PATH]{};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    PathRemoveFileSpecW(module);
    return std::filesystem::path(module);
}

std::filesystem::path resolveDirectory() {
    const std::wstring overrideDir = envString(L"NIGHTCODE_SESSION_DIR");
    if (!overrideDir.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(overrideDir, ec);
        return std::filesystem::path(overrideDir);
    }
    std::vector<std::filesystem::path> candidates;
    const std::wstring appData = envString(L"APPDATA");
    const std::wstring localAppData = envString(L"LOCALAPPDATA");
    const std::wstring profile = envString(L"USERPROFILE");
    if (!appData.empty()) {
        candidates.push_back(std::filesystem::path(appData) / L"NightCode" / L"workspaceState");
    }
    if (!localAppData.empty()) {
        candidates.push_back(std::filesystem::path(localAppData) / L"NightCode" /
                             L"workspaceState");
    }
    if (!profile.empty()) {
        candidates.push_back(std::filesystem::path(profile) / L".nightcode" / L"workspaceState");
    }
    candidates.push_back(executableDirectory() / L"workspaceState");
    for (const std::filesystem::path &candidate : candidates) {
        std::error_code ec;
        std::filesystem::create_directories(candidate, ec);
        const std::filesystem::path probe = candidate / L".write-probe";
        HANDLE handle = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) continue;
        CloseHandle(handle);
        DeleteFileW(probe.c_str());
        return candidate;
    }
    return candidates.back();
}

const char *const kStrPath = "path";
const char *const kStrTitle = "title";

std::string stringField(const Json &object, const char *key) {
    const Json *value = object.find(key);
    return value && value->isString() ? value->stringValue : std::string();
}

double numberField(const Json &object, const char *key, double fallback) {
    const Json *value = object.find(key);
    return value && value->type == Json::Type::Number ? value->numberValue : fallback;
}

bool boolField(const Json &object, const char *key, bool fallback) {
    const Json *value = object.find(key);
    return value && value->type == Json::Type::Bool ? value->boolValue : fallback;
}

Json tabToJson(const EditorSessionTab &tab) {
    Json object = Json::makeObject();
    object.set(kStrPath, Json::makeString(narrowUtf8(tab.path)));
    object.set(kStrTitle, Json::makeString(narrowUtf8(tab.title)));
    object.set("mode", Json::makeNumber(tab.mode));
    object.set("language", Json::makeNumber(tab.language));
    object.set("languagePinned", Json::makeBool(tab.languagePinned));
    object.set("encoding", Json::makeNumber(tab.encoding));
    object.set("eol", Json::makeNumber(tab.eol));
    object.set("tabSize", Json::makeNumber(tab.tabSize));
    object.set("insertSpaces", Json::makeBool(tab.insertSpaces));
    object.set("pinned", Json::makeBool(tab.pinned));
    object.set("preview", Json::makeBool(tab.preview));
    object.set("dirty", Json::makeBool(tab.dirty));
    object.set("caret", Json::makeNumber(static_cast<double>(tab.caret)));
    object.set("anchor", Json::makeNumber(static_cast<double>(tab.anchor)));
    object.set("firstVisibleLine",
               Json::makeNumber(static_cast<double>(tab.firstVisibleLine)));
    object.set("xOffset", Json::makeNumber(tab.xOffset));
    Json folded = Json::makeArray();
    for (int line : tab.foldedLines) folded.push(Json::makeNumber(line));
    object.set("folded", std::move(folded));
    if (!tab.content.empty()) object.set("content", Json::makeString(tab.content));
    return object;
}

EditorSessionTab tabFromJson(const Json &object) {
    EditorSessionTab tab;
    tab.path = widenUtf8(stringField(object, kStrPath));
    tab.title = widenUtf8(stringField(object, kStrTitle));
    tab.mode = static_cast<int>(numberField(object, "mode", 0));
    tab.language = static_cast<int>(numberField(object, "language", -1));
    tab.languagePinned = boolField(object, "languagePinned", false);
    tab.encoding = static_cast<int>(numberField(object, "encoding", 0));
    tab.eol = static_cast<int>(numberField(object, "eol", 0));
    tab.tabSize = std::clamp(static_cast<int>(numberField(object, "tabSize", 4)), 1, 32);
    tab.insertSpaces = boolField(object, "insertSpaces", true);
    tab.pinned = boolField(object, "pinned", false);
    tab.preview = boolField(object, "preview", false);
    tab.dirty = boolField(object, "dirty", false);
    tab.caret = static_cast<long long>(numberField(object, "caret", 0));
    tab.anchor = static_cast<long long>(numberField(object, "anchor", 0));
    tab.firstVisibleLine =
        static_cast<long long>(numberField(object, "firstVisibleLine", 0));
    tab.xOffset = static_cast<int>(numberField(object, "xOffset", 0));
    if (const Json *folded = object.find("folded"); folded && folded->isArray()) {
        for (const Json &line : folded->arrayValue) {
            if (line.type == Json::Type::Number) {
                tab.foldedLines.push_back(static_cast<int>(line.numberValue));
            }
        }
    }
    tab.content = stringField(object, "content");
    return tab;
}

Json stringsToJson(const std::vector<std::wstring> &values) {
    Json array = Json::makeArray();
    for (const std::wstring &value : values) array.push(Json::makeString(narrowUtf8(value)));
    return array;
}

std::vector<std::wstring> stringsFromJson(const Json &object, const char *key) {
    std::vector<std::wstring> values;
    const Json *array = object.find(key);
    if (!array || !array->isArray()) return values;
    for (const Json &entry : array->arrayValue) {
        if (entry.type == Json::Type::String) values.push_back(widenUtf8(entry.stringValue));
    }
    return values;
}

bool readWholeFile(const std::wstring &path, std::string &text, std::string *error) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error) *error = "cannot open session file";
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || size.QuadPart > 64ll * 1024 * 1024) {
        CloseHandle(file);
        if (error) *error = "session file is too large";
        return false;
    }
    text.resize(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    if (!text.empty()) {
        const bool ok = ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &read,
                                 nullptr);
        if (!ok) {
            CloseHandle(file);
            if (error) *error = "cannot read session file";
            return false;
        }
    }
    CloseHandle(file);
    text.resize(read);
    return true;
}

bool writeWholeFile(const std::wstring &path, const std::string &text, std::string *error) {
    std::error_code ec;
    const std::filesystem::path parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);
    const std::wstring temp = path + L".tmp";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error) *error = "cannot create session file";
        return false;
    }
    DWORD written = 0;
    bool ok = text.empty() ||
              (WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
               written == text.size());
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(temp.c_str());
        if (error) *error = "cannot write session file";
        return false;
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(temp.c_str());
        if (error) *error = "cannot replace session file";
        return false;
    }
    return true;
}

}  // namespace

std::string serializeEditorSession(const EditorSessionState &state) {
    Json root = Json::makeObject();
    root.set("version", Json::makeNumber(state.version));
    root.set("splitRatio", Json::makeNumber(state.splitRatio));
    root.set("activeGroup", Json::makeNumber(state.activeGroup));
    Json groups = Json::makeArray();
    for (const EditorSessionGroup &group : state.groups) {
        Json groupObject = Json::makeObject();
        groupObject.set("active", Json::makeNumber(group.active));
        Json tabs = Json::makeArray();
        for (const EditorSessionTab &tab : group.tabs) tabs.push(tabToJson(tab));
        groupObject.set("tabs", std::move(tabs));
        groups.push(std::move(groupObject));
    }
    root.set("groups", std::move(groups));
    root.set("searchHistory", stringsToJson(state.searchHistory));
    root.set("replaceHistory", stringsToJson(state.replaceHistory));
    root.set("includeHistory", stringsToJson(state.includeHistory));
    root.set("excludeHistory", stringsToJson(state.excludeHistory));
    return root.dump();
}

bool parseEditorSession(const std::string &json, EditorSessionState &out, std::string *error) {
    std::string parseError;
    const Json root = Json::parse(json, &parseError);
    if (!root.isObject()) {
        if (error) *error = parseError.empty() ? "session root is not an object" : parseError;
        return false;
    }
    EditorSessionState state;
    state.version = static_cast<int>(numberField(root, "version", 1));
    if (state.version < 1 || state.version > 1) {
        if (error) *error = "unsupported session version";
        return false;
    }
    state.splitRatio = std::clamp(numberField(root, "splitRatio", 0.5), 0.1, 0.9);
    state.activeGroup = std::max(0, static_cast<int>(numberField(root, "activeGroup", 0)));
    const Json *groups = root.find("groups");
    if (groups && groups->isArray()) {
        for (const Json &groupJson : groups->arrayValue) {
            if (!groupJson.isObject()) continue;
            EditorSessionGroup group;
            const Json *tabs = groupJson.find("tabs");
            if (tabs && tabs->isArray()) {
                for (const Json &tabJson : tabs->arrayValue) {
                    if (tabJson.isObject()) group.tabs.push_back(tabFromJson(tabJson));
                }
            }
            group.active = static_cast<int>(numberField(groupJson, "active", -1));
            if (group.active < -1 || group.active >= static_cast<int>(group.tabs.size())) {
                group.active = group.tabs.empty() ? -1 : 0;
            }
            state.groups.push_back(std::move(group));
        }
    }
    if (state.activeGroup >= static_cast<int>(state.groups.size())) {
        state.activeGroup = state.groups.empty() ? 0 : static_cast<int>(state.groups.size()) - 1;
    }
    state.searchHistory = stringsFromJson(root, "searchHistory");
    state.replaceHistory = stringsFromJson(root, "replaceHistory");
    state.includeHistory = stringsFromJson(root, "includeHistory");
    state.excludeHistory = stringsFromJson(root, "excludeHistory");
    out = std::move(state);
    return true;
}

std::wstring editorSessionKey(const std::wstring &workspaceRoot) {
    if (workspaceRoot.empty()) return L"empty";
    std::wstring normalized;
    normalized.reserve(workspaceRoot.size());
    for (wchar_t c : workspaceRoot) {
        if (c == L'/') c = L'\\';
        normalized.push_back(static_cast<wchar_t>(std::towlower(c)));
    }
    while (normalized.size() > 3 && normalized.back() == L'\\') normalized.pop_back();
    const std::string utf8 = narrowUtf8(normalized);
    unsigned long long hash = 1469598103934665603ull;
    for (unsigned char byte : utf8) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    wchar_t buffer[32]{};
    swprintf_s(buffer, L"%016llx", hash);
    return buffer;
}

const std::wstring &editorSessionDirectory() {
    static const std::wstring resolved = resolveDirectory().wstring();
    return resolved;
}

std::wstring editorSessionPath(const std::wstring &workspaceRoot) {
    return (std::filesystem::path(editorSessionDirectory()) /
            (L"workspace-" + editorSessionKey(workspaceRoot) + L".json"))
        .wstring();
}

bool saveEditorSessionFile(const std::wstring &path, const EditorSessionState &state,
                           std::string *error) {
    return writeWholeFile(path, serializeEditorSession(state), error);
}

bool loadEditorSessionFile(const std::wstring &path, EditorSessionState &out,
                           std::string *error) {
    std::string text;
    if (!readWholeFile(path, text, error)) return false;
    return parseEditorSession(text, out, error);
}

}  // namespace nc
