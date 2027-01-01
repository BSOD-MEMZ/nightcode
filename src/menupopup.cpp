#include "menupopup.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cwchar>
#include <vector>

#include "anim.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "wincompat.hpp"

namespace nc {
namespace {

// VS Code 1.104 menu widget (menu.ts getMenuWidgetCSS + dark_plus dark_vs):
// 13 px font, 2em rows (26 px), 4 px vertical padding, 2em label/keybinding
// padding, 4 px row side margin with a 4 px radius, #252526 background,
// #454545 separator, menu.selection* for the highlighted row.
constexpr int kItemHeight = 26;
constexpr int kPadX = 26;
constexpr int kPadY = 4;
constexpr int kMinWidth = 160;
constexpr int kShortcutGap = 32;
constexpr int kSubmenuArrowSize = 16;
constexpr int kSeparatorHeight = 11;
constexpr int kRowInset = 4;

// One laid-out list: the main menu or its (single) submenu. The geometry is
// shared so the probe can report the same values the painter uses.
struct MenuList {
    const MenuItem *items = nullptr;
    int count = 0;
    int width = 0;
    int height = 0;
    std::vector<int> itemTop;
    std::vector<int> itemHeight;
};

struct State {
    MenuList main;
    MenuList sub;
    int hover = -1;
    int subHover = -1;
    int submenuRow = -1;
    int subLeft = 0;
    int subTop = 0;
    bool subActive = false;
    int chosen = 0;
    bool running = true;
    Theme theme;
    HFONT font = nullptr;
    int dpi = 96;
    std::wstring assetDir;
    int windowWidth = 0;
    int windowHeight = 0;
    bool leaveTracking = false;

    // Offscreen backbuffer. The popup used to paint straight into the window DC,
    // so every hover change and the 16 ms fade timer exposed a half-painted frame
    // (the background fill before the rows). One BitBlt of a fully composed
    // frame makes the update atomic.
    HDC backDc = nullptr;
    HBITMAP backBmp = nullptr;
    HGDIOBJ backOld = nullptr;
    int backW = 0;
    int backH = 0;

    // Touch tracking. A tap picks the row the finger landed on (not where it
    // lifted), so a slight drift does not fall into a separator or outside the
    // popup. Only used when RegisterTouchWindow succeeded.
    bool touchRegistered = false;
    bool touchActive = false;
    bool touchDownInside = false;
    POINT touchDown{0, 0};
    uint64_t openedMs = 0;

    ~State() { releaseBackbuffer(); }

    void releaseBackbuffer() {
        if (backDc) {
            if (backOld) SelectObject(backDc, backOld);
            DeleteDC(backDc);
            backDc = nullptr;
            backOld = nullptr;
        }
        if (backBmp) {
            DeleteObject(backBmp);
            backBmp = nullptr;
        }
        backW = 0;
        backH = 0;
    }

