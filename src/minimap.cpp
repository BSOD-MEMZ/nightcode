#include "minimap.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "Scintilla.h"
#include "languages.hpp"

namespace nc {
namespace {

constexpr int kStartCharCode = 32;   // space
constexpr int kEndCharCode = 126;    // tilde
constexpr int kCharCount = kEndCharCode - kStartCharCode + 2;  // + unknown ('?')
constexpr int kUnknownIndex = kCharCount - 1;
constexpr int kSupersample = 4;

int charIndex(unsigned char code) {
    if (code < kStartCharCode || code > kEndCharCode) return kUnknownIndex;
    return code - kStartCharCode;
}

Rgba opaqueOver(const Rgba &foreground, const Rgba &background) {
    if (foreground.a >= 255) return foreground;
    if (foreground.a <= 0) return background;
    const int a = foreground.a;
    auto mix = [a](uint8_t f, uint8_t b) {
        return static_cast<uint8_t>((f * a + b * (255 - a) + 127) / 255);
    };
    return Rgba{mix(foreground.r, background.r), mix(foreground.g, background.g),
                mix(foreground.b, background.b), 255};
}

}  // namespace

Minimap::~Minimap() {
    if (memDC_) {
        if (memOld_) SelectObject(memDC_, memOld_);
        DeleteDC(memDC_);
    }
    if (memBitmap_) DeleteObject(memBitmap_);
    if (atlasFont_) DeleteObject(atlasFont_);
}

void Minimap::setTheme(const Theme &theme) {
    theme_ = theme;
    dirty_ = true;
}

void Minimap::setDpi(int dpi) {
    if (dpi <= 0 || dpi == dpi_) return;
    dpi_ = dpi;
    atlas_ = Atlas{};
    if (atlasFont_) {
        DeleteObject(atlasFont_);
        atlasFont_ = nullptr;
    }
    dirty_ = true;
}

int Minimap::widthFor(int contentWidth, int scrollbarWidth, int editorHalfCharWidth) const {
    // baseCharHeight = 2, minimapScale = pixelRatio >= 2 ? round(scale*2) : scale.
    const double ratio = dpi_ / 96.0;
    const int scale = ratio >= 2.0 ? 2 : 1;
    // minimap.ts: MINIMAP_CHAR_WIDTH = BASE_CHAR_WIDTH * MINIMAP_SCALE, in device px.
    const int charWidth = theme_.minimapCharWidth * scale;
    const double charWidthDip = charWidth / ratio;
    const double halfCharDip = std::max(1.0, editorHalfCharWidth / ratio);
    const double maxWidthDip = theme_.minimapMaxColumn * charWidthDip;
    const double proportional =
        std::floor((contentWidth / ratio - scrollbarWidth / ratio - 2) * charWidthDip /
                   (halfCharDip + charWidthDip));
    const double widthDip = std::min(maxWidthDip, proportional + theme_.minimapGutter);
    return std::max(0, static_cast<int>(std::lround(widthDip * ratio)));
}

void Minimap::ensureAtlas() {
    if (atlas_.ready()) return;
    const double ratio = dpi_ / 96.0;
    const int scale = ratio >= 2.0 ? 2 : 1;
    charWidth_ = std::max(1, theme_.minimapCharWidth * scale);
    // baseCharHeight is 2 for text and 3 for blocks (editorOptions.ts:2658:
    // `const baseCharHeight = minimapRenderCharacters ? 2 : 3;`).
    const int baseCharHeight =
        renderCharacters_ ? theme_.minimapLineHeight : theme_.minimapLineHeight + 1;
    charHeight_ = std::max(1, baseCharHeight * scale);

    const int supersample = kSupersample;
    const int cellW = charWidth_ * supersample;
    const int cellH = charHeight_ * supersample;
    if (!atlasFont_) {
        // VS Code samples `bold 16px <editor font>`; ours renders directly at the
        // supersampled cell height, which is the same idea.
        atlasFont_ = CreateFontW(-cellH, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 FIXED_PITCH | FF_MODERN, L"Consolas");
    }

    atlas_.charWidth = charWidth_;
    atlas_.charHeight = charHeight_;
    atlas_.coverage.assign(static_cast<size_t>(kCharCount) * charWidth_ * charHeight_, 0);

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = cellW;
    info.bmiHeader.biHeight = -cellH;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
    HGDIOBJ oldFont = SelectObject(dc, atlasFont_);
    const int oldBk = SetBkMode(dc, TRANSPARENT);

    for (int index = 0; index < kCharCount; ++index) {
        wchar_t glyph = index == kUnknownIndex ? L'?'
                                               : static_cast<wchar_t>(kStartCharCode + index);
        // Clear the cell, draw the glyph white on black, then box-filter to the
        // target size (the downsample in minimapCharRendererFactory.ts).
        auto *pixels = static_cast<uint32_t *>(bits);
        for (int i = 0; i < cellW * cellH; ++i) pixels[i] = 0;
        SetTextColor(dc, RGB(255, 255, 255));
        SIZE extent{};
        GetTextExtentPoint32W(dc, &glyph, 1, &extent);
        const int x = (cellW - extent.cx) / 2;
        TextOutW(dc, x, charHeight_ * supersample / 2 - cellH / 2, &glyph, 1);

        uint8_t *cell = atlas_.coverage.data() +
                        static_cast<size_t>(index) * charWidth_ * charHeight_;
        // Box filter: average each supersample block.
        for (int y = 0; y < charHeight_; ++y) {
            for (int x2 = 0; x2 < charWidth_; ++x2) {
                int total = 0;
                int samples = 0;
                for (int yy = 0; yy < supersample; ++yy) {
                    const int sy = y * supersample + yy;
                    for (int xx = 0; xx < supersample; ++xx) {
                        const int sx = x2 * supersample + xx;
                        const uint32_t pixel = pixels[sy * cellW + sx];
                        total += static_cast<int>(pixel & 0xFF);
                        ++samples;
                    }
                }
                cell[y * charWidth_ + x2] =
                    samples > 0 ? static_cast<uint8_t>(total / samples) : 0;
            }
        }
    }

    // Normalise like VS Code does: scale the brightest cell to full coverage so
    // 1x2 px glyphs stay readable.
    int brightest = 0;
    for (uint8_t value : atlas_.coverage) brightest = std::max(brightest, static_cast<int>(value));
    if (brightest > 0 && brightest < 255) {
        for (uint8_t &value : atlas_.coverage) {
            value = static_cast<uint8_t>(std::min(255, value * 255 / brightest));
        }
    }

    SetBkMode(dc, oldBk);
    SelectObject(dc, oldFont);
    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

void Minimap::rasterizeRows(int startLine, int rowBegin, int rowEnd, int width, int height,
                            int lineCount, HWND editor) {
    if (rowBegin >= rowEnd || width <= 0 || height <= 0 || startLine < 0) return;
    rowBegin = std::max(0, rowBegin);
    rowEnd = std::min(rowEnd, lineCount - startLine);
    if (rowBegin >= rowEnd) return;

    const Rgba background = opaqueOver(theme_.minimapBackground, theme_.editorBackground);
    Rgba roleColours[17]{};
    for (int r = 0; r < 17; ++r) {
        roleColours[r] = opaqueOver(theme_.token(static_cast<TokenRole>(r)).foreground, background);
    }

    auto *pixels = content_.data();
    const int maxColumn = std::min(theme_.minimapMaxColumn,
                                   std::max(1, width / std::max(1, charWidth_)));
    // Compressed rows are 1 px tall (one strip per document line).
    const int rowHeight = compressed_ ? 1 : charHeight_;
    const int cellHeight = rowHeight;
    const Sci_Position endStyled =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETENDSTYLED, 0, 0));

