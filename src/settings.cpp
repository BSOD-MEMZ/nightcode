// NightCode - VS Code settings model (see settings.hpp).
#include "settings.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <numeric>
#include <sstream>

#include <windows.h>
#include <shlwapi.h>

#include "json.hpp"

namespace nc {

namespace {

std::string getEnvUtf8(const wchar_t *name) {
    wchar_t buffer[1024]{};
    const DWORD length = GetEnvironmentVariableW(name, buffer, 1024);
    if (length == 0 || length >= 1024) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, buffer, static_cast<int>(length), nullptr, 0,
                                            nullptr, nullptr);
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, buffer, static_cast<int>(length), out.data(), needed, nullptr,
                        nullptr);
    return out;
}

std::string widenToUtf8(const std::wstring &wide) {
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()),
                                           nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), out.data(), needed,
                        nullptr, nullptr);
    return out;
}

std::wstring utf8ToWide(const std::string &utf8) {
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()),
                                           nullptr, 0);
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

bool readFileUtf8(const std::wstring &path, std::string *out) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    std::string text;
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart < (1LL << 24)) {
        std::string raw(static_cast<size_t>(size.QuadPart), '\0');
        DWORD read = 0;
        if (ReadFile(file, raw.data(), static_cast<DWORD>(raw.size()), &read, nullptr) &&
            read == raw.size()) {
            // Strip a UTF-8 BOM.
            if (raw.size() >= 3 && static_cast<unsigned char>(raw[0]) == 0xEF &&
                static_cast<unsigned char>(raw[1]) == 0xBB &&
                static_cast<unsigned char>(raw[2]) == 0xBF) {
                raw.erase(0, 3);
            }
            text = std::move(raw);
        }
    }
    CloseHandle(file);
    *out = std::move(text);
    return true;
}

bool writeFileUtf8(const std::wstring &path, const std::string &text) {
    std::error_code ec;
    if (path.size() > 0) {
        const std::filesystem::path p(path);
        if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path(), ec);
    }
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = text.empty() ||
                    WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    CloseHandle(file);
    return ok && written == text.size();
}

// Json::find is const-only; building a nested object needs a mutable lookup.
Json *mutableFind(Json &object, const std::string &key) {
    if (!object.isObject()) return nullptr;
    auto it = object.objectValue.find(key);
    return it == object.objectValue.end() ? nullptr : &it->second;
}

// Ensures `object[key]` exists as an object and returns it.
Json *ensureObject(Json &object, const std::string &key) {
    Json *existing = mutableFind(object, key);
    if (existing) return existing->isObject() ? existing : nullptr;
    object.set(key, Json::makeObject());
    return mutableFind(object, key);
}

// Re-indents compact JSON with 4 spaces. String-aware: `[`, `]`, `{`, `}`, `,`
// and `:` inside a string literal are copied verbatim (a language-section key is
// literally `"[python]"`, and a naive scanner used to split it across lines).
std::string prettyPrintJson(const std::string &compact) {
    std::string pretty;
    pretty.reserve(compact.size() * 2);
    int depth = 0;
    bool inString = false;
    bool escaped = false;
    for (size_t i = 0; i < compact.size(); ++i) {
        const char c = compact[i];
        if (inString) {
            pretty += c;
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                inString = false;
            }
            continue;
        }
        switch (c) {
            case '"':
                inString = true;
                pretty += c;
                break;
            case '{':
            case '[': {
                pretty += c;
                const char close = c == '{' ? '}' : ']';
                if (i + 1 < compact.size() && compact[i + 1] != close) {
                    ++depth;
                    pretty += '\n';
                    pretty.append(static_cast<size_t>(depth) * 4, ' ');
                }
                break;
            }
            case '}':
            case ']':
                if (depth > 0 && !pretty.empty() && pretty.back() != '{' && pretty.back() != '[') {
                    --depth;
                    pretty += '\n';
                    pretty.append(static_cast<size_t>(depth) * 4, ' ');
                }
                pretty += c;
                break;
            case ',':
                pretty += ',';
                pretty += '\n';
                pretty.append(static_cast<size_t>(depth) * 4, ' ');
                break;
            case ':':
                pretty += ": ";
                break;
            default:
                pretty += c;
                break;
        }
    }
    pretty += '\n';
    return pretty;
}

