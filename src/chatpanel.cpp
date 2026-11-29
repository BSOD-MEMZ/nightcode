#include "chatpanel.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cwchar>

#include "i18n.hpp"
#include "icons.hpp"

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NC_ChatPanel";
constexpr int kIdInput = 2001;
constexpr int kIdReply = 1;
constexpr int kEmSetCueBanner = 0x1501;

COLORREF toColor(const Rgba &c) { return RGB(c.r, c.g, c.b); }

Rgba blendOver(Rgba foreground, Rgba background) {
    const int alpha = foreground.a;
    if (alpha >= 255) return foreground;
    auto mix = [alpha](uint8_t f, uint8_t b) {
        return static_cast<uint8_t>((f * alpha + b * (255 - alpha) + 127) / 255);
    };
    return Rgba{mix(foreground.r, background.r), mix(foreground.g, background.g),
                mix(foreground.b, background.b), 255};
}

void fillRounded(HDC dc, const RECT &rect, COLORREF colour, int radius) {
    HBRUSH brush = CreateSolidBrush(colour);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);
}

void frameRect(HDC dc, const RECT &rect, COLORREF colour) {
    HPEN pen = CreatePen(PS_SOLID, 1, colour);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, rect.left, rect.top, rect.right, rect.bottom);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

}  // namespace

bool ChatPanel::create(HWND owner, const std::wstring &assetDir) {
    if (window_) return true;
    owner_ = owner;
    assetDir_ = assetDir;
    dpi_ = owner ? static_cast<int>(GetDpiForWindow(owner)) : 96;
    if (dpi_ <= 0) dpi_ = 96;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = &ChatPanel::wndProc;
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

    input_ = CreateWindowExW(0, L"EDIT", L"",
                             WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_LEFT,
                             0, 0, 10, 10, window_,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdInput)),
                             GetModuleHandleW(nullptr), nullptr);
    if (input_) {
        SendMessageW(input_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
        SendMessageW(input_, EM_SETLIMITTEXT, 8192, 0);
        SendMessageW(input_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(S(6), S(6)));
        SendMessageW(input_, kEmSetCueBanner, TRUE,
                     reinterpret_cast<LPARAM>(T(Str::AskCopilot)));
        SetWindowLongPtrW(input_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        oldEditProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
            input_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&ChatPanel::editProc)));
        showPlaceholder();
    }
    ShowWindow(window_, SW_HIDE);
    return true;
}

void ChatPanel::destroyFonts() {
    for (HFONT *font : {&uiFont_, &smallFont_}) {
        if (*font) {
            DeleteObject(*font);
            *font = nullptr;
        }
    }
}

void ChatPanel::ensureFonts() {
    destroyFonts();
    const wchar_t *family = isChinese() ? L"Microsoft YaHei UI" : L"Segoe UI";
    auto make = [this, family](int sizePx, int weight) {
        return CreateFontW(-MulDiv(sizePx, dpi_, 96), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family);
    };
    uiFont_ = make(13, FW_NORMAL);
    smallFont_ = make(11, FW_NORMAL);
}

