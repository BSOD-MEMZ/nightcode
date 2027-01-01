#include "findbar.hpp"

#include <commctrl.h>
#include <shlwapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <iterator>

#include "ILexer.h"
#include "Scintilla.h"
#include "i18n.hpp"
#include "icons.hpp"
#include "textcase.hpp"
#include "widgets.hpp"
#include "wincompat.hpp"

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NC_FindBar";
constexpr int kIdQuery = 1001;
constexpr int kIdReplace = 1002;
constexpr int kIdDebounce = 1;

// VS Code editor find widget geometry (simpleFindWidget.css / findWidget.ts).
constexpr int kWidthDip = 419;
constexpr int kPaddingDip = 4;
constexpr int kInputHeightDip = 25;
constexpr int kButtonDip = 20;
constexpr int kCountWidthDip = 64;
constexpr int kIndicator = 10;  // 8/9 are diagnostics

enum ButtonId { kCase = 0, kWord = 1, kRegex = 2, kPrev = 3, kNext = 4, kClose = 5,
                kReplaceOne = 6, kReplaceAll = 7, kPreserveCase = 8 };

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

std::wstring selectionText(HWND editor) {
    const long long start = SendMessageW(editor, SCI_GETSELECTIONSTART, 0, 0);
    const long long end = SendMessageW(editor, SCI_GETSELECTIONEND, 0, 0);
    if (end <= start || end - start > 256) return {};
    std::string utf8(static_cast<size_t>(end - start) + 1, '\0');
    Sci_TextRange range{};
    range.chrg.cpMin = static_cast<Sci_PositionCR>(start);
    range.chrg.cpMax = static_cast<Sci_PositionCR>(end);
    range.lpstrText = utf8.data();
    SendMessageW(editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
    utf8.resize(std::char_traits<char>::length(utf8.c_str()));
    if (utf8.find('\n') != std::string::npos || utf8.find('\r') != std::string::npos) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(),
                                           static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring result(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), result.data(),
                        length);
    return result;
}

}  // namespace

FindBar::~FindBar() {
    destroyFonts();
    if (editBrush_) DeleteObject(editBrush_);
    if (memDC_) {
        if (memOld_) SelectObject(memDC_, memOld_);
        DeleteDC(memDC_);
    }
    if (memBitmap_) DeleteObject(memBitmap_);
    if (window_) DestroyWindow(window_);
}

void FindBar::destroyFonts() {
    for (HFONT *font : {&uiFont_, &smallFont_, &monoFont_}) {
        if (*font) {
            DeleteObject(*font);
            *font = nullptr;
        }
    }
}

void FindBar::ensureFonts() {
    destroyFonts();
    const wchar_t *family = uiFontFamily();
    auto make = [this](int sizePx, int weight, const wchar_t *fontFamily) {
        return CreateFontW(-MulDiv(sizePx, dpi_, 96), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, fontFamily);
    };
    uiFont_ = make(theme_.uiFontSizePx, FW_NORMAL, family);
    smallFont_ = make(11, FW_NORMAL, family);
    monoFont_ = make(theme_.editorFontSizePx, FW_NORMAL, L"Consolas");
}

bool FindBar::create(HWND owner, HWND editor) {
    if (window_) return true;
    owner_ = owner;
    editor_ = editor;
    dpi_ = owner ? static_cast<int>(wincompat::dpiForWindow(owner)) : 96;
    if (dpi_ <= 0) dpi_ = 96;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = &FindBar::windowProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    window_ = CreateWindowExW(WS_EX_TOOLWINDOW, kClassName, L"", WS_POPUP | WS_CLIPSIBLINGS,
                              0, 0, 0, 0, owner, nullptr, GetModuleHandleW(nullptr), this);
    if (!window_) return false;
    ensureFonts();

    auto makeEdit = [&](int id) {
        HWND edit = CreateWindowExW(0, L"EDIT", L"",
                                    WS_CHILD | ES_AUTOHSCROLL | ES_LEFT, 0, 0, 10, 10, window_,
                                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                    GetModuleHandleW(nullptr), nullptr);
        if (edit) {
            SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(monoFont_), TRUE);
            SendMessageW(edit, EM_SETLIMITTEXT, 512, 0);
            SetWindowLongPtrW(edit, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        }
        return edit;
    };
    queryEdit_ = makeEdit(kIdQuery);
    replaceEdit_ = makeEdit(kIdReplace);
    if (queryEdit_) {
        oldQueryProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
            queryEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&FindBar::editProc)));
    }
    if (replaceEdit_) {
        oldReplaceProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
            replaceEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&FindBar::editProc)));
        ShowWindow(replaceEdit_, SW_HIDE);
    }
    setupIndicator();
    ShowWindow(window_, SW_HIDE);
    return true;
}

void FindBar::setEditor(HWND editor) {
    if (editor == editor_) return;
    if (visible()) {
        ShowWindow(window_, SW_HIDE);
        clearHighlights();
    }
    editor_ = editor;
    setupIndicator();
}