    bool ensureBackbuffer(HDC reference, int width, int height) {
        if (backDc && backBmp && backW == width && backH == height) return true;
        releaseBackbuffer();
        backDc = CreateCompatibleDC(reference);
        if (!backDc) return false;
        backBmp = CreateCompatibleBitmap(reference, width, height);
        if (!backBmp) {
            DeleteDC(backDc);
            backDc = nullptr;
            return false;
        }
        backOld = SelectObject(backDc, backBmp);
        backW = width;
        backH = height;
        return true;
    }
};

// The popup currently pumping its modal loop, so the shell's touch handler can
// dismiss it when a finger lands outside.
HWND g_activePopup = nullptr;

// Touch promoted to mouse input carries the tablet/touch signature in the extra
// info; bit 0x80 distinguishes touch (1) from pen (0). The popup drives touch
// through WM_TOUCH, so promoted touch clicks must not also run clickAt — and in
// particular the promoted click of the tap that opened the menu (which arrives
// right after ShowWindow) must not dismiss it.
bool isTouchPromotedMouse() {
    const ULONG_PTR extra = static_cast<ULONG_PTR>(GetMessageExtraInfo());
    return (extra & 0xFFFFFF00u) == 0xFF515700u && (extra & 0x80u) != 0;
}

int S(const State &state, int value) { return MulDiv(value, state.dpi, 96); }

int textWidth(HDC dc, HFONT font, const wchar_t *text) {
    if (!text || !text[0]) return 0;
    HGDIOBJ old = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, text, static_cast<int>(wcslen(text)), &size);
    SelectObject(dc, old);
    return size.cx;
}

// A submenu row and a separator both have command 0, so the presence of a
// submenu is what distinguishes them.
bool isSeparator(const MenuItem &item) { return item.command == 0 && item.submenu == nullptr; }
bool hasSubmenu(const MenuItem &item) { return item.submenu != nullptr && item.submenuCount > 0; }

void layoutList(State &state, MenuList &list, HDC dc) {
    int widest = S(state, kMinWidth);
    for (int k = 0; k < list.count; ++k) {
        const MenuItem &item = list.items[k];
        if (isSeparator(item)) continue;
        const int labelWidth = textWidth(dc, state.font, item.label);
        int total = S(state, kPadX) * 2 + labelWidth;
        if (hasSubmenu(item)) {
            total += S(state, kShortcutGap) + S(state, kSubmenuArrowSize);
        } else if (item.shortcut && item.shortcut[0]) {
            total += S(state, kShortcutGap) + textWidth(dc, state.font, item.shortcut);
        }
        widest = std::max(widest, total);
    }
    list.width = widest;

    list.itemTop.assign(static_cast<size_t>(list.count), 0);
    list.itemHeight.assign(static_cast<size_t>(list.count), 0);

    int y = S(state, kPadY);
    for (int k = 0; k < list.count; ++k) {
        const int h = isSeparator(list.items[k]) ? S(state, kSeparatorHeight)
                                                 : S(state, kItemHeight);
        list.itemTop[static_cast<size_t>(k)] = y;
        list.itemHeight[static_cast<size_t>(k)] = h;
        y += h;
    }
    list.height = y + S(state, kPadY);
}

// A point is over a row only when it is inside the menu horizontally too. The
// old coordinate-only hit test highlighted a row for a cursor that was left of
// the menu (the y coordinate alone decided it).
int hitTestList(const MenuList &list, int originX, int originY, POINT pt) {
    const int x = pt.x - originX;
    const int y = pt.y - originY;
    if (x < 0 || x >= list.width || y < 0 || y >= list.height) return -1;
    for (int k = 0; k < list.count; ++k) {
        const int top = list.itemTop[static_cast<size_t>(k)];
        const int bottom = top + list.itemHeight[static_cast<size_t>(k)];
        if (y >= top && y < bottom) return k;
    }
    return -1;
}

int firstSelectable(const MenuList &list) {
    for (int k = 0; k < list.count; ++k) {
        if (!isSeparator(list.items[k])) return k;
    }
    return -1;
}

int moveSelectionInList(const MenuList &list, int index, int delta) {
    if (list.count <= 0) return -1;
    for (int step = 0; step < list.count; ++step) {
        index += delta;
        if (index < 0) index = list.count - 1;
        if (index >= list.count) index = 0;
        if (!isSeparator(list.items[index])) return index;
    }
    return -1;
}

void updateWindowShape(State &state, HWND hwnd) {
    int width = state.main.width;
    int height = state.main.height;
    if (state.submenuRow >= 0) {
        width = std::max(width, state.subLeft + state.sub.width);
        height = std::max(height, state.subTop + state.sub.height);
    }
    state.windowWidth = width;
    state.windowHeight = height;

    RECT current{};
    GetClientRect(hwnd, &current);
    if (current.right - current.left != width || current.bottom - current.top != height)
        SetWindowPos(hwnd, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);

    HRGN region = CreateRoundRectRgn(0, 0, state.main.width + 1, state.main.height + 1,
                                     S(state, 10), S(state, 10));
    if (state.submenuRow >= 0) {
        HRGN subRegion =
            CreateRoundRectRgn(state.subLeft, state.subTop, state.subLeft + state.sub.width + 1,
                               state.subTop + state.sub.height + 1, S(state, 10), S(state, 10));
        // CombineRgn cannot use the same region as an input and the destination.
        HRGN combined = CreateRectRgn(0, 0, 0, 0);
        CombineRgn(combined, region, subRegion, RGN_OR);
        DeleteObject(region);
        DeleteObject(subRegion);
        region = combined;
    }
    // bRedraw FALSE: the InvalidateRect below schedules one buffered frame. A
    // synchronous redraw here painted the new shape before the submenu rows were
    // laid out into the backbuffer, which showed up as a torn frame on open.
    SetWindowRgn(hwnd, region, FALSE);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void openSubmenu(State &state, HWND hwnd, int row, bool selectFirst) {
    if (row < 0 || row >= state.main.count) return;
    const MenuItem &item = state.main.items[row];
    if (!hasSubmenu(item)) return;
    if (state.submenuRow == row) {
        if (selectFirst && state.subHover < 0) {
            state.subHover = firstSelectable(state.sub);
            state.subActive = true;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return;
    }

    state.submenuRow = row;
    state.sub.items = item.submenu;
    state.sub.count = item.submenuCount;
    state.subHover = -1;
    state.subActive = false;

    HDC screen = GetDC(nullptr);
    layoutList(state, state.sub, screen);
    ReleaseDC(nullptr, screen);

    state.subLeft = std::max(0, state.main.width - 1);
    state.subTop = std::max(0, state.main.itemTop[static_cast<size_t>(row)] - S(state, kPadY));

    // Keep the child inside the monitor's work area: the parent popup was
    // clamped there, but growing down/right for the child can push it off screen
    // (e.g. a low row in a short window). Shift it up, like layout2d does.
    RECT windowRect{};
    GetWindowRect(hwnd, &windowRect);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const int workBottom = static_cast<int>(monitor.rcWork.bottom) - windowRect.top;
        if (state.subTop + state.sub.height > workBottom) {
            state.subTop = std::max(0, workBottom - state.sub.height);
        }
    }

    if (selectFirst) {
        state.subHover = firstSelectable(state.sub);
        state.subActive = true;
    }
    updateWindowShape(state, hwnd);
}

void closeSubmenu(State &state, HWND hwnd) {
    if (state.submenuRow < 0) return;
    state.submenuRow = -1;
    state.sub.items = nullptr;
    state.sub.count = 0;
    state.sub.width = 0;
    state.sub.height = 0;
    state.sub.itemTop.clear();
    state.sub.itemHeight.clear();
    state.subHover = -1;
    state.subActive = false;
    updateWindowShape(state, hwnd);
}

void commitSelection(State &state, HWND hwnd) {
    if (state.subActive && state.submenuRow >= 0) {
        if (state.subHover >= 0 && state.subHover < state.sub.count) {
            const int command = state.sub.items[state.subHover].command;
            if (command != 0) {
                state.chosen = command;
                state.running = false;
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            }
        }
        return;
    }
    if (state.hover >= 0 && state.hover < state.main.count) {
        const MenuItem &item = state.main.items[state.hover];
        if (hasSubmenu(item)) {
            openSubmenu(state, hwnd, state.hover, true);
            return;
        }
        if (item.command != 0) {
            state.chosen = item.command;
            state.running = false;
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
    }
}

void closePopup(State &state, HWND hwnd) {
    state.running = false;
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

void moveActiveSelection(State &state, HWND hwnd, int delta) {
    if (state.subActive && state.submenuRow >= 0) {
        const int next = moveSelectionInList(state.sub, state.subHover, delta);
        if (next >= 0 && next != state.subHover) {
            state.subHover = next;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return;
    }
    const int next = moveSelectionInList(state.main, state.hover, delta);
    if (next < 0) return;
    if (next == state.hover) return;
    state.hover = next;
    state.subActive = false;
    if (hasSubmenu(state.main.items[next])) {
        openSubmenu(state, hwnd, next, false);
    } else if (state.submenuRow >= 0) {
        closeSubmenu(state, hwnd);
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

void handleKey(State &state, HWND hwnd, WPARAM key) {
    switch (key) {
        case VK_ESCAPE:
            closePopup(state, hwnd);
            break;
        case VK_RETURN:
            commitSelection(state, hwnd);
            break;
        case VK_UP:
            moveActiveSelection(state, hwnd, -1);
            break;
        case VK_DOWN:
            moveActiveSelection(state, hwnd, 1);
            break;
        case VK_LEFT:
            if (state.submenuRow >= 0) {
                closeSubmenu(state, hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        case VK_RIGHT:
            if (state.submenuRow >= 0) {
                if (state.subHover < 0) state.subHover = firstSelectable(state.sub);
                state.subActive = true;
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (state.hover >= 0 && state.hover < state.main.count &&
                       hasSubmenu(state.main.items[state.hover])) {
                openSubmenu(state, hwnd, state.hover, true);
            }
            break;
        default:
            break;
    }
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

void strokeRounded(HDC dc, const RECT &rect, COLORREF colour, int radius) {
    HPEN pen = CreatePen(PS_SOLID, 1, colour);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void paintRows(State &state, HDC dc, const MenuList &list, int originX, int originY, int hover) {
    for (int k = 0; k < list.count; ++k) {
        const MenuItem &item = list.items[k];
        const int top = originY + list.itemTop[static_cast<size_t>(k)];
        const int height = list.itemHeight[static_cast<size_t>(k)];

        if (isSeparator(item)) {
            HPEN separator = CreatePen(PS_SOLID, 1, RGB(state.theme.menuSeparatorBackground.r,
                                                        state.theme.menuSeparatorBackground.g,
                                                        state.theme.menuSeparatorBackground.b));
            HGDIOBJ previous = SelectObject(dc, separator);
            const int y = top + height / 2;
            MoveToEx(dc, originX, y, nullptr);
            LineTo(dc, originX + list.width, y);
            SelectObject(dc, previous);
            DeleteObject(separator);
            continue;
        }

        const bool selected = k == hover;
        RECT row{originX + S(state, kRowInset), top, originX + list.width - S(state, kRowInset),
                 top + height};
        if (selected) {
            fillRounded(dc, row,
                        RGB(state.theme.menuSelectionBackground.r,
                            state.theme.menuSelectionBackground.g,
                            state.theme.menuSelectionBackground.b),
                        S(state, 4));
        }

        const Rgba fg =
            selected ? state.theme.menuSelectionForeground : state.theme.foreground;
        SetTextColor(dc, RGB(fg.r, fg.g, fg.b));

        // menu.ts: a checked action renders the codicon check (16 px) in the icon
        // space before the label; the 1.8em label padding leaves room for it.
        if (item.checked && !state.assetDir.empty()) {
            RECT glyph{row.left + S(state, 5), top + (height - S(state, 16)) / 2,
                       row.left + S(state, 5) + S(state, 16),
                       top + (height + S(state, 16)) / 2};
            drawCodiconGlyph(dc, state.assetDir, 0xEAB2u /* check */, 16, state.dpi, fg, glyph);
        }

        RECT label{row.left + S(state, kPadX), top, row.right - S(state, kPadX), top + height};
        DrawTextW(dc, item.label, -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        if (hasSubmenu(item)) {
            const int icon = S(state, kSubmenuArrowSize);
            // menu.ts: the indicator is a 16 px Codicon.menuSubmenu (chevron-right)
            // at the row's right edge; its ::before has a -20 px right margin
            // after the 1.8em padding, which leaves the glyph ~9 px from the row
            // edge (the row itself is inset 4 px).
            RECT arrow{row.right - S(state, 9) - icon, top, row.right - S(state, 9),
                       top + height};
            // The chevron is a codicon, not a hand-drawn glyph. The menu popup
            // is GDI, so it goes through the same vector rasteriser the chrome
            // uses. A caller that did not pass its asset directory simply has no
            // affordance rather than an invented triangle.
            if (!state.assetDir.empty()) {
                drawCodiconGlyph(dc, state.assetDir, 0xEAB6u, kSubmenuArrowSize, state.dpi, fg,
                                 arrow);
            }
        } else if (item.shortcut && item.shortcut[0]) {
            const Rgba dim = selected ? state.theme.menuSelectionForeground
                                      : state.theme.descriptionForeground;
            SetTextColor(dc, RGB(dim.r, dim.g, dim.b));
            RECT shortcut{row.left, top, row.right - S(state, kPadX), top + height};
            DrawTextW(dc, item.shortcut, -1, &shortcut,
                      DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }
    }
}

void paint(State &state, HWND hwnd, HDC dc) {
    RECT client{};
    GetClientRect(hwnd, &client);
    const int width = std::max<int>(1, client.right - client.left);
    const int height = std::max<int>(1, client.bottom - client.top);

    // Compose the whole frame offscreen, then present it with a single BitBlt.
    const bool buffered = state.ensureBackbuffer(dc, width, height);
    HDC target = buffered ? state.backDc : dc;

    // The menu font must be selected *before* any text is drawn. CreateFontW in
    // showMenuPopup only measures the labels; without this SelectObject every
    // DrawTextW fell through to the DC's default System font, which is what made
    // the whole menu render in the Win3.x bitmap face.
    HGDIOBJ previousFont = nullptr;
    if (state.font) previousFont = SelectObject(target, state.font);

    const RECT frame{0, 0, width, height};
    HBRUSH background = CreateSolidBrush(RGB(state.theme.widgetBackground.r,
                                             state.theme.widgetBackground.g,
                                             state.theme.widgetBackground.b));
    FillRect(target, &frame, background);
    DeleteObject(background);

    const COLORREF borderColour = RGB(state.theme.widgetBorder.r, state.theme.widgetBorder.g,
                                      state.theme.widgetBorder.b);
    strokeRounded(target, RECT{0, 0, state.main.width, state.main.height}, borderColour,
                  S(state, 5));
    if (state.submenuRow >= 0) {
        strokeRounded(target,
                      RECT{state.subLeft, state.subTop, state.subLeft + state.sub.width,
                           state.subTop + state.sub.height},
                      borderColour, S(state, 5));
    }

    SetBkMode(target, TRANSPARENT);
    paintRows(state, target, state.main, 0, 0, state.hover);
    if (state.submenuRow >= 0) {
        paintRows(state, target, state.sub, state.subLeft, state.subTop, state.subHover);
    }

    if (previousFont) SelectObject(target, previousFont);
    if (buffered) BitBlt(dc, 0, 0, width, height, state.backDc, 0, 0, SRCCOPY);
}

void updateMouseHover(State &state, HWND hwnd, POINT pt) {
    if (state.submenuRow >= 0) {
        const int subIndex = hitTestList(state.sub, state.subLeft, state.subTop, pt);
        if (subIndex >= 0) {
            if (subIndex != state.subHover || !state.subActive) {
                state.subHover = subIndex;
                state.subActive = true;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return;
        }
    }

    const int mainIndex = hitTestList(state.main, 0, 0, pt);
    if (mainIndex >= 0 && !isSeparator(state.main.items[mainIndex])) {
        bool changed = false;
        if (mainIndex != state.hover) {
            state.hover = mainIndex;
            changed = true;
        }
        if (mainIndex == state.submenuRow) {
            // The pointer is back over the parent row; keyboard focus returns to
            // the main list while the child stays visible.
            if (state.subActive) {
                state.subActive = false;
                changed = true;
            }
        } else {
            if (state.submenuRow >= 0) {
                closeSubmenu(state, hwnd);
                changed = true;
            }
            if (hasSubmenu(state.main.items[mainIndex])) {
                openSubmenu(state, hwnd, mainIndex, false);
                changed = true;
            }
        }
        if (changed) InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }

    // The pointer is inside the main rectangle but over padding/separator, or
    // outside the popup altogether. Clear the main highlight and close the child
    // rather than leaving it floating over nothing.
    const int nextHover = mainIndex >= 0 ? mainIndex : -1;
    if (state.hover != nextHover || state.submenuRow >= 0) {
        state.hover = nextHover;
        if (state.submenuRow >= 0) closeSubmenu(state, hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void updateTouchHover(State &state, HWND hwnd, POINT pt) {
    if (state.submenuRow >= 0) {
        const int subIndex = hitTestList(state.sub, state.subLeft, state.subTop, pt);
        if (subIndex >= 0) {
            if (subIndex != state.subHover) {
                state.subHover = subIndex;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return;
        }
    }
    const int mainIndex = hitTestList(state.main, 0, 0, pt);
    const int next = mainIndex >= 0 && !isSeparator(state.main.items[mainIndex]) ? mainIndex : -1;
    if (next != state.hover) {
        state.hover = next;
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void clickAt(State &state, HWND hwnd, POINT pt) {
    RECT client{};
    GetClientRect(hwnd, &client);
    const bool inMain = pt.x >= 0 && pt.x < state.main.width && pt.y >= 0 &&
                        pt.y < state.main.height;
    const bool inSub = state.submenuRow >= 0 && pt.x >= state.subLeft &&
                       pt.x < state.subLeft + state.sub.width && pt.y >= state.subTop &&
                       pt.y < state.subTop + state.sub.height;
    if (!inMain && !inSub) {
        closePopup(state, hwnd);
        return;
    }

    if (inSub) {
        const int index = hitTestList(state.sub, state.subLeft, state.subTop, pt);
        if (index >= 0) {
            state.subHover = index;
            state.subActive = true;
            InvalidateRect(hwnd, nullptr, FALSE);
            commitSelection(state, hwnd);
        }
        return;
    }

    const int index = hitTestList(state.main, 0, 0, pt);
    if (index < 0) return;
    state.hover = index;
    if (hasSubmenu(state.main.items[index])) {
        openSubmenu(state, hwnd, index, true);
        InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }
    commitSelection(state, hwnd);
}

LRESULT CALLBACK popupProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto *state = reinterpret_cast<State *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
        case WM_NCCREATE:
            return TRUE;
        case WM_PAINT: {
            if (!state) return 0;
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            paint(*state, hwnd, dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            // paint() fills every pixel of the backbuffer; erasing the window
            // first is what produced the grey flash between frames.
            return 1;
        case WM_MOUSEMOVE: {
            if (!state) return 0;
            if (state->touchRegistered && isTouchPromotedMouse()) return 0;
            const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            updateMouseHover(*state, hwnd, pt);
            // Leaving the menu must also drop the highlight, which the capture
            // prevents WM_MOUSELEAVE from doing on its own.
            if (!state->leaveTracking) {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
                state->leaveTracking = TrackMouseEvent(&track) != 0;
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            if (!state) return 0;
            state->leaveTracking = false;
            if (state->hover != -1 || state->submenuRow >= 0) {
                state->hover = -1;
                if (state->submenuRow >= 0) closeSubmenu(*state, hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            if (!state) return 0;
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (state->touchRegistered && isTouchPromotedMouse()) {
                // Touch is handled through WM_TOUCH. The one promoted click that
                // matters is the opening tap arriving just after ShowWindow: it
                // lands on the title that opened the menu (outside the popup) and
                // would immediately close it. A real outside tap later still
                // dismisses the menu.
                if (GetTickCount64() - state->openedMs < 300) return 0;
                clickAt(*state, hwnd, point);
                return 0;
            }
            clickAt(*state, hwnd, point);
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
            if (state && state->touchRegistered && isTouchPromotedMouse()) return 0;
            break;
        case WM_TOUCH: {
            // Menus are owned popups: handling WM_TOUCH directly makes a tap
            // highlight on finger-down and commit on finger-up. The row is taken
            // from the finger-down point, so a small drift while lifting cannot
            // miss the item. NOTE: the popup's modal loop must not run inside the
            // owner's WM_TOUCH handler — Windows stops delivering further touches
            // to it until that handler returns. The shell posts its replayed tap
            // (kTouchTapMessage) for exactly this reason.
            if (!state) return 0;
            const UINT count = LOWORD(wParam);
            std::vector<TOUCHINPUT> inputs(count);
            if (!GetTouchInputInfo(reinterpret_cast<HTOUCHINPUT>(lParam), count,
                                   inputs.data(), sizeof(TOUCHINPUT))) {
                return DefWindowProcW(hwnd, msg, wParam, lParam);
            }
            RECT client{};
            GetClientRect(hwnd, &client);
            POINT at{static_cast<int>(TOUCH_COORD_TO_PIXEL(inputs[0].x)),
                     static_cast<int>(TOUCH_COORD_TO_PIXEL(inputs[0].y))};
            ScreenToClient(hwnd, &at);
            const DWORD flags = inputs[0].dwFlags;
            CloseTouchInputHandle(reinterpret_cast<HTOUCHINPUT>(lParam));

            const bool inside = PtInRect(&client, at) != 0;
            const bool down = (flags & TOUCHEVENTF_DOWN) != 0;
            const bool up = (flags & TOUCHEVENTF_UP) != 0;

            if (down) {
                state->touchActive = true;
                state->touchDown = at;
                state->touchDownInside = inside;
            }
            if ((down || (!up && state->touchActive)) && inside) {
                updateTouchHover(*state, hwnd, at);
            }
            if (up && state->touchActive) {
                state->touchActive = false;
                if (state->touchDownInside) {
                    // Pick the row the finger landed on; a small drift while
                    // lifting must not move the choice to a neighbour.
                    clickAt(*state, hwnd, state->touchDown);
                } else {
                    // A finger that lands outside the menu dismisses it, like a
                    // click elsewhere.
                    closePopup(*state, hwnd);
                }
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (!state) return 0;
            handleKey(*state, hwnd, wParam);
            return 0;
        case WM_ACTIVATE:
            // A menu must not close just because activation failed (a background
            // process cannot always take the foreground). Outside clicks are
            // handled by the mouse capture in showMenuPopup instead.
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (state) state->running = false;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// The menu must use the same family and size as the rest of the chrome, or it
// falls back to the DC's bitmap System font (the Win3.x look). Shared by the
// popup and probeMenuPopup so the probe measures the font that is really used.
HFONT createMenuFont(const Theme &theme, int dpi) {
    const wchar_t *family = uiFontFamily();
    return CreateFontW(-MulDiv(theme.uiFontSizePx, dpi > 0 ? dpi : 96, 96), 0, 0, 0,
                       FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, family);
}

}  // namespace

MenuMetrics measureMenuPopup(HWND owner, const MenuItem *items, int count,
                             const Theme &theme, const std::wstring &assetDir) {
    MenuMetrics metrics;
    if (!items || count <= 0) return metrics;
    HDC screen = GetDC(nullptr);
    const int dpi = owner ? static_cast<int>(wincompat::dpiForWindow(owner))
                          : static_cast<int>(wincompat::systemDpi());
    State state;
    state.main.items = items;
    state.main.count = count;
    state.theme = theme;
    state.dpi = dpi > 0 ? dpi : 96;
    state.assetDir = assetDir;
    state.font = createMenuFont(theme, state.dpi);
    layoutList(state, state.main, screen);
    metrics.width = state.main.width;
    metrics.height = state.main.height;
    ReleaseDC(nullptr, screen);
    DeleteObject(state.font);
    return metrics;
}

int showMenuPopup(HWND owner, int x, int y, const MenuItem *items, int count,
                  const Theme &theme, const std::wstring &assetDir) {
    if (!items || count <= 0) return 0;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DROPSHADOW;
        wc.lpfnWndProc = popupProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"NC_MenuPopup";
        RegisterClassExW(&wc);
        registered = true;
    }

    HDC screen = GetDC(nullptr);
    const int dpi = owner ? static_cast<int>(wincompat::dpiForWindow(owner))
                          : static_cast<int>(wincompat::systemDpi());
    State state;
    state.main.items = items;
    state.main.count = count;
    state.theme = theme;
    state.dpi = dpi > 0 ? dpi : 96;
    state.assetDir = assetDir;
    state.font = createMenuFont(theme, state.dpi);
    layoutList(state, state.main, screen);
    ReleaseDC(nullptr, screen);

    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromPoint(POINT{x, y}, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const int right = static_cast<int>(monitor.rcWork.right);
        const int bottom = static_cast<int>(monitor.rcWork.bottom);
        const int left = static_cast<int>(monitor.rcWork.left);
        const int top = static_cast<int>(monitor.rcWork.top);
        if (x + state.main.width > right) x = right - state.main.width;
        if (y + state.main.height > bottom) y = std::max(top, y - state.main.height);
        x = std::max(x, left);
        y = std::max(y, top);
    }

    HWND hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"NC_MenuPopup", L"",
                                WS_POPUP, x, y, state.main.width, state.main.height, owner, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) {
        DeleteObject(state.font);
        return 0;
    }
    state.windowWidth = state.main.width;
    state.windowHeight = state.main.height;
    HRGN region = CreateRoundRectRgn(0, 0, state.main.width + 1, state.main.height + 1,
                                     S(state, 10), S(state, 10));
    SetWindowRgn(hwnd, region, FALSE);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));
    // A menu on a touch screen must be usable by finger: opt in to WM_TOUCH and
    // handle tap-down (highlight) / tap-up (commit) in popupProc. TWF_WANTPALM
    // skips palm rejection so the first tap is not delayed.
    state.touchRegistered = RegisterTouchWindow(hwnd, TWF_WANTPALM) != FALSE;
    state.openedMs = GetTickCount64();

    nc::preparePopupFade(hwnd, 40);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    // Capture the mouse so a click anywhere outside the menu dismisses it, even
    // when the popup could not take the foreground.
    SetCapture(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
    UpdateWindow(hwnd);
    nc::startPopupFade(hwnd, 100, 0, 255);

    g_activePopup = hwnd;
    MSG msg;
    while (state.running && GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_QUIT) {
            PostQuitMessage(static_cast<int>(msg.wParam));
            break;
        }
        // Keyboard is handled here rather than in the window proc so menu
        // navigation works even if the popup never receives focus.
        if (msg.message == WM_KEYDOWN) {
            handleKey(state, hwnd, msg.wParam);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    g_activePopup = nullptr;
    if (GetCapture() == hwnd) ReleaseCapture();
    if (IsWindow(hwnd)) DestroyWindow(hwnd);

    DeleteObject(state.font);
    return state.chosen;
}

bool menuPopupVisible() { return g_activePopup != nullptr && IsWindow(g_activePopup); }

void dismissMenuPopup() {
    if (g_activePopup && IsWindow(g_activePopup)) PostMessageW(g_activePopup, WM_CLOSE, 0, 0);
}

MenuProbe probeMenuPopup(const MenuItem *items, int count, const Theme &theme,
                         const std::wstring &assetDir) {
    MenuProbe probe;
    if (!items || count <= 0) return probe;

    HDC screen = GetDC(nullptr);
    State state;
    state.main.items = items;
    state.main.count = count;
    state.theme = theme;
    state.assetDir = assetDir;
    const int dpi = GetDeviceCaps(screen, LOGPIXELSY);
    state.dpi = dpi > 0 ? dpi : 96;
    state.font = createMenuFont(theme, state.dpi);
    layoutList(state, state.main, screen);

    // What the painter will actually select: the height and the TrueType flag are
    // read back from GDI, not from the request, because a missing family silently
    // substitutes a bitmap face and that substitution is the bug being guarded.
    HGDIOBJ previous = SelectObject(screen, state.font);
    if (previous && previous != HGDI_ERROR) {
        TEXTMETRICW metrics{};
        if (GetTextMetricsW(screen, &metrics)) {
            probe.fontHeight = static_cast<int>(metrics.tmHeight);
            probe.fontIsTrueType = metrics.tmPitchAndFamily & TMPF_TRUETYPE ? true : false;
        }
        SelectObject(screen, previous);
    }

    probe.width = state.main.width;
    probe.height = state.main.height;
    probe.firstRowHeight =
        state.main.itemHeight.empty() ? 0 : state.main.itemHeight[0];

    // Hit test the first item from three places: over it, left of the menu, and
    // right of it. The last two must report "no row" — the coordinate-only hit
    // test highlighted a row for a cursor that was never horizontally over it.
    if (!state.main.itemTop.empty()) {
        const int rowY = state.main.itemTop[0] + state.main.itemHeight[0] / 2;
        probe.rowInsideMenu = hitTestList(state.main, 0, 0, POINT{state.main.width / 2, rowY});
        probe.rowAboveMenu = hitTestList(state.main, 0, 0, POINT{-10, rowY});
        probe.rowPastRight =
            hitTestList(state.main, 0, 0, POINT{state.main.width + 10, rowY});
    }

    ReleaseDC(nullptr, screen);
    DeleteObject(state.font);
    return probe;
}

}  // namespace nc
