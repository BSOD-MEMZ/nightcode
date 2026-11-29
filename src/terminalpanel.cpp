#include "terminalpanel.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NightCodeTerminalPanel";

// The 16 ANSI colours, matching VS Code's terminal defaults closely enough that
// `ls --color` and git output look familiar.
constexpr COLORREF kPalette[16] = {
    RGB(0, 0, 0),       RGB(205, 49, 49),  RGB(13, 188, 121),  RGB(229, 229, 16),
    RGB(36, 114, 200),  RGB(188, 63, 188), RGB(17, 168, 205),  RGB(229, 229, 229),
    RGB(102, 102, 102), RGB(241, 76, 76),  RGB(35, 209, 139),  RGB(245, 245, 67),
    RGB(59, 142, 234),  RGB(214, 112, 214), RGB(41, 184, 219), RGB(255, 255, 255),
};

std::string utf8FromCodepoint(uint32_t cp) {
    std::string out;
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    return out;
}

}  // namespace

TerminalPanel::~TerminalPanel() {
    terminal_.stop();
    if (font_) DeleteObject(font_);
    if (boldFont_) DeleteObject(boldFont_);
}

bool TerminalPanel::create(HWND owner) {
    if (window_) return true;
    owner_ = owner;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &TerminalPanel::proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClassName;
    wc.style = CS_DBLCLKS;
    RegisterClassExW(&wc);

    window_ = CreateWindowExW(0, kClassName, L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 0, 0,
                              owner, nullptr, GetModuleHandleW(nullptr), this);
    return window_ != nullptr;
}

LRESULT CALLBACK TerminalPanel::proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto *self = reinterpret_cast<TerminalPanel *>(
            reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->window_ = hwnd;
        return TRUE;
    }
    auto *self = reinterpret_cast<TerminalPanel *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