void ChatPanel::setTheme(const Theme &theme) {
    theme_ = theme;
    ensureFonts();
    if (input_) SendMessageW(input_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
    if (inputBrush_) {
        DeleteObject(inputBrush_);
        inputBrush_ = nullptr;
    }
    if (window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void ChatPanel::setEditorContext(const std::wstring &fileName) {
    if (editorContext_ == fileName) return;
    editorContext_ = fileName;
    if (window_ && visible()) InvalidateRect(window_, nullptr, FALSE);
}

bool ChatPanel::visible() const { return window_ && IsWindowVisible(window_); }

void ChatPanel::show() {
    if (!window_) return;
    if (messages_.empty()) addMessage(false, T(Str::ChatWelcome));
    ShowWindow(window_, SW_SHOW);
    layout();
    scrollToBottom();
    if (input_) SetFocus(input_);
    InvalidateRect(window_, nullptr, TRUE);
}

void ChatPanel::hide() {
    if (!window_) return;
    ShowWindow(window_, SW_HIDE);
    if (owner_) SetFocus(owner_);
}

void ChatPanel::toggle() {
    if (visible()) {
        hide();
    } else {
        show();
    }
}

void ChatPanel::reposition(const RECT &rect) {
    if (!window_) return;
    SetWindowPos(window_, nullptr, rect.left, rect.top, rect.right - rect.left,
                 rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE);
    layout();
}

void ChatPanel::layout() {
    if (!window_) return;
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    const int header = S(theme_.chatHeaderHeight);
    const int composer = S(theme_.chatInputHeight);
    const int padding = S(theme_.chatPadding);
    const int button = S(20);

    header_ = {0, 0, width, header};
    composer_ = {0, height - composer, width, height};
    list_ = {0, header, width, composer_.top};

    closeRect_ = {width - padding - button, (header - button) / 2, width - padding,
                  (header - button) / 2 + button};
    newRect_ = {closeRect_.left - S(4) - button, closeRect_.top,
                closeRect_.left - S(4), closeRect_.bottom};
    chipRect_ = {padding, composer_.top + S(8), width - padding, composer_.top + S(8) + S(18)};
    editRect_ = {padding, composer_.top + S(30), width - padding - S(30), composer_.bottom - S(8)};
    sendRect_ = {width - padding - S(24), composer_.bottom - S(30), width - padding,
                 composer_.bottom - S(6)};

    if (input_) {
        SetWindowPos(input_, nullptr, editRect_.left + 1, editRect_.top + 1,
                     (editRect_.right - editRect_.left) - 2,
                     (editRect_.bottom - editRect_.top) - 2,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

int ChatPanel::textHeight(HDC dc, HFONT font, const std::wstring &text, int width) const {
    if (text.empty()) return 0;
    HGDIOBJ old = SelectObject(dc, font);
    RECT rect{0, 0, std::max<int>(1, width), 0};
    DrawTextW(dc, text.c_str(), -1, &rect, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old);
    return rect.bottom;
}

int ChatPanel::contentHeight(HDC dc, int width) const {
    const int padding = S(theme_.chatPadding);
    const int gap = S(12);
    const int available = std::max<int>(1, width - padding * 2);
    int total = padding;
    for (const Message &message : messages_) {
        if (message.user) {
            const int textWidth = std::min<int>(available - S(16),
                                                static_cast<int>(available * 0.82));
            total += textHeight(dc, uiFont_, message.text, textWidth) + S(16) + gap;
        } else {
            total += S(18) + textHeight(dc, uiFont_, message.text, available) + gap;
        }
    }
    return total + padding;
}

int ChatPanel::maxScroll() const {
    if (!window_) return 0;
    HDC dc = GetDC(window_);
    const int content = contentHeight(dc, list_.right - list_.left);
    ReleaseDC(window_, dc);
    return std::max<int>(0, content - (list_.bottom - list_.top));
}

void ChatPanel::scrollToBottom() {
    scroll_ = maxScroll();
    if (window_) InvalidateRect(window_, &list_, FALSE);
}

void ChatPanel::addMessage(bool user, std::wstring text) {
    messages_.push_back(Message{user, std::move(text)});
    scrollToBottom();
    if (window_) InvalidateRect(window_, nullptr, FALSE);
}

void ChatPanel::showPlaceholder() {
    if (!input_ || GetWindowTextLengthW(input_) > 0) return;
    placeholder_ = true;
    SetWindowTextW(input_, T(Str::AskCopilot));
    SendMessageW(input_, EM_SETSEL, 0, 0);
    InvalidateRect(window_, &composer_, FALSE);
}

void ChatPanel::clearPlaceholder() {
    if (!placeholder_) return;
    placeholder_ = false;
    SetWindowTextW(input_, L"");
    InvalidateRect(window_, &composer_, FALSE);
}

bool ChatPanel::hasInput() const {
    return input_ && !placeholder_ && GetWindowTextLengthW(input_) > 0;
}

void ChatPanel::send() {
    if (!input_ || placeholder_) return;
    wchar_t buffer[4096]{};
    const int length = GetWindowTextW(input_, buffer, static_cast<int>(std::size(buffer)));
    std::wstring text(buffer, static_cast<size_t>(std::max(0, length)));
    const size_t first = text.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return;
    const size_t last = text.find_last_not_of(L" \t\r\n");
    text = text.substr(first, last - first + 1);
    addMessage(true, text);
    placeholder_ = false;
    SetWindowTextW(input_, L"");
    ++pendingReplies_;
    SetTimer(window_, kIdReply, 450, nullptr);
    SetFocus(input_);
    showPlaceholder();
}

void ChatPanel::clear() {
    messages_.clear();
    scroll_ = 0;
    pendingReplies_ = 0;
    KillTimer(window_, kIdReply);
    addMessage(false, T(Str::ChatWelcome));
    scroll_ = 0;
    if (input_ && GetWindowTextLengthW(input_) == 0) showPlaceholder();
    InvalidateRect(window_, nullptr, TRUE);
}

void ChatPanel::paint(HDC dc) {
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

    fillRounded(target, client, toColor(theme_.sideBarBackground), 0);
    HBRUSH background = CreateSolidBrush(toColor(theme_.sideBarBackground));
    FillRect(target, &client, background);
    DeleteObject(background);

    // Header.
    RECT header = header_;
    HBRUSH headerBrush = CreateSolidBrush(toColor(theme_.sideBarBackground));
    FillRect(target, &header, headerBrush);
    DeleteObject(headerBrush);
    RECT headerLine{0, header.bottom - 1, width, header.bottom};
    HBRUSH lineBrush = CreateSolidBrush(toColor(theme_.widgetBorder));
    FillRect(target, &headerLine, lineBrush);
    DeleteObject(lineBrush);

    RECT icon{header.left + S(12), header.top, header.left + S(12) + S(16), header.bottom};
    drawAssetIcon(target, assetDir_, "copilot", "muted", icon, 16, dpi_);
    SetBkMode(target, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(target, uiFont_);
    SetTextColor(target, toColor(theme_.editorForeground));
    RECT title{icon.right + S(6), header.top, header.right, header.bottom};
    DrawTextW(target, T(Str::CopilotChat), -1, &title,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    if (hover_ == 0) {
        fillRounded(target, newRect_,
                    toColor(blendOver(theme_.toolbarHoverBackground, theme_.sideBarBackground)),
                    S(4));
    }
    if (hover_ == 1) {
        fillRounded(target, closeRect_,
                    toColor(blendOver(theme_.toolbarHoverBackground, theme_.sideBarBackground)),
                    S(4));
    }
    drawAssetIcon(target, assetDir_, "plus", "muted", newRect_, 16, dpi_);
    drawAssetIcon(target, assetDir_, "close", "muted", closeRect_, 16, dpi_);

    // Message list (clipped so scrolled rows never paint over the composer).
    SaveDC(target);
    IntersectClipRect(target, list_.left, list_.top, list_.right, list_.bottom);
    const int padding = S(theme_.chatPadding);
    const int gap = S(12);
    const int available = std::max<int>(1, width - padding * 2);
    int y = list_.top + padding - scroll_;
    for (const Message &message : messages_) {
        if (message.user) {
            const int textWidth = std::min<int>(
                available - S(16), static_cast<int>(available * 0.82));
            const int th = textHeight(target, uiFont_, message.text, textWidth);
            RECT bubble{width - padding - textWidth - S(16), y, width - padding,
                        y + th + S(16)};
            fillRounded(target, bubble, toColor(theme_.inputBackground), S(4));
            SetTextColor(target, toColor(theme_.editorForeground));
            RECT text{bubble.left + S(8), bubble.top + S(8), bubble.right - S(8),
                      bubble.bottom - S(8)};
            DrawTextW(target, message.text.c_str(), -1, &text,
                      DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
            y = bubble.bottom + gap;
        } else {
            RECT avatar{list_.left + padding, y, list_.left + padding + S(16), y + S(16)};
            drawAssetIcon(target, assetDir_, "copilot", "muted", avatar, 16, dpi_);
            SetTextColor(target, toColor(theme_.descriptionForeground));
            HGDIOBJ previous = SelectObject(target, smallFont_);
            RECT label{avatar.right + S(4), y, list_.right - padding, y + S(16)};
            DrawTextW(target, T(Str::Copilot), -1, &label,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(target, previous);
            SetTextColor(target, toColor(theme_.editorForeground));
            const int th = textHeight(target, uiFont_, message.text, available);
            RECT text{list_.left + padding, y + S(18), list_.right - padding,
                      y + S(18) + th};
            DrawTextW(target, message.text.c_str(), -1, &text,
                      DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
            y = text.bottom + gap;
        }
    }
    RestoreDC(target, -1);

    // Composer: top border, context chip, input frame, send button.
    RECT composerLine{0, composer_.top, width, composer_.top + 1};
    HBRUSH composerBrush = CreateSolidBrush(toColor(theme_.widgetBorder));
    FillRect(target, &composerLine, composerBrush);
    DeleteObject(composerBrush);

    std::wstring context = editorContext_.empty() ? std::wstring(T(Str::ChatContext))
                                                  : editorContext_;
    HGDIOBJ previous = SelectObject(target, smallFont_);
    SetTextColor(target, toColor(theme_.descriptionForeground));
    SIZE extent{};
    GetTextExtentPoint32W(target, context.c_str(), static_cast<int>(context.size()), &extent);
    RECT chip{padding, chipRect_.top, padding + extent.cx + S(16), chipRect_.bottom};
    fillRounded(target, chip, toColor(theme_.inputBackground), S(9));
    RECT chipText{chip.left + S(8), chip.top, chip.right - S(8), chip.bottom};
    DrawTextW(target, context.c_str(), -1, &chipText,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(target, previous);

    const bool focused = GetFocus() == input_;
    frameRect(target, editRect_, toColor(focused ? theme_.focusBorder : theme_.widgetBorder));

    const bool hasText = hasInput();
    RECT send = sendRect_;
    if (hasText) {
        fillRounded(target, send, toColor(theme_.focusBorder), S(4));
    } else if (hover_ == 2) {
        fillRounded(target, send,
                    toColor(blendOver(theme_.toolbarHoverBackground, theme_.sideBarBackground)),
                    S(4));
    }
    drawAssetIcon(target, assetDir_, "send", hasText ? "active" : "muted", send, 16,
                  dpi_);
    SelectObject(target, oldFont);

    if (target != dc) BitBlt(dc, 0, 0, width, height, target, 0, 0, SRCCOPY);
}

LRESULT CALLBACK ChatPanel::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto *self = reinterpret_cast<ChatPanel *>(
            reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->window_ = hwnd;
        return TRUE;
    }
    auto *self = reinterpret_cast<ChatPanel *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

LRESULT CALLBACK ChatPanel::editProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto *self = reinterpret_cast<ChatPanel *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    if (msg == WM_KEYDOWN) {
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        if (wParam == VK_RETURN && !shift) {
            if (!self->placeholder_) self->send();
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            self->hide();
            if (self->closeHandler_) self->closeHandler_();
            return 0;
        }
    }
    if (msg == WM_CHAR && self->placeholder_) {
        if (wParam == VK_BACK) {
            self->clearPlaceholder();
            return 0;
        }
        if (wParam >= 32) self->clearPlaceholder();
    }
    if (msg == WM_PASTE && self->placeholder_) self->clearPlaceholder();
    if (msg == WM_CUT && self->placeholder_) {
        self->clearPlaceholder();
        return 0;
    }
    if (msg == WM_SETFOCUS && self->placeholder_) {
        SendMessageW(hwnd, EM_SETSEL, 0, 0);
    }
    if (msg == WM_KILLFOCUS && GetWindowTextLengthW(hwnd) == 0) {
        self->showPlaceholder();
    }
    WNDPROC original = self->oldEditProc_ ? self->oldEditProc_ : DefWindowProcW;
    return CallWindowProcW(original, hwnd, msg, wParam, lParam);
}

LRESULT ChatPanel::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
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
        case WM_TIMER:
            if (wParam == kIdReply) {
                KillTimer(window_, kIdReply);
                if (pendingReplies_ > 0) {
                    --pendingReplies_;
                    addMessage(false, T(Str::ChatMockReply));
                    if (pendingReplies_ > 0) SetTimer(window_, kIdReply, 450, nullptr);
                }
            }
            return 0;
        case WM_MOUSEMOVE: {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            int hover = -1;
            auto hit = [&point](const RECT &rect) {
                return point.x >= rect.left && point.x < rect.right && point.y >= rect.top &&
                       point.y < rect.bottom;
            };
            if (hit(newRect_)) hover = 0;
            else if (hit(closeRect_)) hover = 1;
            else if (hit(sendRect_)) hover = 2;
            if (hover != hover_) {
                hover_ = hover;
                InvalidateRect(window_, nullptr, FALSE);
            }
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
            TrackMouseEvent(&track);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (hover_ != -1) {
                hover_ = -1;
                InvalidateRect(window_, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            auto hit = [&point](const RECT &rect) {
                return point.x >= rect.left && point.x < rect.right && point.y >= rect.top &&
                       point.y < rect.bottom;
            };
            if (hit(newRect_)) {
                clear();
            } else if (hit(closeRect_)) {
                hide();
                if (closeHandler_) closeHandler_();
            } else if (hit(sendRect_)) {
                send();
            } else if (hit(list_)) {
                SetFocus(window_);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            scroll_ = std::max(0, scroll_ - (delta / WHEEL_DELTA) * S(48));
            scroll_ = std::min(scroll_, maxScroll());
            InvalidateRect(window_, &list_, FALSE);
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, toColor(placeholder_ ? theme_.inputPlaceholderForeground
                                                  : theme_.inputForeground));
            SetBkColor(dc, toColor(theme_.inputBackground));
            if (!inputBrush_) {
                inputBrush_ = CreateSolidBrush(toColor(theme_.inputBackground));
            }
            return reinterpret_cast<LRESULT>(inputBrush_);
        }
        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            if (id == kIdInput && HIWORD(wParam) == EN_CHANGE) {
                InvalidateRect(window_, &composer_, FALSE);
            }
            return 0;
        }
        case WM_SETFOCUS:
            if (input_) SetFocus(input_);
            return 0;
        case WM_DESTROY:
            window_ = nullptr;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window_, msg, wParam, lParam);
}

}  // namespace nc
