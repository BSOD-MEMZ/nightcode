// NightCode - read-only hex viewer.
//
// A child window over the editor area (like MarkdownPreview), not a Scintilla
// document: binary files must not be loaded as UTF-8 text. Offsets, 16 hex bytes
// per row and an ASCII gutter, with virtual scrolling (only visible rows are
// painted) and a VS Code-style thin scrollbar.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

#include "theme.hpp"
#include "touchwin.hpp"

namespace nc {

class HexViewer {
public:
    ~HexViewer();

    bool create(HWND owner);
    void setTheme(const Theme &theme);
    void setDpi(int dpi);
    void setFile(const std::wstring &path);
    void clear();
    void show();
    void hide();
    bool visible() const;
    void reposition(const RECT &rect);
    HWND hwnd() const { return window_; }

    uint64_t fileSize() const { return size_; }
    bool hasFile() const { return data_ != nullptr; }

    // Probe hooks for --touch-panels-check; safe without a digitizer.
    int scrollRowForTest() const { return scrollRow_; }
    void dispatchTouchForTest(const TouchPoint *points, size_t count, long long nowMs);

private:
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);
    void ensureFonts();
    void destroyFonts();
    int S(int value) const { return MulDiv(value, dpi_, 96); }
    int headerHeight() const { return S(30); }
    int rowHeight() const;
    int visibleRows() const;
    int totalRows() const;
    void clampScroll();
    void touchEvent(const TouchEvent &event);
    void touchPan(int dx, int dy);
    void touchClickAt(int x, int y);
    void updateColumns(int clientWidth);
    void paint(HDC dc);
    void scrollThumb(HDC dc, const RECT &client);
    RECT thumbRect(const RECT &client) const;

    HWND owner_ = nullptr;
    HWND window_ = nullptr;
    Theme theme_{};
    int dpi_ = 96;
    HFONT font_ = nullptr;
    HFONT headerFont_ = nullptr;

    HANDLE file_ = nullptr;
    HANDLE mapping_ = nullptr;
    const unsigned char *data_ = nullptr;
    uint64_t size_ = 0;
    std::wstring path_;

    int scrollRow_ = 0;
    TouchWindow touch_;
    int touchPanCarry_ = 0;
    int bytesPerRow_ = 16;
    bool dragging_ = false;
    int dragOffset_ = 0;
    bool failed_ = false;
};

}  // namespace nc
