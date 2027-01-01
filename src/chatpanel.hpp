// NightCode - native Copilot chat sidebar.
//
// This is a Win32 child window docked on the right, not a webview. The layout
// and metrics follow VS Code 1.104.0's chat view (chat.css, chatInputPart.ts,
// codeBlockPart.css): 300 px sidebar, 35 px view title, right-aligned request
// bubbles, markdown responses with code blocks, a footer action bar, and a
// rounded composer with context chips, mode/model pickers and a send button.
//
// Replies come from the native KanadeAI agent in ai.cpp (a resident thread that
// streams DeepSeek responses and runs workspace tools). When no credentials are
// configured the panel says so instead of fabricating an answer; the demo
// conversation is still available through --demo-chat.
#pragma once

#include <windows.h>

#include <functional>
#include <memory>
#include <utility>
#include <string>
#include <vector>

#include "ai.hpp"
#include "chatmarkdown.hpp"
#include "chatsessions.hpp"
#include "mentionpopup.hpp"
#include "theme.hpp"
#include "touchwin.hpp"

namespace nc {

class ChatPanel {
public:
    bool create(HWND owner, const std::wstring &assetDir);
    void setTheme(const Theme &theme);
    void setDpi(int dpi);
    void setEditorContext(const std::wstring &fileName);
    void setAiHost(AiHost *host);
    void ask(const std::wstring &prompt);
    void setMode(int mode);
    void restoreLastSession();
    void refreshModels() { reloadModels(); }
    void typeForTest(const std::wstring &text);
    std::wstring mentionDiagnostics() const;
    std::wstring acceptMentionForTest();
    std::string promptForTest() const;
    // Probe hooks for the streaming-relayout benchmark: feed events exactly as
    // the AI worker would post them (one drain per call), seed a user row,
    // force the full rebuild, and read back the layout spans for invariant
    // checks (fast-path geometry must match a full rebuild).
    void aiEventsForTest(const std::vector<AiEvent> &events);
    void userMessageForTest(const std::wstring &text);
    void relayoutMessagesForTest();
    std::vector<std::pair<int, int>> messageSpansForTest() const;
    void setModelDialogHandler(std::function<void()> handler) {
        modelDialogHandler_ = std::move(handler);
    }
    void setDoneHandler(std::function<void()> handler) { doneHandler_ = std::move(handler); }
    void show();
    void hide();
    void toggle();
    bool visible() const;
    void reposition(const RECT &rect);
    void showDemoConversation();
    std::wstring diagnostics() const;
    // Context accounting for the status bar: the live session's measurement, or a
    // zeroed state when no turn has run yet.
    nc::ContextState contextState() const { return ai_.contextState(); }
    // "Compact Conversation" (dsh-command-compact): returns false and sets
    // `error` when a turn is running or nothing is compactable.
    bool compactNow(std::string *error = nullptr);
    void setCloseHandler(std::function<void()> handler) { closeHandler_ = std::move(handler); }
    HWND hwnd() const { return window_; }

    // Probe hooks for --touch-panels-check; no digitizer or window needed.
    int scrollForTest() const { return scroll_; }
    bool stickToBottomForTest() const { return stickToBottom_; }
    void dispatchTouchForTest(const TouchPoint *points, size_t count, long long nowMs);

private:
    enum class Mode { Ask, Edit, Agent };
    enum class Role { User, Assistant };

    struct ToolNote {
        std::wstring name;
        std::wstring detail;
        bool running = false;
        bool ok = true;
    };

    struct Message {
        Role role = Role::User;
        std::wstring text;
        bool complete = true;
        int thumbs = 0;  // 0 none, 1 up, -1 down
        std::vector<ToolNote> tools;
        // The provider's reasoning stream for this response. Rendered as a
        // collapsible part above the answer (VS Code's ChatThinkingContentPart):
        // expanded while it streams, collapsed once the answer starts.
        std::wstring reasoning;
        bool reasoningExpanded = false;
        bool reasoningDone = false;
    };

