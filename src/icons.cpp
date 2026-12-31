#include "icons.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "json.hpp"

namespace nc {
namespace {

std::wstring widenUtf8(const std::string &text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                           nullptr, 0);
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(),
                        length);
    return wide;
}

std::string readTextFile(const std::wstring &path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    if (size.QuadPart <= 0 || size.QuadPart > 16 * 1024 * 1024) {
        CloseHandle(file);
        return {};
    }
    std::string data(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    const BOOL ok = ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &read, nullptr);
    CloseHandle(file);
    if (!ok || read != data.size()) return {};
    return data;
}

#include "iconglyphs.inc"

void variantColour(const char *variant, uint8_t &r, uint8_t &g, uint8_t &b) {
    r = 133;
    g = 133;
    b = 133;
    if (!variant) return;
    for (const IconVariantEntry &entry : kIconVariants) {
        if (std::strcmp(entry.name, variant) == 0) {
            r = entry.r;
            g = entry.g;
            b = entry.b;
            return;
        }
    }
}

bool parseHexColour(const std::string &text, uint8_t &r, uint8_t &g, uint8_t &b) {
    if (text.size() < 7 || text[0] != '#') return false;
    const char *p = text.c_str() + 1;
    char *end = nullptr;
    const unsigned long value = std::strtoul(std::string(p, 6).c_str(), &end, 16);
    if (!end || *end != '\0') return false;
    r = static_cast<uint8_t>((value >> 16) & 0xFF);
    g = static_cast<uint8_t>((value >> 8) & 0xFF);
    b = static_cast<uint8_t>(value & 0xFF);
    return true;
}

bool parseFontCharacter(const std::string &text, unsigned &codepoint) {
    size_t i = 0;
    while (i < text.size() && text[i] != '\\' && text[i] != '/') ++i;
    if (i < text.size()) ++i;
    if (i >= text.size()) return false;
    char *end = nullptr;
    const unsigned long value = std::strtoul(text.c_str() + i, &end, 16);
    if (!end || end == text.c_str() + i) return false;
    codepoint = static_cast<unsigned>(value);
    return true;
}

struct SetiGlyph {
    unsigned codepoint = 0;
    uint8_t r = 204;
    uint8_t g = 204;
    uint8_t b = 204;
};

std::map<std::string, SetiGlyph> g_setiGlyphs;

// ------------------------------------------------------------------ rasterising
//
// 4x supersample, box filter down. This is the same rule tools/make-icons.py
// used when it baked PNGs: direct 16 px hinting shrank glyphs and clipped wide
// ones (replace, replace-all).

struct GlyphBitmap {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> premul;  // B, G, R, A premultiplied (D2D / AlphaBlend)
    std::vector<unsigned char> rgba;    // R, G, B, A straight (Scintilla markers)
    HBITMAP bitmap = nullptr;
};

std::map<std::string, GlyphBitmap> g_glyphCache;

