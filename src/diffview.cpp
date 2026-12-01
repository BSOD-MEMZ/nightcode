// NightCode - side-by-side diff editor (see diffview.hpp).
#include "diffview.hpp"

#include <windows.h>
#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>

#include "Scintilla.h"
#include "icons.hpp"

namespace nc {
namespace {

constexpr int kHeaderHeight = 35;   // same row as the panel/preview headers
constexpr int kPaneGap = 1;         // the divider between the two panes
constexpr int kMarkerLine = 0;      // Scintilla marker slot for a line background

// Blends a translucent theme colour over the editor background, because Scintilla
// markers and margins take an opaque COLORREF.
Rgba blendOver(const Rgba &colour, const Rgba &background) {
    const float alpha = static_cast<float>(colour.a) / 255.0f;
    auto mix = [alpha](int top, int bottom) {
        return static_cast<uint8_t>(static_cast<float>(top) * alpha +
                                    static_cast<float>(bottom) * (1.0f - alpha));
    };
    return Rgba{mix(colour.r, background.r), mix(colour.g, background.g),
                mix(colour.b, background.b), 255};
}

std::wstring widenUtf8(const std::string &text) {
    if (text.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                           static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(),
                        needed);
    return out;
}

}  // namespace

DiffViewer::~DiffViewer() {
    if (window_) DestroyWindow(window_);
}

bool DiffViewer::create(HWND parent, const std::wstring &assetDir) {
    parent_ = parent;
    assetDir_ = assetDir;
    if (!window_) {
        static bool registered = false;
        if (!registered) {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.style = CS_HREDRAW | CS_VREDRAW;
            wc.lpfnWndProc = windowProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = L"NC_DiffViewer";
            if (!RegisterClassExW(&wc)) return false;
            registered = true;
        }
        window_ = CreateWindowExW(0, L"NC_DiffViewer", L"", WS_CHILD | WS_CLIPCHILDREN,
                                  0, 0, 100, 100, parent, nullptr, GetModuleHandleW(nullptr),
                                  nullptr);
        if (!window_) return false;
        SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    }
    if (!left_.editor) createPane(left_);
    if (!right_.editor) createPane(right_);
    return left_.editor && right_.editor;
}

void DiffViewer::createPane(Pane &pane) {
    pane.editor = CreateWindowExW(0, L"Scintilla", L"", WS_CHILD | WS_VISIBLE,
                                  0, 0, 100, 100, window_, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
    if (!pane.editor) return;
    SetWindowSubclass(pane.editor, paneProc, 1, reinterpret_cast<DWORD_PTR>(this));
    SendMessageW(pane.editor, SCI_SETREADONLY, 1, 0);
    SendMessageW(pane.editor, SCI_SETWRAPMODE, SC_WRAP_NONE, 0);
    SendMessageW(pane.editor, SCI_SETCODEPAGE, SC_CP_UTF8, 0);
    SendMessageW(pane.editor, SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
    SendMessageW(pane.editor, SCI_SETMARGINLEFT, 0, 0);
    SendMessageW(pane.editor, SCI_SETMARGINRIGHT, 0, 0);
    // Left-align the numbers like VS Code's diff gutter; the default centres them.
    SendMessageW(pane.editor, SCI_SETMARGINWIDTHN, 0, 0);
    SendMessageW(pane.editor, SCI_SETVSCROLLBAR, 1, 0);
    SendMessageW(pane.editor, SCI_SETHSCROLLBAR, 0, 0);
    SendMessageW(pane.editor, SCI_SETCARETWIDTH, 0, 0);
    SendMessageW(pane.editor, SCI_SETMOUSEDWELLTIME, 0, 0);
    applyPaneConfig(pane, &pane == &right_);
}

void DiffViewer::setTheme(const Theme &theme) {
    theme_ = theme;
    if (left_.editor) applyPaneConfig(left_, false);
    if (right_.editor) applyPaneConfig(right_, true);
    if (left_.editor) fillPane(left_, false);
    if (right_.editor) fillPane(right_, true);
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void DiffViewer::setDpi(int dpi) {
    dpi_ = dpi > 0 ? dpi : 96;
    for (Pane *pane : {&left_, &right_}) {
        if (!pane->editor) continue;
        applyPaneConfig(*pane, pane == &right_);
        fillPane(*pane, pane == &right_);
    }
    layout(area_);
}

void DiffViewer::setCloseHandler(std::function<void()> handler) {
    closeHandler_ = std::move(handler);
}

void DiffViewer::applyPaneConfig(Pane &pane, bool modified) {
    if (!pane.editor) return;
    const int lineHeight = static_cast<int>(SendMessageW(pane.editor, SCI_TEXTHEIGHT, 0, 0));
    const std::string font = theme_.editorFont;
    for (int style = 0; style < STYLE_MAX; ++style) {
        SendMessageW(pane.editor, SCI_STYLESETFONT, static_cast<WPARAM>(style),
                     reinterpret_cast<LPARAM>(font.c_str()));
        SendMessageW(pane.editor, SCI_STYLESETSIZE, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(theme_.editorFontSizePx));
        SendMessageW(pane.editor, SCI_STYLESETBACK, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(theme_.editorBackground.colorref()));
        SendMessageW(pane.editor, SCI_STYLESETFORE, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(theme_.editorForeground.colorref()));
    }
    SendMessageW(pane.editor, SCI_SETMARGINWIDTHN, 0, lineHeight > 0 ? lineHeight * 2 : 40);
    SendMessageW(pane.editor, SCI_STYLESETBACK, STYLE_LINENUMBER,
                 static_cast<LPARAM>(theme_.editorBackground.colorref()));
    SendMessageW(pane.editor, SCI_STYLESETFORE, STYLE_LINENUMBER,
                 static_cast<LPARAM>(theme_.lineNumberForeground.colorref()));

    // Line-background marker. The theme colours are translucent, so they are
    // blended over the editor background to give Scintilla an opaque colour.
    const Rgba line = blendOver(modified ? theme_.diffInsertedLineBackground
                                        : theme_.diffRemovedLineBackground,
                                theme_.editorBackground);
    SendMessageW(pane.editor, SCI_MARKERDEFINE, kMarkerLine, SC_MARK_BACKGROUND);
    SendMessageW(pane.editor, SCI_MARKERSETBACK, kMarkerLine,
                 static_cast<LPARAM>(line.colorref()));
    SendMessageW(pane.editor, SCI_MARKERSETALPHA, kMarkerLine, 255);
}

void DiffViewer::fillPane(Pane &pane, bool modified) {
    if (!pane.editor) return;
    // One line per diff row on both sides, so the panes stay 1:1 and the scroll
    // position can be copied across.
    std::string text;
    text.reserve(diff_.rows.size() * 32);
    for (const DiffRow &row : diff_.rows) {
        text += modified ? row.rightText : row.text;
        text.push_back('\n');
    }
    SendMessageW(pane.editor, WM_SETREDRAW, FALSE, 0);
    SendMessageW(pane.editor, SCI_CLEARALL, 0, 0);
    SendMessageW(pane.editor, SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(text.c_str()));
    SendMessageW(pane.editor, SCI_EMPTYUNDOBUFFER, 0, 0);
    SendMessageW(pane.editor, SCI_SETREADONLY, 1, 0);
    SendMessageW(pane.editor, SCI_MARKERDELETEALL, kMarkerLine, 0);

    for (size_t index = 0; index < diff_.rows.size(); ++index) {
        const DiffRow &row = diff_.rows[index];
        const bool mark = modified ? (row.kind == DiffRow::Kind::Added ||
                                      row.kind == DiffRow::Kind::Changed)
                                   : (row.kind == DiffRow::Kind::Removed ||
                                      row.kind == DiffRow::Kind::Changed);
        if (!mark) continue;
        SendMessageW(pane.editor, SCI_MARKERADD,
                     static_cast<WPARAM>(index), kMarkerLine);
    }
    SendMessageW(pane.editor, SCI_SETFIRSTVISIBLELINE, 0, 0);
    SendMessageW(pane.editor, SCI_GOTOPOS, 0, 0);
    SendMessageW(pane.editor, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(pane.editor, nullptr, TRUE);
}

void DiffViewer::open(const std::wstring &title, const std::wstring &subtitle,
                      const DiffResult &diff) {
    title_ = title;
    subtitle_ = subtitle;
    diff_ = diff;
    added_ = diff.added;
    removed_ = diff.removed;
    fillPane(left_, false);
    fillPane(right_, true);
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

RECT DiffViewer::headerRect() const {
    RECT header = area_;
    header.bottom = std::min<LONG>(area_.bottom, area_.top + MulDiv(kHeaderHeight, dpi_, 96));
    return header;
}

RECT DiffViewer::paneRect(int index) const {
    const RECT header = headerRect();
    RECT body{area_.left, header.bottom, area_.right, area_.bottom};
    const LONG gap = MulDiv(kPaneGap, dpi_, 96);
    const LONG middle = body.left + (body.right - body.left) / 2;
    if (index == 0) {
        body.right = middle - gap / 2;
        return body;
    }
    body.left = middle + (gap + 1) / 2;
    return body;
}

void DiffViewer::layout(const RECT &area) {
    area_ = area;
    if (!window_) return;
    MoveWindow(window_, area.left, area.top, area.right - area.left, area.bottom - area.top,
               TRUE);
    const RECT leftRect = paneRect(0);
    const RECT rightRect = paneRect(1);
    if (left_.editor) {
        MoveWindow(left_.editor, leftRect.left, leftRect.top, leftRect.right - leftRect.left,
                   leftRect.bottom - leftRect.top, TRUE);
        InvalidateRect(left_.editor, nullptr, TRUE);
    }
    if (right_.editor) {
        MoveWindow(right_.editor, rightRect.left, rightRect.top, rightRect.right - rightRect.left,
                   rightRect.bottom - rightRect.top, TRUE);
        InvalidateRect(right_.editor, nullptr, TRUE);
    }
    InvalidateRect(window_, nullptr, TRUE);
}

void DiffViewer::show() {
    if (window_) ShowWindow(window_, SW_SHOW);
}

void DiffViewer::hide() {
    if (window_) ShowWindow(window_, SW_HIDE);
}

bool DiffViewer::visible() const {
    return window_ && IsWindowVisible(window_);
}

void DiffViewer::syncScrollFrom(HWND source) {
    if (syncing_) return;
    HWND target = source == left_.editor ? right_.editor : left_.editor;
    if (!source || !target) return;
    syncing_ = true;
    const long long line = SendMessageW(source, SCI_GETFIRSTVISIBLELINE, 0, 0);
    SendMessageW(target, SCI_SETFIRSTVISIBLELINE, static_cast<WPARAM>(line), 0);
    const long long xOffset = SendMessageW(source, SCI_GETXOFFSET, 0, 0);
    SendMessageW(target, SCI_SETXOFFSET, static_cast<WPARAM>(xOffset), 0);
    syncing_ = false;
}

void DiffViewer::paintHeader(HDC dc) {
    const RECT header = headerRect();
    HBRUSH background = CreateSolidBrush(RGB(theme_.tabActiveBackground.r,
                                             theme_.tabActiveBackground.g,
                                             theme_.tabActiveBackground.b));
    FillRect(dc, &header, background);
    DeleteObject(background);

    const int pad = MulDiv(8, dpi_, 96);
    const int fontHeight = MulDiv(theme_.uiFontSizePx, dpi_, 96);

    HFONT font = CreateFontW(-fontHeight, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HGDIOBJ previous = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);

    int x = header.left + pad;
    const int baseline = header.top + (header.bottom - header.top - fontHeight) / 2;
    SetTextColor(dc, RGB(theme_.tabActiveForeground.r, theme_.tabActiveForeground.g,
                         theme_.tabActiveForeground.b));
    const std::wstring title = title_.empty() ? std::wstring(L"Diff") : title_;
    TextOutW(dc, x, baseline, title.c_str(), static_cast<int>(title.size()));
    SIZE titleSize{};
    GetTextExtentPoint32W(dc, title.c_str(), static_cast<int>(title.size()), &titleSize);
    x += titleSize.cx + pad * 2;

    // "+N −M" summary, coloured with the diff line colours' opaque form.
    wchar_t summary[64]{};
    swprintf_s(summary, L"+%d  \u2212%d", added_, removed_);
    SetTextColor(dc, RGB(theme_.descriptionForeground.r, theme_.descriptionForeground.g,
                         theme_.descriptionForeground.b));
    TextOutW(dc, x, baseline, summary, static_cast<int>(wcslen(summary)));
    SIZE summarySize{};
    GetTextExtentPoint32W(dc, summary, static_cast<int>(wcslen(summary)), &summarySize);
    x += summarySize.cx + pad * 2;
    if (!subtitle_.empty()) {
        TextOutW(dc, x, baseline, subtitle_.c_str(), static_cast<int>(subtitle_.size()));
    }

    // Close button: the same codicon the tab strip uses.
    const int button = MulDiv(22, dpi_, 96);
    closeRect_ = RECT{header.right - pad - button, header.top + (header.bottom - header.top - button) / 2,
                      header.right - pad, header.top + (header.bottom - header.top - button) / 2 + button};
    SelectObject(dc, previous);
    DeleteObject(font);
    drawAssetIcon(dc, assetDir_, "close", hoverClose_ ? "active" : "muted", closeRect_, 16, dpi_);
}

LRESULT CALLBACK DiffViewer::windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto *self = reinterpret_cast<DiffViewer *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) {
        // Create() stores `this` in GWLP_USERDATA *after* CreateWindowExW returns, so
        // the messages that arrive during creation (WM_CREATE, WM_SIZE, the first
        // WM_PAINT) must go to the default procedure instead of dereferencing null.
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return self->handle(msg, wParam, lParam);
}

LRESULT CALLBACK DiffViewer::paneProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                      UINT_PTR, DWORD_PTR ref) {
    auto *self = reinterpret_cast<DiffViewer *>(ref);
    switch (msg) {
        case WM_MOUSEWHEEL:
        case WM_VSCROLL:
        case WM_KEYDOWN: {
            // Let Scintilla scroll first, then copy the position to the other pane.
            const LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
            if (self) self->syncScrollFrom(hwnd);
            return result;
        }
        case WM_SETFOCUS:
        case WM_LBUTTONDOWN:
            // Both panes are read-only; the focus ring belongs to the diff viewer.
            SetFocus(GetParent(hwnd));
            return 0;
        default:
            break;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT DiffViewer::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(window_, &ps);
            if (dc) {
                RECT client{};
                GetClientRect(window_, &client);
                HBRUSH background = CreateSolidBrush(RGB(theme_.editorBackground.r,
                                                         theme_.editorBackground.g,
                                                         theme_.editorBackground.b));
                FillRect(dc, &client, background);
                DeleteObject(background);
                paintHeader(dc);
                EndPaint(window_, &ps);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const bool over = point.x >= closeRect_.left && point.x < closeRect_.right &&
                              point.y >= closeRect_.top && point.y < closeRect_.bottom;
            if (over != hoverClose_) {
                hoverClose_ = over;
                InvalidateRect(window_, &closeRect_, FALSE);
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
                TrackMouseEvent(&track);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            if (hoverClose_) {
                hoverClose_ = false;
                InvalidateRect(window_, &closeRect_, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (point.x >= closeRect_.left && point.x < closeRect_.right &&
                point.y >= closeRect_.top && point.y < closeRect_.bottom) {
                if (closeHandler_) closeHandler_();
                return 0;
            }
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, RGB(theme_.editorForeground.r, theme_.editorForeground.g,
                                 theme_.editorForeground.b));
            SetBkColor(dc, RGB(theme_.editorBackground.r, theme_.editorBackground.g,
                               theme_.editorBackground.b));
            static HBRUSH brush = nullptr;
            if (brush) DeleteObject(brush);
            brush = CreateSolidBrush(RGB(theme_.editorBackground.r, theme_.editorBackground.g,
                                         theme_.editorBackground.b));
            return reinterpret_cast<LRESULT>(brush);
        }
        case WM_SIZE:
            layout(area_);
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
