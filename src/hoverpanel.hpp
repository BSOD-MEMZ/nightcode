// NightCode - editor hover widget (VS Code's "Quick Info").
//
// VS Code renders `textDocument/hover` results as a borderless tooltip next to the
// cursor: 1 px editorHoverWidget.border, 3 px radius, editorHoverWidget.background
// (both from dark_plus), markdown content with code blocks. It is NOT a child of
// the editor: per AGENTS.md every overlay over Scintilla must be an owned popup, or
// the D2D DC render target paints over it.
//
// The content is laid out by nc::layoutChatMarkdown, the same GDI markdown pass the
// chat sidebar and Markdown preview use, so headings, lists, inline code and fenced
// code render the way they already do elsewhere in the app.
#pragma once

#include <windows.h>

#include <string>
#include <vector>

#include "chatmarkdown.hpp"
#include "theme.hpp"

namespace nc {

class HoverPanel {
public:
    HoverPanel() = default;
    ~HoverPanel();

    bool create(HWND owner);
    void setTheme(const Theme &theme);
    void setDpi(int dpi);
    bool visible() const { return visible_; }
    HWND hwnd() const { return window_; }

    // `anchor` is the caret/word rectangle in screen coordinates; the widget is
    // placed just below it (or above when there is no room). `markdown` is the
    // hover text; `codeFont` selects the monospace face used for fenced blocks.
    void show(const RECT &anchor, const std::wstring &markdown);
    // Source Control Graph history-item hover (scmHistoryViewPane.ts
    // setupDelayedHover, HoverPosition.RIGHT): placed beside the commit row
    // rather than under a word, clamped to the monitor.
    void showHistoryItem(const RECT &rowScreen, const std::wstring &markdown);
    // Completion documentation side panel (suggestWidgetDetails.ts:46): fixed
    // 330 DIP width, placed east/west/south of the suggest list, clamped to the
    // monitor. Shares the hover widget's GDI markdown renderer.
    void showSuggestionDocs(const RECT &listScreen, const std::wstring &markdown);
    void hide();

    // The rectangle the widget occupies, in screen coordinates.
    RECT bounds() const { return bounds_; }

    // Wheel scrolling when the content is taller than the widget.
    void scrollBy(int lines);

private:
    void ensureFonts();
    void destroyFonts();
    void layout(int fixedWidth = 0);
    void present(int left, int top);
    void paint(HDC dc);
    int contentHeight();

    static LRESULT CALLBACK windowProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT msg, WPARAM wParam, LPARAM lParam);

    HWND owner_ = nullptr;
    HWND window_ = nullptr;
    Theme theme_{};
    int dpi_ = 96;

    std::wstring markdown_;
    ChatFontSet fonts_{};
    ChatMarkdownStyle style_{};

    RECT bounds_{};
    int width_ = 0;
    int height_ = 0;
    int contentHeight_ = 0;
    int scroll_ = 0;
    bool visible_ = false;

    HDC memDc_ = nullptr;
    HBITMAP memBitmap_ = nullptr;
    HGDIOBJ memOld_ = nullptr;
};

}  // namespace nc
