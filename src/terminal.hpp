// NightCode - interactive terminal.
//
// Two pieces:
//   * VtScreen  - a small VT/xterm interpreter that turns the byte stream a shell
//                 writes into a grid of cells with colour and cursor state.
//   * Terminal  - a ConPTY process (Windows 10 1809+) or a WinPTY process
//                 (Windows 7/8 fallback), its reader thread and the glue that
//                 feeds VtScreen. The backend is chosen per process: ConPTY is
//                 used whenever it exists, WinPTY only when it does not.
//
// The interpreter is deliberately a subset: cursor movement, erase, SGR colour
// (16 + 256 + truecolour), carriage return / newline / backspace / tab, scroll,
// East Asian wide cells (one glyph over two columns) and astral code points
// (stored as UTF-16 surrogate pairs by the renderer). It swallows the rest
// instead of printing escape bytes on screen. It does not implement
// alternate-screen buffers or mouse reporting yet.
#pragma once

#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace nc {

struct TermCell {
    uint32_t codepoint = L' ';
    // One combining mark attached to the base code point (0 = none). This is
    // enough for the common composed Latin/CJK cases without making every cell
    // carry a heap string; a second mark is dropped.
    uint32_t combining = 0;
    uint8_t foreground = 7;   // 0-15 palette index, 16 = "use default"
    uint8_t background = 16;  // 16 = "use default" (panel background)
    // 1 = normal cell, 2 = left half of a double-width glyph, 0 = its right
    // half. The trailing cell carries the same attributes so backgrounds and
    // selection rectangles cover the whole glyph.
    uint8_t width = 1;
    bool bold = false;
    bool underline = false;
    bool fgTrue = false;      // foreground is a 24-bit value in `trueFg`
    bool bgTrue = false;
    uint32_t trueFg = 0;
    uint32_t trueBg = 0;
};

class VtScreen {
public:
    VtScreen(int columns, int rows);

    void resize(int columns, int rows);
    // Feeds UTF-8 bytes. Incomplete sequences are kept for the next call.
    void feed(const char *data, size_t length);

    int columns() const { return columns_; }
    int rows() const { return rows_; }
    int cursorRow() const { return cursorRow_; }
    int cursorColumn() const { return cursorColumn_; }
    bool cursorVisible() const { return cursorVisible_; }
    // Set when the visible grid changed since the last clearDirty().
    bool dirty() const { return dirty_; }
    void clearDirty() { dirty_ = false; }
    const TermCell &cell(int row, int column) const;

    // True when rows were added/removed by a scroll; the UI uses it to repaint.
    void clearScrollFlag() {
        scrolled_ = false;
        scrolledLines_ = 0;
    }
    bool scrolled() const { return scrolled_; }
    // Number of lines that scrolled out of the top since the last clear. Lets a
    // scrolled-up view stay on the same text while new output arrives.
    int scrolledLines() const { return scrolledLines_; }

    // ---- scrollback ------------------------------------------------------
    // Lines that scrolled off the top. `line` 0 is the oldest kept line, the
    // visible grid starts at scrollbackLines(). Bounded by scrollbackLimit()
    // (VS Code's terminal.integrated.scrollback default is 1000).
    int scrollbackLines() const { return static_cast<int>(history_.size()); }
    int totalLines() const { return scrollbackLines() + rows_; }
    const TermCell &lineCell(int line, int column) const;
    // Text of a line with trailing blanks removed; NUL cells read as spaces,
    // wide glyphs contribute one code point (not their trailing cell), and
    // astral characters become surrogate pairs. When `columnStart`/`columnEnd`
    // are non-null they receive, for every UTF-16 code unit, the first and
    // past-the-end screen columns of the glyph it came from. The find view uses
    // that to map a text match back to cell columns (which differ once a line
    // contains wide glyphs or surrogate pairs).
    std::wstring lineText(int line, std::vector<int> *columnStart = nullptr,
                          std::vector<int> *columnEnd = nullptr) const;
    void setScrollbackLimit(int lines);
    int scrollbackLimit() const { return scrollbackLimit_; }
    void clearScrollback() { history_.clear(); }

