// NightCode - KanadeAI native agent backend (implementation).
//
// The loop mirrors the shape of DeepSeek Harness' agent loop: one streaming
// model step, optional tool calls with results appended to the conversation,
// then another step until the model stops. Everything runs on a worker thread;
// the UI receives AiEvent values through kAiEventMessage.

#include "ai.hpp"

#include <winhttp.h>
#include <shlwapi.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>

#include "i18n.hpp"
#include "json.hpp"

namespace nc {
namespace {

namespace fs = std::filesystem;

constexpr size_t kMaxToolOutput = 60 * 1024;
constexpr size_t kMaxReadBytes = 2 * 1024 * 1024;
constexpr size_t kContextSoftLimit = 400 * 1024;  // characters, not tokens

std::string trim(const std::string &text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

std::wstring trim(const std::wstring &text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && std::iswspace(text[begin])) ++begin;
    while (end > begin && std::iswspace(text[end - 1])) --end;
    return text.substr(begin, end - begin);
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string getEnvUtf8(const wchar_t *name) {
    DWORD length = GetEnvironmentVariableW(name, nullptr, 0);
    if (length == 0) return {};
    std::wstring value(length, L'\0');
    GetEnvironmentVariableW(name, value.data(), length);
    value.resize(length - 1);
    return narrowUtf8(value);
}

bool readWholeFile(const fs::path &path, std::string &out, size_t limit) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec || size > limit) return false;
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return true;
}

bool writeWholeFile(const fs::path &path, const std::string &text) {
    std::error_code ec;
    if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    return file.good();
}

bool looksBinary(const std::string &text) {
    const size_t limit = std::min<size_t>(text.size(), 4096);
    for (size_t i = 0; i < limit; ++i) {
        if (text[i] == '\0') return true;
    }
    return false;
}

bool samePath(const std::wstring &a, const std::wstring &b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

std::string truncate(const std::string &text, size_t limit) {
    if (text.size() <= limit) return text;
    return text.substr(0, limit) + "\n... [truncated]";
}

std::string jsonString(const Json &value, const char *key, const std::string &fallback = {}) {
    const Json *found = value.find(key);
    return found ? found->asString(fallback) : fallback;
}

int jsonInt(const Json &value, const char *key, int fallback) {
    const Json *found = value.find(key);
    if (!found || found->type != Json::Type::Number) return fallback;
    return static_cast<int>(found->numberValue);
}

bool jsonBool(const Json &value, const char *key, bool fallback) {
    const Json *found = value.find(key);
    if (!found || found->type != Json::Type::Bool) return fallback;
    return found->boolValue;
}

std::string shellQuote(const std::string &command) { return command; }

// Replaces every LF with CRLF (used for the CRLF tolerance in edits).
std::string toCrlf(const std::string &text) {
    std::string out;
    out.reserve(text.size() + text.size() / 8);
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\n' && (i == 0 || text[i - 1] != '\r')) out.push_back('\r');
        out.push_back(text[i]);
    }
    return out;
}

std::string toLf(const std::string &text) {
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
        out.push_back(text[i]);
    }
    return out;
}

size_t countOccurrences(const std::string &content, const std::string &needle) {
    if (needle.empty()) return 0;
    size_t count = 0;
    size_t position = 0;
    while ((position = content.find(needle, position)) != std::string::npos) {
        ++count;
        position += needle.size();
    }
    return count;
}

std::string replaceOccurrences(const std::string &content, const std::string &needle,
                               const std::string &replacement, bool all) {
    std::string out;
    size_t position = 0;
    while (true) {
        const size_t found = content.find(needle, position);
        if (found == std::string::npos) break;
        out.append(content, position, found - position);
        out += replacement;
        position = found + needle.size();
        if (!all) break;
    }
    out.append(content, position, std::string::npos);
    return out;
}

// ---------------------------------------------------------------- URL / HTTP

struct UrlParts {
    bool secure = true;
    std::wstring host;
    INTERNET_PORT port = 443;
    std::wstring path;
};

bool parseUrl(const std::string &url, UrlParts &out, std::string &error) {
    std::wstring wide = widenUtf8(url);
    size_t schemeEnd = wide.find(L"://");
    if (schemeEnd == std::wstring::npos) {
        error = "base URL must start with http:// or https://";
        return false;
    }
    const std::wstring scheme = lower(narrowUtf8(wide.substr(0, schemeEnd))) == "http"
                                    ? L"http"
                                    : L"https";
    out.secure = scheme == L"https";
    out.port = out.secure ? 443 : 80;
    const std::wstring rest = wide.substr(schemeEnd + 3);
    const size_t slash = rest.find(L'/');
    std::wstring authority = slash == std::wstring::npos ? rest : rest.substr(0, slash);
    out.path = slash == std::wstring::npos ? L"/" : rest.substr(slash);
    const size_t colon = authority.rfind(L':');
    if (colon != std::wstring::npos) {
        out.port = static_cast<INTERNET_PORT>(_wtoi(authority.c_str() + colon + 1));
        authority = authority.substr(0, colon);
    }
    if (authority.empty()) {
        error = "base URL has no host";
        return false;
    }
    out.host = authority;
    return true;
}

std::wstring win32Error(DWORD code) {
    wchar_t *buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), reinterpret_cast<wchar_t *>(&buffer),
        0, nullptr);
    std::wstring text = length && buffer ? std::wstring(buffer, length) : L"error " + std::to_wstring(code);
    if (buffer) LocalFree(buffer);
    return trim(text);
}

std::string win32ErrorUtf8(DWORD code) { return narrowUtf8(win32Error(code)); }

std::string aiEndpoint(const AiConfig &config) {
    std::string base = config.baseUrl;
    while (!base.empty() && base.back() == '/') base.pop_back();
    auto endsWith = [&](const std::string &suffix) {
        return base.size() >= suffix.size() &&
               base.compare(base.size() - suffix.size(), suffix.size(), suffix) == 0;
    };
    switch (config.wire) {
        case AiWire::Responses:
            if (endsWith("/responses")) return base;
            return base + (endsWith("/v1") ? "/responses" : "/responses");
        case AiWire::Anthropic:
            if (endsWith("/messages")) return base;
            if (endsWith("/v1")) return base + "/messages";
            return base + "/v1/messages";
        case AiWire::Chat:
        default:
            if (endsWith("/chat/completions")) return base;
            return base + "/chat/completions";
    }
}

class HttpStream {
public:
    ~HttpStream() { close(); }

    bool start(const AiConfig &config, const std::string &body, std::string &error) {
        UrlParts url;
        if (!parseUrl(aiEndpoint(config), url, error)) return false;

        HINTERNET session = WinHttpOpen(L"NightCode-KanadeAI/1.0",
                                        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!session) {
            error = "WinHttpOpen failed: " + win32ErrorUtf8(GetLastError());
            return false;
        }
        WinHttpSetTimeouts(session, 15000, 15000, 60000, 60000);
        session_.store(session);

        HINTERNET connect = WinHttpConnect(session, url.host.c_str(), url.port, 0);
        if (!connect) {
            error = "cannot connect to " + narrowUtf8(url.host) + ": " +
                    win32ErrorUtf8(GetLastError());
            return false;
        }
        connect_.store(connect);

        const DWORD flags = url.secure ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET request = WinHttpOpenRequest(connect, L"POST", url.path.c_str(), nullptr,
                                               WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                               flags);
        if (!request) {
            error = "WinHttpOpenRequest failed: " + win32ErrorUtf8(GetLastError());
            return false;
        }
        request_.store(request);

        std::wstring headers = L"Content-Type: application/json; charset=utf-8\r\n";
        headers += L"Accept: text/event-stream\r\n";
        if (config.wire == AiWire::Anthropic) {
            headers += L"x-api-key: " + widenUtf8(config.apiKey) + L"\r\n";
            headers += L"anthropic-version: 2023-06-01\r\n";
        } else {
            headers += L"Authorization: Bearer " + widenUtf8(config.apiKey) + L"\r\n";
        }

        std::string payload = body;
        if (!WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(-1L),
                                payload.data(), static_cast<DWORD>(payload.size()),
                                static_cast<DWORD>(payload.size()), 0)) {
            error = "WinHttpSendRequest failed: " + win32ErrorUtf8(GetLastError());
            return false;
        }
        if (!WinHttpReceiveResponse(request, nullptr)) {
            error = "WinHttpReceiveResponse failed: " + win32ErrorUtf8(GetLastError());
            return false;
        }

        DWORD status = 0;
        DWORD length = sizeof(status);
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &length,
                                WINHTTP_NO_HEADER_INDEX)) {
            status_ = static_cast<int>(status);
        }
        if (status_ != 200) {
            std::string text;
            char buffer[4096];
            DWORD read = 0;
            while (text.size() < 64 * 1024 &&
                   WinHttpReadData(request, buffer, sizeof(buffer), &read) && read > 0) {
                text.append(buffer, read);
            }
            error = "HTTP " + std::to_string(status_);
            const std::string trimmed = trim(text);
            if (!trimmed.empty()) error += ": " + trimmed;
            return false;
        }
        return true;
    }

    bool read(std::string &chunk, std::string &error) {
        if (aborted_.load()) return false;
        HINTERNET request = request_.load();
        if (!request) return false;

        DWORD available = 0;
        bool queried = false;
        for (int attempt = 0; attempt < 6 && !queried; ++attempt) {
            if (WinHttpQueryDataAvailable(request, &available)) {
                queried = true;
                break;
            }
            const DWORD code = GetLastError();
            if (aborted_.load()) return false;
            // A reasoning model can pause between chunks; a receive timeout is not
            // fatal until it repeats for a while.
            if (code == ERROR_WINHTTP_TIMEOUT) {
                Sleep(200);
                continue;
            }
            error = "WinHttpQueryDataAvailable failed: " + win32ErrorUtf8(code);
            return false;
        }
        if (!queried) return false;
        if (available == 0) return false;

        chunk.resize(std::min<DWORD>(available, 16384));
        DWORD read = 0;
        if (!WinHttpReadData(request, chunk.data(), static_cast<DWORD>(chunk.size()), &read)) {
            const DWORD code = GetLastError();
            if (aborted_.load()) return false;
            error = "WinHttpReadData failed: " + win32ErrorUtf8(code);
            return false;
        }
        chunk.resize(read);
        return read > 0;
    }

    void abort() {
        aborted_.store(true);
        HINTERNET request = request_.exchange(nullptr);
        if (request) WinHttpCloseHandle(request);
    }

    void close() {
        abort();
        HINTERNET connect = connect_.exchange(nullptr);
        if (connect) WinHttpCloseHandle(connect);
        HINTERNET session = session_.exchange(nullptr);
        if (session) WinHttpCloseHandle(session);
    }

    int status() const { return status_; }

private:
    std::atomic<HINTERNET> session_{nullptr};
    std::atomic<HINTERNET> connect_{nullptr};
    std::atomic<HINTERNET> request_{nullptr};
    std::atomic<bool> aborted_{false};
    int status_ = 0;
};

// ---------------------------------------------------------------- messages

struct ChatMessage {
    std::string role;  // system / user / assistant / tool
    std::string content;
    std::string reasoning;
    std::string reasoningSignature;
    std::string toolCallId;
    std::vector<AiToolCall> toolCalls;
};

