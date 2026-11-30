#include "gitgraphview.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cstdio>

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NC_GitGraphView";

COLORREF toColor(Rgba c) { return RGB(c.r, c.g, c.b); }

HBRUSH solidBrush(Rgba c) { return CreateSolidBrush(toColor(c)); }

// VS Code's Source Control Graph: one colour per lane, cycling through charts.*.
Rgba laneColor(const Theme &theme, int lane) {
    switch (lane % 6) {
        case 0: return theme.chartBlue;
        case 1: return theme.chartRed;
        case 2: return theme.chartYellow;
        case 3: return theme.chartGreen;
        case 4: return theme.chartPurple;
        default: return theme.chartOrange;
    }
}

std::wstring widenUtf8(const std::string &text) {
    if (text.empty()) return {};
    const int needed =
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(),
                        needed);
    return out;
}

void drawText(HDC dc, HFONT font, COLORREF colour, const std::wstring &text, int x, int y,
              int width, int height, UINT flags = DT_LEFT) {
    if (!font || text.empty() || width <= 0) return;
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, colour);
    RECT rect{x, y, x + width, y + height};
    DrawTextW(dc, text.c_str(), -1, &rect, flags | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(dc, old);
}

int textWidth(HDC dc, HFONT font, const std::wstring &text) {
    if (!font || text.empty()) return 0;
    HGDIOBJ old = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
    SelectObject(dc, old);
    return size.cx;
}

}  // namespace

GitGraphView::~GitGraphView() {
    destroyFonts();
}

bool GitGraphView::create(HWND owner) {
    owner_ = owner;
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &GitGraphView::wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        if (!RegisterClassExW(&wc)) return false;
        registered = true;
    }
    window_ = CreateWindowExW(0, kClassName, L"", WS_CHILD | WS_TABSTOP, 0, 0, 100, 100, owner,
                              nullptr, GetModuleHandleW(nullptr), this);
    if (!window_) return false;
    ensureFonts();
    return true;
}