    auto drawGlyph = [&](int left, int top, int index, const Rgba &colour) {
        if (left + charWidth_ > width) return;
        const uint32_t colourPixel = (0xFFu << 24) |
                                     (static_cast<uint32_t>(colour.r) << 16) |
                                     (static_cast<uint32_t>(colour.g) << 8) |
                                     static_cast<uint32_t>(colour.b);
        if (!renderCharacters_) {
            // RenderMinimap.Blocks: each cell is a solid block of the token
            // colour (minimapCharRenderer.blockRenderChar).
            for (int y = 0; y < cellHeight; ++y) {
                const int py = top + y;
                if (py < 0 || py >= height) continue;
                for (int x = 0; x < charWidth_; ++x) {
                    pixels[py * width + left + x] = colourPixel;
                    ++inkPixels_;
                }
            }
            return;
        }
        if (left + charWidth_ > width) return;
        const uint8_t *glyph = atlas_.coverage.data() +
                               static_cast<size_t>(index) * charWidth_ * charHeight_;
        for (int y = 0; y < cellHeight; ++y) {
            const int py = top + y;
            if (py < 0 || py >= height) continue;
            for (int x = 0; x < charWidth_; ++x) {
                const int coverage = glyph[y * charWidth_ + x];
                if (coverage == 0) continue;
                const int px = left + x;
                uint32_t &pixel = pixels[py * width + px];
                ++inkPixels_;
                const int pr = static_cast<int>((pixel >> 16) & 0xFF);
                const int pg = static_cast<int>((pixel >> 8) & 0xFF);
                const int pb = static_cast<int>(pixel & 0xFF);
                const int nr = (colour.r * coverage + pr * (255 - coverage)) / 255;
                const int ng = (colour.g * coverage + pg * (255 - coverage)) / 255;
                const int nb = (colour.b * coverage + pb * (255 - coverage)) / 255;
                pixel = (0xFFu << 24) | (static_cast<uint32_t>(nr) << 16) |
                        (static_cast<uint32_t>(ng) << 8) | static_cast<uint32_t>(nb);
            }
        }
    };