void TerminalPanel::setTheme(const Theme &theme) {
    theme_ = theme;
    if (font_) DeleteObject(font_);
    if (boldFont_) DeleteObject(boldFont_);
    font_ = CreateFontW(-MulDiv(theme.editorFontSizePx, GetDpiForWindow(owner_), 96), 0, 0, 0,
                        FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH,
                        L"Consolas");
    boldFont_ = CreateFontW(-MulDiv(theme.editorFontSizePx, GetDpiForWindow(owner_), 96), 0, 0,
                            0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void TerminalPanel::layout(const RECT &rect) {
    if (!window_) return;
    SetWindowPos(window_, HWND_TOP, rect.left, rect.top, rect.right - rect.left,
                 rect.bottom - rect.top, SWP_NOACTIVATE);
}

void TerminalPanel::show() {
    if (!window_) return;
    visible_ = true;
    ShowWindow(window_, SW_SHOW);
    if (!started_ && Terminal::available()) {
        ensureSize();
        started_ = terminal_.start(std::max(20, 80), std::max(5, 24));
    }
    InvalidateRect(window_, nullptr, TRUE);
    SetFocus(window_);
}

void TerminalPanel::hide() {
    visible_ = false;
    if (window_) ShowWindow(window_, SW_HIDE);
}

void TerminalPanel::toggle() {
    if (visible_) {
        hide();
    } else {
        show();
    }
}

void TerminalPanel::pump() {
    if (!started_) return;
    terminal_.pump();
    if (terminal_.screen().dirty()) {
        terminal_.screen().clearDirty();
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void TerminalPanel::ensureSize() {
    if (!window_) return;
    RECT client{};
    GetClientRect(window_, &client);
    HDC dc = GetDC(window_);
    if (dc) {
        HGDIOBJ previous = SelectObject(dc, font_ ? font_ : GetStockObject(ANSI_FIXED_FONT));
        TEXTMETRICW metrics{};
        GetTextMetricsW(dc, &metrics);
        cellHeight_ = metrics.tmHeight;
        // Measure a representative glyph rather than trusting tmAveCharWidth.
        SIZE size{};
        GetTextExtentPoint32W(dc, L"M", 1, &size);
        cellWidth_ = std::max(1L, size.cx);
        SelectObject(dc, previous);
        ReleaseDC(window_, dc);
    }
    const int columns = std::max<int>(20, (client.right - 2 * 4) / std::max<int>(1, cellWidth_));
    const int rows = std::max<int>(5, (client.bottom - 2 * 4) / std::max<int>(1, cellHeight_));
    terminal_.screen().resize(columns, rows);
    terminal_.pump();
}

void TerminalPanel::paint(HDC dc) {
    RECT client{};
    GetClientRect(window_, &client);

    const COLORREF background = RGB(theme_.editorBackground.r, theme_.editorBackground.g,
                                    theme_.editorBackground.b);
    HBRUSH brush = CreateSolidBrush(background);
    FillRect(dc, &client, brush);
    DeleteObject(brush);

    if (!started_) {
        const wchar_t *message = Terminal::available()
                                     ? L"Shell is starting..."
                                     : L"ConPTY is unavailable (Windows 10 1809+ required).";
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(theme_.editorForeground.r, theme_.editorForeground.g,
                             theme_.editorForeground.b));
        SelectObject(dc, font_ ? font_ : GetStockObject(ANSI_FIXED_FONT));
        TextOutW(dc, 4, 4, message, static_cast<int>(wcslen(message)));
        return;
    }


    const VtScreen &screen = terminal_.screen();
    SetBkMode(dc, OPAQUE);
    // Background runs first so glyph antialiasing sits on the right colour.
    for (int row = 0; row < screen.rows(); ++row) {
        int column = 0;
        while (column < screen.columns()) {
            const TermCell &cell = screen.cell(row, column);
            const bool transparent = (cell.background == 16 && !cell.bgTrue);
            if (transparent) {
                ++column;
                continue;
            }
            const int start = column;
            while (column < screen.columns()) {
                const TermCell &run = screen.cell(row, column);
                if (run.background != cell.background || run.bgTrue != cell.bgTrue ||
                    run.trueBg != cell.trueBg) {
                    break;
                }
                ++column;
            }
            RECT run_rect{4 + start * cellWidth_, 4 + row * cellHeight_,
                          4 + column * cellWidth_, 4 + (row + 1) * cellHeight_};
            COLORREF colour = cell.bgTrue
                                  ? RGB((cell.trueBg >> 16) & 0xFF, (cell.trueBg >> 8) & 0xFF,
                                        cell.trueBg & 0xFF)
                                  : kPalette[std::min<int>(cell.background, 15)];
            HBRUSH runBrush = CreateSolidBrush(colour);
            FillRect(dc, &run_rect, runBrush);
            DeleteObject(runBrush);
        }
    }

    // Text: one pass per row, switching font/colour only when they change.
    std::wstring line;
    for (int row = 0; row < screen.rows(); ++row) {
        line.assign(screen.columns(), L' ');
        for (int column = 0; column < screen.columns(); ++column) {
            const TermCell &cell = screen.cell(row, column);
            line[static_cast<size_t>(column)] = static_cast<wchar_t>(cell.codepoint);
        }
        // Trailing blanks do not need drawing.
        const size_t last = line.find_last_not_of(L' ');
        if (last == std::wstring::npos) continue;
        line.resize(last + 1);

        SelectObject(dc, font_ ? font_ : GetStockObject(ANSI_FIXED_FONT));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(theme_.editorForeground.r, theme_.editorForeground.g,
                             theme_.editorForeground.b));
        TextOutW(dc, 4, 4 + row * cellHeight_, line.c_str(), static_cast<int>(line.size()));

        // Overlay coloured runs on top of the base text.
        int column = 0;
        while (column < screen.columns()) {
            const TermCell &cell = screen.cell(row, column);
            const bool defaultFg = (cell.foreground == 16 && !cell.fgTrue);
            if (defaultFg || cell.codepoint == L' ') {
                ++column;
                continue;
            }
            const int start = column;
            std::wstring run;
            while (column < screen.columns()) {
                const TermCell &next = screen.cell(row, column);
                if (next.foreground != cell.foreground || next.fgTrue != cell.fgTrue ||
                    next.trueFg != cell.trueFg || next.bold != cell.bold) {
                    break;
                }
                run.push_back(next.codepoint == 0 ? L' ' : static_cast<wchar_t>(next.codepoint));
                ++column;
            }
            if (start + static_cast<int>(run.size()) < static_cast<int>(line.size())) {
                // Erase the base-coloured glyphs under the run before overdrawing.
            }
            const COLORREF colour = cell.fgTrue
                                        ? RGB((cell.trueFg >> 16) & 0xFF,
                                              (cell.trueFg >> 8) & 0xFF, cell.trueFg & 0xFF)
                                        : kPalette[std::min<int>(cell.foreground, 15)];
            SelectObject(dc, cell.bold && boldFont_ ? boldFont_ : font_);
            SetTextColor(dc, colour);
            TextOutW(dc, 4 + start * cellWidth_, 4 + row * cellHeight_, run.c_str(),
                     static_cast<int>(run.size()));
        }
    }

    if (screen.cursorVisible() && GetFocus() == window_) {
        RECT caret{4 + screen.cursorColumn() * cellWidth_, 4 + screen.cursorRow() * cellHeight_,
                   4 + (screen.cursorColumn() + 1) * cellWidth_,
                   4 + (screen.cursorRow() + 1) * cellHeight_};
        HBRUSH caretBrush = CreateSolidBrush(RGB(theme_.editorForeground.r,
                                                 theme_.editorForeground.g,
                                                 theme_.editorForeground.b));
        FrameRect(dc, &caret, caretBrush);
        DeleteObject(caretBrush);
    }
}

void TerminalPanel::sendText(const std::string &utf8) {
    if (!started_) return;
    terminal_.write(utf8);
    InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::sendKey(WPARAM key) {
    switch (key) {
        case VK_RETURN: sendText("\r"); break;
        case VK_BACK: sendText("\x7f"); break;
        case VK_TAB: sendText("\t"); break;
        case VK_ESCAPE: sendText("\x1b"); break;
        case VK_UP: sendText("\x1b[A"); break;
        case VK_DOWN: sendText("\x1b[B"); break;
        case VK_RIGHT: sendText("\x1b[C"); break;
        case VK_LEFT: sendText("\x1b[D"); break;
        case VK_HOME: sendText("\x1b[H"); break;
        case VK_END: sendText("\x1b[F"); break;
        case VK_DELETE: sendText("\x1b[3~"); break;
        default: break;
    }
}

LRESULT TerminalPanel::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(window_, &ps);
            paint(dc);
            EndPaint(window_, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;  // paint() fills the background, avoids the flash
        case WM_SIZE:
            ensureSize();
            InvalidateRect(window_, nullptr, TRUE);
            return 0;
        case WM_SETFOCUS:
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_KILLFOCUS:
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_KEYDOWN: {
            if (GetKeyState(VK_CONTROL) & 0x8000) {
                if (wParam == 'C') {
                    sendText("\x03");  // Ctrl+C is SIGINT, not copy, in a terminal
                    return 0;
                }
                if (wParam == 'D') {
                    sendText("\x04");
                    return 0;
                }
            }
            sendKey(wParam);
            return 0;
        }
        case WM_CHAR: {
            const uint32_t cp = static_cast<uint32_t>(wParam);
            if (cp < 0x20 && cp != L'\b') return 0;
            if (cp == 0x7F) return 0;  // handled as VK_BACK
            sendText(utf8FromCodepoint(cp));
            return 0;
        }
        default:
            return DefWindowProcW(window_, msg, wParam, lParam);
    }
}

}  // namespace nc