// Resizes a grayscale mask. Downscales use area averaging; upscales use
// bilinear interpolation (the Seti `fit` scale is about 1.57x).
std::vector<unsigned char> resampleMask(const std::vector<unsigned char> &src, int sw, int sh,
                                        int dw, int dh) {
    std::vector<unsigned char> out(static_cast<size_t>(std::max(0, dw)) * std::max(0, dh), 0);
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return out;
    const bool down = dw <= sw && dh <= sh;
    for (int y = 0; y < dh; ++y) {
        for (int x = 0; x < dw; ++x) {
            if (down) {
                const double sx0 = static_cast<double>(x) * sw / dw;
                const double sx1 = static_cast<double>(x + 1) * sw / dw;
                const double sy0 = static_cast<double>(y) * sh / dh;
                const double sy1 = static_cast<double>(y + 1) * sh / dh;
                const int ix0 = std::max(0, static_cast<int>(std::floor(sx0)));
                const int ix1 = std::min(sw - 1, static_cast<int>(std::ceil(sx1)) - 1);
                const int iy0 = std::max(0, static_cast<int>(std::floor(sy0)));
                const int iy1 = std::min(sh - 1, static_cast<int>(std::ceil(sy1)) - 1);
                double sum = 0.0;
                double area = 0.0;
                for (int sy = iy0; sy <= iy1; ++sy) {
                    const double oy = std::min(sy1, static_cast<double>(sy + 1)) -
                                      std::max(sy0, static_cast<double>(sy));
                    if (oy <= 0.0) continue;
                    for (int sx = ix0; sx <= ix1; ++sx) {
                        const double ox = std::min(sx1, static_cast<double>(sx + 1)) -
                                          std::max(sx0, static_cast<double>(sx));
                        if (ox <= 0.0) continue;
                        sum += src[static_cast<size_t>(sy) * sw + sx] * ox * oy;
                        area += ox * oy;
                    }
                }
                out[static_cast<size_t>(y) * dw + x] =
                    area > 0.0 ? static_cast<unsigned char>(std::min(255.0, sum / area + 0.5)) : 0;
            } else {
                const double fx = (static_cast<double>(x) + 0.5) * sw / dw - 0.5;
                const double fy = (static_cast<double>(y) + 0.5) * sh / dh - 0.5;
                int x0 = static_cast<int>(std::floor(fx));
                int y0 = static_cast<int>(std::floor(fy));
                const double tx = fx - x0;
                const double ty = fy - y0;
                const int x1 = std::min(sw - 1, std::max(0, x0 + 1));
                const int y1 = std::min(sh - 1, std::max(0, y0 + 1));
                x0 = std::min(sw - 1, std::max(0, x0));
                y0 = std::min(sh - 1, std::max(0, y0));
                const double a00 = src[static_cast<size_t>(y0) * sw + x0];
                const double a10 = src[static_cast<size_t>(y0) * sw + x1];
                const double a01 = src[static_cast<size_t>(y1) * sw + x0];
                const double a11 = src[static_cast<size_t>(y1) * sw + x1];
                const double value = a00 * (1.0 - tx) * (1.0 - ty) + a10 * tx * (1.0 - ty) +
                                     a01 * (1.0 - tx) * ty + a11 * tx * ty;
                out[static_cast<size_t>(y) * dw + x] =
                    static_cast<unsigned char>(std::min(255.0, value + 0.5));
            }
        }
    }
    return out;
}

bool ensureGlyphFont(const std::wstring &assetDir, int fontIndex) {
    static bool registered[2] = {false, false};
    static std::wstring registeredDir[2];
    static std::string fontData[2];
    if (registered[fontIndex] && registeredDir[fontIndex] == assetDir) return true;
    const std::wstring path =
        assetDir + (fontIndex == 0 ? L"\\fonts\\codicon.ttf" : L"\\fonts\\seti.ttf");
    // Register from memory rather than AddFontResourceExW: GDI keeps a file font
    // mapped for the process lifetime, which locks assets/fonts/*.ttf and makes the
    // next build fail to replace build/assets while NightCode.exe is still open.
    fontData[fontIndex] = readTextFile(path);
    if (!fontData[fontIndex].empty()) {
        DWORD installed = 0;
        AddFontMemResourceEx(fontData[fontIndex].data(),
                             static_cast<DWORD>(fontData[fontIndex].size()), nullptr,
                             &installed);
    }
    registered[fontIndex] = true;
    registeredDir[fontIndex] = assetDir;
    return true;
}