    const Sci_Position blockStart =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_POSITIONFROMLINE,
                                               static_cast<WPARAM>(startLine + rowBegin), 0));
    const Sci_Position blockEnd =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETLINEENDPOSITION,
                                               static_cast<WPARAM>(startLine + rowEnd - 1), 0));
    const Sci_Position blockLen = blockEnd - blockStart;
    const Rgba defaultColour = roleColours[static_cast<int>(TokenRole::Default)];

    constexpr Sci_Position kMaxBatchBytes = 512 * 1024;
    // The batched styled-text fetch assumes contiguous lines; compressed rows
    // sample every stride_-th line, so they always take the per-line path.
    if (!compressed_ && blockLen > 0 && blockLen <= kMaxBatchBytes) {
        const Sci_Position styledSplit = std::clamp(endStyled, blockStart, blockEnd);
        const Sci_Position styledLen = styledSplit - blockStart;
        const Sci_Position plainLen = blockEnd - styledSplit;

        std::vector<char> styledBuf;
        std::vector<char> plainBuf;
        if (styledLen > 0) {
            styledBuf.assign(static_cast<size_t>(styledLen) * 2 + 2, 0);
            Sci_TextRangeFull range{};
            range.chrg.cpMin = blockStart;
            range.chrg.cpMax = styledSplit;
            range.lpstrText = styledBuf.data();
            SendMessageW(editor, SCI_GETSTYLEDTEXTFULL, 0, reinterpret_cast<LPARAM>(&range));
        }
        if (plainLen > 0) {
            plainBuf.assign(static_cast<size_t>(plainLen) + 1, 0);
            Sci_TextRangeFull range{};
            range.chrg.cpMin = styledSplit;
            range.chrg.cpMax = blockEnd;
            range.lpstrText = plainBuf.data();
            SendMessageW(editor, SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&range));
        }

        int row = rowBegin;
        int column = 0;
        int top = row * rowHeight;
        Sci_Position pos = blockStart;

        auto consumeByte = [&](unsigned char ch, int style, bool isStyled, Sci_Position &idx,
                               Sci_Position limit, auto &&peekByte) {
            if (ch == '\r') return;
            if (ch == '\n') {
                ++row;
                column = 0;
                top = row * rowHeight;
                return;
            }
            if (row >= rowEnd || column >= maxColumn) {
                if (ch >= 0x80) {
                    while (idx + 1 < limit && (peekByte(idx + 1) & 0xC0) == 0x80) ++idx;
                }
                return;
            }
            int cells = 1;
            int index = charIndex(ch);
            if (ch == '\t') {
                index = charIndex(' ');
                cells = 4;
            } else if (ch >= 0x80) {
                while (idx + 1 < limit && (peekByte(idx + 1) & 0xC0) == 0x80) ++idx;
                index = kUnknownIndex;
            }
            const Rgba colour = isStyled
                                    ? roleColours[std::clamp(static_cast<int>(roleForStyle(language_, style)), 0, 16)]
                                    : defaultColour;
            for (int cell = 0; cell < cells && column < maxColumn; ++cell, ++column) {
                drawGlyph(column * charWidth_, top, index, colour);
            }
        };

        auto peekStyled = [&](Sci_Position i) -> unsigned char {
            return static_cast<unsigned char>(styledBuf[static_cast<size_t>(i) * 2]);
        };
        for (Sci_Position i = 0; i < styledLen && row < rowEnd; ++i) {
            const unsigned char ch = peekStyled(i);
            const int style = static_cast<unsigned char>(styledBuf[static_cast<size_t>(i) * 2 + 1]);
            consumeByte(ch, style, true, i, styledLen, peekStyled);
        }

        auto peekPlain = [&](Sci_Position i) -> unsigned char {
            return static_cast<unsigned char>(plainBuf[static_cast<size_t>(i)]);
        };
        for (Sci_Position i = 0; i < plainLen && row < rowEnd; ++i) {
            const unsigned char ch = peekPlain(i);
            consumeByte(ch, 0, false, i, plainLen, peekPlain);
        }
        (void)pos;
    } else if (blockLen > 0 || compressed_) {
        // Fallback for very long lines (e.g. minified bundles) and for the
        // compressed fill/fit strip: one document line per row, sampled by
        // stride_ when the whole document cannot fit at 1 px per line.
        std::vector<char> buf;
        for (int row = rowBegin; row < rowEnd; ++row) {
            const int line = startLine + row * stride_;
            if (line >= lineCount) break;
            const Sci_Position start =
                static_cast<Sci_Position>(SendMessageW(editor, SCI_POSITIONFROMLINE,
                                                       static_cast<WPARAM>(line), 0));
            const Sci_Position end =
                static_cast<Sci_Position>(SendMessageW(editor, SCI_GETLINEENDPOSITION,
                                                       static_cast<WPARAM>(line), 0));
            const int length = static_cast<int>(std::min<Sci_Position>(end - start, maxColumn * 4));
            if (length <= 0) continue;
            const bool isStyled = (start + length <= endStyled);
            Sci_TextRangeFull range{};
            range.chrg.cpMin = start;
            range.chrg.cpMax = start + length;
            if (isStyled) {
                buf.assign(static_cast<size_t>(length) * 2 + 2, 0);
                range.lpstrText = buf.data();
                SendMessageW(editor, SCI_GETSTYLEDTEXTFULL, 0, reinterpret_cast<LPARAM>(&range));
            } else {
                buf.assign(static_cast<size_t>(length) + 1, 0);
                range.lpstrText = buf.data();
                SendMessageW(editor, SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&range));
            }

            const int top = row * rowHeight;
            int column = 0;
            for (int i = 0; i < length && column < maxColumn; ++i) {
                const unsigned char ch =
                    isStyled ? static_cast<unsigned char>(buf[static_cast<size_t>(i) * 2])
                             : static_cast<unsigned char>(buf[static_cast<size_t>(i)]);
                const int style =
                    isStyled ? static_cast<unsigned char>(buf[static_cast<size_t>(i) * 2 + 1]) : 0;
                if (ch == '\r' || ch == '\n') break;
                int cells = 1;
                int index = charIndex(ch);
                if (ch == '\t') {
                    index = charIndex(' ');
                    cells = 4;
                } else if (ch >= 0x80) {
                    while (i + 1 < length) {
                        const unsigned char next =
                            isStyled
                                ? static_cast<unsigned char>(buf[static_cast<size_t>(i + 1) * 2])
                                : static_cast<unsigned char>(buf[static_cast<size_t>(i + 1)]);
                        if ((next & 0xC0) != 0x80) break;
                        ++i;
                    }
                    index = kUnknownIndex;
                }
                const Rgba colour =
                    isStyled
                        ? roleColours[std::clamp(static_cast<int>(roleForStyle(language_, style)), 0, 16)]
                        : defaultColour;
                for (int cell = 0; cell < cells && column < maxColumn; ++cell, ++column) {
                    drawGlyph(column * charWidth_, top, index, colour);
                }
            }
        }
    }

    hasUnstyledRows_ = (blockEnd > endStyled);
    cachedEndStyled_ = static_cast<long long>(endStyled);
}

