#include "menupopup.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cwchar>
#include <vector>

namespace nc {
namespace {

constexpr int kItemHeight = 24;
constexpr int kPadX = 12;
constexpr int kPadY = 4;
constexpr int kMinWidth = 190;
constexpr int kShortcutGap = 32;
constexpr int kSeparatorHeight = 7;

struct State {
    const MenuItem *items = nullptr;
    int count = 0;
    int hover = -1;
    int chosen = 0;
    bool running = true;
    Theme theme;
    HFONT font = nullptr;
    HFONT fontBold = nullptr;
    int width = 0;
    int height = 0;
    std::vector<int> itemTop;    // top of every row, in client coords
    std::vector<int> itemHeight; // separator rows are shorter
};

int textWidth(HDC dc, HFONT font, const wchar_t *text) {
    if (!text || !text[0]) return 0;
    HGDIOBJ old = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, text, static_cast<int>(wcslen(text)), &size);
    SelectObject(dc, old);
    return size.cx;
}

void computeLayout(State &state, HDC dc) {
    int widest = kMinWidth;
    for (int k = 0; k < state.count; ++k) {
        const MenuItem &item = state.items[k];
        if (item.command == 0) continue;
        const int labelWidth = textWidth(dc, state.font, item.label);
        const int shortcutWidth = textWidth(dc, state.font, item.shortcut);
        const int total = kPadX * 2 + labelWidth +
                          (shortcutWidth > 0 ? kShortcutGap + shortcutWidth : 0);
        widest = std::max(widest, total);
    }
    state.width = widest;

    state.itemTop.assign(static_cast<size_t>(state.count), 0);
    state.itemHeight.assign(static_cast<size_t>(state.count), 0);

    int y = kPadY;
    for (int k = 0; k < state.count; ++k) {
        const int h = (state.items[k].command == 0) ? kSeparatorHeight : kItemHeight;
        state.itemTop[static_cast<size_t>(k)] = y;
        state.itemHeight[static_cast<size_t>(k)] = h;
        y += h;
    }
    state.height = y + kPadY;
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

void paint(State &state, HWND hwnd, HDC dc) {
    RECT client{};
    GetClientRect(hwnd, &client);

    const Rgba bg = state.theme.widgetBackground;
    HBRUSH background = CreateSolidBrush(RGB(bg.r, bg.g, bg.b));
    FillRect(dc, &client, background);
    DeleteObject(background);

    HPEN border = CreatePen(PS_SOLID, 1, RGB(state.theme.widgetBorder.r,
                                             state.theme.widgetBorder.g,
                                             state.theme.widgetBorder.b));
    HGDIOBJ oldPen = SelectObject(dc, border);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, 0, 0, client.right, client.bottom);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(border);

    SetBkMode(dc, TRANSPARENT);

    for (int k = 0; k < state.count; ++k) {
        const MenuItem &item = state.items[k];
        const int top = state.itemTop[static_cast<size_t>(k)];
        const int height = state.itemHeight[static_cast<size_t>(k)];

        if (item.command == 0) {
            HPEN sep = CreatePen(PS_SOLID, 1, RGB(state.theme.border.r,
                                                  state.theme.border.g,
                                                  state.theme.border.b));
            HGDIOBJ previous = SelectObject(dc, sep);
            const int y = top + height / 2;
            MoveToEx(dc, kPadX, y, nullptr);
            LineTo(dc, client.right - kPadX, y);
            SelectObject(dc, previous);
            DeleteObject(sep);
            continue;
        }

        if (k == state.hover) {
            const Rgba sel = state.theme.listActiveSelectionBackground;
            HBRUSH brush = CreateSolidBrush(RGB(sel.r, sel.g, sel.b));
            RECT row{2, top, client.right - 2, top + height};
            FillRect(dc, &row, brush);
            DeleteObject(brush);
        }

        const bool highlighted = (k == state.hover);
        const Rgba fg = highlighted ? state.theme.listActiveSelectionForeground
                                    : state.theme.editorForeground;
        SetTextColor(dc, RGB(fg.r, fg.g, fg.b));

        RECT label{kPadX, top, client.right - kPadX, top + height};
        DrawTextW(dc, item.label, -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        if (item.shortcut && item.shortcut[0]) {
            const Rgba dim = state.theme.lineNumberForeground;
            SetTextColor(dc, RGB(dim.r, dim.g, dim.b));
            RECT shortcut{kPadX, top, client.right - kPadX, top + height};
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
            state->hover = hitTest(*state, GET_Y_LPARAM(lParam));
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
            if (LOWORD(wParam) == WA_INACTIVE && state && state->running) {
                state->running = false;
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            }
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
    state.font = CreateFontW(-MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    computeLayout(state, screen);
    ReleaseDC(nullptr, screen);

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"NC_MenuPopup", L"",
                                WS_POPUP, x, y, state.width, state.height, owner, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) {
        DeleteObject(state.font);
        return 0;
    }
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));

    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    InvalidateRect(hwnd, nullptr, TRUE);

    MSG msg;
    while (state.running && GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_QUIT) {
            PostQuitMessage(static_cast<int>(msg.wParam));
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (IsWindow(hwnd)) DestroyWindow(hwnd);

    DeleteObject(state.font);
    return state.chosen;
}

}  // namespace nc
