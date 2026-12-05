#include "suggestlist.hpp"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "icons.hpp"

namespace nc {
namespace {

// ---------------------------------------------------------------- utilities

int scale(int px, int dpi) { return MulDiv(px, dpi, 96); }

std::wstring widen(const std::string &text) {
    if (text.empty()) return std::wstring();
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                           nullptr, 0);
    if (length <= 0) return std::wstring();
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
}

Rgba blend(Rgba src, Rgba dst, double alpha) {
    auto mix = [alpha](uint8_t s, uint8_t d) {
        return static_cast<uint8_t>(std::lround(s * alpha + d * (1.0 - alpha)));
    };
    return Rgba{mix(src.r, dst.r), mix(src.g, dst.g), mix(src.b, dst.b), 255};
}

COLORREF colourOf(Rgba c) { return RGB(c.r, c.g, c.b); }

// Codicon + symbolIcon colour for one LSP CompletionItemKind
// (CompletionItemKinds.toIcon / symbolIcons.ts). Colour defaults are the dark
// registry values; `foreground` covers every kind that registers `foreground`.
struct KindVisual {
    unsigned codepoint;
    Rgba colour;
};

KindVisual visualForKind(int kind, const SuggestStyle &style) {
    const Rgba foreground = style.symbolForeground;
    const Rgba purple = style.symbolMethod;
    const Rgba blue = style.symbolField;
    const Rgba orange = style.symbolClass;
    switch (kind) {
        case 2: return {0xEA8C, purple };   // Method      -> symbol-method
        case 3: return {0xEA8C, purple };   // Function    -> symbol-function (same glyph)
        case 4: return {0xEA8C, purple };   // Constructor -> symbol-constructor
        case 5: return {0xEB5F, blue };     // Field
        case 6: return {0xEA88, blue };     // Variable
        case 7: return {0xEB5B, orange };   // Class
        case 8: return {0xEB61, blue };     // Interface
        case 9: return {0xEA8B, foreground };   // Module
        case 10: return {0xEB65, foreground };  // Property
        case 11: return {0xEA96, foreground };  // Unit
        case 12: return {0xEA95, foreground };  // Value
        case 13: return {0xEA95, orange };     // Enum
        case 14: return {0xEB62, foreground };  // Keyword
        case 15: return {0xEB66, foreground };  // Snippet
        case 16: return {0xEB5C, foreground };  // Color
        case 17: return {0xEB60, foreground };  // File
        case 18: return {0xEA94, foreground };  // Reference
        case 19: return {0xEA83, foreground };  // Folder
        case 20: return {0xEB5E, blue };       // EnumMember
        case 21: return {0xEB5D, foreground };  // Constant
        case 22: return {0xEA91, foreground };  // Struct
        case 23: return {0xEA86, orange };     // Event
        case 24: return {0xEB64, foreground };  // Operator
        case 25: return {0xEA92, foreground };  // TypeParameter
        default: return {0xEA93, foreground };  // Text (and plain words)
    }
}

// Cached GDI fonts: the popup is recreated on every keystroke, so creating one
// HFONT per show would churn handles for no reason.
HFONT cachedFont(const std::string &family, int pixelHeight, int weight) {
    static std::map<std::string, HFONT> cache;
    const std::string key = family + "|" + std::to_string(pixelHeight) + "|" +
                            std::to_string(weight);
    auto found = cache.find(key);
    if (found != cache.end()) return found->second;
    HFONT font = CreateFontW(-pixelHeight, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, widen(family).c_str());
    cache[key] = font;
    return font;
}

// Case-insensitive byte length of `prefix` when it is a prefix of `text`.
size_t matchedPrefixBytes(const std::string &text, const std::string &prefix) {
    if (prefix.empty() || text.size() < prefix.size()) return 0;
    for (size_t i = 0; i < prefix.size(); ++i) {
        const unsigned char a = static_cast<unsigned char>(text[i]);
        const unsigned char b = static_cast<unsigned char>(prefix[i]);
        const int la = (a >= 'A' && a <= 'Z') ? a - 'A' + 'a' : a;
        const int lb = (b >= 'A' && b <= 'Z') ? b - 'A' + 'a' : b;
        if (la != lb) return 0;
    }
    return prefix.size();
}

int textWidth(HDC dc, HFONT font, const std::wstring &text) {
    if (text.empty()) return 0;
    HGDIOBJ old = SelectObject(dc, font);
    SIZE extent{};
    GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &extent);
    SelectObject(dc, old);
    return extent.cx;
}

