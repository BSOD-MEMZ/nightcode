// NightCode - KanadeAI native agent backend.
//
// This is a C++ re-implementation of the parts of DeepSeek Harness that make
// KanadeAI useful, not a port of its Electron/Cordis plugin tree:
//
//   * one OpenAI-compatible streaming request (SSE) per model step;
//   * a tool loop: model -> tool calls -> results -> model, until it stops;
//   * a small workspace tool set (read/list/grep/edit/write/run/diagnostics);
//   * host-side approval before a tool changes files or runs a command;
//   * context pruning so long sessions stay inside the model window.
//
// ChatPanel and InlineChat only depend on AiSession, so the UI keeps working
// with the demo conversation when no credentials are configured.
#pragma once

#include <windows.h>

#include "editreview.hpp"
// widenUtf8/narrowUtf8 live in strconv.hpp (the single UTF-8 conversion
// implementation); this header is how most of the app reaches them.
#include "strconv.hpp"

#include <atomic>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "context.hpp"

namespace nc {

// ---------------------------------------------------------------- config

enum class AiWire { Chat, Responses, Anthropic };

// How much the agent may change without asking.
enum class AiPermission {
    ViewOnly,       // read/list/grep/diagnostics only
    WorkspaceWrite, // edits and commands require a host confirmation
    FullAccess,     // no confirmations
};

struct AiModelPreset {
    std::string id;
    std::string label;
    std::vector<std::string> efforts;
    std::string defaultEffort;
};

// A provider template shown in the model dialog. `baseUrl` is the API root; the
// transport appends the protocol path.
struct AiProviderPreset {
    std::string id;
    std::string label;
    std::string kind;  // deepseek / openai / anthropic / glm / kimi / custom
    AiWire wire = AiWire::Chat;
    std::string baseUrl;
    std::string keyEnv;
    std::vector<AiModelPreset> models;
};

struct AiConfig {
    std::string providerId = "deepseek";
    std::string providerLabel = "DeepSeek";
    std::string kind = "deepseek";
    AiWire wire = AiWire::Chat;
    std::string apiKey;
    std::string baseUrl = "https://api.deepseek.com";
    std::string model = "deepseek-v4-pro";
    std::string effort = "high";
    int maxTokens = 8192;
    int maxSteps = 24;
    // The model's context window, in tokens. DSH declares this per adapter
    // (dsh-llm-deepseek/lib/index.js:68 = 1048576 for the official endpoint);
    // a native editor has to be told, so it is a per-provider setting with a
    // per-model default from `aiModelContextWindow()`.
    int contextWindow = 0;
    // Automatic condensation. The defaults are dsh-compaction-basic's, but the
    // ratios are not exposed in the model dialog: they are deployment policy.
    CompactPolicy compact;
    bool valid() const { return !apiKey.empty(); }
};

// The declared context window for a provider/model pair, or 0 when unknown.
// DSH's DeepSeek adapter reports 1048576 for the official endpoint; the other
// presets use the vendors' published windows.
int aiModelContextWindow(const std::string &kind, const std::string &model);

// The persisted provider list. Stored in %APPDATA%\NightCode\models.json.
struct AiProviderStore {
    std::string active;
    std::vector<AiConfig> providers;
};

const std::vector<AiProviderPreset> &aiProviderPresets();
const AiProviderPreset *aiFindProviderPreset(const std::string &id);
AiConfig aiConfigForPreset(const std::string &presetId);

std::string aiWireName(AiWire wire);
AiWire aiWireFromName(const std::string &name);

AiProviderStore loadAiProviderStore();
bool saveAiProviderStore(const AiProviderStore &store);

// Reads, in order: the active provider in models.json, KANADEAI_* environment
// overrides, the legacy ai.json, then the DeepSeek key that DeepSeek Harness
// already stores in $DSH_HOME/.credentials.yaml.
AiConfig loadAiConfig();

// ---------------------------------------------------------------- text

// widenUtf8/narrowUtf8 come from strconv.hpp, included at the top of this
// header (it must stay outside the namespace block).

// Local time with the UTC offset, e.g. "2026-11-29 22:44 周日 (UTC+08:00)".
std::wstring aiCurrentTimeLabel();

// ---------------------------------------------------------------- SSE

// An incremental text/event-stream parser. Feed() can receive arbitrary byte
// splits; Next() returns one complete event payload at a time. This is kept
// free of Win32 so tests/ai_test.cpp can exercise it.
class SseParser {
public:
    void feed(const char *data, size_t size);
    void feed(const std::string &text) { feed(text.data(), text.size()); }
    bool next(std::string &event);
    void finish();
    void reset();

private:
    void line(const std::string &text);
    std::string buffer_;
    std::string data_;
    std::deque<std::string> events_;
    bool hasData_ = false;
};

// ---------------------------------------------------------------- protocol

struct AiToolCall {
    std::string id;
    std::string name;
    std::string arguments;
};

// One image the model asked to see (read_image) or that a user attached. The
// bytes are kept base64-encoded because that is the form all three wire formats
// take; `mediaType` is the IANA type ("image/png").
struct AiImage {
    std::string mediaType;
    std::string base64;
    std::string label;  // workspace-relative path, for the tool row / diagnostics
};

struct AiUsage {
    int promptTokens = 0;
    int completionTokens = 0;
    int totalTokens = 0;
    long long cachedTokens = 0;
};

enum class AiEventKind {
    Text,       // streamed assistant text
    Reasoning,  // provider reasoning stream (deepseek-reasoner)
    ToolStart,  // text = tool name, detail = one-line summary
    ToolEnd,    // text = tool name, detail = short result, ok = success
    Status,     // text = transient status line
    // Context accounting. `usage` carries the numbers; `ok` is true when the turn
    // crossed the compaction threshold and a summary replaced older history.
    ContextUsage,
    Compacted,  // text = the DSH report ("Compacted N history items (~M tokens).")
    // A todo_write result. `text` is the rendered checklist in Markdown (a task
    // list), which the chat panel appends to the running answer as its own block
    // the way DSH renders the session's latest todo/write event.
    Todo,
    Done,       // turn finished; ok = success, usage filled
    Error,      // text = human-readable error
};

struct AiEvent {
    AiEventKind kind = AiEventKind::Text;
    std::string text;
    std::string detail;
    bool ok = true;
    AiUsage usage;
};

// ---------------------------------------------------------------- host

// One file's pre-edit state for a checkpoint. `existed == false` means the file
// was created by the edit and undoing it deletes the path again.
struct AiCheckpointFile {
    std::wstring path;
    bool existed = true;
    std::string content;
};

// Implemented by the editor shell. Methods marked "worker" are called from the
// agent thread and must marshal to the UI thread themselves (SendMessage is the
// intended mechanism); the others are called from the UI thread only.
class AiHost {
public:
    virtual ~AiHost() = default;

