#include "menupopup.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cwchar>
#include <vector>

#include "i18n.hpp"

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
constexpr int kSeparatorHeight = 11;
constexpr int kRowInset = 4;

struct State {
    const MenuItem *items = nullptr;
    int count = 0;
    int hover = -1;
    int chosen = 0;
    bool running = true;
    Theme theme;
    HFONT font = nullptr;
    int dpi = 96;
    int width = 0;
    int height = 0;
    std::vector<int> itemTop;
    std::vector<int> itemHeight;
};

int S(const State &state, int value) { return MulDiv(value, state.dpi, 96); }

int textWidth(HDC dc, HFONT font, const wchar_t *text) {
    if (!text || !text[0]) return 0;
    HGDIOBJ old = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, text, static_cast<int>(wcslen(text)), &size);
    SelectObject(dc, old);
    return size.cx;
}

Rgba blendOver(Rgba foreground, Rgba background) {
    const int alpha = foreground.a;
    if (alpha >= 255) return foreground;
    auto mix = [alpha](uint8_t f, uint8_t b) {
        return static_cast<uint8_t>((f * alpha + b * (255 - alpha) + 127) / 255);
    };
    return Rgba{mix(foreground.r, background.r), mix(foreground.g, background.g),
                mix(foreground.b, background.b), 255};
}

void computeLayout(State &state, HDC dc) {
    int widest = S(state, kMinWidth);
    for (int k = 0; k < state.count; ++k) {
        const MenuItem &item = state.items[k];
        if (item.command == 0) continue;
        const int labelWidth = textWidth(dc, state.font, item.label);
        const int shortcutWidth = textWidth(dc, state.font, item.shortcut);
        const int total = S(state, kPadX) * 2 + labelWidth +
                          (shortcutWidth > 0 ? S(state, kShortcutGap) + shortcutWidth : 0);
        widest = std::max(widest, total);
    }
    state.width = widest;

    state.itemTop.assign(static_cast<size_t>(state.count), 0);
    state.itemHeight.assign(static_cast<size_t>(state.count), 0);

    int y = S(state, kPadY);
    for (int k = 0; k < state.count; ++k) {
        const int h = (state.items[k].command == 0) ? S(state, kSeparatorHeight)
                                                    : S(state, kItemHeight);
        state.itemTop[static_cast<size_t>(k)] = y;
        state.itemHeight[static_cast<size_t>(k)] = h;
        y += h;
    }
    state.height = y + S(state, kPadY);
}

int hitTest(const State &state, int y) {
    for (int k = 0; k < state.count; ++k) {
        const int top = state.itemTop[static_cast<size_t>(k)];
        const int bottom = top + state.itemHeight[static_cast<size_t>(k)];
        if (y >= top && y < bottom) return k;
    }
    return -1;
}

void moveSelection(State &state, HWND hwnd, int delta) {
    int index = state.hover;
    for (int step = 0; step < state.count; ++step) {
        index += delta;
        if (index < 0) index = state.count - 1;
        if (index >= state.count) index = 0;
        if (state.items[index].command != 0) break;
    }
    state.hover = index;
    InvalidateRect(hwnd, nullptr, FALSE);
}

