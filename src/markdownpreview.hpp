// NightCode - read-only Markdown preview window.
//
// VS Code's preview is a webview.  NightCode bans WebView2, so the same
// Markdown subset used by the chat is laid out and painted with GDI in a child
// window.  The metrics come from extensions/markdown-language-features/media/
// markdown.css (14 px / 22 px body, 26 px horizontal padding, 1em top padding).
#pragma once

#include <windows.h>

#include <functional>
#include <string>

#include "chatmarkdown.hpp"
#include "theme.hpp"
#include "touchwin.hpp"

namespace nc {

class MarkdownPreview {
public:
    MarkdownPreview();
    ~MarkdownPreview();
    bool create(HWND owner, const std::wstring &assetDir);
    void setTheme(const Theme &theme);
    void setDpi(int dpi);
    void setBasePath(std::wstring path);
    void setText(std::wstring markdown, bool resetScroll);
    void show();
    void hide();
    bool visible() const;
    void reposition(const RECT &rect);
    void scrollToFraction(double fraction);
    void setScrollHandler(std::function<void(int, int)> handler);
    HWND hwnd() const { return window_; }

    // Probe hooks for --touch-panels-check; safe without a digitizer.
    int scrollForTest() const { return scroll_; }
    void dispatchTouchForTest(const TouchPoint *points, size_t count, long long nowMs);

private:
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);
    void ensureFonts();
    void destroyFonts();
    int S(int value) const { return MulDiv(value, dpi_, 96); }
    ChatFontSet fonts() const;
    ChatMarkdownStyle style() const;
    void layout();
    void paint(HDC dc);
    int maxScroll() const;
    void clampScroll();
    bool activateLinkAt(int x, int y);
    void touchEvent(const TouchEvent &event);
    void touchPan(int dx, int dy);

    HWND owner_ = nullptr;
    HWND window_ = nullptr;
    std::wstring assetDir_;
    std::wstring text_;
    std::wstring basePath_;
    Theme theme_{};
    int dpi_ = 96;
    int scroll_ = 0;
    int contentHeight_ = 0;
    TouchWindow touch_;
    ChatMarkdownCache *cache_ = nullptr;
    std::vector<ChatLinkHit> links_;
    int hoverLink_ = -1;
    std::function<void(int, int)> scrollHandler_;
    HFONT body_ = nullptr;
    HFONT bold_ = nullptr;
    HFONT italic_ = nullptr;
    HFONT h1_ = nullptr;
    HFONT h2_ = nullptr;
    HFONT h3_ = nullptr;
    HFONT code_ = nullptr;
    HFONT small_ = nullptr;
    HDC memDC_ = nullptr;
    HBITMAP memBitmap_ = nullptr;
    HGDIOBJ memOld_ = nullptr;
    int memWidth_ = 0;
    int memHeight_ = 0;
};

// Diagnostics for --preview-check: how many full document layouts vs. paints the
// preview has run. Paints should outnumber layouts once the cache is warm.
int markdownPreviewPaints();

}  // namespace nc
