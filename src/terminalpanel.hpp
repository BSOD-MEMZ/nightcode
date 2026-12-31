// NightCode - bottom panel window (VS Code's Panel: Problems / Output / Debug
// Console / Terminal / Ports).
//
// The panel owns its whole chrome so that it stays one HWND: a 35 px title bar
// with the composite tabs, the integrated terminal's session list, the terminal
// grid itself (GDI, a grid of monospace cells) and the terminal find widget.
//
// Mouse and keyboard handling live here too: the window takes focus on click,
// which is what makes a custom child window feel like a terminal instead of a
// picture of one.
#pragma once

#include <windows.h>

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "terminal.hpp"
#include "theme.hpp"
#include "touchwin.hpp"

namespace nc {

// Posted to the panel's owner. wParam is a PanelAction.
constexpr UINT kTerminalPanelAction = WM_APP + 41;
// Posted to the owner when Ctrl+` is pressed while the panel has focus.
constexpr UINT kTerminalPanelToggle = WM_APP + 42;

enum class PanelAction {
    Close,
    Maximize,
    Restore,
};

class TerminalPanel {
public:
    using ActionHandler = std::function<void(PanelAction)>;
    // A URL or local file path the shell asked to open (Ctrl+Click).
    using LinkHandler = std::function<void(const std::wstring &)>;

    // One row of the Problems view. `file` is a full path (the view shows the
    // basename, like VS Code's list).
    struct Problem {
        std::wstring file;
        int line = 1;
        int column = 1;
        int severity = 1;  // 1 error, 2 warning, 3 info, 4 hint
        std::wstring message;
    };

    TerminalPanel();
    ~TerminalPanel();

    bool create(HWND owner);
    void setTheme(const Theme &theme);
    void setActionHandler(ActionHandler handler);
    void setLinkHandler(LinkHandler handler);
    // Problems badge (errors + warnings). 0 hides the badge, like VS Code.
    void setProblemCount(int errors, int warnings);
    void setProblems(std::vector<Problem> problems);
    // Called with the index of a clicked Problems row.
    void setProblemHandler(std::function<void(int)> handler);
    void setMaximized(bool maximized);

    void layout(const RECT &rect);
    void show();
    // Opens the Problems view without starting a terminal session (the status
    // bar's Problems item toggles this view).
    void showProblems();
    // Output panel log channel (NightCode, Git, LSP, Files, Settings, ...).
    void appendOutput(const std::wstring &channel, const std::wstring &message);
    void clearOutput();
    void showOutput();
    void hide();
    void toggle();
    bool visible() const { return visible_; }
    bool maximized() const { return maximized_; }
    HWND hwnd() const { return window_; }

    // Sets the starting directory for every session started from now on. The
    // shell panel is given the opened workspace folder by the shell; when the
    // folder changes, sessions started afterwards use the new folder and an
    // untouched session is respawned there (see restartIdleSessionsInWorkingDirectory).
    void setWorkingDirectory(const std::wstring &path);
    const std::wstring &workingDirectory() const { return workingDirectory_; }
    // Applies terminal.integrated.defaultProfile.windows. Empty means automatic
    // (PowerShell 7, then Windows PowerShell, then Command Prompt, then Git Bash).
    void setDefaultProfile(const std::wstring &key);
    void setShellIntegrationEnabled(bool enabled);

    // Recomputes the grid size for the current client rect and forwards it to
    // every session (ConPTY receives a real resize).
    void ensureSize();

    // Drains every session's output. Called from the shell's 30 ms timer.
    void pump();

    void focusTerminal();
    void newSession();
    // Starts a session for one of the detected shells (see profiles()).
    void newSessionWithProfile(int profileIndex);
    void nextSession();
    void previousSession();
    void killActiveSession();
    void clearActiveSession();
    void openFind();
    void closeFind();
    // Used by --demo-terminal-find and by future "find selection" actions.
    void setFindQuery(const std::wstring &query);

    size_t receivedBytes() const;
    size_t writtenBytes() const;
    // First raw bytes of the active session, for diagnostics only.
    const std::string &sample() const;
    const VtScreen &screen() const;
    int sessionCount() const { return static_cast<int>(sessions_.size()); }
    int activeSession() const { return activeSession_; }
    const std::wstring &sessionTitle(int index) const;
    bool sessionRunning(int index) const;
    unsigned long sessionReadError(int index) const;
    std::wstring sessionDetail(int index) const;
    // "Terminal" when the terminal view is active, else the visible view's name.
    const wchar_t *viewName() const;

