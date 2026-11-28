#include "findbar.hpp"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <cwchar>

#include "ILexer.h"
#include "Scintilla.h"

namespace nc {
namespace {

constexpr int kIdQuery = 1001;
constexpr int kIdReplace = 1002;
constexpr int kIdDebounce = 1;
constexpr int kIdReplaceButton = 2;
constexpr int kIdReplaceAllButton = 3;

constexpr UINT kMsgChanged = WM_APP + 10;
constexpr UINT kMsgEnter = WM_APP + 11;
constexpr UINT kMsgEscape = WM_APP + 12;

// Enter / Shift+Enter / Escape inside the query box. A plain EDIT does not
// forward those keys, so the control is subclassed.
LRESULT CALLBACK editSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                              UINT_PTR id, DWORD_PTR ref) {
    auto *self = reinterpret_cast<void *>(ref);
    (void)id;
    if (msg == WM_KEYDOWN) {
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        if (wParam == VK_RETURN) {
            SendMessageW(GetParent(hwnd), kMsgEnter, shift ? 1 : 0, 0);
            (void)self;
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            SendMessageW(GetParent(hwnd), kMsgEscape, 0, 0);
            return 0;
        }
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

constexpr int kBarWidthDip = 470;
constexpr int kRowHeightDip = 30;
constexpr int kPaddingDip = 6;
constexpr int kButtonDip = 22;


int dpiOf(HWND hwnd) {
    HDC dc = GetDC(hwnd);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (dc) ReleaseDC(hwnd, dc);
    return dpi <= 0 ? 96 : dpi;
}

}  // namespace

FindBar::~FindBar() {
    if (window_) DestroyWindow(window_);
}

bool FindBar::create(HWND owner, HWND editor) {
    owner_ = owner;
    editor_ = editor;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = windowProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"NC_FindBar";
        RegisterClassExW(&wc);
        registered = true;
    }

    window_ = CreateWindowExW(WS_EX_TOOLWINDOW, L"NC_FindBar", L"",
                              WS_POPUP, 0, 0, 10, 10, owner, nullptr,
                              GetModuleHandleW(nullptr), this);
    if (!window_) return false;

    createChildren();
    return true;
}

void FindBar::createChildren() {
    const int dpi = dpiOf(window_);
    auto makeEdit = [&](int id) {
        HWND edit = CreateWindowExW(0, L"EDIT", L"",
                                    WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_LEFT, 0, 0, 10, 10,
                                    window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                    GetModuleHandleW(nullptr), nullptr);
        if (edit) {
            SendMessageW(edit, WM_SETFONT,
                         reinterpret_cast<WPARAM>(CreateFontW(
                             -MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Consolas")),
                         TRUE);
        }
        return edit;
    };
    queryEdit_ = makeEdit(kIdQuery);
    replaceEdit_ = makeEdit(kIdReplace);
    ShowWindow(replaceEdit_, SW_HIDE);

    if (queryEdit_) {
        SetWindowSubclass(queryEdit_, editSubclass, 1, reinterpret_cast<DWORD_PTR>(this));
    }
    if (replaceEdit_) {
        SetWindowSubclass(replaceEdit_, editSubclass, 2, reinterpret_cast<DWORD_PTR>(this));
    }
}

void FindBar::setTheme(const Theme &theme) {
    theme_ = theme;
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void FindBar::toggle(Mode mode) {
    if (visible() && mode_ == mode) {
        hide();
        return;
    }
    show(mode);
}

void FindBar::show(Mode mode) {
    mode_ = mode;
    if (!window_) return;

    matchCount_ = -1;
    currentMatch_ = 0;
    status_.clear();
    statusIsError_ = false;

    ShowWindow(replaceEdit_, mode == Mode::Replace ? SW_SHOW : SW_HIDE);
    SetWindowTextW(window_, mode == Mode::Goto ? L"Go to Line" : L"Find");
    SetWindowTextW(queryEdit_, L"");
    SetWindowTextW(replaceEdit_, L"");

    RECT editorRect{};
    GetWindowRect(editor_, &editorRect);
    reposition(editorRect);

    ShowWindow(window_, SW_SHOW);
    SetForegroundWindow(window_);
    focusInput();
    InvalidateRect(window_, nullptr, TRUE);
}

void FindBar::hide() {
    if (!window_) return;
    ShowWindow(window_, SW_HIDE);
    SetFocus(editor_);
}

void FindBar::focusInput() {
    if (!queryEdit_) return;
    SetFocus(queryEdit_);
    SendMessageW(queryEdit_, EM_SETSEL, 0, -1);
}

void FindBar::findAgain(bool forward) {
    if (!queryEdit_ || query().empty()) return;
    findNext(forward);
}

void FindBar::setQuery(const std::wstring &text) {
    if (!queryEdit_) return;
    SetWindowTextW(queryEdit_, text.c_str());
    SendMessageW(queryEdit_, EM_SETSEL, 0, -1);
    updateMatchCount();
    InvalidateRect(window_, nullptr, TRUE);
}

void FindBar::reposition(const RECT &editorRect) {
    if (!window_) return;

    const int dpi = dpiOf(window_);
    auto S = [&](int v) { return MulDiv(v, dpi, 96); };

    const int width = S(kBarWidthDip);
    // Find/Goto: one 22 px input row. Replace: input + replace input + buttons.
    const int height = (mode_ == Mode::Replace)
                           ? S(kPaddingDip) * 2 + S(kRowHeightDip) + S(22) + S(22)
                           : S(kPaddingDip) * 2 + S(22);

    int x = editorRect.right - width - S(24);
    int y = editorRect.top + S(8);
    if (x < editorRect.left + S(8)) x = editorRect.left + S(8);

    SetWindowPos(window_, HWND_TOP, x, y, width, height, SWP_NOACTIVATE);
    applyLayout();
}

// Single source of truth for every rectangle in the widget. paint() and the
// hit test both consume this, so they cannot drift apart.
FindBar::Geometry FindBar::geometry() const {
    Geometry g{};
    RECT client{};
    GetClientRect(window_, &client);

    const int dpi = dpiOf(window_);
    auto S = [&](int v) { return MulDiv(v, dpi, 96); };

    const int pad = S(kPaddingDip);
    const int button = S(kButtonDip);
    const int rowHeight = S(kRowHeightDip);
    const int gap = S(2);

    // Buttons are laid out right to left: close, prev, next, regex, word, case.
    int x = client.right - pad - button;
    const int top = pad + (S(22) - button) / 2;

    g.close = {x, top, x + button, top + button};
    x -= button + gap;
    g.prev = {x, top, x + button, top + button};
    x -= button + gap;
    g.next = {x, top, x + button, top + button};
    x -= button + gap;
    g.regex = {x, top, x + button, top + button};
    x -= button + gap;
    g.word = {x, top, x + button, top + button};
    x -= button + gap;
    g.caseSensitive = {x, top, x + button, top + button};

    const int statusWidth = S(86);
    g.status = {g.caseSensitive.left - statusWidth - S(4), top, g.caseSensitive.left - S(4),
                top + button};

    g.query = {pad, pad, g.status.left - S(8), pad + S(22)};

    if (mode_ == Mode::Replace) {
        g.replace = {pad, pad + rowHeight, g.status.left - S(8), pad + rowHeight + S(22)};
        const int rowTop = pad + rowHeight + S(22) + S(4);
        g.replaceOne = {pad + S(74), rowTop, pad + S(150), rowTop + S(18)};
        g.replaceAll = {pad + S(158), rowTop, pad + S(240), rowTop + S(18)};
    }
    return g;
}

void FindBar::applyLayout() {
    if (!window_) return;
    const int dpi = dpiOf(window_);
    auto S = [&](int v) { return MulDiv(v, dpi, 96); };

    Geometry g = geometry();


    HFONT font = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Consolas");

    auto place = [&](HWND edit, const RECT &r) {
        // Inset by one pixel: paint() draws a 1 px border on the outer rect and
        // the child window would otherwise cover it.
        SetWindowPos(edit, nullptr, r.left + 1, r.top + 1, (r.right - r.left) - 2,
                     (r.bottom - r.top) - 2, SWP_NOZORDER);
        SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    };

    if (queryEdit_) place(queryEdit_, g.query);
    if (replaceEdit_) place(replaceEdit_, g.replace);
}

void FindBar::paint(HDC dc) {
    RECT client{};
    GetClientRect(window_, &client);
    const int dpi = dpiOf(window_);
    auto S = [&](int v) { return MulDiv(v, dpi, 96); };
    auto asRgb = [](Rgba c) { return RGB(c.r, c.g, c.b); };

    HBRUSH background = CreateSolidBrush(asRgb(theme_.widgetBackground));
    FillRect(dc, &client, background);
    DeleteObject(background);

    HPEN border = CreatePen(PS_SOLID, 1, asRgb(theme_.widgetBorder));
    HGDIOBJ oldPen = SelectObject(dc, border);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, client.left, client.top, client.right, client.bottom);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(border);

    SetBkMode(dc, TRANSPARENT);

    Geometry g = geometry();


    auto drawGlyph = [&](const RECT &box, const wchar_t *glyph, bool active) {
        if (active) {
            HBRUSH on = CreateSolidBrush(asRgb(theme_.listActiveSelectionBackground));
            FillRect(dc, &box, on);
            DeleteObject(on);
        }
        SetTextColor(dc, asRgb(active ? theme_.editorForeground : theme_.lineNumberForeground));
        RECT text = box;
        DrawTextW(dc, glyph, -1, &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    };

    drawGlyph(g.caseSensitive, L"Aa", caseSensitive_);
    drawGlyph(g.word, L"ab", wholeWord_);
    drawGlyph(g.regex, L".*", useRegex_);
    drawGlyph(g.next, L"\u2193", false);
    drawGlyph(g.prev, L"\u2191", false);
    drawGlyph(g.close, L"\u2715", false);

    if (!status_.empty()) {
        RECT text = g.status;
        SetTextColor(dc, asRgb(statusIsError_ ? Rgba{244, 135, 113, 255}
                                              : theme_.lineNumberForeground));
        DrawTextW(dc, status_.c_str(), -1, &text, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    if (mode_ == Mode::Replace) {
        SetTextColor(dc, asRgb(theme_.lineNumberForeground));
        RECT one = g.replaceOne;
        RECT all = g.replaceAll;
        DrawTextW(dc, L"Replace", -1, &one, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        DrawTextW(dc, L"Replace All", -1, &all, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }
}
// ---------------------------------------------------------------- search

std::string FindBar::query() const {
    wchar_t buffer[512]{};
    GetWindowTextW(queryEdit_, buffer, 512);
    if (!buffer[0]) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, buffer, -1, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n > 0 ? n - 1 : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, buffer, -1, out.data(), n, nullptr, nullptr);
    return out;
}

int FindBar::runSearch(long long from, bool forward, long long *matchStart, long long *matchEnd) const {
    const std::string needle = query();
    if (needle.empty()) return -1;

    int flags = 0;
    if (caseSensitive_) flags |= SCFIND_MATCHCASE;
    if (wholeWord_) flags |= SCFIND_WHOLEWORD;
    if (useRegex_) flags |= SCFIND_REGEXP | SCFIND_CXX11REGEX;
    SendMessageW(editor_, SCI_SETSEARCHFLAGS, static_cast<WPARAM>(flags), 0);

    const long long length = SendMessageW(editor_, SCI_GETLENGTH, 0, 0);
    long long start = 0, end = length;
    if (forward) {
        start = std::max<long long>(0, std::min(from, length));
        end = length;
    } else {
        start = 0;
        end = std::max<long long>(0, std::min(from, length));
    }

    SendMessageW(editor_, SCI_SETTARGETRANGE, static_cast<WPARAM>(start),
                 static_cast<LPARAM>(end));
    long long hit = SendMessageW(editor_, SCI_SEARCHINTARGET,
                                 static_cast<WPARAM>(needle.size()),
                                 reinterpret_cast<LPARAM>(needle.c_str()));
    if (hit < 0) return -1;

    *matchStart = hit;
    *matchEnd = static_cast<long long>(SendMessageW(editor_, SCI_GETTARGETEND, 0, 0));
    return 0;
}

void FindBar::findNext(bool forward) {
    if (query().empty()) return;

    const long long caret = SendMessageW(editor_, SCI_GETCURRENTPOS, 0, 0);
    const long long selEnd = SendMessageW(editor_, SCI_GETSELECTIONEND, 0, 0);
    const long long selStart = SendMessageW(editor_, SCI_GETSELECTIONSTART, 0, 0);

    long long matchStart = 0, matchEnd = 0;
    long long origin = forward ? selEnd : selStart;
    if (runSearch(origin, forward, &matchStart, &matchEnd) != 0) {
        // Wrap around, the way VS Code does.
        origin = forward ? 0 : SendMessageW(editor_, SCI_GETLENGTH, 0, 0);
        if (runSearch(origin, forward, &matchStart, &matchEnd) != 0) {
            status_ = L"No results";
            statusIsError_ = true;
            InvalidateRect(window_, nullptr, TRUE);
            return;
        }
        status_ = L"Wrapped";
        statusIsError_ = false;
    } else {
        status_.clear();
    }

    SendMessageW(editor_, SCI_SETSEL, static_cast<WPARAM>(matchStart),
                 static_cast<LPARAM>(matchEnd));
    SendMessageW(editor_, SCI_SCROLLCARET, 0, 0);
    (void)caret;

    updateMatchCount();
    InvalidateRect(window_, nullptr, TRUE);
}

int FindBar::countMatches() const {
    if (query().empty()) return 0;
    const long long length = SendMessageW(editor_, SCI_GETLENGTH, 0, 0);
    long long from = 0;
    int count = 0;
    constexpr int kLimit = 20000;
    while (count < kLimit) {
        long long start = 0, end = 0;
        if (runSearch(from, true, &start, &end) != 0) break;
        ++count;
        from = (end > from) ? end : from + 1;
        if (from >= length) break;
    }
    return count;
}

void FindBar::updateMatchCount() {
    matchCount_ = countMatches();
    if (matchCount_ == 0) {
        status_ = L"No results";
        statusIsError_ = true;
    } else if (matchCount_ > 0) {
        status_ = std::to_wstring(matchCount_) + L" matches";
        statusIsError_ = false;
    }
}

// ---------------------------------------------------------------- replace

void FindBar::replaceOne() {
    if (query().empty()) return;

    const long long selStart = SendMessageW(editor_, SCI_GETSELECTIONSTART, 0, 0);
    const long long selEnd = SendMessageW(editor_, SCI_GETSELECTIONEND, 0, 0);
    if (selStart == selEnd) {
        findNext(true);
        return;
    }

    wchar_t buffer[512]{};
    GetWindowTextW(replaceEdit_, buffer, 512);
    int n = WideCharToMultiByte(CP_UTF8, 0, buffer, -1, nullptr, 0, nullptr, nullptr);
    std::string replacement(static_cast<size_t>(n > 0 ? n - 1 : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, buffer, -1, replacement.data(), n, nullptr, nullptr);

    SendMessageW(editor_, SCI_SETTARGETRANGE, static_cast<WPARAM>(selStart),
                 static_cast<LPARAM>(selEnd));
    SendMessageW(editor_, SCI_REPLACETARGET, static_cast<WPARAM>(replacement.size()),
                 reinterpret_cast<LPARAM>(replacement.c_str()));
    findNext(true);
}

void FindBar::replaceAll() {
    if (query().empty()) return;

    wchar_t buffer[512]{};
    GetWindowTextW(replaceEdit_, buffer, 512);
    int n = WideCharToMultiByte(CP_UTF8, 0, buffer, -1, nullptr, 0, nullptr, nullptr);
    std::string replacement(static_cast<size_t>(n > 0 ? n - 1 : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, buffer, -1, replacement.data(), n, nullptr, nullptr);

    SendMessageW(editor_, SCI_BEGINUNDOACTION, 0, 0);
    long long from = 0;
    int replaced = 0;
    for (;;) {
        long long start = 0, end = 0;
        if (runSearch(from, true, &start, &end) != 0) break;
        SendMessageW(editor_, SCI_SETTARGETRANGE, static_cast<WPARAM>(start),
                     static_cast<LPARAM>(end));
        SendMessageW(editor_, SCI_REPLACETARGET, static_cast<WPARAM>(replacement.size()),
                     reinterpret_cast<LPARAM>(replacement.c_str()));
        from = start + static_cast<long long>(replacement.size());
        if (++replaced > 100000) break;
    }
    SendMessageW(editor_, SCI_ENDUNDOACTION, 0, 0);

    status_ = std::to_wstring(replaced) + L" replaced";
    statusIsError_ = false;
    matchCount_ = -1;
    InvalidateRect(window_, nullptr, TRUE);
}

void FindBar::gotoLine() {
    wchar_t buffer[64]{};
    GetWindowTextW(queryEdit_, buffer, 64);
    int line = _wtoi(buffer);
    const long long lines = SendMessageW(editor_, SCI_GETLINECOUNT, 0, 0);
    if (line < 1 || line > lines) {
        status_ = L"Out of range";
        statusIsError_ = true;
        InvalidateRect(window_, nullptr, TRUE);
        return;
    }
    SendMessageW(editor_, SCI_GOTOLINE, static_cast<WPARAM>(line - 1), 0);
    SendMessageW(editor_, SCI_SCROLLCARET, 0, 0);
    hide();
}

// ---------------------------------------------------------------- messages

LRESULT CALLBACK FindBar::windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto *self = static_cast<FindBar *>(
            reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->window_ = hwnd;
        return TRUE;
    }
    auto *self = reinterpret_cast<FindBar *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

LRESULT FindBar::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(window_, &ps);
            paint(dc);
            EndPaint(window_, &ps);
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, RGB(theme_.editorForeground.r, theme_.editorForeground.g,
                                 theme_.editorForeground.b));
            SetBkColor(dc, RGB(theme_.widgetBackground.r, theme_.widgetBackground.g,
                               theme_.widgetBackground.b));
            static HBRUSH editBrush = nullptr;
            if (editBrush) DeleteObject(editBrush);
            editBrush = CreateSolidBrush(RGB(theme_.widgetBackground.r, theme_.widgetBackground.g,
                                             theme_.widgetBackground.b));
            return reinterpret_cast<LRESULT>(editBrush);
        }
        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            const int code = HIWORD(wParam);
            if (id == kIdQuery && code == EN_CHANGE) {
                // Debounce: counting matches on every keystroke is wasteful on
                // large documents.
                SetTimer(window_, kIdDebounce, 120, nullptr);
                return 0;
            }
            if (id == 1 && code == BN_CLICKED) {
                // Enter in the query box.
            }
            return 0;
        }
        case kMsgEnter:
            if (mode_ == Mode::Goto) {
                gotoLine();
            } else {
                findNext(wParam == 0);
            }
            return 0;
        case kMsgEscape:
            hide();
            return 0;
        case WM_TIMER:
            if (wParam == kIdDebounce) {
                KillTimer(window_, kIdDebounce);
                if (mode_ != Mode::Goto) updateMatchCount();
                InvalidateRect(window_, nullptr, TRUE);
            }
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                hide();
                return 0;
            }
            return 0;
        case WM_LBUTTONDOWN: {
            const Geometry g = geometry();
            const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            auto hit = [&](const RECT &r) {
                return pt.x >= r.left && pt.x <= r.right && pt.y >= r.top && pt.y <= r.bottom;
            };

            if (hit(g.close)) { hide(); return 0; }
            if (hit(g.prev)) { findNext(false); return 0; }
            if (hit(g.next)) { findNext(true); return 0; }
            if (hit(g.regex)) { useRegex_ = !useRegex_; updateMatchCount(); InvalidateRect(window_, nullptr, TRUE); return 0; }
            if (hit(g.word)) { wholeWord_ = !wholeWord_; updateMatchCount(); InvalidateRect(window_, nullptr, TRUE); return 0; }
            if (hit(g.caseSensitive)) { caseSensitive_ = !caseSensitive_; updateMatchCount(); InvalidateRect(window_, nullptr, TRUE); return 0; }
            if (mode_ == Mode::Replace) {
                if (hit(g.replaceOne)) { replaceOne(); return 0; }
                if (hit(g.replaceAll)) { replaceAll(); return 0; }
            }
            // Clicking the empty area of the bar keeps it open but drops focus
            // back to the query box.
            focusInput();
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) {
                // Clicking outside closes the widget, like VS Code, but moving
                // focus to our own edit control must not.
                HWND active = GetActiveWindow();
                if (active != window_ && !IsChild(window_, active)) hide();
            }
            return 0;
        case WM_DESTROY:
            window_ = nullptr;
            return 0;
    }
    return DefWindowProcW(window_, msg, wParam, lParam);
}

}  // namespace nc
