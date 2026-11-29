#include "inlinechat.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cwchar>

#include "i18n.hpp"
#include "icons.hpp"

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NC_InlineChat";
constexpr int kIdInput = 2101;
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

void frameRound(HDC dc, const RECT &rect, COLORREF colour, int radius) {
    HPEN pen = CreatePen(PS_SOLID, 1, colour);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

}  // namespace

bool InlineChat::create(HWND owner, HWND editor, const std::wstring &assetDir) {
    if (window_) return true;
    owner_ = owner;
    editor_ = editor;
    assetDir_ = assetDir;
    dpi_ = owner ? static_cast<int>(GetDpiForWindow(owner)) : 96;
    if (dpi_ <= 0) dpi_ = 96;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS | CS_DROPSHADOW;
        wc.lpfnWndProc = &InlineChat::wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    window_ = CreateWindowExW(WS_EX_TOOLWINDOW, kClassName, L"", WS_POPUP,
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
        SendMessageW(input_, EM_SETLIMITTEXT, 4096, 0);
        SendMessageW(input_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(S(6), S(6)));
        SendMessageW(input_, kEmSetCueBanner, TRUE, reinterpret_cast<LPARAM>(L"Ask Copilot..."));
        SetWindowLongPtrW(input_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        oldEditProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
            input_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&InlineChat::editProc)));
        showPlaceholder();
    }
    ShowWindow(window_, SW_HIDE);
    return true;
}

void InlineChat::destroyFonts() {
    for (HFONT *font : {&uiFont_, &smallFont_}) {
        if (*font) {
            DeleteObject(*font);
            *font = nullptr;
        }
    }
}