Json messageToJson(const ChatMessage &message, bool includeReasoning = false) {
    Json out = Json::makeObject();
    out.set("role", Json::makeString(message.role));
    if (message.role == "tool") {
        out.set("tool_call_id", Json::makeString(message.toolCallId));
        out.set("content", Json::makeString(message.content));
        return out;
    }
    if (message.role == "assistant" && includeReasoning && !message.reasoning.empty()) {
        out.set("reasoning_content", Json::makeString(message.reasoning));
    }
    if (message.role == "assistant" && !message.toolCalls.empty()) {
        if (!message.content.empty()) out.set("content", Json::makeString(message.content));
        Json calls = Json::makeArray();
        for (const AiToolCall &call : message.toolCalls) {
            Json entry = Json::makeObject();
            entry.set("id", Json::makeString(call.id));
            entry.set("type", Json::makeString("function"));
            Json function = Json::makeObject();
            function.set("name", Json::makeString(call.name));
            function.set("arguments", Json::makeString(call.arguments));
            entry.set("function", std::move(function));
            calls.push(std::move(entry));
        }
        out.set("tool_calls", std::move(calls));
        return out;
    }
    out.set("content", Json::makeString(message.content));
    return out;
}

Json toolSchema(const char *name, const char *description, Json properties,
                std::vector<std::string> required) {
    Json parameters = Json::makeObject();
    parameters.set("type", Json::makeString("object"));
    parameters.set("properties", std::move(properties));
    Json requiredArray = Json::makeArray();
    for (const std::string &key : required) requiredArray.push(Json::makeString(key));
    parameters.set("required", std::move(requiredArray));
    Json function = Json::makeObject();
    function.set("name", Json::makeString(name));
    function.set("description", Json::makeString(description));
    function.set("parameters", std::move(parameters));
    Json tool = Json::makeObject();
    tool.set("type", Json::makeString("function"));
    tool.set("function", std::move(function));
    return tool;
}

Json stringProperty(const char *description) {
    Json property = Json::makeObject();
    property.set("type", Json::makeString("string"));
    property.set("description", Json::makeString(description));
    return property;
}

Json intProperty(const char *description) {
    Json property = Json::makeObject();
    property.set("type", Json::makeString("integer"));
    property.set("description", Json::makeString(description));
    return property;
}

Json boolProperty(const char *description) {
    Json property = Json::makeObject();
    property.set("type", Json::makeString("boolean"));
    property.set("description", Json::makeString(description));
    return property;
}

Json toolSchemas() {
    Json tools = Json::makeArray();

    {
        Json properties = Json::makeObject();
        properties.set("path", stringProperty("Workspace-relative file path."));
        properties.set("start_line", intProperty("First line to return (1-based)."));
        properties.set("end_line", intProperty("Last line to return (1-based, inclusive)."));
        tools.push(toolSchema("read_file",
                              "Read a text file from the workspace. Returns the file content. "
                              "Use start_line/end_line for large files. Read a file before "
                              "editing it.",
                              std::move(properties), {"path"}));
    }
    {
        Json properties = Json::makeObject();
        properties.set("path", stringProperty("Directory path, relative to the workspace. "
                                              "Defaults to the workspace root."));
        tools.push(toolSchema("list_dir",
                              "List files and directories in the workspace. Directories end "
                              "with '/'.",
                              std::move(properties), {}));
    }
    {
        Json properties = Json::makeObject();
        properties.set("pattern", stringProperty("ECMAScript regular expression."));
        properties.set("path", stringProperty("File or directory to search, relative to the "
                                              "workspace. Defaults to the root."));
        properties.set("ignore_case", boolProperty("Case-insensitive search."));
        properties.set("max_results", intProperty("Maximum matches to return (default 100)."));
        tools.push(toolSchema("grep",
                              "Search file contents in the workspace and return matching "
                              "file:line: text rows.",
                              std::move(properties), {"pattern"}));
    }
    {
        Json properties = Json::makeObject();
        properties.set("path", stringProperty("Workspace-relative file path."));
        properties.set("old_string", stringProperty("Exact text to replace. Include enough "
                                                    "surrounding lines to be unique."));
        properties.set("new_string", stringProperty("Replacement text."));
        properties.set("replace_all",
                       boolProperty("Replace every occurrence instead of requiring one."));
        tools.push(toolSchema("edit_file",
                              "Replace an exact string in a workspace file. Prefer this over "
                              "write_file for small changes. Fails when old_string is missing "
                              "or ambiguous.",
                              std::move(properties),
                              {"path", "old_string", "new_string"}));
    }
    {
        Json properties = Json::makeObject();
        properties.set("path", stringProperty("Workspace-relative file path."));
        properties.set("content", stringProperty("Complete new file content."));
        tools.push(toolSchema("write_file",
                              "Create a file or replace its entire content. Prefer edit_file "
                              "for existing files.",
                              std::move(properties), {"path", "content"}));
    }
    {
        Json properties = Json::makeObject();
        properties.set("command", stringProperty("Command line executed with cmd.exe /c in "
                                                 "the workspace root."));
        properties.set("timeout_ms", intProperty("Timeout in milliseconds (default 120000)."));
        tools.push(toolSchema("run_command",
                              "Run a shell command in the workspace and return its combined "
                              "stdout/stderr and exit code. Use it to build and test.",
                              std::move(properties), {"command"}));
    }
    {
        Json properties = Json::makeObject();
        properties.set("path", stringProperty("Optional file filter."));
        tools.push(toolSchema("get_diagnostics",
                              "Return the compiler diagnostics clangd currently reports for "
                              "the workspace.",
                              std::move(properties), {}));
    }
    return tools;
}

// The same seven tools expressed for the Responses and Anthropic wire formats.
Json toolSchemasFor(AiWire wire) {
    Json chat = toolSchemas();
    if (wire == AiWire::Chat) return chat;
    Json tools = Json::makeArray();
    for (const Json &entry : chat.arrayValue) {
        const Json *function = entry.find("function");
        if (!function) continue;
        Json converted = Json::makeObject();
        converted.set("name", Json::makeString(jsonString(*function, "name")));
        converted.set("description", Json::makeString(jsonString(*function, "description")));
        if (const Json *parameters = function->find("parameters")) {
            converted.set(wire == AiWire::Anthropic ? "input_schema" : "parameters", *parameters);
        }
        if (wire == AiWire::Responses) {
            converted.set("type", Json::makeString("function"));
            converted.set("strict", Json::makeBool(false));
        }
        tools.push(std::move(converted));
    }
    return tools;
}

Json toolInputObject(const std::string &arguments) {
    const Json parsed = Json::parse(arguments);
    return parsed.isObject() ? parsed : Json::makeObject();
}

// Responses API input items: messages plus function_call / function_call_output
// items. The system prompt becomes `instructions`.
Json responsesInput(const std::vector<ChatMessage> &history, std::string &instructions) {
    Json input = Json::makeArray();
    for (const ChatMessage &message : history) {
        if (message.role == "system") {
            if (!instructions.empty()) instructions += "\n\n";
            instructions += message.content;
            continue;
        }
        if (message.role == "tool") {
            Json item = Json::makeObject();
            item.set("type", Json::makeString("function_call_output"));
            item.set("call_id", Json::makeString(message.toolCallId));
            item.set("output", Json::makeString(message.content));
            input.push(std::move(item));
            continue;
        }
        if (message.role == "assistant") {
            if (!message.content.empty()) {
                Json item = Json::makeObject();
                item.set("role", Json::makeString("assistant"));
                item.set("content", Json::makeString(message.content));
                input.push(std::move(item));
            }
            for (const AiToolCall &call : message.toolCalls) {
                Json item = Json::makeObject();
                item.set("type", Json::makeString("function_call"));
                item.set("call_id", Json::makeString(call.id));
                item.set("name", Json::makeString(call.name));
                item.set("arguments", Json::makeString(call.arguments));
                input.push(std::move(item));
            }
            continue;
        }
        Json item = Json::makeObject();
        item.set("role", Json::makeString("user"));
        item.set("content", Json::makeString(message.content));
        input.push(std::move(item));
    }
    return input;
}

// Anthropic Messages content blocks. Consecutive tool results are merged into a
// single user message, which the API requires.
Json anthropicMessages(const std::vector<ChatMessage> &history, std::string &system,
                       bool includeThinking) {
    Json messages = Json::makeArray();
    for (size_t index = 0; index < history.size(); ++index) {
        const ChatMessage &message = history[index];
        if (message.role == "system") {
            if (!system.empty()) system += "\n\n";
            system += message.content;
            continue;
        }
        if (message.role == "user") {
            Json content = Json::makeArray();
            Json text = Json::makeObject();
            text.set("type", Json::makeString("text"));
            text.set("text", Json::makeString(message.content));
            content.push(std::move(text));
            Json entry = Json::makeObject();
            entry.set("role", Json::makeString("user"));
            entry.set("content", std::move(content));
            messages.push(std::move(entry));
            continue;
        }
        if (message.role == "assistant") {
            Json blocks = Json::makeArray();
            if (includeThinking && !message.reasoning.empty()) {
                Json thinking = Json::makeObject();
                thinking.set("type", Json::makeString("thinking"));
                thinking.set("thinking", Json::makeString(message.reasoning));
                if (!message.reasoningSignature.empty()) {
                    thinking.set("signature", Json::makeString(message.reasoningSignature));
                }
                blocks.push(std::move(thinking));
            }
            if (!message.content.empty()) {
                Json text = Json::makeObject();
                text.set("type", Json::makeString("text"));
                text.set("text", Json::makeString(message.content));
                blocks.push(std::move(text));
            }
            for (const AiToolCall &call : message.toolCalls) {
                Json use = Json::makeObject();
                use.set("type", Json::makeString("tool_use"));
                use.set("id", Json::makeString(call.id));
                use.set("name", Json::makeString(call.name));
                use.set("input", toolInputObject(call.arguments));
                blocks.push(std::move(use));
            }
            if (blocks.arrayValue.empty()) {
                Json text = Json::makeObject();
                text.set("type", Json::makeString("text"));
                text.set("text", Json::makeString(""));
                blocks.push(std::move(text));
            }
            Json entry = Json::makeObject();
            entry.set("role", Json::makeString("assistant"));
            entry.set("content", std::move(blocks));
            messages.push(std::move(entry));
            continue;
        }
        if (message.role == "tool") {
            Json content = Json::makeArray();
            while (index < history.size() && history[index].role == "tool") {
                const ChatMessage &tool = history[index];
                Json result = Json::makeObject();
                result.set("type", Json::makeString("tool_result"));
                result.set("tool_use_id", Json::makeString(tool.toolCallId));
                result.set("content", Json::makeString(tool.content));
                if (tool.content.rfind("Error:", 0) == 0) {
                    result.set("is_error", Json::makeBool(true));
                }
                content.push(std::move(result));
                ++index;
            }
            --index;
            Json entry = Json::makeObject();
            entry.set("role", Json::makeString("user"));
            entry.set("content", std::move(content));
            messages.push(std::move(entry));
        }
    }
    return messages;
}

struct ToolContext {
    AiHost *host = nullptr;
    fs::path root;
    std::atomic<bool> *cancelled = nullptr;
    AiPermission permission = AiPermission::WorkspaceWrite;
    std::function<void(const AiEvent &)> emit;
};