int clampInt(const Json *value, int fallback, int low, int high) {    if (!value || value->type != Json::Type::Number) return fallback;
    const int n = static_cast<int>(value->numberValue);
    return n < low ? low : (n > high ? high : n);
}

bool boolOr(const Json *value, bool fallback) {
    if (!value) return fallback;
    if (value->type == Json::Type::Bool) return value->boolValue;
    return fallback;
}

// Applies the recognised `editor.*` keys of `section` onto `out`. Unknown keys are
// ignored here (the raw map keeps them for saving).
void applyEditorSection(const Json &section, EditorSettings *out) {
    if (!section.isObject()) return;
    out->tabSize = clampInt(section.find("tabSize"), out->tabSize, 1, 16);
    out->insertSpaces = boolOr(section.find("insertSpaces"), out->insertSpaces);
    out->detectIndentation = boolOr(section.find("detectIndentation"), out->detectIndentation);
    out->trimAutoWhitespace = boolOr(section.find("trimAutoWhitespace"), out->trimAutoWhitespace);
    out->trimTrailingWhitespace =
        boolOr(section.find("trimTrailingWhitespace"), out->trimTrailingWhitespace);
    out->insertFinalNewline = boolOr(section.find("insertFinalNewline"), out->insertFinalNewline);
    out->trimFinalNewlines = boolOr(section.find("trimFinalNewlines"), out->trimFinalNewlines);
    out->formatOnSave = boolOr(section.find("formatOnSave"), out->formatOnSave);
    out->formatOnType = boolOr(section.find("formatOnType"), out->formatOnType);
    if (const Json *rw = section.find("renderWhitespace"); rw && rw->isString()) {
        const std::string &v = rw->stringValue;
        if (v == "none") { out->renderWhitespace = false; out->renderWhitespaceMode = RenderWhitespace::None; }
        else if (v == "boundary") { out->renderWhitespace = true; out->renderWhitespaceMode = RenderWhitespace::Boundary; }
        else if (v == "trailing") { out->renderWhitespace = true; out->renderWhitespaceMode = RenderWhitespace::Trailing; }
        else if (v == "all") { out->renderWhitespace = true; out->renderWhitespaceMode = RenderWhitespace::All; }
        else { out->renderWhitespace = true; out->renderWhitespaceMode = RenderWhitespace::Selection; }
    }
    out->folding = boolOr(section.find("folding"), out->folding);
    out->foldingHighlight = boolOr(section.find("foldingHighlight"), out->foldingHighlight);
    if (const Json *g = section.find("guides"); g && g->isObject()) {
        out->guidesIndentation = boolOr(g->find("indentation"), out->guidesIndentation);
    }
    if (const Json *b = section.find("bracketPairColorization"); b && b->isObject()) {
        out->bracketPairColorization = boolOr(b->find("enabled"), out->bracketPairColorization);
    }
    if (const Json *s = section.find("showFoldingControls"); s && s->isString()) {
        out->showFoldingControlsOnHover = s->stringValue == "mouseover";
    }
    if (const Json *suggest = section.find("suggest"); suggest && suggest->isObject()) {
        out->suggestPreview = boolOr(suggest->find("preview"), out->suggestPreview);
    }
}

// Flattens a nested editor section into dotted keys for the raw map.
void collectRaw(const std::string &prefix, const Json &section,
                std::map<std::string, std::string> *raw) {
    if (!section.isObject()) return;
    for (const auto &entry : section.objectValue) {
        const std::string key = prefix.empty() ? entry.first : prefix + "." + entry.first;
        if (entry.second.isObject()) {
            collectRaw(key, entry.second, raw);
        } else {
            (*raw)[key] = entry.second.dump();
        }
    }
}

