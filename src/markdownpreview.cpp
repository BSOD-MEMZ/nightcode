#include "markdownpreview.hpp"

#include <windowsx.h>
#include <shellapi.h>
#include <shlwapi.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "i18n.hpp"
#include "widgets.hpp"
#include "wincompat.hpp"

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NC_MarkdownPreview";

COLORREF toColor(const Rgba &c) { return RGB(c.r, c.g, c.b); }

TouchConfig touchConfigFor(const Theme &theme, int dpi) {
    TouchConfig config;
    config.holdDelayMs = theme.touchHoldDelay;
    config.tapSlop = MulDiv(theme.touchTapSlop, dpi > 0 ? dpi : 96, 96);
    config.tapCountWindowMs = theme.touchTapCountWindow;
    config.pinchStepPercent = theme.touchPinchStepPercent;
    return config;
}

COLORREF blend(const Rgba &foreground, const Rgba &background) {
    if (foreground.a >= 255) return toColor(foreground);
    if (foreground.a <= 0) return toColor(background);
    const int a = foreground.a;
    auto mix = [a](uint8_t f, uint8_t b) {
        return static_cast<uint8_t>((f * a + b * (255 - a) + 127) / 255);
    };
    Rgba out{mix(foreground.r, background.r), mix(foreground.g, background.g),
             mix(foreground.b, background.b), 255};
    return toColor(out);
}

void fillRounded(HDC dc, const RECT &rect, COLORREF colour, int radius) {
    if (rect.right <= rect.left || rect.bottom <= rect.top) return;
    HBRUSH brush = CreateSolidBrush(colour);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);
}

}  // namespace

namespace {
int g_previewPaints = 0;
}  // namespace

int markdownPreviewPaints() { return g_previewPaints; }

MarkdownPreview::MarkdownPreview() { cache_ = createChatMarkdownCache(); }

MarkdownPreview::~MarkdownPreview() {
    destroyChatMarkdownCache(cache_);
    cache_ = nullptr;
}

bool MarkdownPreview::create(HWND owner, const std::wstring &assetDir) {
    if (window_) return true;
    owner_ = owner;
    assetDir_ = assetDir;
    dpi_ = owner ? static_cast<int>(wincompat::dpiForWindow(owner)) : 96;
    if (dpi_ <= 0) dpi_ = 96;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = &MarkdownPreview::wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    window_ = CreateWindowExW(0, kClassName, L"", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                              0, 0, 0, 0, owner, nullptr, GetModuleHandleW(nullptr), this);
    if (!window_) return false;
    ensureFonts();
    TouchCallbacks touchCallbacks;
    touchCallbacks.pan = [this](int dx, int dy) { touchPan(dx, dy); };
    touchCallbacks.event = [this](const TouchEvent &event) { touchEvent(event); };
    touch_.attach(window_, std::move(touchCallbacks), touchConfigFor(theme_, dpi_));
    ShowWindow(window_, SW_HIDE);
    return true;
}

void MarkdownPreview::destroyFonts() {
    for (HFONT *font : {&body_, &bold_, &italic_, &h1_, &h2_, &h3_, &code_, &small_}) {
        if (*font) {
            DeleteObject(*font);
            *font = nullptr;
        }
    }
}

void MarkdownPreview::ensureFonts() {
    destroyFonts();
    const wchar_t *family = uiFontFamily();
    auto make = [this, family](int sizePx, int weight, bool italic, const wchar_t *face) {
        return CreateFontW(-MulDiv(sizePx, dpi_, 96), 0, 0, 0, weight, italic ? TRUE : FALSE,
                           FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, face ? face : family);
    };
    body_ = make(theme_.markdownPreviewFontSize, FW_NORMAL, false, nullptr);
    bold_ = make(theme_.markdownPreviewFontSize, FW_SEMIBOLD, false, nullptr);
    italic_ = make(theme_.markdownPreviewFontSize, FW_NORMAL, true, nullptr);
    h1_ = make(28, FW_SEMIBOLD, false, nullptr);
    h2_ = make(21, FW_SEMIBOLD, false, nullptr);
    h3_ = make(18, FW_SEMIBOLD, false, nullptr);
    code_ = make(13, FW_NORMAL, false, L"Consolas");
    small_ = make(12, FW_NORMAL, false, nullptr);
}