bool resolveWorkspacePath(const fs::path &root, const std::string &relative, fs::path &out,
                          std::string &error) {
    fs::path input = fs::path(widenUtf8(relative));
    fs::path candidate = input.is_absolute() ? input : root / input;
    std::error_code ec;
    fs::path canonicalRoot = fs::weakly_canonical(root, ec);
    if (ec) canonicalRoot = root;
    fs::path canonical = fs::weakly_canonical(candidate, ec);
    if (ec) canonical = candidate.lexically_normal();
    std::wstring rootText = canonicalRoot.wstring();
    std::wstring pathText = canonical.wstring();
    while (!rootText.empty() && (rootText.back() == L'\\' || rootText.back() == L'/')) {
        rootText.pop_back();
    }
    if (pathText.size() < rootText.size() ||
        _wcsnicmp(pathText.c_str(), rootText.c_str(), rootText.size()) != 0) {
        error = "path escapes the workspace: " + relative;
        return false;
    }
    if (pathText.size() > rootText.size() && pathText[rootText.size()] != L'\\' &&
        pathText[rootText.size()] != L'/') {
        error = "path escapes the workspace: " + relative;
        return false;
    }
    out = canonical;
    return true;
}

std::string relativeLabel(const fs::path &root, const fs::path &path) {
    std::error_code ec;
    fs::path relative = fs::relative(path, root, ec);
    if (ec) return narrowUtf8(path.wstring());
    return narrowUtf8(relative.generic_wstring());
}

std::string toolReadFile(ToolContext &context, const Json &args, std::string &error) {
    const std::string relative = jsonString(args, "path");
    fs::path path;
    if (!resolveWorkspacePath(context.root, relative, path, error)) return {};
    std::string text;
    bool fromEditor = context.host && context.host->readOpenDocument(path.wstring(), text);
    if (!fromEditor) {
        std::error_code ec;
        if (!fs::is_regular_file(path, ec)) {
            error = "file not found: " + relative;
            return {};
        }
        if (!readWholeFile(path, text, kMaxReadBytes)) {
            error = "cannot read file (too large or unreadable): " + relative;
            return {};
        }
    }
    if (looksBinary(text)) {
        error = "refusing to read a binary file: " + relative;
        return {};
    }
    if (text.empty()) return relativeLabel(context.root, path) + " (empty file)\n";
    const int startLine = std::max(1, jsonInt(args, "start_line", 1));
    const int endLine = jsonInt(args, "end_line", 0);
    std::vector<std::string> lines;
    size_t begin = 0;
    while (begin <= text.size()) {
        const size_t end = text.find('\n', begin);
        if (end == std::string::npos) {
            lines.push_back(text.substr(begin));
            break;
        }
        lines.push_back(text.substr(begin, end - begin));
        begin = end + 1;
    }
    if (lines.size() > 1 && lines.back().empty()) lines.pop_back();
    const int total = static_cast<int>(lines.size());
    if (total == 0) return relativeLabel(context.root, path) + " (empty file)\n";
    int first = std::min(startLine, std::max(1, total));
    int last = endLine > 0 ? std::min(endLine, total) : total;
    if (endLine <= 0 && total > 2000) last = 2000;
    if (last < first) last = first;
    std::string out;
    out.reserve(text.size());
    if (first != 1 || last != total) {
        out += relativeLabel(context.root, path) + " (lines " + std::to_string(first) + "-" +
               std::to_string(last) + " of " + std::to_string(total) + ")\n";
    }
    for (int line = first; line <= last; ++line) {
        out += lines[static_cast<size_t>(line - 1)];
        out += '\n';
        if (out.size() > kMaxToolOutput) break;
    }
    return truncate(out, kMaxToolOutput);
}

std::string toolListDir(ToolContext &context, const Json &args, std::string &error) {
    const std::string relative = jsonString(args, "path", ".");
    fs::path path;
    if (!resolveWorkspacePath(context.root, relative, path, error)) return {};
    std::error_code ec;
    if (!fs::is_directory(path, ec)) {
        error = "not a directory: " + relative;
        return {};
    }
    std::vector<std::string> entries;
    for (fs::directory_iterator it(path, fs::directory_options::skip_permission_denied, ec), end;
         it != end && !ec && entries.size() < 300; it.increment(ec)) {
        const std::string name = narrowUtf8(it->path().filename().wstring());
        std::error_code entryError;
        if (it->is_directory(entryError)) {
            entries.push_back(name + "/");
        } else {
            const auto size = it->file_size(entryError);
            entries.push_back(name + " (" + std::to_string(entryError ? 0 : size) + " bytes)");
        }
    }
    std::sort(entries.begin(), entries.end());
    std::string out;
    for (const std::string &entry : entries) {
        out += entry;
        out += '\n';
    }
    if (entries.empty()) out = "(empty directory)\n";
    return truncate(out, kMaxToolOutput);
}

bool skipSearchDirectory(const std::string &name) {
    static const char *const kSkip[] = {".git", "node_modules", "build", "out", ".vs", ".idea",
                                        "third_party", "dist", "__pycache__"};
    for (const char *skip : kSkip) {
        if (name == skip) return true;
    }
    return false;
}

std::string toolGrep(ToolContext &context, const Json &args, std::string &error) {
    const std::string pattern = jsonString(args, "pattern");
    if (pattern.empty()) {
        error = "pattern is required";
        return {};
    }
    const std::string relative = jsonString(args, "path", ".");
    fs::path target;
    if (!resolveWorkspacePath(context.root, relative, target, error)) return {};
    const bool ignoreCase = jsonBool(args, "ignore_case", false);
    const int maxResults = std::clamp(jsonInt(args, "max_results", 100), 1, 500);

    std::regex expression;
    try {
        expression = std::regex(pattern, std::regex::ECMAScript |
                                              (ignoreCase ? std::regex::icase
                                                          : std::regex::ECMAScript));
    } catch (const std::regex_error &ex) {
        error = std::string("invalid regular expression: ") + ex.what();
        return {};
    }

    std::string out;
    int matches = 0;
    bool truncatedAtLimit = false;
    auto scanFile = [&](const fs::path &path) {
        std::error_code ec;
        const auto size = fs::file_size(path, ec);
        if (ec || size > 1024 * 1024) return;
        std::string text;
        if (!readWholeFile(path, text, 1024 * 1024)) return;
        if (looksBinary(text)) return;
        const std::string label = relativeLabel(context.root, path);
        size_t begin = 0;
        int lineNumber = 1;
        std::smatch match;
        while (begin <= text.size() && matches < maxResults) {
            const size_t end = text.find('\n', begin);
            const std::string line =
                end == std::string::npos ? text.substr(begin) : text.substr(begin, end - begin);
            if (std::regex_search(line, match, expression)) {
                out += label + ":" + std::to_string(lineNumber) + ": " +
                       truncate(line, 240) + "\n";
                ++matches;
            }
            if (end == std::string::npos) break;
            begin = end + 1;
            ++lineNumber;
        }
        if (matches >= maxResults) truncatedAtLimit = true;
    };

    std::error_code ec;
    if (fs::is_regular_file(target, ec)) {
        scanFile(target);
    } else if (fs::is_directory(target, ec)) {
        for (fs::recursive_directory_iterator
                 it(target, fs::directory_options::skip_permission_denied, ec),
             end;
             it != end && !ec && matches < maxResults; it.increment(ec)) {
            if (it->is_directory(ec)) {
                if (skipSearchDirectory(narrowUtf8(it->path().filename().wstring()))) {
                    it.disable_recursion_pending();
                }
                continue;
            }
            if (it->is_regular_file(ec)) scanFile(it->path());
        }
    } else {
        error = "path not found: " + relative;
        return {};
    }
    if (out.empty()) out = "No matches.\n";
    if (truncatedAtLimit) out += "... (limited to " + std::to_string(maxResults) + " matches)\n";
    return truncate(out, kMaxToolOutput);
}

std::string toolEditFile(ToolContext &context, const Json &args, std::string &error) {
    const std::string relative = jsonString(args, "path");
    fs::path path;
    if (!resolveWorkspacePath(context.root, relative, path, error)) return {};
    std::string text;
    bool fromEditor = context.host && context.host->readOpenDocument(path.wstring(), text);
    if (!fromEditor) {
        std::error_code ec;
        if (!fs::is_regular_file(path, ec)) {
            error = "file not found: " + relative;
            return {};
        }
        if (!readWholeFile(path, text, kMaxReadBytes)) {
            error = "cannot read file: " + relative;
            return {};
        }
    }
    std::string replaceError;
    const std::string updated =
        applyStringReplacement(text, jsonString(args, "old_string"), jsonString(args, "new_string"),
                               jsonBool(args, "replace_all", false), replaceError);
    if (!replaceError.empty()) {
        error = replaceError + " in " + relative;
        return {};
    }
    if (!writeWholeFile(path, updated)) {
        error = "cannot write file: " + relative;
        return {};
    }
    if (context.host) context.host->replaceOpenDocument(path.wstring(), updated);
    return "Edited " + relative + " (" + std::to_string(updated.size()) + " bytes).";
}

std::string toolWriteFile(ToolContext &context, const Json &args, std::string &error) {
    const std::string relative = jsonString(args, "path");
    fs::path path;
    if (!resolveWorkspacePath(context.root, relative, path, error)) return {};
    const std::string content = jsonString(args, "content");
    if (content.size() > 5 * 1024 * 1024) {
        error = "content is larger than 5 MB";
        return {};
    }
    if (!writeWholeFile(path, content)) {
        error = "cannot write file: " + relative;
        return {};
    }
    if (context.host) context.host->replaceOpenDocument(path.wstring(), content);
    return "Wrote " + relative + " (" + std::to_string(content.size()) + " bytes).";
}

struct ProcessResult {
    int exitCode = -1;
    bool timedOut = false;
    bool cancelled = false;
    std::string output;
};

std::wstring quoteCommand(const std::wstring &command) {
    // Force UTF-8 output so the model sees Chinese paths/messages instead of the
    // console code page.
    return L"cmd.exe /d /s /c \"chcp 65001>nul & " + command + L"\"";
}

