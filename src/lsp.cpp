#include "lsp.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "json.hpp"

namespace nc {
namespace {

std::wstring widenAscii(const std::string &text) {
    // The name is historical: paths are UTF-8 end to end, so this is a real
    // decode. The old byte-by-byte widening turned a CJK path into a different
    // path, and the initializer file_ was then never matched.
    if (text.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(),
                        needed);
    return out;
}

std::string narrowAscii(const std::wstring &text) {
    if (text.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0, nullptr,
                                           nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(),
                        needed, nullptr, nullptr);
    return out;
}

// Percent-encodes the characters that cannot appear raw in a URI path.
std::string encodePath(const std::string &path) {
    std::string out;
    for (unsigned char c : path) {
        const bool safe = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                          (c >= '0' && c <= '9') || c == '/' || c == ':' || c == '.' ||
                          c == '-' || c == '_' || c == '~';
        if (safe) {
            out.push_back(static_cast<char>(c));
        } else {
            char buffer[8];
            std::snprintf(buffer, sizeof(buffer), "%%%02X", c);
            out += buffer;
        }
    }
    return out;
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

}  // namespace

std::string LspClient::frame(const std::string &body) {
    char header[64];
    std::snprintf(header, sizeof(header), "Content-Length: %zu\r\n\r\n", body.size());
    return std::string(header) + body;
}

bool LspClient::parseFrames(std::string &buffer, std::vector<std::string> &messages) {
    bool ok = true;
    for (;;) {
        const size_t headerEnd = buffer.find("\r\n\r\n");
        if (headerEnd == std::string::npos) break;

        const size_t contentLengthPos = buffer.find("Content-Length:");
        if (contentLengthPos == std::string::npos || contentLengthPos > headerEnd) {
            // No usable header: the stream cannot be resynchronised, so drop it
            // rather than reinterpret the body as a header later.
            buffer.clear();
            return false;
        }
        const size_t valueStart = contentLengthPos + std::strlen("Content-Length:");
        size_t valueEnd = valueStart;
        while (valueEnd < headerEnd &&
               (buffer[valueEnd] == ' ' || buffer[valueEnd] == '\t')) {
            ++valueEnd;
        }
        size_t digits = valueEnd;
        long long length = 0;
        while (digits < headerEnd && buffer[digits] >= '0' && buffer[digits] <= '9') {
            length = length * 10 + (buffer[digits] - '0');
            ++digits;
        }
        if (digits == valueEnd || length < 0 || length > 64 * 1024 * 1024) {
            buffer.clear();
            return false;
        }

        const size_t bodyStart = headerEnd + 4;
        if (buffer.size() < bodyStart + static_cast<size_t>(length)) break;  // wait for more

        messages.push_back(buffer.substr(bodyStart, static_cast<size_t>(length)));
        buffer.erase(0, bodyStart + static_cast<size_t>(length));
    }
    return ok;
}

std::string LspClient::toUri(const std::wstring &path) {
    std::string narrow = narrowAscii(path);
    std::replace(narrow.begin(), narrow.end(), '\\', '/');
    // A drive path ("D:/...") needs a third slash to become an absolute URI; a
    // UNC path ("//server/share") already has one.
    if (narrow.rfind("//", 0) == 0) return "file:" + encodePath(narrow);
    return "file:///" + encodePath(narrow);
}

std::wstring LspClient::fromUri(const std::string &uri) {
    std::string path = uri;
    const std::string prefix = "file:///";
    if (path.rfind(prefix, 0) == 0) {
        path = path.substr(prefix.size());
    } else if (path.rfind("file://", 0) == 0) {
        // UNC form "file://server/share" -> keep the two leading slashes that the
        // Windows path needs ("\\server\share"); dropping them produced a
        // root-relative path that never matched the document.
        path = "//" + path.substr(7);
    }

    std::string decoded;
    for (size_t i = 0; i < path.size(); ++i) {
        if (path[i] == '%' && i + 2 < path.size()) {
            const int high = hexValue(path[i + 1]);
            const int low = hexValue(path[i + 2]);
            if (high >= 0 && low >= 0) {
                decoded.push_back(static_cast<char>(high * 16 + low));
                i += 2;
                continue;
            }
        }
        decoded.push_back(path[i]);
    }
    std::wstring wide = widenAscii(decoded);
    std::replace(wide.begin(), wide.end(), L'/', L'\\');
    return wide;
}

int LspClient::utf16ToByteOffset(const std::string &utf8Line, int utf16Column) {
    int units = 0;
    int bytes = 0;
    while (bytes < static_cast<int>(utf8Line.size())) {
        if (units >= utf16Column) return bytes;
        const unsigned char lead = static_cast<unsigned char>(utf8Line[bytes]);
        int length = 1;
        int codepoint = lead;
        if ((lead & 0xE0) == 0xC0) {
            length = 2;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
        }
        (void)codepoint;
        units += (length == 4) ? 2 : 1;  // astral planes take two UTF-16 units
        bytes += length;
    }
    return bytes;
}

std::string LspClient::clientCapabilitiesJson() {
    Json completionItem = Json::makeObject();
    // Snippets are advertised so servers may send insertTextFormat 2. The editor
    // still decides how to insert the text; advertising the capability is what
    // makes the server offer snippet edits in the first place.
    completionItem.set("snippetSupport", Json::makeBool(true));
    // Ask for commitCharacters so acceptSuggestionOnCommitCharacter can use the
    // server's own list instead of a guess.
    completionItem.set("commitCharactersSupport", Json::makeBool(true));
    Json completionItemFormats = Json::makeArray();
    completionItemFormats.push(Json::makeString("markdown"));
    completionItemFormats.push(Json::makeString("plaintext"));
    completionItem.set("documentationFormat", completionItemFormats);
    completionItem.set("labelDetailsSupport", Json::makeBool(true));
    // Resolve may fill these four fields for an item that arrived without them.
    Json resolveProperties = Json::makeArray();
    resolveProperties.push(Json::makeString("documentation"));
    resolveProperties.push(Json::makeString("detail"));
    resolveProperties.push(Json::makeString("additionalTextEdits"));
    resolveProperties.push(Json::makeString("command"));
    Json resolveSupport = Json::makeObject();
    resolveSupport.set("properties", resolveProperties);
    completionItem.set("resolveSupport", resolveSupport);
    Json completion = Json::makeObject();
    completion.set("completionItem", completionItem);
    // The client now sends CompletionContext (triggerKind/triggerCharacter).
    completion.set("contextSupport", Json::makeBool(true));

    // Hover: markdown first, plaintext as the fallback the protocol allows.
    Json hover = Json::makeObject();
    Json hoverFormats = Json::makeArray();
    hoverFormats.push(Json::makeString("markdown"));
    hoverFormats.push(Json::makeString("plaintext"));
    hover.set("contentFormat", hoverFormats);

    Json parameterInformation = Json::makeObject();
    parameterInformation.set("labelOffsetSupport", Json::makeBool(true));
    Json signatureFormats = Json::makeArray();
    signatureFormats.push(Json::makeString("markdown"));
    signatureFormats.push(Json::makeString("plaintext"));
    Json signatureInformation = Json::makeObject();
    signatureInformation.set("documentationFormat", signatureFormats);
    signatureInformation.set("parameterInformation", parameterInformation);
    signatureInformation.set("activeParameterSupport", Json::makeBool(true));
    Json signatureHelp = Json::makeObject();
    signatureHelp.set("signatureInformation", signatureInformation);
    signatureHelp.set("contextSupport", Json::makeBool(true));

    Json textDocument = Json::makeObject();
    textDocument.set("completion", completion);
    textDocument.set("hover", hover);
    textDocument.set("signatureHelp", signatureHelp);

    Json kinds = Json::makeArray();
    for (const char *kind : {"", "quickfix", "refactor", "refactor.extract", "refactor.inline",
                             "refactor.rewrite", "source", "source.organizeImports", "source.fixAll"})
        kinds.push(Json::makeString(kind));
    Json action = Json::makeObject();
    action.set("codeActionLiteralSupport", Json::makeObject().set(
        "codeActionKind", Json::makeObject().set("valueSet", std::move(kinds))));
    action.set("isPreferredSupport", Json::makeBool(true));
    action.set("dataSupport", Json::makeBool(true));
    action.set("resolveSupport", Json::makeObject().set("properties",
               Json::makeArray().push(Json::makeString("edit")).push(Json::makeString("command"))));
    textDocument.set("codeAction", std::move(action));
    textDocument.set("onTypeFormatting", Json::makeObject());
    textDocument.set("foldingRange", Json::makeObject().set("lineFoldingOnly", Json::makeBool(true)));
    Json workspace = Json::makeObject();
    workspace.set("applyEdit", Json::makeBool(true));
    workspace.set("workspaceEdit", Json::makeObject().set("documentChanges", Json::makeBool(true)));
    workspace.set("executeCommand", Json::makeObject());
    Json capabilities = Json::makeObject();
    capabilities.set("workspace", std::move(workspace));
    capabilities.set("textDocument", textDocument);
    return capabilities.dump();
}

bool LspClient::start(const std::wstring &root, const std::wstring &commandLine) {
    if (running_.load()) return false;

    // This object is reused for every server the session ever starts (main.cpp's
    // g_lsp), so all per-server state must be reset here. Leaving nextId_ alone was
    // the bug: the initialize reply then carried id 2, 3, ... and the old
    // `responseId == 1` check never matched again.
    nextId_ = 0;
    initialized_ = false;
    pendingInitialize_ = -1;
    pendingCompletion_ = -1;
    pendingDefinition_ = -1;
    pendingHover_ = -1;
    pendingNavigation_ = -1;
    pendingRename_ = -1;
    pendingFormatting_ = -1;
    pendingSymbols_ = -1;
    static std::atomic<uint64_t> sessions{0};
    session_ = ++sessions;
    pendingCodeActions_ = pendingOnType_ = pendingFolding_ = {};
    pendingActionTriggerKind_ = 1;
    pendingResolveAction_ = -1;
    resolvingAction_ = {};
    pendingCommands_.clear();
    pendingApplyEditIds_.clear();
    codeActionResolveProvider_ = foldingRangeProvider_ = false;
    onTypeFormattingTriggerCharacters_.clear();
    pendingSignatureHelp_ = -1;
    pendingCompletionResolve_ = -1;
    pendingCompletionResolveToken_ = 0;
    pendingCompletionResolveItem_.clear();
    pendingFormattingPath_.clear();
    completionTriggerCharacters_.clear();
    completionResolveProvider_ = false;
    signatureHelpTriggerCharacters_.clear();
    signatureHelpRetriggerCharacters_.clear();
    documentVersions_.clear();
    openDocuments_.clear();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        inbox_.clear();
        queue_.clear();
    }

    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.bInheritHandle = TRUE;