    struct MessageLayout {
        int top = 0;
        int height = 0;
        RECT bubble{};    // user request bubble; empty for responses
        RECT content{};   // markdown origin inside the list
        int toolsTop = 0;
        int toolsHeight = 0;
        RECT footer{};    // response action toolbar
        RECT actions[4]{};  // copy, thumbs up, thumbs down, regenerate
        bool showFooter = false;
        std::vector<ChatCodeBlockHit> code;
        // One parsed markdown document per message (and one for its reasoning
        // part). Without these a scroll frame re-parsed every visible message's
        // markdown again, which dominated painting a long conversation.
        std::shared_ptr<ChatMarkdownCache> textCache;
        std::shared_ptr<ChatMarkdownCache> reasoningCache;
        // The collapsible reasoning part (VS Code `.chat-used-context`): a 22 px
        // header row plus, when expanded, a 1 px-bordered body. `reasoningButton`
        // is the fit-content header button, computed with a real DC during
        // layout so paint and hit-test agree.
        RECT reasoningHeader{};
        RECT reasoningButton{};
        RECT reasoningBody{};
        int reasoningTop = 0;
        int reasoningHeight = 0;
        int reasoningTextHeight = 0;
    };

    struct Session {
        std::wstring id;
        std::wstring title;
        std::wstring path;
        long long updated = 0;
        Mode mode = Mode::Ask;
        std::vector<Message> messages;
    };

    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK editProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);

    void ensureFonts();
    void destroyFonts();
    int S(int value) const { return MulDiv(value, dpi_, 96); }
    ChatFontSet fonts() const;
    ChatMarkdownStyle markdownStyle() const;

    void layout();
    void layoutComposer();
    void relayoutMessages();
    // Measures one message at cumulative offset y; the full rebuild and the
    // streaming fast path share it, so both produce identical geometry.
    MessageLayout measureMessage(size_t index, HDC dc, int y,
                                 const MessageLayout *reuse = nullptr) const;
    // Re-measures only the last message, reusing the cached layouts before it.
    void relayoutStreamingMessage();
    // Shared tail of drainAi: throttled relayout, stick-to-bottom, repaint.
    void finishDrain(size_t countBefore);
    void paint(HDC dc);
    void paintHeader(HDC dc);
    void paintWelcome(HDC dc, const RECT &area);
    void paintComposer(HDC dc);
    void paintMessage(HDC dc, int index, const MessageLayout &layout);
    void paintFooter(HDC dc, int index, const MessageLayout &layout);
    void paintReasoning(HDC dc, int index, const MessageLayout &layout);
    // Toggles the collapsible reasoning part of `index` and relayouts.
    void toggleReasoning(int index);

    void addMessage(Role role, std::wstring text, bool complete = true);
    void send();
    void finishStream();
    void stopStream();
    void drainAi();
    void handleAiEvent(const AiEvent &event);
    std::string composePrompt(const std::wstring &text) const;
    void reloadModels();
    void updateModelLabel();
    void updateMention();
    void insertMention(const std::wstring &path);
    const std::vector<std::wstring> &mentionFiles();
    void clear();
    void archiveCurrentSession();
    void saveSession();
    void loadSessionFile(const std::wstring &path);
    void refreshSessionList();
    void startNewSession();
    void showHistoryMenu();
    // Copilot-style history: the entries are listed newest-first with their title
    // and relative age; picking one loads it, and the row menu deletes it.
    void showHistoryPicker();
    void deleteSession(const std::wstring &id);
    void showModeMenu();
    void showModelMenu();
    void showMoreMenu();
    void copyText(const std::wstring &text) const;
    void copyCode(int messageIndex, int codeIndex);

    void showPlaceholder();
    void clearPlaceholder();
    void paintPlaceholder(HWND edit);
    bool hasInput() const;
    std::wstring inputText() const;
    int inputLineCount(int textWidth) const;
    int editorHeightFor(int width) const;
    int chipHeight() const;
    int composerHeightFor(int width) const;
    void scrollToBottom();
    void clampScroll();
    int maxScroll() const;
    int contentHeight() const;
    bool atBottom() const { return scroll_ >= maxScroll(); }