ChatFontSet MarkdownPreview::fonts() const {
    ChatFontSet set;
    set.body = body_;
    set.bold = bold_;
    set.italic = italic_;
    set.boldItalic = bold_;
    set.h1 = h1_;
    set.h2 = h2_;
    set.h3 = h3_;
    set.code = code_;
    set.small = small_;
    set.bodyLine = S(theme_.markdownPreviewLineHeight);
    set.codeLine = S(19);
    set.bodySize = S(theme_.markdownPreviewFontSize);
    set.smallSize = S(12);
    set.h1Size = S(28);
    set.h2Size = S(21);
    set.h3Size = S(18);
    set.spaceWidth = S(5);
    return set;
}

ChatMarkdownStyle MarkdownPreview::style() const {
    ChatMarkdownStyle out;
    out.text = toColor(theme_.editorForeground);
    out.muted = toColor(theme_.descriptionForeground);
    out.link = toColor(theme_.textLinkForeground);
    out.codeText = toColor(theme_.textPreformatForeground);
    out.codeBackground = toColor(theme_.editorBackground);
    out.codeBorder = toColor(theme_.widgetBorder);
    out.blockBorder = toColor(theme_.widgetBorder);
    out.quoteBackground = toColor(theme_.widgetBackground);
    out.quoteBorder = toColor(theme_.widgetBorder);
    out.toolbarBackground = toColor(theme_.editorBackground);
    out.toolbarForeground = toColor(theme_.iconForeground);
    out.toolbarBorder = toColor(theme_.widgetBorder);
    for (int role = 0; role < static_cast<int>(TokenRole::Count); ++role) {
        out.token[role] = toColor(theme_.token(static_cast<TokenRole>(role)).foreground);
    }
    out.codeBlockRadius = S(3);
    out.codeBlockPadding = S(16);
    out.codeBlockToolbarHeight = S(26);
    out.codeBlockToolbarTop = S(15);
    out.headingRules = true;
    out.imageBasePath = basePath_;
    return out;
}