bool renderGlyphMask(const std::wstring &assetDir, int fontIndex, unsigned codepoint, int size,
                     bool fit, std::vector<unsigned char> &mask) {
    mask.clear();
    if (size <= 0) return false;
    if (!ensureGlyphFont(assetDir, fontIndex)) return false;

    const int work = size * 4;
    // GDI's TextOut cell is about 1.05–1.1 em tall (`tmHeight`), and codicon ink
    // reaches the bottom of the em box (files, scm). A 2x canvas with the text
    // origin at (work, work) cut those glyphs' bottom rows off; 3x leaves room.
    const int canvasSize = work * 3;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = canvasSize;
    bi.bmiHeader.biHeight = -canvasSize;  // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP canvas = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dc || !canvas || !bits) {
        if (canvas) DeleteObject(canvas);
        if (dc) DeleteDC(dc);
        return false;
    }
    HGDIOBJ oldBitmap = SelectObject(dc, canvas);
    std::memset(bits, 0, static_cast<size_t>(canvasSize) * canvasSize * 4);

    const wchar_t *family = fontIndex == 0 ? L"codicon" : L"seti";
    HFONT font = CreateFontW(-work, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, family);
    if (!font) {
        SelectObject(dc, oldBitmap);
        DeleteObject(canvas);
        DeleteDC(dc);
        return false;
    }
    HGDIOBJ oldFont = SelectObject(dc, font);
    wchar_t face[64]{};
    GetTextFaceW(dc, 64, face);
    if (_wcsicmp(face, family) != 0) {
        SelectObject(dc, oldFont);
        DeleteObject(font);
        SelectObject(dc, oldBitmap);
        DeleteObject(canvas);
        DeleteDC(dc);
        return false;
    }
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    const wchar_t glyph[2] = {static_cast<wchar_t>(codepoint), 0};
    TextOutW(dc, work, work, glyph, 1);

    const unsigned char *pixels = static_cast<const unsigned char *>(bits);
    int x0 = canvasSize, y0 = canvasSize, x1 = -1, y1 = -1;
    for (int y = 0; y < canvasSize; ++y) {
        for (int x = 0; x < canvasSize; ++x) {
            const unsigned char *p = pixels + (static_cast<size_t>(y) * canvasSize + x) * 4;
            if (p[0] + p[1] + p[2] > 0) {
                if (x < x0) x0 = x;
                if (y < y0) y0 = y;
                if (x > x1) x1 = x;
                if (y > y1) y1 = y;
            }
        }
    }
    if (x1 < x0 || y1 < y0) {
        SelectObject(dc, oldFont);
        DeleteObject(font);
        SelectObject(dc, oldBitmap);
        DeleteObject(canvas);
        DeleteDC(dc);
        return false;
    }
    const int inkW = x1 - x0 + 1;
    const int inkH = y1 - y0 + 1;
    std::vector<unsigned char> ink(static_cast<size_t>(inkW) * inkH, 0);
    for (int y = 0; y < inkH; ++y) {
        for (int x = 0; x < inkW; ++x) {
            const unsigned char *p = pixels +
                                     (static_cast<size_t>(y0 + y) * canvasSize + (x0 + x)) * 4;
            const int value = (static_cast<int>(p[0]) + p[1] + p[2] + 1) / 3;
            ink[static_cast<size_t>(y) * inkW + x] = static_cast<unsigned char>(value);
        }
    }

    SelectObject(dc, oldFont);
    DeleteObject(font);
    SelectObject(dc, oldBitmap);
    DeleteObject(canvas);
    DeleteDC(dc);

    const int limit = std::max(1, (size - 2) * 4);
    double ratio = 1.0;
    if (fit) {
        ratio = std::min(static_cast<double>(limit) / inkW, static_cast<double>(limit) / inkH);
    } else {
        ratio = std::min({1.0, static_cast<double>(limit) / inkW,
                          static_cast<double>(limit) / inkH});
    }
    int scaledW = std::max(1, static_cast<int>(std::lround(inkW * ratio)));
    int scaledH = std::max(1, static_cast<int>(std::lround(inkH * ratio)));
    scaledW = std::min(scaledW, limit);
    scaledH = std::min(scaledH, limit);
    const std::vector<unsigned char> scaled =
        (scaledW == inkW && scaledH == inkH)
            ? ink
            : resampleMask(ink, inkW, inkH, scaledW, scaledH);

    std::vector<unsigned char> workMask(static_cast<size_t>(work) * work, 0);
    const int offsetX = (work - scaledW) / 2;
    const int offsetY = (work - scaledH) / 2;
    for (int y = 0; y < scaledH; ++y) {
        for (int x = 0; x < scaledW; ++x) {
            workMask[static_cast<size_t>(offsetY + y) * work + (offsetX + x)] =
                scaled[static_cast<size_t>(y) * scaledW + x];
        }
    }
    mask = resampleMask(workMask, work, work, size, size);
    return true;
}