namespace {

int computeStartLine(int height, int charHeight, int firstVisibleLine, int lineCount,
                     int visibleLines) {
    const int rows = std::max(1, height / charHeight);
    const int sliderRows = std::min(rows, std::max(1, visibleLines));
    const int maxSliderTop =
        std::max(0, std::min(height - sliderRows * charHeight,
                             (lineCount - visibleLines) * charHeight));
    const double ratio =
        lineCount > visibleLines ? static_cast<double>(maxSliderTop) / (lineCount - visibleLines)
                                 : 0.0;
    const int sliderTop = static_cast<int>(firstVisibleLine * ratio);
    return std::max(0, firstVisibleLine - sliderTop / charHeight);
}

}  // namespace

void Minimap::rebuild(const RECT &rect, HWND editor, int firstVisibleLine, int visibleLines) {
    ensureAtlas();
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    if (width <= 0 || height <= 0) return;

    content_.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    contentWidth_ = width;
    contentHeight_ = height;

    const Rgba background = opaqueOver(theme_.minimapBackground, theme_.editorBackground);
    auto *pixels = content_.data();
    const uint32_t backgroundPixel = (0xFFu << 24) |
                                     (static_cast<uint32_t>(background.r) << 16) |
                                     (static_cast<uint32_t>(background.g) << 8) | background.b;
    for (int i = 0; i < width * height; ++i) pixels[i] = backgroundPixel;

    const int lineCount = static_cast<int>(SendMessageW(editor, SCI_GETLINECOUNT, 0, 0));
    const int rows2px = std::max(1, height / charHeight_);
    // editor.minimap.size fill/fit: when the document does not fit at one row per
    // line, the whole document is compressed into the strip with 1 px rows
    // (VS Code's minimapIsSampling path of _computeMinimapLayout). Beyond the
    // strip's height the rows are sampled with an even stride.
    compressed_ = sizeMode_ != SizeProportional && lineCount > rows2px;
    int rows = 0;
    int startLine = 0;
    if (compressed_) {
        rows = height;
        stride_ = std::max(1, (lineCount + rows - 1) / rows);
        startLine = 0;
    } else {
        stride_ = 1;
        rows = rows2px;
        startLine = computeStartLine(height, charHeight_, firstVisibleLine, lineCount,
                                     visibleLines);
    }

    cachedStartLine_ = startLine;
    cachedFirstVisible_ = firstVisibleLine;
    cachedLines_ = lineCount;
    cachedCompressed_ = compressed_;
    cachedStride_ = stride_;
    inkPixels_ = 0;

    rasterizeRows(startLine, 0, rows, width, height, lineCount, editor);
    dirty_ = false;
}

