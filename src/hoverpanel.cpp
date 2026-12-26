#include "hoverpanel.hpp"

#include <windowsx.h>

#include <algorithm>

#include "i18n.hpp"

namespace nc {
namespace {

// VS Code 1.104.0, src/vs/editor/contrib/hover/browser/hover.css:
//   .monaco-hover { border: 1px solid editorHoverWidget.border;
//                   border-radius: 3px;
//                   color: editorHoverWidget.foreground;
//                   background-color: editorHoverWidget.background }
// The three colours resolve to editorWidget.* in editorColors.ts
// (editorHoverWidget.background = editorWidgetBackground = #252526,
//  editorHoverWidget.border = editorWidgetBorder = #454545,
//  editorHoverWidget.foreground = foreground = #CCCCCC).
// The widget is a borderless popup: 3 px radius, no title bar, no shadow ring.
constexpr int kRadius = 3;
constexpr int kPaddingX = 8;
constexpr int kPaddingY = 4;
// editor.hover.maxWidth defaults to 0 ("no limit"), but the hover is clamped to the
// editor width in practice; a hard 500 DIP cap keeps a long docstring readable
// without a window-wide tooltip.
constexpr int kMaxWidth = 500;
constexpr int kMaxHeight = 340;
constexpr int kGap = 6;  // between the word and the widget

COLORREF toColor(const Rgba &c) { return RGB(c.r, c.g, c.b); }

HBRUSH solidBrush(const Rgba &c) { return CreateSolidBrush(toColor(c)); }

}  // namespace

HoverPanel::~HoverPanel() {
    destroyFonts();
    if (memDc_) {
        if (memOld_) SelectObject(memDc_, memOld_);
        DeleteDC(memDc_);
    }
    if (memBitmap_) DeleteObject(memBitmap_);
}

bool HoverPanel::create(HWND owner) {
    owner_ = owner;
    if (window_) return true;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DROPSHADOW;
        wc.lpfnWndProc = windowProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"NC_HoverPanel";
        RegisterClassExW(&wc);
        registered = true;
    }

    // WS_EX_NOACTIVATE keeps editor focus while the widget is up, which is how
    // VS Code behaves: moving the mouse over the hover does not steal the caret.
    window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
                              L"NC_HoverPanel", L"", WS_POPUP, 0, 0, 10, 10, owner,
                              nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!window_) return false;
    SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    HRGN region = CreateRoundRectRgn(0, 0, 10, 10, MulDiv(kRadius, dpi_, 96) * 2,
                                     MulDiv(kRadius, dpi_, 96) * 2);
    SetWindowRgn(window_, region, FALSE);
    ensureFonts();
    return true;
}