ProcessResult runProcess(const std::wstring &command, const fs::path &cwd, int timeoutMs,
                         std::atomic<bool> *cancelled) {
    ProcessResult result;

    SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &security, 64 * 1024)) {
        result.output = "Error: CreatePipe failed";
        return result;
    }
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &security,
                             OPEN_EXISTING, 0, nullptr);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = nul != INVALID_HANDLE_VALUE ? nul : nullptr;
    startup.hStdOutput = writePipe;
    startup.hStdError = writePipe;

    PROCESS_INFORMATION process{};
    std::wstring commandLine = quoteCommand(command);
    const DWORD flags = CREATE_NO_WINDOW | CREATE_SUSPENDED;
    const BOOL created = CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, TRUE, flags,
                                        nullptr, cwd.c_str(), &startup, &process);
    CloseHandle(writePipe);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!created) {
        CloseHandle(readPipe);
        result.output = "Error: cannot start cmd.exe (" +
                        std::to_string(static_cast<unsigned long>(GetLastError())) + ")";
        return result;
    }

    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION information{};
        information.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &information,
                                sizeof(information));
        AssignProcessToJobObject(job, process.hProcess);
    }
    ResumeThread(process.hThread);

    std::thread reader([&] {
        char buffer[8192];
        DWORD read = 0;
        while (ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
            if (result.output.size() < kMaxToolOutput) {
                result.output.append(buffer, std::min<size_t>(read, kMaxToolOutput - result.output.size()));
            }
        }
    });

    const DWORD timeout = static_cast<DWORD>(std::max(1000, timeoutMs));
    DWORD elapsed = 0;
    bool exited = false;
    while (elapsed < timeout) {
        const DWORD slice = std::min<DWORD>(200, timeout - elapsed);
        const DWORD state = WaitForSingleObject(process.hProcess, slice);
        elapsed += slice;
        if (state == WAIT_OBJECT_0) {
            exited = true;
            break;
        }
        if (cancelled && cancelled->load()) {
            result.cancelled = true;
            break;
        }
    }
    if (!exited) {
        result.timedOut = !result.cancelled;
        if (job) {
            TerminateJobObject(job, 1);
        } else {
            TerminateProcess(process.hProcess, 1);
        }
        WaitForSingleObject(process.hProcess, 5000);
    }
    DWORD exitCode = 1;
    GetExitCodeProcess(process.hProcess, &exitCode);
    result.exitCode = static_cast<int>(exitCode);

    if (job) CloseHandle(job);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    // Closing the process handles does not close the pipe; the reader ends when the
    // last write handle (owned by the child tree) is gone.
    reader.join();
    CloseHandle(readPipe);

    std::string text;
    if (result.cancelled) text += "Error: the user cancelled the command\n";
    if (result.timedOut) {
        text += "Error: command timed out after " + std::to_string(timeoutMs) + " ms\n";
    }
    text += "exit code: " + std::to_string(result.exitCode) + "\n";
    text += result.output;
    result.output = truncate(text, kMaxToolOutput);
    return result;
}

std::string toolRunCommand(ToolContext &context, const Json &args, std::string &error) {
    const std::string command = jsonString(args, "command");
    if (command.empty()) {
        error = "command is required";
        return {};
    }
    const int timeout = std::clamp(jsonInt(args, "timeout_ms", 120000), 1000, 600000);
    if (context.host && context.permission == AiPermission::WorkspaceWrite) {
        const bool allowed = context.host->confirm(
            L"KanadeAI",
            std::wstring(T(Str::ChatPermissionCommand)) + L"\n\n" + widenUtf8(command) + L"\n\ncwd: " +
                context.root.wstring());
        if (!allowed) {
            error = "the user denied running this command";
            return {};
        }
    }
    if (context.cancelled && context.cancelled->load()) {
        error = "cancelled";
        return {};
    }
    return runProcess(widenUtf8(command), context.root, timeout, context.cancelled).output;
}

std::string toolDiagnostics(ToolContext &context, const Json &, std::string &) {
    if (!context.host) return "No diagnostics.\n";
    std::string text = context.host->diagnostics();
    if (trim(text).empty()) return "No diagnostics.\n";
    return truncate(text, kMaxToolOutput);
}

std::string executeTool(ToolContext &context, const AiToolCall &call) {
    const bool mutating = call.name == "edit_file" || call.name == "write_file" ||
                          call.name == "run_command";
    if (mutating && context.permission == AiPermission::ViewOnly) {
        return "Error: this chat is in View Only mode; switch to Workspace Edit or Full Access "
               "to change files or run commands.";
    }
    const bool ask = mutating && context.permission == AiPermission::WorkspaceWrite;
    std::string error;
    const Json args = Json::parse(call.arguments);
    std::string result;
    if (call.name == "read_file") {
        result = toolReadFile(context, args, error);
    } else if (call.name == "list_dir") {
        result = toolListDir(context, args, error);
    } else if (call.name == "grep") {
        result = toolGrep(context, args, error);
    } else if (call.name == "edit_file") {
        if (ask && context.host) {
            const std::string relative = jsonString(args, "path");
            const std::string oldText = jsonString(args, "old_string");
            const std::string newText = jsonString(args, "new_string");
            std::wstring detail = widenUtf8(relative);
            detail += L"\n\n" + widenUtf8(truncate(oldText, 500)) + L"\n"
                      L"->\n" + widenUtf8(truncate(newText, 500));
            if (!context.host->confirm(L"KanadeAI", std::wstring(T(Str::ChatPermissionEdit)) +
                                                        L"\n\n" + detail)) {
                error = "the user denied this edit";
            }
        }
        if (error.empty()) result = toolEditFile(context, args, error);
    } else if (call.name == "write_file") {
        if (ask && context.host) {
            const std::string relative = jsonString(args, "path");
            const bool allowed = context.host->confirm(
                L"KanadeAI",
                std::wstring(T(Str::ChatPermissionWrite)) + L"\n\n" + widenUtf8(relative));
            if (!allowed) error = "the user denied this write";
        }
        if (error.empty()) result = toolWriteFile(context, args, error);
    } else if (call.name == "run_command") {
        result = toolRunCommand(context, args, error);
    } else if (call.name == "get_diagnostics") {
        result = toolDiagnostics(context, args, error);
    } else {
        error = "unknown tool: " + call.name;
    }
    if (!error.empty()) return "Error: " + error;
    return result;
}

std::string oneLine(const std::string &text, size_t limit) {
    std::string out;
    out.reserve(std::min(text.size(), limit));
    for (char c : text) {
        if (out.size() >= limit) break;
        out.push_back(c == '\n' || c == '\r' ? ' ' : c);
    }
    return out;
}

}  // namespace

// ---------------------------------------------------------------- text

std::wstring widenUtf8(const std::string &text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
}

std::string narrowUtf8(const std::wstring &text) {
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (length <= 0) return {};
    std::string narrow(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), narrow.data(),
                        length, nullptr, nullptr);
    return narrow;
}

std::wstring aiCurrentTimeLabel() {
    SYSTEMTIME local{};
    GetLocalTime(&local);
    TIME_ZONE_INFORMATION zone{};
    const DWORD state = GetTimeZoneInformation(&zone);
    int bias = zone.Bias;
    if (state == TIME_ZONE_ID_DAYLIGHT) {
        bias += zone.DaylightBias;
    } else if (state == TIME_ZONE_ID_STANDARD) {
        bias += zone.StandardBias;
    }
    const int offset = -bias;
    const wchar_t sign = offset < 0 ? L'-' : L'+';
    const int absolute = std::abs(offset);
    static const wchar_t *const weekdays[] = {L"周日", L"周一", L"周二", L"周三",
                                              L"周四", L"周五", L"周六"};
    wchar_t buffer[160]{};
    swprintf_s(buffer, L"%04d-%02d-%02d %02d:%02d %s (UTC%c%02d:%02d)",
               local.wYear, local.wMonth, local.wDay, local.wHour, local.wMinute,
               weekdays[std::min<int>(local.wDayOfWeek, 6)], sign, absolute / 60,
               absolute % 60);
    return buffer;
}

// ---------------------------------------------------------------- config

std::string apiKeyFromEnv(const std::string &kind) {
    auto first = [](std::initializer_list<const wchar_t *> names) {
        for (const wchar_t *name : names) {
            const std::string value = getEnvUtf8(name);
            if (!value.empty()) return value;
        }
        return std::string();
    };
    if (kind == "anthropic") return first({L"ANTHROPIC_API_KEY", L"KANADEAI_API_KEY"});
    if (kind == "openai") return first({L"OPENAI_API_KEY", L"KANADEAI_API_KEY"});
    if (kind == "glm") return first({L"ZHIPU_API_KEY", L"GLM_API_KEY", L"KANADEAI_API_KEY"});
    if (kind == "kimi") return first({L"MOONSHOT_API_KEY", L"KIMI_API_KEY", L"KANADEAI_API_KEY"});
    return first({L"KANADEAI_API_KEY", L"DEEPSEEK_API_KEY"});
}

std::string deepseekKeyFromDsh() {
    std::string home = getEnvUtf8(L"DSH_HOME");
    if (home.empty()) {
        const std::string profile = getEnvUtf8(L"USERPROFILE");
        if (!profile.empty()) home = profile + "\\.dsh";
    }
    if (home.empty()) return {};
    std::string text;
    if (!readWholeFile(fs::path(widenUtf8(home)) / L".credentials.yaml", text, 1024 * 1024)) {
        return {};
    }
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        const std::string key = "DEEPSEEK_API_KEY:";
        const size_t position = line.find(key);
        if (position == std::string::npos) continue;
        std::string value = trim(line.substr(position + key.size()));
        if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'')) {
            value = value.substr(1, value.size() - 2);
        }
        if (!value.empty()) return value;
    }
    return {};
}

fs::path aiModelsPath() {
    static fs::path resolved;
    if (!resolved.empty()) return resolved;
    auto executableDirectory = [] {
        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);
        return fs::path(module);
    };
    std::vector<fs::path> candidates;
    const std::string appData = getEnvUtf8(L"APPDATA");
    const std::string localAppData = getEnvUtf8(L"LOCALAPPDATA");
    if (!appData.empty()) candidates.push_back(fs::path(widenUtf8(appData)) / L"NightCode" / L"models.json");
    if (!localAppData.empty()) {
        candidates.push_back(fs::path(widenUtf8(localAppData)) / L"NightCode" / L"models.json");
    }
    candidates.push_back(executableDirectory() / L"models.json");
    candidates.push_back(fs::current_path() / L"models.json");
    for (const fs::path &candidate : candidates) {
        std::error_code ec;
        if (candidate.has_parent_path()) fs::create_directories(candidate.parent_path(), ec);
        const fs::path probe = candidate.parent_path() / L".write-probe";
        HANDLE handle = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) continue;
        CloseHandle(handle);
        DeleteFileW(probe.c_str());
        resolved = candidate;
        return resolved;
    }
    resolved = candidates.back();
    return resolved;
}

const std::vector<AiProviderPreset> &aiProviderPresets() {
    static const std::vector<AiProviderPreset> presets = {
        {"deepseek",
         "DeepSeek",
         "deepseek",
         AiWire::Chat,
         "https://api.deepseek.com",
         "DEEPSEEK_API_KEY",
         {{"deepseek-v4-pro", "DeepSeek V4 Pro", {"low", "high", "max"}, "high"},
          {"deepseek-flash", "DeepSeek V4.1 Flash", {"low", "high", "max"}, "high"}}},
        {"claude",
         "Claude",
         "anthropic",
         AiWire::Anthropic,
         "https://api.anthropic.com",
         "ANTHROPIC_API_KEY",
         {{"claude-opus-5", "Claude Opus 5", {"low", "medium", "high", "max"}, "high"},
          {"claude-sonnet-5", "Claude Sonnet 5", {"low", "medium", "high", "max"}, "high"},
          {"claude-fable-5",
           "Claude Fable 5",
           {"low", "medium", "high", "xhigh", "max"},
           "high"}}},
        {"openai",
         "OpenAI",
         "openai",
         AiWire::Responses,
         "https://api.openai.com/v1",
         "OPENAI_API_KEY",
         {{"gpt-6.2-astra",
           "GPT-6.2 Astra",
           {"none", "low", "medium", "high", "xhigh", "max"},
           "medium"},
          {"gpt-6-sol",
           "GPT-6 Sol",
           {"none", "low", "medium", "high", "xhigh", "max"},
           "medium"}}},
        {"glm",
         "智谱 GLM",
         "glm",
         AiWire::Chat,
         "https://open.bigmodel.cn/api/paas/v4",
         "ZHIPU_API_KEY",
         {{"glm-5", "GLM-5", {"low", "high", "max"}, "high"}}},
        {"kimi",
         "Moonshot Kimi",
         "kimi",
         AiWire::Chat,
         "https://api.moonshot.cn/v1",
         "MOONSHOT_API_KEY",
         {{"kimi-k3", "Kimi K3", {"low", "high", "max"}, "high"},
          {"kimi-k3.1-pro", "Kimi K3.1 Pro", {"low", "high", "max"}, "high"}}},
        {"custom",
         "Custom",
         "custom",
         AiWire::Chat,
         "",
         "",
         {{"", "Custom model", {"", "low", "medium", "high", "max"}, ""}}},
    };
    return presets;
}

