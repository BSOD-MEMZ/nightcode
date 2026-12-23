// LSP framing and URI helpers. These are pure functions, so the byte-level
// protocol is verified without spawning a real language server.
//
// One case does spawn a process: `--fake-server` makes this same executable act as
// a minimal LSP server, which is how the initialize handshake is covered. That
// regression matters because the previous client matched the initialize reply
// against a hardcoded id of 1, so the *second* server a reused LspClient started
// never became ready and every request path went silent.
#include "../src/lsp.hpp"
#include "../src/json.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <chrono>
#include <thread>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

// A minimal LSP server: answers `initialize` (with whatever id arrived) and then
// keeps draining stdin so the client's writes never block.
int runFakeServer() {
    std::string inbox;
    char buffer[4096];
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    auto send = [output](const std::string &json) {
        const auto framed = nc::LspClient::frame(json);
        DWORD written = 0;
        WriteFile(output, framed.data(), static_cast<DWORD>(framed.size()), &written, nullptr);
    };
    int editReplies = 0;
    bool good = true;
    for (;;) {
        DWORD read = 0;
        if (!ReadFile(input, buffer, sizeof(buffer), &read, nullptr) || read == 0) break;
        inbox.append(buffer, read);
        std::vector<std::string> messages;
        nc::LspClient::parseFrames(inbox, messages);
        for (const std::string &raw : messages) {
            const auto msg = nc::Json::parse(raw);
            const auto *id = msg.find("id"), *method = msg.find("method");
            if (!id) continue;
            if (!method) {
                const auto *result = msg.find("result");
                const auto *applied = result ? result->find("applied") : nullptr;
                const bool expected = id->asString() == "apply";
                good &= applied && applied->type == nc::Json::Type::Bool && applied->boolValue == expected;
                if (!expected) good &= result && result->find("failureReason");
                ++editReplies;
                continue;
            }
            const std::string prefix = "{\"jsonrpc\":\"2.0\",\"id\":" + id->dump();
            auto reply = [&](const std::string &result) { send(prefix + ",\"result\":" + result + "}"); };
            auto fail = [&](const std::string &error) {
                send(prefix + ",\"error\":{\"code\":-32602,\"message\":\"" + error + "\"}}");
            };
            const std::string name = method->asString();
            const auto *params = msg.find("params");
            if (name == "initialize") {
                reply(R"j({"capabilities":{"completionProvider":{"triggerCharacters":[".","::","<",">","\"","/","@"],"resolveProvider":true},"signatureHelpProvider":{"triggerCharacters":["(",","],"retriggerCharacters":[")"]},"codeActionProvider":{"resolveProvider":true},"documentOnTypeFormattingProvider":{"firstTriggerCharacter":";","moreTriggerCharacter":["}","\n"]},"foldingRangeProvider":{}}})j");
            } else if (name == "textDocument/codeAction") {
                if (!params || params->find("only") || raw.find(R"("only":["quickfix"])" ) == std::string::npos ||
                    raw.find(R"("triggerKind":2)") == std::string::npos ||
                    raw.find(R"("code":"missingName")") == std::string::npos) fail("bad context");
                else reply(R"([{"title":"Fix","data":{"handle":42}},{"title":"Other","command":"server.only","arguments":["xyz",true]}])");
            } else if (name == "codeAction/resolve") {
                if (!params || params->dump() != R"({"data":{"handle":42},"title":"Fix"})") fail("lost handle");
                else reply(R"({"edit":{"changes":{"file:///D:/a.cpp":[{"range":{"start":{"line":0,"character":0},"end":{"line":0,"character":1}},"newText":"b"}]}},"command":{"title":"Post","command":"server.post","arguments":[{"id":23}]}})");
            } else if (name == "workspace/executeCommand") {
                if (params && params->dump() == R"({"arguments":[{"id":23}],"command":"server.post"})") {
                    send(R"({"jsonrpc":"2.0","method":"workspace/applyEdit","id":"apply","params":{"label":"server fix","edit":{"changes":{"file:///D:/a.cpp":[{"range":{"start":{"line":0,"character":0},"end":{"line":0,"character":1}},"newText":"c"}]}}}})");
                    send(R"({"jsonrpc":"2.0","method":"workspace/applyEdit","id":32,"params":{"edit":{"documentChanges":[{"kind":"delete","uri":"file:///D:/a.cpp"}]}}})");
                    send(R"({"jsonrpc":"2.0","method":"workspace/applyEdit","id":33,"params":{"edit":{"documentChanges":[{"textDocument":{"uri":"file:///D:/a.cpp","version":0},"edits":[{"range":{"start":{"line":0,"character":0},"end":{"line":0,"character":1}},"newText":"c"}]}]}}})");
                    send(R"({"jsonrpc":"2.0","method":"workspace/applyEdit","id":34,"params":{"edit":{"changes":{}}}})");
                    reply("null");
                } else if (params && params->dump() == R"({"arguments":["xyz",true],"command":"server.only"})") {
                    fail(editReplies == 4 && good ? "test complete" : "bad applyEdit replies");
                } else fail("bad command arguments");
            } else if (name == "textDocument/onTypeFormatting") {
                if (!params || params->dump() != R"({"ch":";","options":{"insertSpaces":true,"tabSize":2},"position":{"character":2,"line":0},"textDocument":{"uri":"file:///D:/a.cpp"}})") fail("bad onTypeFormatting");
                else reply(R"([{"range":{"start":{"line":0,"character":0},"end":{"line":0,"character":0}},"newText":"  "}])");
            } else if (name == "textDocument/foldingRange") {
                if (!params || params->dump() != R"({"textDocument":{"uri":"file:///D:/a.cpp"}})") fail("bad foldingRange");
                else reply(R"([{"startLine":4,"endLine":6},{"startLine":0,"endLine":8,"kind":"region"},{"startLine":4,"endLine":5},{"startLine":-1,"endLine":10},{"startLine":2,"endLine":2}])");
            }
        }
    }
    return 0;
}

// Drives one start/handshake/stop cycle and reports whether the client reached
// `serverReady`. `restartRound` is only used in the failure message.
bool handshakeOnce(nc::LspClient &client, const std::wstring &root,
                   const std::wstring &commandLine, int restartRound) {
    if (!client.start(root, commandLine)) {
        std::printf("FAIL: client.start refused on round %d\n", restartRound);
        ++failures;
        return false;
    }
    bool ready = false;
    for (int i = 0; i < 200 && !ready; ++i) {  // ~10 s at 50 ms
        const nc::LspEvents events = client.pump();
        if (events.serverReady) ready = true;
        if (!events.initializeError.empty()) {
            std::printf("FAIL: initialize error on round %d: %s\n", restartRound,
                        events.initializeError.c_str());
            ++failures;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    client.stop();
    return ready;
}

bool isTrue(const nc::Json *value) {
    return value && value->type == nc::Json::Type::Bool && value->boolValue;
}

bool stringArrayContains(const nc::Json *array, const char *expected) {
    if (!array || !array->isArray()) return false;
    for (const nc::Json &entry : array->arrayValue) {
        if (entry.isString() && entry.stringValue == expected) return true;
    }
    return false;
}

template<class Done>
nc::LspEvents waitFor(nc::LspClient &client, Done done, const char *label) {
    for (int i = 0; i < 300; ++i) {
        auto events = client.pump();
        if (done(events)) return events;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(false, label);
    return {};
}

void exerciseActions(nc::LspClient &client) {
    using namespace nc;
    const std::wstring path = L"D:\\a.cpp";
    check(client.codeActionResolveProvider() && client.foldingRangeProvider(), "resolve/fold capabilities");
    check(client.onTypeFormattingTriggerCharacters() == std::vector<std::string>{";", "}", "\n"},
          "first and more trigger characters");
    client.didOpen(path, "cpp", "a;\n");
    check(client.documentVersion(path) == 1, "version on open");
    check(!client.requestOnTypeFormatting(path, 0, 2, "x", 2, true), "ignore non-trigger");
    check(client.requestOnTypeFormatting(path, 0, 2, ";", 2, true), "send on-type format");
    const auto formatted = waitFor(client, [](auto &e) { return e.onTypeFormattingAnswered; }, "on-type reply");
    check(formatted.onTypeFormattingPath == path && formatted.onTypeFormattingVersion == 1 &&
          formatted.onTypeFormatting.size() == 1 && formatted.onTypeFormatting.front().newText == "  ",
          "on-type edits bound to document version");
    check(client.requestFoldingRanges(path), "send foldingRange");
    const auto folds = waitFor(client, [](auto &e) { return e.foldingRangesAnswered; }, "fold reply");
    check(folds.foldingRangesPath == path && folds.foldingRangesVersion == 1 &&
          folds.foldingRanges.size() == 2 && folds.foldingRanges[0].kind == "region" &&
          folds.foldingRanges[1].startLine == 4 && folds.foldingRanges[1].endLine == 6,
          "fold ranges validated, sorted and deduplicated");
    LspDiagnostic diagnostic;
    diagnostic.rawJson = R"({"code":"missingName","message":"missing","range":{"start":{"line":0,"character":0},"end":{"line":0,"character":1}}})";
    auto request = [&] { client.requestCodeActions(path, 0, 0, 0, 1, {diagnostic}, "quickfix", 2); };
    request();
    const auto list = waitFor(client, [](auto &e) { return e.codeActionsAnswered; }, "action list reply");
    check(list.codeActionsPath == path && list.codeActionsVersion == 1 &&
          list.codeActionsTriggerKind == 2 && list.codeActions.size() == 2, "automatic quick fixes");
    if (list.codeActions.size() != 2) return;
    const auto &lazy = list.codeActions.front(), &plain = list.codeActions.back();
    check(!plain.needsResolve && plain.plainCommand && !client.requestCodeActionResolve(plain),
          "do not resolve a Command");
    check(lazy.needsResolve && client.requestCodeActionResolve(lazy), "resolve lazy action");
    const auto resolved = waitFor(client, [](auto &e) { return e.codeActionResolveAnswered; }, "resolve reply");
    check(resolved.codeActionResolved.has_value(), "resolve yields an action");
    if (!resolved.codeActionResolved) return;
    const auto &action = *resolved.codeActionResolved;
    check(action.title == "Fix" && !action.needsResolve && action.command == "server.post" &&
          action.edits.size() == 1 && action.edits[0].newText == "b" && action.edits[0].version == 1,
          "resolve merges edit + command over original");
    check(!client.executeCommand(action), "command not dispatched before edit");
    client.didChange(path, "b;\n");
    check(!client.isCurrent(lazy) && !client.requestCodeActionResolve(lazy) && !client.executeCommand(plain),
          "old action and command invalidated by didChange");
    check(client.executeCommand(action, true), "successfully applied edit dispatches server command");
    int requests = 0;
    waitFor(client, [&](auto &e) {
        for (const auto &edit : e.applyEdits) {
            ++requests;
            if (edit.idJson == "\"apply\"") {
                check(edit.label == "server fix" && edit.edits.size() == 1 &&
                      edit.edits[0].version == 2 && edit.edits[0].path == path &&
                      client.editsCurrent(edit.edits), "server edit keeps id/label/path and target version");
                check(client.replyApplyEdit(edit, true), "applyEdit success");
            } else {
                check(edit.idJson == "34", "malformed/stale changes never reach host");
                check(client.replyApplyEdit(edit, false, "declined"), "applyEdit failure");
            }
            check(!client.replyApplyEdit(edit, false), "never acknowledge an edit twice");
        }
        return requests >= 2;
    }, "applyEdit requests");
    // Responses are ordered by this fake server: the next code action is a
    // barrier proving that stale on-type/folding results did not escape pump().
    client.requestFoldingRanges(path);
    client.requestOnTypeFormatting(path, 0, 2, ";", 2, true);
    client.didClose(path);
    check(client.documentVersion(path) == -1, "closed document has no live version");
    client.didOpen(path, "cpp", "a;\n");
    request();
    const auto fresh = waitFor(client, [](auto &e) {
        check(!e.onTypeFormattingAnswered && !e.foldingRangesAnswered, "no stale results on reopen");
        return e.codeActionsAnswered;
    }, "reopened action reply");
    check(fresh.codeActions.size() == 2 && client.executeCommand(fresh.codeActions.back()),
          "command-only request");
    const auto done = waitFor(client, [](auto &e) { return !e.commandErrors.empty(); }, "command reply");
    check(done.commandErrors == std::vector<std::string>{"test complete"},
          "server received all applyEdit replies with proper ids and results");
}

}  // namespace

int main(int argc, char **argv) {
    using nc::LspClient;

    // Self-hosting mode: this executable acts as the LSP server for the handshake
    // test below, so the test needs no language server installed.
    if (argc > 1 && std::strcmp(argv[1], "--fake-server") == 0) {
        return runFakeServer();
    }

    {
        const std::string body = R"({"jsonrpc":"2.0","id":1})";
        const std::string framed = LspClient::frame(body);
        check(framed.rfind("Content-Length: ", 0) == 0, "frame starts with the header");
        check(framed.find("\r\n\r\n") != std::string::npos, "header ends with a blank line");
        check(framed.size() == body.size() + framed.find("\r\n\r\n") + 4,
              "frame length matches the body");
    }

    {
        // Two frames in one buffer, the second incomplete.
        std::string buffer = LspClient::frame(R"({"a":1})") + LspClient::frame(R"({"b":2})");
        buffer.resize(buffer.size() - 3);  // truncate the second message
        std::vector<std::string> messages;
        LspClient::parseFrames(buffer, messages);
        check(messages.size() == 1, "only the complete frame is parsed");
        check(messages[0] == R"({"a":1})", "the complete frame is exact");
        check(!buffer.empty(), "the partial frame stays buffered");

        // Feeding the rest completes it.
        const std::string second = LspClient::frame(R"({"b":2})");
        buffer += second.substr(second.size() - 3);
        LspClient::parseFrames(buffer, messages);
        check(messages.size() == 2, "the second frame completes");
        check(messages[1] == R"({"b":2})", "second frame content is exact");
    }

    {
        // A message split mid-header across reads.
        const std::string framed = LspClient::frame(R"({"x":true})");
        std::string buffer;
        std::vector<std::string> messages;
        for (size_t i = 0; i < framed.size(); ++i) {
            buffer.push_back(framed[i]);
            LspClient::parseFrames(buffer, messages);
        }
        check(messages.size() == 1, "byte-by-byte delivery still yields one message");
        check(messages[0] == R"({"x":true})", "content survives fragmentation");
    }

    {
        // A header without Content-Length must be dropped, not spin forever.
        std::string buffer = "X-Bad: 1\r\n\r\nbody";
        std::vector<std::string> messages;
        const bool ok = LspClient::parseFrames(buffer, messages);
        check(!ok, "malformed header reports failure");
        check(messages.empty(), "malformed header yields no message");
        check(buffer.empty(), "malformed header is discarded");
    }

    {
        const std::string uri = LspClient::toUri(L"D:\\Dev\\nightcode\\src\\main.cpp");
        check(uri == "file:///D:/Dev/nightcode/src/main.cpp", "windows path becomes a file URI");
        check(uri.find('\\') == std::string::npos, "no backslashes survive in a URI");
        check(LspClient::fromUri(uri) == L"D:\\Dev\\nightcode\\src\\main.cpp",
              "URI round-trips back to the windows path");
    }

    {
        const std::string uri = LspClient::toUri(L"D:\\a b\\c+d.cpp");
        check(uri.find(' ') == std::string::npos, "spaces are percent-encoded");
        check(LspClient::fromUri(uri) == L"D:\\a b\\c+d.cpp", "encoded URI decodes again");
    }

    {
        // CJK path. narrowAscii() used to truncate each wchar_t to its low byte, so
        // L"\u6D4B" became "K" and the URI named a file that does not exist. The
        // symptom was silent: the server published diagnostics for the real path, the
        // client compared it against the mangled one, and the count stayed 0.
        const std::wstring chinese = L"D:\\\u6D4B\u8BD5 \u9879\u76EE\\a.cpp";
        const std::string uri = LspClient::toUri(chinese);
        check(uri.rfind("file:///D:/", 0) == 0, "cjk path keeps the drive prefix");
        check(uri.find('%') != std::string::npos, "cjk bytes are percent-encoded");
        check(LspClient::fromUri(uri) == chinese, "cjk path round-trips exactly");
        // The encoded form must be the UTF-8 bytes of the characters, not low bytes.
        // 测 = E6 B5 8B, 试 = E8 AF 95.
        check(uri.find("%E6%B5%8B") != std::string::npos, "cjk encodes as UTF-8, not low bytes");
        check(uri.find("%E8%AF%95") != std::string::npos, "second cjk char encodes as UTF-8");
    }

    {
        // A UNC path already carries the two slashes after the scheme.
        const std::wstring unc = L"\\\\server\\share\\a.cpp";
        const std::string uri = LspClient::toUri(unc);
        check(uri.rfind("file://server/share", 0) == 0, "unc path keeps two slashes");
        check(LspClient::fromUri(uri) == unc, "unc path round-trips");
    }

    {
        // workspace/configuration must answer with one entry per requested item.
        // Answering {} (the old catch-all) made pyright and
        // typescript-language-server fail their startup handshake.
        bool known = false;
        const std::string reply = LspClient::serverRequestReply(
            "workspace/configuration", R"({"items":[{"section":"python"},{"section":"python.analysis"}]})",
            &known);
        check(known, "workspace/configuration is a known request");
        check(reply == "[null,null]", "workspace/configuration returns one null per item");

        const std::string empty = LspClient::serverRequestReply(
            "workspace/configuration", R"({"items":[]})", &known);
        check(empty == "[]", "workspace/configuration with no items returns an empty array");

        const std::string missing = LspClient::serverRequestReply(
            "workspace/configuration", "", &known);
        check(missing == "[]", "workspace/configuration without params returns an empty array");

        // Acknowledgements answer null; workspace/workspaceFolders claims no support.
        check(LspClient::serverRequestReply("client/registerCapability",
                                            R"({"registrations":[]})", &known) == "null",
              "registerCapability is acknowledged with null");
        check(LspClient::serverRequestReply("workspace/workspaceFolders", "", &known) == "null",
              "workspaceFolders reports no folder support");
    }

    {
        // UTF-16 columns -> byte offsets, including an astral character.
        check(LspClient::utf16ToByteOffset("abc", 0) == 0, "column 0 is byte 0");
        check(LspClient::utf16ToByteOffset("abc", 2) == 2, "ascii columns are byte offsets");
        const std::string text = "\xE4\xBD\xA0x";  // 你x : 3 bytes for the CJK char
        check(LspClient::utf16ToByteOffset(text, 1) == 3, "BMP character takes one UTF-16 unit");
        const std::string emoji = "\xF0\x9F\x98\x80y";  // 😀y : 4 bytes, 2 units
        check(LspClient::utf16ToByteOffset(emoji, 1) == 4, "astral character advances 4 bytes");
    }

    {
        // textDocument/codeAction results: a CodeAction with `changes`, one with
        // `documentChanges`, a command-only Command, and a preferred action that
        // must sort first.
        const std::string result = R"([
            {
                "title": "Add #include <string>",
                "kind": "quickfix",
                "edit": {
                    "changes": {
                        "file:///D:/proj/main.cpp": [
                            {
                                "range": {
                                    "start": {"line": 0, "character": 0},
                                    "end": {"line": 0, "character": 0}
                                },
                                "newText": "#include <string>\n"
                            }
                        ]
                    }
                }
            },
            {
                "title": "Remove unused variable",
                "kind": "quickfix",
                "isPreferred": true,
                "edit": {
                    "documentChanges": [
                        {
                            "textDocument": {"uri": "file:///D:/proj/main.cpp", "version": 3},
                            "edits": [
                                {
                                    "range": {
                                        "start": {"line": 4, "character": 2},
                                        "end": {"line": 5, "character": 0}
                                    },
                                    "newText": ""
                                }
                            ]
                        }
                    ]
                }
            },
            {"title": "Organize Imports", "command": "clangd.organizeImports", "arguments": []},
            {"title": "No payload at all"}
        ])";
        const std::vector<nc::LspCodeAction> actions = LspClient::parseCodeActions(result);
        check(actions.size() == 4, "code actions: every entry is parsed");
        if (actions.size() == 4) {
            // The preferred action sorts first.
            check(actions[0].title == "Remove unused variable", "code actions: preferred sorts first");
            check(actions[0].isPreferred, "code actions: preferred flag is read");
            check(actions[0].edits.size() == 1, "code actions: documentChanges yields edits");
            check(actions[0].edits[0].startLine == 4 && actions[0].edits[0].startChar == 2,
                  "code actions: edit range start is read");
            check(actions[0].edits[0].endLine == 5 && actions[0].edits[0].endChar == 0,
                  "code actions: edit range end is read");
            check(actions[0].edits[0].path == L"D:\\proj\\main.cpp",
                  "code actions: uri becomes a Windows path");
            check(actions[0].appliesEdit(), "code actions: an action with edits applies");

            check(actions[1].title == "Add #include <string>", "code actions: server order is kept");
            check(actions[1].kind == "quickfix", "code actions: kind is read");
            check(actions[1].edits.size() == 1, "code actions: changes yields edits");
            check(actions[1].edits[0].newText == "#include <string>\n",
                  "code actions: newText is read verbatim");

            check(actions[2].command == "clangd.organizeImports",
                  "code actions: a command-only action keeps its command");
            check(!actions[2].appliesEdit(), "code actions: a command-only action has no edits");
            check(!actions[3].appliesEdit(), "code actions: an empty action has no edits");
        }
        check(LspClient::parseCodeActions("[]").empty(), "code actions: empty array");
        check(LspClient::parseCodeActions("null").empty(), "code actions: null result");
        check(LspClient::parseCodeActions("{}").empty(), "code actions: object result is ignored");
        check(LspClient::parseCodeActions(R"([
            {"title":"unsupported","edit":{"documentChanges":[{"kind":"create"}]},"command":"do.not.run"},
            {"title":"invalid range","edit":{"changes":{"file:///D:/a.cpp":[{"range":{},"newText":"x"}]}}},
            {"title":"disabled","disabled":{"reason":"unavailable"},"command":"do.not.run"},
            {"title":"bad arguments","command":{"command":"bad","arguments":{}}},
            {"title":"wrong scheme","edit":{"changes":{"untitled:test":[]}}}
        ])").empty(), "unsafe, malformed and disabled actions are not executable");
        if (!actions.empty() && !actions.front().edits.empty())
            check(actions.front().edits.front().version == 3, "versioned edit retains the server version");
    }

    {
        // Initialize capabilities. `clientCapabilitiesJson()` is pure, so the
        // advertisement can be asserted without spawning a server.
        std::string error;
        const nc::Json caps = nc::Json::parse(LspClient::clientCapabilitiesJson(), &error);
        check(error.empty() && caps.isObject(), "client capabilities is a JSON object");
        const nc::Json *textDocument = caps.find("textDocument");
        check(textDocument != nullptr, "client capabilities carry textDocument");
        const auto *workspace = caps.find("workspace");
        check(workspace && isTrue(workspace->find("applyEdit")) && workspace->find("executeCommand") &&
              workspace->find("workspaceEdit") && isTrue(workspace->find("workspaceEdit")->find("documentChanges")),
              "workspace advertises applyEdit, versioned text edits and executeCommand");
        const auto *action = textDocument ? textDocument->find("codeAction") : nullptr;
        const auto *resolve = action ? action->find("resolveSupport") : nullptr;
        check(action && isTrue(action->find("dataSupport")) && action->find("codeActionLiteralSupport") &&
              resolve && stringArrayContains(resolve->find("properties"), "edit") &&
              stringArrayContains(resolve->find("properties"), "command"), "lazy action negotiation");
        check(textDocument && textDocument->find("onTypeFormatting") && textDocument->find("foldingRange") &&
              isTrue(textDocument->find("foldingRange")->find("lineFoldingOnly")), "format and folding capabilities");
        const nc::Json *completion =
            textDocument ? textDocument->find("completion") : nullptr;
        const nc::Json *completionItem =
            completion ? completion->find("completionItem") : nullptr;
        check(completionItem != nullptr, "completion item capabilities are advertised");
        if (completionItem) {
            check(isTrue(completionItem->find("snippetSupport")),
                  "completion advertises snippetSupport");
            check(isTrue(completionItem->find("commitCharactersSupport")),
                  "completion advertises commitCharactersSupport");
            const nc::Json *formats = completionItem->find("documentationFormat");
            check(stringArrayContains(formats, "markdown") &&
                      stringArrayContains(formats, "plaintext"),
                  "completion documentationFormat offers markdown and plaintext");
            check(isTrue(completionItem->find("labelDetailsSupport")),
                  "completion advertises labelDetailsSupport");
            const nc::Json *resolve = completionItem->find("resolveSupport");
            const nc::Json *properties = resolve ? resolve->find("properties") : nullptr;
            check(properties && properties->isArray() &&
                      properties->arrayValue.size() == 4,
                  "completion resolveSupport lists four properties");
            check(stringArrayContains(properties, "documentation") &&
                      stringArrayContains(properties, "detail") &&
                      stringArrayContains(properties, "additionalTextEdits") &&
                      stringArrayContains(properties, "command"),
                  "completion resolveSupport names documentation/detail/additionalTextEdits/command");
        }

        const nc::Json *signatureHelp =
            textDocument ? textDocument->find("signatureHelp") : nullptr;
        check(signatureHelp != nullptr, "signatureHelp capabilities are advertised");
        if (signatureHelp) {
            check(isTrue(signatureHelp->find("contextSupport")),
                  "signatureHelp advertises contextSupport");
            const nc::Json *information =
                signatureHelp->find("signatureInformation");
            check(information != nullptr,
                  "signatureHelp advertises signatureInformation");
            if (information) {
                const nc::Json *formats = information->find("documentationFormat");
                check(stringArrayContains(formats, "markdown") &&
                          stringArrayContains(formats, "plaintext"),
                      "signatureHelp documentationFormat offers markdown and plaintext");
                const nc::Json *parameterInformation =
                    information->find("parameterInformation");
                const nc::Json *labelOffsets =
                    parameterInformation ? parameterInformation->find("labelOffsetSupport")
                                         : nullptr;
                check(isTrue(labelOffsets),
                      "signatureHelp advertises parameter label offsets");
                check(isTrue(information->find("activeParameterSupport")),
                      "signatureHelp advertises activeParameterSupport");
            }
        }
    }

    {
        // Completion items: every field the suggest widget and
        // completionItem/resolve need, plus the array / CompletionList shapes.
        const std::string result = R"json([
            {
                "label": "push_back",
                "kind": 2,
                "detail": "void",
                "insertText": "push_back($0)",
                "insertTextFormat": 2,
                "commitCharacters": ["(", ";"],
                "textEdit": {
                    "range": {
                        "start": {"line": 3, "character": 4},
                        "end": {"line": 3, "character": 8}
                    },
                    "newText": "push_back"
                },
                "additionalTextEdits": [
                    {
                        "range": {
                            "start": {"line": 0, "character": 0},
                            "end": {"line": 0, "character": 0}
                        },
                        "newText": "#include <vector>\n"
                    }
                ],
                "documentation": {"kind": "markdown", "value": "**Appends** to the vector."},
                "labelDetails": {"detail": "(value)", "description": "std::vector"},
                "filterText": "pushback",
                "sortText": "0001",
                "data": {"id": 42, "revision": {"nested": true}}
            },
            {
                "label": "helper",
                "detail": "int helper()",
                "documentation": "plain documentation"
            },
            {"detail": "no label"},
            "not an object"
        ])json";
        bool isIncomplete = true;
        const std::vector<nc::LspCompletionItem> items =
            LspClient::parseCompletionItems(result, &isIncomplete);
        check(!isIncomplete, "completion: array form is not incomplete");
        check(items.size() == 2,
              "completion: array entries are parsed and invalid ones are skipped");
        if (items.size() == 2) {
            const nc::LspCompletionItem &item = items[0];
            check(item.label == "push_back", "completion: label is read");
            check(item.detail == "void", "completion: detail is read");
            check(item.kind == 2, "completion: kind is read");
            check(item.insertText == "push_back($0)", "completion: insertText is read");
            check(item.insertTextFormat == 2, "completion: snippet insertTextFormat is read");
            check(item.commitCharacters == "(;", "completion: commitCharacters are kept");
            check(item.textEdit.has_value(), "completion: textEdit is present");
            if (item.textEdit) {
                check(item.textEdit->startLine == 3 && item.textEdit->startChar == 4,
                      "completion: textEdit start is read");
                check(item.textEdit->endLine == 3 && item.textEdit->endChar == 8,
                      "completion: textEdit end is read");
                check(item.textEdit->newText == "push_back",
                      "completion: textEdit newText is read");
            }
            check(item.additionalTextEdits.size() == 1,
                  "completion: additionalTextEdits are read");
            if (!item.additionalTextEdits.empty()) {
                const nc::LspTextEdit &edit = item.additionalTextEdits[0];
                check(edit.startLine == 0 && edit.startChar == 0 &&
                          edit.endLine == 0 && edit.endChar == 0,
                      "completion: additionalTextEdits range is read");
                check(edit.newText == "#include <vector>\n",
                      "completion: additionalTextEdits newText is read");
            }
            check(item.documentation == "**Appends** to the vector.",
                  "completion: markup documentation value is read");
            check(item.documentationIsMarkdown,
                  "completion: markdown documentation is flagged");
            check(item.labelDetailsDetail == "(value)" &&
                      item.labelDetailsDescription == "std::vector",
                  "completion: labelDetails detail/description are read");
            check(item.filterText == "pushback", "completion: filterText is read");
            check(item.sortText == "0001", "completion: sortText is read");

            std::string error;
            const nc::Json data = nc::Json::parse(item.dataJson, &error);
            check(error.empty() && data.isObject(), "completion: data is raw JSON");
            if (const nc::Json *id = data.find("id")) {
                check(id->numberValue == 42, "completion: data id is preserved");
            }
            const nc::Json raw = nc::Json::parse(item.rawJson, &error);
            check(error.empty() && raw.isObject(), "completion: raw item is full JSON");
            const nc::Json *rawLabel = raw.find("label");
            check(rawLabel && rawLabel->stringValue == "push_back",
                  "completion: raw item keeps the label");
            const nc::Json *rawData = raw.find("data");
            const nc::Json *revision = rawData ? rawData->find("revision") : nullptr;
            check(isTrue(revision ? revision->find("nested") : nullptr),
                  "completion: raw item keeps nested data");

            const nc::LspCompletionItem &plain = items[1];
            check(plain.label == "helper", "completion: second label is read");
            check(plain.insertText == "helper",
                  "completion: insertText falls back to the label");
            check(plain.insertTextFormat == 1,
                  "completion: default insertTextFormat is plain text");
            check(!plain.textEdit.has_value(),
                  "completion: missing textEdit stays empty");
            check(plain.documentation == "plain documentation",
                  "completion: string documentation is read");
            check(!plain.documentationIsMarkdown,
                  "completion: bare string documentation is not markdown");
        }

        const std::string listResult =
            R"json({"isIncomplete": true, "items": [{"label": "alpha"}, {"label": "beta"}]})json";
        bool listIncomplete = false;
        const std::vector<nc::LspCompletionItem> list =
            LspClient::parseCompletionItems(listResult, &listIncomplete);
        check(listIncomplete, "completion: CompletionList.isIncomplete is read");
        check(list.size() == 2, "completion: CompletionList items are read");
        if (list.size() == 2) {
            check(list[0].label == "alpha" && list[1].label == "beta",
                  "completion: CompletionList keeps server order");
        }

        bool nullIncomplete = true;
        check(LspClient::parseCompletionItems("null", &nullIncomplete).empty(),
              "completion: null result is empty");
        check(!nullIncomplete, "completion: null result is not incomplete");
        check(LspClient::parseCompletionItems("{}").empty(),
              "completion: object without items is empty");
        check(LspClient::parseCompletionItems(R"({"items":[]})").empty(),
              "completion: empty items array is empty");
    }

    {
        // SignatureHelp: both ParameterInformation.label forms and both
        // documentation forms, plus activeSignature/activeParameter.
        const std::string result = R"json({
            "signatures": [
                {
                    "label": "void foo(int a, const char* b)",
                    "documentation": {"kind": "markdown", "value": "Does **foo**."},
                    "activeParameter": 1,
                    "parameters": [
                        {"label": "int a", "documentation": "The count"},
                        {"label": [16, 29], "documentation": {"kind": "markdown", "value": "The `name`"}}
                    ]
                },
                {
                    "label": "void foo()",
                    "documentation": "No arguments"
                }
            ],
            "activeSignature": 0,
            "activeParameter": 1
        })json";
        const std::optional<nc::LspSignatureHelp> help = LspClient::parseSignatureHelp(result);
        check(help.has_value(), "signature help: object result parses");
        if (help) {
            check(help->activeSignature == 0, "signature help: activeSignature is read");
            check(help->activeParameter == 1, "signature help: activeParameter is read");
            check(help->signatures.size() == 2, "signature help: signatures are read");
            if (help->signatures.size() == 2) {
                const nc::LspSignatureInformation &signature = help->signatures[0];
                check(signature.label == "void foo(int a, const char* b)",
                      "signature help: signature label is read");
                check(signature.documentation == "Does **foo**.",
                      "signature help: markup documentation is read");
                check(signature.documentationIsMarkdown,
                      "signature help: markdown documentation is flagged");
                check(signature.activeParameter == 1,
                      "signature help: per-signature activeParameter is read");
                check(signature.parameters.size() == 2,
                      "signature help: parameters are read");
                if (signature.parameters.size() == 2) {
                    const nc::LspParameterInformation &first = signature.parameters[0];
                    check(first.label == "int a", "signature help: string label is read");
                    check(!first.hasLabelOffsets,
                          "signature help: string label has no offsets");
                    check(first.documentation == "The count" &&
                              !first.documentationIsMarkdown,
                          "signature help: parameter string documentation is plain");
                    const nc::LspParameterInformation &second = signature.parameters[1];
                    check(second.hasLabelOffsets,
                          "signature help: [start,end] label marks offsets");
                    check(second.labelStart == 16 && second.labelEnd == 29,
                          "signature help: label offsets are read");
                    if (second.labelStart >= 0 && second.labelEnd >= second.labelStart &&
                        static_cast<size_t>(second.labelEnd) <= signature.label.size()) {
                        check(signature.label.substr(static_cast<size_t>(second.labelStart),
                                                     static_cast<size_t>(second.labelEnd -
                                                                         second.labelStart)) ==
                                  "const char* b",
                              "signature help: offsets select the parameter text");
                    }
                    check(second.documentation == "The `name`" &&
                              second.documentationIsMarkdown,
                          "signature help: parameter markdown documentation is flagged");
                }
                const nc::LspSignatureInformation &second = help->signatures[1];
                check(second.label == "void foo()", "signature help: second signature is read");
                check(second.documentation == "No arguments" &&
                          !second.documentationIsMarkdown,
                      "signature help: string documentation is plain");
                check(second.activeParameter == -1,
                      "signature help: missing per-signature activeParameter is -1");
                check(second.parameters.empty(),
                      "signature help: missing parameters stays empty");
            }
        }
        const std::optional<nc::LspSignatureHelp> none =
            LspClient::parseSignatureHelp("null");
        check(!none.has_value(), "signature help: null result has no help");
        const std::optional<nc::LspSignatureHelp> emptyObject = LspClient::parseSignatureHelp(
            R"({"signatures":[],"activeSignature":1,"activeParameter":null})");
        check(emptyObject.has_value() && emptyObject->activeSignature == 1 &&
                  emptyObject->activeParameter == -1,
              "signature help: null activeParameter maps to -1");
        check(!LspClient::parseSignatureHelp("not json").has_value(),
              "signature help: malformed JSON has no help");
    }

    {
        // Request params are pure helpers too, so the LSP context can be asserted
        // without a server: trigger kind/character, isRetrigger and
        // activeSignatureHelp.
        std::string error;
        const nc::Json params = nc::Json::parse(
            LspClient::completionParamsJson(L"D:\\proj\\main.cpp", 4, 7, 2, "."), &error);
        check(error.empty() && params.isObject(), "completion params are JSON");
        const nc::Json *document = params.find("textDocument");
        const nc::Json *uri = document ? document->find("uri") : nullptr;
        check(uri && uri->stringValue == "file:///D:/proj/main.cpp",
              "completion params carry the document URI");
        const nc::Json *position = params.find("position");
        const nc::Json *line = position ? position->find("line") : nullptr;
        const nc::Json *character = position ? position->find("character") : nullptr;
        check(line && character && line->numberValue == 4 && character->numberValue == 7,
              "completion params carry the position");
        const nc::Json *context = params.find("context");
        check(context != nullptr, "completion params carry context");
        if (context) {
            const nc::Json *kind = context->find("triggerKind");
            const nc::Json *trigger = context->find("triggerCharacter");
            check(kind && kind->numberValue == 2,
                  "completion context keeps triggerKind");
            check(trigger && trigger->stringValue == ".",
                  "completion context keeps triggerCharacter");
        }
        const nc::Json invoked = nc::Json::parse(
            LspClient::completionParamsJson(L"D:\\proj\\main.cpp", 1, 2, 1, ""), &error);
        const nc::Json *invokedContext = invoked.find("context");
        check(invokedContext && invokedContext->find("triggerCharacter") == nullptr,
              "completion params omit triggerCharacter when there is none");

        const nc::Json signatureParams = nc::Json::parse(
            LspClient::signatureHelpParamsJson(L"D:\\proj\\main.cpp", 2, 10, 2, "(", false, 1, 0),
            &error);
        check(error.empty() && signatureParams.isObject(), "signature params are JSON");
        const nc::Json *signatureContext = signatureParams.find("context");
        check(signatureContext != nullptr, "signature params carry context");
        if (signatureContext) {
            const nc::Json *kind = signatureContext->find("triggerKind");
            const nc::Json *trigger = signatureContext->find("triggerCharacter");
            check(kind && kind->numberValue == 2,
                  "signature context keeps triggerKind");
            check(trigger && trigger->stringValue == "(",
                  "signature context keeps triggerCharacter");
            const nc::Json *retrigger = signatureContext->find("isRetrigger");
            check(retrigger && retrigger->type == nc::Json::Type::Bool &&
                      !retrigger->boolValue,
                  "signature context keeps isRetrigger");
            const nc::Json *active = signatureContext->find("activeSignatureHelp");
            check(active && active->isObject(),
                  "signature context carries activeSignatureHelp");
            if (active) {
                const nc::Json *activeSignature = active->find("activeSignature");
                const nc::Json *activeParameter = active->find("activeParameter");
                check(activeSignature && activeSignature->numberValue == 1 &&
                          activeParameter && activeParameter->numberValue == 0,
                      "activeSignatureHelp carries the supplied indices");
                check(active->find("signatures") && active->find("signatures")->isArray(),
                      "activeSignatureHelp has a signatures array");
            }
        }
        const nc::Json fresh = nc::Json::parse(
            LspClient::signatureHelpParamsJson(L"D:\\proj\\main.cpp", 2, 10, 1, "", true, -1, -1),
            &error);
        const nc::Json *freshContext = fresh.find("context");
        check(freshContext && freshContext->find("triggerCharacter") == nullptr,
              "signature params omit triggerCharacter when there is none");
        check(freshContext && freshContext->find("isRetrigger") &&
                  freshContext->find("isRetrigger")->boolValue,
              "signature context keeps isRetrigger true");
        check(freshContext && freshContext->find("activeSignatureHelp") == nullptr,
              "signature params omit activeSignatureHelp when no indices are supplied");
    }

    {
        // The request methods themselves compile/link against the public API and
        // are safe no-ops when no server is running.
        nc::LspClient client;
        client.requestCompletion(L"D:\\proj\\main.cpp", 0, 0);
        client.requestCompletion(L"D:\\proj\\main.cpp", 0, 0, 2, ".");
        client.requestCompletionResolve(7, R"({"label":"alpha"})");
        client.requestSignatureHelp(L"D:\\proj\\main.cpp", 0, 0, 2, "(", false, 0, 1);
        check(true, "completion/signatureHelp/resolve request APIs are callable");
    }

    {
        // The readiness regression. A single LspClient is reused across server
        // restarts in the shell, so the *second* handshake must also report
        // serverReady. The old code matched the initialize reply against a hardcoded
        // id of 1, which only the first server ever used; every request path gated on
        // readiness then went silent for the rest of the session, while diagnostics
        // (a notification, not a reply) kept working and hid the problem.
        wchar_t self[MAX_PATH]{};
        if (GetModuleFileNameW(nullptr, self, MAX_PATH) == 0) {
            check(false, "cannot locate the test executable for the handshake case");
        } else {
            const std::wstring commandLine = L"\"" + std::wstring(self) + L"\" --fake-server";
            wchar_t cwd[MAX_PATH]{};
            GetCurrentDirectoryW(MAX_PATH, cwd);
            LspClient client;
            check(handshakeOnce(client, cwd, commandLine, 1), "handshake: first server is ready");
            // The same object, a second server: this is what used to fail.
            check(handshakeOnce(client, cwd, commandLine, 2),
                  "handshake: a restarted server is ready again");
            check(handshakeOnce(client, cwd, commandLine, 3),
                  "handshake: a third server is ready again");
        }
    }

    {
        // Server capabilities from the initialize result. The fake server
        // advertises trigger characters and resolve support; pump() must expose
        // them through LspEvents and the LspClient getters.
        wchar_t self[MAX_PATH]{};
        if (GetModuleFileNameW(nullptr, self, MAX_PATH) == 0) {
            check(false, "cannot locate the test executable for the capability case");
        } else {
            const std::wstring commandLine = L"\"" + std::wstring(self) + L"\" --fake-server";
            wchar_t cwd[MAX_PATH]{};
            GetCurrentDirectoryW(MAX_PATH, cwd);
            nc::LspClient client;
            if (client.start(cwd, commandLine)) {
                bool ready = false;
                bool resolveProvider = false;
                std::vector<std::string> completionTriggers;
                std::vector<std::string> signatureTriggers;
                std::vector<std::string> signatureRetriggers;
                for (int i = 0; i < 200 && !ready; ++i) {
                    const nc::LspEvents events = client.pump();
                    if (!events.initializeError.empty()) {
                        std::printf("FAIL: capability handshake: %s\n",
                                    events.initializeError.c_str());
                        ++failures;
                        break;
                    }
                    if (events.serverReady) {
                        ready = true;
                        resolveProvider = events.completionResolveProvider;
                        completionTriggers = events.completionTriggerCharacters;
                        signatureTriggers = events.signatureHelpTriggerCharacters;
                        signatureRetriggers = events.signatureHelpRetriggerCharacters;
                        break;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }
                check(ready, "capabilities: fake server handshake is ready");
                if (ready) {
                    const std::vector<std::string> expectedCompletion = {
                        ".", "::", "<", ">", "\"", "/", "@"};
                    const std::vector<std::string> expectedSignature = {"(", ","};
                    const std::vector<std::string> expectedRetrigger = {")"};
                    check(completionTriggers == expectedCompletion,
                          "capabilities: completion triggerCharacters reach LspEvents");
                    check(resolveProvider,
                          "capabilities: completion resolveProvider reaches LspEvents");
                    check(signatureTriggers == expectedSignature,
                          "capabilities: signatureHelp triggerCharacters reach LspEvents");
                    check(signatureRetriggers == expectedRetrigger,
                          "capabilities: signatureHelp retriggerCharacters reach LspEvents");
                    check(client.completionTriggerCharacters() == expectedCompletion,
                          "capabilities: completion triggerCharacters come from the getter");
                    check(client.completionResolveProvider(),
                          "capabilities: completion resolveProvider comes from the getter");
                    check(client.signatureHelpTriggerCharacters() == expectedSignature,
                          "capabilities: signatureHelp triggerCharacters come from the getter");
                    check(client.signatureHelpRetriggerCharacters() == expectedRetrigger,
                          "capabilities: signatureHelp retriggerCharacters come from the getter");
                    exerciseActions(client);
                }
                client.stop();
            } else {
                check(false, "capabilities: fake server failed to start");
            }
        }
    }

    if (failures == 0) {
        std::printf("all lsp tests passed\n");
        return 0;
    }
    std::printf("%d lsp test(s) failed\n", failures);
    return 1;
}
