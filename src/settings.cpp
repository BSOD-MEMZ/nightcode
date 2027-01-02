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
#include "strconv.hpp"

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

std::wstring utf8ToWide(const std::string &utf8) {
    // One strconv.hpp implementation behind the local name.
    return nc::widenUtf8(utf8);
}

bool readFileUtf8(const std::wstring &path, std::string *out) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    std::string text;
    bool ok = GetFileSizeEx(file, &size) && size.QuadPart >= 0 && size.QuadPart < (1LL << 24);
    if (ok && size.QuadPart > 0) {
        ok = false;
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
            ok = true;
        }
    }
    CloseHandle(file);
    *out = std::move(text);
    return ok;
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

// VS Code uses literal dotted keys. Accept older nested NightCode settings too.
const Json *findDottedKey(const Json &root, const std::string &key) {
    if (const auto *value = root.find(key)) return value;
    const Json *current = &root;
    size_t start = 0;
    while (start <= key.size()) {
        const size_t dot = key.find('.', start);
        const std::string part =
            dot == std::string::npos ? key.substr(start) : key.substr(start, dot - start);
        if (!current->isObject()) return nullptr;
        current = current->find(part);
        if (!current) return nullptr;
        if (dot == std::string::npos) return current;
        start = dot + 1;
    }
    return current;
}