    // ---- OSC 0/2 window title -------------------------------------------
    const std::wstring &title() const { return title_; }
    bool titleChanged() const { return titleChanged_; }
    void clearTitleChanged() { titleChanged_ = false; }

    // ---- shell integration (OSC 633 / 133 / 7 / 1337) --------------------
    // The PowerShell profile script emits VS Code's OSC 633 sequences. Terminals
    // using FinalTerm (OSC 133) or OSC 7 are accepted too, so a user's own
    // integration scripts work without NightCode-specific changes.
    bool shellIntegrationActive() const { return shellIntegration_; }
    const std::wstring &currentDirectory() const { return currentDirectory_; }
    bool richCommandDetection() const { return richCommandDetection_; }
    bool commandRunning() const { return commandRunning_; }
    const std::wstring &lastCommand() const { return lastCommand_; }
    int lastExitCode() const { return lastExitCode_; }
    bool hasLastExitCode() const { return hasLastExitCode_; }

    // Set by BEL; the panel can use it for a bell indicator.
    bool bell() const { return bell_; }
    void clearBell() { bell_ = false; }

    // ---- Windows 10 ConPTY cooked-read erase workaround -------------------
    // When the last character of a cooked input line is deleted, the inbox
    // conhost on Windows 10 repaints the erase at the line origin (column 0,
    // or 1;1 for the very first prompt) instead of at the caret, leaving the
    // caret at column 0. The shell's own line buffer is correct; only the VT
    // output is wrong. The panel arms this right before writing a Backspace
    // byte so the interpreter can turn that repaint back into "erase the cell
    // left of the caret and stay". Measured on 10.0.19045.6466.
    void armCookedErase();
    void disarmCookedErase();
    bool cookedEraseArmed() const { return eraseArmed_; }

private:
    void parse();
    void putCodepoint(uint32_t cp);
    void newline();
    void carriageReturn();
    void backspace();
    void tab();
    void scrollUp();
    // Blanks one cell and, when that cell is half of a double-width glyph, its
    // partner, so a wide glyph can never be left with a dangling half.
    void clearCell(int row, int column);
    void eraseCharacters(int count);
    void deleteCharacters(int count);
    void insertCharacters(int count);
    void eraseInDisplay(int mode);
    void eraseInLine(int mode);
    void moveCursor(int row, int column);
    void sgr(const std::vector<int> &params);
    void handleCsi(char final);
    void resetAttributes();
    void pushHistoryLine(const TermCell *line);
    void finishOsc();
    void handleShellSequence(const std::string &code, const std::string &payload);
    void beginCookedErase(int row, int column);
    void completeCookedErase();
    void cancelCookedErase();

    // State for the cooked-read erase workaround. `active` is set when the
    // conhost repaint starts moving to column 0; `wroteSpace` is set when the
    // space it paints there arrives. A second move to the same cell completes
    // the pattern.
    struct CookedErase {
        bool active = false;
        bool wroteSpace = false;
        int row = 0;
        int column = 0;
        TermCell saved{};
        int saveRow = 0;
        int saveColumn = 0;
    };
    CookedErase erase_;
    bool eraseArmed_ = false;

    std::vector<TermCell> cells_;
    std::deque<std::vector<TermCell>> history_;
    int scrollbackLimit_ = 1000;
    int columns_ = 80;
    int rows_ = 24;
    int cursorRow_ = 0;
    int cursorColumn_ = 0;
    // DECSC/DECRC (ESC 7 / ESC 8). ConPTY's startup repaint saves and restores
    // the cursor this way, and applications use it to redraw in place.
    int savedRow_ = 0;
    int savedColumn_ = 0;
    bool cursorVisible_ = true;
    bool scrolled_ = false;
    int scrolledLines_ = 0;
    bool dirty_ = false;

    TermCell current_{};
    std::vector<int> params_;
    std::string pending_;  // incomplete UTF-8 or escape sequence
    std::string osc_;      // payload of the current OSC, with its number prefix
    std::wstring title_;
    bool titleChanged_ = false;
    bool bell_ = false;
    bool shellIntegration_ = false;
    bool richCommandDetection_ = false;
    bool commandRunning_ = false;
    bool hasLastExitCode_ = false;
    int lastExitCode_ = 0;
    std::wstring currentDirectory_;
    std::wstring lastCommand_;
    enum class State { Ground, Escape, Csi, Osc };
    State state_ = State::Ground;
};