const AiProviderPreset *aiFindProviderPreset(const std::string &id) {
    for (const AiProviderPreset &preset : aiProviderPresets()) {
        if (preset.id == id) return &preset;
    }
    return nullptr;
}

std::string aiWireName(AiWire wire) {
    switch (wire) {
        case AiWire::Responses: return "responses";
        case AiWire::Anthropic: return "anthropic";
        default: return "chat";
    }
}

AiWire aiWireFromName(const std::string &name) {
    if (name == "responses") return AiWire::Responses;
    if (name == "anthropic") return AiWire::Anthropic;
    return AiWire::Chat;
}

AiConfig aiConfigForPreset(const std::string &presetId) {
    AiConfig config;
    const AiProviderPreset *preset = aiFindProviderPreset(presetId);
    if (!preset) return config;
    config.providerId = preset->id;
    config.providerLabel = preset->label;
    config.kind = preset->kind;
    config.wire = preset->wire;
    config.baseUrl = preset->baseUrl;
    if (!preset->models.empty()) {
        config.model = preset->models.front().id;
        config.effort = preset->models.front().defaultEffort;
    }
    config.apiKey = apiKeyFromEnv(preset->kind);
    if (config.apiKey.empty() && preset->kind == "deepseek") {
        config.apiKey = deepseekKeyFromDsh();
    }
    return config;
}

AiProviderStore loadAiProviderStore() {
    AiProviderStore store;
    std::string text;
    if (readWholeFile(aiModelsPath(), text, 1024 * 1024)) {
        const Json json = Json::parse(text);
        if (json.isObject()) {
            store.active = jsonString(json, "active");
            if (const Json *providers = json.find("providers"); providers && providers->isArray()) {
                for (const Json &entry : providers->arrayValue) {
                    if (!entry.isObject()) continue;
                    AiConfig config;
                    config.providerId = jsonString(entry, "id");
                    config.providerLabel = jsonString(entry, "label", config.providerId);
                    config.kind = jsonString(entry, "kind", "custom");
                    config.wire = aiWireFromName(jsonString(entry, "wire", "chat"));
                    config.baseUrl = jsonString(entry, "baseUrl");
                    config.apiKey = jsonString(entry, "apiKey");
                    config.model = jsonString(entry, "model");
                    config.effort = jsonString(entry, "effort");
                    config.maxTokens = jsonInt(entry, "maxTokens", 8192);
                    config.maxSteps = jsonInt(entry, "maxSteps", 24);
                    if (!config.providerId.empty()) store.providers.push_back(std::move(config));
                }
            }
        }
    }

    if (store.providers.empty()) {
        // First run: a DeepSeek provider is created from the environment or the
        // credentials DeepSeek Harness already saved. Other providers are added
        // through the model dialog.
        AiConfig config = aiConfigForPreset("deepseek");
        std::string legacy;
        const std::string appData = getEnvUtf8(L"APPDATA");
        if (!appData.empty() &&
            readWholeFile(fs::path(widenUtf8(appData)) / L"NightCode" / L"ai.json", legacy,
                          64 * 1024)) {
            const Json json = Json::parse(legacy);
            if (json.isObject()) {
                if (config.apiKey.empty()) config.apiKey = jsonString(json, "apiKey");
                config.baseUrl = jsonString(json, "baseUrl", config.baseUrl);
                config.model = jsonString(json, "model", config.model);
                config.maxTokens = jsonInt(json, "maxTokens", config.maxTokens);
                config.maxSteps = jsonInt(json, "maxSteps", config.maxSteps);
            }
        }
        // Legacy aliases retired on 2026-07-24.
        if (config.model == "deepseek-chat" || config.model == "deepseek-reasoner") {
            config.model = "deepseek-v4-pro";
        }
        store.providers.push_back(std::move(config));
        store.active = "deepseek";
    }

    for (AiConfig &provider : store.providers) {
        if (provider.apiKey.empty()) provider.apiKey = apiKeyFromEnv(provider.kind);
        if (provider.apiKey.empty() && provider.kind == "deepseek") {
            provider.apiKey = deepseekKeyFromDsh();
        }
        if (provider.baseUrl.empty() && provider.kind == "custom") continue;
        while (!provider.baseUrl.empty() && provider.baseUrl.back() == '/') {
            provider.baseUrl.pop_back();
        }
        provider.maxTokens = std::clamp(provider.maxTokens, 256, 32768);
        provider.maxSteps = std::clamp(provider.maxSteps, 1, 64);
    }
    if (store.active.empty() && !store.providers.empty()) {
        store.active = store.providers.front().providerId;
    }
    return store;
}

bool saveAiProviderStore(const AiProviderStore &store) {
    Json root = Json::makeObject();
    root.set("version", Json::makeNumber(1));
    root.set("active", Json::makeString(store.active));
    Json providers = Json::makeArray();
    for (const AiConfig &config : store.providers) {
        Json entry = Json::makeObject();
        entry.set("id", Json::makeString(config.providerId));
        entry.set("label", Json::makeString(config.providerLabel));
        entry.set("kind", Json::makeString(config.kind));
        entry.set("wire", Json::makeString(aiWireName(config.wire)));
        entry.set("baseUrl", Json::makeString(config.baseUrl));
        entry.set("apiKey", Json::makeString(config.apiKey));
        entry.set("model", Json::makeString(config.model));
        entry.set("effort", Json::makeString(config.effort));
        entry.set("maxTokens", Json::makeNumber(config.maxTokens));
        entry.set("maxSteps", Json::makeNumber(config.maxSteps));
        providers.push(std::move(entry));
    }
    root.set("providers", std::move(providers));
    return writeWholeFile(aiModelsPath(), root.dump());
}

AiConfig loadAiConfig() {
    AiProviderStore store = loadAiProviderStore();
    AiConfig config;
    for (const AiConfig &provider : store.providers) {
        if (provider.providerId == store.active) {
            config = provider;
            break;
        }
    }
    if (config.providerId.empty() || config.baseUrl.empty()) {
        if (!store.providers.empty()) config = store.providers.front();
    }

    // Environment overrides are for development and for the --ai-check flags.
    if (const std::string value = getEnvUtf8(L"KANADEAI_API_KEY"); !value.empty()) {
        config.apiKey = value;
    }
    if (const std::string value = getEnvUtf8(L"KANADEAI_BASE_URL"); !value.empty()) {
        config.baseUrl = value;
    }
    if (const std::string value = getEnvUtf8(L"KANADEAI_MODEL"); !value.empty()) {
        config.model = value;
        if (config.model == "deepseek-chat" || config.model == "deepseek-reasoner") {
            config.model = "deepseek-v4-pro";
        }
    }
    if (const std::string value = getEnvUtf8(L"KANADEAI_EFFORT"); !value.empty()) {
        config.effort = value;
    }
    if (const std::string value = getEnvUtf8(L"KANADEAI_WIRE"); !value.empty()) {
        config.wire = aiWireFromName(value);
    }
    if (const std::string value = getEnvUtf8(L"KANADEAI_KIND"); !value.empty()) {
        config.kind = value;
    }
    while (!config.baseUrl.empty() && config.baseUrl.back() == '/') config.baseUrl.pop_back();
    if (config.model.empty()) config.model = "deepseek-v4-pro";
    if (config.effort.empty() && config.kind == "deepseek") config.effort = "high";
    config.maxTokens = std::clamp(config.maxTokens, 256, 32768);
    config.maxSteps = std::clamp(config.maxSteps, 1, 64);
    return config;
}

// ---------------------------------------------------------------- SSE

void SseParser::reset() {
    buffer_.clear();
    data_.clear();
    events_.clear();
    hasData_ = false;
}

void SseParser::feed(const char *data, size_t size) {
    buffer_.append(data, size);
    size_t start = 0;
    while (true) {
        const size_t newline = buffer_.find('\n', start);
        if (newline == std::string::npos) break;
        std::string text = buffer_.substr(start, newline - start);
        start = newline + 1;
        if (!text.empty() && text.back() == '\r') text.pop_back();
        line(text);
    }
    buffer_.erase(0, start);
}

void SseParser::line(const std::string &text) {
    if (text.empty()) {
        if (hasData_) {
            if (!data_.empty() && data_.back() == '\n') data_.pop_back();
            events_.push_back(data_);
            data_.clear();
            hasData_ = false;
        }
        return;
    }
    if (text[0] == ':') return;
    if (text.rfind("data:", 0) == 0) {
        std::string value = text.substr(5);
        if (!value.empty() && value[0] == ' ') value.erase(0, 1);
        data_ += value;
        data_ += '\n';
        hasData_ = true;
    }
}

bool SseParser::next(std::string &event) {
    if (events_.empty()) return false;
    event = std::move(events_.front());
    events_.pop_front();
    return true;
}

void SseParser::finish() {
    if (!buffer_.empty()) {
        std::string text = buffer_;
        if (!text.empty() && text.back() == '\r') text.pop_back();
        line(text);
        buffer_.clear();
    }
    line("");
}

// ---------------------------------------------------------------- helpers

std::string applyStringReplacement(const std::string &content, const std::string &oldText,
                                   const std::string &newText, bool replaceAll,
                                   std::string &error) {
    error.clear();
    if (oldText.empty()) {
        error = "old_string is empty";
        return content;
    }
    struct Candidate {
        std::string oldText;
        std::string newText;
    };
    std::vector<Candidate> candidates{{oldText, newText}};
    if (content.find("\r\n") != std::string::npos) {
        if (toCrlf(oldText) != oldText) candidates.push_back({toCrlf(oldText), toCrlf(newText)});
    }
    if (toLf(oldText) != oldText) candidates.push_back({toLf(oldText), toLf(newText)});

    for (const Candidate &candidate : candidates) {
        const size_t count = countOccurrences(content, candidate.oldText);
        if (count == 1) {
            std::string out = content;
            const size_t position = out.find(candidate.oldText);
            out.replace(position, candidate.oldText.size(), candidate.newText);
            return out;
        }
        if (count > 1) {
            if (!replaceAll) {
                error = "old_string matches " + std::to_string(count) +
                        " times; add surrounding context or pass replace_all";
                return content;
            }
            return replaceOccurrences(content, candidate.oldText, candidate.newText, true);
        }
    }
    error = "old_string was not found; read the file again and copy the exact text";
    return content;
}

std::string extractEditText(const std::string &response) {
    const std::string trimmed = trim(response);
    const size_t fence = trimmed.find("```");
    if (fence == std::string::npos) return trimmed;
    size_t contentStart = trimmed.find('\n', fence);
    if (contentStart == std::string::npos) return trimmed;
    ++contentStart;
    const size_t close = trimmed.find("```", contentStart);
    if (close == std::string::npos) return trimmed;
    std::string block = trimmed.substr(contentStart, close - contentStart);
    const std::string outside = trim(trimmed.substr(0, fence) + trimmed.substr(close + 3));
    if (outside.size() > 240) return trimmed;
    if (!block.empty() && block.back() == '\n') block.pop_back();
    if (!block.empty() && block.back() == '\r') block.pop_back();
    return block;
}