// Truncates `text` until it plus an ellipsis fits `maxWidth`.
std::wstring fitWithEllipsis(HDC dc, HFONT font, const std::wstring &text, int maxWidth) {
    if (textWidth(dc, font, text) <= maxWidth) return text;
    const std::wstring ellipsis = L"\x2026";
    size_t low = 0, high = text.size();
    while (low < high) {
        const size_t mid = (low + high + 1) / 2;
        if (textWidth(dc, font, text.substr(0, mid) + ellipsis) <= maxWidth) {
            low = mid;
        } else {
            high = mid - 1;
        }
    }
    return text.substr(0, low) + ellipsis;
}

// ---------------------------------------------------------------- state

struct State {
    HWND hwnd = nullptr;
    HWND editor = nullptr;
    std::vector<SuggestItem> items;
    std::string prefix;
    SuggestStyle style;
    HFONT labelFont = nullptr;
    HFONT labelBold = nullptr;
    HFONT detailFont = nullptr;
    int labelHeight = 0;
    HBRUSH backgroundBrush = nullptr;
    // The themed scrollbar replaces the list child's native WS_VSCROLL. These
    // track the one interaction it supports: dragging the slider.
    bool draggingSlider = false;
    bool hoverSlider = false;
    int dragOffset = 0;
    // WS_CLIPCHILDREN / WS_EX_COMPOSITED are set once per popup window.
    bool composited = false;
};

State g_state;
SuggestPopupStats g_stats;

void releaseState() {
    if (g_state.backgroundBrush) DeleteObject(g_state.backgroundBrush);
    g_state.backgroundBrush = nullptr;
    g_state.items.clear();
    g_state.prefix.clear();
    g_state.hwnd = nullptr;
    g_state.editor = nullptr;
    g_state.draggingSlider = false;
    g_state.hoverSlider = false;
    g_state.composited = false;
}

int scrollbarWidthPx() {
    return scale(std::max(0, g_state.style.scrollbarWidth), g_state.style.dpi);
}

HWND listChild(HWND popup) {
    return popup ? FindWindowExW(popup, nullptr, WC_LISTBOXW, nullptr) : nullptr;
}

// The vertical strip the themed scrollbar owns, in popup client coordinates.
RECT scrollbarStrip(HWND popup) {
    RECT cr{};
    GetClientRect(popup, &cr);
    const int sb = scrollbarWidthPx();
    return RECT{std::max(0L, cr.right - sb), cr.top, cr.right, cr.bottom};
}

struct ScrollMetrics {
    int count = 0;
    int top = 0;
    int visible = 0;
    bool needed = false;
    int track = 0;
    int sliderSize = 0;
    int sliderTop = 0;
};

// listScrollbarSize() mirrors monaco's scrollbar maths: the slider is the
// visible fraction of the content, clamped to MINIMUM_SLIDER_SIZE, and its
// offset is that fraction of the free track.
ScrollMetrics scrollMetrics(HWND popup, HWND list) {
    ScrollMetrics m;
    if (!list) return m;
    RECT cr{};
    GetClientRect(popup, &cr);
    m.track = cr.bottom - cr.top;
    const int rowHeight = static_cast<int>(SendMessageW(list, LB_GETITEMHEIGHT, 0, 0));
    m.count = static_cast<int>(SendMessageW(list, LB_GETCOUNT, 0, 0));
    m.top = static_cast<int>(SendMessageW(list, LB_GETTOPINDEX, 0, 0));
    m.visible = rowHeight > 0 ? m.track / rowHeight : 0;
    m.needed = m.count > m.visible && m.count > 0;
    if (!m.needed) return m;
    const int minSize = scale(std::max(0, g_state.style.scrollbarMinSliderSize), g_state.style.dpi);
    m.sliderSize = std::max(minSize, m.track * m.visible / m.count);
    m.sliderSize = std::min(m.sliderSize, m.track);
    const int span = std::max(1, m.count - m.visible);
    m.sliderTop = (m.track - m.sliderSize) * m.top / span;
    return m;
}