void commit(State &state, HWND hwnd) {
    if (state.hover >= 0 && state.hover < state.count) {
        const int command = state.items[state.hover].command;
        if (command != 0) {
            state.chosen = command;
            state.running = false;
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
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

void paint(State &state, HWND hwnd, HDC dc) {
    RECT client{};
    GetClientRect(hwnd, &client);

    HBRUSH background = CreateSolidBrush(RGB(state.theme.widgetBackground.r,
                                             state.theme.widgetBackground.g,
                                             state.theme.widgetBackground.b));
    FillRect(dc, &client, background);
    DeleteObject(background);

    HPEN border = CreatePen(PS_SOLID, 1, RGB(state.theme.widgetBorder.r,
                                             state.theme.widgetBorder.g,
                                             state.theme.widgetBorder.b));
    HGDIOBJ oldPen = SelectObject(dc, border);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    // A square frame clipped by the rounded window region leaves chamfered
    // corners that read as an octagon; stroke the rounded outline instead.
    RoundRect(dc, 0, 0, client.right, client.bottom, S(state, 10), S(state, 10));
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(border);

    SetBkMode(dc, TRANSPARENT);

    for (int k = 0; k < state.count; ++k) {
        const MenuItem &item = state.items[k];
        const int top = state.itemTop[static_cast<size_t>(k)];
        const int height = state.itemHeight[static_cast<size_t>(k)];

        if (item.command == 0) {
            HPEN separator = CreatePen(PS_SOLID, 1, RGB(state.theme.menuSeparatorBackground.r,
                                                        state.theme.menuSeparatorBackground.g,
                                                        state.theme.menuSeparatorBackground.b));
            HGDIOBJ previous = SelectObject(dc, separator);
            const int y = top + height / 2;
            MoveToEx(dc, 0, y, nullptr);
            LineTo(dc, client.right, y);
            SelectObject(dc, previous);
            DeleteObject(separator);
            continue;
        }

        const bool selected = k == state.hover;
        RECT row{S(state, kRowInset), top, client.right - S(state, kRowInset), top + height};
        if (selected) {
            fillRounded(dc, row,
                        RGB(state.theme.menuSelectionBackground.r,
                            state.theme.menuSelectionBackground.g,
                            state.theme.menuSelectionBackground.b),
                        S(state, 4));
        }

        const Rgba fg = selected ? state.theme.menuSelectionForeground
                                 : Rgba{204, 204, 204, 255};
        SetTextColor(dc, RGB(fg.r, fg.g, fg.b));

        RECT label{row.left + S(state, kPadX), top,
                   row.right - S(state, kPadX), top + height};
        DrawTextW(dc, item.label, -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        if (item.shortcut && item.shortcut[0]) {
            const Rgba dim = selected ? state.theme.menuSelectionForeground
                                      : Rgba{156, 156, 156, 255};
            SetTextColor(dc, RGB(dim.r, dim.g, dim.b));
            RECT shortcut{row.left, top, row.right - S(state, kPadX), top + height};
            DrawTextW(dc, item.shortcut, -1, &shortcut,
                      DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }
    }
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
        case WM_MOUSEMOVE: {
            if (!state) return 0;
            const int index = hitTest(*state, GET_Y_LPARAM(lParam));
            if (index != state->hover) {
                state->hover = index;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            if (!state) return 0;
            RECT client{};
            GetClientRect(hwnd, &client);
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (!PtInRect(&client, point)) {
                state->running = false;
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
                return 0;
            }
            state->hover = hitTest(*state, point.y);
            commit(*state, hwnd);
            return 0;
        }
        case WM_KEYDOWN: {
            if (!state) return 0;
            switch (wParam) {
                case VK_ESCAPE:
                    state->running = false;
                    PostMessageW(hwnd, WM_CLOSE, 0, 0);
                    return 0;
                case VK_RETURN:
                    commit(*state, hwnd);
                    return 0;
                case VK_UP:
                    moveSelection(*state, hwnd, -1);
                    return 0;
                case VK_DOWN:
                    moveSelection(*state, hwnd, 1);
                    return 0;
                default:
                    return 0;
            }
        }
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

}  // namespace

int showMenuPopup(HWND owner, int x, int y, const MenuItem *items, int count,
                  const Theme &theme) {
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
    const int dpi = GetDeviceCaps(screen, LOGPIXELSY);
    State state;
    state.items = items;
    state.count = count;
    state.theme = theme;
    state.dpi = dpi > 0 ? dpi : 96;
    const wchar_t *family = isChinese() ? L"Microsoft YaHei UI" : L"Segoe UI";
    state.font = CreateFontW(-MulDiv(13, state.dpi, 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE,
                             FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family);
    computeLayout(state, screen);
    ReleaseDC(nullptr, screen);

    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromPoint(POINT{x, y}, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const int right = static_cast<int>(monitor.rcWork.right);
        const int bottom = static_cast<int>(monitor.rcWork.bottom);
        const int left = static_cast<int>(monitor.rcWork.left);
        const int top = static_cast<int>(monitor.rcWork.top);
        if (x + state.width > right) x = right - state.width;
        if (y + state.height > bottom) y = std::max(top, y - state.height);
        x = std::max(x, left);
        y = std::max(y, top);
    }

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"NC_MenuPopup", L"",
                                WS_POPUP, x, y, state.width, state.height, owner, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) {
        DeleteObject(state.font);
        return 0;
    }
    HRGN region = CreateRoundRectRgn(0, 0, state.width + 1, state.height + 1,
                                     MulDiv(10, state.dpi, 96), MulDiv(10, state.dpi, 96));
    SetWindowRgn(hwnd, region, FALSE);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));

    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    // Capture the mouse so a click anywhere outside the menu dismisses it, even
    // when the popup could not take the foreground.
    SetCapture(hwnd);
    InvalidateRect(hwnd, nullptr, TRUE);
    UpdateWindow(hwnd);

    MSG msg;
    while (state.running && GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_QUIT) {
            PostQuitMessage(static_cast<int>(msg.wParam));
            break;
        }
        // Keyboard is handled here rather than in the window proc so menu
        // navigation works even if the popup never receives focus.
        if (msg.message == WM_KEYDOWN) {
            switch (msg.wParam) {
                case VK_ESCAPE:
                    state.running = false;
                    PostMessageW(hwnd, WM_CLOSE, 0, 0);
                    break;
                case VK_RETURN:
                    commit(state, hwnd);
                    break;
                case VK_UP:
                    moveSelection(state, hwnd, -1);
                    break;
                case VK_DOWN:
                    moveSelection(state, hwnd, 1);
                    break;
                default:
                    break;
            }
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (GetCapture() == hwnd) ReleaseCapture();
    if (IsWindow(hwnd)) DestroyWindow(hwnd);

    DeleteObject(state.font);
    return state.chosen;
}

}  // namespace nc
