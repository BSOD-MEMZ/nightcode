#include "lsp.hpp"

#include <algorithm>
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
    pendingCodeActions_ = -1;
    pendingFormattingPath_.clear();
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

    // initialize -> initialized, the handshake every LSP server expects.
    Json clientCapabilities = Json::makeObject();
    Json completionItem = Json::makeObject();
    completionItem.set("snippetSupport", Json::makeBool(false));
    // ask for commitCharacters so acceptSuggestionOnCommitCharacter can use the
    // server's own list instead of a guess.
    completionItem.set("commitCharactersSupport", Json::makeBool(true));
    Json completion = Json::makeObject();
    completion.set("completionItem", completionItem);
    // Hover: markdown first, plaintext as the fallback the protocol allows.
    Json hover = Json::makeObject();
    Json formats = Json::makeArray();
    formats.push(Json::makeString("markdown"));
    formats.push(Json::makeString("plaintext"));
    hover.set("contentFormat", formats);
    Json textDocument = Json::makeObject();
    textDocument.set("completion", completion);
    textDocument.set("hover", hover);
    clientCapabilities.set("textDocument", textDocument);

    Json params = Json::makeObject();
    params.set("processId", Json::makeNumber(static_cast<double>(GetCurrentProcessId())));
    params.set("rootUri", Json::makeString(toUri(root)));
    params.set("capabilities", clientCapabilities);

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
    return !out->path.empty();
}

// Reads a WorkspaceEdit into `out`: either `changes` (map uri -> TextEdit[]) or
// `documentChanges` (TextDocumentEdit[]). The latter is what clangd and pyright
// send for a rename, and its edits are the same shape.
void readWorkspaceEdit(const Json &edit, std::vector<LspRenameEdit> *out) {
    auto pushEdits = [&](const std::string &uri, const Json &edits) {
        if (!edits.isArray()) return;
        for (const Json &item : edits.arrayValue) {
            const Json *range = item.find("range");
            const Json *newText = item.find("newText");
            if (!range || !newText) continue;
            LspRenameEdit entry;
            entry.path = LspClient::fromUri(uri);
            entry.newText = newText->stringValue;
            if (const Json *start = range->find("start")) {
                if (const Json *line = start->find("line"))
                    entry.startLine = static_cast<int>(line->numberValue);
                if (const Json *character = start->find("character"))
                    entry.startChar = static_cast<int>(character->numberValue);
            }
            if (const Json *end = range->find("end")) {
                if (const Json *line = end->find("line"))
                    entry.endLine = static_cast<int>(line->numberValue);
                if (const Json *character = end->find("character"))
                    entry.endChar = static_cast<int>(character->numberValue);
            }
            out->push_back(std::move(entry));
        }
    };

    if (const Json *changes = edit.find("changes")) {
        if (changes->isObject()) {
            for (const auto &entry : changes->objectValue) {
                pushEdits(entry.first, entry.second);
            }
        }
    }
    if (const Json *documentChanges = edit.find("documentChanges")) {
        if (documentChanges->isArray()) {
            for (const Json &item : documentChanges->arrayValue) {
                const Json *textDocument = item.find("textDocument");
                const Json *edits = item.find("edits");
                if (!textDocument || !edits) continue;
                const Json *uri = textDocument->find("uri");
                if (!uri) continue;
                pushEdits(uri->stringValue, *edits);
            }
        }
    }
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

    const Json *range = item.find("selectionRange");
    if (!range) {
        if (const Json *location = item.find("location")) range = location->find("range");
    }
    if (!range) range = item.find("range");
    if (range) {
        if (const Json *start = range->find("start")) {
            if (const Json *line = start->find("line")) {
                symbol.line = static_cast<int>(line->numberValue);
            }
            if (const Json *character = start->find("character")) {
                symbol.character = static_cast<int>(character->numberValue);
            }
        }
    }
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
    params.set("textDocument", textDocumentItem(path, languageId, text));
    sendNotification("textDocument/didOpen", params);
    documentVersions_[uri] = 1;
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
    documentVersions_.erase(uri);
    Json params = Json::makeObject();
    params.set("textDocument", Json::makeObject().set("uri", Json::makeString(uri)));
    sendNotification("textDocument/didClose", params);
}

void LspClient::requestCompletion(const std::wstring &path, int line, int character) {
    Json request = Json::makeObject();
    request.set("jsonrpc", Json::makeString("2.0"));
    const int id = nextId();
    request.set("id", Json::makeNumber(id));
    request.set("method", Json::makeString("textDocument/completion"));
    request.set("params", positionParams(path, line, character));
    pendingCompletion_ = id;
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
                                   const std::string &only) {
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
    context.set("triggerKind", Json::makeNumber(1));
    context.set("diagnostics", std::move(diagnosticList));

    Json params = Json::makeObject();
    params.set("textDocument", Json::makeObject().set("uri", Json::makeString(toUri(path))));
    params.set("range", std::move(range));
    params.set("context", std::move(context));
    if (!only.empty()) params.set("only", Json::makeArray().push(Json::makeString(only)));

    Json request = Json::makeObject();
    request.set("jsonrpc", Json::makeString("2.0"));
    const int id = nextId();
    request.set("id", Json::makeNumber(id));
    request.set("method", Json::makeString("textDocument/codeAction"));
    request.set("params", params);
    pendingCodeActions_ = id;
    send(frame(request.dump()));
}