    // Probe hooks for --touch-panels-check; safe without a digitizer.
    int viewOffsetForTest() const;
    std::wstring wordSelectionForTest() const;
    void dispatchTouchForTest(const TouchPoint *points, size_t count, long long nowMs);

private:
    enum class View { Problems = 0, Output = 1, DebugConsole = 2, Terminal = 3, Ports = 4 };
    enum class Target {
        None,
        ViewTab,
        ActionNew,
        ActionNewDropdown,
        ActionKill,
        ActionClear,
        ActionMaximize,
        ActionClose,
        SessionPill,
        SessionRow,
        ProblemRow,
        Grid,
        Scrollbar,
        FindCase,
        FindWord,
        FindRegex,
        FindPrev,
        FindNext,
        FindClose,
    };
    struct Hit {
        Target target = Target::None;
        int index = 0;
    };
    // A shell the "+" dropdown can start. `command` is the finished command
    // line; empty means Terminal::start()'s default (the nested cmd with
    // chcp 65001). `key` is the stable English name used by
    // terminal.integrated.defaultProfile.windows; `name` is localized.
    struct Profile {
        std::wstring name;
        std::wstring command;
        const char *icon = "terminal";
        std::wstring key;
    };

    struct Session {
        std::unique_ptr<Terminal> terminal;
        std::wstring title;
        const char *icon = "terminal";
        bool started = false;
        // True after the session's first character/command was sent. Used to
        // decide whether a workspace change may respawn it in the new folder.
        bool receivedInput = false;
        int profileIndex = 0;
        int viewOffset = 0;  // lines scrolled up from the live end
        // Selection in absolute line/column coordinates.
        bool hasSelection = false;
        int selAnchorLine = 0;
        int selAnchorColumn = 0;
        int selFocusLine = 0;
        int selFocusColumn = 0;
        size_t bytesAtStart = 0;
    };
    struct Match {
        int line = 0;
        int start = 0;
        int end = 0;  // exclusive
    };
    // Every rectangle the mouse can hit, rebuilt from the current client rect
    // and theme. Used by both paint() and the mouse handlers.
    struct Bounds {
        RECT header{};
        RECT body{};
        RECT grid{};
        RECT tabList{};
        RECT scrollbar{};
        RECT findBox{};
        RECT findEdit{};
        RECT findCount{};
        RECT findButton[3]{};   // case, word, regex
        RECT findNav[3]{};      // previous, next, close
        RECT viewTab[5]{};
        RECT viewTabLabel[5]{}; // text box, for hit-testing without padding
        RECT actionNew{};
        RECT actionNewDropdown{};
        RECT actionKill{};
        RECT actionClear{};
        RECT actionMaximize{};
        RECT actionClose{};
        RECT sessionPill{};
        RECT sessionRow[16]{};  // first 16 rows; more than that scrolls
        int sessionRowCount = 0;
        int sessionRowOffset = 0;
        RECT problemRow[16]{};
        int problemRowCount = 0;
        int problemRowOffset = 0;
        bool hasTabList = false;
    };

    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK editProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT msg, WPARAM wParam, LPARAM lParam);

    int px(int logical) const;  // dpi scale
    void ensureFonts();
    void destroyFonts();
    void composeBounds(Bounds *bounds) const;
    Hit hitTest(int x, int y);

    void paint(HDC dc);
    void paintHeader(HDC dc, const Bounds &bounds);
    void paintTerminal(HDC dc, const Bounds &bounds);
    std::wstring linkAtCell(int line, int column, int *start = nullptr, int *end = nullptr) const;
    void updateHoverLink(int x, int y);
    void clearHoverLink();
    void activateLinkAt(int x, int y);
    void paintEmptyView(HDC dc, const Bounds &bounds);
    void paintSessionList(HDC dc, const Bounds &bounds);
    void paintProblems(HDC dc, const Bounds &bounds);
    void paintOutput(HDC dc, const Bounds &bounds);
    void paintFind(HDC dc, const Bounds &bounds);
    void paintScrollbar(HDC dc, const Bounds &bounds);
    void drawIcon(HDC dc, const char *name, const char *variant, const RECT &box, int size);
    HBITMAP memoryBitmap(HDC dc, int width, int height);

    void ensureSession();
    void ensureProfiles();
    void chooseDefaultProfile();
    void startSession(Session &session);
    void startSession(Session &session, const Profile &profile);
    // Restarts sessions the user has not typed into yet, so a terminal opened
    // before the workspace folder was chosen follows the folder instead of
    // sitting in NightCode's own build directory.
    void restartIdleSessionsInWorkingDirectory();
    void showNewTerminalMenu();
    void stopSession(Session &session);
    void setActiveSession(int index);
    void scrollBy(int lines);
    void scrollToBottom();
    void rightClickAt(int x, int y);
    void touchEvent(const TouchEvent &event);
    void touchPan(int dx, int dy);
    void touchClickAt(int x, int y);
    void setView(View view);
    const Session *active() const;
    Session *active();