GlyphBitmap buildGlyphBitmap(const std::vector<unsigned char> &mask, int size, uint8_t r,
                             uint8_t g, uint8_t b, uint8_t a) {
    GlyphBitmap glyph;
    glyph.width = size;
    glyph.height = size;
    glyph.premul.resize(static_cast<size_t>(size) * size * 4);
    glyph.rgba.resize(static_cast<size_t>(size) * size * 4);
    for (size_t i = 0; i < mask.size() && i < static_cast<size_t>(size) * size; ++i) {
        const int alpha = (mask[i] * a + 127) / 255;
        glyph.premul[i * 4 + 0] = static_cast<unsigned char>((b * alpha + 127) / 255);
        glyph.premul[i * 4 + 1] = static_cast<unsigned char>((g * alpha + 127) / 255);
        glyph.premul[i * 4 + 2] = static_cast<unsigned char>((r * alpha + 127) / 255);
        glyph.premul[i * 4 + 3] = static_cast<unsigned char>(alpha);
        glyph.rgba[i * 4 + 0] = r;
        glyph.rgba[i * 4 + 1] = g;
        glyph.rgba[i * 4 + 2] = b;
        glyph.rgba[i * 4 + 3] = static_cast<unsigned char>(alpha);
    }
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    glyph.bitmap = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (glyph.bitmap && bits) {
        std::memcpy(bits, glyph.premul.data(), glyph.premul.size());
    } else {
        if (glyph.bitmap) DeleteObject(glyph.bitmap);
        glyph.bitmap = nullptr;
    }
    return glyph;
}

const GlyphBitmap *ensureGlyph(const std::wstring &assetDir, int fontIndex, unsigned codepoint,
                               int size, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    const std::string key = std::to_string(fontIndex) + "|" + std::to_string(codepoint) + "|" +
                            std::to_string(size) + "|" + std::to_string(r) + "," +
                            std::to_string(g) + "," + std::to_string(b) + "," +
                            std::to_string(a);
    auto found = g_glyphCache.find(key);
    if (found != g_glyphCache.end()) return &found->second;

    std::vector<unsigned char> mask;
    if (!renderGlyphMask(assetDir, fontIndex, codepoint, size, fontIndex != 0, mask)) {
        return nullptr;
    }
    auto inserted = g_glyphCache.emplace(key, buildGlyphBitmap(mask, size, r, g, b, a));
    return &inserted.first->second;
}

// ------------------------------------------------------- monochrome SVG logo
//
// The empty-editor graphic is assets/svg/logo.svg: one even-odd path made only
// of M/L/Z segments (M with implicit line-to). That is small enough for a
// rasteriser of its own, so the SVG stays the source and no PNG needs to be
// baked. The path is filled black at 30% opacity, the colour the old
// letterpress-dark-normal-260.png carried (its pixels were black, alpha ~77).
struct SvgPoint {
    float x = 0.0f;
    float y = 0.0f;
};

struct SvgShape {
    float viewX = 0.0f;
    float viewY = 0.0f;
    float viewW = 256.0f;
    float viewH = 256.0f;
    std::vector<std::vector<SvgPoint>> polygons;
};

bool parseSvgNumber(const char *&p, float &value) {
    while (*p == ' ' || *p == ',' || *p == '\n' || *p == '\r' || *p == '\t') ++p;
    if (!*p) return false;
    char *end = nullptr;
    value = std::strtof(p, &end);
    if (end == p) return false;
    p = end;
    return true;
}

