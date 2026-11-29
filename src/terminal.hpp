// NightCode - interactive terminal.
//
// Two pieces:
//   * VtScreen  - a small VT/xterm interpreter that turns the byte stream a shell
//                 writes into a grid of cells with colour and cursor state.
//   * Terminal  - a ConPTY process (Windows 10 1809+), its reader thread and the
//                 glue that feeds VtScreen.
//
// The interpreter is deliberately a subset: cursor movement, erase, SGR colour
// (16 + 256 + truecolour), carriage return / newline / backspace / tab, scroll,
// and it swallows the rest instead of printing escape bytes on screen. It does
// not implement alternate-screen buffers or mouse reporting yet.
#pragma once

#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace nc {

struct TermCell {
    uint32_t codepoint = L' ';
    uint8_t foreground = 7;   // 0-15 palette index, 16 = "use default"
    uint8_t background = 16;  // 16 = "use default" (panel background)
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
    void clearScrollFlag() { scrolled_ = false; }
    bool scrolled() const { return scrolled_; }

private:
    void parse();
    void putCodepoint(uint32_t cp);
    void newline();
    void carriageReturn();
    void backspace();
    void tab();
    void scrollUp();
    void eraseInDisplay(int mode);
    void eraseInLine(int mode);
    void moveCursor(int row, int column);
    void sgr(const std::vector<int> &params);
    void handleCsi(char final);
    void resetAttributes();

    std::vector<TermCell> cells_;
    int columns_ = 80;
    int rows_ = 24;
    int cursorRow_ = 0;
    int cursorColumn_ = 0;
    bool cursorVisible_ = true;
    bool scrolled_ = false;
    bool dirty_ = false;

    TermCell current_{};
    std::vector<int> params_;
    std::string pending_;  // incomplete UTF-8 or escape sequence
    enum class State { Ground, Escape, Csi, Osc };
    State state_ = State::Ground;
};

class Terminal {
public:
    Terminal() = default;
    ~Terminal();

    // Spawns `command` (default: the user's shell) in a ConPTY of the given size.
    bool start(int columns, int rows);
    void stop();
    bool running() const { return running_.load(); }

    // Keyboard input, UTF-8 encoded.
    void write(const std::string &text);

    // Drains pending output into the screen. Call from the UI thread.
    void pump();

    VtScreen &screen() { return screen_; }
    const VtScreen &screen() const { return screen_; }

    // ConPTY is only available on Windows 10 1809 and later.
    static bool available();

    // First bytes received, for diagnostics.
    const std::string &sample() const { return sample_; }
    // Bytes received from the shell so far (diagnostics only).
    size_t receivedBytes() const { return received_.load(); }

private:
    void readerLoop();

    VtScreen screen_{80, 24};

    HANDLE inputWrite_ = nullptr;   // our end of the child's stdin
    HANDLE outputRead_ = nullptr;   // our end of the child's stdout
    HPCON pseudoConsole_ = nullptr;
    PROCESS_INFORMATION process_{};
    std::thread reader_;
    std::atomic<bool> running_{false};
    std::atomic<size_t> received_{0};
    std::string sample_;

    std::mutex queueMutex_;
    std::string queue_;
};

}  // namespace nc