std::vector<LspCodeAction> LspClient::parseCodeActions(const std::string &resultJson) {
    std::vector<LspCodeAction> actions;
    std::string error;
    const Json result = Json::parse(resultJson, &error);
    if (!result.isArray()) return actions;

    // A TextEdit array inside a WorkspaceEdit. `changes` is
    // { uri: TextEdit[] }; `documentChanges` is
    // [{ textDocument: { uri }, edits: TextEdit[] }]. Both shapes occur:
    // clangd/pyright use `changes`, servers that support versioned edits use
    // `documentChanges`.
    auto appendEditsForUri = [](const std::string &uri, const Json &list, LspCodeAction *action) {
        if (!list.isArray()) return;
        const std::wstring path = fromUri(uri);
        for (const Json &editItem : list.arrayValue) {
            const Json *range = editItem.find("range");
            const Json *newText = editItem.find("newText");
            if (!range || !newText) continue;
            LspRenameEdit edit;
            edit.path = path;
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
            action->edits.push_back(std::move(edit));
        }
    };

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
        // A plain Command result carries `command` and no `edit`.
        if (const Json *edit = item.find("edit"); edit && edit->isObject()) {
            if (const Json *changes = edit->find("changes"); changes && changes->isObject()) {
                for (const auto &entry : changes->objectValue) {
                    appendEditsForUri(entry.first, entry.second, &action);
                }
            }
            if (const Json *documentChanges = edit->find("documentChanges");
                documentChanges && documentChanges->isArray()) {
                for (const Json &change : documentChanges->arrayValue) {
                    const Json *document = change.find("textDocument");
                    const Json *edits = change.find("edits");
                    if (!document || !edits) continue;
                    const Json *uri = document->find("uri");
                    if (!uri || !uri->isString()) continue;
                    appendEditsForUri(uri->stringValue, *edits, &action);
                }
            }
        }
        const Json *command = item.find("command");
        if (command) {
            if (command->isString()) {
                action.command = command->stringValue;
            } else if (command->isObject()) {
                if (const Json *id = command->find("command"); id && id->isString()) {
                    action.command = id->stringValue;
                }
            }
        }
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
        if (!id) continue;
        const int responseId = static_cast<int>(id->numberValue);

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
            sendNotification("initialized", Json::makeObject());
            events.serverReady = true;
            continue;
        }

        if (responseId == pendingCompletion_ && pendingCompletion_ != -1) {
            pendingCompletion_ = -1;
            const Json *result = message.find("result");
            if (!result) continue;
            const Json *items = result;
            if (result->isObject()) {
                if (const Json *nested = result->find("items")) items = nested;
            }
            if (!items || !items->isArray()) continue;
            for (const Json &item : items->arrayValue) {
                LspCompletionItem completion;
                if (const Json *label = item.find("label")) completion.label = label->stringValue;
                if (const Json *detail = item.find("detail")) completion.detail = detail->stringValue;
                if (const Json *insert = item.find("insertText"))
                    completion.insertText = insert->stringValue;
                else
                    completion.insertText = completion.label;
                if (const Json *kind = item.find("kind"))
                    completion.kind = static_cast<int>(kind->numberValue);
                // client capability commitCharactersSupport: the server names the
                // characters that accept this item (`.` `(` `;` ...). VS Code's
                // acceptSuggestionOnCommitCharacter uses exactly this list.
                if (const Json *chars = item.find("commitCharacters");
                    chars && chars->isArray()) {
                    for (const Json &entry : chars->arrayValue) {
                        if (entry.isString() && !entry.stringValue.empty()) {
                            completion.commitCharacters.push_back(entry.stringValue[0]);
                        }
                    }
                }
                if (!completion.label.empty()) {
                    events.completion.push_back(std::move(completion));
                }
            }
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
            readWorkspaceEdit(*result, &edits);
            // Servers that implement rename/resolve return placeholders whose newText
            // is empty and expect one resolve round-trip per edit. This client does not
            // track those handles, so it applies whatever text arrived: clangd and
            // pyright both fill newText in the first reply, and an empty edit is
            // skipped by the caller instead of replacing text with nothing.
            events.renameAnswered = true;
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
        } else if (responseId == pendingCodeActions_ && pendingCodeActions_ != -1) {
            pendingCodeActions_ = -1;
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
            events.codeActions = parseCodeActions(result->dump());
        }
    }
    return events;
}

LspClient::~LspClient() { stop(); }

}  // namespace nc
