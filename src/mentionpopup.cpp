#include "mentionpopup.hpp"

#include <windowsx.h>

#include <algorithm>

#include "i18n.hpp"

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NC_MentionPopup";

COLORREF toColor(const Rgba &c) { return RGB(c.r, c.g, c.b); }

void fillRectColour(HDC dc, const RECT &rect, COLORREF colour) {
    HBRUSH brush = CreateSolidBrush(colour);
    FillRect(dc, &rect, brush);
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

bool MentionPopup::create(HWND owner, const Theme &theme) {
    if (window_) return true;
    owner_ = owner;
    theme_ = theme;
    dpi_ = owner ? static_cast<int>(GetDpiForWindow(owner)) : 96;
    if (dpi_ <= 0) dpi_ = 96;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS | CS_DROPSHADOW;
        wc.lpfnWndProc = &MentionPopup::wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClassName, L"",
                              WS_POPUP | WS_CLIPSIBLINGS, 0, 0, S(320), S(160), owner, nullptr,
                              GetModuleHandleW(nullptr), this);
    if (!window_) return false;
    setTheme(theme);
    ShowWindow(window_, SW_HIDE);
    return true;
}

void MentionPopup::setTheme(const Theme &theme) {
    theme_ = theme;
    if (font_) DeleteObject(font_);
    if (smallFont_) DeleteObject(smallFont_);
    const wchar_t *family = isChinese() ? L"Microsoft YaHei UI" : L"Segoe UI";
    font_ = CreateFontW(-MulDiv(theme_.chatBodyFontSize, dpi_, 96), 0, 0, 0, FW_NORMAL, FALSE,
                        FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family);
    smallFont_ = CreateFontW(-MulDiv(theme_.chatSmallFontSize, dpi_, 96), 0, 0, 0, FW_NORMAL,
                             FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, family);
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void MentionPopup::setDpi(int dpi) {
    if (dpi <= 0 || dpi == dpi_) return;
    dpi_ = dpi;
    setTheme(theme_);
}

bool MentionPopup::visible() const { return window_ && IsWindowVisible(window_); }

int MentionPopup::visibleRows() const {
    if (!window_) return 8;
    RECT client{};
    GetClientRect(window_, &client);
    return std::max<int>(1, (client.bottom - S(8)) / rowHeight());
}

void MentionPopup::show(std::vector<std::wstring> items, int screenX, int screenY, int width) {
    if (!window_) return;
    items_ = std::move(items);
    selection_ = 0;
    scroll_ = 0;
    hover_ = -1;
    width_ = std::max<int>(S(220), width);
    const int rows = std::max<int>(1, std::min<int>(8, static_cast<int>(items_.size())));
    const int height = rows * rowHeight() + S(8);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = screenX;
    int y = screenY;
    x = std::max<int>(work.left + S(4), std::min<int>(x, work.right - width_ - S(4)));
    y = std::max<int>(work.top + S(4), std::min<int>(y, work.bottom - height - S(4)));
    SetWindowPos(window_, HWND_TOP, x, y, width_, height,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(window_, nullptr, TRUE);
}

void MentionPopup::updateItems(std::vector<std::wstring> items) {
    if (!window_ || !visible()) return;
    items_ = std::move(items);
    selection_ = std::min(selection_, std::max<int>(0, static_cast<int>(items_.size()) - 1));
    const int rows = std::max<int>(1, std::min<int>(8, static_cast<int>(items_.size())));
    RECT window{};
    GetWindowRect(window_, &window);
    SetWindowPos(window_, nullptr, window.left, window.top, width_,
                 rows * rowHeight() + S(8), SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(window_, nullptr, FALSE);
}

void MentionPopup::hide() {
    if (!window_) return;
    ShowWindow(window_, SW_HIDE);
}

void MentionPopup::moveSelection(int delta) {
    if (items_.empty()) return;
    const int count = static_cast<int>(items_.size());
    selection_ = (selection_ + delta + count) % count;
    const int rows = visibleRows();
    if (selection_ < scroll_) scroll_ = selection_;
    if (selection_ >= scroll_ + rows) scroll_ = selection_ - rows + 1;
    InvalidateRect(window_, nullptr, FALSE);
}

bool MentionPopup::acceptSelected() {
    if (items_.empty() || selection_ < 0 || selection_ >= static_cast<int>(items_.size())) {
        return false;
    }
    const std::wstring selected = items_[static_cast<size_t>(selection_)];
    hide();
    if (acceptHandler_) acceptHandler_(selected);
    return true;
}

void MentionPopup::paint(HDC dc) {
    RECT client{};
    GetClientRect(window_, &client);
    fillRectColour(dc, client, toColor(theme_.widgetBackground));
    frameRect(dc, client, toColor(theme_.widgetBorder));

    SetBkMode(dc, TRANSPARENT);
    const int rowHeight = this->rowHeight();
    const int top = S(4);
    const int rows = visibleRows();
    for (int row = 0; row < rows; ++row) {
        const int index = scroll_ + row;
        if (index >= static_cast<int>(items_.size())) break;
        RECT rect{S(4), top + row * rowHeight, client.right - S(4),
                  top + (row + 1) * rowHeight};
        if (index == selection_) {
            fillRectColour(dc, rect, toColor(theme_.listActiveSelectionBackground));
        } else if (index == hover_) {
            fillRectColour(dc, rect, toColor(theme_.listHoverBackground));
        }
        HGDIOBJ old = SelectObject(dc, font_);
        SetTextColor(dc, toColor(index == selection_ ? theme_.listActiveSelectionForeground
                                                     : theme_.editorForeground));
        RECT text = rect;
        text.left += S(8);
        text.right -= S(8);
        DrawTextW(dc, items_[static_cast<size_t>(index)].c_str(), -1, &text,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(dc, old);
    }
}

int MentionPopup::rowAt(int y) const {
    const int index = (y - S(4)) / rowHeight();
    if (index < 0) return -1;
    const int item = scroll_ + index;
    return item < static_cast<int>(items_.size()) ? item : -1;
}

LRESULT CALLBACK MentionPopup::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    MentionPopup *self = reinterpret_cast<MentionPopup *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto *create = reinterpret_cast<CREATESTRUCTW *>(lParam);
        self = static_cast<MentionPopup *>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->window_ = hwnd;
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

LRESULT MentionPopup::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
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
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_MOUSEMOVE: {
            const int item = rowAt(GET_Y_LPARAM(lParam));
            if (item != hover_) {
                hover_ = item;
                InvalidateRect(window_, nullptr, FALSE);
            }
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
            TrackMouseEvent(&track);
            return 0;
        }
        case WM_MOUSELEAVE:
            hover_ = -1;
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDOWN: {
            const int item = rowAt(GET_Y_LPARAM(lParam));
            if (item >= 0) {
                selection_ = item;
                acceptSelected();
            }
            return 0;
        }
        case WM_DESTROY:
            window_ = nullptr;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window_, msg, wParam, lParam);
}

}  // namespace nc