namespace {

// The viewport slider's box, from MinimapLayout.create (minimap.ts:287-413)
// expressed in minimap rows the way the rest of this file does.
bool sliderLayout(const RECT &rect, int charHeight, int firstVisibleLine, int lineCount,
                  int visibleLines, int *top, int *height) {
    const int stripHeight = rect.bottom - rect.top;
    if (stripHeight <= 0 || charHeight <= 0) return false;
    if (lineCount <= visibleLines || visibleLines <= 0) return false;
    const int rows = std::max(1, stripHeight / charHeight);
    const int sliderRows = std::min(rows, std::max(1, visibleLines));
    const int sliderHeight = sliderRows * charHeight;
    const int maxSliderTop = std::max(
        0, std::min(stripHeight - sliderHeight, (lineCount - visibleLines) * charHeight));
    const double ratio =
        static_cast<double>(maxSliderTop) / static_cast<double>(lineCount - visibleLines);
    *top = static_cast<int>(firstVisibleLine * ratio);
    *height = sliderHeight;
    return true;
}

// Source-over composite of `colour` onto one premultiplied-agnostic 0xAARRGGBB
// pixel. The minimap slider is `#79797933` over the rendered glyphs, so the text
// has to stay visible through it; the old code replaced the band with an opaque
// block blended against the *background*, which is why the current-viewport
// region looked blank.
inline uint32_t blendPixel(uint32_t dst, const Rgba &colour) {
    const int a = colour.a;
    if (a <= 0) return dst;
    if (a >= 255) {
        return (0xFFu << 24) | (static_cast<uint32_t>(colour.r) << 16) |
               (static_cast<uint32_t>(colour.g) << 8) | colour.b;
    }
    const int dr = static_cast<int>((dst >> 16) & 0xFF);
    const int dg = static_cast<int>((dst >> 8) & 0xFF);
    const int db = static_cast<int>(dst & 0xFF);
    const int r = (colour.r * a + dr * (255 - a) + 127) / 255;
    const int g = (colour.g * a + dg * (255 - a) + 127) / 255;
    const int b = (colour.b * a + db * (255 - a) + 127) / 255;
    return (0xFFu << 24) | (static_cast<uint32_t>(r) << 16) |
           (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
}

}  // namespace

RECT Minimap::sliderRect(const RECT &rect, HWND editor, int firstVisibleLine,
                         int visibleLines) const {
    if (!editor) return RECT{};
    const int charHeight = charHeight_ > 0
                               ? charHeight_
                               : std::max(1, (renderCharacters_ ? theme_.minimapLineHeight
                                                                : theme_.minimapLineHeight + 1));
    const int lineCount = static_cast<int>(SendMessageW(editor, SCI_GETLINECOUNT, 0, 0));
    const int height = rect.bottom - rect.top;
    // The compressed fill/fit strip has no slider (minimapHeightIsEditorHeight).
    if (height > 0 && sizeMode_ != SizeProportional &&
        lineCount > std::max(1, height / charHeight)) {
        return RECT{};
    }
    int top = 0;
    int heightOut = 0;
    if (!sliderLayout(rect, charHeight, firstVisibleLine, lineCount, visibleLines, &top,
                      &heightOut)) {
        return RECT{};
    }
    return RECT{rect.left, rect.top + top, rect.right, rect.top + top + heightOut};
}

void Minimap::paint(HDC dc, const RECT &rect, HWND editor, int firstVisibleLine,
                    int visibleLines, bool hovered) {
    if (!dc || !editor) return;
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    if (width <= 0 || height <= 0) return;
    ensureAtlas();

    if (!memDC_ || memWidth_ != width || memHeight_ != height) {
        if (memDC_) {
            if (memOld_) SelectObject(memDC_, memOld_);
            DeleteDC(memDC_);
            memDC_ = nullptr;
        }
        if (memBitmap_) {
            DeleteObject(memBitmap_);
            memBitmap_ = nullptr;
        }
        memDC_ = CreateCompatibleDC(dc);
        if (!memDC_) return;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        memBitmap_ = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &memBits_, nullptr, 0);
        if (!memBitmap_) {
            DeleteDC(memDC_);
            memDC_ = nullptr;
            memBits_ = nullptr;
            return;
        }
        memOld_ = SelectObject(memDC_, memBitmap_);
        memWidth_ = width;
        memHeight_ = height;
        dirty_ = true;
    } else {
        SelectObject(memDC_, memBitmap_);
    }