void InlineChat::ensureFonts() {
    destroyFonts();
    const wchar_t *family = isChinese() ? L"Microsoft YaHei UI" : L"Segoe UI";
    auto make = [this, family](int sizePx) {
        return CreateFontW(-MulDiv(sizePx, dpi_, 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family);
    };
    uiFont_ = make(13);
    smallFont_ = make(11);
}

void InlineChat::setTheme(const Theme &theme) {
    theme_ = theme;
    ensureFonts();
    if (input_) SendMessageW(input_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

bool InlineChat::visible() const { return window_ && IsWindowVisible(window_); }

void InlineChat::showAt(int screenX, int screenY) {
    if (!window_) return;
    const int width = S(460);
    const int height = S(190);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromPoint(POINT{screenX, screenY}, MONITOR_DEFAULTTONEAREST),
                        &monitor)) {
        const int workRight = static_cast<int>(monitor.rcWork.right);
        const int workBottom = static_cast<int>(monitor.rcWork.bottom);
        const int workLeft = static_cast<int>(monitor.rcWork.left);
        const int workTop = static_cast<int>(monitor.rcWork.top);
        screenX = std::min(screenX, workRight - width - S(8));
        screenY = std::min(screenY, workBottom - height - S(8));
        screenX = std::max(screenX, workLeft + S(8));
        screenY = std::max(screenY, workTop + S(8));
    }
    SetWindowPos(window_, HWND_TOP, screenX, screenY, width, height, SWP_SHOWWINDOW);
    HRGN region = CreateRoundRectRgn(0, 0, width + 1, height + 1, S(8), S(8));
    SetWindowRgn(window_, region, TRUE);
    response_.clear();
    thinking_ = false;
    placeholder_ = false;
    SetWindowTextW(input_, L"");
    showPlaceholder();
    layout();
    SetForegroundWindow(window_);
    SetFocus(input_);
    InvalidateRect(window_, nullptr, TRUE);
}

void InlineChat::hide() {
    if (!window_) return;
    KillTimer(window_, kIdReply);
    ShowWindow(window_, SW_HIDE);
}

void InlineChat::close() {
    hide();
    if (owner_) SetForegroundWindow(owner_);
    if (editor_) SetFocus(editor_);
}

void InlineChat::layout() {
    if (!window_) return;
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    header_ = {0, 0, width, S(30)};
    // VS Code's inline chat puts the input at the top and the response below it.
    editRect_ = {S(12), header_.bottom + S(8), width - S(12) - S(30),
                 header_.bottom + S(8) + S(54)};
    sendRect_ = {width - S(12) - S(24), editRect_.top + S(4), width - S(12),
                 editRect_.top + S(28)};
    responseRect_ = {S(12), editRect_.bottom + S(8), width - S(12), height - S(10)};
    closeRect_ = {width - S(12) - S(20), S(5), width - S(12), S(25)};
    if (input_) {
        SetWindowPos(input_, nullptr, editRect_.left + 1, editRect_.top + 1,
                     (editRect_.right - editRect_.left) - 2,
                     (editRect_.bottom - editRect_.top) - 2,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void InlineChat::showPlaceholder() {
    if (!input_ || GetWindowTextLengthW(input_) > 0) return;
    placeholder_ = true;
    SetWindowTextW(input_, T(Str::AskCopilot));
    SendMessageW(input_, EM_SETSEL, 0, 0);
    InvalidateRect(window_, &editRect_, FALSE);
}

void InlineChat::clearPlaceholder() {
    if (!placeholder_) return;
    placeholder_ = false;
    SetWindowTextW(input_, L"");
    InvalidateRect(window_, &editRect_, FALSE);
}

bool InlineChat::hasInput() const {
    return input_ && !placeholder_ && GetWindowTextLengthW(input_) > 0;
}

void InlineChat::send() {
    if (!input_ || placeholder_) return;
    wchar_t buffer[2048]{};
    const int length = GetWindowTextW(input_, buffer, static_cast<int>(std::size(buffer)));
    if (length <= 0) return;
    placeholder_ = false;
    SetWindowTextW(input_, L"");
    thinking_ = true;
    response_.clear();
    InvalidateRect(window_, nullptr, FALSE);
    SetTimer(window_, kIdReply, 450, nullptr);
    showPlaceholder();
}

void InlineChat::paint(HDC dc) {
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

    HBRUSH background = CreateSolidBrush(toColor(theme_.widgetBackground));
    FillRect(target, &client, background);
    DeleteObject(background);
    frameRound(target, client, toColor(theme_.widgetBorder), S(4));

    SetBkMode(target, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(target, uiFont_);
    RECT icon{header_.left + S(10), header_.top, header_.left + S(10) + S(16), header_.bottom};
    drawAssetIcon(target, assetDir_, "copilot", "muted", icon, 16, dpi_);
    SetTextColor(target, toColor(theme_.editorForeground));
    RECT title{icon.right + S(6), header_.top, header_.right, header_.bottom};
    DrawTextW(target, T(Str::Copilot), -1, &title,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (hover_ == 0) {
        fillRounded(target, closeRect_,
                    toColor(blendOver(theme_.toolbarHoverBackground, theme_.widgetBackground)),
                    S(4));
    }
    drawAssetIcon(target, assetDir_, "close", "muted", closeRect_, 16, dpi_);

    // Response area.
    RECT response = responseRect_;
    fillRounded(target, response, toColor(theme_.editorBackground), S(4));
    SetTextColor(target, toColor(thinking_ ? theme_.descriptionForeground
                                           : theme_.editorForeground));
    RECT responseText{response.left + S(8), response.top + S(6), response.right - S(8),
                      response.bottom - S(6)};
    const wchar_t *text = thinking_ ? L"Thinking..." : response_.c_str();
    DrawTextW(target, text, -1, &responseText,
              DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);

    // Composer.
    const bool focused = GetFocus() == input_;
    frameRect(target, editRect_, toColor(focused ? theme_.focusBorder : theme_.widgetBorder));
    const int inputLength = hasInput() ? 1 : 0;
    if (inputLength > 0) {
        fillRounded(target, sendRect_, toColor(theme_.focusBorder), S(4));
    } else if (hover_ == 1) {
        fillRounded(target, sendRect_,
                    toColor(blendOver(theme_.toolbarHoverBackground, theme_.widgetBackground)),
                    S(4));
    }
    drawAssetIcon(target, assetDir_, "send", inputLength > 0 ? "active" : "muted", sendRect_, 16,
                  dpi_);
    SelectObject(target, oldFont);

    if (target != dc) BitBlt(dc, 0, 0, width, height, target, 0, 0, SRCCOPY);
}

LRESULT CALLBACK InlineChat::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto *self = reinterpret_cast<InlineChat *>(
            reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->window_ = hwnd;
        return TRUE;
    }
    auto *self = reinterpret_cast<InlineChat *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

LRESULT CALLBACK InlineChat::editProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto *self = reinterpret_cast<InlineChat *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    if (msg == WM_KEYDOWN) {
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        if (wParam == VK_RETURN && !shift) {
            if (!self->placeholder_) self->send();
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            self->close();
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

LRESULT InlineChat::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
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
                thinking_ = false;
                response_ = T(Str::InlineChatMockReply);
                InvalidateRect(window_, &responseRect_, FALSE);
            }
            return 0;
        case WM_MOUSEMOVE: {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            int hover = -1;
            auto hit = [&point](const RECT &rect) {
                return point.x >= rect.left && point.x < rect.right && point.y >= rect.top &&
                       point.y < rect.bottom;
            };
            if (hit(closeRect_)) hover = 0;
            else if (hit(sendRect_)) hover = 1;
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
            if (hit(closeRect_)) {
                close();
            } else if (hit(sendRect_)) {
                send();
            }
            return 0;
        }
        case WM_ACTIVATE:
            // Do not close on deactivation: a background process cannot always take
            // the foreground, and the popup should stay until Esc/close is used.
            return 0;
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
        case WM_COMMAND:
            if (LOWORD(wParam) == kIdInput && HIWORD(wParam) == EN_CHANGE) {
                InvalidateRect(window_, &editRect_, FALSE);
            }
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