    virtual std::wstring workspaceRoot() const = 0;   // UI thread
    virtual std::wstring activeFile() const = 0;      // UI thread
    virtual std::string activeSelection() const = 0;  // UI thread, UTF-8
    virtual std::vector<std::wstring> workspaceFiles() const { return {}; }
    virtual bool readWorkspaceFile(const std::wstring &relative, std::string &text) const {
        return false;
    }

    virtual bool readOpenDocument(const std::wstring &path, std::string &text) const = 0;
    virtual bool replaceOpenDocument(const std::wstring &path, const std::string &text) = 0;
    virtual std::string diagnostics() const = 0;
    virtual bool confirm(const std::wstring &title, const std::wstring &detail) = 0;
    // Review a proposed set of file edits before any byte is written. The UI sets
    // each hunk's `accepted` flag (and the whole-file `accepted` flag for new,
    // deleted or binary files) and returns false when the user undoes everything /
    // cancels. The default accepts every change, which keeps older hosts and the
    // headless tool tests working.
    virtual bool reviewEdits(EditReview &review) {
        (void)review;
        return true;
    }
    virtual bool applySelectionEdit(const std::string &text) = 0;

    // File-tool checkpoints: the pre-edit state of every file the AI is about to
    // change. The host keeps a stack; Undo Last AI Edit writes the snapshot back
    // to disk and to any open buffer.
    virtual void recordAiCheckpoint(const std::vector<AiCheckpointFile> &files) { (void)files; }
    virtual bool undoLastAiCheckpoint(std::wstring &message) {
        (void)message;
        return false;
    }

    // ask_user_question: shows `options` as the dialog's buttons and reports the
    // chosen index. Returns false when the host has no question widget (or the
    // user dismissed it), which the tool turns into an "unanswered" result rather
    // than a failure. The default keeps every existing host compiling.
    virtual bool askChoice(const std::wstring &title, const std::wstring &detail,
                           const std::vector<std::wstring> &options, int &chosen) {
        (void)title;
        (void)detail;
        (void)options;
        (void)chosen;
        return false;
    }

