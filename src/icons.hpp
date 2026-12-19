// NightCode - icons from VS Code's own vector fonts.
//
// VS Code draws every chrome glyph from codicon.ttf and every file-type glyph
// from seti.ttf. Those two fonts are checked in under assets/fonts, so this
// module rasterises them at the exact pixel size requested instead of reading
// a fixed set of PNGs. Glyphs are rendered at 4x into a grayscale mask, box
// filtered down, tinted, and cached for the process lifetime.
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
// size. This is the vector path the 48 px dialog icon and the high-DPI
// minimap/toast glyphs need: a PNG has one fixed raster size, while the font
// scales with the monitor DPI.
bool drawCodiconGlyph(HDC dc, const std::wstring &assetDir, unsigned codepoint, int sizePx,
                      int dpi, Rgba colour, const RECT &box);

// Decodes the same asset into a cached RGBA buffer (R, G, B, A order, not
// premultiplied). Scintilla's SCI_MARKERDEFINERGBAIMAGE takes exactly that
// layout, which is how the folding margin gets codicon chevrons. Returns null
// when the glyph cannot be resolved; `width`/`height` are 0 in that case.
const unsigned char *loadAssetRgba(const std::wstring &assetDir, const char *name,
                                   const char *variant, int size, int *width, int *height);

// Premultiplied BGRA pixels (the ID2D1Bitmap memory layout) for the shell's
// Direct2D chrome, rasterised at `pixelSize` square. The buffer lives in the
// glyph cache for the process lifetime.
const unsigned char *loadIconPremultiplied(const std::wstring &assetDir, const char *name,
                                           const char *variant, int pixelSize, int *width,
                                           int *height);

// Premultiplied BGRA pixels for the empty-editor logo, rasterised from a
// monochrome SVG (the one-path M/L/Z even-odd artwork in assets/svg) at
// `pixelSize` square and tinted with `colour` at `opacity`. The SVG itself is
// the source; no PNG is baked.
const unsigned char *loadMonochromeSvgPremultiplied(const std::wstring &assetDir,
                                                    const char *relativePath, int pixelSize,
                                                    Rgba colour, float opacity, int *width,
                                                    int *height);

// Reads the icon definitions of VS Code's vs-seti-icon-theme.json: each
// definition's fontCharacter and fontColor. Call once at startup.
bool loadSetiGlyphs(const std::wstring &themeJsonPath);

}  // namespace nc