void MarkdownPreview::setTheme(const Theme &theme) {
    theme_ = theme;
    touch_.setConfig(touchConfigFor(theme_, dpi_));
    ensureFonts();
    if (window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void MarkdownPreview::setDpi(int dpi) {
    if (dpi <= 0 || dpi == dpi_) return;
    dpi_ = dpi;
    touch_.setConfig(touchConfigFor(theme_, dpi_));
    ensureFonts();
    if (window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void MarkdownPreview::setBasePath(std::wstring path) {
    basePath_ = std::move(path);
    if (window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void MarkdownPreview::scrollToFraction(double fraction) {
    fraction = std::clamp(fraction, 0.0, 1.0);
    scroll_ = static_cast<int>(fraction * maxScroll() + 0.5);
    clampScroll();
    InvalidateRect(window_, nullptr, FALSE);
}

void MarkdownPreview::setScrollHandler(std::function<void(int, int)> handler) {
    scrollHandler_ = std::move(handler);
}

void MarkdownPreview::setText(std::wstring markdown, bool resetScroll) {
    text_ = std::move(markdown);
    if (resetScroll) scroll_ = 0;
    if (window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void MarkdownPreview::show() {
    if (window_) ShowWindow(window_, SW_SHOW);
}

void MarkdownPreview::hide() {
    if (window_) ShowWindow(window_, SW_HIDE);
}

bool MarkdownPreview::visible() const { return window_ && IsWindowVisible(window_); }

void MarkdownPreview::reposition(const RECT &rect) {
    if (!window_) return;
    SetWindowPos(window_, nullptr, rect.left, rect.top, rect.right - rect.left,
                 rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE);
    layout();
}

int MarkdownPreview::maxScroll() const {
    RECT client{};
    if (!window_) return 0;
    GetClientRect(window_, &client);
    return std::max<int>(0, contentHeight_ - client.bottom);
}

void MarkdownPreview::clampScroll() {
    scroll_ = std::max(0, std::min(scroll_, maxScroll()));
}

void MarkdownPreview::dispatchTouchForTest(const TouchPoint *points, size_t count,
                                           long long nowMs) {
    touch_.dispatch(points, count, nowMs);
}

void MarkdownPreview::touchEvent(const TouchEvent &event) {
    if (event.type == TouchEventType::Tap) activateLinkAt(event.x, event.y);
    // Hold/context and pinch are no-ops in the preview.
}

void MarkdownPreview::touchPan(int, int dy) {
    if (dy == 0) return;
    scroll_ = std::clamp(scroll_ - dy, 0, maxScroll());
    if (scrollHandler_) scrollHandler_(scroll_, maxScroll());
    if (window_) InvalidateRect(window_, nullptr, FALSE);
}

bool MarkdownPreview::activateLinkAt(int x, int y) {
    POINT point{x, y + scroll_};
    for (const ChatLinkHit &link : links_) {
        if (!PtInRect(&link.rect, point) || link.url.empty()) continue;
        std::wstring target = link.url;
        if (target.find(L"://") == std::wstring::npos &&
            target.rfind(L"mailto:", 0) != 0 && target[0] != L'#') {
            wchar_t combined[MAX_PATH]{};
            PathCombineW(combined, basePath_.c_str(), target.c_str());
            target = combined;
        }
        ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return true;
    }
    return false;
}

void MarkdownPreview::layout() {
    if (!window_) return;
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right - 2 * S(theme_.markdownPreviewPaddingX);
    HDC dc = GetDC(window_);
    const int padding = S(theme_.markdownPreviewPaddingTop);
    if (text_.empty()) {
        contentHeight_ = 0;
        links_.clear();
    } else {
        ChatMarkdownResult measured = layoutChatMarkdownCached(
            dc, cache_, text_, std::max<int>(1, width), fonts(), style(), dpi_, false, 0, 0, -1,
            0, 0);
        contentHeight_ = measured.height + 2 * padding;
        links_ = std::move(measured.links);
        for (auto &link : links_) {
            link.rect.left += S(theme_.markdownPreviewPaddingX);
            link.rect.right += S(theme_.markdownPreviewPaddingX);
            link.rect.top += padding;
            link.rect.bottom += padding;
        }
    }
    ReleaseDC(window_, dc);
    clampScroll();
}

void MarkdownPreview::paint(HDC dc) {
    ++g_previewPaints;
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    if (width <= 0 || height <= 0) return;

    HDC target = dc;
    if (!memDC_ || memWidth_ != width || memHeight_ != height) {
        if (memDC_) {
            if (memOld_) SelectObject(memDC_, memOld_);
            DeleteDC(memDC_);
            memDC_ = nullptr;
        }
        if (memBitmap_) {
            DeleteObject(memBitmap_);
            memBitmap_ = nullptr;
        }
        memDC_ = CreateCompatibleDC(dc);
        if (memDC_) {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = width;
            info.bmiHeader.biHeight = -height;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void *bits = nullptr;
            memBitmap_ = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (memBitmap_) {
                memOld_ = SelectObject(memDC_, memBitmap_);
                memWidth_ = width;
                memHeight_ = height;
                target = memDC_;
            }
        }
    } else {
        target = memDC_;
    }

    HBRUSH background = CreateSolidBrush(toColor(theme_.editorBackground));
    FillRect(target, &client, background);
    DeleteObject(background);

    const int paddingX = S(theme_.markdownPreviewPaddingX);
    const int paddingTop = S(theme_.markdownPreviewPaddingTop);
    if (!text_.empty()) {
        // Only the visible band is drawn; the laid-out document is cached, so a
        // scroll step is a blit of the neighbouring blocks instead of a full
        // re-parse and re-measure of the file. NIGHTCODE_NO_MD_CACHE=1 restores
        // the old behaviour so the difference can be measured.
        const int originY = paddingTop - scroll_;
        if (std::getenv("NIGHTCODE_NO_MD_CACHE")) {
            layoutChatMarkdown(target, text_, std::max<int>(1, width - 2 * paddingX), fonts(),
                               style(), dpi_, true, paddingX, originY, -1);
        } else {
            layoutChatMarkdownCached(target, cache_, text_, std::max<int>(1, width - 2 * paddingX),
                                     fonts(), style(), dpi_, true, paddingX, originY, -1,
                                     scroll_ - paddingTop, scroll_ - paddingTop + height);
        }
    }

    if (contentHeight_ > height) {
        const int trackRight = width - S(2);
        const int trackLeft = trackRight - S(12);
        const int trackTop = S(2);
        const int trackBottom = height - S(2);
        const int trackHeight = std::max<int>(1, trackBottom - trackTop);
        int thumb = std::max<int>(S(24), trackHeight * height / std::max(1, contentHeight_));
        thumb = std::min(thumb, trackHeight);
        const int thumbTop = trackTop + (trackHeight - thumb) * scroll_ /
                                              std::max(1, maxScroll());
        RECT thumbRect{trackLeft + S(1), thumbTop, trackRight - S(1), thumbTop + thumb};
        // Shared VS Code scrollbar thumb (square corners, scrollbarSlider.*).
        nc::widget::paintScrollbarThumb(target, thumbRect, nc::widget::ScrollbarState::Normal,
                                        theme_.editorBackground, theme_, dpi_);
    }

    if (target != dc) BitBlt(dc, 0, 0, width, height, target, 0, 0, SRCCOPY);
}

LRESULT CALLBACK MarkdownPreview::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto *self = reinterpret_cast<MarkdownPreview *>(
            reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->window_ = hwnd;
        return TRUE;
    }
    auto *self = reinterpret_cast<MarkdownPreview *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

LRESULT MarkdownPreview::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (isTouchMouseMessage(msg) && isTouchPromotedMouseInput()) return 0;
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(window_, &ps);
            paint(dc);
            EndPaint(window_, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            layout();
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_TOUCH:
            touch_.handleTouchMessage(wParam, lParam);
            return 0;
        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
        case WM_POINTERCAPTURECHANGED:
            touch_.handlePointerMessage(msg, wParam, lParam);
            return 0;
        case WM_TIMER:
            if (wParam == kTouchInertiaTimerId) {
                touch_.tickInertia(static_cast<long long>(GetTickCount64()));
                return 0;
            }
            break;
        case WM_MOUSEWHEEL:
            scroll_ = std::max(0, scroll_ - (GET_WHEEL_DELTA_WPARAM(wParam) / WHEEL_DELTA) * S(56));
            clampScroll();
            if (scrollHandler_) scrollHandler_(scroll_, maxScroll());
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_MOUSEMOVE: {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            point.y += scroll_;
            int hover = -1;
            for (size_t i = 0; i < links_.size(); ++i) {
                if (PtInRect(&links_[i].rect, point)) {
                    hover = static_cast<int>(i);
                    break;
                }
            }
            if (hover != hoverLink_) {
                hoverLink_ = hover;
                InvalidateRect(window_, nullptr, FALSE);
            }
            SetCursor(LoadCursorW(nullptr, hover >= 0 ? IDC_HAND : IDC_ARROW));
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, hoverLink_ >= 0 ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN: {
            if (activateLinkAt(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam))) return 0;
            break;
        }
        case WM_DESTROY:
            touch_.detach();
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window_, msg, wParam, lParam);
}

}  // namespace nc