void HoverPanel::setTheme(const Theme &theme) {
    theme_ = theme;
    ensureFonts();
    if (visible_ && window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void HoverPanel::setDpi(int dpi) {
    if (dpi <= 0) return;
    dpi_ = dpi;
    ensureFonts();
    if (visible_ && window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void HoverPanel::destroyFonts() {
    for (HFONT *font : {&fonts_.body, &fonts_.bold, &fonts_.italic, &fonts_.boldItalic,
                        &fonts_.h1, &fonts_.h2, &fonts_.h3, &fonts_.code, &fonts_.small}) {
        if (*font) {
            DeleteObject(*font);
            *font = nullptr;
        }
    }
}

void HoverPanel::ensureFonts() {
    destroyFonts();
    const int scale = dpi_;
    const wchar_t *family = uiFontFamily();
    auto make = [scale, family](int sizePx, int weight, bool italic, const wchar_t *face) {
        return CreateFontW(-MulDiv(sizePx, scale, 96), 0, 0, 0, weight, italic ? TRUE : FALSE,
                           FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, face ? face : family);
    };
    // The hover body is 13 px like VS Code's default UI font; code blocks drop to
    // 12 px so a signature line does not wrap the tooltip.
    fonts_.body = make(13, FW_NORMAL, false, nullptr);
    fonts_.bold = make(13, FW_SEMIBOLD, false, nullptr);
    fonts_.italic = make(13, FW_NORMAL, true, nullptr);
    fonts_.boldItalic = make(13, FW_SEMIBOLD, true, nullptr);
    fonts_.h1 = make(15, FW_SEMIBOLD, false, nullptr);
    fonts_.h2 = make(14, FW_SEMIBOLD, false, nullptr);
    fonts_.h3 = make(13, FW_SEMIBOLD, false, nullptr);
    fonts_.code = make(12, FW_NORMAL, false, L"Consolas");
    fonts_.small = make(11, FW_NORMAL, false, nullptr);
    fonts_.bodyLine = MulDiv(19, scale, 96);
    fonts_.codeLine = MulDiv(17, scale, 96);
    fonts_.bodySize = MulDiv(13, scale, 96);
    fonts_.smallSize = MulDiv(11, scale, 96);
    fonts_.h1Size = MulDiv(15, scale, 96);
    fonts_.h2Size = MulDiv(14, scale, 96);
    fonts_.h3Size = MulDiv(13, scale, 96);
    fonts_.spaceWidth = MulDiv(4, scale, 96);

    style_ = ChatMarkdownStyle{};
    style_.text = toColor(theme_.editorForeground);
    style_.muted = toColor(theme_.descriptionForeground);
    style_.link = toColor(theme_.textLinkForeground);
    style_.codeText = toColor(theme_.textPreformatForeground);
    // textCodeBlock.background; VS Code paints fenced code on it inside a hover.
    style_.codeBackground = toColor(theme_.editorBackground);
    style_.codeBorder = toColor(theme_.widgetBorder);
    style_.blockBorder = toColor(theme_.widgetBorder);
    style_.quoteBackground = toColor(theme_.editorBackground);
    style_.quoteBorder = toColor(theme_.widgetBorder);
    style_.toolbarBackground = toColor(theme_.editorBackground);
    style_.toolbarForeground = toColor(theme_.iconForeground);
    style_.toolbarBorder = toColor(theme_.widgetBorder);
    for (int role = 0; role < static_cast<int>(TokenRole::Count); ++role) {
        style_.token[role] = toColor(theme_.token(static_cast<TokenRole>(role)).foreground);
    }
    style_.codeBlockRadius = MulDiv(3, scale, 96);
    style_.codeBlockPadding = MulDiv(6, scale, 96);
    // A hover never shows the code-block copy toolbar or heading rules.
    style_.codeBlockToolbarHeight = 0;
    style_.codeBlockToolbarTop = 0;
    style_.headingRules = false;
}

int HoverPanel::contentHeight() {
    if (markdown_.empty() || !window_) return 0;
    HDC dc = GetDC(window_);
    const int width = std::max<int>(1, width_ - 2 * MulDiv(kPaddingX, dpi_, 96));
    const ChatMarkdownResult measured =
        layoutChatMarkdown(dc, markdown_, width, fonts_, style_, dpi_, false, 0, 0);
    ReleaseDC(window_, dc);
    return measured.height;
}

void HoverPanel::layout(int fixedWidth) {
    if (!window_) return;
    const int paddingX = MulDiv(kPaddingX, dpi_, 96);
    const int paddingY = MulDiv(kPaddingY, dpi_, 96);

    if (fixedWidth > 0) {
        width_ = fixedWidth;
    } else {
        HDC dc = GetDC(window_);
        SIZE measured{};
        // Measure on one line first so a short signature gets a short tooltip instead
        // of a 500 px wide box.
        HGDIOBJ old = SelectObject(dc, fonts_.body);
        GetTextExtentPoint32W(dc, markdown_.c_str(), static_cast<int>(markdown_.size()),
                              &measured);
        SelectObject(dc, old);
        ReleaseDC(window_, dc);

        const int maxWidth = MulDiv(kMaxWidth, dpi_, 96);
        const int natural =
            std::min<int>(maxWidth, measured.cx + 2 * paddingX + MulDiv(8, dpi_, 96));
        width_ = std::max<int>(MulDiv(120, dpi_, 96), natural);
    }

    contentHeight_ = contentHeight();
    const int maxHeight = MulDiv(kMaxHeight, dpi_, 96);
    const int chrome = 2 * paddingY + 2;
    height_ = std::min<int>(maxHeight, contentHeight_ + chrome);
}

void HoverPanel::show(const RECT &anchor, const std::wstring &markdown) {
    if (!window_ && !create(owner_)) return;
    markdown_ = markdown;
    scroll_ = 0;
    layout();

    // Below the word by default; above when it would run off the monitor. Same
    // placement rule as VS Code's hover, which flips at the viewport edge.
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &monitor);
    const int paddingY = MulDiv(kPaddingY, dpi_, 96);
    int left = anchor.left;
    int top = anchor.bottom + MulDiv(kGap, dpi_, 96);
    if (top + height_ + 1 > static_cast<int>(monitor.rcWork.bottom)) {
        top = anchor.top - MulDiv(kGap, dpi_, 96) - height_ - 1;
    }
    if (top < static_cast<int>(monitor.rcWork.top)) top = static_cast<int>(monitor.rcWork.top);
    if (left + width_ + 1 > static_cast<int>(monitor.rcWork.right)) {
        left = static_cast<int>(monitor.rcWork.right) - width_ - 1;
    }
    if (left < static_cast<int>(monitor.rcWork.left)) left = static_cast<int>(monitor.rcWork.left);
    (void)paddingY;

    present(left, top);
}

// The shared show step: place the popup at a screen position, clip it to the
// 3 px rounded region and paint it now so the first frame is not blank.
void HoverPanel::present(int left, int top) {
    bounds_ = RECT{left, top, left + width_ + 1, top + height_ + 1};
    SetWindowPos(window_, HWND_TOPMOST, bounds_.left, bounds_.top, bounds_.right - bounds_.left,
                 bounds_.bottom - bounds_.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    HRGN region = CreateRoundRectRgn(0, 0, bounds_.right - bounds_.left + 1,
                                     bounds_.bottom - bounds_.top + 1,
                                     MulDiv(kRadius, dpi_, 96) * 2,
                                     MulDiv(kRadius, dpi_, 96) * 2);
    SetWindowRgn(window_, region, TRUE);
    visible_ = true;
    InvalidateRect(window_, nullptr, TRUE);
    UpdateWindow(window_);
}

void HoverPanel::showHistoryItem(const RECT &rowScreen, const std::wstring &markdown) {
    if (!window_ && !create(owner_)) return;
    markdown_ = markdown;
    scroll_ = 0;
    layout();

    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromRect(&rowScreen, MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT work = monitor.rcWork;
    const int gap = MulDiv(kGap, dpi_, 96);
    // HoverPosition.RIGHT: beside the row, top-aligned with it. Flip to the
    // left (then clamp) when the row is near the right edge of the monitor.
    int left = rowScreen.right + gap;
    int top = rowScreen.top;
    if (left + width_ + 1 > work.right) left = rowScreen.left - gap - width_ - 1;
    if (left < work.left) left = work.left;
    if (top + height_ + 1 > work.bottom) top = work.bottom - height_ - 1;
    if (top < work.top) top = work.top;
    if (left + width_ + 1 > work.right) left = work.right - width_ - 1;
    if (left < work.left) left = work.left;
    present(left, top);
}

void HoverPanel::showSuggestionDocs(const RECT &listScreen, const std::wstring &markdown) {
    if (!window_ && !create(owner_)) return;
    markdown_ = markdown;
    scroll_ = 0;
    // suggestWidgetDetails.ts:46: the details pane starts at 330 px wide.
    layout(MulDiv(330, dpi_, 96));

    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromRect(&listScreen, MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT work = monitor.rcWork;
    int left = listScreen.right;
    int top = listScreen.top;
    if (left + width_ + 1 > work.right) {
        // West, then south; the fitting rule paints the least-bad option rather
        // than running off the monitor.
        left = listScreen.left - width_ - 1;
        if (left < work.left) {
            left = listScreen.left;
            top = listScreen.bottom + 1;
        }
    }
    if (top + height_ + 1 > work.bottom) top = work.bottom - height_ - 1;
    if (top < work.top) top = work.top;
    if (left < work.left) left = work.left;
    if (left + width_ + 1 > work.right) left = work.right - width_ - 1;

    present(left, top);
}

void HoverPanel::hide() {
    if (!visible_) return;
    visible_ = false;
    if (window_) ShowWindow(window_, SW_HIDE);
}

void HoverPanel::scrollBy(int lines) {
    if (!visible_ || contentHeight_ <= height_) return;
    const int paddingY = MulDiv(kPaddingY, dpi_, 96);
    const int viewport = height_ - 2 * paddingY - 2;
    const int maximum = std::max(0, contentHeight_ - viewport);
    scroll_ = std::max(0, std::min(maximum, scroll_ + lines * fonts_.bodyLine));
    InvalidateRect(window_, nullptr, TRUE);
}

void HoverPanel::paint(HDC dc) {
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    if (width <= 0 || height <= 0) return;

    HBRUSH background = solidBrush(theme_.widgetBackground);
    FillRect(dc, &client, background);
    DeleteObject(background);

    SetBkMode(dc, TRANSPARENT);
    const int paddingX = MulDiv(kPaddingX, dpi_, 96);
    const int paddingY = MulDiv(kPaddingY, dpi_, 96);
    if (!markdown_.empty()) {
        layoutChatMarkdown(dc, markdown_, std::max<int>(1, width - 2 * paddingX), fonts_, style_,
                           dpi_, true, paddingX, paddingY - scroll_, -1);
    }

    // 1 px editorHoverWidget.border, stroked as a rounded rect so the corners match
    // the window region.
    HPEN border = CreatePen(PS_SOLID, 1, toColor(theme_.widgetBorder));
    HGDIOBJ oldPen = SelectObject(dc, border);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, 0, 0, width, height, MulDiv(kRadius, dpi_, 96) * 2,
              MulDiv(kRadius, dpi_, 96) * 2);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(border);
}

LRESULT CALLBACK HoverPanel::windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto *self = reinterpret_cast<HoverPanel *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

LRESULT HoverPanel::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(window_, &ps);
            paint(dc);
            EndPaint(window_, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEWHEEL: {
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            scrollBy(delta > 0 ? -3 : 3);
            return 0;
        }
        case WM_NCHITTEST:
            // Never take mouse input away from the editor: the widget only reacts to
            // the wheel, and clicking through keeps the caret where it was.
            return HTTRANSPARENT;
    }
    return DefWindowProcW(window_, msg, wParam, lParam);
}

}  // namespace nc