// Ensures the object path for a dotted key exists and returns the leaf's parent.
Json *ensureDottedParent(Json &root, const std::string &key, std::string *leaf) {
    Json *current = &root;
    size_t start = 0;
    while (true) {
        const size_t dot = key.find('.', start);
        if (dot == std::string::npos) {
            if (leaf) *leaf = key.substr(start);
            return current;
        }
        const std::string part = key.substr(start, dot - start);
        Json *next = mutableFind(*current, part);
        if (!next || !next->isObject()) {
            current->set(part, Json::makeObject());
            next = mutableFind(*current, part);
        }
        if (!next) return nullptr;
        current = next;
        start = dot + 1;
    }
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
    if (const auto *v = section.find("foldingStrategy"); v && v->isString())
        out->indentationFolding = v->stringValue == "indentation";
    out->foldingHighlight = boolOr(section.find("foldingHighlight"), out->foldingHighlight);
    out->trimAutoWhitespace = boolOr(section.find("trimAutoWhitespace"), out->trimAutoWhitespace);
    if (const Json *s = section.find("showFoldingControls"); s && s->isString()) {
        const std::string &v = s->stringValue;
        if (v == "always" || v == "never" || v == "mouseover") out->showFoldingControls = v;
    }
    if (const Json *g = section.find("guides"); g && g->isObject()) {
        out->guidesIndentation = boolOr(g->find("indentation"), out->guidesIndentation);
    }
    if (const Json *b = section.find("bracketPairColorization"); b && b->isObject()) {
        out->bracketPairColorization = boolOr(b->find("enabled"), out->bracketPairColorization);
    }
    if (const Json *suggest = section.find("suggest"); suggest && suggest->isObject()) {
        out->suggestPreview = boolOr(suggest->find("preview"), out->suggestPreview);
    }
    out->smoothScrolling = boolOr(section.find("smoothScrolling"), out->smoothScrolling);
    if (const Json *v = section.find("fontFamily"); v && v->isString() && !v->stringValue.empty())
        out->fontFamily = v->stringValue;
    if (const Json *v = section.find("wordWrap"); v && v->isString()) {
        const std::string &s = v->stringValue;
        if (s == "off" || s == "on" || s == "wordWrapColumn" || s == "bounded")
            out->wordWrap = s;
    }
    if (const Json *m = section.find("minimap"); m && m->isObject()) {
        out->minimapEnabled = boolOr(m->find("enabled"), out->minimapEnabled);
        out->minimapRenderCharacters =
            boolOr(m->find("renderCharacters"), out->minimapRenderCharacters);
        if (const Json *v = m->find("size"); v && v->isString()) {
            const std::string &s = v->stringValue;
            if (s == "proportional" || s == "fill" || s == "fit") out->minimapSize = s;
        }
        if (const Json *v = m->find("showSlider"); v && v->isString()) {
            const std::string &s = v->stringValue;
            if (s == "mouseover" || s == "always") out->minimapShowSlider = s;
        }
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

// VS Code stores a theme by its label. Older NightCode builds accepted the file
// base name too; normalize those so the Settings enum shows the real label.
std::string normalizeColorTheme(const std::string &value) {
    if (value == "dark_plus") return "Default Dark+";
    if (value == "dark_modern") return "Default Dark Modern";
    if (value == "dark_vs") return "Dark (Visual Studio)";
    if (value == "hc_black") return "Dark High Contrast";
    if (value == "hc_light") return "Light High Contrast";
    if (value == "light_plus") return "Default Light+";
    return value;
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
    if (const Json *files = section.find("files")) {
        if (const auto *v = files->find("encoding"); v && v->isString()) out.encoding = v->stringValue;
        out.autoGuessEncoding = boolOr(files->find("autoGuessEncoding"), out.autoGuessEncoding);
    }
    return out;
}

bool Settings::load(std::string *error) { return loadFrom(settingsPath(), error); }

bool applyParsedSettings(const Json &root, Settings *out, bool preserveRawRoot) {
    if (preserveRawRoot) out->rawRoot = root.dump();
    Json editorSection = Json::makeObject();
    for (const auto &entry : root.objectValue) {
        if (entry.first == "editor" && entry.second.isObject()) {
            editorSection = entry.second;
        }
    }
    if (const Json *workbench = root.find("workbench"); workbench && workbench->isObject()) {
        if (const Json *theme = workbench->find("colorTheme"); theme && theme->isString()) {
            out->colorTheme = normalizeColorTheme(theme->stringValue);
        }
    }
    const Json *files = root.find("files");
    if (files && files->isObject()) {
        if (const Json *v = files->find("autoSave"); v && v->isString()) {
            out->autoSave = autoSaveFromString(v->stringValue, out->autoSave);
        }
        if (const Json *v = files->find("autoSaveDelay"); v && v->type == Json::Type::Number) {
            out->autoSaveDelay = clampInt(v, out->autoSaveDelay, 0, 100000);
        }
        if (const Json *v = files->find("saveConflictResolution"); v && v->isString()) {
            out->saveConflictResolution = v->stringValue == "overwriteFileOnDisk"
                                          ? SaveConflictResolution::OverwriteFileOnDisk
                                          : SaveConflictResolution::AskUser;
        }
    }
    for (const auto &entry : root.objectValue) {
        if (entry.first.size() > 2 && entry.first.front() == '[' && entry.first.back() == ']' &&
            entry.second.isObject()) {
            const std::string languageId = entry.first.substr(1, entry.first.size() - 2);
            collectRaw("", entry.second, &out->languageRaw[languageId]);
        }
    }
    applyEditorSection(editorSection, &out->editor);
    // Apply explicit VS Code keys last so stale nested defaults cannot mask them.
    for (const auto &descriptor : settingDescriptors()) {
        const Json *value = findDottedKey(root, descriptor.key);
        if (!value) continue;
        settingSet(out, descriptor.key, value->isString() ? value->stringValue : value->dump());
    }
    if (const auto *v = root.find("files.saveConflictResolution"); v && v->isString())
        out->saveConflictResolution = v->stringValue == "overwriteFileOnDisk"
            ? SaveConflictResolution::OverwriteFileOnDisk : SaveConflictResolution::AskUser;
    out->languageOverrides.clear();
    for (const auto &entry : out->languageRaw) {
        out->languageOverrides[entry.first] = out->forLanguage(entry.first);
    }
    return true;
}

bool Settings::loadFrom(const std::wstring &path, std::string *error) {
    std::string text;
    if (!readFileUtf8(path, &text)) {
        // Missing file: defaults. A locked or truncated read is not a reset.
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES &&
            (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND)) return true;
        if (error) *error = "Could not read settings";
        return false;
    }
    if (text.empty()) return true;
    std::string parseError;
    const Json root = Json::parse(text, &parseError);
    if (!root.isObject()) {
        if (error) *error = parseError.empty() ? "settings.json is not an object" : parseError;
        return false;
    }
    return applyParsedSettings(root, this, /*preserveRawRoot=*/true);
}

bool Settings::applyOverlayFrom(const std::wstring &path, std::string *error) {
    if (path.empty()) return true;
    std::string text;
    if (!readFileUtf8(path, &text)) {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES &&
            (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND)) return true;
        if (error) *error = "Could not read workspace settings";
        return false;
    }
    if (text.empty()) return true;
    std::string parseError;
    const Json root = Json::parse(text, &parseError);
    if (!root.isObject()) {
        if (error) *error = parseError.empty() ? "workspace settings.json is not an object" : parseError;
        return false;
    }
    return applyParsedSettings(root, this, /*preserveRawRoot=*/false);
}