std::string autoSaveToString(AutoSaveMode mode) {
    switch (mode) {
        case AutoSaveMode::AfterDelay: return "afterDelay";
        case AutoSaveMode::OnFocusChange: return "onFocusChange";
        case AutoSaveMode::OnWindowChange: return "onWindowChange";
        default: return "off";
    }
}

AutoSaveMode autoSaveFromString(const std::string &v, AutoSaveMode fallback) {
    if (v == "afterDelay") return AutoSaveMode::AfterDelay;
    if (v == "onFocusChange") return AutoSaveMode::OnFocusChange;
    if (v == "onWindowChange") return AutoSaveMode::OnWindowChange;
    if (v == "off") return AutoSaveMode::Off;
    return fallback;
}

std::string renderWhitespaceToString(RenderWhitespace v) {
    switch (v) {
        case RenderWhitespace::None: return "none";
        case RenderWhitespace::Boundary: return "boundary";
        case RenderWhitespace::Trailing: return "trailing";
        case RenderWhitespace::All: return "all";
        default: return "selection";
    }
}

}  // namespace

EditorSettings Settings::forLanguage(const std::string &vscodeLanguageId) const {
    EditorSettings out = editor;
    if (vscodeLanguageId.empty()) return out;
    auto it = languageRaw.find(vscodeLanguageId);
    if (it == languageRaw.end()) return out;
    // Rebuild a Json object from the raw dotted keys so applyEditorSection sees the
    // same shape the file had ("editor": { "tabSize": 2 }).
    Json section = Json::makeObject();
    for (const auto &entry : it->second) {
        // entry.first looks like "editor.tabSize"; nest it one level.
        const size_t dot = entry.first.find('.');
        if (dot == std::string::npos) continue;
        const std::string root = entry.first.substr(0, dot);
        const std::string rest = entry.first.substr(dot + 1);
        Json *rootObj = ensureObject(section, root);
        if (!rootObj) continue;
        // Only one nesting level is supported for overrides: "editor.guides.indentation"
        // is stored flat as a raw value under the "guides" sub-object.
        const size_t dot2 = rest.find('.');
        if (dot2 == std::string::npos) {
            rootObj->set(rest, Json::parse(entry.second));
        } else {
            Json *subObj = ensureObject(*rootObj, rest.substr(0, dot2));
            if (!subObj) continue;
            subObj->set(rest.substr(dot2 + 1), Json::parse(entry.second));
        }
    }
    Json *editorSection = mutableFind(section, "editor");
    if (editorSection) applyEditorSection(*editorSection, &out);
    return out;
}

bool Settings::load(std::string *error) { return loadFrom(settingsPath(), error); }

bool Settings::loadFrom(const std::wstring &path, std::string *error) {
    std::string text;
    if (!readFileUtf8(path, &text)) {
        // Missing file: defaults.
        return true;
    }
    if (text.empty()) return true;
    std::string parseError;
    const Json root = Json::parse(text, &parseError);
    if (!root.isObject()) {
        if (error) *error = parseError.empty() ? "settings.json is not an object" : parseError;
        return false;
    }
    Json editorSection = Json::makeObject();
    for (const auto &entry : root.objectValue) {
        if (entry.first == "editor" && entry.second.isObject()) {
            editorSection = entry.second;
        }
    }
    if (const Json *workbench = root.find("workbench"); workbench && workbench->isObject()) {
        if (const Json *theme = workbench->find("colorTheme"); theme && theme->isString()) {
            colorTheme = theme->stringValue;
        }
    }
    const Json *files = root.find("files");    if (files && files->isObject()) {
        if (const Json *v = files->find("autoSave"); v && v->isString()) {
            autoSave = autoSaveFromString(v->stringValue, autoSave);
        }
        if (const Json *v = files->find("autoSaveDelay"); v && v->type == Json::Type::Number) {
            autoSaveDelay = clampInt(v, autoSaveDelay, 0, 100000);
        }
        if (const Json *v = files->find("saveConflictResolution"); v && v->isString()) {
            saveConflictResolution = v->stringValue == "overwriteFileOnDisk"
                                          ? SaveConflictResolution::OverwriteFileOnDisk
                                          : SaveConflictResolution::AskUser;
        }
    }
    for (const auto &entry : root.objectValue) {
        if (entry.first.size() > 2 && entry.first.front() == '[' && entry.first.back() == ']' &&
            entry.second.isObject()) {
            const std::string languageId = entry.first.substr(1, entry.first.size() - 2);
            collectRaw("", entry.second, &languageRaw[languageId]);
        }
    }
    applyEditorSection(editorSection, &editor);
    // `languageOverrides` is derived from the raw sections so the same code path
    // (forLanguage) is used by the loader and by the editor.
    languageOverrides.clear();
    for (const auto &entry : languageRaw) {
        languageOverrides[entry.first] = forLanguage(entry.first);
    }
    return true;
}