bool parseSvgPath(const std::string &data, std::vector<std::vector<SvgPoint>> &polygons) {
    const char *p = data.c_str();
    char command = 0;
    float curX = 0.0f, curY = 0.0f, startX = 0.0f, startY = 0.0f;
    std::vector<SvgPoint> current;
    while (*p) {
        while (*p == ' ' || *p == ',' || *p == '\n' || *p == '\r' || *p == '\t') ++p;
        if (!*p) break;
        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) {
            command = *p++;
        } else if (!command) {
            return false;
        }
        bool ok = true;
        if (command == 'M' || command == 'm') {
            float x = 0.0f, y = 0.0f;
            ok = parseSvgNumber(p, x) && parseSvgNumber(p, y);
            if (ok) {
                if (command == 'm') {
                    x += curX;
                    y += curY;
                }
                if (!current.empty()) polygons.push_back(current);
                current.clear();
                current.push_back({x, y});
                curX = startX = x;
                curY = startY = y;
                command = command == 'M' ? 'L' : 'l';
            }
        } else if (command == 'L' || command == 'l') {
            float x = 0.0f, y = 0.0f;
            ok = parseSvgNumber(p, x) && parseSvgNumber(p, y);
            if (ok) {
                if (command == 'l') {
                    x += curX;
                    y += curY;
                }
                current.push_back({x, y});
                curX = x;
                curY = y;
            }
        } else if (command == 'H' || command == 'h') {
            float x = 0.0f;
            ok = parseSvgNumber(p, x);
            if (ok) {
                curX = command == 'h' ? curX + x : x;
                current.push_back({curX, curY});
            }
        } else if (command == 'V' || command == 'v') {
            float y = 0.0f;
            ok = parseSvgNumber(p, y);
            if (ok) {
                curY = command == 'v' ? curY + y : y;
                current.push_back({curX, curY});
            }
        } else if (command == 'Z' || command == 'z') {
            if (!current.empty()) {
                current.push_back({startX, startY});
                polygons.push_back(current);
                current.clear();
            }
            curX = startX;
            curY = startY;
            command = 0;
        } else {
            return false;  // unsupported command: refuse rather than draw wrong
        }
        if (!ok) return false;
    }
    if (!current.empty()) polygons.push_back(current);
    return !polygons.empty();
}

bool loadSvgShape(const std::wstring &assetDir, const char *relativePath, SvgShape &shape) {
    const std::string text =
        readTextFile(assetDir + widenUtf8(relativePath ? relativePath : ""));
    if (text.empty()) return false;

    const size_t viewBox = text.find("viewBox=");
    if (viewBox != std::string::npos) {
        const size_t quote = text.find_first_of("\"'", viewBox);
        if (quote != std::string::npos) {
            const char q = text[quote];
            const size_t end = text.find(q, quote + 1);
            if (end != std::string::npos) {
                const char *p = text.c_str() + quote + 1;
                float values[4] = {0.0f, 0.0f, 256.0f, 256.0f};
                bool ok = true;
                for (float &value : values) ok = ok && parseSvgNumber(p, value);
                if (ok && values[2] > 0.0f && values[3] > 0.0f) {
                    shape.viewX = values[0];
                    shape.viewY = values[1];
                    shape.viewW = values[2];
                    shape.viewH = values[3];
                }
            }
        }
    }

    size_t d = text.find(" d=\"");
    char quote = '"';
    if (d == std::string::npos) {
        d = text.find(" d='");
        quote = '\'';
    }
    if (d == std::string::npos) return false;
    const size_t start = d + 4;
    const size_t end = text.find(quote, start);
    if (end == std::string::npos) return false;
    return parseSvgPath(text.substr(start, end - start), shape.polygons);
}

