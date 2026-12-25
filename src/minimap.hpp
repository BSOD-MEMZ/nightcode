// NightCode - editor minimap.
//
// VS Code renders the minimap as many 1x2 px "characters" sampled from a
// pre-rendered ASCII atlas (src/vs/editor/browser/viewParts/minimap/
// minimapCharSheet.ts, minimapCharRendererFactory.ts), one coloured row per
// line, plus a slider rectangle for the viewport. The layout math below is
// EditorLayoutInfoComputer.computeMinimapLayout (editorOptions.ts:2656-2783)
// with editor.minimap defaults: size 'proportional', scale 1, renderCharacters
// true, maxColumn 120.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

#include "languages.hpp"
#include "theme.hpp"

namespace nc {

class Minimap {
public:
    ~Minimap();

    void setTheme(const Theme &theme);
    void setDpi(int dpi);
    // Style-id -> token-role map comes from the tab's language.
    void setLanguage(LanguageId language) { language_ = language; }
    // Device-pixel width of the minimap for an editor content width, following
    // `minimapWidth = min(maxColumn * charWidth,
    //   floor((remainingWidth - scrollbarWidth - 2) * charWidth /
    //         (typicalHalfwidthCharacterWidth + charWidth)) + MINIMAP_GUTTER_WIDTH)`.
    int widthFor(int contentWidth, int scrollbarWidth, int editorHalfCharWidth) const;
    // Paints `editor`'s document into `rect` (device pixels).
    void paint(HDC dc, const RECT &rect, HWND editor, int firstVisibleLine, int visibleLines,
               bool hovered);
    // The viewport slider's box inside `rect`, in the same coordinates paint()
    // draws it, so the shell can hit-test and drag it. Returns an empty rect when
    // the document fits in the minimap (no slider).
    RECT sliderRect(const RECT &rect, HWND editor, int firstVisibleLine,
                    int visibleLines) const;
    // Called from SCN_MODIFIED and whenever the document is replaced.
    void invalidate() { dirty_ = true; }
    // Number of glyph pixels the last rebuild wrote; 0 means nothing rendered.
    int inkPixels() const { return inkPixels_; }
    // Width of one minimap character cell in device pixels.
    int charWidth() const { return charWidth_; }
    int lineHeight() const { return charHeight_; }

private:
    struct Atlas {
        int charWidth = 1;
        int charHeight = 2;
        std::vector<uint8_t> coverage;  // CHAR_COUNT * charWidth * charHeight
        bool ready() const { return !coverage.empty(); }
    };

    void ensureAtlas();
    void rebuild(const RECT &rect, HWND editor, int firstVisibleLine, int visibleLines);
    void rasterizeRows(int startLine, int rowBegin, int rowEnd, int width, int height,
                       int lineCount, HWND editor);

    Theme theme_{};
    int dpi_ = 96;
    LanguageId language_{};
    Atlas atlas_;
    HFONT atlasFont_ = nullptr;
    int charWidth_ = 1;
    int charHeight_ = 2;

    // Rendered minimap content, one uint32 per device pixel. The DIB section is
    // only the output frame: each paint copies this buffer into it and composites
    // the translucent slider on top, so the cache is never mutated.
    std::vector<uint32_t> content_;
    int contentWidth_ = 0;
    int contentHeight_ = 0;
    // Slider geometry of the last paint, used by paint() itself.
    RECT slider_{};
    bool sliderValid_ = false;

    HDC memDC_ = nullptr;
    HBITMAP memBitmap_ = nullptr;
    HGDIOBJ memOld_ = nullptr;
    void *memBits_ = nullptr;
    int memWidth_ = 0;
    int memHeight_ = 0;

    bool dirty_ = true;
    int inkPixels_ = 0;
    int cachedStartLine_ = -1;
    int cachedFirstVisible_ = -1;
    int cachedLines_ = -1;
    long long cachedEndStyled_ = -1;
    bool hasUnstyledRows_ = false;
};

}  // namespace nc
