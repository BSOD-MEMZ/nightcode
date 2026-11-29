// NightCode - inline Copilot chat shell.
//
// A small owned popup anchored at the caret, like VS Code's Ctrl+I inline chat:
// header, response area and composer. It is deliberately backend-free for now;
// sending appends a mock reply so the interaction can be evaluated before a model
// endpoint is wired in.
#pragma once

#include <windows.h>

#include <string>

#include "theme.hpp"

namespace nc {

class InlineChat {
public:
    bool create(HWND owner, HWND editor, const std::wstring &assetDir);
    void setEditor(HWND editor) { editor_ = editor; }
    void setTheme(const Theme &theme);
    void showAt(int screenX, int screenY);
    void hide();
    bool visible() const;
    HWND hwnd() const { return window_; }

private:
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK editProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);

    void ensureFonts();
    void destroyFonts();
    int S(int value) const { return MulDiv(value, dpi_, 96); }
    void layout();
    void paint(HDC dc);
    void send();
    void close();
    void showPlaceholder();
    void clearPlaceholder();
    bool hasInput() const;

    HWND owner_ = nullptr;
    HWND editor_ = nullptr;
    HWND window_ = nullptr;
    HWND input_ = nullptr;
    std::wstring assetDir_;
    Theme theme_{};
    std::wstring response_;
    bool thinking_ = false;
    bool placeholder_ = false;
    int dpi_ = 96;
    int hover_ = -1;  // 0 close, 1 send
    HFONT uiFont_ = nullptr;
    HFONT smallFont_ = nullptr;
    HBRUSH inputBrush_ = nullptr;
    WNDPROC oldEditProc_ = nullptr;
    HDC memDC_ = nullptr;
    HBITMAP memBitmap_ = nullptr;
    HGDIOBJ memOld_ = nullptr;
    int memWidth_ = 0;
    int memHeight_ = 0;
    RECT header_{};
    RECT responseRect_{};
    RECT editRect_{};
    RECT sendRect_{};
    RECT closeRect_{};
};

}  // namespace nc