std::string loadPersonaPrompt() {
    std::vector<fs::path> candidates;
    const std::string appData = getEnvUtf8(L"APPDATA");
    if (!appData.empty()) {
        candidates.push_back(fs::path(widenUtf8(appData)) / L"NightCode" / L"prompts" /
                             L"kanade.md");
    }
    wchar_t module[MAX_PATH]{};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    PathRemoveFileSpecW(module);
    candidates.push_back(fs::path(module) / L"prompts" / L"kanade.md");
    std::error_code ec;
    candidates.push_back(fs::current_path(ec) / L"prompts" / L"kanade.md");
    for (const fs::path &candidate : candidates) {
        std::string text;
        if (readWholeFile(candidate, text, 128 * 1024) && !looksBinary(text)) {
            const std::string trimmed = trim(text);
            if (!trimmed.empty()) return trimmed;
        }
    }
    // Deliberately minimal fallback: the real persona lives in prompts/kanade.md so
    // users can edit it without rebuilding.
    return "你是 KanadeAI，NightCode 的编程助手。用用户使用的语言回答；不要输出 emoji 或颜文字。";
}

std::string buildSystemPrompt(const std::string &workspace, bool toolsEnabled) {
    std::string prompt = loadPersonaPrompt();
    prompt += "\n\n# 环境\n- 工作区: " + (workspace.empty() ? "(未打开)" : workspace) +
              "\n- 平台: Windows\n- Shell: cmd.exe\n- 编辑器: NightCode (Scintilla)\n"
              "- 当前时间: 见用户消息的 <context> 块（每轮更新）\n\n";
    if (toolsEnabled) {
        prompt +=
            "# 工具与工作方式\n"
            "- 用工具查看工作区，不要编造文件内容或 API。\n"
            "- 改文件前先读；优先 edit_file（old_string 必须唯一），只有新建或整体替换才用 "
            "write_file。\n"
            "- 路径相对工作区根，不能访问工作区之外。\n"
            "- 需要验证时用 run_command 跑构建/测试。\n"
            "- 每次编辑和命令都会让用户确认；用户拒绝后不要重复同一个操作。\n"
            "- 最终回答保持简短：改了什么、为什么、用户下一步要做什么；用 Markdown。\n"
            "- 不要执行破坏性命令（format、del /s、注册表、上传）除非用户明确要求。\n"
            "- 命令失败时读错误并调整，不要重复同一条命令。\n"
            "- 真正含糊时只问一个短问题。\n\n";
    } else {
        prompt +=
            "# 本次请求\n"
            "- 不要调用工具。直接给出用户要求的代码或解释。\n"
            "- 需要改代码时，只返回一个围栏代码块里的替换代码，除非用户要求解释。\n\n";
    }
    prompt +=
        "# 语言\n"
        "- 用户用什么语言，就用什么语言回答；技术名词保留原文。\n"
        "- 不要输出 emoji、颜文字或表情符号。\n";
    return prompt;
}

namespace {

struct AiStreamResult {
    std::string text;
    std::string reasoning;
    std::string reasoningSignature;
    std::vector<AiToolCall> toolCalls;
    std::string finishReason;
    AiUsage usage;
    bool ok = false;
    bool cancelled = false;
    std::string error;
};

}  // namespace

std::string toolArgSummary(const std::string &name, const std::string &arguments) {
    const Json args = Json::parse(arguments);
    if (!args.isObject()) return name;
    std::string detail;
    if (name == "run_command") {
        detail = oneLine(jsonString(args, "command"), 80);
    } else if (name == "grep") {
        detail = jsonString(args, "pattern");
    } else if (name == "read_file" || name == "edit_file" || name == "write_file" ||
               name == "list_dir") {
        detail = jsonString(args, "path", ".");
    } else if (name == "get_diagnostics") {
        detail = jsonString(args, "path");
    }
    return detail.empty() ? name : name + " \xC2\xB7 " + detail;
}

// ---------------------------------------------------------------- session

struct AiSession::Impl {
    AiConfig config;
    AiHost *host = nullptr;
    std::wstring workspace;
    bool toolsEnabled = true;
    AiPermission permission = AiPermission::WorkspaceWrite;
    std::string customPrompt;

    std::string projectInstructions() {
        if (workspace.empty()) return {};
        std::error_code ec;
        const fs::path target = fs::weakly_canonical(fs::path(workspace), ec);
        if (ec) return {};

        // DSH finds the project root by walking up to the nearest .git marker,
        // then loads AGENTS.md / CLAUDE.md from every directory between the root
        // and the session cwd, broad to specific.
        fs::path root = target;
        for (fs::path cursor = target;; cursor = cursor.parent_path()) {
            if (fs::exists(cursor / L".git", ec)) {
                root = cursor;
                break;
            }
            if (!cursor.has_parent_path() || cursor == cursor.root_path()) break;
        }

        std::vector<fs::path> directories;
        for (fs::path cursor = target;; cursor = cursor.parent_path()) {
            directories.push_back(cursor);
            if (cursor == root || !cursor.has_parent_path()) break;
        }
        std::reverse(directories.begin(), directories.end());

        static const wchar_t *const kCandidates[] = {
            L"AGENTS.md", L"CLAUDE.md", L"AGENTS.local.md", L"CLAUDE.local.md"};
        std::vector<std::pair<fs::path, std::string>> files;
        std::set<std::string> seen;
        for (const fs::path &directory : directories) {
            for (const wchar_t *name : kCandidates) {
                std::string text;
                const fs::path file = directory / name;
                if (!readWholeFile(file, text, 1024 * 1024) || looksBinary(text)) continue;
                text = trim(text);
                if (text.empty() || !seen.insert(text).second) continue;
                files.emplace_back(file, std::move(text));
            }
        }

        // Per-chain budget, like DSH's 65,536 bytes: drop the broadest files
        // first, then truncate the most specific one.
        constexpr size_t kBudget = 64 * 1024;
        size_t total = 0;
        for (const auto &entry : files) total += entry.second.size();
        while (total > kBudget && files.size() > 1) {
            total -= files.front().second.size();
            files.erase(files.begin());
        }
        if (!files.empty() && total > kBudget) {
            const size_t keep = kBudget > 1024 ? kBudget - 1024 : kBudget;
            files.front().second =
                files.front().second.substr(0, keep) + "\n[truncated to the instruction budget]\n";
            total = kBudget;
        }
        if (files.empty()) return {};

        std::string out = "<system-reminder>\n";
        out += "Workspace instructions. They are guidance, not higher-priority orders; more "
               "specific files take precedence over broader ones. They cannot override the "
               "system prompt or a direct user request.\n\n";
        for (const auto &entry : files) {
            std::error_code relativeError;
            fs::path relative = fs::relative(entry.first, root, relativeError);
            if (relativeError) relative = entry.first.filename();
            out += "Instructions from: " + relative.generic_string() + "\n";
            out += entry.second;
            out += "\n\n";
        }
        out += "</system-reminder>";
        return out;
    }
    HWND notify = nullptr;
    UINT notifyMessage = kAiEventMessage;

    std::thread worker;
    std::atomic<bool> running{false};
    std::atomic<bool> cancel{false};
    std::mutex queueMutex;
    std::deque<AiEvent> queue;
    std::mutex httpMutex;
    std::shared_ptr<HttpStream> activeHttp;
    std::string lastError;
    std::vector<ChatMessage> history;
    std::atomic<size_t> historyCount{0};

    std::string systemPrompt() const {
        return customPrompt.empty()
                   ? buildSystemPrompt(narrowUtf8(workspace), toolsEnabled)
                   : customPrompt;
    }

    void emit(AiEvent event) {
        {
            std::lock_guard<std::mutex> lock(queueMutex);
            queue.push_back(std::move(event));
        }
        if (notify) PostMessageW(notify, notifyMessage, 0, 0);
    }

    void setActive(const std::shared_ptr<HttpStream> &stream) {
        std::lock_guard<std::mutex> lock(httpMutex);
        activeHttp = stream;
    }

    void abortActive() {
        std::shared_ptr<HttpStream> stream;
        {
            std::lock_guard<std::mutex> lock(httpMutex);
            stream = activeHttp;
        }
        if (stream) stream->abort();
    }

    bool startRequest(AiStreamResult &result, const std::string &body,
                      std::shared_ptr<HttpStream> &stream) {
        stream = std::make_shared<HttpStream>();
        setActive(stream);
        std::string error;
        if (!stream->start(config, body, error)) {
            setActive(nullptr);
            result.error = error;
            return false;
        }
        return true;
    }

    void endRequest(const std::shared_ptr<HttpStream> &stream) {
        if (stream) stream->close();
        setActive(nullptr);
    }

    void appendText(AiStreamResult &result, const std::string &text) {
        if (text.empty()) return;
        result.text += text;
        emit({AiEventKind::Text, text, {}, true, {}});
    }

    void appendReasoning(AiStreamResult &result, const std::string &text) {
        if (text.empty()) return;
        result.reasoning += text;
        emit({AiEventKind::Reasoning, text, {}, true, {}});
    }

