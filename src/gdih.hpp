// NightCode - the small GDI helpers every custom child window needs.
//
// Each GDI-drawn module (chat, inline chat, preview, terminal panel, settings
// editor) had its own copy of `toColor` / `blend` / `fillRounded` / `frameRounded`
// / `offsetRect`. They are identical, and getting one wrong (a radius passed as a
// diameter, an unblended translucent colour) is a bug in every module at once, so
// they live here instead.
#pragma once

#include <windows.h>

#include "theme.hpp"

namespace nc {
namespace gdi {

inline COLORREF toColor(const Rgba &colour) { return RGB(colour.r, colour.g, colour.b); }

// Composites a translucent theme colour over an opaque background. Scintilla and
// GDI both want an opaque COLORREF, so a VS Code colour like `#264F78B8` has to be
// flattened before it is drawn.
inline COLORREF blend(const Rgba &foreground, const Rgba &background) {
    if (foreground.a >= 255) return toColor(foreground);
    if (foreground.a <= 0) return toColor(background);
    const int a = foreground.a;
    auto mix = [a](uint8_t f, uint8_t b) {
        return static_cast<uint8_t>((f * a + b * (255 - a) + 127) / 255);
    };
    const Rgba out{mix(foreground.r, background.r), mix(foreground.g, background.g),
                   mix(foreground.b, background.b), 255};
    return toColor(out);
}

// Blend two translucent theme colours into an opaque theme colour (used when a
// control has to make a luminance decision, e.g. the inputOption foreground).
inline Rgba blendRgba(const Rgba &foreground, const Rgba &background) {
    if (foreground.a >= 255) return foreground;
    if (foreground.a <= 0) return Rgba{background.r, background.g, background.b, 255};
    const int a = foreground.a;
    auto mix = [a](uint8_t f, uint8_t b) {
        return static_cast<uint8_t>((f * a + b * (255 - a) + 127) / 255);
    };
    return Rgba{mix(foreground.r, background.r), mix(foreground.g, background.g),
                mix(foreground.b, background.b), 255};
}

// GDI's RoundRect takes the corner ellipse DIAMETER, not the radius, so every
// caller would otherwise multiply by two by hand (and forget to). radius <= 0
// takes the plain FillRect path: RoundRect with a zero ellipse draws the same
// square but pays for the pen/brush juggling.
inline void fillSolid(HDC dc, const RECT &rect, COLORREF colour) {
    if (rect.right <= rect.left || rect.bottom <= rect.top) return;
    HBRUSH brush = CreateSolidBrush(colour);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}

inline void fillRounded(HDC dc, const RECT &rect, COLORREF colour, int radius) {
    if (rect.right <= rect.left || rect.bottom <= rect.top) return;
    if (radius <= 0) {
        fillSolid(dc, rect, colour);
        return;
    }
    HBRUSH brush = CreateSolidBrush(colour);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);
}

inline void frameRect(HDC dc, const RECT &rect, COLORREF colour) {
    if (rect.right <= rect.left || rect.bottom <= rect.top) return;
    HPEN pen = CreatePen(PS_SOLID, 1, colour);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, rect.left, rect.top, rect.right, rect.bottom);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

inline void frameRounded(HDC dc, const RECT &rect, COLORREF colour, int radius) {
    if (rect.right <= rect.left || rect.bottom <= rect.top) return;
    if (radius <= 0) {
        frameRect(dc, rect, colour);
        return;
    }
    HPEN pen = CreatePen(PS_SOLID, 1, colour);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

// A 32-bpp DIB section stores pixels as memory bytes B,G,R,X, i.e. the DWORD
// 0x00RRGGBB. COLORREF packs the same value the other way round, so painting
// straight into CreateDIBSection bits needs this swap.
inline uint32_t dibPixel(COLORREF colour) {
    return (static_cast<uint32_t>(GetRValue(colour)) << 16) |
           (static_cast<uint32_t>(GetGValue(colour)) << 8) |
           static_cast<uint32_t>(GetBValue(colour));
}

// ---------------------------------------------------------------- double buffer

// The GDI panels (chat, inline chat, find bar, markdown preview, command
// palette, settings editor) each carried the same five members and the same
// ensure-backbuffer dance at the top of paint(). One object owns it now: the
// DC returned by begin() is a memory DC backed by a 32-bpp DIB sized to the
// client rect, or the window DC itself when the DIB cannot be created.
struct GdiBackbuffer {
    HDC dc = nullptr;
    int width = 0;
    int height = 0;

    GdiBackbuffer() = default;
    GdiBackbuffer(const GdiBackbuffer &) = delete;
    GdiBackbuffer &operator=(const GdiBackbuffer &) = delete;
    ~GdiBackbuffer() { release(); }

    HDC begin(HDC window, int w, int h) {
        if (dc && (width != w || height != h)) release();
        if (!dc) {
            HDC memory = CreateCompatibleDC(window);
            if (memory) {
                BITMAPINFO info{};
                info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                info.bmiHeader.biWidth = w;
                info.bmiHeader.biHeight = -h;
                info.bmiHeader.biPlanes = 1;
                info.bmiHeader.biBitCount = 32;
                info.bmiHeader.biCompression = BI_RGB;
                void *bits = nullptr;
                bitmap = CreateDIBSection(window, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
                if (bitmap) {
                    old = SelectObject(memory, bitmap);
                    dc = memory;
                    width = w;
                    height = h;
                } else {
                    DeleteDC(memory);
                }
            }
        }
        return dc ? dc : window;
    }

    void release() {
        if (dc) {
            if (old) SelectObject(dc, old);
            DeleteDC(dc);
            dc = nullptr;
        }
        if (bitmap) {
            DeleteObject(bitmap);
            bitmap = nullptr;
        }
        width = 0;
        height = 0;
    }

    HBITMAP bitmap = nullptr;
    HGDIOBJ old = nullptr;
};

inline RECT offsetRect(const RECT &rect, int dx, int dy) {
    return RECT{rect.left + dx, rect.top + dy, rect.right + dx, rect.bottom + dy};
}

inline bool contains(const RECT &rect, POINT point) {
    return point.x >= rect.left && point.x < rect.right && point.y >= rect.top &&
           point.y < rect.bottom;
}

}  // namespace gdi
}  // namespace nc
