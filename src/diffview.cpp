// NightCode - side-by-side diff editor (see diffview.hpp).
#include "diffview.hpp"

#include <windows.h>
#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>

#include "Scintilla.h"
#include "i18n.hpp"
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

    // Word-level highlights inside changed lines: Monaco paints these with
    // diffEditor.insertedTextBackground / removedTextBackground. A Scintilla
    // INDIC_ROUNDBOX with no outline is the closest match.
    const Rgba text = modified ? theme_.diffInsertedTextBackground
                               : theme_.diffRemovedTextBackground;
    SendMessageW(pane.editor, SCI_INDICSETSTYLE, 0, INDIC_ROUNDBOX);
    SendMessageW(pane.editor, SCI_INDICSETFORE, 0, static_cast<LPARAM>(text.colorref()));
    SendMessageW(pane.editor, SCI_INDICSETUNDER, 0, 1);
    SendMessageW(pane.editor, SCI_INDICSETALPHA, 0, text.a);
    SendMessageW(pane.editor, SCI_INDICSETOUTLINEALPHA, 0, 0);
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
    SendMessageW(pane.editor, SCI_SETINDICATORCURRENT, 0, 0);
    SendMessageW(pane.editor, SCI_INDICATORCLEARRANGE, 0,
                 static_cast<LPARAM>(text.size()));

    size_t rowOffset = 0;
    for (size_t index = 0; index < diff_.rows.size(); ++index) {
        const DiffRow &row = diff_.rows[index];
        const bool mark = modified ? (row.kind == DiffRow::Kind::Added ||
                                      row.kind == DiffRow::Kind::Changed)
                                   : (row.kind == DiffRow::Kind::Removed ||
                                      row.kind == DiffRow::Kind::Changed);
        if (mark) {
            SendMessageW(pane.editor, SCI_MARKERADD,
                         static_cast<WPARAM>(index), kMarkerLine);
        }
        if (row.kind == DiffRow::Kind::Changed) {
            const std::vector<DiffSpan> &spans = modified ? row.rightSpans : row.leftSpans;
            for (const DiffSpan &span : spans) {
                if (span.end <= span.start) continue;
                SendMessageW(pane.editor, SCI_INDICATORFILLRANGE,
                             static_cast<WPARAM>(rowOffset + static_cast<size_t>(span.start)),
                             static_cast<LPARAM>(span.end - span.start));
            }
        }
        rowOffset += (modified ? row.rightText.size() : row.text.size()) + 1;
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
    files_.clear();
    selectedFile_ = 0;
    fileHover_ = -1;
    fileRowRects_.clear();
    diff_ = diff;
    added_ = diff.added;
    removed_ = diff.removed;
    fillPane(left_, false);
    fillPane(right_, true);
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void DiffViewer::openFiles(const std::wstring &title, const std::wstring &subtitle,
                           std::vector<DiffFileEntry> files) {
    title_ = title;
    subtitle_ = subtitle;
    files_ = std::move(files);
    selectedFile_ = 0;
    fileHover_ = -1;
    fileRowRects_.clear();
    diff_ = files_.empty() ? DiffResult{} : files_[0].diff;
    added_ = diff_.added;
    removed_ = diff_.removed;
    fillPane(left_, false);
    fillPane(right_, true);
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void DiffViewer::selectFile(int index) {
    if (index < 0 || index >= static_cast<int>(files_.size())) return;
    if (index == selectedFile_) return;
    selectedFile_ = index;
    diff_ = files_[static_cast<size_t>(index)].diff;
    added_ = diff_.added;
    removed_ = diff_.removed;
    fillPane(left_, false);
    fillPane(right_, true);
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

int DiffViewer::fileListWidth() const {
    if (files_.empty()) return 0;
    const int total = std::max(0, static_cast<int>(area_.right - area_.left));
    const int defaultWidth = MulDiv(theme_.multiDiffFileListWidth, dpi_, 96);
    const int minWidth = MulDiv(theme_.multiDiffFileListMinWidth, dpi_, 96);
    const int minEditor = MulDiv(theme_.multiDiffMinEditorWidth, dpi_, 96);
    if (total < minWidth) return 0;
    // The diffs give way down to their minimum before the list does
    // (multiDiffEditorWithFileListWidget.ts:88-100).
    const int limit = total - std::min(minEditor, std::max(0, total - minWidth));
    return std::clamp(limit, minWidth, defaultWidth);
}

RECT DiffViewer::fileListRect() const {
    const RECT header = headerRect();
    return RECT{0, header.bottom, fileListWidth(), area_.bottom - area_.top};
}

void DiffViewer::paintFileList(HDC dc) {
    if (files_.empty()) return;
    const int listWidth = fileListWidth();
    if (listWidth <= 0) return;
    const RECT list = fileListRect();
    if (list.bottom <= list.top) return;

    HBRUSH background = CreateSolidBrush(RGB(theme_.editorBackground.r, theme_.editorBackground.g,
                                             theme_.editorBackground.b));
    FillRect(dc, &list, background);
    DeleteObject(background);
    RECT separator{list.right, list.top, list.right + MulDiv(1, dpi_, 96), list.bottom};
    HBRUSH separatorBrush = CreateSolidBrush(RGB(theme_.panelBorder.r, theme_.panelBorder.g,
                                                theme_.panelBorder.b));
    FillRect(dc, &separator, separatorBrush);
    DeleteObject(separatorBrush);

    const int rowHeight = MulDiv(theme_.listRowHeight, dpi_, 96);
    const int pad = MulDiv(theme_.multiDiffFileListPadding, dpi_, 96);
    const int iconSize = MulDiv(16, dpi_, 96);
    const int gap = MulDiv(6, dpi_, 96);
    HFONT font = CreateFontW(-MulDiv(theme_.uiFontSizePx, dpi_, 96), 0, 0, 0, FW_NORMAL, FALSE,
                             FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, uiFontFamily());
    HGDIOBJ oldFont = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    fileRowRects_.clear();
    int y = list.top;
    for (size_t i = 0; i < files_.size(); ++i) {
        if (y + rowHeight > list.bottom) break;
        RECT row{list.left, y, list.right, y + rowHeight};
        fileRowRects_.push_back(row);
        const DiffFileEntry &entry = files_[i];
        const bool selected = static_cast<int>(i) == selectedFile_;
        const bool hovered = static_cast<int>(i) == fileHover_ && !selected;
        if (selected) {
            HBRUSH brush = CreateSolidBrush(RGB(theme_.listActiveSelectionBackground.r,
                                                theme_.listActiveSelectionBackground.g,
                                                theme_.listActiveSelectionBackground.b));
            FillRect(dc, &row, brush);
            DeleteObject(brush);
        } else if (hovered) {
            HBRUSH brush = CreateSolidBrush(RGB(theme_.listHoverBackground.r,
                                                theme_.listHoverBackground.g,
                                                theme_.listHoverBackground.b));
            FillRect(dc, &row, brush);
            DeleteObject(brush);
        }
        RECT icon{row.left + pad, row.top + (rowHeight - iconSize) / 2, row.left + pad + iconSize,
                  row.top + (rowHeight + iconSize) / 2};
        const std::string iconName = entry.icon.empty() ? std::string("file") : entry.icon;
        drawAssetIcon(dc, assetDir_, iconName.c_str(), selected ? "active" : "normal", icon, 16,
                      dpi_);
        const int labelLeft = icon.right + gap;
        const Rgba foreground = selected ? theme_.listActiveSelectionForeground
                                         : theme_.editorForeground;
        const wchar_t status = entry.status ? entry.status : L'M';
        Rgba statusColour = theme_.gitModified;
        switch (status) {
            case L'A': statusColour = theme_.gitAdded; break;
            case L'D': statusColour = theme_.gitDeleted; break;
            case L'R':
            case L'C': statusColour = theme_.gitRenamed; break;
            default: break;
        }
        RECT statusRect{row.right - pad - MulDiv(16, dpi_, 96), row.top, row.right - pad,
                        row.bottom};
        SetTextColor(dc, RGB(statusColour.r, statusColour.g, statusColour.b));
        DrawTextW(dc, &status, 1, &statusRect, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        const int textRight = statusRect.left - gap;
        if (labelLeft >= textRight) {
            y += rowHeight;
            continue;
        }
        SetTextColor(dc, RGB(foreground.r, foreground.g, foreground.b));
        const int available = textRight - labelLeft;
        SIZE nameSize{};
        if (!entry.title.empty()) {
            GetTextExtentPoint32W(dc, entry.title.c_str(), static_cast<int>(entry.title.size()),
                                  &nameSize);
        }
        RECT nameRect{labelLeft, row.top, textRight, row.bottom};
        DrawTextW(dc, entry.title.c_str(), static_cast<int>(entry.title.size()), &nameRect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (!entry.description.empty() && nameSize.cx + gap < available) {
            SetTextColor(dc, RGB(theme_.descriptionForeground.r, theme_.descriptionForeground.g,
                                 theme_.descriptionForeground.b));
            RECT descriptionRect{labelLeft + nameSize.cx + gap, row.top, textRight, row.bottom};
            DrawTextW(dc, entry.description.c_str(), static_cast<int>(entry.description.size()),
                      &descriptionRect,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        y += rowHeight;
    }
    SelectObject(dc, oldFont);
    DeleteObject(font);
}

RECT DiffViewer::headerRect() const {
    // `area_` is the window's rectangle in the parent's coordinates (the caller
    // passes the editor band). Painting and the child Scintilla windows use this
    // window's own client coordinates, which start at 0,0.
    RECT header{0, 0, area_.right - area_.left, area_.bottom - area_.top};
    header.bottom = std::min<LONG>(header.bottom, header.top + MulDiv(kHeaderHeight, dpi_, 96));
    return header;
}

RECT DiffViewer::paneRect(int index) const {
    const RECT header = headerRect();
    RECT body{0, header.bottom, area_.right - area_.left, area_.bottom - area_.top};
    const int listWidth = fileListWidth();
    if (listWidth > 0) body.left += listWidth + MulDiv(kPaneGap, dpi_, 96);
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
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, uiFontFamily());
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
                paintFileList(dc);
                EndPaint(window_, &ps);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const bool over = point.x >= closeRect_.left && point.x < closeRect_.right &&
                              point.y >= closeRect_.top && point.y < closeRect_.bottom;
            int fileHover = -1;
            for (size_t i = 0; i < fileRowRects_.size(); ++i) {
                if (point.x >= fileRowRects_[i].left && point.x < fileRowRects_[i].right &&
                    point.y >= fileRowRects_[i].top && point.y < fileRowRects_[i].bottom) {
                    fileHover = static_cast<int>(i);
                    break;
                }
            }
            if (over != hoverClose_ || fileHover != fileHover_) {
                hoverClose_ = over;
                fileHover_ = fileHover;
                InvalidateRect(window_, nullptr, FALSE);
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
                TrackMouseEvent(&track);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            if (hoverClose_ || fileHover_ != -1) {
                hoverClose_ = false;
                fileHover_ = -1;
                InvalidateRect(window_, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (point.x >= closeRect_.left && point.x < closeRect_.right &&
                point.y >= closeRect_.top && point.y < closeRect_.bottom) {
                if (closeHandler_) closeHandler_();
                return 0;
            }
            for (size_t i = 0; i < fileRowRects_.size(); ++i) {
                if (point.x >= fileRowRects_[i].left && point.x < fileRowRects_[i].right &&
                    point.y >= fileRowRects_[i].top && point.y < fileRowRects_[i].bottom) {
                    selectFile(static_cast<int>(i));
                    return 0;
                }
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