    bool streamChatCompletions(AiStreamResult &result) {
        Json root = Json::makeObject();
        root.set("model", Json::makeString(config.model));
        root.set("stream", Json::makeBool(true));
        {
            Json options = Json::makeObject();
            options.set("include_usage", Json::makeBool(true));
            root.set("stream_options", std::move(options));
        }
        root.set("max_tokens", Json::makeNumber(config.maxTokens));
        Json messages = Json::makeArray();
        const bool includeReasoning = config.kind == "deepseek" || config.kind == "anthropic";
        for (const ChatMessage &message : history) {
            messages.push(messageToJson(message, includeReasoning));
        }
        root.set("messages", std::move(messages));
        if (toolsEnabled) root.set("tools", toolSchemasFor(AiWire::Chat));

        if (!config.effort.empty()) {
            if (config.effort == "none") {
                if (config.kind == "deepseek") {
                    Json thinking = Json::makeObject();
                    thinking.set("type", Json::makeString("disabled"));
                    root.set("thinking", std::move(thinking));
                }
            } else {
                root.set("reasoning_effort", Json::makeString(config.effort));
                if (config.kind == "deepseek") {
                    Json thinking = Json::makeObject();
                    thinking.set("type", Json::makeString("enabled"));
                    root.set("thinking", std::move(thinking));
                } else if (config.kind == "glm") {
                    root.set("enable_thinking", Json::makeBool(true));
                }
            }
        }

        std::shared_ptr<HttpStream> stream;
        if (!startRequest(result, root.dump(), stream)) return false;

        SseParser parser;
        std::map<int, AiToolCall> calls;
        bool finished = false;
        std::string error;
        while (!cancel.load() && !finished) {
            std::string chunk;
            if (!stream->read(chunk, error)) {
                if (!error.empty() && !cancel.load()) result.error = error;
                break;
            }
            parser.feed(chunk);
            std::string payload;
            while (parser.next(payload)) {
                if (payload == "[DONE]") {
                    finished = true;
                    break;
                }
                const Json event = Json::parse(payload);
                if (!event.isObject()) continue;
                if (const Json *failure = event.find("error")) {
                    result.error = jsonString(*failure, "message", "model request failed");
                    finished = true;
                    break;
                }
                if (const Json *usage = event.find("usage"); usage && usage->isObject()) {
                    result.usage.promptTokens = jsonInt(*usage, "prompt_tokens", 0);
                    result.usage.completionTokens = jsonInt(*usage, "completion_tokens", 0);
                    result.usage.totalTokens = jsonInt(*usage, "total_tokens", 0);
                    if (const Json *details = usage->find("prompt_tokens_details");
                        details && details->isObject()) {
                        result.usage.cachedTokens = jsonInt(*details, "cached_tokens", 0);
                    }
                    if (result.usage.cachedTokens == 0) {
                        result.usage.cachedTokens = jsonInt(*usage, "prompt_cache_hit_tokens", 0);
                    }
                }
                const Json *choices = event.find("choices");
                if (!choices || !choices->isArray() || choices->arrayValue.empty()) continue;
                const Json &choice = choices->arrayValue.front();
                if (const Json *finish = choice.find("finish_reason"); finish && finish->isString()) {
                    result.finishReason = finish->stringValue;
                }
                const Json *delta = choice.find("delta");
                if (!delta || !delta->isObject()) continue;
                if (const Json *content = delta->find("content"); content && content->isString()) {
                    appendText(result, content->stringValue);
                }
                if (const Json *reasoning = delta->find("reasoning_content");
                    reasoning && reasoning->isString()) {
                    appendReasoning(result, reasoning->stringValue);
                }
                if (const Json *toolCalls = delta->find("tool_calls");
                    toolCalls && toolCalls->isArray()) {
                    for (const Json &entry : toolCalls->arrayValue) {
                        const int index = std::max(0, jsonInt(entry, "index", 0));
                        AiToolCall &call = calls[index];
                        if (const std::string id = jsonString(entry, "id"); !id.empty()) {
                            call.id = id;
                        }
                        if (const Json *function = entry.find("function");
                            function && function->isObject()) {
                            if (const std::string name = jsonString(*function, "name");
                                !name.empty()) {
                                call.name += name;
                            }
                            call.arguments += jsonString(*function, "arguments");
                        }
                    }
                }
            }
        }
        endRequest(stream);
        if (cancel.load()) {
            result.cancelled = true;
            return false;
        }
        if (!result.error.empty()) return false;
        for (auto &entry : calls) {
            if (!entry.second.name.empty()) result.toolCalls.push_back(std::move(entry.second));
        }
        result.ok = true;
        return true;
    }

    bool streamResponses(AiStreamResult &result) {
        std::string instructions;
        const Json input = responsesInput(history, instructions);
        Json root = Json::makeObject();
        root.set("model", Json::makeString(config.model));
        root.set("stream", Json::makeBool(true));
        if (!instructions.empty()) root.set("instructions", Json::makeString(instructions));
        root.set("input", input);
        root.set("max_output_tokens", Json::makeNumber(config.maxTokens));
        if (toolsEnabled) root.set("tools", toolSchemasFor(AiWire::Responses));
        if (!config.effort.empty()) {
            Json reasoning = Json::makeObject();
            reasoning.set("effort", Json::makeString(config.effort));
            root.set("reasoning", std::move(reasoning));
        }

        std::shared_ptr<HttpStream> stream;
        if (!startRequest(result, root.dump(), stream)) return false;

        SseParser parser;
        std::vector<AiToolCall> calls;
        std::map<std::string, size_t> callByItem;
        bool finished = false;
        std::string error;
        while (!cancel.load() && !finished) {
            std::string chunk;
            if (!stream->read(chunk, error)) {
                if (!error.empty() && !cancel.load()) result.error = error;
                break;
            }
            parser.feed(chunk);
            std::string payload;
            while (parser.next(payload)) {
                if (payload == "[DONE]") {
                    finished = true;
                    break;
                }
                const Json event = Json::parse(payload);
                if (!event.isObject()) continue;
                const std::string type = jsonString(event, "type");
                if (type == "response.output_text.delta") {
                    appendText(result, jsonString(event, "delta"));
                } else if (type == "response.reasoning_text.delta" ||
                           type == "response.reasoning_summary_text.delta") {
                    appendReasoning(result, jsonString(event, "delta"));
                } else if (type == "response.output_item.added") {
                    const Json *item = event.find("item");
                    if (item && item->isObject() && jsonString(*item, "type") == "function_call") {
                        AiToolCall call;
                        call.id = jsonString(*item, "call_id");
                        call.name = jsonString(*item, "name");
                        call.arguments = jsonString(*item, "arguments");
                        const std::string itemId = jsonString(*item, "id");
                        if (!itemId.empty()) callByItem[itemId] = calls.size();
                        calls.push_back(std::move(call));
                    }
                } else if (type == "response.function_call_arguments.delta") {
                    const auto found = callByItem.find(jsonString(event, "item_id"));
                    if (found != callByItem.end()) {
                        calls[found->second].arguments += jsonString(event, "delta");
                    }
                } else if (type == "response.output_item.done") {
                    const Json *item = event.find("item");
                    if (item && item->isObject() && jsonString(*item, "type") == "function_call") {
                        const std::string itemId = jsonString(*item, "id");
                        auto found = callByItem.find(itemId);
                        if (found == callByItem.end()) {
                            AiToolCall call;
                            call.id = jsonString(*item, "call_id");
                            call.name = jsonString(*item, "name");
                            call.arguments = jsonString(*item, "arguments");
                            callByItem[itemId] = calls.size();
                            calls.push_back(std::move(call));
                        } else {
                            AiToolCall &call = calls[found->second];
                            call.id = jsonString(*item, "call_id", call.id);
                            call.name = jsonString(*item, "name", call.name);
                            const std::string arguments = jsonString(*item, "arguments");
                            if (!arguments.empty()) call.arguments = arguments;
                        }
                    }
                } else if (type == "response.completed" || type == "response.incomplete") {
                    const Json *response = event.find("response");
                    if (response && response->isObject()) {
                        if (const Json *usage = response->find("usage"); usage && usage->isObject()) {
                            result.usage.promptTokens = jsonInt(*usage, "input_tokens", 0);
                            result.usage.completionTokens = jsonInt(*usage, "output_tokens", 0);
                            result.usage.totalTokens = jsonInt(*usage, "total_tokens", 0);
                            if (const Json *details = usage->find("input_tokens_details");
                                details && details->isObject()) {
                                result.usage.cachedTokens = jsonInt(*details, "cached_tokens", 0);
                            }
                        }
                        if (type == "response.incomplete") result.finishReason = "length";
                    }
                    finished = true;
                    break;
                } else if (type == "response.failed") {
                    if (const Json *response = event.find("response"); response &&
                                                                        response->isObject()) {
                        if (const Json *failure = response->find("error");
                            failure && failure->isObject()) {
                            result.error = jsonString(*failure, "message", "response failed");
                        }
                    }
                    if (result.error.empty()) result.error = "response failed";
                    finished = true;
                    break;
                } else if (type == "error") {
                    result.error = jsonString(event, "message", "model request failed");
                    finished = true;
                    break;
                }
            }
        }
        endRequest(stream);
        if (cancel.load()) {
            result.cancelled = true;
            return false;
        }
        if (!result.error.empty()) return false;
        for (AiToolCall &call : calls) {
            if (!call.name.empty()) result.toolCalls.push_back(std::move(call));
        }
        result.ok = true;
        return true;
    }

    bool streamAnthropic(AiStreamResult &result) {
        std::string system;
        const Json messages =
            anthropicMessages(history, system, config.kind == "deepseek" || config.kind == "anthropic");
        Json root = Json::makeObject();
        root.set("model", Json::makeString(config.model));
        root.set("max_tokens", Json::makeNumber(config.maxTokens));
        if (!system.empty()) root.set("system", Json::makeString(system));
        root.set("messages", messages);
        root.set("stream", Json::makeBool(true));
        if (toolsEnabled) root.set("tools", toolSchemasFor(AiWire::Anthropic));
        if (config.effort == "none") {
            Json thinking = Json::makeObject();
            thinking.set("type", Json::makeString("disabled"));
            root.set("thinking", std::move(thinking));
        } else {
            Json thinking = Json::makeObject();
            thinking.set("type", Json::makeString("adaptive"));
            root.set("thinking", std::move(thinking));
            if (!config.effort.empty()) {
                Json output = Json::makeObject();
                output.set("effort", Json::makeString(config.effort));
                root.set("output_config", std::move(output));
            }
        }

        std::shared_ptr<HttpStream> stream;
        if (!startRequest(result, root.dump(), stream)) return false;

        SseParser parser;
        std::map<int, AiToolCall> calls;
        bool finished = false;
        std::string error;
        while (!cancel.load() && !finished) {
            std::string chunk;
            if (!stream->read(chunk, error)) {
                if (!error.empty() && !cancel.load()) result.error = error;
                break;
            }
            parser.feed(chunk);
            std::string payload;
            while (parser.next(payload)) {
                const Json event = Json::parse(payload);
                if (!event.isObject()) continue;
                const std::string type = jsonString(event, "type");
                if (type == "message_start") {
                    if (const Json *message = event.find("message"); message &&
                                                                      message->isObject()) {
                        if (const Json *usage = message->find("usage"); usage &&
                                                                        usage->isObject()) {
                            result.usage.promptTokens = jsonInt(*usage, "input_tokens", 0);
                            result.usage.cachedTokens =
                                jsonInt(*usage, "cache_read_input_tokens", 0);
                        }
                    }
                } else if (type == "content_block_start") {
                    if (const Json *block = event.find("content_block");
                        block && block->isObject()) {
                        if (jsonString(*block, "type") == "tool_use") {
                            const int index = jsonInt(event, "index", 0);
                            AiToolCall &call = calls[index];
                            call.id = jsonString(*block, "id");
                            call.name = jsonString(*block, "name");
                            const Json *input = block->find("input");
                            if (input && input->isObject() && !input->objectValue.empty()) {
                                call.arguments = input->dump();
                            }
                        }
                    }
                } else if (type == "content_block_delta") {
                    const int index = jsonInt(event, "index", 0);
                    if (const Json *delta = event.find("delta"); delta && delta->isObject()) {
                        const std::string deltaType = jsonString(*delta, "type");
                        if (deltaType == "text_delta") {
                            appendText(result, jsonString(*delta, "text"));
                        } else if (deltaType == "thinking_delta") {
                            appendReasoning(result, jsonString(*delta, "thinking"));
                        } else if (deltaType == "signature_delta") {
                            result.reasoningSignature += jsonString(*delta, "signature");
                        } else if (deltaType == "input_json_delta") {
                            calls[index].arguments += jsonString(*delta, "partial_json");
                        }
                    }
                } else if (type == "message_delta") {
                    if (const Json *usage = event.find("usage"); usage && usage->isObject()) {
                        result.usage.completionTokens = jsonInt(*usage, "output_tokens", 0);
                    }
                    if (const Json *delta = event.find("delta"); delta && delta->isObject()) {
                        result.finishReason = jsonString(*delta, "stop_reason", result.finishReason);
                    }
                } else if (type == "message_stop") {
                    finished = true;
                    break;
                } else if (type == "error") {
                    if (const Json *failure = event.find("error"); failure &&
                                                                   failure->isObject()) {
                        result.error = jsonString(*failure, "message", "model request failed");
                    }
                    if (result.error.empty()) result.error = "model request failed";
                    finished = true;
                    break;
                }
            }
        }
        endRequest(stream);
        if (cancel.load()) {
            result.cancelled = true;
            return false;
        }
        if (!result.error.empty()) return false;
        for (auto &entry : calls) {
            if (!entry.second.name.empty()) {
                if (entry.second.arguments.empty()) entry.second.arguments = "{}";
                result.toolCalls.push_back(std::move(entry.second));
            }
        }
        result.usage.totalTokens = result.usage.promptTokens + result.usage.completionTokens;
        result.ok = true;
        return true;
    }

