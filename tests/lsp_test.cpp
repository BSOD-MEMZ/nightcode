// LSP framing and URI helpers. These are pure functions, so the byte-level
// protocol is verified without spawning a real language server.
//
// One case does spawn a process: `--fake-server` makes this same executable act as
// a minimal LSP server, which is how the initialize handshake is covered. That
// regression matters because the previous client matched the initialize reply
// against a hardcoded id of 1, so the *second* server a reused LspClient started
// never became ready and every request path went silent.
#include "../src/lsp.hpp"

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
    for (;;) {
        DWORD read = 0;
        if (!ReadFile(input, buffer, sizeof(buffer), &read, nullptr) || read == 0) break;
        inbox.append(buffer, read);
        std::vector<std::string> messages;
        nc::LspClient::parseFrames(inbox, messages);
        for (const std::string &raw : messages) {
            if (raw.find("\"initialize\"") == std::string::npos) continue;
            // Echo the caller's id back: a client that hardcodes the id cannot pass.
            std::string id = "1";
            const size_t idPos = raw.find("\"id\":");
            if (idPos != std::string::npos) {
                size_t begin = raw.find_first_of("0123456789", idPos);
                if (begin != std::string::npos) {
                    size_t end = raw.find_first_not_of("0123456789", begin);
                    id = raw.substr(begin, end == std::string::npos ? std::string::npos
                                                                   : end - begin);
                }
            }
            const std::string reply =
                "{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"result\":{\"capabilities\":{}}}";
            const std::string framed = nc::LspClient::frame(reply);
            DWORD written = 0;
            WriteFile(output, framed.data(), static_cast<DWORD>(framed.size()), &written,
                      nullptr);
            FlushFileBuffers(output);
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

    if (failures == 0) {
        std::printf("all lsp tests passed\n");
        return 0;
    }
    std::printf("%d lsp test(s) failed\n", failures);
    return 1;
}
