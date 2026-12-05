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
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace nc {

// Which symbol-navigation request a reply belongs to. The four share one reply
// shape (Location | Location[] | LocationLink[]), so the kind only selects the
// caller's behaviour.
enum LspNavigationKind {
    kLspDefinition = 0,
    kLspImplementation = 1,
    kLspTypeDefinition = 2,
    kLspReferences = 3,
    kLspDeclaration = 4,
};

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
    // The server's `commitCharacters`: typing one of these accepts the item
    // (client capability commitCharactersSupport, requested in lsp.cpp).
    std::string commitCharacters;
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

// One location from definition / implementation / typeDefinition / references.
struct LspLocation {
    std::wstring path;
    int line = 0;
    int character = 0;
};

// One TextEdit inside a rename. Same units as LspTextEdit.
struct LspRenameEdit {
    std::wstring path;
    int startLine = 0;
    int startChar = 0;
    int endLine = 0;
    int endChar = 0;
    std::string newText;
};

// One `DocumentSymbol` / `SymbolInformation` from textDocument/documentSymbol.
// `depth` is the nesting level so the picker can indent children later.
struct LspSymbol {
    std::string name;
    int kind = 0;
    int line = 0;
    int character = 0;
    int depth = 0;
};

// One `CodeAction` from textDocument/codeAction. `edits` is flattened from
// `edit.changes` (uri -> TextEdit[]) so it can be applied by the same code path as
// a rename. An action with no edits but a `command` cannot be executed natively
// (the command runs inside the server's own client), so it is reported and shown
// but not applied — VS Code shows such an action only when its command resolves.
struct LspCodeAction {
    std::string title;
    std::string kind;
    bool isPreferred = false;
    std::vector<LspRenameEdit> edits;
    std::string command;
    bool appliesEdit() const { return !edits.empty(); }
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
    // Symbol navigation. `navigationKind` says which request answered, because the
    // four are one code path but different menus (Go to Definition, Go to
    // Implementation, Go to Type Definition, Go to References).
    bool navigationAnswered = false;
    int navigationKind = 0;  // LspNavigationKind
    std::vector<LspLocation> locations;
    // Rename: prepared edits for every affected file. `renameAnswered` is true even
    // when the server refused, so the caller can report it.
    bool renameAnswered = false;
    std::string renameError;
    std::vector<LspRenameEdit> renameEdits;
    // textDocument/documentSymbol. `symbolsAnswered` is true even for an empty
    // result, so the picker can show "No symbols found" instead of staying empty.
    bool symbolsAnswered = false;
    std::vector<LspSymbol> symbols;
    // textDocument/codeAction. `codeActionsAnswered` is true even for an empty
    // list, so the picker can say "no code actions available".
    bool codeActionsAnswered = false;
    std::vector<LspCodeAction> codeActions;
    bool serverReady = false;
    bool serverExited = false;
    // Set when the initialize handshake came back as an error (a server that does
    // not accept our capabilities, a bad root, ...). The message is server-provided
    // text and is shown as-is.
    std::string initializeError;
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
    // Definition / Declaration / Implementation / TypeDefinition / References.
    // `kind` is an LspNavigationKind; the reply lands in LspEvents::locations.
    void requestNavigation(LspNavigationKind kind, const std::wstring &path, int line,
                           int character);
    // textDocument/rename + resolve; the edits arrive in LspEvents::renameEdits.
    void requestRename(const std::wstring &path, int line, int character,
                       const std::string &newName);
    // textDocument/hover. The reply arrives through LspEvents::hover in pump().
    void requestHover(const std::wstring &path, int line, int character);
    // textDocument/documentSymbol; the flattened tree arrives in LspEvents::symbols.
    void requestDocumentSymbols(const std::wstring &path);
    // `options` mirror LSP FormattingOptions; clangd still prefers .clang-format.
    void requestFormatting(const std::wstring &path, int tabSize, bool insertSpaces);
    // textDocument/codeAction. `diagnostics` are the squiggles the server itself
    // reported for the current line (LSP `context.diagnostics`); `only` is the
    // requested CodeActionKind filter ("" = all). The reply lands in
    // LspEvents::codeActions.
    void requestCodeActions(const std::wstring &path, int startLine, int startChar, int endLine,
                            int endChar, const std::vector<LspDiagnostic> &diagnostics,
                            const std::string &only);

    // Moves whatever arrived on the wire into `events` (call from the UI thread).
    LspEvents pump();

    // ---- pure protocol helpers, unit tested ----
    static std::string frame(const std::string &body);
    // Parses as many complete frames as `buffer` holds, erasing them from it.
    static bool parseFrames(std::string &buffer, std::vector<std::string> &messages);
    // The `result` array of a textDocument/codeAction response -> actions. Pure,
    // so tests/lsp_test.cpp can cover the CodeAction/Command shapes (changes,
    // documentChanges, command-only) without a language server.
    static std::vector<LspCodeAction> parseCodeActions(const std::string &resultJson);
    // file:///D:/path with forward slashes and percent-encoding of the essentials.
    // Paths are UTF-8 on the wire: a CJK directory name must round-trip, so this
    // goes through WideCharToMultiByte, not a byte truncation.
    static std::string toUri(const std::wstring &path);
    static std::wstring fromUri(const std::string &uri);
    // Converts a UTF-16 offset (LSP columns) to bytes; clangd uses UTF-16.
    static int utf16ToByteOffset(const std::string &utf8Line, int utf16Column);
    // Answers a server -> client request. `params` is the request's params (often
    // absent). Pure, so the reply shapes are unit tested: servers block on
    // workspace/configuration until they get an array of the same length as
    // `items`, and answering `{}` to everything made pyright/TS/yaml misbehave.
    static std::string serverRequestReply(const std::string &method, const std::string &paramsJson,
                                          bool *known);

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
    // True once the `initialized` notification went out. This used to be detected
    // by matching a hardcoded response id of 1, which only worked for the *first*
    // server this LspClient started: `g_lsp` is reused across restarts, so on the
    // second server the initialize reply carried id 2 and nothing ever became
    // ready. Every request path gated on readiness (completion, hover, formatting,
    // rename, symbols, code actions) silently did nothing from then on.
    bool initialized_ = false;
    int pendingInitialize_ = -1;

    std::mutex mutex_;
    std::string inbox_;            // raw bytes from the server
    std::vector<std::string> queue_;  // complete JSON messages
    int pendingCompletion_ = -1;
    int pendingDefinition_ = -1;
    int pendingHover_ = -1;
    int pendingNavigation_ = -1;
    int pendingRename_ = -1;
    int pendingNavigationKind_ = 0;
    int pendingFormatting_ = -1;
    int pendingSymbols_ = -1;
    int pendingCodeActions_ = -1;
    std::wstring pendingFormattingPath_;
    // textDocument/didChange carries a version the server expects to increase.
    // It used to be the literal 2 forever, which some servers treat as a stale
    // update and drop. Keyed by URI (UTF-8), the same string that goes on the wire.
    std::map<std::string, int> documentVersions_;
    // URIs announced with didOpen, so didClose is only sent for one that opened.
    std::set<std::string> openDocuments_;
};

}  // namespace nc