    const int lineCount = static_cast<int>(SendMessageW(editor, SCI_GETLINECOUNT, 0, 0));
    const int rows2px = std::max(1, height / charHeight_);
    compressed_ = sizeMode_ != SizeProportional && lineCount > rows2px;
    int rows = 0;
    int startLine = 0;
    if (compressed_) {
        rows = height;
        stride_ = std::max(1, (lineCount + rows - 1) / rows);
        startLine = 0;
    } else {
        stride_ = 1;
        rows = rows2px;
        startLine = computeStartLine(height, charHeight_, firstVisibleLine, lineCount,
                                     visibleLines);
    }
    const bool cacheValid = !dirty_ && contentWidth_ == width && contentHeight_ == height &&
                            cachedLines_ == lineCount && cachedStartLine_ >= 0 &&
                            cachedCompressed_ == compressed_ && cachedStride_ == stride_ &&
                            content_.size() == static_cast<size_t>(width) * static_cast<size_t>(height);

    if (cacheValid && cachedStartLine_ == startLine) {
        if (hasUnstyledRows_) {
            const long long endStyled =
                static_cast<long long>(SendMessageW(editor, SCI_GETENDSTYLED, 0, 0));
            if (endStyled > cachedEndStyled_) {
                rebuild(rect, editor, firstVisibleLine, visibleLines);
            }
        }
        cachedFirstVisible_ = firstVisibleLine;
    } else if (cacheValid && !compressed_ &&
               std::abs(startLine - cachedStartLine_) < rows) {
        const int delta = startLine - cachedStartLine_;
        const int paintedRowsHeight = rows * charHeight_;
        const Rgba background = opaqueOver(theme_.minimapBackground, theme_.editorBackground);
        const uint32_t backgroundPixel = (0xFFu << 24) |
                                         (static_cast<uint32_t>(background.r) << 16) |
                                         (static_cast<uint32_t>(background.g) << 8) | background.b;
        auto *pixels = content_.data();
        if (delta > 0) {
            const int shiftPx = delta * charHeight_;
            const int keepPx = std::max(0, paintedRowsHeight - shiftPx);
            if (keepPx > 0) {
                std::memmove(pixels, pixels + static_cast<size_t>(shiftPx) * width,
                             static_cast<size_t>(keepPx) * width * sizeof(uint32_t));
            }
            for (int y = keepPx; y < height; ++y) {
                uint32_t *rowPtr = pixels + static_cast<size_t>(y) * width;
                for (int x = 0; x < width; ++x) rowPtr[x] = backgroundPixel;
            }
            rasterizeRows(startLine, rows - delta, rows, width, height, lineCount, editor);
        } else {
            const int shiftRows = -delta;
            const int shiftPx = shiftRows * charHeight_;
            const int keepPx = std::max(0, paintedRowsHeight - shiftPx);
            if (keepPx > 0) {
                std::memmove(pixels + static_cast<size_t>(shiftPx) * width, pixels,
                             static_cast<size_t>(keepPx) * width * sizeof(uint32_t));
            }
            const int clearEnd = std::min(height, shiftPx);
            for (int y = 0; y < clearEnd; ++y) {
                uint32_t *rowPtr = pixels + static_cast<size_t>(y) * width;
                for (int x = 0; x < width; ++x) rowPtr[x] = backgroundPixel;
            }
            rasterizeRows(startLine, 0, shiftRows, width, height, lineCount, editor);
        }
        cachedStartLine_ = startLine;
        cachedFirstVisible_ = firstVisibleLine;
    } else {
        rebuild(rect, editor, firstVisibleLine, visibleLines);
    }
    if (contentWidth_ != width || contentHeight_ != height || !memBits_) return;

