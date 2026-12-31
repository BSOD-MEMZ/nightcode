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
#include <cstdint>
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
    kLspPeekDefinition = 5,
};

struct LspDiagnostic {
    int line = 0;       // 0-based
    int startChar = 0;
    int endChar = 0;
    int severity = 1;   // 1 error, 2 warning, 3 info, 4 hint
    std::vector<int> tags;  // LSP DiagnosticTag: 1 Unnecessary, 2 Deprecated
    std::string message;
    std::string rawJson; // preserve code, source, data and multiline ranges for quick fixes

    bool hasTag(int tag) const {
        for (int value : tags) {
            if (value == tag) return true;
        }
        return false;
    }
};

// One `TextEdit` from textDocument/formatting or a completion item's `textEdit` /
// `additionalTextEdits`. Columns are UTF-16 code units (LSP), the same unit
// `utf16ToByteOffset` expects.
struct LspTextEdit {
    int startLine = 0;
    int startChar = 0;
    int endLine = 0;
    int endChar = 0;
    std::string newText;
};

// One `CompletionItem`, carrying every field the suggest widget and
// completionItem/resolve need. The first five fields are the original shared
// surface and keep their meaning; everything after them is additive.
struct LspCompletionItem {
    std::string label;
    std::string detail;
    // `insertText` when the server sent one, otherwise the label. `textEdit`, when
    // present, is the edit the spec says to prefer over insertText.
    std::string insertText;
    int kind = 0;
    // The server's `commitCharacters`: typing one of these accepts the item
    // (client capability commitCharactersSupport, requested in lsp.cpp).
    std::string commitCharacters;

    // `insertTextFormat`: 1 = plain text, 2 = snippet (LSP InsertTextFormat).
    int insertTextFormat = 1;
    // `textEdit`: the server's replacement range and text, in UTF-16 columns.
    std::optional<LspTextEdit> textEdit;
    // `additionalTextEdits`: edits (for example an import) applied together with
    // the item. Same units as LspTextEdit.
    std::vector<LspTextEdit> additionalTextEdits;
    // `documentation` flattened to text. `documentationIsMarkdown` is true only
    // for MarkupContent with kind "markdown"; a bare string is plain text, which
    // is what VS Code's protocol converter records as "$string".
    std::string documentation;
    bool documentationIsMarkdown = false;
    // `labelDetails.detail` / `labelDetails.description`: the dimmed detail and
    // the source/module description shown beside the label.
    std::string labelDetailsDetail;
    std::string labelDetailsDescription;
    std::string filterText;
    std::string sortText;
    // The raw `data` member as JSON text (empty when absent). Servers use it as
    // the completionItem/resolve handle.
    std::string dataJson;
    // The complete original item as JSON, ready to pass to
    // requestCompletionResolve(). Parsing cannot preserve byte-for-byte spelling,
    // but every field (including `data`) survives.
    std::string rawJson;
};

// One `ParameterInformation` of a signature. `label` holds the text when the
// server sent a string; when it sent `[start, end]` offsets into the signature
// label, `hasLabelOffsets` is true and `labelStart`/`labelEnd` hold the UTF-16
// offsets.
struct LspParameterInformation {
    std::string label;
    bool hasLabelOffsets = false;
    int labelStart = 0;
    int labelEnd = 0;
    std::string documentation;
    bool documentationIsMarkdown = false;
};

// One `SignatureInformation`. `activeParameter` is -1 when this signature does
// not override the top-level active parameter; otherwise it is that override.
struct LspSignatureInformation {
    std::string label;
    std::string documentation;
    bool documentationIsMarkdown = false;
    int activeParameter = -1;
    std::vector<LspParameterInformation> parameters;
};

// One `SignatureHelp`. `activeSignature` / `activeParameter` select the
// signature and parameter to highlight; a server that sent `activeParameter:
// null` is represented as -1.
struct LspSignatureHelp {
    std::vector<LspSignatureInformation> signatures;
    int activeSignature = 0;
    int activeParameter = 0;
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
    int endLine = 0;
    int endCharacter = 0;
};

