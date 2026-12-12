// NightCode - chat markdown renderer.
//
// VS Code renders chat responses as Markdown (headings, paragraphs, lists,
// inline code, fenced code blocks with a floating copy toolbar). NightCode
// cannot use a webview, so this is a small GDI layout/paint pass that follows
// the metrics in themes/tokens.json (chat.css / codeBlockPart.css in the
// VS Code 1.104.0 tree).
#pragma once

#include <windows.h>

#include <string>
#include <vector>

#include "theme.hpp"

namespace nc {

struct ChatFontSet {
    HFONT body = nullptr;
    HFONT bold = nullptr;
    HFONT italic = nullptr;
    HFONT boldItalic = nullptr;
    HFONT h1 = nullptr;
    HFONT h2 = nullptr;
    HFONT h3 = nullptr;
    HFONT code = nullptr;
    HFONT small = nullptr;
    int bodyLine = 20;
    int codeLine = 18;
    int bodySize = 13;
    int smallSize = 11;
    int h1Size = 20;
    int h2Size = 16;
    int h3Size = 14;
    int spaceWidth = 4;
};

struct ChatMarkdownStyle {
    COLORREF text = RGB(212, 212, 212);
    COLORREF muted = RGB(156, 156, 156);
    COLORREF link = RGB(77, 170, 252);
    COLORREF codeText = RGB(215, 186, 125);
    COLORREF codeBackground = RGB(30, 30, 30);
    COLORREF codeBorder = RGB(60, 60, 60);
    COLORREF blockBorder = RGB(69, 69, 69);
    COLORREF quoteBackground = RGB(37, 37, 38);
    COLORREF quoteBorder = RGB(69, 69, 69);
    COLORREF toolbarBackground = RGB(30, 30, 30);
    COLORREF toolbarForeground = RGB(204, 204, 204);
    COLORREF toolbarBorder = RGB(69, 69, 69);
    std::wstring imageBasePath;
    // Syntax colours for fenced code, indexed by TokenRole. Filled from Theme by
    // the caller so this renderer stays independent of the theme model.
    COLORREF token[static_cast<int>(TokenRole::Count)]{};
    int codeBlockRadius = 4;
    int codeBlockPadding = 8;
    int codeBlockToolbarHeight = 26;
    int codeBlockToolbarTop = 15;
    bool headingRules = false;  // Markdown preview: h1/h2 bottom border
};

struct ChatCodeBlockHit {
    RECT block{};       // outer rectangle, in the coordinates passed to the call
    RECT copy{};        // copy button hit area
    std::wstring code;  // plain text, copied verbatim
    std::wstring language;
};

struct ChatLinkHit {
    RECT rect{};
    std::wstring url;
};

struct ChatMarkdownResult {
    int height = 0;
    int naturalWidth = 0;
    std::vector<ChatCodeBlockHit> codeBlocks;
    std::vector<ChatLinkHit> links;
};

// Lays out (and optionally paints) `markdown` inside `width` device pixels.
// When `paint` is false only geometry is computed; `x`/`y` are then treated as
// the document origin. `hoverCodeBlock` is an index into codeBlocks whose copy
// toolbar should be visible.
ChatMarkdownResult layoutChatMarkdown(HDC dc, const std::wstring &markdown, int width,
                                      const ChatFontSet &fonts, const ChatMarkdownStyle &style,
                                      int dpi, bool paint, int x, int y, int hoverCodeBlock = -1);

// Same, but reuses the measured document held in `cache` while the text, width,
// fonts and style stay the same, and skips blocks outside `[clipTop, clipBottom]`
// (device pixels in the same space as `y + block.y`). A Markdown preview
// holds one cache so scrolling does not re-parse the whole file per paint.
struct ChatMarkdownCache;
ChatMarkdownCache *createChatMarkdownCache();
void destroyChatMarkdownCache(ChatMarkdownCache *cache);
void resetChatMarkdownCache(ChatMarkdownCache *cache);

ChatMarkdownResult layoutChatMarkdownCached(HDC dc, ChatMarkdownCache *cache,
                                            const std::wstring &markdown, int width,
                                            const ChatFontSet &fonts,
                                            const ChatMarkdownStyle &style, int dpi, bool paint,
                                            int x, int y, int hoverCodeBlock, int clipTop,
                                            int clipBottom);

// Diagnostics: how many full document layouts and clipped paints have run. The
// preview should accumulate far fewer layouts than paints (cache hits).
int chatMarkdownLayouts();
// Exposed for tests: the block model produced by the parser.
struct ChatInlineRun {
    enum class Kind { Normal, Bold, Italic, BoldItalic, Code, Link, Muted, Formula };
    std::wstring text;
    Kind kind = Kind::Normal;
    std::wstring url;
};

struct ChatBlock {
    enum class Type { Paragraph, Heading, Bullet, Ordered, Quote, Code, Rule, Table, Image };
    Type type = Type::Paragraph;
    int level = 1;
    int indentLevel = 0;
    bool task = false;
    bool taskChecked = false;
    std::wstring language;
    std::wstring code;
    std::wstring imageSource;
    std::wstring imageAlt;
    std::vector<std::wstring> codeLines;
    std::vector<ChatInlineRun> runs;
    std::vector<std::vector<std::wstring>> table;
    std::vector<int> tableAlign;  // 0 left, 1 center, 2 right
    bool tableHeader = true;
};

std::vector<ChatBlock> parseChatMarkdown(const std::wstring &markdown);
std::vector<ChatInlineRun> parseChatInline(const std::wstring &text);

// Exposed for tests: the wrapped lines of every text block, in layout order.
// `width` is the line's measured advance, `indent` the block's left inset, and
// the text is the words joined as they are painted (a space where the layout
// inserted one). Code, rule and image blocks contribute no lines.
struct ChatWrappedLine {
    std::wstring text;
    int width = 0;
    int indent = 0;
    bool lastInBlock = false;  // the block's final line may be short by design
};
std::vector<ChatWrappedLine> chatMarkdownLines(HDC dc, const std::wstring &markdown, int width,
                                               const ChatFontSet &fonts,
                                               const ChatMarkdownStyle &style);

}  // namespace nc
