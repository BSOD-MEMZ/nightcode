// NightCode - asset icon blitting for GDI windows.
//
// codicon.ttf is registered with AddFontMemResourceEx, which DirectWrite does
// not enumerate and GDI cannot reliably select by family name. tools/make-icons.py
// therefore rasterises the upstream glyphs to PNGs; this helper alpha-blends
// them into a GDI DC and caches the decoded bitmaps for the process lifetime.
#pragma once

#include <windows.h>

#include <string>

namespace nc {

// Draws assets/icons/<name>-<variant>-<16|32>.png centred in `box`, at
// `sizePx` DIP. Missing assets are ignored.
void drawAssetIcon(HDC dc, const std::wstring &assetDir, const char *name, const char *variant,
                   const RECT &box, int sizePx, int dpi);

}  // namespace nc