    HANDLE childStdinRead = nullptr, childStdinWrite = nullptr;
    HANDLE childStdoutRead = nullptr, childStdoutWrite = nullptr;
    if (!CreatePipe(&childStdinRead, &childStdinWrite, &attributes, 0)) return false;
    if (!CreatePipe(&childStdoutRead, &childStdoutWrite, &attributes, 0)) {
        CloseHandle(childStdinRead);
        CloseHandle(childStdinWrite);
        return false;
    }
    SetHandleInformation(childStdinWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(childStdoutRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = childStdinRead;
    startup.hStdOutput = childStdoutWrite;
    startup.hStdError = childStdoutWrite;

    // The caller owns quoting and arguments: clangd takes none (the LLVM-MinGW
    // build rejects --stdio), pyright/typescript-language-server need --stdio,
    // and npm .cmd shims run through cmd.exe.
    std::vector<wchar_t> writable(commandLine.begin(), commandLine.end());
    writable.push_back(L'\0');

    PROCESS_INFORMATION process{};
    const BOOL created =
        CreateProcessW(nullptr, writable.data(), nullptr, nullptr, TRUE,
                       CREATE_NO_WINDOW, nullptr,
                       root.empty() ? nullptr : root.c_str(), &startup, &process);
    CloseHandle(childStdinRead);
    CloseHandle(childStdoutWrite);

    if (!created) {
        CloseHandle(childStdinWrite);
        CloseHandle(childStdoutRead);
        return false;
    }

    process_ = process.hProcess;
    thread_ = process.hThread;
    inputWrite_ = childStdinWrite;
    outputRead_ = childStdoutRead;
    running_.store(true);
    reader_ = std::thread([this] { readerLoop(); });

    // initialize -> initialized, the handshake every LSP server expects. The
    // capabilities live in clientCapabilitiesJson() so tests can assert the
    // advertised completion/signatureHelp support without spawning a server.
    Json params = Json::makeObject();
    params.set("processId", Json::makeNumber(static_cast<double>(GetCurrentProcessId())));
    params.set("rootUri", Json::makeString(toUri(root)));
    params.setRaw("capabilities", clientCapabilitiesJson());

    Json request = Json::makeObject();
    request.set("jsonrpc", Json::makeString("2.0"));
    const int initializeId = nextId();
    pendingInitialize_ = initializeId;
    request.set("id", Json::makeNumber(initializeId));
    request.set("method", Json::makeString("initialize"));
    request.set("params", params);
    send(frame(request.dump()));
    return true;
}

void LspClient::stop() {
    if (!running_.exchange(false)) return;
    if (inputWrite_) {
        CloseHandle(inputWrite_);
        inputWrite_ = nullptr;
    }
    if (outputRead_) {
        CancelIoEx(outputRead_, nullptr);
    }
    if (reader_.joinable()) reader_.join();
    if (outputRead_) {
        CloseHandle(outputRead_);
        outputRead_ = nullptr;
    }
    if (process_) {
        TerminateProcess(process_, 0);
        CloseHandle(process_);
        process_ = nullptr;
    }
    if (thread_) {
        CloseHandle(thread_);
        thread_ = nullptr;
    }
}

void LspClient::send(const std::string &message) {
    if (!inputWrite_) return;
    DWORD written = 0;
    WriteFile(inputWrite_, message.data(), static_cast<DWORD>(message.size()), &written,
              nullptr);
}

int LspClient::sendRequest(const std::string &method, Json params) {
    const int id = nextId();
    Json request = Json::makeObject();
    request.set("jsonrpc", Json::makeString("2.0"));
    request.set("id", Json::makeNumber(id));
    request.set("method", Json::makeString(method));
    request.set("params", std::move(params));
    send(frame(request.dump()));
    return id;
}

void LspClient::sendNotification(const std::string &method, Json params) {
    Json notification = Json::makeObject();
    notification.set("jsonrpc", Json::makeString("2.0"));
    notification.set("method", Json::makeString(method));
    notification.set("params", std::move(params));
    send(frame(notification.dump()));
}

namespace {

Json textDocumentItem(const std::wstring &path, const std::string &languageId,
                      const std::string &text) {
    Json document = Json::makeObject();
    document.set("uri", Json::makeString(LspClient::toUri(path)));
    document.set("languageId", Json::makeString(languageId));
    document.set("version", Json::makeNumber(1));
    document.set("text", Json::makeString(text));
    return document;
}

Json positionParams(const std::wstring &path, int line, int character) {
    Json position = Json::makeObject();
    position.set("line", Json::makeNumber(line));
    position.set("character", Json::makeNumber(character));
    Json params = Json::makeObject();
    params.set("textDocument", Json::makeObject().set("uri", Json::makeString(LspClient::toUri(path))));
    params.set("position", position);
    return params;
}

// Reads a Position's line/character when present. Missing fields keep the
// defaults, matching how the formatting parser has always treated partial ranges.
void readPositionFields(const Json *position, int *line, int *character) {
    if (!position || !position->isObject()) return;
    if (const Json *value = position->find("line"); value && value->type == Json::Type::Number) {
        *line = static_cast<int>(value->numberValue);
    }
    if (const Json *value = position->find("character");
        value && value->type == Json::Type::Number) {
        *character = static_cast<int>(value->numberValue);
    }
}

bool nonnegativeInt(const Json *value, int *out) {
    if (!value || value->type != Json::Type::Number || !std::isfinite(value->numberValue) ||
        value->numberValue < 0 || value->numberValue > INT_MAX ||
        std::trunc(value->numberValue) != value->numberValue) return false;
    *out = static_cast<int>(value->numberValue);
    return true;
}

// Missing positions must never default to a write at (0, 0).
bool readTextEdit(const Json &item, LspTextEdit *out) {
    if (!item.isObject()) return false;
    const Json *range = item.find("range");
    const Json *newText = item.find("newText");
    if (!range || !range->isObject() || !newText || !newText->isString()) return false;
    LspTextEdit edit;
    edit.newText = newText->stringValue;
    const Json *start = range->find("start"), *end = range->find("end");
    if (!start || !end || !nonnegativeInt(start->find("line"), &edit.startLine) ||
        !nonnegativeInt(start->find("character"), &edit.startChar) ||
        !nonnegativeInt(end->find("line"), &edit.endLine) ||
        !nonnegativeInt(end->find("character"), &edit.endChar) ||
        edit.endLine < edit.startLine ||
        (edit.endLine == edit.startLine && edit.endChar < edit.startChar)) return false;
    *out = std::move(edit);
    return true;
}

// CompletionItem.documentation / SignatureInformation.documentation: a plain
// string or MarkupContent {kind, value}. A bare string and kind "plaintext" are
// not markdown; only kind "markdown" is. This mirrors VS Code's protocol
// converter, which keeps string docs as "$string" instead of a MarkdownString.
void readDocumentation(const Json *documentation, std::string *text, bool *isMarkdown) {
    if (!documentation) return;
    if (documentation->isString()) {
        *text = documentation->stringValue;
        *isMarkdown = false;
        return;
    }
    if (!documentation->isObject()) return;
    if (const Json *value = documentation->find("value"); value && value->isString()) {
        *text = value->stringValue;
    }
    const Json *kind = documentation->find("kind");
    *isMarkdown = kind && kind->isString() && kind->stringValue == "markdown";
}

// Reads one CompletionItem into the flattened struct. `rawJson` is the complete
// item as the server sent it (re-serialised through Json), which
// completionItem/resolve needs because servers keep their handle in `data`.
bool readCompletionItem(const Json &item, LspCompletionItem *out) {
    if (!item.isObject()) return false;
    const Json *label = item.find("label");
    if (!label || !label->isString() || label->stringValue.empty()) return false;

    LspCompletionItem completion;
    completion.label = label->stringValue;
    // The old client always exposed the label when the server sent no insertText.
    completion.insertText = completion.label;
    completion.rawJson = item.dump();

    if (const Json *value = item.find("detail"); value && value->isString()) {
        completion.detail = value->stringValue;
    }
    if (const Json *value = item.find("insertText"); value && value->isString()) {
        completion.insertText = value->stringValue;
    }
    if (const Json *value = item.find("kind"); value && value->type == Json::Type::Number) {
        completion.kind = static_cast<int>(value->numberValue);
    }
    if (const Json *value = item.find("insertTextFormat");
        value && value->type == Json::Type::Number) {
        completion.insertTextFormat = static_cast<int>(value->numberValue);
    }
    if (const Json *value = item.find("textEdit")) {
        LspTextEdit edit;
        if (readTextEdit(*value, &edit)) completion.textEdit = std::move(edit);
    }
    if (const Json *value = item.find("additionalTextEdits"); value && value->isArray()) {
        for (const Json &entry : value->arrayValue) {
            LspTextEdit edit;
            if (readTextEdit(entry, &edit)) {
                completion.additionalTextEdits.push_back(std::move(edit));
            }
        }
    }
    // client capability commitCharactersSupport: the server names the characters
    // that accept this item (`.` `(` `;` ...). VS Code's
    // acceptSuggestionOnCommitCharacter uses exactly this list.
    if (const Json *chars = item.find("commitCharacters"); chars && chars->isArray()) {
        for (const Json &entry : chars->arrayValue) {
            if (entry.isString() && !entry.stringValue.empty()) {
                completion.commitCharacters.push_back(entry.stringValue[0]);
            }
        }
    }
    readDocumentation(item.find("documentation"), &completion.documentation,
                      &completion.documentationIsMarkdown);
    if (const Json *details = item.find("labelDetails"); details && details->isObject()) {
        if (const Json *value = details->find("detail"); value && value->isString()) {
            completion.labelDetailsDetail = value->stringValue;
        }
        if (const Json *value = details->find("description"); value && value->isString()) {
            completion.labelDetailsDescription = value->stringValue;
        }
    }
    if (const Json *value = item.find("filterText"); value && value->isString()) {
        completion.filterText = value->stringValue;
    }
    if (const Json *value = item.find("sortText"); value && value->isString()) {
        completion.sortText = value->stringValue;
    }
    if (const Json *data = item.find("data")) completion.dataJson = data->dump();
    *out = std::move(completion);
    return true;
}

std::vector<LspCompletionItem> parseCompletionItemsJson(const Json &result, bool *isIncomplete) {
    if (isIncomplete) *isIncomplete = false;
    std::vector<LspCompletionItem> items;
    const Json *array = nullptr;
    if (result.isArray()) {
        array = &result;
    } else if (result.isObject()) {
        if (const Json *flag = result.find("isIncomplete");
            flag && flag->type == Json::Type::Bool) {
            if (isIncomplete) *isIncomplete = flag->boolValue;
        }
        array = result.find("items");
    }
    if (!array || !array->isArray()) return items;
    for (const Json &entry : array->arrayValue) {
        LspCompletionItem item;
        if (readCompletionItem(entry, &item)) items.push_back(std::move(item));
    }
    return items;
}

std::optional<LspSignatureHelp> parseSignatureHelpJson(const Json &result) {
    if (!result.isObject()) return std::nullopt;
    LspSignatureHelp help;
    if (const Json *value = result.find("activeSignature");
        value && value->type == Json::Type::Number) {
        help.activeSignature = static_cast<int>(value->numberValue);
    }
    if (const Json *value = result.find("activeParameter")) {
        if (value->type == Json::Type::Number) {
            help.activeParameter = static_cast<int>(value->numberValue);
        } else if (value->type == Json::Type::Null) {
            // Servers use null for "no parameter selected"; VS Code maps it to -1.
            help.activeParameter = -1;
        }
    }
    const Json *signatures = result.find("signatures");
    if (signatures && signatures->isArray()) {
        for (const Json &entry : signatures->arrayValue) {
            if (!entry.isObject()) continue;
            LspSignatureInformation signature;
            if (const Json *value = entry.find("label"); value && value->isString()) {
                signature.label = value->stringValue;
            }
            readDocumentation(entry.find("documentation"), &signature.documentation,
                              &signature.documentationIsMarkdown);
            if (const Json *value = entry.find("activeParameter");
                value && value->type == Json::Type::Number) {
                signature.activeParameter = static_cast<int>(value->numberValue);
            }
            if (const Json *parameters = entry.find("parameters");
                parameters && parameters->isArray()) {
                for (const Json &parameterEntry : parameters->arrayValue) {
                    if (!parameterEntry.isObject()) continue;
                    LspParameterInformation parameter;
                    if (const Json *parameterLabel = parameterEntry.find("label")) {
                        if (parameterLabel->isString()) {
                            parameter.label = parameterLabel->stringValue;
                        } else if (parameterLabel->isArray() &&
                                   parameterLabel->arrayValue.size() >= 2) {
                            const Json &start = parameterLabel->arrayValue[0];
                            const Json &end = parameterLabel->arrayValue[1];
                            if (start.type == Json::Type::Number &&
                                end.type == Json::Type::Number) {
                                parameter.hasLabelOffsets = true;
                                parameter.labelStart = static_cast<int>(start.numberValue);
                                parameter.labelEnd = static_cast<int>(end.numberValue);
                            }
                        }
                    }
                    readDocumentation(parameterEntry.find("documentation"),
                                      &parameter.documentation,
                                      &parameter.documentationIsMarkdown);
                    signature.parameters.push_back(std::move(parameter));
                }
            }
            help.signatures.push_back(std::move(signature));
        }
    }
    return help;
}

std::vector<std::string> readStringArray(const Json *value) {
    std::vector<std::string> strings;
    if (!value || !value->isArray()) return strings;
    for (const Json &entry : value->arrayValue) {
        if (entry.isString()) strings.push_back(entry.stringValue);
    }
    return strings;
}

// Reads one Location / LocationLink into `out`. Returns false when the object does
// not carry a URI and a start position, so a malformed entry is skipped rather than
// producing a jump to line 0 of an empty path.
bool readLocation(const Json &item, LspLocation *out) {
    if (!item.isObject()) return false;
    const Json *uri = item.find("uri");
    const Json *range = item.find("range");
    // A LocationLink uses targetUri/targetRange (and targetSelectionRange).
    if (!uri) {
        uri = item.find("targetUri");
        range = item.find("targetSelectionRange");
        if (!range) range = item.find("targetRange");
    }
    if (!uri || !range || !uri->isString()) return false;
    const Json *start = range->find("start");
    if (!start) return false;
    out->path = LspClient::fromUri(uri->stringValue);
    if (const Json *line = start->find("line"))
        out->line = static_cast<int>(line->numberValue);
    if (const Json *character = start->find("character"))
        out->character = static_cast<int>(character->numberValue);
    out->endLine = out->line;
    out->endCharacter = out->character;
    if (const Json *end = range->find("end")) {
        if (const Json *line = end->find("line"))
            out->endLine = static_cast<int>(line->numberValue);
        if (const Json *character = end->find("character"))
            out->endCharacter = static_cast<int>(character->numberValue);
    }
    return !out->path.empty();
}

// Reads a WorkspaceEdit into `out`: either `changes` (map uri -> TextEdit[]) or
// `documentChanges` (TextDocumentEdit[]). The latter is what clangd and pyright
// send for a rename, and its edits are the same shape.
bool readWorkspaceEdit(const Json &edit, std::vector<LspRenameEdit> *out) {
    // Never silently apply the text half of an unsupported resource operation.
    // The host remains responsible for workspace boundaries and user consent.
    if (!edit.isObject()) return false;
    std::vector<LspRenameEdit> parsed;
    auto pushEdits = [&](const std::string &uri, const Json &edits, int version) {
        if (!edits.isArray() || !uri.starts_with("file://")) return false;
        const auto path = LspClient::fromUri(uri);
        if (path.empty() || path.find(L'\0') != std::wstring::npos ||
            !(path.starts_with(L"\\\\") || (path.size() >= 3 && path[1] == L':' && path[2] == L'\\')))
            return false;
        for (const Json &item : edits.arrayValue) {
            LspTextEdit text;
            if (item.find("annotationId") || !readTextEdit(item, &text)) return false;
            parsed.push_back({path, text.startLine, text.startChar, text.endLine, text.endChar,
                              std::move(text.newText), version});
        }
        return true;
    };
    if (const Json *changes = edit.find("documentChanges")) {
        if (!changes->isArray()) return false;
        for (const Json &item : changes->arrayValue) {
            const Json *doc = item.find("textDocument"), *edits = item.find("edits");
            if (!doc || !edits || item.find("kind")) return false;
            const Json *uri = doc->find("uri"), *version = doc->find("version");
            int v = -1;
            if (version && version->type != Json::Type::Null && !nonnegativeInt(version, &v)) return false;
            if (!uri || !pushEdits(uri->asString(), *edits, v)) return false;
        }
    } else if (const Json *changes = edit.find("changes")) {
        if (!changes->isObject()) return false;
        for (const auto &[uri, edits] : changes->objectValue)
            if (!pushEdits(uri, edits, -1)) return false;
    } else if (!edit.objectValue.empty()) return false;
    *out = std::move(parsed);
    return true;
}

std::string responseError(const Json &message) {
    const Json *error = message.find("error");
    if (!error) return {};
    const Json *text = error->find("message");
    return text && text->isString() && !text->stringValue.empty() ? text->stringValue : error->dump();
}

// Reads a DocumentSymbol (nested `children`, `selectionRange`) or a flat
// SymbolInformation (`location.range`) tree into a flat list. The picker shows the
// nesting with `depth`; positions are the selection start, which is where VS Code
// puts the caret.
void readDocumentSymbols(const Json &item, int depth, std::vector<LspSymbol> *out) {
    if (!item.isObject()) return;
    const Json *name = item.find("name");
    if (!name || !name->isString() || name->stringValue.empty()) return;

    LspSymbol symbol;
    symbol.name = name->stringValue;
    symbol.depth = depth;
    if (const Json *kind = item.find("kind")) symbol.kind = static_cast<int>(kind->numberValue);
    if (const Json *detail = item.find("detail"); detail && detail->isString()) {
        symbol.detail = detail->stringValue;
    }
    if (const Json *tags = item.find("tags"); tags && tags->isArray()) {
        for (const Json &tag : tags->arrayValue) {
            if (tag.type == Json::Type::Number && static_cast<int>(tag.numberValue) == 1) {
                symbol.deprecated = true;
            }
        }
    }

    const Json *fullRange = item.find("range");
    if (!fullRange) {
        if (const Json *location = item.find("location")) fullRange = location->find("range");
    }
    const Json *selectionRange = item.find("selectionRange");
    if (!selectionRange) selectionRange = fullRange;
    auto readStart = [](const Json *range, int *line, int *character) {
        if (!range) return;
        if (const Json *start = range->find("start")) {
            if (const Json *value = start->find("line")) *line = static_cast<int>(value->numberValue);
            if (const Json *value = start->find("character")) {
                *character = static_cast<int>(value->numberValue);
            }
        }
    };
    auto readEnd = [](const Json *range, int *line, int *character) {
        if (!range) return;
        if (const Json *end = range->find("end")) {
            if (const Json *value = end->find("line")) *line = static_cast<int>(value->numberValue);
            if (const Json *value = end->find("character")) {
                *character = static_cast<int>(value->numberValue);
            }
        }
    };
    readStart(fullRange, &symbol.rangeStartLine, &symbol.rangeStartCharacter);
    readEnd(fullRange, &symbol.rangeEndLine, &symbol.rangeEndCharacter);
    readStart(selectionRange, &symbol.line, &symbol.character);
    readEnd(selectionRange, &symbol.selectionEndLine, &symbol.selectionEndCharacter);
    out->push_back(std::move(symbol));

    if (const Json *children = item.find("children")) {
        if (children->isArray()) {
            for (const Json &child : children->arrayValue) {
                readDocumentSymbols(child, depth + 1, out);
            }
        }
    }
}

}  // namespace

void LspClient::didOpen(const std::wstring &path, const std::string &languageId,
                        const std::string &text) {
    const std::string uri = toUri(path);
    Json params = Json::makeObject();
    // Reopening the same URI must not revive requests for a previous buffer.
    Json document = textDocumentItem(path, languageId, text);
    document.set("version", Json::makeNumber(++documentVersions_[uri]));
    params.set("textDocument", std::move(document));
    sendNotification("textDocument/didOpen", params);
    openDocuments_.insert(uri);
}

void LspClient::didChange(const std::wstring &path, const std::string &text) {
    const std::string uri = toUri(path);
    // The version must increase for every change; a constant 2 looks like a stale
    // or duplicate update to servers that track it (pyright warns and ignores).
    const int version = ++documentVersions_[uri];
    Json change = Json::makeObject();
    change.set("text", Json::makeString(text));
    Json array = Json::makeArray().push(change);
    Json params = Json::makeObject();
    params.set("textDocument", Json::makeObject()
                                   .set("uri", Json::makeString(uri))
                                   .set("version", Json::makeNumber(version)));
    params.set("contentChanges", array);
    sendNotification("textDocument/didChange", params);
}

void LspClient::didSave(const std::wstring &path) {
    Json params = Json::makeObject();
    params.set("textDocument", Json::makeObject().set("uri", Json::makeString(toUri(path))));
    sendNotification("textDocument/didSave", params);
}

void LspClient::didClose(const std::wstring &path) {
    const std::string uri = toUri(path);
    // didClose for a document that was never opened is a protocol error in strict
    // servers, so only announce what was announced.
    if (openDocuments_.find(uri) == openDocuments_.end()) return;
    openDocuments_.erase(uri);
    // Keep the high-water mark until the end of this server session.
    Json params = Json::makeObject();
    params.set("textDocument", Json::makeObject().set("uri", Json::makeString(uri)));
    sendNotification("textDocument/didClose", params);
}

void LspClient::requestCompletion(const std::wstring &path, int line, int character) {
    // The original three-argument API: an Invoked request with no trigger
    // character. Kept so existing callers compile and behave as before.
    requestCompletion(path, line, character, 1, {});
}

void LspClient::requestCompletion(const std::wstring &path, int line, int character, int triggerKind,
                                  const std::string &triggerCharacter) {
    Json request = Json::makeObject();
    request.set("jsonrpc", Json::makeString("2.0"));
    const int id = nextId();
    request.set("id", Json::makeNumber(id));
    request.set("method", Json::makeString("textDocument/completion"));
    request.setRaw("params",
                   completionParamsJson(path, line, character, triggerKind, triggerCharacter));
    pendingCompletion_ = id;
    send(frame(request.dump()));
}

void LspClient::requestCompletionResolve(int token, const std::string &rawItemJson) {
    // The raw item is the CompletionItem the server itself sent. It is re-sent
    // verbatim (as JSON) because the server's resolve handle lives in `data`;
    // dumping and parsing through Json preserves every member.
    std::string error;
    Json item = Json::parse(rawItemJson, &error);
    if (!item.isObject()) item = Json::makeObject();
    Json request = Json::makeObject();
    request.set("jsonrpc", Json::makeString("2.0"));
    const int id = nextId();
    request.set("id", Json::makeNumber(id));
    request.set("method", Json::makeString("completionItem/resolve"));
    request.set("params", item);
    pendingCompletionResolve_ = id;
    pendingCompletionResolveToken_ = token;
    pendingCompletionResolveItem_ = item.dump();
    send(frame(request.dump()));
}

void LspClient::requestSignatureHelp(const std::wstring &path, int line, int character, int triggerKind,
                                     const std::string &triggerCharacter, bool isRetrigger,
                                     int activeSignature, int activeParameter) {
    Json request = Json::makeObject();
    request.set("jsonrpc", Json::makeString("2.0"));
    const int id = nextId();
    request.set("id", Json::makeNumber(id));
    request.set("method", Json::makeString("textDocument/signatureHelp"));
    request.setRaw("params", signatureHelpParamsJson(path, line, character, triggerKind,
                                                     triggerCharacter, isRetrigger,
                                                     activeSignature, activeParameter));
    pendingSignatureHelp_ = id;
    send(frame(request.dump()));
}

void LspClient::requestDefinition(const std::wstring &path, int line, int character) {
    Json request = Json::makeObject();
    request.set("jsonrpc", Json::makeString("2.0"));
    const int id = nextId();
    request.set("id", Json::makeNumber(id));
    request.set("method", Json::makeString("textDocument/definition"));
    request.set("params", positionParams(path, line, character));
    pendingDefinition_ = id;
    send(frame(request.dump()));
}

void LspClient::requestHover(const std::wstring &path, int line, int character) {
    Json request = Json::makeObject();
    request.set("jsonrpc", Json::makeString("2.0"));
    const int id = nextId();
    request.set("id", Json::makeNumber(id));
    request.set("method", Json::makeString("textDocument/hover"));
    request.set("params", positionParams(path, line, character));
    pendingHover_ = id;
    send(frame(request.dump()));
}

void LspClient::requestDocumentSymbols(const std::wstring &path) {
    Json request = Json::makeObject();
    request.set("jsonrpc", Json::makeString("2.0"));
    const int id = nextId();
    request.set("id", Json::makeNumber(id));
    request.set("method", Json::makeString("textDocument/documentSymbol"));
    Json params = Json::makeObject();
    params.set("textDocument",
               Json::makeObject().set("uri", Json::makeString(toUri(path))));
    request.set("params", params);
    pendingSymbols_ = id;
    send(frame(request.dump()));
}

void LspClient::requestNavigation(LspNavigationKind kind, const std::wstring &path, int line,
                                  int character) {
    const char *method = "textDocument/definition";
    switch (kind) {
        case kLspDeclaration: method = "textDocument/declaration"; break;
        case kLspImplementation: method = "textDocument/implementation"; break;
        case kLspTypeDefinition: method = "textDocument/typeDefinition"; break;
        case kLspReferences: method = "textDocument/references"; break;
        case kLspPeekDefinition:
        case kLspDefinition:
        default: method = "textDocument/definition"; break;
    }
    Json params = positionParams(path, line, character);
    if (kind == kLspReferences) {
        // `includeDeclaration` makes the reply match VS Code's "Find All References",
        // which lists the declaration too.
        Json context = Json::makeObject();
        context.set("includeDeclaration", Json::makeBool(true));
        params.set("context", context);
    }
    Json request = Json::makeObject();
    request.set("jsonrpc", Json::makeString("2.0"));
    const int id = nextId();
    request.set("id", Json::makeNumber(id));
    request.set("method", Json::makeString(method));
    request.set("params", params);
    pendingNavigation_ = id;
    pendingNavigationKind_ = static_cast<int>(kind);
    send(frame(request.dump()));
}

void LspClient::requestRename(const std::wstring &path, int line, int character,
                              const std::string &newName) {
    Json params = positionParams(path, line, character);
    params.set("newName", Json::makeString(newName));
    Json request = Json::makeObject();
    request.set("jsonrpc", Json::makeString("2.0"));
    const int id = nextId();
    request.set("id", Json::makeNumber(id));
    request.set("method", Json::makeString("textDocument/rename"));
    request.set("params", params);
    pendingRename_ = id;
    send(frame(request.dump()));
}

void LspClient::requestFormatting(const std::wstring &path, int tabSize, bool insertSpaces) {
    Json options = Json::makeObject();
    options.set("tabSize", Json::makeNumber(tabSize));
    options.set("insertSpaces", Json::makeBool(insertSpaces));

    Json params = Json::makeObject();
    params.set("textDocument", Json::makeObject().set("uri", Json::makeString(toUri(path))));
    params.set("options", options);

    Json request = Json::makeObject();
    request.set("jsonrpc", Json::makeString("2.0"));
    const int id = nextId();
    request.set("id", Json::makeNumber(id));
    request.set("method", Json::makeString("textDocument/formatting"));
    request.set("params", params);
    pendingFormatting_ = id;
    pendingFormattingPath_ = path;
    send(frame(request.dump()));
}

void LspClient::requestCodeActions(const std::wstring &path, int startLine, int startChar,
                                   int endLine, int endChar,
                                   const std::vector<LspDiagnostic> &diagnostics,
                                   const std::string &only, int triggerKind) {
    if (!running() || !initialized_ || documentVersion(path) < 0) return;
    // textDocument/codeAction params (LSP 3.17): range + context.triggerKind.
    // TriggerKind 1 = Invoked (Ctrl+.), 2 = Automatic.
    Json range = Json::makeObject();
    range.set("start", Json::makeObject()
                           .set("line", Json::makeNumber(startLine))
                           .set("character", Json::makeNumber(startChar)));
    range.set("end", Json::makeObject()
                         .set("line", Json::makeNumber(endLine))
                         .set("character", Json::makeNumber(endChar)));

    Json diagnosticList = Json::makeArray();
    for (const LspDiagnostic &diagnostic : diagnostics) {
        if (!diagnostic.rawJson.empty()) {
            Json original = Json::parse(diagnostic.rawJson);
            if (original.isObject()) {
                diagnosticList.push(std::move(original));
                continue;
            }
        }
        Json item = Json::makeObject();
        Json diagnosticRange = Json::makeObject();
        diagnosticRange.set("start", Json::makeObject()
                                        .set("line", Json::makeNumber(diagnostic.line))
                                        .set("character", Json::makeNumber(diagnostic.startChar)));
        diagnosticRange.set("end", Json::makeObject()
                                      .set("line", Json::makeNumber(diagnostic.line))
                                      .set("character", Json::makeNumber(diagnostic.endChar)));
        item.set("range", diagnosticRange);
        item.set("severity", Json::makeNumber(diagnostic.severity));
        item.set("message", Json::makeString(diagnostic.message));
        diagnosticList.push(std::move(item));
    }

    Json context = Json::makeObject();
    pendingActionTriggerKind_ = triggerKind == 2 ? 2 : 1;
    context.set("triggerKind", Json::makeNumber(pendingActionTriggerKind_));
    context.set("diagnostics", std::move(diagnosticList));
    if (!only.empty()) context.set("only", Json::makeArray().push(Json::makeString(only)));

    Json params = Json::makeObject();
    params.set("textDocument", Json::makeObject().set("uri", Json::makeString(toUri(path))));
    params.set("range", std::move(range));
    params.set("context", std::move(context));
    pendingCodeActions_ = {sendRequest("textDocument/codeAction", std::move(params)), path,
                           documentVersion(path)};
}

int LspClient::documentVersion(const std::wstring &path) const {
    const std::string uri = toUri(path);
    if (openDocuments_.contains(uri)) return documentVersions_.at(uri);
    // Some servers normalize the drive letter. Keep UTF-8 paths intact.
    for (const auto &open : openDocuments_)
        if (_wcsicmp(path.c_str(), fromUri(open).c_str()) == 0) return documentVersions_.at(open);
    return -1;
}

bool LspClient::editsCurrent(const std::vector<LspRenameEdit> &edits) const {
    for (const auto &edit : edits)
        if (edit.version >= 0 && documentVersion(edit.path) != edit.version) return false;
    return true;
}

bool LspClient::isCurrent(const LspCodeAction &action) const {
    return running() && initialized_ && session_ == action.session && action.version >= 0 &&
           action.version == documentVersion(action.path) && editsCurrent(action.edits);
}

bool LspClient::requestCodeActionResolve(const LspCodeAction &action) {
    if (!codeActionResolveProvider_ || !action.needsResolve || !isCurrent(action)) return false;
    Json item = Json::parse(action.rawJson);
    if (!item.isObject()) return false;
    resolvingAction_ = action;
    pendingResolveAction_ = sendRequest("codeAction/resolve", std::move(item));
    return true;
}

bool LspClient::executeCommand(const LspCodeAction &action, bool editsApplied) {
    if (!running() || !initialized_ || session_ != action.session || action.command.empty() ||
        action.needsResolve || (action.appliesEdit() ? !editsApplied : !isCurrent(action))) return false;
    Json params = Json::makeObject();
    params.set("command", Json::makeString(action.command));
    if (!action.argumentsJson.empty()) {
        Json args = Json::parse(action.argumentsJson);
        if (!args.isArray()) return false;
        params.set("arguments", std::move(args));
    }
    // Server command names and arguments are data. No shell/child process dispatch.
    pendingCommands_.insert(sendRequest("workspace/executeCommand", std::move(params)));
    return true;
}

bool LspClient::replyApplyEdit(const LspApplyEdit &request, bool applied,
                               const std::string &failureReason) {
    if (!running() || request.session != session_ || !pendingApplyEditIds_.erase(request.idJson))
        return false;
    Json result = Json::makeObject();
    result.set("applied", Json::makeBool(applied));
    if (!applied && !failureReason.empty()) result.set("failureReason", Json::makeString(failureReason));
    Json reply = Json::makeObject();
    reply.set("jsonrpc", Json::makeString("2.0"));
    reply.setRaw("id", request.idJson);
    reply.set("result", std::move(result));
    send(frame(reply.dump()));
    return true;
}

bool LspClient::requestOnTypeFormatting(const std::wstring &path, int line, int character,
                                        const std::string &ch, int tabSize, bool insertSpaces) {
    const auto &triggers = onTypeFormattingTriggerCharacters_;
    const int version = documentVersion(path);
    if (!running() || !initialized_ || version < 0 || line < 0 || character < 0 ||
        tabSize <= 0 || ch.empty() || std::find(triggers.begin(), triggers.end(), ch) == triggers.end())
        return false;
    Json params = positionParams(path, line, character);
    params.set("ch", Json::makeString(ch));
    params.set("options", Json::makeObject().set("tabSize", Json::makeNumber(tabSize))
                                           .set("insertSpaces", Json::makeBool(insertSpaces)));
    pendingOnType_ = {sendRequest("textDocument/onTypeFormatting", std::move(params)), path, version};
    return true;
}

bool LspClient::requestFoldingRanges(const std::wstring &path) {
    const int version = documentVersion(path);
    if (!running() || !initialized_ || !foldingRangeProvider_ || version < 0) return false;
    Json params = Json::makeObject();
    params.set("textDocument", Json::makeObject().set("uri", Json::makeString(toUri(path))));
    pendingFolding_ = {sendRequest("textDocument/foldingRange", std::move(params)), path, version};
    return true;
}

std::vector<LspCodeAction> LspClient::parseCodeActions(const std::string &resultJson) {
    std::vector<LspCodeAction> actions;
    std::string error;
    const Json result = Json::parse(resultJson, &error);
    if (!result.isArray()) return actions;

    for (const Json &item : result.arrayValue) {
        if (!item.isObject()) continue;
        LspCodeAction action;
        if (const Json *title = item.find("title"); title && title->isString()) {
            action.title = title->stringValue;
        }
        if (action.title.empty()) continue;
        if (const Json *kind = item.find("kind"); kind && kind->isString()) {
            action.kind = kind->stringValue;
        }
        if (const Json *preferred = item.find("isPreferred");
            preferred && preferred->type == Json::Type::Bool) {
            action.isPreferred = preferred->boolValue;
        }
        if (item.find("disabled")) continue;
        const Json *edit = item.find("edit");
        if (edit && !readWorkspaceEdit(*edit, &action.edits)) continue;
        action.rawJson = item.dump();
        if (const Json *command = item.find("command")) {
            action.plainCommand = command->isString();
            const Json *payload = action.plainCommand ? &item : command;
            const Json *name = payload->find("command");
            if (!name || !name->isString() || name->stringValue.empty()) continue;
            action.command = name->stringValue;
            if (const Json *args = payload->find("arguments")) {
                if (!args->isArray()) continue;
                action.argumentsJson = args->dump();
            }
        }
        // codeAction/common/types.ts:179-185 resolves only actions without an
        // edit. A bare LSP Command is never a CodeAction/resolve candidate.
        action.needsResolve = !edit && !action.plainCommand;
        actions.push_back(std::move(action));
    }
    // LSP says the client may return actions in any order. VS Code puts the
    // preferred action first and otherwise keeps the server order.
    std::stable_sort(actions.begin(), actions.end(),
                     [](const LspCodeAction &a, const LspCodeAction &b) {
                         return a.isPreferred && !b.isPreferred;
                     });
    return actions;
}

std::vector<LspCompletionItem> LspClient::parseCompletionItems(const std::string &resultJson,
                                                              bool *isIncomplete) {
    if (isIncomplete) *isIncomplete = false;
    std::string error;
    const Json result = Json::parse(resultJson, &error);
    return parseCompletionItemsJson(result, isIncomplete);
}

std::optional<LspSignatureHelp> LspClient::parseSignatureHelp(const std::string &resultJson) {
    std::string error;
    const Json result = Json::parse(resultJson, &error);
    return parseSignatureHelpJson(result);
}

std::string LspClient::completionParamsJson(const std::wstring &path, int line, int character,
                                            int triggerKind,
                                            const std::string &triggerCharacter) {
    Json params = positionParams(path, line, character);
    Json context = Json::makeObject();
    context.set("triggerKind", Json::makeNumber(triggerKind));
    if (!triggerCharacter.empty()) {
        context.set("triggerCharacter", Json::makeString(triggerCharacter));
    }
    params.set("context", context);
    return params.dump();
}

std::string LspClient::signatureHelpParamsJson(const std::wstring &path, int line, int character,
                                               int triggerKind,
                                               const std::string &triggerCharacter,
                                               bool isRetrigger, int activeSignature,
                                               int activeParameter) {
    Json params = positionParams(path, line, character);
    Json context = Json::makeObject();
    context.set("triggerKind", Json::makeNumber(triggerKind));
    if (!triggerCharacter.empty()) {
        context.set("triggerCharacter", Json::makeString(triggerCharacter));
    }
    context.set("isRetrigger", Json::makeBool(isRetrigger));
    if (activeSignature >= 0 || activeParameter >= 0) {
        // SignatureHelp requires `signatures`; only the active indices are known
        // here, so the list is empty and the server uses the indices to keep the
        // selection it already sent. -1 means "not provided" for either index.
        Json active = Json::makeObject();
        active.set("signatures", Json::makeArray());
        active.set("activeSignature",
                   Json::makeNumber(activeSignature >= 0 ? activeSignature : 0));
        active.set("activeParameter",
                   Json::makeNumber(activeParameter >= 0 ? activeParameter : 0));
        context.set("activeSignatureHelp", active);
    }
    params.set("context", context);
    return params.dump();
}

std::string LspClient::serverRequestReply(const std::string &method,
                                          const std::string &paramsJson, bool *known) {
    if (known) *known = true;

    // workspace/configuration is the one that matters: the server sends
    // { items: [{section: "python"}, ...] } and blocks until it receives an array
    // of the same length. Returning {} (what this client used to do for every
    // request) made pyright and typescript-language-server fail their startup and
    // turn most features off.
    if (method == "workspace/configuration") {
        int count = 0;
        std::string error;
        const Json params = Json::parse(paramsJson, &error);
        if (const Json *items = params.find("items")) {
            if (items->isArray()) count = static_cast<int>(items->arrayValue.size());
        }
        Json result = Json::makeArray();
        // One null per item: "use your own defaults". That is what VS Code returns
        // when a section is not configured, and it is the only value every server
        // accepts without having to know our settings schema.
        for (int i = 0; i < count; ++i) result.push(Json{});
        return result.dump();
    }

    // These are pure acknowledgements; `null` is the protocol's "no value" and
    // every server accepts it (workDoneProgress/create takes null, the capability
    // registrations are fire-and-forget).
    //
    // workspace/workspaceFolders is deliberately answered with null: the protocol
    // says null means "the client does not support workspace folders", and this
    // editor sends a single rootUri instead. Claiming a folder array here would
    // make multi-root-aware servers look for files outside the open folder.
    if (known) *known = true;
    return "null";
}

void LspClient::readerLoop() {
    char buffer[8192];
    while (running_.load()) {
        DWORD read = 0;
        if (!ReadFile(outputRead_, buffer, sizeof(buffer), &read, nullptr) || read == 0) {
            break;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        inbox_.append(buffer, read);
        parseFrames(inbox_, queue_);
    }
    running_.store(false);
}

LspEvents LspClient::pump() {
    LspEvents events;
    std::vector<std::string> messages;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        messages.swap(queue_);
    }

    for (const std::string &raw : messages) {
        std::string error;
        const Json message = Json::parse(raw, &error);
        if (!message.isObject()) continue;

        const Json *method = message.find("method");
        if (method && method->isString()) {
            const std::string name = method->stringValue;
            if (name == "textDocument/publishDiagnostics") {
                if (std::getenv("NIGHTCODE_LSP_TRACE")) {
                    FILE *trace = nullptr;
                    fopen_s(&trace, "D:\\\\Dev\\\\nightcode\\\\build\\\\lsp-trace.txt", "a");
                    if (trace) {
                        std::fprintf(trace, "PUB %s\n", raw.c_str());
                        std::fclose(trace);
                    }
                }
                const Json *params = message.find("params");
                if (!params) continue;
                const Json *uri = params->find("uri");
                const Json *items = params->find("diagnostics");
                if (!uri || !items || !items->isArray()) continue;

                std::vector<LspDiagnostic> list;
                for (const Json &item : items->arrayValue) {
                    LspDiagnostic diagnostic;
                    diagnostic.rawJson = item.dump();
                    if (const Json *range = item.find("range")) {
                        if (const Json *start = range->find("start")) {
                            if (const Json *line = start->find("line"))
                                diagnostic.line = static_cast<int>(line->numberValue);
                            if (const Json *character = start->find("character"))
                                diagnostic.startChar = static_cast<int>(character->numberValue);
                        }
                        if (const Json *end = range->find("end")) {
                            if (const Json *character = end->find("character"))
                                diagnostic.endChar = static_cast<int>(character->numberValue);
                        }
                    }
                    if (const Json *severity = item.find("severity"))
                        diagnostic.severity = static_cast<int>(severity->numberValue);
                    if (const Json *tags = item.find("tags"); tags && tags->isArray()) {
                        for (const Json &tag : tags->arrayValue) {
                            if (tag.type == Json::Type::Number)
                                diagnostic.tags.push_back(static_cast<int>(tag.numberValue));
                        }
                    }
                    if (const Json *text = item.find("message"))
                        diagnostic.message = text->stringValue;
                    list.push_back(std::move(diagnostic));
                }
                events.diagnostics.emplace_back(fromUri(uri->stringValue), std::move(list));
                continue;
            }
            // Server -> client requests. These block the server until answered, so
            // the reply has to be method-appropriate: workspace/configuration expects
            // an array with one entry per requested item, and the others accept
            // null. Answering `{}` to everything (the old behaviour) made pyright,
            // typescript-language-server, yaml-language-server and
            // bash-language-server either error out or silently disable features;
            // clangd happens not to send any of them, which is why only C/C++ ever
            // looked healthy.
            if (const Json *id = message.find("id")) {
                const Json *params = message.find("params");
                if (name == "workspace/applyEdit") {
                    LspApplyEdit request;
                    request.session = session_;
                    request.idJson = id->dump();
                    if (!pendingApplyEditIds_.insert(request.idJson).second) continue;
                    const Json *edit = params ? params->find("edit") : nullptr;
                    if (!initialized_ || !edit || !readWorkspaceEdit(*edit, &request.edits)) {
                        replyApplyEdit(request, false, "Invalid or unsupported WorkspaceEdit");
                    } else if (!editsCurrent(request.edits)) {
                        replyApplyEdit(request, false, "Document version mismatch");
                    } else {
                        if (const Json *label = params->find("label")) request.label = label->asString();
                        // Snapshot unversioned open targets across any approval dialog.
                        for (auto &entry : request.edits)
                            if (entry.version < 0) entry.version = documentVersion(entry.path);
                        events.applyEdits.push_back(std::move(request));
                    }
                    continue;
                }
                bool known = false;
                const std::string result =
                    serverRequestReply(name, params ? params->dump() : std::string(), &known);
                Json response = Json::makeObject();
                response.set("jsonrpc", Json::makeString("2.0"));
                response.set("id", *id);
                response.setRaw("result", result);
                send(frame(response.dump()));
            }
            continue;
        }

        const Json *id = message.find("id");
        int responseId;
        if (!nonnegativeInt(id, &responseId)) continue;

        if (responseId == pendingInitialize_ && pendingInitialize_ != -1) {
            // The initialize reply. Matched by the id this client actually sent
            // (pendingInitialize_), not the literal 1: this object is reused for
            // every server, so the old `responseId == 1` test only ever succeeded
            // for the first one and every later server stayed permanently unready.
            pendingInitialize_ = -1;
            const Json *error = message.find("error");
            if (error) {
                const Json *text = error->find("message");
                if (text && text->isString()) events.initializeError = text->stringValue;
                if (text == nullptr || !text->isString()) events.initializeError = "initialize failed";
                events.serverExited = true;
                continue;
            }
            initialized_ = true;
            // Capture the completion / signatureHelp provider capabilities from
            // the initialize result. Trigger characters tell the shell which keys
            // may start a request; resolveProvider says whether
            // completionItem/resolve is worth sending. `start()` clears them for
            // the next server.
            if (const Json *result = message.find("result")) {
                if (const Json *capabilities = result->find("capabilities")) {
                    if (const Json *provider = capabilities->find("codeActionProvider")) {
                        const Json *resolve = provider->find("resolveProvider");
                        codeActionResolveProvider_ = resolve && resolve->boolValue;
                    }
                    if (const Json *provider = capabilities->find("foldingRangeProvider"))
                        foldingRangeProvider_ = provider->isObject() || provider->boolValue;
                    if (const Json *provider = capabilities->find("documentOnTypeFormattingProvider")) {
                        const Json *first = provider->find("firstTriggerCharacter");
                        if (first && first->isString() && !first->stringValue.empty()) {
                            auto &triggers = onTypeFormattingTriggerCharacters_;
                            triggers.push_back(first->stringValue);
                            for (auto &trigger : readStringArray(provider->find("moreTriggerCharacter")))
                                if (!trigger.empty()) triggers.push_back(std::move(trigger));
                        }
                    }
                    if (const Json *provider = capabilities->find("completionProvider");
                        provider && provider->isObject()) {
                        completionTriggerCharacters_ =
                            readStringArray(provider->find("triggerCharacters"));
                        completionResolveProvider_ = false;
                        if (const Json *resolve = provider->find("resolveProvider");
                            resolve && resolve->type == Json::Type::Bool) {
                            completionResolveProvider_ = resolve->boolValue;
                        }
                    }
                    if (const Json *provider = capabilities->find("signatureHelpProvider");
                        provider && provider->isObject()) {
                        signatureHelpTriggerCharacters_ =
                            readStringArray(provider->find("triggerCharacters"));
                        signatureHelpRetriggerCharacters_ =
                            readStringArray(provider->find("retriggerCharacters"));
                    }
                }
            }
            events.completionTriggerCharacters = completionTriggerCharacters_;
            events.completionResolveProvider = completionResolveProvider_;
            events.signatureHelpTriggerCharacters = signatureHelpTriggerCharacters_;
            events.signatureHelpRetriggerCharacters = signatureHelpRetriggerCharacters_;
            sendNotification("initialized", Json::makeObject());
            events.serverReady = true;
            continue;
        }

        if (responseId == pendingCompletion_ && pendingCompletion_ != -1) {
            pendingCompletion_ = -1;
            const Json *result = message.find("result");
            if (!result) continue;
            // Both result shapes (CompletionItem[] and {items, isIncomplete}) are
            // handled by the pure parser the tests cover.
            events.completion =
                parseCompletionItemsJson(*result, &events.completionIsIncomplete);
        } else if (responseId == pendingCompletionResolve_ && pendingCompletionResolve_ != -1) {
            pendingCompletionResolve_ = -1;
            events.completionResolveAnswered = true;
            events.completionResolveToken = pendingCompletionResolveToken_;
            const std::string baseRaw = pendingCompletionResolveItem_;
            pendingCompletionResolveItem_.clear();
            const Json *result = message.find("result");
            if (message.find("error") || !result || !result->isObject()) continue;
            // Resolve replies normally carry the whole item. Merge over the
            // original so a server that sends only the resolved fields still
            // yields a complete item (label, kind, data, ...).
            std::string error;
            Json base = Json::parse(baseRaw, &error);
            Json merged;
            if (base.isObject()) {
                merged = std::move(base);
                for (const auto &entry : result->objectValue) {
                    merged.objectValue[entry.first] = entry.second;
                }
            } else {
                merged = *result;
            }
            LspCompletionItem resolved;
            if (readCompletionItem(merged, &resolved)) {
                events.completionResolved = std::move(resolved);
            }
        } else if (responseId == pendingSignatureHelp_ && pendingSignatureHelp_ != -1) {
            pendingSignatureHelp_ = -1;
            events.signatureHelpAnswered = true;
            const Json *result = message.find("result");
            if (!result) continue;
            events.signatureHelp = parseSignatureHelpJson(*result);
        } else if (responseId == pendingDefinition_ && pendingDefinition_ != -1) {
            pendingDefinition_ = -1;
            const Json *result = message.find("result");
            if (!result) continue;
            const Json *location = result;
            if (result->isArray()) {
                if (result->arrayValue.empty()) continue;
                location = &result->arrayValue.front();
            }
            LspLocation parsed;
            if (!readLocation(*location, &parsed)) continue;
            events.hasDefinition = true;
            events.definitionPath = parsed.path;
            events.definitionLine = parsed.line;
            events.definitionCharacter = parsed.character;
        } else if (responseId == pendingNavigation_ && pendingNavigation_ != -1) {
            pendingNavigation_ = -1;
            events.navigationAnswered = true;
            events.navigationKind = pendingNavigationKind_;
            const Json *result = message.find("result");
            if (!result) continue;
            if (result->isArray()) {
                for (const Json &item : result->arrayValue) {
                    LspLocation parsed;
                    if (readLocation(item, &parsed)) events.locations.push_back(std::move(parsed));
                }
            } else {
                LspLocation parsed;
                if (readLocation(*result, &parsed)) events.locations.push_back(std::move(parsed));
            }
            // A plain "Go to Definition" still goes through the old single-result
            // path so existing callers keep working.
            if (events.navigationKind == kLspDefinition && !events.locations.empty()) {
                events.hasDefinition = true;
                events.definitionPath = events.locations.front().path;
                events.definitionLine = events.locations.front().line;
                events.definitionCharacter = events.locations.front().character;
            }
        } else if (responseId == pendingRename_ && pendingRename_ != -1) {
            pendingRename_ = -1;
            const Json *error = message.find("error");
            if (error) {
                events.renameAnswered = true;
                if (const Json *text = error->find("message")) events.renameError = text->stringValue;
                continue;
            }
            const Json *result = message.find("result");
            if (!result || !result->isObject()) {
                events.renameAnswered = true;
                events.renameError = "no edits";
                continue;
            }
            std::vector<LspRenameEdit> edits;
            events.renameAnswered = true;
            if (!readWorkspaceEdit(*result, &edits) || !editsCurrent(edits)) {
                events.renameError = "Invalid, unsupported or stale WorkspaceEdit";
                continue;
            }
            events.renameEdits = std::move(edits);
        } else if (responseId == pendingSymbols_ && pendingSymbols_ != -1) {
            pendingSymbols_ = -1;
            events.symbolsAnswered = true;
            const Json *result = message.find("result");
            if (!result || !result->isArray()) continue;
            for (const Json &item : result->arrayValue) {
                readDocumentSymbols(item, 0, &events.symbols);
            }
        } else if (responseId == pendingHover_ && pendingHover_ != -1) {
            pendingHover_ = -1;
            events.hoverAnswered = true;
            const Json *result = message.find("result");
            if (!result || !result->isObject()) continue;
            const Json *contents = result->find("contents");
            if (!contents) continue;

            LspHover hover;
            std::string text;
            bool markdown = true;
            // MarkupContent: { kind: "markdown"|"plaintext", value: "..." }
            if (const Json *kind = contents->find("kind")) {
                markdown = kind->stringValue != "plaintext";
            }
            if (const Json *value = contents->find("value")) {
                text = value->stringValue;
            } else if (contents->isString()) {
                // A bare MarkedString.
                text = contents->stringValue;
                markdown = false;
            } else if (contents->isArray()) {
                // MarkedString[]: each element is a string or {language, value}.
                for (const Json &item : contents->arrayValue) {
                    if (item.isString()) {
                        if (!text.empty()) text += "\n\n";
                        text += item.stringValue;
                        markdown = false;
                    } else if (item.isObject()) {
                        const Json *value = item.find("value");
                        if (!value) continue;
                        if (!text.empty()) text += "\n\n";
                        text += "```";
                        if (const Json *language = item.find("language"))
                            text += language->stringValue;
                        text += "\n" + value->stringValue + "\n```";
                    }
                }
            }
            if (text.empty()) continue;
            hover.markdown = std::move(text);
            hover.isMarkdown = markdown;
            events.hover = std::move(hover);
        } else if (responseId == pendingFormatting_ && pendingFormatting_ != -1) {
            pendingFormatting_ = -1;
            events.hasFormatting = true;
            events.formattingPath = pendingFormattingPath_;
            pendingFormattingPath_.clear();
            const Json *result = message.find("result");
            if (!result || !result->isArray()) continue;
            for (const Json &item : result->arrayValue) {
                const Json *range = item.find("range");
                const Json *newText = item.find("newText");
                if (!range || !newText) continue;
                LspTextEdit edit;
                edit.newText = newText->stringValue;
                if (const Json *start = range->find("start")) {
                    if (const Json *line = start->find("line"))
                        edit.startLine = static_cast<int>(line->numberValue);
                    if (const Json *character = start->find("character"))
                        edit.startChar = static_cast<int>(character->numberValue);
                }
                if (const Json *end = range->find("end")) {
                    if (const Json *line = end->find("line"))
                        edit.endLine = static_cast<int>(line->numberValue);
                    if (const Json *character = end->find("character"))
                        edit.endChar = static_cast<int>(character->numberValue);
                }
                events.formatting.push_back(std::move(edit));
            }
        } else if (responseId == pendingOnType_.id) {
            pendingOnType_.id = -1;
            if (documentVersion(pendingOnType_.path) != pendingOnType_.version) continue;
            events.onTypeFormattingAnswered = true;
            events.onTypeFormattingPath = pendingOnType_.path;
            events.onTypeFormattingVersion = pendingOnType_.version;
            const Json *result = message.find("result");
            if (!result || !result->isArray() || message.find("error")) continue;
            for (const Json &item : result->arrayValue) {
                LspTextEdit edit;
                if (!readTextEdit(item, &edit)) {
                    events.onTypeFormatting.clear(); // never apply a partial format
                    break;
                }
                events.onTypeFormatting.push_back(std::move(edit));
            }
        } else if (responseId == pendingFolding_.id) {
            pendingFolding_.id = -1;
            if (documentVersion(pendingFolding_.path) != pendingFolding_.version) continue;
            events.foldingRangesAnswered = true;
            events.foldingRangesPath = pendingFolding_.path;
            events.foldingRangesVersion = pendingFolding_.version;
            const Json *result = message.find("result");
            if (!result || !result->isArray() || message.find("error")) continue;
            // syntaxRangeProvider.ts:76-81,172-209. The editor must additionally
            // validate endLine against its actual line count before using ranges.
            auto &ranges = events.foldingRanges;
            for (const Json &item : result->arrayValue) {
                LspFoldingRange range;
                if (!nonnegativeInt(item.find("startLine"), &range.startLine) ||
                    !nonnegativeInt(item.find("endLine"), &range.endLine) ||
                    range.startLine >= range.endLine) continue;
                if (const Json *kind = item.find("kind")) range.kind = kind->asString();
                ranges.push_back(std::move(range));
            }
            std::stable_sort(ranges.begin(), ranges.end(), [](const auto &a, const auto &b) {
                return a.startLine < b.startLine;
            });
            ranges.erase(std::unique(ranges.begin(), ranges.end(), [](const auto &a, const auto &b) {
                return a.startLine == b.startLine;
            }), ranges.end());
        } else if (pendingCommands_.erase(responseId)) {
            if (message.find("error")) events.commandErrors.push_back(responseError(message));
        } else if (responseId == pendingResolveAction_) {
            pendingResolveAction_ = -1;
            LspCodeAction original = std::move(resolvingAction_);
            if (!isCurrent(original)) continue;
            events.codeActionResolveAnswered = true;
            const Json *result = message.find("result");
            if (!result || !result->isObject() || message.find("error")) {
                events.codeActionError = responseError(message);
                continue;
            }
            Json merged = Json::parse(original.rawJson);
            for (const auto &[key, value] : result->objectValue) merged.set(key, value);
            auto parsed = parseCodeActions(Json::makeArray().push(std::move(merged)).dump());
            if (parsed.empty()) continue;
            auto &action = parsed.front();
            action.path = original.path;
            action.version = original.version;
            action.session = original.session;
            action.needsResolve = false;
            for (auto &edit : action.edits)
                if (edit.version < 0) edit.version = documentVersion(edit.path);
            if (isCurrent(action)) events.codeActionResolved = std::move(action);
        } else if (responseId == pendingCodeActions_.id) {
            pendingCodeActions_.id = -1;
            if (documentVersion(pendingCodeActions_.path) != pendingCodeActions_.version) continue;
            events.codeActionsPath = pendingCodeActions_.path;
            events.codeActionsVersion = pendingCodeActions_.version;
            events.codeActionsTriggerKind = pendingActionTriggerKind_;
            if (std::getenv("NIGHTCODE_LSP_TRACE")) {
                FILE *trace = nullptr;
                fopen_s(&trace, "D:\\\\Dev\\\\nightcode\\\\build\\\\lsp-codeactions.txt", "a");
                if (trace) {
                    std::fprintf(trace, "RESP %s\n", raw.c_str());
                    std::fclose(trace);
                }
            }
            events.codeActionsAnswered = true;
            const Json *result = message.find("result");
            if (!result || !result->isArray()) continue;
            for (auto &action : parseCodeActions(result->dump())) {
                action.path = events.codeActionsPath;
                action.version = events.codeActionsVersion;
                action.session = session_;
                action.needsResolve &= codeActionResolveProvider_;
                for (auto &edit : action.edits)
                    if (edit.version < 0) edit.version = documentVersion(edit.path);
                if (isCurrent(action) && (action.appliesEdit() || !action.command.empty() || action.needsResolve))
                    events.codeActions.push_back(std::move(action));
            }
        }
    }
    return events;
}

LspClient::~LspClient() { stop(); }

}  // namespace nc