class Terminal {
public:
    Terminal() = default;
    ~Terminal();

    // Spawns `command` (default: %COMSPEC% or cmd.exe) in a ConPTY of the size.
    // `workingDirectory` is the shell's starting directory; empty inherits the
    // host process's current directory.
    bool start(int columns, int rows, const std::wstring &command = std::wstring(),
               const std::wstring &workingDirectory = std::wstring());
    void stop();
    bool running() const { return running_.load(); }
    // Resizes both the pseudo console (the shell reflows) and the screen.
    void resize(int columns, int rows);

    // Keyboard input, UTF-8 encoded.
    void write(const std::string &text);

    // Drains pending output into the screen. Call from the UI thread.
    void pump();

    VtScreen &screen() { return screen_; }
    const VtScreen &screen() const { return screen_; }
    // OSC 0/2 title reported by the shell, empty when it never set one.
    const std::wstring &title() const { return screen_.title(); }

    // ConPTY is available on Windows 10 1809+; older Windows uses WinPTY, which
    // is already loaded from the exe directory. Never calls WinPTY into being on
    // a system where ConPTY exists.
    static bool available();
    // True when this Windows has CreatePseudoConsole. Used to keep features that
    // require VT processing (shell integration's OSC 633) off the WinPTY path,
    // where Windows 7's console would print those escapes literally.
    static bool conPtyAvailable();
    // "conpty", "winpty" or "none" — the backend this OS will use (diagnostics).
    static const char *backendName();

    // First bytes received, for diagnostics.
    const std::string &sample() const { return sample_; }
    // Bytes received from the shell so far (diagnostics only).
    size_t receivedBytes() const { return received_.load(); }
    // Bytes dropped from the front of the pending queue once it exceeded the
    // cap (diagnostics only; see readerLoop for the rationale).
    size_t droppedBytes() const { return dropped_.load(); }
    // Bytes written to the shell's stdin so far (diagnostics only).
    size_t writtenBytes() const { return written_.load(); }
    // Reader thread state (diagnostics): last ReadFile error, and whether the
    // output pipe reached EOF.
    DWORD lastReadError() const { return lastReadError_.load(); }
    int resizeCount() const { return resizeCount_.load(); }
    int startColumns() const { return startColumns_; }
    int startRows() const { return startRows_; }
    const std::wstring &workingDirectory() const { return workingDirectory_; }

private:
    void readerLoop();
    bool startWinPty(int columns, int rows, const std::wstring &command,
                     const std::wstring &workingDirectory);

    VtScreen screen_{80, 24};

    HANDLE inputWrite_ = nullptr;   // our end of the child's stdin
    HANDLE outputRead_ = nullptr;   // our end of the child's stdout
    HANDLE job_ = nullptr;          // kill-on-close job for the shell's tree
    HPCON pseudoConsole_ = nullptr;
    void *winpty_ = nullptr;        // winpty_t on the Windows 7/8 fallback path
    bool conpty_ = false;           // true: ConPTY session, false: WinPTY/none
    PROCESS_INFORMATION process_{};
    std::thread reader_;
    std::atomic<bool> running_{false};
    std::atomic<size_t> received_{0};
    std::atomic<size_t> written_{0};
    std::atomic<DWORD> lastReadError_{0};
    std::atomic<int> resizeCount_{0};
    int startColumns_ = 0;
    int startRows_ = 0;
    std::wstring workingDirectory_;
    std::string sample_;

    std::mutex queueMutex_;
    std::string queue_;
    std::atomic<size_t> dropped_{0};
    // Window during which ConPTY's post-resize re-render is discarded. Windows
    // 10's ConPTY replays the whole buffer with the cursor left at home after
    // ResizePseudoConsole; keeping our grid and cursor is the only way to stay
    // consistent with the shell's own cursor.
    unsigned long long suppressUntil_ = 0;
    // Expiry for the cooked-read erase guess armed by Terminal::write().
    unsigned long long cookedEraseDeadline_ = 0;
};

}  // namespace nc
