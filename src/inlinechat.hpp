// NightCode - inline Copilot chat.
//
// A VS Code 1.104-style inline chat zone: an owned popup anchored below the
// caret, spanning the editor text area (line-number margin excluded), with a
// rounded composer on top, the response below it, and a status row holding
// Accept / Discard. Metrics come from inlineChat.css, chat.css and
// chatInputPart.ts; the response uses the shared chat markdown renderer.
#pragma once

#include <windows.h>

#include <functional>
#include <string>

#include "ai.hpp"
#include "chatmarkdown.hpp"
#include "theme.hpp"

namespace nc {

class InlineChat {
public:
    bool create(HWND owner, HWND editor, const std::wstring &assetDir);
    void setEditor(HWND editor) { editor_ = editor; }
    void setTheme(const Theme &theme);
    void setDpi(int dpi);
    void setAiHost(AiHost *host) { host_ = host; }
    void showAt(int screenX, int screenY, int width);
    void showDemoConversation();
    void ask(const std::wstring &prompt);
    bool applyResponse();
    void setDoneHandler(std::function<void()> handler) { doneHandler_ = std::move(handler); }
    std::wstring diagnostics() const;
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
    ChatFontSet fonts() const;
    ChatMarkdownStyle markdownStyle() const;

    void layout();
    int desiredHeight() const;
    void resizeToContent();
    void paint(HDC dc);
    void send();
    void close();
    void drainAi();
    void showPlaceholder();
    void clearPlaceholder();
    void paintPlaceholder(HWND edit);
    bool hasInput() const;
    std::wstring inputText() const;
    int inputLineCount(int width) const;
    int editorHeight() const;

    HWND owner_ = nullptr;
    HWND editor_ = nullptr;
    HWND window_ = nullptr;
    HWND input_ = nullptr;
    std::wstring assetDir_;
    Theme theme_{};
    std::wstring request_;
    std::wstring response_;
    bool thinking_ = false;
    bool placeholder_ = false;
    AiSession ai_;
    AiHost *host_ = nullptr;
    int dpi_ = 96;
    int hover_ = -1;  // 0 close, 1 send, 2 accept, 3 discard
    int anchorX_ = 0;
    int anchorY_ = 0;
    int width_ = 0;
    bool resizing_ = false;

    HFONT uiFont_ = nullptr;
    HFONT boldFont_ = nullptr;
    HFONT italicFont_ = nullptr;
    HFONT h1Font_ = nullptr;
    HFONT h2Font_ = nullptr;
    HFONT h3Font_ = nullptr;
    HFONT codeFont_ = nullptr;
    HFONT smallFont_ = nullptr;
    HBRUSH inputBrush_ = nullptr;
    WNDPROC oldEditProc_ = nullptr;

    HDC memDC_ = nullptr;
    HBITMAP memBitmap_ = nullptr;
    HGDIOBJ memOld_ = nullptr;
    int memWidth_ = 0;
    int memHeight_ = 0;

    RECT inputContainer_{};
    RECT editRect_{};
    RECT sendRect_{};
    RECT attachRect_{};
    RECT modelRect_{};
    RECT closeRect_{};
    RECT responseRect_{};
    RECT statusRect_{};
    RECT acceptRect_{};
    RECT discardRect_{};
    int responseScroll_ = 0;
    int responseMaxScroll_ = 0;
    std::function<void()> doneHandler_;
};

}  // namespace nc
