// LSP framing and URI helpers. These are pure functions, so the byte-level
// protocol is verified without spawning a real language server.
#include "../src/lsp.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

}  // namespace

int main() {
    using nc::LspClient;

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

    if (failures == 0) {
        std::printf("all lsp tests passed\n");
        return 0;
    }
    std::printf("%d lsp test(s) failed\n", failures);
    return 1;
}