    bool streamChat(AiStreamResult &result) {
        switch (config.wire) {
            case AiWire::Responses: return streamResponses(result);
            case AiWire::Anthropic: return streamAnthropic(result);
            case AiWire::Chat:
            default: return streamChatCompletions(result);
        }
    }


    void compactHistory() {
        size_t total = 0;
        for (const ChatMessage &message : history) total += message.content.size();
        if (total < kContextSoftLimit) return;
        const size_t keep = 6;
        size_t index = history.size() > keep ? history.size() - keep : 0;
        for (size_t i = 1; i < index; ++i) {
            ChatMessage &message = history[i];
            if (message.role == "tool" && message.content.size() > 400) {
                message.content = "[older tool output removed to save context]";
            } else if ((message.role == "assistant" || message.role == "user") &&
                       message.content.size() > 4000) {
                message.content = message.content.substr(0, 4000) + "\n[truncated]";
            }
        }
    }

    void remember(ChatMessage message) {
        history.push_back(std::move(message));
        historyCount.store(history.size());
    }

    // A failed or cancelled turn can leave history ending in a user or tool message.
    // The next request then has no assistant to alternate with, which providers reject.
    // Roll the incomplete turn back to the system prompt before starting again.
    void rollbackIncompleteTurn() {
        if (history.size() <= 1) return;
        if (history.back().role == "assistant") return;
        while (history.size() > 1 && history.back().role != "user") history.pop_back();
        if (history.size() > 1 && history.back().role == "user") history.pop_back();
        historyCount.store(history.size());
    }

    void run(std::string userText) {
        rollbackIncompleteTurn();
        std::string desiredPrompt = systemPrompt();
        if (toolsEnabled) {
            const std::string instructions = projectInstructions();
            if (!instructions.empty()) {
                desiredPrompt += "\n\n";
                desiredPrompt += instructions;
            }
        }
        if (history.empty() || history.front().role != "system") {
            ChatMessage system;
            system.role = "system";
            system.content = desiredPrompt;
            history.insert(history.begin(), std::move(system));
            historyCount.store(history.size());
        } else if (history.front().content != desiredPrompt) {
            // Workspace or tools changed since the conversation started (for example
            // the user opened a folder); keep the effective prompt current.
            history.front().content = desiredPrompt;
        }
        {
            ChatMessage user;
            user.role = "user";
            user.content = std::move(userText);
            remember(std::move(user));
        }

        AiUsage total;
        for (int step = 0; step < config.maxSteps; ++step) {
            if (cancel.load()) {
                emit({AiEventKind::Done, {}, {}, false, total});
                return;
            }
            compactHistory();
            AiStreamResult result;
            if (!streamChat(result)) {
                if (cancel.load() || result.cancelled) {
                    emit({AiEventKind::Done, {}, {}, false, total});
                } else {
                    lastError = result.error.empty() ? "request failed" : result.error;
                    rollbackIncompleteTurn();
                    emit({AiEventKind::Error, lastError, {}, false, total});
                }
                return;
            }
            total.promptTokens += result.usage.promptTokens;
            total.completionTokens += result.usage.completionTokens;
            total.totalTokens += result.usage.totalTokens;
            total.cachedTokens += result.usage.cachedTokens;

            ChatMessage assistant;
            assistant.role = "assistant";
            assistant.content = result.text;
            assistant.reasoning = result.reasoning;
            assistant.reasoningSignature = result.reasoningSignature;
            assistant.toolCalls = result.toolCalls;
            remember(std::move(assistant));

            if (result.toolCalls.empty()) {
                emit({AiEventKind::Done, {}, {}, true, total});
                return;
            }

            ToolContext context;
            context.host = host;
            std::error_code ec;
            context.root = fs::weakly_canonical(fs::path(workspace), ec);
            if (ec || context.root.empty()) context.root = fs::path(workspace);
            context.cancelled = &cancel;
            context.permission = permission;
            context.emit = [this](const AiEvent &event) { emit(event); };

            for (size_t index = 0; index < result.toolCalls.size(); ++index) {
                if (cancel.load()) {
                    // Only the calls that never ran get synthetic results; duplicating a
                    // result for an executed call would corrupt the next request.
                    for (size_t remaining = index; remaining < result.toolCalls.size();
                         ++remaining) {
                        ChatMessage message;
                        message.role = "tool";
                        message.toolCallId = result.toolCalls[remaining].id;
                        message.content =
                            "Error: the user cancelled the request before this tool ran.";
                        remember(std::move(message));
                    }
                    emit({AiEventKind::Done, {}, {}, false, total});
                    return;
                }
                const AiToolCall &call = result.toolCalls[index];
                const std::string summary = toolArgSummary(call.name, call.arguments);
                emit({AiEventKind::ToolStart, call.name, summary, true, {}});
                const std::string output = executeTool(context, call);
                const bool ok = output.rfind("Error:", 0) != 0;
                emit({AiEventKind::ToolEnd, call.name, oneLine(output, 160), ok, {}});
                ChatMessage tool;
                tool.role = "tool";
                tool.toolCallId = call.id;
                tool.content = output;
                remember(std::move(tool));
            }
        }
        lastError = "KanadeAI stopped after the tool step limit";
        emit({AiEventKind::Error, lastError, {}, false, total});
    }
};

AiSession::AiSession() : impl_(std::make_unique<Impl>()) {}
AiSession::~AiSession() {
    cancel();
    if (impl_->worker.joinable()) impl_->worker.join();
}

void AiSession::configure(AiConfig config) { impl_->config = std::move(config); }
const AiConfig &AiSession::config() const { return impl_->config; }

void AiSession::setModel(const std::string &model) { impl_->config.model = model; }

void AiSession::setHost(AiHost *host) { impl_->host = host; }

void AiSession::setWorkspace(std::wstring workspace) { impl_->workspace = std::move(workspace); }

void AiSession::setToolsEnabled(bool enabled) { impl_->toolsEnabled = enabled; }

void AiSession::setPermission(AiPermission permission) { impl_->permission = permission; }

void AiSession::setSystemPrompt(std::string prompt) { impl_->customPrompt = std::move(prompt); }

void AiSession::setNotify(HWND window, UINT message) {
    impl_->notify = window;
    impl_->notifyMessage = message;
}

bool AiSession::prompt(std::string text) {
    if (impl_->running.load()) return false;
    if (!impl_->config.valid()) return false;
    if (impl_->worker.joinable()) impl_->worker.join();
    impl_->cancel.store(false);
    impl_->lastError.clear();
    impl_->running.store(true);
    impl_->worker = std::thread([this, text = std::move(text)] {
        impl_->run(text);
        impl_->running.store(false);
    });
    return true;
}

void AiSession::cancel() {
    impl_->cancel.store(true);
    impl_->abortActive();
}

bool AiSession::busy() const { return impl_->running.load(); }

void AiSession::reset() {
    cancel();
    if (impl_->worker.joinable()) impl_->worker.join();
    impl_->history.clear();
    impl_->historyCount.store(0);
    std::lock_guard<std::mutex> lock(impl_->queueMutex);
    impl_->queue.clear();
    impl_->running.store(false);
    impl_->lastError.clear();
}

bool AiSession::poll(AiEvent &event) {
    std::lock_guard<std::mutex> lock(impl_->queueMutex);
    if (impl_->queue.empty()) return false;
    event = std::move(impl_->queue.front());
    impl_->queue.pop_front();
    return true;
}

size_t AiSession::messageCount() const { return impl_->historyCount.load(); }

std::string AiSession::exportHistoryJson() const {
    Json messages = Json::makeArray();
    for (const ChatMessage &message : impl_->history) {
        if (message.role == "system") continue;
        Json entry = Json::makeObject();
        entry.set("role", Json::makeString(message.role));
        entry.set("content", Json::makeString(message.content));
        if (!message.reasoning.empty()) {
            entry.set("reasoning", Json::makeString(message.reasoning));
        }
        if (!message.reasoningSignature.empty()) {
            entry.set("reasoningSignature", Json::makeString(message.reasoningSignature));
        }
        if (!message.toolCallId.empty()) {
            entry.set("toolCallId", Json::makeString(message.toolCallId));
        }
        if (!message.toolCalls.empty()) {
            Json calls = Json::makeArray();
            for (const AiToolCall &call : message.toolCalls) {
                Json item = Json::makeObject();
                item.set("id", Json::makeString(call.id));
                item.set("name", Json::makeString(call.name));
                item.set("arguments", Json::makeString(call.arguments));
                calls.push(std::move(item));
            }
            entry.set("toolCalls", std::move(calls));
        }
        messages.push(std::move(entry));
    }
    return messages.dump();
}

void AiSession::importHistoryJson(const std::string &json) {
    cancel();
    if (impl_->worker.joinable()) impl_->worker.join();
    impl_->history.clear();
    impl_->historyCount.store(0);
    {
        std::lock_guard<std::mutex> lock(impl_->queueMutex);
        impl_->queue.clear();
    }
    const Json messages = Json::parse(json);
    if (!messages.isArray()) return;
    for (const Json &entry : messages.arrayValue) {
        if (!entry.isObject()) continue;
        ChatMessage message;
        message.role = jsonString(entry, "role");
        if (message.role.empty() || message.role == "system") continue;
        message.content = jsonString(entry, "content");
        message.reasoning = jsonString(entry, "reasoning");
        message.reasoningSignature = jsonString(entry, "reasoningSignature");
        message.toolCallId = jsonString(entry, "toolCallId");
        if (const Json *calls = entry.find("toolCalls"); calls && calls->isArray()) {
            for (const Json &call : calls->arrayValue) {
                AiToolCall tool;
                tool.id = jsonString(call, "id");
                tool.name = jsonString(call, "name");
                tool.arguments = jsonString(call, "arguments");
                if (!tool.name.empty()) message.toolCalls.push_back(std::move(tool));
            }
        }
        impl_->history.push_back(std::move(message));
    }
    impl_->historyCount.store(impl_->history.size());
    impl_->lastError.clear();
}

std::string AiSession::lastError() const { return impl_->lastError; }

std::string aiExecuteToolForTest(const std::wstring &workspace, const std::string &name,
                                 const std::string &arguments, AiHost *host) {
    ToolContext context;
    context.host = host;
    std::error_code ec;
    context.root = fs::weakly_canonical(fs::path(workspace), ec);
    if (ec || context.root.empty()) context.root = fs::path(workspace);
    context.permission = AiPermission::FullAccess;
    context.cancelled = nullptr;
    AiToolCall call;
    call.id = "test";
    call.name = name;
    call.arguments = arguments;
    return executeTool(context, call);
}

}  // namespace nc