const GlyphBitmap *ensureSvgLogo(const std::wstring &assetDir, const char *relativePath,
                                 int size, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    const std::string key = std::string("svg|") + (relativePath ? relativePath : "") + "|" +
                            std::to_string(size) + "|" + std::to_string(r) + "," +
                            std::to_string(g) + "," + std::to_string(b) + "," +
                            std::to_string(a);
    auto found = g_glyphCache.find(key);
    if (found != g_glyphCache.end()) return &found->second;

    SvgShape shape;
    if (!loadSvgShape(assetDir, relativePath, shape) || size <= 0) return nullptr;

    // 4x supersampled scanline fill (even-odd): scanlines cross every edge and
    // alternate inside/outside; that handles the three subpaths of logo.svg.
    const int scale = 4;
    const int work = size * scale;
    const float sx = static_cast<float>(work) / shape.viewW;
    const float sy = static_cast<float>(work) / shape.viewH;
    std::vector<unsigned char> workMask(static_cast<size_t>(work) * work, 0);
    std::vector<float> crossings;
    for (int y = 0; y < work; ++y) {
        const float py = static_cast<float>(y) + 0.5f;
        crossings.clear();
        for (const auto &polygon : shape.polygons) {
            const size_t count = polygon.size();
            for (size_t i = 0; i < count; ++i) {
                const SvgPoint &p0 = polygon[i];
                const SvgPoint &p1 = polygon[(i + 1) % count];
                const float x0 = (p0.x - shape.viewX) * sx;
                const float y0 = (p0.y - shape.viewY) * sy;
                const float x1 = (p1.x - shape.viewX) * sx;
                const float y1 = (p1.y - shape.viewY) * sy;
                if ((y0 <= py && y1 > py) || (y1 <= py && y0 > py)) {
                    crossings.push_back(x0 + (py - y0) * (x1 - x0) / (y1 - y0));
                }
            }
        }
        std::sort(crossings.begin(), crossings.end());
        for (size_t i = 0; i + 1 < crossings.size(); i += 2) {
            const int x0 = std::max(0, std::min(work - 1,
                static_cast<int>(std::ceil(crossings[i] - 0.5f))));
            const int x1 = std::max(0, std::min(work - 1,
                static_cast<int>(std::ceil(crossings[i + 1] - 0.5f)) - 1));
            if (x1 >= x0) {
                std::memset(&workMask[static_cast<size_t>(y) * work + x0], 255,
                            static_cast<size_t>(x1 - x0 + 1));
            }
        }
    }
    const std::vector<unsigned char> mask = resampleMask(workMask, work, work, size, size);
    auto inserted = g_glyphCache.emplace(key, buildGlyphBitmap(mask, size, r, g, b, a));
    return &inserted.first->second;
}

bool resolveIcon(const char *name, const char *variant, int &fontIndex, unsigned &codepoint,
                 uint8_t &r, uint8_t &g, uint8_t &b) {
    if (!name || !*name) return false;
    if (std::strncmp(name, "seti-", 5) == 0) {
        auto found = g_setiGlyphs.find(name + 5);
        if (found == g_setiGlyphs.end()) return false;
        fontIndex = 1;
        codepoint = found->second.codepoint;
        r = found->second.r;
        g = found->second.g;
        b = found->second.b;
        return true;
    }
    for (const CodiconEntry &entry : kCodiconTable) {
        if (std::strcmp(entry.name, name) == 0) {
            fontIndex = 0;
            codepoint = entry.codepoint;
            variantColour(variant, r, g, b);
            return true;
        }
    }
    return false;
}

bool blendGlyph(HDC dc, const std::wstring &assetDir, int fontIndex, unsigned codepoint,
                int pixelSize, uint8_t r, uint8_t g, uint8_t b, uint8_t a, const RECT &box) {
    if (!dc || pixelSize <= 0) return false;
    const GlyphBitmap *glyph =
        ensureGlyph(assetDir, fontIndex, codepoint, pixelSize, r, g, b, a);
    if (!glyph || !glyph->bitmap) return false;
    HDC source = CreateCompatibleDC(dc);
    if (!source) return false;
    HGDIOBJ previous = SelectObject(source, glyph->bitmap);
    const int x = box.left + ((box.right - box.left) - pixelSize) / 2;
    const int y = box.top + ((box.bottom - box.top) - pixelSize) / 2;
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    AlphaBlend(dc, x, y, pixelSize, pixelSize, source, 0, 0, pixelSize, pixelSize, blend);
    SelectObject(source, previous);
    DeleteDC(source);
    return true;
}

}  // namespace

bool loadSetiGlyphs(const std::wstring &themeJsonPath) {
    const std::string text = readTextFile(themeJsonPath);
    if (text.empty()) return false;
    std::string error;
    const nc::Json root = nc::Json::parse(text, &error);
    const nc::Json *definitions = root.find("iconDefinitions");
    if (!definitions || !definitions->isObject()) return false;
    g_setiGlyphs.clear();
    for (const auto &entry : definitions->objectValue) {
        if (!entry.second.isObject()) continue;
        const nc::Json *character = entry.second.find("fontCharacter");
        if (!character || !character->isString()) continue;
        unsigned codepoint = 0;
        if (!parseFontCharacter(character->stringValue, codepoint)) continue;
        SetiGlyph glyph;
        glyph.codepoint = codepoint;
        const nc::Json *colour = entry.second.find("fontColor");
        if (colour && colour->isString()) {
            parseHexColour(colour->stringValue, glyph.r, glyph.g, glyph.b);
        }
        g_setiGlyphs[entry.first] = glyph;
    }
    return !g_setiGlyphs.empty();
}