std::wstring Settings::settingsPath() {
    static std::wstring resolved;
    if (!resolved.empty()) return resolved;
    std::vector<std::wstring> candidates;
    const std::string appData = getEnvUtf8(L"APPDATA");
    if (!appData.empty()) {
        candidates.push_back(utf8ToWide(appData) + L"\\NightCode\\settings.json");
    }
    wchar_t module[MAX_PATH]{};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    PathRemoveFileSpecW(module);
    candidates.push_back(std::wstring(module) + L"\\settings.json");
    candidates.push_back(L"settings.json");
    for (const std::wstring &candidate : candidates) {
        if (GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) return candidate;
        const std::wstring probe = candidate + L".write-probe";
        HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            DeleteFileW(probe.c_str());
            resolved = candidate;
            return resolved;
        }
    }
    resolved = candidates.front();
    return resolved;
}

bool Settings::save() const { return saveTo(settingsPath()); }

bool Settings::saveTo(const std::wstring &path) const {
    Json root = Json::makeObject();
    Json editorObj = Json::makeObject();
    editorObj.set("tabSize", Json::makeNumber(editor.tabSize));
    editorObj.set("insertSpaces", Json::makeBool(editor.insertSpaces));
    editorObj.set("detectIndentation", Json::makeBool(editor.detectIndentation));
    editorObj.set("trimTrailingWhitespace", Json::makeBool(editor.trimTrailingWhitespace));
    editorObj.set("insertFinalNewline", Json::makeBool(editor.insertFinalNewline));
    editorObj.set("trimFinalNewlines", Json::makeBool(editor.trimFinalNewlines));
    editorObj.set("formatOnSave", Json::makeBool(editor.formatOnSave));
    editorObj.set("formatOnType", Json::makeBool(editor.formatOnType));
    editorObj.set("renderWhitespace", Json::makeString(renderWhitespaceToString(editor.renderWhitespaceMode)));
    editorObj.set("folding", Json::makeBool(editor.folding));
    editorObj.set("foldingHighlight", Json::makeBool(editor.foldingHighlight));
    Json guides = Json::makeObject();
    guides.set("indentation", Json::makeBool(editor.guidesIndentation));
    editorObj.set("guides", guides);
    Json bpc = Json::makeObject();
    bpc.set("enabled", Json::makeBool(editor.bracketPairColorization));
    editorObj.set("bracketPairColorization", bpc);
    editorObj.set("showFoldingControls", Json::makeString(editor.showFoldingControlsOnHover ? "mouseover" : "always"));
    // editor.suggest.preview: the suggestion preview is the only suggest.* value
    // NightCode honours, and it lives in a nested object like VS Code's.
    if (editor.suggestPreview) {
        Json suggest = Json::makeObject();
        suggest.set("preview", Json::makeBool(true));
        editorObj.set("suggest", suggest);
    }
    root.set("editor", editorObj);
    Json files = Json::makeObject();
    files.set("autoSave", Json::makeString(autoSaveToString(autoSave)));
    files.set("autoSaveDelay", Json::makeNumber(autoSaveDelay));
    files.set("saveConflictResolution",
              Json::makeString(saveConflictResolution == SaveConflictResolution::OverwriteFileOnDisk
                                    ? "overwriteFileOnDisk"
                                    : "askUser"));
    root.set("files", files);
    Json workbench = Json::makeObject();
    workbench.set("colorTheme", Json::makeString(colorTheme));
    root.set("workbench", workbench);
    for (const auto &entry : languageRaw) {
        if (entry.first.empty()) continue;
        // VS Code's per-language shape keeps the dotted key flat:
        //   "[python]": { "editor.tabSize": 8 }
        Json section = Json::makeObject();
        for (const auto &kv : entry.second) section.set(kv.first, Json::parse(kv.second));
        root.set("[" + entry.first + "]", section);
    }
    return writeFileUtf8(path, prettyPrintJson(root.dump()));
}