    // The DIB is the output frame: start from the cached content, then composite
    // the translucent slider and the left-edge shadow into it, and blit once.
    auto *frame = static_cast<uint32_t *>(memBits_);
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (content_.size() == count) {
        std::memcpy(frame, content_.data(), count * sizeof(uint32_t));
    } else {
        return;
    }

    int sliderTop = 0;
    int sliderHeight = 0;
    sliderValid_ = !compressed_ &&
                   sliderLayout(rect, charHeight_, firstVisibleLine, lineCount, visibleLines,
                                &sliderTop, &sliderHeight);
    slider_ = sliderValid_ ? RECT{rect.left, rect.top + sliderTop, rect.right,
                                  rect.top + sliderTop + sliderHeight}
                           : RECT{};
    if (sliderValid_ && (hovered || sliderAlways_)) {
        const Rgba colour = hovered ? theme_.minimapSliderHover : theme_.minimapSliderBackground;
        const int y0 = std::max(0, sliderTop);
        const int y1 = std::min(height, sliderTop + sliderHeight);
        for (int y = y0; y < y1; ++y) {
            uint32_t *row = frame + static_cast<size_t>(y) * width;
            for (int x = 0; x < width; ++x) row[x] = blendPixel(row[x], colour);
        }
    }

    // minimap.css: `.minimap-shadow-visible { box-shadow: scrollbar.shadow -6px 0
    // 6px -6px inset }` -- a 6 px gradient on the left edge.
    const int shadow = MulDiv(6, dpi_, 96);
    for (int i = 0; i < shadow; ++i) {
        const int alpha = 40 * (shadow - i) / shadow;
        if (alpha <= 0) continue;
        Rgba edge = theme_.scrollbarShadow;
        edge.a = static_cast<uint8_t>(alpha);
        for (int y = 0; y < height; ++y) {
            uint32_t *row = frame + static_cast<size_t>(y) * width;
            if (i < width) row[i] = blendPixel(row[i], edge);
        }
    }

    BitBlt(dc, rect.left, rect.top, width, height, memDC_, 0, 0, SRCCOPY);
}

}  // namespace nc
