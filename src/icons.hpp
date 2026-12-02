// NightCode - asset icon blitting for GDI windows.
//
// codicon.ttf is registered with AddFontMemResourceEx, which DirectWrite does
// not enumerate and GDI cannot reliably select by family name. tools/make-icons.py
// therefore rasterises the upstream glyphs to PNGs; this helper alpha-blends
// them into a GDI DC and caches the decoded bitmaps for the process lifetime.
#pragma once

#include <windows.h>

#include <string>

#include "theme.hpp"

namespace nc {

// Draws assets/icons/<name>-<variant>-<16|32>.png centred in `box`, at
// `sizePx` DIP. Missing assets are ignored.
void drawAssetIcon(HDC dc, const std::wstring &assetDir, const char *name, const char *variant,
                   const RECT &box, int sizePx, int dpi);

// Draws a codicon directly from assets/fonts/codicon.ttf at an arbitrary pixel
// size. The private font is registered on first use. This is the vector path the
// 48 px dialog icon and the high-DPI minimap/toast glyphs need: a PNG has one
// fixed raster size, while the font scales with the monitor DPI.
bool drawCodiconGlyph(HDC dc, const std::wstring &assetDir, unsigned codepoint, int sizePx,
                      int dpi, Rgba colour, const RECT &box);

// Decodes the same asset into a cached RGBA buffer (R, G, B, A order, not
// premultiplied). Scintilla's SCI_MARKERDEFINERGBAIMAGE takes exactly that
// layout, which is how the folding margin gets codicon chevrons. Returns null
// when the asset is missing; `width`/`height` are 0 in that case.
const unsigned char *loadAssetRgba(const std::wstring &assetDir, const char *name,
                                   const char *variant, int size, int *width, int *height);

}  // namespace nc