bool guessIndentation(const std::string &text, int defaultTabSize, bool defaultInsertSpaces,
                       int *tabSize, bool *insertSpaces) {
    // VS Code's guessIndentation (src/vs/editor/common/model/indentation.ts) is not
    // in the local reference tree. The published behaviour it implements:
    //   * only the first 1000 lines are examined, only lines with content;
    //   * for each line, the leading run of spaces and tabs is measured;
    //   * tabSize candidates are the divisors (>= 2) of every space run length; the
    //     smallest candidate that divides all of them wins, defaulting to the
    //     configured tabSize when nothing is found;
    //   * tabs win when the file has more tab-indented lines than space-indented
    //     ones; otherwise spaces win. When neither kind is seen the configured
    //     insertSpaces stays.
    // Default: VS Code's guessIndentation returns {insertSpaces: defaultInsertSpaces,
    // tabSize: defaultTabSize} when there is nothing to learn.
    size_t lineStart = 0;
    int lines = 0;
    long long tabLines = 0;
    long long spaceLines = 0;
    long long spaceRunGcd = 0;
    while (lineStart < text.size() && lines < 1000) {
        size_t lineEnd = text.find('\n', lineStart);
        if (lineEnd == std::string::npos) lineEnd = text.size();
        size_t i = lineStart;
        int tabs = 0, spaces = 0;
        while (i < lineEnd) {
            if (text[i] == '\t') { ++tabs; ++i; }
            else if (text[i] == ' ') { ++spaces; ++i; }
            else break;
        }
        // Blank lines (only whitespace) are skipped; VS Code also ignores them.
        if (i < lineEnd) {
            if (tabs > 0 && spaces == 0) ++tabLines;
            else if (spaces > 0 && tabs == 0) ++spaceLines;
            if (spaces > 0 && tabs == 0) {
                // Convert this line's leading run into the GCD of run lengths.
                spaceRunGcd = std::gcd(spaceRunGcd, static_cast<long long>(spaces));
            }
        }
            lineStart = lineEnd + 1;
            ++lines;
    }
    if (spaceLines == 0 && tabLines == 0) {
        *insertSpaces = defaultInsertSpaces;
        *tabSize = defaultTabSize;
        return false;
    }
    // Tab size: the greatest common divisor of the observed space indents, when
    // that is one of VS Code's tab-size picks (2..8). A GCD of 1 or one above 8
    // means the file mixes odd widths or is indented deeper than any tab size, so
    // the configured default is kept. (VS Code's guessIndentation additionally
    // weighs the indentation *differences*; that source file is not in the local
    // reference tree, so this is the documented subset, not a port.)
    int best = defaultTabSize;
    if (spaceRunGcd >= 2 && spaceRunGcd <= 8) best = static_cast<int>(spaceRunGcd);
    if (tabLines > spaceLines) {
        *insertSpaces = false;
        *tabSize = best;
    } else {
        *insertSpaces = true;
        *tabSize = best;
    }
    return true;
}

}  // namespace nc