    // Selection.
    bool cellFromPoint(int x, int y, int *line, int *column) const;
    void beginSelection(int x, int y, bool extend);
    void updateSelection(int x, int y);
    void selectWordAt(int line, int column);
    bool hasSelection() const;
    std::wstring selectionText() const;
    void clearSelection();
    void copySelection(bool clear);

    // Keyboard / clipboard.
    void sendText(const std::string &utf8);
    void paste();
    void keyDown(UINT key, bool ctrl, bool shift, bool alt);
    void charInput(uint32_t codepoint);

    // Find.
    void updateFindGeometry();
    void refreshFindMatches();
    void findNext(bool forward);
    void revealMatch();
    void toggleCaseSensitive();
    void toggleWholeWord();
    void toggleRegex();
    std::wstring findQuery() const;
    void updateFindCountText();
    bool matchAt(int line, int start) const;

    // Sessions.
    std::wstring processTitle() const;

    HWND window_ = nullptr;
    HWND owner_ = nullptr;
    HWND edit_ = nullptr;
    Theme theme_;
    ActionHandler actionHandler_;
    LinkHandler linkHandler_;
    std::wstring workingDirectory_;
    std::wstring preferredProfile_;
    bool shellIntegrationEnabled_ = true;

    bool visible_ = false;
    bool maximized_ = false;
    int dpi_ = 96;
    int errors_ = 0;
    int warnings_ = 0;
    std::vector<Problem> problems_;
    std::function<void(int)> problemHandler_;
    std::deque<std::wstring> outputLines_;
    int outputScrollOffset_ = 0;
    View view_ = View::Terminal;
    int hoverTarget_ = -1;  // Target as int, -1 = nothing
    int hoverIndex_ = -1;
    bool linkHoverActive_ = false;
    int linkHoverLine_ = 0;   // absolute line (history + visible)
    int linkHoverStart_ = 0;  // screen columns
    int linkHoverEnd_ = 0;

    std::vector<std::unique_ptr<Session>> sessions_;
    // Profiles are resolved once (lazily) from the environment, in VS Code's
    // default Windows order. The first one is the default target of "+".
    std::vector<Profile> profiles_;
    int defaultProfile_ = 0;
    int activeSession_ = -1;
    int tabListOffset_ = 0;
    int gridColumns_ = 0;
    int gridRows_ = 0;
    int cellWidth_ = 8;
    int cellHeight_ = 16;
    bool selecting_ = false;
    TouchWindow touch_;
    bool touchOnGrid_ = false;
    bool touchPanned_ = false;
    int touchPanCarry_ = 0;
    bool touchTwoFinger_ = false;
    int touchTwoFingerX_ = 0;
    int touchTwoFingerY_ = 0;

    // Find widget.
    bool findOpen_ = false;
    std::wstring query_;
    std::wstring lastQuery_;
    bool caseSensitive_ = false;
    bool wholeWord_ = false;
    bool regex_ = false;
    bool findCaseHover_ = false;
    std::vector<Match> matches_;
    int currentMatch_ = -1;
    std::wstring countText_;
    bool countError_ = false;
    HFONT findFont_ = nullptr;
    HBRUSH editBrush_ = nullptr;
    WNDPROC oldEditProc_ = nullptr;

    std::wstring assetDir_;
    HFONT headerFont_ = nullptr;
    HFONT uiFont_ = nullptr;
    HFONT smallFont_ = nullptr;
    HFONT countFont_ = nullptr;
    HFONT monoFont_ = nullptr;
    HFONT boldMonoFont_ = nullptr;
    // Fallback faces for glyphs Consolas does not contain (CJK, box drawing,
    // symbols, astral emoji). `ranges` is the face's BMP coverage; astral code
    // points are assigned by block instead.
    struct FontCoverage {
        HFONT normal = nullptr;
        HFONT bold = nullptr;
        std::vector<std::pair<uint32_t, uint32_t>> ranges;
        bool cjk = false;
        bool emoji = false;
    };
    FontCoverage monoCoverage_;
    std::vector<FontCoverage> fallbackFonts_;
    HFONT fontForCodepoint(uint32_t codepoint, bool bold) const;
    HDC memDC_ = nullptr;
    HBITMAP memBitmap_ = nullptr;
    HGDIOBJ memOld_ = nullptr;
    int memWidth_ = 0;
    int memHeight_ = 0;
    wchar_t pendingHighSurrogate_ = 0;
};

}  // namespace nc