void FindBar::setTheme(const Theme &theme) {
    theme_ = theme;
    ensureFonts();
    if (queryEdit_) {
        SendMessageW(queryEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(monoFont_), TRUE);
        InvalidateRect(queryEdit_, nullptr, TRUE);
    }
    if (replaceEdit_) {
        SendMessageW(replaceEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(monoFont_), TRUE);
        InvalidateRect(replaceEdit_, nullptr, TRUE);
    }
    if (editBrush_) {
        DeleteObject(editBrush_);
        editBrush_ = nullptr;
    }
    setupIndicator();
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void FindBar::setupIndicator() {
    if (!editor_) return;
    SendMessageW(editor_, SCI_INDICSETSTYLE, kIndicator, INDIC_ROUNDBOX);
    SendMessageW(editor_, SCI_INDICSETFORE, kIndicator, theme_.findMatchHighlight.colorref());
    SendMessageW(editor_, SCI_INDICSETALPHA, kIndicator, 80);
    SendMessageW(editor_, SCI_INDICSETOUTLINEALPHA, kIndicator, 120);
}

FindBar::Geometry FindBar::geometry() const {
    Geometry g{};
    RECT client{};
    GetClientRect(window_, &client);

    auto S = [this](int value) { return MulDiv(value, dpi_, 96); };
    const int padding = S(kPaddingDip);
    const int inputHeight = S(kInputHeightDip);
    const int button = S(kButtonDip);

    const int top = padding;
    const int buttonTop = top + (inputHeight - button) / 2;
    int right = client.right - padding;
    g.close = {right - button, buttonTop, right, buttonTop + button};
    right -= button + S(2);
    g.next = {right - button, buttonTop, right, buttonTop + button};
    right -= button + S(2);
    g.prev = {right - button, buttonTop, right, buttonTop + button};
    right -= button + S(4);
    g.count = {right - S(kCountWidthDip), buttonTop, right, buttonTop + button};
    const int inputRight = g.count.left - S(4);

    // Toggles sit inside the query input's right edge, vertically centred.
    int toggle = inputRight - S(2) - button;
    g.regex = {toggle, buttonTop, toggle + button, buttonTop + button};
    toggle -= button + S(2);
    g.word = {toggle, buttonTop, toggle + button, buttonTop + button};
    toggle -= button + S(2);
    g.caseSensitive = {toggle, buttonTop, toggle + button, buttonTop + button};

    g.query = {padding, top, inputRight, top + inputHeight};

    if (mode_ == Mode::Replace) {
        const int row = top + inputHeight + S(2);
        const int rowBtnTop = row + (inputHeight - button) / 2;
        right = client.right - padding;
        g.replaceAll = {right - button, rowBtnTop, right, rowBtnTop + button};
        right -= button + S(2);
        g.replaceOne = {right - button, rowBtnTop, right, rowBtnTop + button};
        right -= button + S(4);
        // VS Code puts the preserve-case toggle inside the replace input's right edge.
        g.replace = {padding, row, right, row + inputHeight};
        g.preserveCase = {g.replace.right - S(2) - button, rowBtnTop,
                          g.replace.right - S(2), rowBtnTop + button};
    }
    return g;
}

void FindBar::applyLayout() {
    if (!window_) return;
    Geometry g = geometry();
    const int dpi = dpi_;
    auto S = [dpi](int value) { return MulDiv(value, dpi, 96); };

    int lineH = S(16);
    if (monoFont_) {
        HDC dc = GetDC(window_);
        if (dc) {
            HGDIOBJ old = SelectObject(dc, monoFont_);
            TEXTMETRICW tm{};
            if (GetTextMetricsW(dc, &tm) && tm.tmHeight > 0) lineH = tm.tmHeight;
            SelectObject(dc, old);
            ReleaseDC(window_, dc);
        }
    }

    auto place = [&](HWND edit, const RECT &rect, bool visible) {
        if (!edit) return;
        const int innerH = std::max<int>(1, (rect.bottom - rect.top) - 2);
        const int editH = std::min(innerH, lineH);
        const int editTop = rect.top + 1 + (innerH - editH) / 2;
        SetWindowPos(edit, nullptr, rect.left + 1, editTop,
                     std::max<int>(1, (rect.right - rect.left) - 2), editH,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(S(6), S(2)));
        ShowWindow(edit, visible ? SW_SHOW : SW_HIDE);
    };
    // The query EDIT stops before the toggles; the replace EDIT stops before preserve-case.
    RECT queryEditRect = g.query;
    queryEditRect.right = g.caseSensitive.left - S(2);
    place(queryEdit_, queryEditRect, true);
    RECT replaceEditRect = g.replace;
    if (mode_ == Mode::Replace) replaceEditRect.right = g.preserveCase.left - S(2);
    place(replaceEdit_, replaceEditRect, mode_ == Mode::Replace);

    RECT client{};
    GetClientRect(window_, &client);
    HRGN region = CreateRoundRectRgn(0, 0, client.right + 1, client.bottom + 1, S(8), S(8));
    SetWindowRgn(window_, region, TRUE);
}

// ---------------------------------------------------------------- show/hide

bool FindBar::visible() const { return window_ && IsWindowVisible(window_); }

void FindBar::show(Mode mode) {
    if (!window_ || !editor_) return;
    const bool wasVisible = visible();
    mode_ = mode;

    RECT editorRect{};
    GetWindowRect(editor_, &editorRect);
    const long long selStart = SendMessageW(editor_, SCI_GETSELECTIONSTART, 0, 0);
    const long long selEnd = SendMessageW(editor_, SCI_GETSELECTIONEND, 0, 0);
    searchAnchor_ = selStart;
    // "find in selection" (Alt+L) starts from what is selected right now.
    searchStart_ = selStart;
    searchEnd_ = selEnd > selStart ? selEnd : -1;

    if (!wasVisible) {
        if (mode_ == Mode::Goto) {
            const long long line = SendMessageW(editor_, SCI_LINEFROMPOSITION,
                                                static_cast<WPARAM>(selStart), 0);
            wchar_t buffer[32]{};
            _snwprintf_s(buffer, std::size(buffer), _TRUNCATE, L"%lld", line + 1);
            SetWindowTextW(queryEdit_, buffer);
        } else {
            const std::wstring selected = selectionText(editor_);
            if (!selected.empty()) SetWindowTextW(queryEdit_, selected.c_str());
        }
    }

    applyLayout();
    reposition(editorRect);
    ShowWindow(window_, SW_SHOW);
    SetWindowPos(window_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetForegroundWindow(window_);
    SetFocus(queryEdit_);
    SendMessageW(queryEdit_, EM_SETSEL, 0, -1);

    clearHighlights();
    matches_.clear();
    current_ = -1;
    if (mode_ == Mode::Goto) {
        updateCountText();
    } else if (!query().empty()) {
        refreshMatches(true);
    } else {
        updateCountText();
    }
    InvalidateRect(window_, nullptr, TRUE);
    // A child overlay shown on top of the Scintilla child is not guaranteed to
    // receive its first WM_PAINT before the next shell frame; force it or the
    // widget stays invisible until something else invalidates it.
    RedrawWindow(window_, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
}

void FindBar::setQuery(const std::wstring &text) {
    if (!queryEdit_) return;
    SetWindowTextW(queryEdit_, text.c_str());
    SendMessageW(queryEdit_, EM_SETSEL, 0, -1);
    if (visible()) refreshMatches(true);
}

void FindBar::hide() {
    if (!window_ || !visible()) return;
    ShowWindow(window_, SW_HIDE);
    clearHighlights();
    KillTimer(window_, kIdDebounce);
    if (owner_) SetForegroundWindow(owner_);
    if (editor_) SetFocus(editor_);
}

void FindBar::toggle(Mode mode) {
    if (visible() && mode_ == mode) {
        hide();
    } else {
        show(mode);
    }
}

void FindBar::reposition(const RECT &editorRect) {
    if (!window_) return;
    const RECT client = editorRect;  // screen coordinates: the widget is a popup now
    const int dpi = dpi_;
    auto S = [dpi](int value) { return MulDiv(value, dpi, 96); };

    const int width = std::max<int>(S(300),
                                    std::min<int>(S(kWidthDip), client.right - client.left - S(24)));
    const int height = S(kPaddingDip) * 2 + S(kInputHeightDip) +
                       (mode_ == Mode::Replace ? S(kInputHeightDip) + S(2) : 0);
    int x = client.right - width - S(24);
    if (x < client.left + S(8)) x = client.left + S(8);
    const int y = client.top + S(8);
    SetWindowPos(window_, HWND_TOP, x, y, width, height, SWP_NOACTIVATE);
    applyLayout();
}

void FindBar::focusInput() {
    if (!queryEdit_) return;
    SetFocus(queryEdit_);
    SendMessageW(queryEdit_, EM_SETSEL, 0, -1);
}

// ---------------------------------------------------------------- search

std::string FindBar::query() const {
    if (!queryEdit_) return {};
    wchar_t buffer[512]{};
    const int length = GetWindowTextW(queryEdit_, buffer, static_cast<int>(std::size(buffer)));
    if (length <= 0) return {};
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, buffer, length, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, buffer, length, out.data(), bytes, nullptr, nullptr);
    return out;
}

std::string FindBar::replacement() const {
    if (!replaceEdit_) return {};
    wchar_t buffer[512]{};
    const int length = GetWindowTextW(replaceEdit_, buffer, static_cast<int>(std::size(buffer)));
    if (length <= 0) return {};
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, buffer, length, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, buffer, length, out.data(), bytes, nullptr, nullptr);
    return out;
}

int FindBar::flags() const {
    int value = 0;
    if (caseSensitive_) value |= SCFIND_MATCHCASE;
    if (wholeWord_) value |= SCFIND_WHOLEWORD;
    if (useRegex_) value |= SCFIND_REGEXP | SCFIND_CXX11REGEX;
    return value;
}

void FindBar::clearHighlights() {
    if (!editor_ || highlightStart_ < 0) return;
    SendMessageW(editor_, SCI_SETINDICATORCURRENT, kIndicator, 0);
    SendMessageW(editor_, SCI_INDICATORCLEARRANGE, static_cast<WPARAM>(highlightStart_),
                 static_cast<LPARAM>(highlightEnd_ - highlightStart_));
    highlightStart_ = -1;
    highlightEnd_ = -1;
}

void FindBar::refreshMatches(bool selectNearest) {
    if (!editor_ || searching_) return;
    searching_ = true;
    clearHighlights();
    matches_.clear();
    current_ = -1;

    const std::string needle = query();
    if (!needle.empty() && mode_ != Mode::Goto) {
        SendMessageW(editor_, SCI_SETSEARCHFLAGS, flags(), 0);
        const long long length = SendMessageW(editor_, SCI_GETLENGTH, 0, 0);
        documentLengthAtSearch_ = length;
        // "find in selection" (Alt+L) restricts the target range to the selection
        // captured when the widget opened; otherwise the whole document is searched.
        long long from = 0;
        long long limit = length;
        if (inSelection_) {
            from = std::clamp<long long>(searchStart_, 0, length);
            const long long end = searchEnd_ < 0 ? length : searchEnd_;
            limit = std::clamp<long long>(end, from, length);
        }
        constexpr int kLimit = 20000;
        SendMessageW(editor_, SCI_SETINDICATORCURRENT, kIndicator, 0);
        while (static_cast<int>(matches_.size()) < kLimit) {
            SendMessageW(editor_, SCI_SETTARGETRANGE, static_cast<WPARAM>(from),
                         static_cast<LPARAM>(limit));
            const long long hit = SendMessageW(editor_, SCI_SEARCHINTARGET,
                                               static_cast<WPARAM>(needle.size()),
                                               reinterpret_cast<LPARAM>(needle.c_str()));
            if (hit < 0) break;
            const long long end = SendMessageW(editor_, SCI_GETTARGETEND, 0, 0);
            if (end <= hit) break;  // zero-length regex match: stop instead of looping
            matches_.push_back(Match{hit, end});
            SendMessageW(editor_, SCI_INDICATORFILLRANGE, static_cast<WPARAM>(hit),
                         static_cast<LPARAM>(end - hit));
            from = end;
            if (from >= limit) break;
        }
        if (!matches_.empty()) {
            highlightStart_ = matches_.front().start;
            highlightEnd_ = matches_.back().end;
        }
    }

    if (!matches_.empty()) {
        const long long selStart = SendMessageW(editor_, SCI_GETSELECTIONSTART, 0, 0);
        const long long selEnd = SendMessageW(editor_, SCI_GETSELECTIONEND, 0, 0);
        int chosen = -1;
        for (size_t i = 0; i < matches_.size(); ++i) {
            if (matches_[i].start == selStart && matches_[i].end == selEnd) {
                chosen = static_cast<int>(i);
                break;
            }
        }
        if (chosen < 0) {
            const long long anchor = (searchAnchor_ >= 0) ? searchAnchor_ : selStart;
            for (size_t i = 0; i < matches_.size(); ++i) {
                if (matches_[i].start >= anchor) {
                    chosen = static_cast<int>(i);
                    break;
                }
            }
            if (chosen < 0) chosen = 0;
        }
        if (selectNearest && mode_ != Mode::Goto) {
            selectMatch(chosen);
        } else {
            current_ = chosen;
        }
    }
    searching_ = false;
    updateCountText();
    if (window_) InvalidateRect(window_, nullptr, FALSE);
}

void FindBar::selectMatch(int index) {
    if (index < 0 || index >= static_cast<int>(matches_.size())) return;
    current_ = index;
    const Match &match = matches_[static_cast<size_t>(index)];
    SendMessageW(editor_, SCI_SETSEL, static_cast<WPARAM>(match.start),
                 static_cast<LPARAM>(match.end));
    SendMessageW(editor_, SCI_SCROLLCARET, 0, 0);
    updateCountText();
}

void FindBar::updateCountText() {
    countIsError_ = false;
    if (mode_ == Mode::Goto) {
        countText_.clear();
        return;
    }
    if (query().empty()) {
        countText_.clear();
        return;
    }
    if (matches_.empty()) {
        countText_ = T(Str::NoResults);
        countIsError_ = true;
        return;
    }
    wchar_t buffer[64]{};
    _snwprintf_s(buffer, std::size(buffer), _TRUNCATE, T(Str::FindMatchCount),
                 current_ >= 0 ? current_ + 1 : 1, static_cast<int>(matches_.size()));
    countText_ = buffer;
}

void FindBar::findNext(bool forward) {
    if (!editor_ || query().empty()) return;
    // A search that the user actually ran (Enter / F3 / the arrows) enters the
    // query history, not every keystroke while typing.
    rememberQuery();
    const long long length = SendMessageW(editor_, SCI_GETLENGTH, 0, 0);
    if (matches_.empty() || documentLengthAtSearch_ != length) {
        refreshMatches(false);
    }
    if (matches_.empty()) return;
    const int count = static_cast<int>(matches_.size());
    if (current_ < 0) {
        const long long selection = SendMessageW(editor_, SCI_GETSELECTIONSTART, 0, 0);
        current_ = 0;
        for (int i = 0; i < count; ++i) {
            if (matches_[static_cast<size_t>(i)].start >= selection) {
                current_ = i;
                break;
            }
        }
    } else {
        current_ = (current_ + (forward ? 1 : count - 1)) % count;
    }
    selectMatch(current_);
}

void FindBar::findAgain(bool forward) {
    if (!visible()) {
        // Keep the last query but search without showing the widget (F3).
        if (query().empty()) return;
    }
    findNext(forward);
}

void FindBar::onEditorUpdate() {
    if (!visible() || mode_ == Mode::Goto || query().empty()) return;
    const long long length = SendMessageW(editor_, SCI_GETLENGTH, 0, 0);
    if (length == documentLengthAtSearch_) return;
    // The document changed under the widget: refresh highlights and the count,
    // but do not move the selection.
    refreshMatches(false);
}

// ---------------------------------------------------------------- replace

// Defined below; declared here because replaceOne() uses it first.
static std::string editorRangeText(HWND editor, long long start, long long end);

void FindBar::replaceOne() {
    if (!editor_ || query().empty()) return;
    long long start = SendMessageW(editor_, SCI_GETSELECTIONSTART, 0, 0);
    long long end = SendMessageW(editor_, SCI_GETSELECTIONEND, 0, 0);
    if (start == end) {
        findNext(true);
        return;
    }

    std::string with = replacement();
    if (preserveCase_ && !useRegex_) {
        with = applyPreserveCase(editorRangeText(editor_, start, end), with);
    }
    SendMessageW(editor_, SCI_SETTARGETRANGE, static_cast<WPARAM>(start),
                 static_cast<LPARAM>(end));
    if (useRegex_) {
        SendMessageW(editor_, SCI_REPLACETARGETRE, static_cast<WPARAM>(with.size()),
                     reinterpret_cast<LPARAM>(with.c_str()));
    } else {
        SendMessageW(editor_, SCI_REPLACETARGET, static_cast<WPARAM>(with.size()),
                     reinterpret_cast<LPARAM>(with.c_str()));
    }
    const long long caret = start + static_cast<long long>(with.size());
    refreshMatches(false);
    if (matches_.empty()) {
        updateCountText();
        return;
    }
    int next = 0;
    for (int i = 0; i < static_cast<int>(matches_.size()); ++i) {
        if (matches_[static_cast<size_t>(i)].start >= caret) {
            next = i;
            break;
        }
    }
    selectMatch(next);
    InvalidateRect(window_, nullptr, FALSE);
}

// Text of `[start, end)` from the editor, as UTF-8 bytes.
static std::string editorRangeText(HWND editor, long long start, long long end) {
    if (!editor || end <= start) return {};
    std::string text(static_cast<size_t>(end - start), '\0');
    Sci_TextRange range{};
    range.chrg.cpMin = static_cast<Sci_PositionCR>(start);
    range.chrg.cpMax = static_cast<Sci_PositionCR>(end);
    range.lpstrText = text.data();
    SendMessageW(editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
    return text;
}

// The rule lives in textcase.hpp so replace-in-files applies exactly the same one.
std::string FindBar::applyPreserveCase(const std::string &matched,
                                       const std::string &replacement) {
    return nc::applyPreserveCase(matched, replacement);
}

/// VS Code's preserveCase rule (findController.ts `applyPreserveCase`): all-caps
/// match -> all-caps replacement, Capitalised match -> capitalised replacement,
/// otherwise lower case. ASCII only, which is what the editor can fold without a
/// locale-sensitive case table.
std::string FindBar::preserveCaseFor(const std::string &matched,
                                     const std::string &replacement) {
    return applyPreserveCase(matched, replacement);
}

void FindBar::setReplacementText(const std::wstring &text) {
    if (replaceEdit_) SetWindowTextW(replaceEdit_, text.c_str());
}

void FindBar::replaceAll() {
    if (!editor_ || query().empty()) return;
    refreshMatches(false);
    if (matches_.empty()) {
        updateCountText();
        return;
    }

    const std::string with = replacement();
    SendMessageW(editor_, SCI_BEGINUNDOACTION, 0, 0);
    int replaced = 0;
    // Reverse order keeps every earlier match offset valid while replacing.
    for (int i = static_cast<int>(matches_.size()) - 1; i >= 0; --i) {
        const Match &match = matches_[static_cast<size_t>(i)];
        // With preserveCase the replacement text depends on the matched text, so
        // each match gets its own variant; the match is read before it is replaced
        // and the reverse order keeps the offsets valid.
        std::string text = with;
        if (preserveCase_ && !useRegex_) {
            text = applyPreserveCase(editorRangeText(editor_, match.start, match.end), with);
        }
        SendMessageW(editor_, SCI_SETTARGETRANGE, static_cast<WPARAM>(match.start),
                     static_cast<LPARAM>(match.end));
        if (useRegex_) {
            SendMessageW(editor_, SCI_REPLACETARGETRE, static_cast<WPARAM>(text.size()),
                         reinterpret_cast<LPARAM>(text.c_str()));
        } else {
            SendMessageW(editor_, SCI_REPLACETARGET, static_cast<WPARAM>(text.size()),
                         reinterpret_cast<LPARAM>(text.c_str()));
        }
        ++replaced;
    }
    SendMessageW(editor_, SCI_ENDUNDOACTION, 0, 0);
    clearHighlights();
    matches_.clear();
    current_ = -1;
    wchar_t buffer[64]{};
    _snwprintf_s(buffer, std::size(buffer), _TRUNCATE, T(Str::Replaced), replaced);
    countText_ = buffer;
    countIsError_ = false;
    InvalidateRect(window_, nullptr, FALSE);
}

void FindBar::gotoLine() {
    wchar_t buffer[64]{};
    GetWindowTextW(queryEdit_, buffer, 64);
    const int line = _wtoi(buffer);
    const long long lines = SendMessageW(editor_, SCI_GETLINECOUNT, 0, 0);
    if (line < 1 || line > lines) {
        countText_ = T(Str::OutOfRange);
        countIsError_ = true;
        InvalidateRect(window_, nullptr, TRUE);
        return;
    }
    SendMessageW(editor_, SCI_GOTOLINE, static_cast<WPARAM>(line - 1), 0);
    SendMessageW(editor_, SCI_SCROLLCARET, 0, 0);
    hide();
}

void FindBar::toggleCaseSensitive() {
    caseSensitive_ = !caseSensitive_;
    refreshMatches(true);
}

void FindBar::toggleWholeWord() {
    wholeWord_ = !wholeWord_;
    refreshMatches(true);
}

void FindBar::toggleRegex() {
    useRegex_ = !useRegex_;
    refreshMatches(true);
}

void FindBar::togglePreserveCase() {
    preserveCase_ = !preserveCase_;
    InvalidateRect(window_, nullptr, FALSE);
}

void FindBar::toggleInSelection() {
    inSelection_ = !inSelection_;
    // Capture the current selection the first time it is switched on, so the scope
    // is what the user selected when they asked, not whatever is selected later.
    if (inSelection_ && editor_) {
        const long long start = SendMessageW(editor_, SCI_GETSELECTIONSTART, 0, 0);
        const long long end = SendMessageW(editor_, SCI_GETSELECTIONEND, 0, 0);
        if (end > start) {
            searchStart_ = start;
            searchEnd_ = end;
        } else if (searchEnd_ < 0) {
            // No selection: keep the previous scope rather than searching nothing.
            searchStart_ = 0;
            searchEnd_ = -1;
        }
    }
    refreshMatches(true);
    InvalidateRect(window_, nullptr, FALSE);
}

void FindBar::setSearchScope(long long start, long long end) {
    searchStart_ = start;
    searchEnd_ = end;
}

// The query text changed from code (not from the EDIT's EN_CHANGE), e.g. when a
// history entry is recalled. Re-runs the search the way typing would.
void FindBar::onQueryChanged() {
    historyIndex_ = -1;
    searchAnchor_ = -1;
    refreshMatches(true);
    InvalidateRect(window_, nullptr, FALSE);
}

void FindBar::rememberQuery() {
    if (!queryEdit_) return;
    wchar_t buffer[512]{};
    const int length = GetWindowTextW(queryEdit_, buffer, static_cast<int>(std::size(buffer)));
    if (length <= 0) return;
    const std::wstring text(buffer, static_cast<size_t>(length));
    if (!history_.empty() && history_.back() == text) return;
    history_.push_back(text);
    constexpr size_t kMaxHistory = 20;
    if (history_.size() > kMaxHistory) history_.erase(history_.begin());
    historyIndex_ = -1;
}

void FindBar::recallHistory(int delta) {
    if (history_.empty() || !queryEdit_) return;
    if (historyIndex_ < 0) {
        if (delta > 0) return;  // nothing newer than the live query
        historyIndex_ = static_cast<int>(history_.size()) - 1;
    } else {
        historyIndex_ = std::clamp(historyIndex_ + delta, -1,
                                   static_cast<int>(history_.size()) - 1);
    }
    const std::wstring text = historyIndex_ < 0
                                  ? std::wstring()
                                  : history_[static_cast<size_t>(historyIndex_)];
    SetWindowTextW(queryEdit_, text.c_str());
    SendMessageW(queryEdit_, EM_SETSEL, 0, -1);
    onQueryChanged();
}

// ---------------------------------------------------------------- painting

void FindBar::paint(HDC dc) {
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
    frameRound(target, client, toColor(theme_.widgetBorder), MulDiv(4, dpi_, 96));

    const Geometry g = geometry();
    auto S = [this](int value) { return MulDiv(value, dpi_, 96); };

    // Input backgrounds and borders. The EDIT children cover the interior.
    HBRUSH input = CreateSolidBrush(toColor(theme_.inputBackground));
    FillRect(target, &g.query, input);
    if (mode_ == Mode::Replace) FillRect(target, &g.replace, input);
    DeleteObject(input);

    const bool queryFocused = GetFocus() == queryEdit_;
    frameRect(target, g.query, toColor(queryFocused ? theme_.focusBorder : theme_.widgetBorder));
    if (mode_ == Mode::Replace) {
        const bool replaceFocused = GetFocus() == replaceEdit_;
        frameRect(target, g.replace,
                  toColor(replaceFocused ? theme_.focusBorder : theme_.widgetBorder));
    }

    // Hover backgrounds for the icon buttons.
    // Hover backgrounds for the icon buttons.
    const RECT *buttons[] = {&g.caseSensitive, &g.word,     &g.regex,      &g.prev,
                             &g.next,           &g.close,    &g.replaceOne, &g.replaceAll,
                             &g.preserveCase};
    const int buttonIds[] = {kCase,    kWord,        kRegex,      kPrev,          kNext,
                             kClose,   kReplaceOne, kReplaceAll, kPreserveCase};
    for (int i = 0; i < 9; ++i) {
        if (mode_ != Mode::Replace && i >= 6) continue;
        const int id = buttonIds[i];
        // Toggles paint their own hover state through the shared inputOption
        // helper below; only the plain action labels use toolbar.hoverBackground.
        if (id == kCase || id == kWord || id == kRegex || id == kPreserveCase) continue;
        if (hoverButton_ == id) {
            fillRounded(target, *buttons[i],
                        toColor(blendOver(theme_.toolbarHoverBackground, theme_.widgetBackground)),
                        S(5));
        }
    }

    static const std::wstring iconsDir = [] {
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        PathRemoveFileSpecW(path);
        return std::wstring(path) + L"\\assets";
    }();

    const Rgba iconFg = theme_.iconForeground;
    // Checked/hovered toggles use the shared inputOption geometry and colours
    // (toggle.css:6-19, inputColors.ts:32-47): active fill = inputOption
    // .activeBackground over input.background, hover = inputOption
    // .hoverBackground, foreground flips on light themes.
    auto drawToggle = [&](const RECT &box, unsigned codepoint, bool active, bool hovered) {
        const nc::widget::OptionPaint paint = nc::widget::inputOptionPaint(
            theme_, dpi_, theme_.inputBackground, active, hovered);
        if (paint.background.a > 0) {
            nc::gdi::fillRounded(target, box, toColor(paint.background), paint.radius);
        }
        if (paint.border.a > 0) {
            nc::gdi::frameRounded(target, box, toColor(paint.border), paint.radius);
        }
        drawCodiconGlyph(target, iconsDir, codepoint, 16, dpi_, paint.foreground, box);
    };
    drawToggle(g.caseSensitive, 0xEAB1u /* case-sensitive */, caseSensitive_,
               hoverButton_ == kCase);
    drawToggle(g.word, 0xEB7Eu /* whole-word */, wholeWord_, hoverButton_ == kWord);
    drawToggle(g.regex, 0xEB38u /* regex */, useRegex_, hoverButton_ == kRegex);
    drawCodiconGlyph(target, iconsDir, 0xEAA1u /* arrow-up */, 16, dpi_, iconFg, g.prev);
    drawCodiconGlyph(target, iconsDir, 0xEA9Au /* arrow-down */, 16, dpi_, iconFg, g.next);
    drawCodiconGlyph(target, iconsDir, 0xEA76u /* close */, 16, dpi_, iconFg, g.close);
    if (mode_ == Mode::Replace) {
        drawToggle(g.preserveCase, 0xEB2Eu /* preserve-case */, preserveCase_,
                   hoverButton_ == kPreserveCase);
        drawCodiconGlyph(target, iconsDir, 0xEB3Du /* replace */, 16, dpi_, iconFg, g.replaceOne);
        drawCodiconGlyph(target, iconsDir, 0xEB3Cu /* replace-all */, 16, dpi_, iconFg, g.replaceAll);
    }

    SetBkMode(target, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(target, smallFont_);
    SetTextColor(target, toColor(countIsError_ ? theme_.editorErrorForeground
                                               : theme_.descriptionForeground));
    RECT count = g.count;
    count.left += S(4);
    DrawTextW(target, countText_.c_str(), static_cast<int>(countText_.size()), &count,
              DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(target, oldFont);

    if (target != dc) BitBlt(dc, 0, 0, width, height, target, 0, 0, SRCCOPY);
}

// ---------------------------------------------------------------- messages

LRESULT CALLBACK FindBar::windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto *self = reinterpret_cast<FindBar *>(
            reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->window_ = hwnd;
        return TRUE;
    }
    auto *self = reinterpret_cast<FindBar *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

LRESULT CALLBACK FindBar::editProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto *self = reinterpret_cast<FindBar *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    if (msg == WM_KEYDOWN) {
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        if (wParam == VK_RETURN) {
            if (self->mode_ == Mode::Goto) {
                self->gotoLine();
            } else if (hwnd == self->replaceEdit_) {
                self->replaceOne();
            } else {
                self->findNext(!shift);
            }
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            self->hide();
            return 0;
        }
        if (wParam == VK_F3) {
            self->findNext(!shift);
            return 0;
        }
        if (alt && wParam == 'C') {
            self->toggleCaseSensitive();
            return 0;
        }
        if (alt && wParam == 'W') {
            self->toggleWholeWord();
            return 0;
        }
        if (alt && wParam == 'R') {
            self->toggleRegex();
            return 0;
        }
        // VS Code's find widget toggles: Alt+P preserve case, Alt+L find in
        // selection, Alt+Up/Down query history.
        if (alt && wParam == 'P') {
            self->togglePreserveCase();
            return 0;
        }
        if (alt && wParam == 'L') {
            self->toggleInSelection();
            return 0;
        }
        if (alt && (wParam == VK_UP || wParam == VK_DOWN) && hwnd == self->queryEdit_) {
            self->recallHistory(wParam == VK_UP ? -1 : 1);
            return 0;
        }
    }
    WNDPROC original = (hwnd == self->replaceEdit_) ? self->oldReplaceProc_ : self->oldQueryProc_;
    return CallWindowProcW(original ? original : DefWindowProcW, hwnd, msg, wParam, lParam);
}

LRESULT FindBar::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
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
            applyLayout();
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            const int code = HIWORD(wParam);
            if (id == kIdQuery && code == EN_CHANGE) {
                SetTimer(window_, kIdDebounce, 60, nullptr);
                return 0;
            }
            if ((id == kIdQuery || id == kIdReplace) &&
                (code == EN_SETFOCUS || code == EN_KILLFOCUS)) {
                InvalidateRect(window_, nullptr, FALSE);
                return 0;
            }
            return 0;
        }
        case WM_TIMER:
            if (wParam == kIdDebounce) {
                KillTimer(window_, kIdDebounce);
                refreshMatches(true);
            }
            return 0;
        case WM_MOUSEMOVE: {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const Geometry g = geometry();
            const RECT *buttons[] = {&g.caseSensitive, &g.word,     &g.regex,      &g.prev,
                                     &g.next,           &g.close,    &g.replaceOne, &g.replaceAll,
                                     &g.preserveCase};
            const int ids[] = {kCase,    kWord,        kRegex,      kPrev,          kNext,
                               kClose,   kReplaceOne, kReplaceAll, kPreserveCase};
            int hover = -1;
            for (int i = 0; i < 9; ++i) {
                if (mode_ != Mode::Replace && i >= 6) continue;
                const RECT &rect = *buttons[i];
                if (point.x >= rect.left && point.x < rect.right && point.y >= rect.top &&
                    point.y < rect.bottom) {
                    hover = ids[i];
                    break;
                }
            }
            if (hover != hoverButton_) {
                hoverButton_ = hover;
                InvalidateRect(window_, nullptr, FALSE);
            }
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
            TrackMouseEvent(&track);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (hoverButton_ != -1) {
                hoverButton_ = -1;
                InvalidateRect(window_, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const Geometry g = geometry();
            auto hit = [&point](const RECT &rect) {
                return point.x >= rect.left && point.x < rect.right && point.y >= rect.top &&
                       point.y < rect.bottom;
            };
            if (hit(g.caseSensitive)) toggleCaseSensitive();
            else if (hit(g.word)) toggleWholeWord();
            else if (hit(g.regex)) toggleRegex();
            else if (hit(g.prev)) findNext(false);
            else if (hit(g.next)) findNext(true);
            else if (hit(g.close)) hide();
            else if (mode_ == Mode::Replace && hit(g.preserveCase)) togglePreserveCase();
            else if (mode_ == Mode::Replace && hit(g.replaceOne)) replaceOne();
            else if (mode_ == Mode::Replace && hit(g.replaceAll)) replaceAll();
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                hide();
                return 0;
            }
            return 0;
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, toColor(theme_.editorForeground));
            SetBkColor(dc, toColor(theme_.inputBackground));
            if (!editBrush_) {
                editBrush_ = CreateSolidBrush(toColor(theme_.inputBackground));
            }
            return reinterpret_cast<LRESULT>(editBrush_);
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