    void touchEvent(const TouchEvent &event);
    void touchPan(int dx, int dy);
    void touchClickAt(int x, int y);

    void hitTest(POINT point);
    void updateScrollThumb();
    void paintScrollbar(HDC dc);
    RECT scrollTrack() const;
    RECT scrollThumb() const;

    void hideAndNotify();

    HWND owner_ = nullptr;
    HWND window_ = nullptr;
    HWND input_ = nullptr;
    std::wstring assetDir_;
    std::wstring editorContext_;
    Theme theme_{};
    AiSession ai_;
    AiHost *host_ = nullptr;
    MentionPopup mention_;
    std::vector<std::wstring> mentionCache_;
    ULONGLONG mentionCacheAt_ = 0;
    size_t mentionStart_ = 0;
    std::vector<AiConfig> models_;
    std::wstring modelLabel_;
    std::wstring activity_;
    std::vector<Message> messages_;
    std::vector<MessageLayout> layouts_;
    // The history store owns the directory, ordering and deletion rules; the panel
    // keeps its own copy of the parsed messages only for the active session.
    ChatSessionStore sessions_;
    std::vector<Session> history_;
    std::wstring sessionId_;
    int dpi_ = 96;
    Mode mode_ = Mode::Ask;
    int modelIndex_ = 0;
    bool contextAttached_ = true;
    bool placeholder_ = false;
    bool stickToBottom_ = true;

    // Streaming state.
    bool streaming_ = false;
    // Streaming relayout throttle: the last message is re-measured at most
    // every kStreamRelayoutIntervalMs (self-paced against the flush's own
    // cost); skipped passes are flushed by the next due drain or by the final
    // event.
    ULONGLONG lastStreamRelayoutAt_ = 0;
    ULONGLONG lastStreamRelayoutCostMs_ = 0;
    bool pendingStreamRelayout_ = false;

    int scroll_ = 0;
    TouchWindow touch_;
    bool touchOnList_ = false;
    bool draggingThumb_ = false;
    int dragOffset_ = 0;
    int hover_ = 0;          // composer/header action id
    int hoverMessage_ = -1;
    int hoverFooterAction_ = -1;
    int hoverCodeMessage_ = -1;
    int hoverCodeIndex_ = -1;
    int hoverReasoning_ = -1;  // message index whose reasoning header is hovered

    HFONT uiFont_ = nullptr;
    HFONT boldFont_ = nullptr;
    HFONT italicFont_ = nullptr;
    HFONT boldItalicFont_ = nullptr;
    HFONT h1Font_ = nullptr;
    HFONT h2Font_ = nullptr;
    HFONT h3Font_ = nullptr;
    HFONT codeFont_ = nullptr;
    HFONT smallFont_ = nullptr;
    HFONT titleFont_ = nullptr;
    HFONT welcomeTitleFont_ = nullptr;
    HFONT welcomeMessageFont_ = nullptr;
    HBRUSH inputBrush_ = nullptr;
    WNDPROC oldEditProc_ = nullptr;

    HDC memDC_ = nullptr;
    HBITMAP memBitmap_ = nullptr;
    HGDIOBJ memOld_ = nullptr;
    int memWidth_ = 0;
    int memHeight_ = 0;

    RECT header_{};
    RECT list_{};
    RECT composer_{};
    RECT inputPart_{};
    RECT inputContainer_{};
    RECT chipRect_{};
    RECT chipClose_{};
    RECT editRect_{};
    RECT sendRect_{};
    RECT attachRect_{};
    RECT modeRect_{};
    RECT modelRect_{};
    RECT newChatRect_{};
    RECT historyRect_{};
    RECT moreRect_{};
    RECT scrollDownRect_{};

    std::function<void()> closeHandler_;
    std::function<void()> doneHandler_;
    std::function<void()> modelDialogHandler_;
};

}  // namespace nc