std::wstring Settings::workspaceSettingsPath(const std::wstring &workspaceDir) {
    if (workspaceDir.empty()) return {};
    std::wstring path = workspaceDir;
    if (path.back() != L'\\' && path.back() != L'/') path.push_back(L'\\');
    path += L".vscode\\settings.json";
    return path;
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
    // Every key the Settings editor exposes is written through the same accessor
    // the editor reads, so a row the UI can change is a key the file carries.
    // Start from the object that was loaded so settings this build does not own
    // are preserved instead of being silently deleted by the save.
    Json root = Json::makeObject();
    if (!rawRoot.empty()) {
        Json loaded = Json::parse(rawRoot);
        if (loaded.isObject()) root = std::move(loaded);
    }
    for (const SettingDescriptor &descriptor : settingDescriptors()) {
        std::string value;
        if (!settingGet(*this, descriptor.key, &value)) continue;
        std::string leaf = descriptor.key;
        Json *parent = root.find(leaf) || !findDottedKey(root, leaf)
                           ? &root : ensureDottedParent(root, descriptor.key, &leaf);
        if (!parent || leaf.empty()) continue;
        // The accessor stores every value as the scalar the editor shows: a bare
        // "afterDelay" is not JSON, so the type decides how it is serialised.
        switch (descriptor.type) {
            case SettingNumber:
                if (value == "null") parent->set(leaf, Json{});
                else parent->set(leaf, Json::makeNumber(std::atof(value.c_str())));
                break;
            case SettingBoolean: parent->set(leaf, Json::makeBool(value == "true")); break;
            default: parent->set(leaf, Json::makeString(value)); break;
        }
    }
    // files.* and the [language] sections keep the shape VS Code writes.
    for (const auto &entry : languageRaw) {
        if (entry.first.empty()) continue;
        // VS Code's per-language shape keeps the dotted key flat:
        //   "[python]": { "editor.tabSize": 8 }
        Json section = Json::makeObject();
        for (const auto &kv : entry.second) {
            // Raw values were stored as dump() output, so a string arrives quoted
            // and re-parses; numbers and booleans parse as themselves.
            section.set(kv.first, Json::parse(kv.second));
        }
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

// ---------------------------------------------------------------- key access

namespace {

// The descriptor table. Labels and descriptions follow VS Code's own wording
// (editorOptions.ts descriptions), trimmed to the sentence that matters for the
// value NightCode honours. Categories match settingsLayout.ts:41-303 so the TOC
// reads like the real Settings editor.
std::vector<SettingDescriptor> buildDescriptors() {
    std::vector<SettingDescriptor> out;
    auto add = [&out](const char *key, int type, Str label, Str description,
                      const char *category, const char *subcategory) {
        SettingDescriptor d;
        d.key = key;
        d.type = type;
        d.label = label;
        d.description = description;
        d.category = category;
        d.subcategory = subcategory;
        out.push_back(std::move(d));
    };
    auto addEnum = [&out](const char *key, Str label, Str description,
                          const char *category, const char *subcategory,
                          std::vector<std::wstring> labels, std::vector<std::string> values) {
        SettingDescriptor d;
        d.key = key;
        d.type = SettingEnum;
        d.label = label;
        d.description = description;
        d.category = category;
        d.subcategory = subcategory;
        d.choices = std::move(labels);
        d.values = std::move(values);
        out.push_back(std::move(d));
    };

    const char *const kEditor = "Text Editor";
    const char *const kWorkbench = "Workbench";
    const char *const kChat = "Features";
    const char *const kTerminal = "Terminal";

    // Text Editor / Font. Labels are the names VS Code's settings model derives
    // from the key (`wordifyKey`), descriptions come from the settings' own
    // registration. Keeping the wording upstream is what makes the rows
    // recognisable and lets the translations come from VS Code's language packs.
    add("editor.fontFamily", SettingText, Str::SettingFontFamilyLabel,
        Str::SettingFontFamilyDescription, kEditor, "Font");
    add("editor.fontSize", SettingNumber, Str::SettingFontSizeLabel,
        Str::SettingFontSizeDescription, kEditor, "Font");
    // editor.wordWrap (editorOptions.ts:6613-6641): the exact four-value enum
    // with VS Code's own wording. wordWrapColumn/bounded wrap at the viewport
    // here (Scintilla has no fixed-column wrap).
    addEnum("editor.wordWrap", Str::SettingWordWrapLabel, Str::SettingWordWrapDescription,
            kEditor, "",
            {L"off", L"on", L"wordWrapColumn", L"bounded"},
            {"off", "on", "wordWrapColumn", "bounded"});
    // editor.renderWhitespace (editorOptions.ts renderWhitespace registration).
    // The shell already honours all five modes; this row surfaces them.
    addEnum("editor.renderWhitespace", Str::SettingRenderWhitespaceLabel,
            Str::SettingRenderWhitespaceDescription, kEditor, "",
            {L"none", L"boundary", L"selection", L"trailing", L"all"},
            {"none", "boundary", "selection", "trailing", "all"});
    // Text Editor / Minimap. VS Code keeps a Minimap TOC group under Text Editor
    // (settingsLayout.ts) with exactly these four rows first.
    add("editor.minimap.enabled", SettingBoolean, Str::SettingMinimapEnabledLabel,
        Str::SettingMinimapEnabledDescription, kEditor, "Minimap");
    addEnum("editor.minimap.showSlider", Str::SettingMinimapShowSliderLabel,
            Str::SettingMinimapShowSliderDescription, kEditor, "Minimap",
            {L"always", L"mouseover"}, {"always", "mouseover"});
    add("editor.minimap.renderCharacters", SettingBoolean,
        Str::SettingMinimapRenderCharactersLabel, Str::SettingMinimapRenderCharactersDescription,
        kEditor, "Minimap");
    addEnum("editor.minimap.size", Str::SettingMinimapSizeLabel,
            Str::SettingMinimapSizeDescription, kEditor, "Minimap",
            {L"proportional", L"fill", L"fit"},
            {"proportional", "fill", "fit"});
    add("editor.tabSize", SettingNumber, Str::SettingTabSizeLabel,
        Str::SettingTabSizeDescription, kEditor, "");
    add("editor.insertSpaces", SettingBoolean, Str::SettingInsertSpacesLabel,
        Str::SettingInsertSpacesDescription, kEditor, "");
    add("editor.detectIndentation", SettingBoolean, Str::SettingDetectIndentationLabel,
        Str::SettingDetectIndentationDescription, kEditor, "");
    // Text Editor / Formatting
    add("editor.formatOnType", SettingBoolean, Str::SettingFormatOnTypeLabel,
        Str::SettingFormatOnTypeDescription, kEditor, "Formatting");
    addEnum("editor.foldingStrategy", Str::SettingFoldingStrategyLabel, Str::SettingFoldingStrategyDescription,
            kEditor, "", {L"auto", L"indentation"}, {"auto", "indentation"});
    add("editor.formatOnSave", SettingBoolean, Str::SettingFormatOnSaveLabel,
        Str::SettingFormatOnSaveDescription, kEditor, "Formatting");
    add("editor.trimTrailingWhitespace", SettingBoolean,
        Str::SettingTrimTrailingWhitespaceLabel, Str::SettingTrimTrailingWhitespaceDescription,
        kEditor, "");
    add("editor.insertFinalNewline", SettingBoolean, Str::SettingInsertFinalNewlineLabel,
        Str::SettingInsertFinalNewlineDescription, kEditor, "");
    add("editor.trimFinalNewlines", SettingBoolean, Str::SettingTrimFinalNewlinesLabel,
        Str::SettingTrimFinalNewlinesDescription, kEditor, "");
    // Text Editor / Suggestions
    add("editor.suggest.preview", SettingBoolean, Str::SettingSuggestPreviewLabel,
        Str::SettingSuggestPreviewDescription, kEditor, "Suggestions");
    add("editor.smoothScrolling", SettingBoolean, Str::SettingSmoothScrollingLabel,
        Str::SettingSmoothScrollingDescription, kEditor, "");
    // Text Editor (VS Code has no Folding TOC group; its folding settings live
    // directly under Text Editor, as do the trim/newline and indentation rows).
    add("editor.folding", SettingBoolean, Str::SettingFoldingLabel,
        Str::SettingFoldingDescription, kEditor, "");
    add("editor.foldingHighlight", SettingBoolean, Str::SettingFoldingHighlightLabel,
        Str::SettingFoldingHighlightDescription, kEditor, "");
    addEnum("editor.showFoldingControls", Str::SettingShowFoldingControlsLabel,
            Str::SettingShowFoldingControlsDescription, kEditor, "",
            {L"always", L"never", L"mouseover"}, {"always", "never", "mouseover"});
    add("editor.trimAutoWhitespace", SettingBoolean, Str::SettingTrimAutoWhitespaceLabel,
        Str::SettingTrimAutoWhitespaceDescription, kEditor, "");
    add("editor.guides.indentation", SettingBoolean, Str::SettingIndentationLabel,
        Str::SettingIndentationDescription, kEditor, "");
    add("editor.bracketPairColorization.enabled", SettingBoolean,
        Str::SettingBracketColorizationLabel, Str::SettingBracketColorizationDescription,
        kEditor, "");
    // Workbench / Appearance
    addEnum("workbench.colorTheme", Str::SettingColorThemeLabel,
            Str::SettingColorThemeDescription, kWorkbench, "Appearance",
            {L"Default Dark+", L"Default Dark Modern", L"Dark (Visual Studio)",
             L"Dark High Contrast", L"Light High Contrast", L"Default Light+"},
            {"Default Dark+", "Default Dark Modern", "Dark (Visual Studio)",
             "Dark High Contrast", "Light High Contrast", "Default Light+"});
    add("workbench.tree.indent", SettingNumber, Str::SettingIndentLabel,
        Str::SettingIndentDescription, kWorkbench, "Appearance");
    // NightCode-specific renderer switch. The GDI pipeline is the default; this
    // row is the user-facing counterpart of --directwrite / NIGHTCODE_DIRECTWRITE.
    add("nightcode.useDirectWrite", SettingBoolean, Str::SettingDirectWriteLabel,
        Str::SettingDirectWriteDescription, kWorkbench, "Appearance");
    // Text Editor / Files (files.* belongs to the Text Editor TOC, not Features)
    addEnum("files.encoding", Str::SettingEncodingLabel, Str::SettingEncodingDescription, kEditor, "Files",
            {L"UTF-8", L"UTF-8 with BOM", L"UTF-16 LE", L"UTF-16 BE", L"GBK", L"GB18030", L"Big5",
             L"Shift-JIS", L"EUC-KR", L"Windows-1252", L"System (ANSI)", L"UTF-32 LE", L"UTF-32 BE",
             L"UTF-16 LE without BOM", L"UTF-16 BE without BOM", L"UTF-32 LE without BOM", L"UTF-32 BE without BOM"},
            {"utf8", "utf8bom", "utf16le", "utf16be", "gbk", "gb18030", "cp950", "shiftjis", "euckr",
             "windows1252", "ansi", "utf32le", "utf32be", "utf16lenobom", "utf16benobom", "utf32lenobom", "utf32benobom"});
    add("files.autoGuessEncoding", SettingBoolean, Str::SettingGuessEncodingLabel,
        Str::SettingGuessEncodingDescription, kEditor, "Files");
    addEnum("files.autoSave", Str::SettingAutoSaveLabel, Str::SettingAutoSaveDescription,
            kEditor, "Files",
            {L"off", L"afterDelay", L"onFocusChange", L"onWindowChange"},
            {"off", "afterDelay", "onFocusChange", "onWindowChange"});
    add("files.autoSaveDelay", SettingNumber, Str::SettingAutoSaveDelayLabel,
        Str::SettingAutoSaveDelayDescription, kEditor, "Files");
    // Terminal (VS Code's Terminal TOC). Empty is the automatic choice; the
    // values are the stable English profile keys in terminalpanel.cpp.
    addEnum("terminal.integrated.defaultProfile.windows",
            Str::SettingTerminalDefaultProfileLabel, Str::SettingTerminalDefaultProfileDescription,
            kTerminal, "",
            {L"Automatic", L"Command Prompt", L"Windows PowerShell", L"PowerShell 7",
             L"Git Bash"},
            {"", "Command Prompt", "Windows PowerShell", "PowerShell 7", "Git Bash"});
    add("terminal.integrated.shellIntegration.enabled", SettingBoolean,
        Str::SettingTerminalShellIntegrationLabel, Str::SettingTerminalShellIntegrationDescription,
        kTerminal, "");
    // Features / Search. VS Code registers search.maxResults as number | null,
    // default 20000, where null means unlimited. The editor's text field stores
    // null literally, so the row can round-trip what settings.json carries.
    add("search.maxResults", SettingNumber, Str::SettingSearchMaxResultsLabel,
        Str::SettingSearchMaxResultsDescription, kChat, "Search");
    // KanadeAI (Features / Chat)
    add("kanadeai.compact.thresholdRatio", SettingNumber, Str::SettingCompactThresholdLabel,
        Str::SettingCompactThresholdDescription, kChat, "Chat");
    add("kanadeai.compact.headroomTokens", SettingNumber, Str::SettingCompactHeadroomLabel,
        Str::SettingCompactHeadroomDescription, kChat, "Chat");
    add("kanadeai.compact.retainRatio", SettingNumber, Str::SettingCompactRetentionLabel,
        Str::SettingCompactRetentionDescription, kChat, "Chat");
    add("kanadeai.compact.enabled", SettingBoolean, Str::SettingCompactEnabledLabel,
        Str::SettingCompactEnabledDescription, kChat, "Chat");
    return out;
}

bool parseBoolValue(const std::string &value, bool *out) {    if (value == "true" || value == "1") {
        *out = true;
        return true;
    }
    if (value == "false" || value == "0") {
        *out = false;
        return true;
    }
    return false;
}

bool parseIntValue(const std::string &value, int *out) {
    if (value.empty()) return false;
    try {
        size_t used = 0;
        const int parsed = std::stoi(value, &used);
        if (used != value.size()) return false;
        *out = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

bool parseDoubleValue(const std::string &value, double *out) {
    if (value.empty()) return false;
    try {
        size_t used = 0;
        const double parsed = std::stod(value, &used);
        if (used != value.size()) return false;
        *out = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

// The compact policy is not part of Settings yet; these three keys live on a
// process-wide policy the AI backend reads. Kept here so the editor and the
// backend agree on one value.
CompactPolicy g_compactPolicy;

std::string boolString(bool value) { return value ? "true" : "false"; }
std::string intString(int value) { return std::to_string(value); }
std::string doubleString(double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%g", value);
    return buffer;
}

}  // namespace

const std::vector<SettingDescriptor> &settingDescriptors() {
    static const std::vector<SettingDescriptor> descriptors = buildDescriptors();
    return descriptors;
}

CompactPolicy aiCompactPolicy() { return g_compactPolicy; }
void setAiCompactPolicy(const CompactPolicy &policy) { g_compactPolicy = policy; }

bool settingGet(const Settings &settings, const std::string &key, std::string *value) {
    if (!value) return false;
    const EditorSettings &e = settings.editor;
    if (key == "files.encoding") { *value = e.encoding; return true; }
    if (key == "files.autoGuessEncoding") { *value = boolString(e.autoGuessEncoding); return true; }
    if (key == "editor.fontFamily") { *value = e.fontFamily; return true; }
    if (key == "editor.fontSize") { *value = intString(e.fontSize); return true; }
    if (key == "editor.wordWrap") { *value = e.wordWrap; return true; }
    if (key == "editor.renderWhitespace") {
        *value = renderWhitespaceToString(e.renderWhitespaceMode);
        return true;
    }
    if (key == "editor.minimap.enabled") { *value = boolString(e.minimapEnabled); return true; }
    if (key == "editor.minimap.renderCharacters") {
        *value = boolString(e.minimapRenderCharacters);
        return true;
    }
    if (key == "editor.minimap.size") { *value = e.minimapSize; return true; }
    if (key == "editor.minimap.showSlider") { *value = e.minimapShowSlider; return true; }
    if (key == "editor.tabSize") { *value = intString(e.tabSize); return true; }
    if (key == "editor.insertSpaces") { *value = boolString(e.insertSpaces); return true; }
    if (key == "editor.detectIndentation") { *value = boolString(e.detectIndentation); return true; }
    if (key == "editor.formatOnSave") { *value = boolString(e.formatOnSave); return true; }
    if (key == "editor.formatOnType") { *value = boolString(e.formatOnType); return true; }
    if (key == "editor.foldingStrategy") { *value = e.indentationFolding ? "indentation" : "auto"; return true; }
    if (key == "editor.trimTrailingWhitespace") {
        *value = boolString(e.trimTrailingWhitespace);
        return true;
    }
    if (key == "editor.insertFinalNewline") { *value = boolString(e.insertFinalNewline); return true; }
    if (key == "editor.trimFinalNewlines") { *value = boolString(e.trimFinalNewlines); return true; }
    if (key == "editor.suggest.preview") { *value = boolString(e.suggestPreview); return true; }
    if (key == "editor.smoothScrolling") { *value = boolString(e.smoothScrolling); return true; }
    if (key == "editor.folding") { *value = boolString(e.folding); return true; }
    if (key == "editor.foldingHighlight") { *value = boolString(e.foldingHighlight); return true; }
    if (key == "editor.showFoldingControls") { *value = e.showFoldingControls; return true; }
    if (key == "editor.trimAutoWhitespace") {
        *value = boolString(e.trimAutoWhitespace);
        return true;
    }
    if (key == "editor.bracketPairColorization.enabled") {
        *value = boolString(e.bracketPairColorization);
        return true;
    }
    if (key == "editor.guides.indentation") { *value = boolString(e.guidesIndentation); return true; }
    if (key == "workbench.colorTheme") { *value = settings.colorTheme; return true; }
    if (key == "workbench.tree.indent") { *value = intString(settings.treeIndent); return true; }
    if (key == "nightcode.useDirectWrite") {
        *value = boolString(settings.useDirectWrite);
        return true;
    }
    if (key == "files.autoSave") { *value = autoSaveToString(settings.autoSave); return true; }
    if (key == "files.autoSaveDelay") { *value = intString(settings.autoSaveDelay); return true; }
    if (key == "terminal.integrated.defaultProfile.windows") {
        *value = settings.terminalDefaultProfile;
        return true;
    }
    if (key == "terminal.integrated.shellIntegration.enabled") {
        *value = boolString(settings.terminalShellIntegration);
        return true;
    }
    if (key == "search.maxResults") {
        *value = settings.searchMaxResults < 0 ? "null" : intString(settings.searchMaxResults);
        return true;
    }
    if (key == "kanadeai.compact.thresholdRatio") {
        *value = doubleString(g_compactPolicy.thresholdRatio);
        return true;
    }
    if (key == "kanadeai.compact.headroomTokens") {
        *value = intString(g_compactPolicy.headroomTokens);
        return true;
    }
    if (key == "kanadeai.compact.retainRatio") {
        *value = doubleString(g_compactPolicy.retainRatio);
        return true;
    }
    if (key == "kanadeai.compact.enabled") {
        *value = boolString(g_compactPolicy.autoCompact);
        return true;
    }
    return false;
}

bool settingSet(Settings *settings, const std::string &key, const std::string &value) {
    if (!settings) return false;
    EditorSettings &e = settings->editor;
    if (key == "files.encoding" && !value.empty()) { e.encoding = value; return true; }
    if (key == "files.autoGuessEncoding") return parseBoolValue(value, &e.autoGuessEncoding);
    if (key == "editor.fontFamily") {
        // Empty would fall back to the shell default anyway; keep the key
        // honest by rejecting it like VS Code rejects a non-string.
        if (value.empty()) return false;
        e.fontFamily = value;
        return true;
    }
    bool flag = false;
    int number = 0;
    double ratio = 0;
    if (key == "editor.wordWrap") {
        if (value != "off" && value != "on" && value != "wordWrapColumn" &&
            value != "bounded") {
            return false;
        }
        e.wordWrap = value;
        return true;
    }
    if (key == "editor.renderWhitespace") {
        if (value == "none") {
            e.renderWhitespace = false;
            e.renderWhitespaceMode = RenderWhitespace::None;
        } else if (value == "boundary") {
            e.renderWhitespace = true;
            e.renderWhitespaceMode = RenderWhitespace::Boundary;
        } else if (value == "trailing") {
            e.renderWhitespace = true;
            e.renderWhitespaceMode = RenderWhitespace::Trailing;
        } else if (value == "all") {
            e.renderWhitespace = true;
            e.renderWhitespaceMode = RenderWhitespace::All;
        } else if (value == "selection") {
            e.renderWhitespace = true;
            e.renderWhitespaceMode = RenderWhitespace::Selection;
        } else {
            return false;
        }
        return true;
    }
    if (key == "editor.minimap.enabled") return parseBoolValue(value, &e.minimapEnabled);
    if (key == "editor.minimap.renderCharacters") {
        return parseBoolValue(value, &e.minimapRenderCharacters);
    }
    if (key == "editor.minimap.size") {
        if (value != "proportional" && value != "fill" && value != "fit") return false;
        e.minimapSize = value;
        return true;
    }
    if (key == "editor.minimap.showSlider") {
        if (value != "mouseover" && value != "always") return false;
        e.minimapShowSlider = value;
        return true;
    }
    if (key == "editor.fontSize") {
        if (!parseIntValue(value, &number)) return false;
        e.fontSize = std::clamp(number, 6, 100);
        return true;
    }
    if (key == "editor.tabSize") {
        if (!parseIntValue(value, &number)) return false;
        e.tabSize = std::clamp(number, 1, 16);
        return true;
    }
    if (key == "editor.insertSpaces") {
        if (!parseBoolValue(value, &flag)) return false;
        e.insertSpaces = flag;
        return true;
    }
    if (key == "editor.detectIndentation") {
        if (!parseBoolValue(value, &flag)) return false;
        e.detectIndentation = flag;
        return true;
    }
    if (key == "editor.formatOnType") return parseBoolValue(value, &e.formatOnType);
    if (key == "editor.foldingStrategy") {
        if (value != "auto" && value != "indentation") return false;
        e.indentationFolding = value == "indentation";
        return true;
    }
    if (key == "editor.formatOnSave") {
        if (!parseBoolValue(value, &flag)) return false;
        e.formatOnSave = flag;
        return true;
    }
    if (key == "editor.trimTrailingWhitespace") {
        if (!parseBoolValue(value, &flag)) return false;
        e.trimTrailingWhitespace = flag;
        return true;
    }
    if (key == "editor.insertFinalNewline") {
        if (!parseBoolValue(value, &flag)) return false;
        e.insertFinalNewline = flag;
        return true;
    }
    if (key == "editor.trimFinalNewlines") {
        if (!parseBoolValue(value, &flag)) return false;
        e.trimFinalNewlines = flag;
        return true;
    }
    if (key == "editor.suggest.preview") {
        if (!parseBoolValue(value, &flag)) return false;
        e.suggestPreview = flag;
        return true;
    }
    if (key == "editor.smoothScrolling") {
        if (!parseBoolValue(value, &flag)) return false;
        e.smoothScrolling = flag;
        return true;
    }
    if (key == "editor.folding") {
        if (!parseBoolValue(value, &flag)) return false;
        e.folding = flag;
        return true;
    }
    if (key == "editor.foldingHighlight") {
        return parseBoolValue(value, &e.foldingHighlight);
    }
    if (key == "editor.showFoldingControls") {
        if (value != "always" && value != "never" && value != "mouseover") return false;
        e.showFoldingControls = value;
        return true;
    }
    if (key == "editor.trimAutoWhitespace") {
        return parseBoolValue(value, &e.trimAutoWhitespace);
    }
    if (key == "editor.bracketPairColorization.enabled") {
        return parseBoolValue(value, &e.bracketPairColorization);
    }
    if (key == "editor.guides.indentation") {
        if (!parseBoolValue(value, &flag)) return false;
        e.guidesIndentation = flag;
        return true;
    }
    if (key == "workbench.colorTheme") {
        settings->colorTheme = normalizeColorTheme(value);
        return true;
    }
    if (key == "workbench.tree.indent") {
        if (!parseIntValue(value, &number)) return false;
        settings->treeIndent = std::clamp(number, 4, 40);
        return true;
    }
    if (key == "nightcode.useDirectWrite") {
        return parseBoolValue(value, &settings->useDirectWrite);
    }
    if (key == "files.autoSave") {
        if (value != "off" && value != "afterDelay" && value != "onFocusChange" &&
            value != "onWindowChange") {
            return false;
        }
        settings->autoSave = autoSaveFromString(value, settings->autoSave);
        return true;
    }
    if (key == "files.autoSaveDelay") {
        if (!parseIntValue(value, &number)) return false;
        settings->autoSaveDelay = std::clamp(number, 0, 100000);
        return true;
    }
    if (key == "terminal.integrated.defaultProfile.windows") {
        settings->terminalDefaultProfile = value;
        return true;
    }
    if (key == "terminal.integrated.shellIntegration.enabled") {
        return parseBoolValue(value, &settings->terminalShellIntegration);
    }
    if (key == "search.maxResults") {
        if (value == "null") {
            settings->searchMaxResults = -1;
            return true;
        }
        if (!parseIntValue(value, &number) || number < 0) return false;
        settings->searchMaxResults = number;
        return true;
    }
    if (key == "kanadeai.compact.thresholdRatio") {
        if (!parseDoubleValue(value, &ratio)) return false;
        if (ratio <= 0 || ratio >= 1) return false;
        g_compactPolicy.thresholdRatio = ratio;
        return true;
    }
    if (key == "kanadeai.compact.headroomTokens") {
        if (!parseIntValue(value, &number)) return false;
        g_compactPolicy.headroomTokens = std::clamp(number, 0, 1000000);
        return true;
    }
    if (key == "kanadeai.compact.retainRatio") {
        if (!parseDoubleValue(value, &ratio)) return false;
        if (ratio < 0 || ratio >= g_compactPolicy.thresholdRatio) return false;
        g_compactPolicy.retainRatio = ratio;
        return true;
    }
    if (key == "kanadeai.compact.enabled") {
        if (!parseBoolValue(value, &flag)) return false;
        g_compactPolicy.autoCompact = flag;
        return true;
    }
    return false;
}

bool settingDefault(const std::string &key, std::string *value) {
    if (!value) return false;
    static const Settings defaults;
    static const CompactPolicy defaultPolicy;
    const CompactPolicy saved = g_compactPolicy;
    g_compactPolicy = defaultPolicy;
    const bool ok = settingGet(defaults, key, value);
    g_compactPolicy = saved;
    return ok;
}

bool settingModified(const Settings &settings, const std::string &key) {
    std::string current;
    std::string fallback;
    if (!settingGet(settings, key, &current) || !settingDefault(key, &fallback)) return false;
    // Numbers compare numerically so "4" and "4.0" are not a modification.
    double a = 0;
    double b = 0;
    if (parseDoubleValue(current, &a) && parseDoubleValue(fallback, &b)) {
        return std::abs(a - b) > 1e-9;
    }
    return current != fallback;
}

}  // namespace nc