// Keeps the owner-draw list clear of the strip the popup paints itself.
void layoutListChild(HWND popup) {
    HWND list = listChild(popup);
    if (!list) return;
    RECT cr{};
    GetClientRect(popup, &cr);
    const int width = std::max(0L, cr.right - cr.left - scrollbarWidthPx());
    const int height = std::max(0L, cr.bottom - cr.top);
    RECT lr{};
    GetWindowRect(list, &lr);
    POINT at{lr.left, lr.top};
    ScreenToClient(popup, &at);
    if (at.x == 0 && at.y == 0 && lr.right - lr.left == width && lr.bottom - lr.top == height) {
        return;
    }
    SetWindowPos(list, nullptr, 0, 0, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

void paintScrollbar(HWND popup, HDC dc) {
    if (scrollbarWidthPx() <= 0) return;
    HWND list = listChild(popup);
    const RECT strip = scrollbarStrip(popup);
    HBRUSH bg = CreateSolidBrush(colourOf(g_state.style.background));
    FillRect(dc, &strip, bg);
    DeleteObject(bg);

    const ScrollMetrics m = scrollMetrics(popup, list);
    if (!m.needed) return;
    Rgba slider = g_state.style.scrollbarSlider;
    if (g_state.draggingSlider) {
        slider = g_state.style.scrollbarSliderActive;
    } else if (g_state.hoverSlider) {
        slider = g_state.style.scrollbarSliderHover;
    }
    const Rgba blended = blend(slider, g_state.style.background, slider.a / 255.0);
    HBRUSH brush = CreateSolidBrush(colourOf(blended));
    RECT thumb{strip.left, m.sliderTop, strip.right, m.sliderTop + m.sliderSize};
    FillRect(dc, &thumb, brush);
    DeleteObject(brush);
}

// Wheel over the strip belongs to the list, which is where Scintilla keeps the
// top index.
void forwardWheel(HWND popup, WPARAM wParam, LPARAM lParam) {
    if (HWND list = listChild(popup)) {
        SendMessageW(list, WM_MOUSEWHEEL, wParam, lParam);
        InvalidateRect(popup, nullptr, FALSE);
    }
}

void scrollToThumbTop(HWND popup, int thumbTop) {
    HWND list = listChild(popup);
    if (!list) return;
    const ScrollMetrics m = scrollMetrics(popup, list);
    if (!m.needed) return;
    const int free = std::max(1, m.track - m.sliderSize);
    thumbTop = std::clamp(thumbTop, 0, free);
    const int span = std::max(1, m.count - m.visible);
    const int top = std::clamp(thumbTop * span / free, 0, span);
    SendMessageW(list, LB_SETTOPINDEX, static_cast<WPARAM>(top), 0);
    InvalidateRect(popup, nullptr, FALSE);
}

// Fills one rectangle of the frame, refusing anything that reaches the client.
//
// This is the single place the frame pass is allowed to paint. A rectangle that
// overlaps the client area is a bug — the old code filled {0,0,w,h} straight
// onto a GetWindowDC, which covered the owner-draw list child, and because
// WM_NCPAINT is queued it landed after the rows and erased them. Such a
// rectangle is recorded and skipped, so the failure is reported by --tag-check
// instead of shipping a blank list.
void fillFrameRect(HDC dc, HBRUSH brush, const RECT &band, const RECT &client) {
    if (band.right <= band.left || band.bottom <= band.top) return;
    RECT overlap{};
    if (IntersectRect(&overlap, &band, &client)) {
        g_stats.clientCovered = true;
        return;
    }
    FillRect(dc, &band, brush);
}

void paintFrame(HWND hwnd) {
    RECT wr{};
    if (!GetWindowRect(hwnd, &wr)) return;
    const int w = wr.right - wr.left;
    const int h = wr.bottom - wr.top;
    if (w <= 0 || h <= 0) return;

    RECT cr{};
    if (!GetClientRect(hwnd, &cr)) return;
    // Client box in window coordinates, so the bands sit exactly outside it.
    POINT origin{cr.left, cr.top};
    POINT farPoint{cr.right, cr.bottom};
    ClientToScreen(hwnd, &origin);
    ClientToScreen(hwnd, &farPoint);
    const int left = origin.x - wr.left;
    const int top = origin.y - wr.top;
    const int right = farPoint.x - wr.left;
    const int bottom = farPoint.y - wr.top;

    HDC dc = GetWindowDC(hwnd);
    if (!dc) return;
    HBRUSH brush = CreateSolidBrush(colourOf(g_state.style.border));
    if (brush) {
        const RECT client{left, top, right, bottom};
        const RECT bands[4] = {
            {0, 0, w, top},              // top band
            {0, bottom, w, h},           // bottom band
            {0, top, left, bottom},      // left band
            {right, top, w, bottom},     // right band
        };
        for (const RECT &band : bands) fillFrameRect(dc, brush, band, client);
        DeleteObject(brush);
    }
    ReleaseDC(hwnd, dc);

    // Record what the frame pass ran, for --tag-check.
    ++g_stats.framePaints;
}

void drawItem(HDC target, const DRAWITEMSTRUCT *dis) {
    if (!dis) return;
    ++g_stats.drawMessages;
    if (dis->itemID == static_cast<UINT>(-1)) {
        ++g_stats.drawSkipped;
        return;
    }
    if (dis->itemID >= g_state.items.size()) {
        ++g_stats.drawSkipped;
        return;
    }

    const SuggestItem &item = g_state.items[dis->itemID];
    const RECT &rc = dis->rcItem;
    const int width = rc.right - rc.left;
    const int height = rc.bottom - rc.top;
    if (width <= 0 || height <= 0) {
        ++g_stats.drawFailed;
        return;
    }

    const SuggestStyle &st = g_state.style;
    const bool selected = (dis->itemState & ODS_SELECTED) != 0;
    const bool outlineOnly = selected && st.selectedBackground.a == 0;

    Rgba rowBack = st.background;
    Rgba rowFore = st.foreground;
    if (selected) {
        rowFore = st.selectedForeground;
        if (st.selectedBackground.a != 0) rowBack = st.selectedBackground;
    }

    HDC mem = CreateCompatibleDC(target);
    if (!mem) {
        ++g_stats.drawFailed;
        return;
    }
    HBITMAP bitmap = CreateCompatibleBitmap(target, width, height);
    if (!bitmap) {
        DeleteDC(mem);
        ++g_stats.drawFailed;
        return;
    }
    HGDIOBJ oldBitmap = SelectObject(mem, bitmap);
    const int oldMode = SetBkMode(mem, TRANSPARENT);

    RECT row{0, 0, width, height};
    HBRUSH backBrush = CreateSolidBrush(colourOf(rowBack));
    FillRect(mem, &row, backBrush);
    DeleteObject(backBrush);

    const int padLeft = scale(st.paddingLeft, st.dpi);
    const int iconSize = scale(st.iconSize, st.dpi);
    const int iconGap = scale(st.iconGap, st.dpi);
    const int padRight = scale(st.paddingRight, st.dpi);
    const int detailGap = scale(st.detailGap, st.dpi);

    int x = padLeft;

    // Kind icon: 16 px codicon (or a Seti file icon for path completions).
    Rgba iconColour = st.foreground;
    {
        const KindVisual visual = visualForKind(item.kind, st);
        iconColour = visual.colour;
        if (selected && st.selectedIconForeground.a != 0) iconColour = st.selectedIconForeground;
        RECT iconBox{x, 0, x + iconSize, height};
        if (!item.iconName.empty()) {
            drawAssetIcon(mem, st.assetDir, item.iconName.c_str(), "normal", iconBox,
                          st.iconSize, st.dpi);
        } else {
            drawCodiconGlyph(mem, st.assetDir, visual.codepoint, st.iconSize, st.dpi, iconColour,
                             iconBox);
        }
        x += iconSize + iconGap;
    }

    // Detail column (right aligned, 85 % size, foreground at 70 % opacity).
    const int detailHeight = std::max(8, scale(st.fontSizePx * st.detailFontPercent / 100, st.dpi));
    HFONT detailFont = cachedFont(st.fontFamily, detailHeight, FW_NORMAL);
    int detailWidth = 0;
    std::wstring detail = widen(item.detail);
    if (!detail.empty()) {
        detailWidth = textWidth(mem, detailFont, detail);
        const int maxDetail = (width - padRight - x) / 2;
        if (detailWidth > maxDetail) {
            detail = fitWithEllipsis(mem, detailFont, detail, std::max(0, maxDetail));
            detailWidth = textWidth(mem, detailFont, detail);
        }
    }

    int labelRight = width - padRight;
    if (detailWidth > 0) labelRight = std::max(x, width - padRight - detailWidth - detailGap);

    // Label, with the typed prefix in the highlight colour and bold.
    std::wstring label = widen(item.label);
    const size_t matchBytes = matchedPrefixBytes(item.label, g_state.prefix);
    const int labelTop = std::max(0, (height - g_state.labelHeight) / 2);
    if (labelRight > x) {
        const int available = labelRight - x;
        label = fitWithEllipsis(mem, g_state.labelFont, label, available);
        std::wstring prefixPart;
        if (matchBytes > 0) {
            const size_t prefixChars =
                widen(item.label.substr(0, std::min(matchBytes, item.label.size()))).size();
            if (prefixChars <= label.size()) prefixPart = label.substr(0, prefixChars);
        }
        std::wstring rest = label.substr(prefixPart.size());

        const int saved = SaveDC(mem);
        IntersectClipRect(mem, x, 0, labelRight, height);
        int textX = x;
        if (!prefixPart.empty()) {
            Rgba highlight = selected ? st.focusHighlight : st.highlight;
            if (highlight.a == 0) highlight = rowFore;
            SelectObject(mem, g_state.labelBold);
            SetTextColor(mem, colourOf(highlight));
            TextOutW(mem, textX, labelTop, prefixPart.c_str(),
                     static_cast<int>(prefixPart.size()));
            textX += textWidth(mem, g_state.labelBold, prefixPart);
        }
        if (!rest.empty()) {
            SelectObject(mem, g_state.labelFont);
            SetTextColor(mem, colourOf(rowFore));
            TextOutW(mem, textX, labelTop, rest.c_str(), static_cast<int>(rest.size()));
        }
        RestoreDC(mem, saved);
    }

    if (detailWidth > 0) {
        SelectObject(mem, detailFont);
        SetTextColor(mem, colourOf(blend(st.foreground, rowBack, 0.7)));
        RECT detailRect{width - padRight - detailWidth, 0, width - padRight, height};
        DrawTextW(mem, detail.c_str(), static_cast<int>(detail.size()), &detailRect,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    if (outlineOnly && st.focusOutline.a != 0) {
        HPEN pen = CreatePen(PS_SOLID, 1, colourOf(st.focusOutline));
        HGDIOBJ oldPen = SelectObject(mem, pen);
        HGDIOBJ oldBrush = SelectObject(mem, GetStockObject(NULL_BRUSH));
        Rectangle(mem, 0, 0, width, height);
        SelectObject(mem, oldBrush);
        SelectObject(mem, oldPen);
        DeleteObject(pen);
    }

    SetBkMode(mem, oldMode);
    BitBlt(target, rc.left, rc.top, width, height, mem, 0, 0, SRCCOPY);
    ++g_stats.draws;

    SelectObject(mem, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(mem);
}

// The list child cannot repaint the strip the popup owns, so any scroll has to
// ask the popup to redraw it.
LRESULT CALLBACK listProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR,
                          DWORD_PTR) {
    const LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
    switch (msg) {
        case WM_PAINT:
        case WM_VSCROLL:
        case WM_MOUSEWHEEL:
        case WM_KEYDOWN:
        case WM_LBUTTONDOWN: {
            HWND popup = GetParent(hwnd);
            if (popup && scrollbarWidthPx() > 0) {
                RECT strip = scrollbarStrip(popup);
                InvalidateRect(popup, &strip, FALSE);
            }
            break;
        }
        default:
            break;
    }
    return result;
}

LRESULT CALLBACK popupProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR,
                           DWORD_PTR) {
    switch (msg) {
        case WM_NCPAINT:
            // Replace the system frame (COLOR_WINDOWFRAME, a light band on a dark
            // theme) with editorSuggestWidget.border.
            paintFrame(hwnd);
            return 0;
        case WM_NCCALCSIZE:
            if (wParam) {
                const LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
                const int extra = g_state.style.borderWidth - 1;
                if (extra > 0) {
                    auto *params = reinterpret_cast<NCCALCSIZE_PARAMS *>(lParam);
                    InflateRect(&params->rgrc[0], -extra, -extra);
                }
                return result;
            }
            break;
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            // Scintilla's WM_SIZE gives the list the full client; hand it back the
            // strip the themed scrollbar owns.
            {
                const LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
                layoutListChild(hwnd);
                return result;
            }
        case WM_PAINT: {
            // With WS_CLIPCHILDREN the only client pixels the popup owns are the
            // scrollbar strip, so this is all it has to paint.
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            paintScrollbar(hwnd, dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CTLCOLORLISTBOX: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetBkColor(dc, colourOf(g_state.style.background));
            if (!g_state.backgroundBrush) {
                g_state.backgroundBrush = CreateSolidBrush(colourOf(g_state.style.background));
            }
            return reinterpret_cast<LRESULT>(g_state.backgroundBrush);
        }
        case WM_DRAWITEM: {
            // WM_DRAWITEM's wParam is the control id, not a DC — the DC is inside
            // the DRAWITEMSTRUCT. Passing wParam here gave drawItem an invalid HDC,
            // CreateCompatibleDC then failed and every row returned before painting,
            // which is what "补全列表完全是空白" looked like while `draws` still
            // counted: the draws ran, they just had nowhere to paint.
            auto *item = reinterpret_cast<DRAWITEMSTRUCT *>(lParam);
            drawItem(item ? item->hDC : nullptr, item);
            return TRUE;
        }
        case WM_LBUTTONDOWN: {
            if (scrollbarWidthPx() <= 0) break;
            const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const RECT strip = scrollbarStrip(hwnd);
            if (pt.x < strip.left) break;
            const ScrollMetrics m = scrollMetrics(hwnd, listChild(hwnd));
            if (!m.needed) return 0;
            if (pt.y >= m.sliderTop && pt.y < m.sliderTop + m.sliderSize) {
                g_state.draggingSlider = true;
                g_state.dragOffset = pt.y - m.sliderTop;
                SetCapture(hwnd);
            } else {
                // Page by a viewport, like a scrollbar track click.
                const int page = std::max(1, m.visible);
                const int top = std::clamp(pt.y < m.sliderTop ? m.top - page : m.top + page, 0,
                                           std::max(0, m.count - m.visible));
                SendMessageW(listChild(hwnd), LB_SETTOPINDEX, static_cast<WPARAM>(top), 0);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (scrollbarWidthPx() <= 0) break;
            const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (g_state.draggingSlider) {
                scrollToThumbTop(hwnd, pt.y - g_state.dragOffset);
                return 0;
            }
            const RECT strip = scrollbarStrip(hwnd);
            const ScrollMetrics m = scrollMetrics(hwnd, listChild(hwnd));
            const bool hover = m.needed && pt.x >= strip.left;
            if (hover != g_state.hoverSlider) {
                g_state.hoverSlider = hover;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&track);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (g_state.hoverSlider) {
                g_state.hoverSlider = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONUP:
            if (g_state.draggingSlider) {
                g_state.draggingSlider = false;
                ReleaseCapture();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            break;
        case WM_MOUSEWHEEL:
            if (scrollbarWidthPx() > 0) {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd, &pt);
                const RECT strip = scrollbarStrip(hwnd);
                if (pt.x >= strip.left) {
                    forwardWheel(hwnd, wParam, lParam);
                    return 0;
                }
            }
            break;
        case WM_NCDESTROY: {
            const LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
            if (g_state.hwnd == hwnd) releaseState();
            return result;
        }
        default:
            break;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

struct FindContext {
    HWND editor = nullptr;
    HWND found = nullptr;   // class name matched
    HWND owned = nullptr;   // any top-level window the editor owns
};

BOOL CALLBACK findPopup(HWND hwnd, LPARAM param) {
    auto *context = reinterpret_cast<FindContext *>(param);
    // The autocomplete popup is a WS_POPUP owned by the editor window, so the
    // owner is the reliable part; the class name just confirms it.
    if (GetWindow(hwnd, GW_OWNER) == context->editor) {
        context->owned = hwnd;
        wchar_t className[64]{};
        GetClassNameW(hwnd, className, 64);
        if (wcscmp(className, L"ListBoxX") == 0) {
            context->found = hwnd;
            return FALSE;
        }
    }
    return TRUE;
}

HWND findSuggestPopup(HWND editor) {
    FindContext context;
    context.editor = editor;
    EnumThreadWindows(GetCurrentThreadId(), findPopup, reinterpret_cast<LPARAM>(&context));
    if (context.found) return context.found;
    if (context.owned) return context.owned;

    // Scintilla registers its list window class with CS_GLOBALCLASS, so the class
    // can be found directly even if the owner relationship is unexpected. Stay in
    // this process.
    const DWORD process = GetCurrentProcessId();
    HWND candidate = nullptr;
    for (HWND hwnd = FindWindowExW(nullptr, nullptr, L"ListBoxX", nullptr); hwnd;
         hwnd = FindWindowExW(nullptr, hwnd, L"ListBoxX", nullptr)) {
        DWORD owner = 0;
        GetWindowThreadProcessId(hwnd, &owner);
        if (owner != process) continue;
        if (GetWindow(hwnd, GW_OWNER) == editor || GetParent(hwnd) == editor) return hwnd;
        if (!candidate) candidate = hwnd;
    }
    return candidate;
}

// Widens the popup to VS Code's default 430 px and keeps it inside the editor.
void resizePopup(HWND hwnd, HWND editor, const SuggestStyle &style) {
    RECT wr{};
    if (!GetWindowRect(hwnd, &wr)) return;
    const int currentWidth = wr.right - wr.left;
    const int currentHeight = wr.bottom - wr.top;

    RECT client{};
    if (!GetClientRect(editor, &client)) return;
    POINT topLeft{client.left, client.top};
    POINT bottomRight{client.right, client.bottom};
    ClientToScreen(editor, &topLeft);
    ClientToScreen(editor, &bottomRight);
    const int editorWidth = bottomRight.x - topLeft.x;

    int width = std::max(currentWidth, scale(style.width, style.dpi) + 2 * style.borderWidth);
    width = std::min(width, editorWidth);

    int x = wr.left;
    if (x + width > bottomRight.x) x = std::max(topLeft.x, bottomRight.x - width);

    if (x == wr.left && width == currentWidth) return;
    SetWindowPos(hwnd, nullptr, x, wr.top, width, currentHeight,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

}  // namespace

void styleSuggestPopup(HWND editor, const std::vector<SuggestItem> &items,
                       const std::string &typedPrefix, const SuggestStyle &style) {
    if (!editor || items.empty()) return;
    HWND popup = findSuggestPopup(editor);
    if (!popup) return;

    if (g_state.backgroundBrush) {
        DeleteObject(g_state.backgroundBrush);
        g_state.backgroundBrush = nullptr;
    }
    g_state.hwnd = popup;
    g_state.editor = editor;
    g_state.items = items;
    g_state.prefix = typedPrefix;
    g_state.style = style;
    const int fontPx = std::max(6, scale(style.fontSizePx, style.dpi));
    g_state.labelFont = cachedFont(style.fontFamily, fontPx, FW_NORMAL);
    g_state.labelBold = cachedFont(style.fontFamily, fontPx, FW_BOLD);
    g_state.labelHeight = fontPx;
    if (HDC screen = GetDC(nullptr)) {
        HGDIOBJ old = SelectObject(screen, g_state.labelFont);
        TEXTMETRICW metrics{};
        if (GetTextMetricsW(screen, &metrics)) g_state.labelHeight = metrics.tmHeight;
        SelectObject(screen, old);
        ReleaseDC(nullptr, screen);
    }

    // The list is created WS_POPUP|WS_THICKFRAME by default (ListBox.cxx
    // CreateWindowEx), and DefWindowProc draws that sizing frame with the system
    // 3D colours: the light band along the top on a dark theme. SCI_AUTOCSETOPTIONS
    // (SC_AUTOCOMPLETE_FIXED_SIZE) makes it WS_BORDER instead; the remaining 1 px
    // frame is painted by popupProc with editorSuggestWidget.border.
    const LONG_PTR windowStyle = GetWindowLongPtrW(popup, GWL_STYLE);
    g_stats.thickFrame = (windowStyle & WS_THICKFRAME) != 0;
    SetWindowSubclass(popup, popupProc, 1, 0);

    // WS_CLIPCHILDREN lets the popup own the scrollbar strip next to the list
    // child; WS_EX_COMPOSITED renders the popup and its child off-screen, which
    // is what removes the flash on every re-style (Scintilla re-sets the list and
    // resizes the popup on each keystroke).
    if (!g_state.composited) {
        SetWindowLongPtrW(popup, GWL_STYLE,
                          GetWindowLongPtrW(popup, GWL_STYLE) | WS_CLIPCHILDREN);
        SetWindowLongPtrW(popup, GWL_EXSTYLE,
                          GetWindowLongPtrW(popup, GWL_EXSTYLE) | WS_EX_COMPOSITED);
        SetWindowPos(popup, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                         SWP_FRAMECHANGED);
        g_state.composited = true;
    }

    // The themed scrollbar replaces the list child's native WS_VSCROLL (a light
    // COLOR_BTNFACE strip on a dark theme).
    if (HWND list = listChild(popup)) {
        const LONG_PTR listStyle = GetWindowLongPtrW(list, GWL_STYLE);
        if ((listStyle & WS_VSCROLL) != 0) {
            SetWindowLongPtrW(list, GWL_STYLE, listStyle & ~WS_VSCROLL);
            SetWindowPos(list, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                             SWP_FRAMECHANGED);
        }
        ShowScrollBar(list, SB_VERT, FALSE);
        SetWindowSubclass(list, listProc, 2, 0);
    }

    resizePopup(popup, editor, style);
    layoutListChild(popup);

    g_stats.attached = true;
    g_stats.borderWidth = style.borderWidth;
    g_stats.rows = static_cast<int>(items.size());
    g_stats.draws = 0;
    g_stats.framePaints = 0;
    g_stats.clientCovered = false;
    g_stats.composited = (GetWindowLongPtrW(popup, GWL_EXSTYLE) & WS_EX_COMPOSITED) != 0;
    g_stats.clipChildren = (GetWindowLongPtrW(popup, GWL_STYLE) & WS_CLIPCHILDREN) != 0;
    g_stats.scrollbarWidth = scrollbarWidthPx();

    // Invalidate, then paint once. The paint is synchronous so the first frame is
    // never the unstyled listbox (and --tag-check can read the row counters), but
    // it happens behind WS_EX_COMPOSITED, which is what keeps the re-style that
    // Scintilla triggers on every keystroke from flashing.
    RedrawWindow(popup, nullptr, nullptr,
                 RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_NOERASE);
    UpdateWindow(popup);
}

void forgetSuggestPopup(HWND editor) {
    if (g_state.hwnd && (!editor || g_state.editor == editor)) {
        if (IsWindow(g_state.hwnd)) {
            RemoveWindowSubclass(g_state.hwnd, popupProc, 1);
        }
        releaseState();
    }
}

void refreshSuggestPopup() {
    if (!g_state.hwnd || !IsWindow(g_state.hwnd)) return;
    layoutListChild(g_state.hwnd);
    RedrawWindow(g_state.hwnd, nullptr, nullptr,
                 RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_NOERASE);
}

SuggestPopupStats suggestPopupStats() { return g_stats; }

HWND suggestPopupWindow() {
    return (g_state.hwnd && IsWindow(g_state.hwnd)) ? g_state.hwnd : nullptr;
}

bool suggestListMetrics(int *width, int *height) {
    if (width) *width = 0;
    if (height) *height = 0;
    if (!g_state.hwnd) return false;
    HWND list = FindWindowExW(g_state.hwnd, nullptr, WC_LISTBOXW, nullptr);
    if (!list) return false;
    RECT rc{};
    GetClientRect(list, &rc);
    const int rowHeight = static_cast<int>(SendMessageW(list, LB_GETITEMHEIGHT, 0, 0));
    const int rows = static_cast<int>(SendMessageW(list, LB_GETCOUNT, 0, 0));
    if (width) *width = rc.right - rc.left;
    if (height) *height = rowHeight * rows;
    return rc.right > rc.left && rowHeight > 0 && rows > 0;
}

void renderSuggestToDc(HDC dc, int width, int height) {
    if (!dc || width <= 0 || height <= 0 || !g_state.hwnd) return;
    HWND list = FindWindowExW(g_state.hwnd, nullptr, WC_LISTBOXW, nullptr);
    if (!list) return;
    const int rowHeight = static_cast<int>(SendMessageW(list, LB_GETITEMHEIGHT, 0, 0));
    if (rowHeight <= 0) return;
    const int selected = static_cast<int>(SendMessageW(list, LB_GETCURSEL, 0, 0));
    const int rows = height / rowHeight;
    for (int i = 0; i < rows; ++i) {
        if (i >= static_cast<int>(g_state.items.size())) break;
        DRAWITEMSTRUCT item{};
        item.CtlType = ODT_LISTBOX;
        item.itemID = static_cast<UINT>(i);
        item.itemAction = ODA_DRAWENTIRE;
        item.itemState = (i == selected) ? ODS_SELECTED : 0;
        item.hwndItem = list;
        item.hDC = dc;
        item.rcItem = RECT{0, i * rowHeight, width, (i + 1) * rowHeight};
        drawItem(dc, &item);
    }
}

}  // namespace nc