// One TextEdit inside a rename. Same units as LspTextEdit.
struct LspRenameEdit {
    std::wstring path;
    int startLine = 0;
    int startChar = 0;
    int endLine = 0;
    int endChar = 0;
    std::string newText;
    int version = -1; // null/unversioned WorkspaceEdit
};

// A server request, not a notification: the host must reply on the originating
// client after deciding whether it can apply the entire edit.
struct LspApplyEdit {
    std::string idJson; // JSON-RPC allows both numeric and string request ids
    std::string label;
    std::vector<LspRenameEdit> edits;
    uint64_t session = 0;
};

struct LspFoldingRange {
    int startLine = 0, endLine = 0; // zero based, inclusive (lineFoldingOnly)
    std::string kind;
};

// One `DocumentSymbol` / `SymbolInformation` from textDocument/documentSymbol.
// `depth` is the nesting level so the picker can indent children later.
struct LspSymbol {
    std::string name;
    int kind = 0;
    int line = 0;        // selectionRange start: where Go to Symbol puts the caret
    int character = 0;
    int depth = 0;
    // Full symbol range (DocumentSymbol.range / SymbolInformation.location.range).
    // The Outline view uses it for double-click selection and follow-cursor; the
    // selection range stays the single-click jump target.
    int rangeStartLine = 0;
    int rangeStartCharacter = 0;
    int rangeEndLine = 0;
    int rangeEndCharacter = 0;
    int selectionEndLine = 0;
    int selectionEndCharacter = 0;
    std::string detail;
    bool deprecated = false;
};

// One `CodeAction` from textDocument/codeAction. `edits` is flattened from
// `edit.changes` (uri -> TextEdit[]) so it can be applied by the same code path as
// a rename. The command is an opaque language-server id, never an executable.
struct LspCodeAction {
    std::string title;
    std::string kind;
    bool isPreferred = false;
    std::vector<LspRenameEdit> edits;
    std::string command;
    std::string rawJson, argumentsJson;
    bool needsResolve = false;
    bool plainCommand = false;
    std::wstring path;
    int version = -1;
    uint64_t session = 0;
    bool appliesEdit() const { return !edits.empty(); }
};

struct LspEvents {
    // Diagnostics keyed by the file URI the server reported.
    std::vector<std::pair<std::wstring, std::vector<LspDiagnostic>>> diagnostics;
    std::vector<LspCompletionItem> completion;
    // CompletionList.isIncomplete when the server answered with {items,
    // isIncomplete}; false for the plain-array form. The caller may ask again
    // with triggerKind 3 (TriggerForIncompleteCompletions) when it is true.
    bool completionIsIncomplete = false;
    // completionItem/resolve: `completionResolveAnswered` is true when the
    // server replied (even with an error/null), `completionResolveToken` is the
    // caller's token passed to requestCompletionResolve(), and `completionResolved`
    // carries the item with the resolved fields merged over the original.
    bool completionResolveAnswered = false;
    int completionResolveToken = 0;
    std::optional<LspCompletionItem> completionResolved;
    // textDocument/signatureHelp. `signatureHelpAnswered` is true even when the
    // result was null or an error, so the caller can hide "loading".
    bool signatureHelpAnswered = false;
    std::optional<LspSignatureHelp> signatureHelp;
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
    std::wstring codeActionsPath;
    int codeActionsVersion = -1, codeActionsTriggerKind = 1;
    bool codeActionResolveAnswered = false;
    std::optional<LspCodeAction> codeActionResolved;
    std::string codeActionError;
    std::vector<std::string> commandErrors;
    std::vector<LspApplyEdit> applyEdits;
    bool onTypeFormattingAnswered = false;
    std::wstring onTypeFormattingPath;
    int onTypeFormattingVersion = -1;
    std::vector<LspTextEdit> onTypeFormatting;
    bool foldingRangesAnswered = false;
    std::wstring foldingRangesPath;
    int foldingRangesVersion = -1;
    std::vector<LspFoldingRange> foldingRanges;
    // Server capabilities read from the initialize result and delivered with
    // `serverReady`: completionProvider.triggerCharacters / resolveProvider and
    // signatureHelpProvider.triggerCharacters / retriggerCharacters. The same
    // values are available from the LspClient getters after the handshake.
    std::vector<std::string> completionTriggerCharacters;
    bool completionResolveProvider = false;
    std::vector<std::string> signatureHelpTriggerCharacters;
    std::vector<std::string> signatureHelpRetriggerCharacters;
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

