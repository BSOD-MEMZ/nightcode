// NightCode - terminal panel window.
//
// A child window docked at the bottom of the editor area. It owns a ConPTY
// process and paints the VtScreen with GDI (a terminal is a grid of monospace
// cells; DirectWrite buys nothing here and costs ~20 MB).
#pragma once

#include <windows.h>

#include <string>

#include "terminal.hpp"
#include "theme.hpp"

namespace nc {

class TerminalPanel {
public:
    TerminalPanel() = default;
    ~TerminalPanel();

    bool create(HWND owner);
    void setTheme(const Theme &theme);
    void layout(const RECT &rect);
    void show();
    void hide();
    void toggle();
    bool visible() const { return visible_; }
    HWND hwnd() const { return window_; }

    // Recomputes columns/rows for the current client size and starts the shell on
    // first show.
    void ensureSize();

    // Drains pending shell output and repaints if anything arrived.
    void pump();
    size_t receivedBytes() const { return terminal_.receivedBytes(); }
    const VtScreen &screen() const { return terminal_.screen(); }
    const std::string &sample() const { return terminal_.sample(); }

private:
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT msg, WPARAM wParam, LPARAM lParam);

    void paint(HDC dc);
    void sendKey(WPARAM key);
    void sendText(const std::string &utf8);

    HWND window_ = nullptr;
    HWND owner_ = nullptr;
    Theme theme_;
    Terminal terminal_;
    bool visible_ = false;
    bool started_ = false;
    int cellWidth_ = 8;
    int cellHeight_ = 16;
    HFONT font_ = nullptr;
    HFONT boldFont_ = nullptr;
    int scrollOffset_ = 0;  // 0 = live view
};

}  // namespace nc
