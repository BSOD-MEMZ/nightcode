// NightCode - minimal LSP client.
//
// Speaks the Language Server Protocol over a child process's stdin/stdout with
// the standard Content-Length framing. It is deliberately small: NightCode needs
// diagnostics, completion and go-to-definition, not the whole protocol.
//
// The interesting part for tests is the framing: `frame()` and `parseFrames()`
// are pure functions, so the byte-level protocol is verified without spawning a
// server.
#pragma once

#include <windows.h>

#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace nc {

struct LspDiagnostic {
    int line = 0;       // 0-based
    int startChar = 0;
    int endChar = 0;
    int severity = 1;   // 1 error, 2 warning, 3 info, 4 hint
    std::string message;
};

struct LspCompletionItem {
    std::string label;
    std::string detail;
    std::string insertText;
    int kind = 0;
};

// One `TextEdit` from textDocument/formatting. Columns are UTF-16 code units
// (LSP), the same unit `utf16ToByteOffset` expects.
struct LspTextEdit {
    int startLine = 0;
    int startChar = 0;
    int endLine = 0;
    int endChar = 0;
    std::string newText;
};

// One `Hover` result. LSP allows MarkupContent ({kind,value}) or a MarkedString
// array (a bare string or {language, value}); `markdown` is the flattened text and
// `isMarkdown` says whether it was declared as markdown, so the renderer can pick
// between "render headings/code" and "show verbatim".
struct LspHover {
    std::string markdown;
    bool isMarkdown = true;
};

struct LspEvents {
    // Diagnostics keyed by the file URI the server reported.
    std::vector<std::pair<std::wstring, std::vector<LspDiagnostic>>> diagnostics;
    std::vector<LspCompletionItem> completion;
    bool hasDefinition = false;
    std::wstring definitionPath;
    int definitionLine = 0;
    int definitionCharacter = 0;
    bool hasFormatting = false;
    std::wstring formattingPath;
    std::vector<LspTextEdit> formatting;
    // Hover: `hoverPending` reports that the server answered (even with null), so
    // the caller can stop showing "loading".
    bool hoverAnswered = false;
    std::optional<LspHover> hover;
    bool serverReady = false;
    bool serverExited = false;
};

class LspClient {
public:
    LspClient() = default;
    ~LspClient();

    // `root` is the folder the server indexes; `commandLine` is the fully quoted
    // executable plus arguments ("C:\...\clangd.exe" or cmd.exe /c "....cmd").
    bool start(const std::wstring &root, const std::wstring &commandLine);
    void stop();
    bool running() const { return running_.load(); }

    void didOpen(const std::wstring &path, const std::string &languageId,
                 const std::string &text);
    void didChange(const std::wstring &path, const std::string &text);
    void didSave(const std::wstring &path);
    void didClose(const std::wstring &path);

    void requestCompletion(const std::wstring &path, int line, int character);
    void requestDefinition(const std::wstring &path, int line, int character);
    // textDocument/hover. The reply arrives through LspEvents::hover in pump().
    void requestHover(const std::wstring &path, int line, int character);
    // `options` mirror LSP FormattingOptions; clangd still prefers .clang-format.
    void requestFormatting(const std::wstring &path, int tabSize, bool insertSpaces);

    // Moves whatever arrived on the wire into `events` (call from the UI thread).
    LspEvents pump();

    // ---- pure protocol helpers, unit tested ----
    static std::string frame(const std::string &body);
    // Parses as many complete frames as `buffer` holds, erasing them from it.
    static bool parseFrames(std::string &buffer, std::vector<std::string> &messages);
    // file:///D:/path with forward slashes and percent-encoding of the essentials.
    static std::string toUri(const std::wstring &path);
    static std::wstring fromUri(const std::string &uri);
    // Converts a UTF-16 offset (LSP columns) to bytes; clangd uses UTF-16.
    static int utf16ToByteOffset(const std::string &utf8Line, int utf16Column);

private:
    void readerLoop();
    void send(const std::string &message);
    void sendNotification(const std::string &method, class Json params);
    int nextId() { return ++nextId_; }

    HANDLE process_ = nullptr;
    HANDLE thread_ = nullptr;
    HANDLE inputWrite_ = nullptr;
    HANDLE outputRead_ = nullptr;
    std::thread reader_;
    std::atomic<bool> running_{false};
    int nextId_ = 0;
    bool initialized_ = false;

    std::mutex mutex_;
    std::string inbox_;            // raw bytes from the server
    std::vector<std::string> queue_;  // complete JSON messages
    int pendingCompletion_ = -1;
    int pendingDefinition_ = -1;
    int pendingHover_ = -1;
    int pendingFormatting_ = -1;
    std::wstring pendingFormattingPath_;
};

}  // namespace nc