    // textDocument/completion. The three-argument overload is the original API and
    // means CompletionTriggerKind 1 (Invoked) with no trigger character. The
    // overload sends LSP `context` with `triggerKind` (1 Invoked, 2
    // TriggerCharacter, 3 TriggerForIncompleteCompletions) and, when non-empty,
    // `triggerCharacter`. The reply lands in LspEvents::completion and
    // LspEvents::completionIsIncomplete.
    void requestCompletion(const std::wstring &path, int line, int character);
    void requestCompletion(const std::wstring &path, int line, int character, int triggerKind,
                           const std::string &triggerCharacter = {});
    // completionItem/resolve. `rawItemJson` is the item exactly as received
    // (LspCompletionItem::rawJson); `token` is echoed in
    // LspEvents::completionResolveToken so the caller can match the reply to the
    // item it asked about. The enriched item arrives as
    // LspEvents::completionResolved.
    void requestCompletionResolve(int token, const std::string &rawItemJson);
    // textDocument/signatureHelp. `triggerKind` is SignatureHelpTriggerKind
    // (1 Invoked, 2 TriggerCharacter, 3 ContentChange). `triggerCharacter` is sent
    // only when non-empty. When either active index is non-negative, the params
    // carry `context.activeSignatureHelp` with those indices (and an empty
    // signatures list, because only the indices were supplied). The reply lands in
    // LspEvents::signatureHelp / signatureHelpAnswered.
    void requestSignatureHelp(const std::wstring &path, int line, int character,
                              int triggerKind = 1, const std::string &triggerCharacter = {},
                              bool isRetrigger = false, int activeSignature = -1,
                              int activeParameter = -1);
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
                            const std::string &only, int triggerKind = 1);
    int documentVersion(const std::wstring &path) const;
    bool editsCurrent(const std::vector<LspRenameEdit> &edits) const;
    bool isCurrent(const LspCodeAction &action) const;
    bool codeActionResolveProvider() const { return codeActionResolveProvider_; }
    bool requestCodeActionResolve(const LspCodeAction &action);
    // VS Code codeAction.ts:300-323: resolve -> apply all edits -> command.
    // Check isCurrent before editing. Only set editsApplied after a successful
    // edit, which may itself advance the version via didChange.
    bool executeCommand(const LspCodeAction &action, bool editsApplied = false);
    bool replyApplyEdit(const LspApplyEdit &request, bool applied,
                        const std::string &failureReason = {});
    const std::vector<std::string> &onTypeFormattingTriggerCharacters() const {
        return onTypeFormattingTriggerCharacters_;
    }
    bool requestOnTypeFormatting(const std::wstring &path, int line, int character,
                                 const std::string &ch, int tabSize, bool insertSpaces);
    bool foldingRangeProvider() const { return foldingRangeProvider_; }
    bool requestFoldingRanges(const std::wstring &path);

    // Moves whatever arrived on the wire into `events` (call from the UI thread).
    LspEvents pump();

    // Server capabilities from the initialize result. They stay empty/false until
    // the handshake reply has been pumped, and start() clears them for the next
    // server. The same values are emitted in LspEvents with `serverReady`.
    const std::vector<std::string> &completionTriggerCharacters() const {
        return completionTriggerCharacters_;
    }
    bool completionResolveProvider() const { return completionResolveProvider_; }
    const std::vector<std::string> &signatureHelpTriggerCharacters() const {
        return signatureHelpTriggerCharacters_;
    }
    const std::vector<std::string> &signatureHelpRetriggerCharacters() const {
        return signatureHelpRetriggerCharacters_;
    }

    // ---- pure protocol helpers, unit tested ----
    static std::string frame(const std::string &body);
    // Parses as many complete frames as `buffer` holds, erasing them from it.
    static bool parseFrames(std::string &buffer, std::vector<std::string> &messages);
    // The `result` array of a textDocument/codeAction response -> actions. Pure,
    // so tests/lsp_test.cpp can cover the CodeAction/Command shapes (changes,
    // documentChanges, command-only) without a language server.
    static std::vector<LspCodeAction> parseCodeActions(const std::string &resultJson);
    // The `result` of textDocument/completion -> items. Both the plain
    // CompletionItem[] shape and the CompletionList {items, isIncomplete} shape are
    // accepted. When `isIncomplete` is non-null it receives isIncomplete (false
    // for the array form). Invalid entries (no label) are skipped. Pure, so
    // tests/lsp_test.cpp covers textEdit, documentation, labelDetails, raw data
    // and the list shapes without a language server.
    static std::vector<LspCompletionItem> parseCompletionItems(const std::string &resultJson,
                                                               bool *isIncomplete = nullptr);
    // The `result` of textDocument/signatureHelp -> help. Null, a malformed
    // result, or a non-object result yields nullopt. Parses both the string and
    // [start, end] forms of ParameterInformation.label, and documentation as a
    // string or MarkupContent. Pure, so tests cover every shape without a server.
    static std::optional<LspSignatureHelp> parseSignatureHelp(const std::string &resultJson);
    // The `capabilities` object sent with initialize, as JSON text. Pure, so
    // tests/lsp_test.cpp can assert the advertised completion/signatureHelp
    // capabilities without spawning a server.
    static std::string clientCapabilitiesJson();
    // Params for textDocument/completion / textDocument/signatureHelp, as JSON
    // text. Pure, so tests can assert the LSP context (trigger kind/character,
    // isRetrigger, activeSignatureHelp) without a server. The signatures are also
    // used by requestCompletion() and requestSignatureHelp().
    static std::string completionParamsJson(const std::wstring &path, int line, int character,
                                            int triggerKind,
                                            const std::string &triggerCharacter);
    static std::string signatureHelpParamsJson(const std::wstring &path, int line, int character,
                                               int triggerKind,
                                               const std::string &triggerCharacter,
                                               bool isRetrigger, int activeSignature,
                                               int activeParameter);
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
    struct DocumentRequest {
        int id = -1;
        std::wstring path;
        int version = -1;
    };
    int sendRequest(const std::string &method, class Json params);
    DocumentRequest pendingCodeActions_, pendingOnType_, pendingFolding_;
    int pendingActionTriggerKind_ = 1;
    int pendingResolveAction_ = -1;
    LspCodeAction resolvingAction_;
    std::set<int> pendingCommands_;
    std::set<std::string> pendingApplyEditIds_;
    uint64_t session_ = 0;
    bool codeActionResolveProvider_ = false;
    bool foldingRangeProvider_ = false;
    std::vector<std::string> onTypeFormattingTriggerCharacters_;
    int pendingSignatureHelp_ = -1;
    int pendingCompletionResolve_ = -1;
    int pendingCompletionResolveToken_ = 0;
    std::string pendingCompletionResolveItem_;
    std::wstring pendingFormattingPath_;
    // Server capabilities captured from the initialize result. start() clears
    // them for the next server; the getters expose them to the shell.
    std::vector<std::string> completionTriggerCharacters_;
    bool completionResolveProvider_ = false;
    std::vector<std::string> signatureHelpTriggerCharacters_;
    std::vector<std::string> signatureHelpRetriggerCharacters_;
    // textDocument/didChange carries a version the server expects to increase.
    // It used to be the literal 2 forever, which some servers treat as a stale
    // update and drop. Keyed by URI (UTF-8), the same string that goes on the wire.
    std::map<std::string, int> documentVersions_;
    // URIs announced with didOpen, so didClose is only sent for one that opened.
    std::set<std::string> openDocuments_;
};

}  // namespace nc