    // The same question with DSH's `multi_select` and per-option `description`.
    // `chosen` receives every accepted index (0 or more). The default degrades a
    // multi-select question to a single choice so an old host still answers.
    virtual bool askChoices(const std::wstring &title, const std::wstring &detail,
                            const std::vector<std::wstring> &options,
                            const std::vector<std::wstring> &descriptions, bool multiSelect,
                            std::vector<int> &chosen) {
        (void)descriptions;
        (void)multiSelect;
        int single = -1;
        if (!askChoice(title, detail, options, single)) return false;
        chosen.clear();
        if (single >= 0) chosen.push_back(single);
        return true;
    }
};

// Cross-thread requests. The agent thread fills one of these on its stack and
// SendMessageW()s it to the main window, which handles the message.
constexpr UINT kAiEventMessage = WM_APP + 0x311;
constexpr UINT kAiConfirmMessage = WM_APP + 0x312;
constexpr UINT kAiReadDocMessage = WM_APP + 0x313;
constexpr UINT kAiWriteDocMessage = WM_APP + 0x314;
constexpr UINT kAiDiagMessage = WM_APP + 0x315;
constexpr UINT kAiAskMessage = WM_APP + 0x316;

struct AiDocRequest {
    std::wstring path;
    std::string text;
    bool ok = false;
};

struct AiConfirmRequest {
    std::wstring title;
    std::wstring detail;
    bool ok = false;
};

struct AiDiagRequest {
    std::string text;
};

// ask_user_question. The worker fills the prompt and the labels the host shows;
// the host answers with `chosen` (an index into `options`) and `ok`, or with
// `chosenMany` when the question is multi-select.
struct AiAskRequest {
    std::wstring title;
    std::wstring detail;
    std::vector<std::wstring> options;
    std::vector<std::wstring> descriptions;  // parallel to `options`; may be shorter
    bool multiSelect = false;
    int chosen = -1;
    std::vector<int> chosenMany;
    bool ok = false;
};

// ---------------------------------------------------------------- session

class AiSession {
public:
    AiSession();
    ~AiSession();
    AiSession(const AiSession &) = delete;
    AiSession &operator=(const AiSession &) = delete;

    void configure(AiConfig config);
    const AiConfig &config() const;
    void setModel(const std::string &model);

    void setHost(AiHost *host);
    void setWorkspace(std::wstring workspace);
    void setToolsEnabled(bool enabled);
    void setPermission(AiPermission permission);
    void setSystemPrompt(std::string prompt);  // empty restores the default
    void setNotify(HWND window, UINT message);

    // Starts one user turn. Returns false when a turn is already running.
    bool prompt(std::string text);
    void cancel();
    bool busy() const;
    void reset();

    // Called on the UI thread after kAiEventMessage; false when drained.
    bool poll(AiEvent &event);

    size_t messageCount() const;
    std::string lastError() const;

    // Context accounting for the status bar and the chat header. Safe to call
    // from the UI thread while a turn runs: it reads a snapshot the worker
    // publishes after every request.
    ContextState contextState() const;
    // "Compact older conversation history" (dsh-command-compact). Returns false
    // and sets `error` when there is nothing to compact or a turn is running.
    bool compactNow(std::string *error = nullptr);

    // Persist/restore the model conversation (system prompt excluded; it is
    // rebuilt from the workspace on the next turn).
    std::string exportHistoryJson() const;
    void importHistoryJson(const std::string &json);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// ---------------------------------------------------------------- helpers

// Exact string replacement with CRLF tolerance: if the file uses CRLF and the
// model wrote LF in old/new, the CRLF form is tried as well. Returns the new
// content; on failure returns the original content and fills `error`.
std::string applyStringReplacement(const std::string &content, const std::string &oldText,
                                   const std::string &newText, bool replaceAll,
                                   std::string &error);

// Inline-chat answers are often a single fenced block. Accept inherits this:
// the fence is stripped, prose around it is ignored.
std::string extractEditText(const std::string &response);

std::string buildSystemPrompt(const std::string &workspace, bool toolsEnabled);

// One-line argument summary used by the chat tool rows and by tests.
std::string toolArgSummary(const std::string &name, const std::string &arguments);

// Test seam: runs one tool against `workspace` without starting a model turn.
// A null host means "no editor integration and no approvals".
std::string aiExecuteToolForTest(const std::wstring &workspace, const std::string &name,
                                 const std::string &arguments, AiHost *host = nullptr);
// The exact tool schemas sent to a provider. Exposed so tests can reject the
// JSON-Schema mistakes that make every request fail validation.
std::string aiToolSchemasJsonForTest();

// Test seam for the tools whose result is an image rather than text.
std::string aiExecuteImageToolForTest(const std::wstring &workspace, const std::string &name,
                                      const std::string &arguments, AiImage &image,
                                      AiHost *host = nullptr);

// The todo list of the most recent todo_write in this session, as Markdown; empty
// when the model never called it. The chat panel renders it as its own block.
std::string aiLatestTodoMarkdown();

}  // namespace nc