void drawAssetIcon(HDC dc, const std::wstring &assetDir, const char *name, const char *variant,
                   const RECT &box, int sizePx, int dpi) {
    if (!dc || !name || sizePx <= 0) return;
    if (dpi <= 0) dpi = 96;
    int fontIndex = 0;
    unsigned codepoint = 0;
    uint8_t r = 0, g = 0, b = 0;
    if (!resolveIcon(name, variant ? variant : "normal", fontIndex, codepoint, r, g, b)) return;
    const int pixelSize = MulDiv(sizePx, dpi, 96);
    blendGlyph(dc, assetDir, fontIndex, codepoint, pixelSize, r, g, b, 255, box);
}

bool drawCodiconGlyph(HDC dc, const std::wstring &assetDir, unsigned codepoint, int sizePx,
                      int dpi, Rgba colour, const RECT &box) {
    if (!dc || sizePx <= 0) return false;
    if (dpi <= 0) dpi = 96;
    const int pixelSize = MulDiv(sizePx, dpi, 96);
    return blendGlyph(dc, assetDir, 0, codepoint, pixelSize, colour.r, colour.g, colour.b,
                      colour.a, box);
}

const unsigned char *loadAssetRgba(const std::wstring &assetDir, const char *name,
                                   const char *variant, int size, int *width, int *height) {
    if (width) *width = 0;
    if (height) *height = 0;
    if (!name || size <= 0) return nullptr;
    int fontIndex = 0;
    unsigned codepoint = 0;
    uint8_t r = 0, g = 0, b = 0;
    if (!resolveIcon(name, variant ? variant : "normal", fontIndex, codepoint, r, g, b)) {
        return nullptr;
    }
    const GlyphBitmap *glyph = ensureGlyph(assetDir, fontIndex, codepoint, size, r, g, b, 255);
    if (!glyph) return nullptr;
    if (width) *width = glyph->width;
    if (height) *height = glyph->height;
    return glyph->rgba.data();
}

const unsigned char *loadIconPremultiplied(const std::wstring &assetDir, const char *name,
                                           const char *variant, int pixelSize, int *width,
                                           int *height) {
    if (width) *width = 0;
    if (height) *height = 0;
    if (!name || pixelSize <= 0) return nullptr;
    int fontIndex = 0;
    unsigned codepoint = 0;
    uint8_t r = 0, g = 0, b = 0;
    if (!resolveIcon(name, variant ? variant : "normal", fontIndex, codepoint, r, g, b)) {
        return nullptr;
    }
    const GlyphBitmap *glyph =
        ensureGlyph(assetDir, fontIndex, codepoint, pixelSize, r, g, b, 255);
    if (!glyph) return nullptr;
    if (width) *width = glyph->width;
    if (height) *height = glyph->height;
    return glyph->premul.data();
}

const unsigned char *loadMonochromeSvgPremultiplied(const std::wstring &assetDir,
                                                    const char *relativePath, int pixelSize,
                                                    Rgba colour, float opacity, int *width,
                                                    int *height) {
    if (width) *width = 0;
    if (height) *height = 0;
    if (!relativePath || pixelSize <= 0) return nullptr;
    const int alpha = std::clamp(static_cast<int>(std::lround(colour.a * opacity)), 0, 255);
    if (alpha <= 0) return nullptr;
    const GlyphBitmap *glyph =
        ensureSvgLogo(assetDir, relativePath, pixelSize, colour.r, colour.g, colour.b,
                      static_cast<uint8_t>(alpha));
    if (!glyph) return nullptr;
    if (width) *width = glyph->width;
    if (height) *height = glyph->height;
    return glyph->premul.data();
}

}  // namespace nc
