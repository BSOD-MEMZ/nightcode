// NightCode - hex viewer implementation.
#include "hexviewer.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cstdio>

#include "i18n.hpp"
#include "widgets.hpp"

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NC_HexViewer";

COLORREF toColor(Rgba c) { return RGB(c.r, c.g, c.b); }

TouchConfig touchConfigFor(const Theme &theme, int dpi) {
    TouchConfig config;
    config.holdDelayMs = theme.touchHoldDelay;
    config.tapSlop = MulDiv(theme.touchTapSlop, dpi > 0 ? dpi : 96, 96);
    config.tapCountWindowMs = theme.touchTapCountWindow;
    config.pinchStepPercent = theme.touchPinchStepPercent;
    return config;
}

}  // namespace

HexViewer::~HexViewer() { clear(); }

int HexViewer::rowHeight() const {
    if (!font_) return S(18);
    HDC dc = GetDC(window_);
    if (!dc) return S(18);
    HGDIOBJ old = SelectObject(dc, font_);
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, old);
    ReleaseDC(window_, dc);
    return tm.tmHeight + S(4);
}

int HexViewer::totalRows() const {
    if (size_ == 0) return 0;
    const int columns = std::max(1, bytesPerRow_);
    return static_cast<int>((size_ + columns - 1) / columns);
}

// A 944 px window cannot fit 16 bytes + offsets + ASCII at 13 px Consolas;
// VS Code's hex editor drops columns as the editor narrows. Choose 16/8/4.
void HexViewer::updateColumns(int clientWidth) {
    const int usable = clientWidth - S(30);
    int columns = 16;
    if (usable < S(700)) columns = 8;
    if (usable < S(430)) columns = 4;
    if (columns == bytesPerRow_) return;
    const int firstByte = scrollRow_ * bytesPerRow_;
    bytesPerRow_ = columns;
    scrollRow_ = firstByte / columns;
    clampScroll();
}

int HexViewer::visibleRows() const {
    RECT client{};
    GetClientRect(window_, &client);
    const int available = (client.bottom - client.top) - headerHeight();
    return std::max(1, available / std::max(1, rowHeight()));
}

void HexViewer::clampScroll() {
    const int maxRow = std::max(0, totalRows() - visibleRows());
    scrollRow_ = std::clamp(scrollRow_, 0, maxRow);
}

void HexViewer::dispatchTouchForTest(const TouchPoint *points, size_t count, long long nowMs) {
    touch_.dispatch(points, count, nowMs);
}

void HexViewer::touchEvent(const TouchEvent &event) {
    if (event.type == TouchEventType::Start) {
        touchPanCarry_ = 0;
    } else if (event.type == TouchEventType::Tap) {
        touchClickAt(event.x, event.y);
    }
    // Double tap, hold and pinch are no-ops in the hex viewer.
}

void HexViewer::touchPan(int, int dy) {
    if (dy == 0) return;
    touchPanCarry_ -= dy;
    const int height = std::max(1, rowHeight());
    const int rows = touchPanCarry_ / height;
    if (rows == 0) return;
    touchPanCarry_ -= rows * height;
    scrollRow_ += rows;
    clampScroll();
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void HexViewer::touchClickAt(int x, int y) {
    if (!window_) return;
    const LPARAM at = MAKELPARAM(x, y);
    TouchReplayGuard replay;
    SendMessageW(window_, WM_LBUTTONDOWN, MK_LBUTTON, at);
    SendMessageW(window_, WM_LBUTTONUP, 0, at);
}

bool HexViewer::create(HWND owner) {
    owner_ = owner;
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &HexViewer::wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        if (!RegisterClassExW(&wc)) return false;
        registered = true;
    }
    window_ = CreateWindowExW(0, kClassName, L"", WS_CHILD | WS_TABSTOP, 0, 0, 100, 100,
                              owner, nullptr, GetModuleHandleW(nullptr), this);
    if (!window_) return false;
    touch_.attach(window_, TouchCallbacks{[this](int dx, int dy) { touchPan(dx, dy); },
                                           [this](const TouchEvent &event) { touchEvent(event); },
                                           nullptr},
                  touchConfigFor(theme_, dpi_));
    ensureFonts();
    return true;
}