void GitGraphView::setTheme(const Theme &theme) {
    theme_ = theme;
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void GitGraphView::setDpi(int dpi) {
    dpi_ = dpi > 0 ? dpi : 96;
    destroyFonts();
    ensureFonts();
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void GitGraphView::destroyFonts() {
    for (HFONT *font : {&font_, &monoFont_, &headerFont_}) {
        if (*font) DeleteObject(*font);
        *font = nullptr;
    }
}

void GitGraphView::ensureFonts() {
    if (font_) return;
    const wchar_t *family = isChinese() ? L"Microsoft YaHei UI" : L"Segoe UI";
    font_ = CreateFontW(-MulDiv(13, dpi_, 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family);
    headerFont_ = CreateFontW(-MulDiv(11, dpi_, 96), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family);
    monoFont_ = CreateFontW(-MulDiv(12, dpi_, 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
}

void GitGraphView::show() {
    if (window_) ShowWindow(window_, SW_SHOW);
}

void GitGraphView::hide() {
    if (window_) ShowWindow(window_, SW_HIDE);
}

bool GitGraphView::visible() const {
    return window_ && IsWindowVisible(window_);
}

void GitGraphView::reposition(const RECT &rect) {
    if (!window_) return;
    SetWindowPos(window_, nullptr, rect.left, rect.top, rect.right - rect.left,
                 rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(window_, nullptr, TRUE);
}

bool GitGraphView::load(const std::wstring &repo, std::wstring *message) {
    repo_ = repo;
    error_.clear();
    commits_.clear();
    selected_ = -1;
    scrollRow_ = 0;
    if (repo.empty()) {
        error_ = T(Str::NoRepository);
        if (message) *message = error_;
        return false;
    }
    std::wstring error;
    commits_ = gitLog(repo, 300, &error);
    if (!error.empty()) {
        error_ = error;
        if (message) *message = error_;
        return false;
    }
    if (commits_.empty()) {
        error_ = T(Str::NoRepository);
        if (message) *message = error_;
        return false;
    }
    if (selected_ < 0 && !commits_.empty()) selected_ = 0;
    computeLaneOccupancy();
    InvalidateRect(window_, nullptr, TRUE);
    return true;
}

bool GitGraphView::refresh() {
    const std::wstring repo = repo_;
    return load(repo, nullptr);
}

std::wstring GitGraphView::selectedHash() const {
    if (selected_ < 0 || static_cast<size_t>(selected_) >= commits_.size()) return {};
    return widenUtf8(commits_[static_cast<size_t>(selected_)].hash);
}

int GitGraphView::laneCount() const {
    int lanes = 1;
    for (const GitCommit &commit : commits_) lanes = std::max(lanes, commit.lane + 1);
    return lanes;
}

int GitGraphView::visibleRows() const {
    RECT client{};
    GetClientRect(window_, &client);
    const int available = (client.bottom - client.top) - headerHeight();
    return std::max(1, available / std::max(1, rowHeight()));
}

void GitGraphView::clampScroll() {
    const int maxRow = std::max(0, static_cast<int>(commits_.size()) - visibleRows());
    scrollRow_ = std::clamp(scrollRow_, 0, maxRow);
}

void GitGraphView::computeLaneOccupancy() {
    const int count = static_cast<int>(commits_.size());
    lanes_.assign(static_cast<size_t>(count), {});
    if (count == 0) return;

    // Every commit's lane is drawn from its own row down to the row of its last
    // parent; a run longer than one row is what makes a branch line continuous even
    // when the child has scrolled out of view.
    std::vector<int> lastRow(static_cast<size_t>(count), -1);
    for (int index = 0; index < count; ++index) {
        int last = index;
        for (const std::string &parentHash : commits_[static_cast<size_t>(index)].parents) {
            for (int j = index + 1; j < count; ++j) {
                if (commits_[static_cast<size_t>(j)].hash == parentHash) {
                    last = std::max(last, j);
                    break;
                }
            }
        }
        lastRow[static_cast<size_t>(index)] = last;
    }
    for (int index = 0; index < count; ++index) {
        const int lane = commits_[static_cast<size_t>(index)].lane;
        for (int row = index; row <= lastRow[static_cast<size_t>(index)] && row < count; ++row) {
            lanes_[static_cast<size_t>(row)].push_back(lane);
        }
    }
    for (std::vector<int> &row : lanes_) {
        std::sort(row.begin(), row.end());
        row.erase(std::unique(row.begin(), row.end()), row.end());
    }
}

void GitGraphView::paint(HDC dc) {
    RECT client{};
    GetClientRect(window_, &client);
    if (client.right <= client.left) return;

    HBRUSH background = solidBrush(theme_.editorBackground);
    FillRect(dc, &client, background);
    DeleteObject(background);
    SetBkMode(dc, TRANSPARENT);

    // Header: the branch summary. VS Code paints no separate header, but without one
    // the lane colours have nothing to explain them.
    const int header = headerHeight();
    RECT headerRect{0, 0, client.right, header};
    HBRUSH headerBrush = solidBrush(theme_.sideBarBackground);
    FillRect(dc, &headerRect, headerBrush);
    DeleteObject(headerBrush);
    const int repoNameWidth = client.right - S(24);
    const std::wstring title = error_.empty()
                                   ? std::wstring(T(Str::CommitGraph)) + L"  \u2014  " +
                                         std::to_wstring(commits_.size()) + L" commits"
                                   : error_;
    drawText(dc, headerFont_, theme_.descriptionForeground.a >= 128
                                  ? toColor(theme_.sideBarTitleForeground)
                                  : toColor(theme_.foreground),
             title, S(10), 0, repoNameWidth, header);

    if (commits_.empty()) {
        if (!error_.empty()) {
            drawText(dc, font_, toColor(theme_.descriptionForeground), error_, S(12),
                     header + S(12), client.right - S(24), rowHeight());
        }
        return;
    }

    const int row = rowHeight();
    const int lane = laneWidth();
    const int graphWidth = std::min<int>(laneCount() * lane, client.right / 2);
    const int textLeft = S(12) + graphWidth + S(10);
    const int shortHashWidth = S(64);
    const int authorWidth = S(110);
    const int rows = visibleRows();

    for (int i = 0; i < rows; ++i) {
        const int index = scrollRow_ + i;
        if (index >= static_cast<int>(commits_.size())) break;
        paintRow(dc, index, header + i * row, row, client);
    }

    // Left border column for the selection, like VS Code's list.
    (void)textLeft;
    (void)shortHashWidth;
    (void)authorWidth;

    scrollThumb(dc, client);
}

void GitGraphView::paintRow(HDC dc, int index, int y, int rowHeightPx, const RECT &client) {
    const GitCommit &commit = commits_[static_cast<size_t>(index)];
    const int row = rowHeightPx;
    const int lane = laneWidth();
    const int graphWidth = std::min<int>(laneCount() * lane, client.right / 2);

    if (index == selected_) {
        RECT item{0, y, client.right, y + row};
        HBRUSH brush = solidBrush(theme_.listActiveSelectionBackground);
        FillRect(dc, &item, brush);
        DeleteObject(brush);
    }

    // Lane lines. Vertical segments come from the occupancy table, so a branch line
    // stays continuous while scrolling; a parent edge that changes lane is a short
    // diagonal from this commit's lane to the parent's lane over the row below.
    const int centreY = y + row / 2;
    const int rightEdge = S(12) + laneCount() * lane;
    auto laneX = [&](int laneIndex) { return S(12) + laneIndex * lane + lane / 2; };
    if (index < static_cast<int>(lanes_.size())) {
        for (int laneIndex : lanes_[static_cast<size_t>(index)]) {
            if (laneX(laneIndex) >= rightEdge) continue;
            HPEN pen = CreatePen(PS_SOLID, std::max(1, S(2)),
                                 toColor(laneColor(theme_, laneIndex)));
            HGDIOBJ oldPen = SelectObject(dc, pen);
            MoveToEx(dc, laneX(laneIndex), y, nullptr);
            LineTo(dc, laneX(laneIndex), y + row);
            SelectObject(dc, oldPen);
            DeleteObject(pen);
        }
    }
    for (size_t p = 0; p < commit.parents.size(); ++p) {
        const std::string &parentHash = commit.parents[p];
        // Find the parent's row and lane. `git log --topo-order` guarantees the
        // parent is below this commit, so the scan can start at index + 1.
        for (size_t j = static_cast<size_t>(index) + 1; j < commits_.size(); ++j) {
            if (commits_[j].hash != parentHash) continue;
            const int parentLane = commits_[j].lane;
            if (parentLane == commit.lane) break;  // straight line, already drawn
            const int x1 = laneX(commit.lane);
            const int x2 = laneX(parentLane);
            HPEN pen = CreatePen(PS_SOLID, std::max(1, S(2)),
                                 toColor(laneColor(theme_, commit.lane)));
            HGDIOBJ oldPen = SelectObject(dc, pen);
            MoveToEx(dc, x1, centreY, nullptr);
            LineTo(dc, x2, y + row);
            SelectObject(dc, oldPen);
            DeleteObject(pen);
            break;
        }
    }

    // The commit dot.
    const int cx = S(12) + commit.lane * lane + lane / 2;
    const int radius = std::max(3, S(4));
    HBRUSH dot = solidBrush(laneColor(theme_, commit.lane));
    HPEN dotPen = CreatePen(PS_SOLID, 1, toColor(theme_.editorBackground));
    HGDIOBJ oldBrush = SelectObject(dc, dot);
    HGDIOBJ oldPen = SelectObject(dc, dotPen);
    Ellipse(dc, cx - radius, centreY - radius, cx + radius, centreY + radius);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(dotPen);
    DeleteObject(dot);

    // Subject, then the refs as small badges, then short hash and author.
    int textLeft = S(12) + graphWidth + S(10);
    const int reserved = S(16) + S(60) + S(96);
    int subjectWidth = client.right - textLeft - reserved;

    // Refs: "HEAD -> master" is drawn right-aligned as a badge. The subject is
    // shortened by the badge's width so the two never overlap.
    if (!commit.refs.empty() && subjectWidth > S(60)) {
        const std::wstring ref = widenUtf8(commit.refs.front());
        const int refWidth = std::min<int>(textWidth(dc, headerFont_, ref) + S(12),
                                           subjectWidth / 2);
        const int right = textLeft + subjectWidth;
        RECT badge{right - refWidth, y + S(3), right, y + row - S(3)};
        HBRUSH badgeBrush = solidBrush(theme_.badgeBackground);
        HGDIOBJ old = SelectObject(dc, badgeBrush);
        HGDIOBJ oldPad = SelectObject(dc, GetStockObject(NULL_PEN));
        RoundRect(dc, badge.left, badge.top, badge.right, badge.bottom, S(8), S(8));
        SelectObject(dc, oldPad);
        SelectObject(dc, old);
        DeleteObject(badgeBrush);
        drawText(dc, headerFont_, toColor(theme_.badgeForeground), ref, badge.left + S(6),
                 badge.top, refWidth - S(6), badge.bottom - badge.top, DT_CENTER);
        subjectWidth = std::max<int>(0, badge.left - textLeft - S(8));
    }

    drawText(dc, font_, toColor(theme_.editorForeground), widenUtf8(commit.subject), textLeft, y,
             subjectWidth, row);

    const int hashLeft = client.right - S(60) - S(96) - S(8);
    drawText(dc, monoFont_, toColor(theme_.descriptionForeground), widenUtf8(commit.shortHash),
             hashLeft, y, S(60), row);
    const int authorLeft = client.right - S(96) - S(8);
    drawText(dc, font_, toColor(theme_.descriptionForeground), widenUtf8(commit.author),
             authorLeft, y, S(96), row);
}

RECT GitGraphView::thumbRect(const RECT &client) const {
    const int header = headerHeight();
    const int trackTop = header + S(2);
    const int trackBottom = client.bottom - S(2);
    const int trackHeight = std::max(1, trackBottom - trackTop);
    const int content = static_cast<int>(commits_.size()) * rowHeight();
    if (content <= 0 || content <= trackHeight) return RECT{};
    const int thumbHeight = std::max(S(20), trackHeight * trackHeight / content);
    const int travel = trackHeight - thumbHeight;
    const int maxScroll = std::max(1, content - trackHeight);
    const int top = trackTop + travel * scrollRow_ * rowHeight() / maxScroll;
    return RECT{client.right - S(10), top, client.right - S(4), top + thumbHeight};
}

void GitGraphView::scrollThumb(HDC dc, const RECT &client) {
    const RECT thumb = thumbRect(client);
    if (thumb.right <= thumb.left) return;
    HBRUSH brush = solidBrush(theme_.scrollbarSlider);
    HGDIOBJ old = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    const int radius = S(4);
    RoundRect(dc, thumb.left, thumb.top, thumb.right, thumb.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldPen);
    SelectObject(dc, old);
    DeleteObject(brush);
}

LRESULT CALLBACK GitGraphView::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto *self = reinterpret_cast<GitGraphView *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto *create = reinterpret_cast<CREATESTRUCTW *>(lParam);
        self = reinterpret_cast<GitGraphView *>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    // WM_NCCREATE and the messages before it run while `window_` is still null
    // (CreateWindowExW has not returned yet), so the real handle has to be passed
    // through; DefWindowProcW(nullptr, ...) fails with ERROR_INVALID_WINDOW_HANDLE
    // and CreateWindowExW then returns null.
    if (!self->window_) self->window_ = hwnd;
    return self->handle(msg, wParam, lParam);
}

LRESULT GitGraphView::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(window_, &ps);
            paint(dc);
            EndPaint(window_, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_LBUTTONDOWN: {
            SetFocus(window_);
            const int y = GET_Y_LPARAM(lParam);
            const int index = scrollRow_ + (y - headerHeight()) / std::max(1, rowHeight());
            if (index >= 0 && index < static_cast<int>(commits_.size())) {
                selected_ = index;
                InvalidateRect(window_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            scrollRow_ -= delta > 0 ? 3 : -3;
            clampScroll();
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        }
        case WM_KEYDOWN: {
            if (wParam == VK_UP && selected_ > 0) {
                --selected_;
                if (selected_ < scrollRow_) scrollRow_ = selected_;
            } else if (wParam == VK_DOWN &&
                       selected_ + 1 < static_cast<int>(commits_.size())) {
                ++selected_;
                if (selected_ >= scrollRow_ + visibleRows()) ++scrollRow_;
            } else if (wParam == VK_F5) {
                refresh();
                return 0;
            } else if (wParam == VK_HOME) {
                selected_ = 0;
                scrollRow_ = 0;
            } else if (wParam == VK_END) {
                selected_ = static_cast<int>(commits_.size()) - 1;
                scrollRow_ = std::max(0, selected_ - visibleRows() + 1);
            } else {
                return 0;
            }
            clampScroll();
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        }
    }
    return DefWindowProcW(window_, msg, wParam, lParam);
}

}  // namespace nc
