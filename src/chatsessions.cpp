#include "chatsessions.hpp"

#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>

namespace nc {
namespace {

namespace fs = std::filesystem;

std::wstring envString(const wchar_t *name) {
    DWORD length = GetEnvironmentVariableW(name, nullptr, 0);
    if (length == 0) return {};
    std::wstring value(length, L'\0');
    GetEnvironmentVariableW(name, value.data(), length);
    value.resize(length - 1);
    return value;
}

fs::path executableDirectory() {
    wchar_t module[MAX_PATH]{};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    PathRemoveFileSpecW(module);
    return fs::path(module);
}

// AppData is the right home in a normal install, but the agent sandbox in this
// repository denies writes outside the workspace, so the exe directory is the
// fallback. Same rule as models.json (see AGENTS.md).
fs::path resolveDirectory() {
    std::vector<fs::path> candidates;
    const std::wstring appData = envString(L"APPDATA");
    const std::wstring localAppData = envString(L"LOCALAPPDATA");
    const std::wstring profile = envString(L"USERPROFILE");
    if (!appData.empty()) candidates.push_back(fs::path(appData) / L"NightCode" / L"sessions");
    if (!localAppData.empty()) {
        candidates.push_back(fs::path(localAppData) / L"NightCode" / L"sessions");
    }
    if (!profile.empty()) candidates.push_back(fs::path(profile) / L".nightcode" / L"sessions");
    candidates.push_back(executableDirectory() / L"sessions");
    for (const fs::path &candidate : candidates) {
        std::error_code ec;
        fs::create_directories(candidate, ec);
        const fs::path probe = candidate / L".write-probe";
        HANDLE handle = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) continue;
        CloseHandle(handle);
        DeleteFileW(probe.c_str());
        return candidate;
    }
    return candidates.back();
}

// Minimal `"title"` reader: the store only needs the two fields it sorts and
// displays, and pulling in the full JSON parser would duplicate chatpanel's copy.
std::wstring readJsonStringField(const std::string &text, const char *key) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t pos = text.find(needle);
    if (pos == std::string::npos) return {};
    pos = text.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    pos = text.find('"', pos);
    if (pos == std::string::npos) return {};
    std::string out;
    for (size_t i = pos + 1; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '\\' && i + 1 < text.size()) {
            const char next = text[++i];
            switch (next) {
                case 'n': out.push_back('\n'); break;
                case 't': out.push_back('\t'); break;
                case 'r': out.push_back('\r'); break;
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                default: out.push_back(next); break;
            }
            continue;
        }
        if (c == '"') break;
        out.push_back(c);
    }
    if (out.empty()) return {};
    const int wide = MultiByteToWideChar(CP_UTF8, 0, out.data(), static_cast<int>(out.size()),
                                        nullptr, 0);
    if (wide <= 0) return {};
    std::wstring result(static_cast<size_t>(wide), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, out.data(), static_cast<int>(out.size()), result.data(), wide);
    return result;
}

long long readJsonNumberField(const std::string &text, const char *key) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t pos = text.find(needle);
    if (pos == std::string::npos) return 0;
    pos = text.find(':', pos + needle.size());
    if (pos == std::string::npos) return 0;
    ++pos;
    while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t')) ++pos;
    size_t end = pos;
    while (end < text.size() && (std::isdigit(static_cast<unsigned char>(text[end])) ||
                                 text[end] == '-' || text[end] == '.')) {
        ++end;
    }
    if (end == pos) return 0;
    return std::stoll(text.substr(pos, end - pos));
}

int countMessages(const std::string &text) {
    const std::string needle = "\"role\"";
    int count = 0;
    size_t pos = 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

bool readWholeFile(const fs::path &path, std::string *text) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 8 * 1024 * 1024) {
        CloseHandle(file);
        return false;
    }
    text->resize(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    const bool ok = ReadFile(file, text->data(), static_cast<DWORD>(text->size()), &read, nullptr);
    CloseHandle(file);
    if (!ok) return false;
    text->resize(read);
    return true;
}

}  // namespace

const std::wstring &ChatSessionStore::directory() {
    static const std::wstring resolved = resolveDirectory().wstring();
    return resolved;
}

std::wstring ChatSessionStore::newId(long long ticks) {
    return L"session-" + std::to_wstring(ticks);
}

std::wstring ChatSessionStore::pathForId(const std::wstring &id) {
    return (fs::path(directory()) / (id + L".json")).wstring();
}

std::wstring ChatSessionStore::deriveTitle(const std::wstring &firstUserMessage,
                                           const wchar_t *fallback) {
    std::wstring title;
    title.reserve(firstUserMessage.size());
    bool lastSpace = false;
    for (const wchar_t c : firstUserMessage) {
        if (c == L'\r' || c == L'\n') break;  // first line only, like Copilot
        const bool space = iswspace(c) != 0;
        if (space) {
            if (!lastSpace && !title.empty()) title.push_back(L' ');
            lastSpace = true;
            continue;
        }
        lastSpace = false;
        title.push_back(c);
    }
    while (!title.empty() && title.back() == L' ') title.pop_back();
    if (title.empty()) return fallback ? std::wstring(fallback) : std::wstring();
    if (title.size() > 60) title = title.substr(0, 59) + L"\u2026";
    return title;
}

void ChatSessionStore::refresh(size_t limit) {
    entries_.clear();
    std::error_code ec;
    const fs::path directoryPath(directory());
    if (!fs::is_directory(directoryPath, ec)) return;
    for (fs::directory_iterator it(directoryPath, ec), end; it != end && !ec; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        if (it->path().extension() != L".json") continue;
        std::string text;
        if (!readWholeFile(it->path(), &text)) continue;
        ChatSessionEntry entry;
        entry.path = it->path().wstring();
        entry.id = it->path().stem().wstring();
        entry.title = readJsonStringField(text, "title");
        if (entry.title.empty()) entry.title = L"Chat";
        entry.updated = readJsonNumberField(text, "updated");
        entry.messageCount = countMessages(text);
        entries_.push_back(std::move(entry));
    }
    std::sort(entries_.begin(), entries_.end(),
              [](const ChatSessionEntry &a, const ChatSessionEntry &b) {
                  if (a.updated != b.updated) return a.updated > b.updated;
                  return a.id > b.id;
              });
    if (limit > 0 && entries_.size() > limit) entries_.resize(limit);
}

bool ChatSessionStore::remove(const std::wstring &id) {
    if (id.empty()) return false;
    std::error_code ec;
    const bool removed = fs::remove(fs::path(pathForId(id)), ec);
    if (!removed || ec) return false;
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [&id](const ChatSessionEntry &entry) {
                                      return entry.id == id;
                                  }),
                   entries_.end());
    return true;
}

bool ChatSessionStore::contains(const std::wstring &id) const {
    if (id.empty()) return false;
    for (const ChatSessionEntry &entry : entries_) {
        if (entry.id == id) return true;
    }
    return false;
}

std::wstring ChatSessionStore::newestId() const {
    return entries_.empty() ? std::wstring() : entries_.front().id;
}

}  // namespace nc