void HexViewer::setTheme(const Theme &theme) {
    theme_ = theme;
    touch_.setConfig(touchConfigFor(theme_, dpi_));
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void HexViewer::setDpi(int dpi) {
    dpi_ = dpi > 0 ? dpi : 96;
    touch_.setConfig(touchConfigFor(theme_, dpi_));
    destroyFonts();
    ensureFonts();
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void HexViewer::destroyFonts() {
    if (font_) DeleteObject(font_);
    if (headerFont_) DeleteObject(headerFont_);
    font_ = nullptr;
    headerFont_ = nullptr;
}

void HexViewer::ensureFonts() {
    if (font_) return;
    const int size = std::max(10, theme_.editorFontSizePx - 1);
    font_ = CreateFontW(-MulDiv(size, dpi_, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN,
                        std::wstring(theme_.editorFont.begin(), theme_.editorFont.end()).c_str());
    headerFont_ = CreateFontW(-MulDiv(size, dpi_, 72), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN,
                              std::wstring(theme_.editorFont.begin(), theme_.editorFont.end())
                                  .c_str());
}

void HexViewer::clear() {
    if (data_) {
        UnmapViewOfFile(data_);
        data_ = nullptr;
    }
    if (mapping_) {
        CloseHandle(mapping_);
        mapping_ = nullptr;
    }
    if (file_) {
        CloseHandle(file_);
        file_ = nullptr;
    }
    size_ = 0;
    path_.clear();
    scrollRow_ = 0;
    failed_ = false;
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void HexViewer::setFile(const std::wstring &path) {
    if (path == path_ && data_) return;
    clear();
    path_ = path;

    file_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file_ == INVALID_HANDLE_VALUE) {
        file_ = nullptr;
        failed_ = true;
        return;
    }
    LARGE_INTEGER length{};
    if (!GetFileSizeEx(file_, &length) || length.QuadPart <= 0) {
        failed_ = length.QuadPart < 0;
        return;
    }
    size_ = static_cast<uint64_t>(length.QuadPart);
    mapping_ = CreateFileMappingW(file_, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (mapping_) data_ = static_cast<const unsigned char *>(MapViewOfFile(mapping_, FILE_MAP_READ, 0, 0, 0));
    failed_ = data_ == nullptr;
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void HexViewer::show() {
    if (window_) ShowWindow(window_, SW_SHOW);
}

void HexViewer::hide() {
    if (window_) ShowWindow(window_, SW_HIDE);
}

bool HexViewer::visible() const { return window_ && IsWindowVisible(window_); }

void HexViewer::reposition(const RECT &rect) {
    if (!window_) return;
    SetWindowPos(window_, HWND_TOP, rect.left, rect.top, rect.right - rect.left,
                 rect.bottom - rect.top, SWP_NOACTIVATE);
    InvalidateRect(window_, nullptr, TRUE);
}

RECT HexViewer::thumbRect(const RECT &client) const {
    const int trackWidth = S(std::max(10, theme_.scrollbarWidth));
    const int left = client.right - trackWidth;
    const int top = headerHeight() + S(4);
    const int bottom = client.bottom - S(4);
    const int trackHeight = std::max(1, bottom - top);
    const int rows = totalRows();
    const int visibleCount = visibleRows();
    if (rows <= visibleCount) return RECT{left, top, client.right, top};
    const int thumbHeight = std::max(S(theme_.scrollbarMinSliderSize),
                                     trackHeight * visibleCount / std::max(1, rows));
    const int maxRow = std::max(1, rows - visibleCount);
    const int thumbTop =
        top + (trackHeight - thumbHeight) * std::min(scrollRow_, maxRow) / maxRow;
    return RECT{left, thumbTop, client.right, thumbTop + thumbHeight};
}

void HexViewer::scrollThumb(HDC dc, const RECT &client) {
    const int trackWidth = S(std::max(10, theme_.scrollbarWidth));
    const int left = client.right - trackWidth;
    const int top = headerHeight() + S(4);
    const int bottom = client.bottom - S(4);
    if (totalRows() <= visibleRows()) return;

    HBRUSH track = CreateSolidBrush(toColor(theme_.editorBackground));
    RECT trackRect{left, top, client.right, bottom};
    FillRect(dc, &trackRect, track);
    DeleteObject(track);

    const RECT thumb = thumbRect(client);
    // Shared VS Code scrollbar thumb (square corners, scrollbarSlider.*).
    nc::widget::paintScrollbarThumb(dc, thumb, nc::widget::ScrollbarState::Normal,
                                    theme_.editorBackground, theme_, dpi_);
}

void HexViewer::paint(HDC dc) {
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;

    HBRUSH background = CreateSolidBrush(toColor(theme_.editorBackground));
    FillRect(dc, &client, background);
    DeleteObject(background);
    SetBkMode(dc, TRANSPARENT);

    HGDIOBJ oldFont = SelectObject(dc, headerFont_);
    SetTextColor(dc, toColor(theme_.descriptionForeground));

    const int left = S(12);
    const int header = headerHeight();
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    const int charWidth = tm.tmAveCharWidth;
    const int offsetDigits = size_ > 0xFFFFFFFFull ? 16 : 8;
    const int offsetWidth = charWidth * (offsetDigits + 2);
    const int hexX = left + offsetWidth;
    const int hexWidth = charWidth * 3 * bytesPerRow_;
    const int asciiX = hexX + hexWidth + charWidth * 2;

    TextOutW(dc, left, S(6), L"OFFSET", 6);
    std::wstring hexHeader;
    wchar_t cell[4]{};
    for (int i = 0; i < bytesPerRow_; ++i) {
        swprintf_s(cell, L"%02X ", i);
        hexHeader += cell;
    }
    TextOutW(dc, hexX, S(6), hexHeader.c_str(), static_cast<int>(hexHeader.size()));
    TextOutW(dc, asciiX, S(6), L"ASCII", 5);

    HPEN border = CreatePen(PS_SOLID, 1, toColor(theme_.border));
    HGDIOBJ oldPen = SelectObject(dc, border);
    MoveToEx(dc, 0, header - 1, nullptr);
    LineTo(dc, width, header - 1);
    SelectObject(dc, oldPen);
    DeleteObject(border);

    if (!data_ || size_ == 0) {
        SelectObject(dc, font_);
        SetTextColor(dc, toColor(theme_.descriptionForeground));
        const wchar_t *message = T(failed_ ? Str::FileUnreadable : Str::EmptyFile);
        RECT center{0, header, width, height};
        DrawTextW(dc, message, -1, &center, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, oldFont);
        return;
    }

    SelectObject(dc, font_);
    const int rowH = rowHeight();
    const int rows = visibleRows();
    const int firstRow = scrollRow_;
    const int textTop = header + S(2);
    for (int row = 0; row < rows; ++row) {
        const int64_t rowIndex = static_cast<int64_t>(firstRow) + row;
        const uint64_t offset = static_cast<uint64_t>(rowIndex) * bytesPerRow_;
        if (offset >= size_) break;
        const int y = textTop + row * rowH;

        wchar_t offsetText[32];
        swprintf_s(offsetText, offsetDigits == 16 ? L"%016llX" : L"%08llX",
                   static_cast<unsigned long long>(offset));
        SetTextColor(dc, toColor(theme_.lineNumberForeground));
        TextOutW(dc, left, y, offsetText, static_cast<int>(wcslen(offsetText)));

        SetTextColor(dc, toColor(theme_.editorForeground));
        wchar_t hex[3 * 16 + 1];
        int hexLength = 0;
        for (int i = 0; i < bytesPerRow_; ++i) {
            const uint64_t position = offset + static_cast<uint64_t>(i);
            if (position < size_) {
                swprintf_s(hex + hexLength, 4, L"%02X ", data_[position]);
                hexLength += 3;
            } else {
                wcscpy_s(hex + hexLength, 4, L"   ");
                hexLength += 3;
            }
        }
        TextOutW(dc, hexX, y, hex, hexLength);

        SetTextColor(dc, toColor(theme_.descriptionForeground));
        wchar_t ascii[16 + 1];
        int asciiLength = 0;
        for (int i = 0; i < bytesPerRow_; ++i) {
            const uint64_t position = offset + static_cast<uint64_t>(i);
            if (position >= size_) break;
            const unsigned char byte = data_[position];
            ascii[asciiLength++] = (byte >= 32 && byte < 127) ? static_cast<wchar_t>(byte) : L'.';
        }
        ascii[asciiLength] = L'\0';
        TextOutW(dc, asciiX, y, ascii, asciiLength);
    }

    scrollThumb(dc, client);
    SelectObject(dc, oldFont);
}

LRESULT CALLBACK HexViewer::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    HexViewer *self = nullptr;
    if (msg == WM_NCCREATE) {
        auto *create = reinterpret_cast<CREATESTRUCTW *>(lParam);
        self = static_cast<HexViewer *>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->window_ = hwnd;
    } else {
        self = reinterpret_cast<HexViewer *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

LRESULT HexViewer::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (isTouchMouseMessage(msg) && isTouchPromotedMouseInput()) return 0;
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(window_, &ps);
            if (dc) paint(dc);
            EndPaint(window_, &ps);
            return 0;
        }
        case WM_SIZE: {
            RECT client{};
            GetClientRect(window_, &client);
            updateColumns(client.right - client.left);
            clampScroll();
            InvalidateRect(window_, nullptr, TRUE);
            return 0;
        }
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
        case WM_MOUSEWHEEL: {
            const int steps = GET_WHEEL_DELTA_WPARAM(wParam) / WHEEL_DELTA;
            scrollRow_ -= steps * 3;
            clampScroll();
            InvalidateRect(window_, nullptr, TRUE);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            SetFocus(window_);
            RECT client{};
            GetClientRect(window_, &client);
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            if (totalRows() > visibleRows() && x >= client.right - S(theme_.scrollbarWidth)) {
                const RECT thumb = thumbRect(client);
                if (y >= thumb.top && y < thumb.bottom) {
                    dragging_ = true;
                    dragOffset_ = y - thumb.top;
                    SetCapture(window_);
                } else {
                    const int top = headerHeight() + S(4);
                    const int bottom = client.bottom - S(4);
                    const double fraction =
                        static_cast<double>(y - top) / std::max(1, bottom - top);
                    scrollRow_ = static_cast<int>(fraction * (totalRows() - visibleRows()));
                    clampScroll();
                    InvalidateRect(window_, nullptr, TRUE);
                }
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!dragging_) return 0;
            RECT client{};
            GetClientRect(window_, &client);
            const int top = headerHeight() + S(4);
            const int bottom = client.bottom - S(4);
            const int track = std::max(1, bottom - top);
            const RECT thumb = thumbRect(client);
            const int thumbHeight = thumb.bottom - thumb.top;
            const int y = GET_Y_LPARAM(lParam) - dragOffset_;
            const double fraction =
                static_cast<double>(y - top) / std::max(1, track - thumbHeight);
            scrollRow_ = static_cast<int>(fraction * std::max(0, totalRows() - visibleRows()));
            clampScroll();
            InvalidateRect(window_, nullptr, TRUE);
            return 0;
        }
        case WM_LBUTTONUP:
            if (dragging_) {
                dragging_ = false;
                ReleaseCapture();
            }
            return 0;
        case WM_KEYDOWN:
            switch (wParam) {
                case VK_PRIOR: scrollRow_ -= visibleRows(); break;
                case VK_NEXT: scrollRow_ += visibleRows(); break;
                case VK_HOME: scrollRow_ = 0; break;
                case VK_END: scrollRow_ = totalRows(); break;
                case VK_UP: --scrollRow_; break;
                case VK_DOWN: ++scrollRow_; break;
                default: return 0;
            }
            clampScroll();
            InvalidateRect(window_, nullptr, TRUE);
            return 0;
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS | DLGC_WANTCHARS;
        case WM_DESTROY:
            touch_.detach();
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window_, msg, wParam, lParam);
}

}  // namespace nc
