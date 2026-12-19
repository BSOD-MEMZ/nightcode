// Standalone check for the runtime vector icons (src/icons.cpp): codicon.ttf
// and seti.ttf are rasterised at the requested pixel size and tinted without
// any baked PNGs.
#include <windows.h>

#include <cstdio>
#include <cstring>

#include "icons.hpp"

namespace {

void alphaBounds(const unsigned char *pixels, int width, int height, int step, int alphaIndex,
                 int *x0, int *y0, int *x1, int *y1, int *covered) {
    *x0 = width;
    *y0 = height;
    *x1 = -1;
    *y1 = -1;
    *covered = 0;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const unsigned char *p = pixels + (static_cast<size_t>(y) * width + x) * step;
            if (p[alphaIndex] > 8) {
                if (x < *x0) *x0 = x;
                if (y < *y0) *y0 = y;
                if (x > *x1) *x1 = x;
                if (y > *y1) *y1 = y;
                ++*covered;
            }
        }
    }
}

bool isSet(const unsigned char *pixels, int width, int height, int step, int alphaIndex) {
    int x0, y0, x1, y1, covered;
    alphaBounds(pixels, width, height, step, alphaIndex, &x0, &y0, &x1, &y1, &covered);
    return covered > 0;
}

}  // namespace

int main() {
    int failures = 0;
    auto check = [&](bool condition, const char *what) {
        std::printf("%s %s\n", condition ? "ok  " : "FAIL", what);
        if (!condition) ++failures;
    };

    check(nc::loadSetiGlyphs(L"assets/fonts/vs-seti-icon-theme.json"), "seti theme definitions load");

    int width = 0, height = 0;

    // --- codicon: close at 16 px -------------------------------------------
    const unsigned char *close16 =
        nc::loadIconPremultiplied(L"assets", "close", "normal", 16, &width, &height);
    check(close16 != nullptr && width == 16 && height == 16, "codicon close 16 resolves");
    if (close16) {
        int x0, y0, x1, y1, covered;
        alphaBounds(close16, width, height, 4, 3, &x0, &y0, &x1, &y1, &covered);
        std::printf("     close16 bbox=%d,%d..%d,%d ink=%dx%d covered=%d\n", x0, y0, x1, y1,
                    x1 - x0 + 1, y1 - y0 + 1, covered);
        check(x1 - x0 + 1 == 10 && y1 - y0 + 1 == 10, "close ink is the 10x10 designed glyph");
        check(x0 > 0 && y0 > 0 && x1 < 15 && y1 < 15, "close does not touch the 16 px box edge");
        // normal variant is 133/133/133; check premultiplication on the strongest pixel.
        int best = 0;
        for (int i = 0; i < width * height; ++i) {
            if (close16[i * 4 + 3] > close16[best * 4 + 3]) best = i;
        }
        const int alpha = close16[best * 4 + 3];
        const int expected = (133 * alpha + 127) / 255;
        const bool solid = alpha >= 200 && close16[best * 4 + 0] == expected &&
                           close16[best * 4 + 1] == expected &&
                           close16[best * 4 + 2] == expected;
        std::printf("     close16 strongest alpha=%d rgb=%d,%d,%d\n", alpha,
                    close16[best * 4 + 2], close16[best * 4 + 1], close16[best * 4 + 0]);
        check(solid, "normal variant is #858585 and premultiplied");
    }

    // --- codicon: wide glyphs keep their designed ink and are not clipped ---
    const unsigned char *replace16 =
        nc::loadIconPremultiplied(L"assets", "replace", "muted", 16, &width, &height);
    check(replace16 != nullptr && width == 16 && height == 16, "codicon replace 16 resolves");
    if (replace16) {
        int x0, y0, x1, y1, covered;
        alphaBounds(replace16, width, height, 4, 3, &x0, &y0, &x1, &y1, &covered);
        std::printf("     replace16 bbox=%d,%d..%d,%d ink=%dx%d covered=%d\n", x0, y0, x1, y1,
                    x1 - x0 + 1, y1 - y0 + 1, covered);
        check(x1 - x0 + 1 >= 12 && y1 - y0 + 1 >= 14, "replace ink is not shrunk by hinting");
        bool muted = false;
        for (int i = 0; i < width * height; ++i) {
            if (replace16[i * 4 + 3] == 255) {
                muted = replace16[i * 4 + 0] == 204;
                break;
            }
        }
        check(muted, "muted variant is #CCCCCC");
    }

    // --- activity-bar glyphs: the bottom of the em box must not be cut ------
    const char *activityGlyphs[] = {"files", "search", "scm", "run", "extensions"};
    const int activitySizes[] = {24, 32};
    for (const char *name : activityGlyphs) {
        for (int size : activitySizes) {
            const unsigned char *pixels =
                nc::loadIconPremultiplied(L"assets", name, "normal", size, &width, &height);
            int x0, y0, x1, y1, covered;
            if (pixels) {
                alphaBounds(pixels, width, height, 4, 3, &x0, &y0, &x1, &y1, &covered);
            } else {
                x0 = y0 = x1 = y1 = covered = 0;
            }
            char label[80];
            std::snprintf(label, sizeof(label), "%s at %d px keeps a bottom margin", name, size);
            std::printf("     %-10s %2d bbox=%d,%d..%d,%d ink=%dx%d\n", name, size, x0, y0, x1,
                        y1, pixels ? x1 - x0 + 1 : 0, pixels ? y1 - y0 + 1 : 0);
            check(pixels != nullptr && covered > 0 && y1 <= size - 2 && x1 <= size - 2, label);
        }
    }

    // --- arbitrary pixel size: no fixed 16/32 asset any more ----------------
    const unsigned char *close24 =
        nc::loadIconPremultiplied(L"assets", "close", "active", 24, &width, &height);
    check(close24 != nullptr && width == 24 && height == 24, "codicon close 24 resolves exactly");
    if (close24) {
        int x0, y0, x1, y1, covered;
        alphaBounds(close24, width, height, 4, 3, &x0, &y0, &x1, &y1, &covered);
        std::printf("     close24 bbox=%d,%d..%d,%d ink=%dx%d covered=%d\n", x0, y0, x1, y1,
                    x1 - x0 + 1, y1 - y0 + 1, covered);
        check(x1 - x0 + 1 >= 14 && y1 - y0 + 1 >= 14, "24 px glyph scales as a vector");
    }

    // --- Seti file icon: colour comes from vs-seti-icon-theme.json ----------
    const unsigned char *cpp16 =
        nc::loadIconPremultiplied(L"assets", "seti-_cpp", "normal", 16, &width, &height);
    check(cpp16 != nullptr && width == 16 && height == 16, "seti _cpp 16 resolves");
    if (cpp16) {
        int x0, y0, x1, y1, covered;
        alphaBounds(cpp16, width, height, 4, 3, &x0, &y0, &x1, &y1, &covered);
        std::printf("     seti _cpp16 bbox=%d,%d..%d,%d ink=%dx%d covered=%d\n", x0, y0, x1, y1,
                    x1 - x0 + 1, y1 - y0 + 1, covered);
        // _cpp is #519aba in vs-seti-icon-theme.json; premultiplied BGRA at alpha 255.
        bool tinted = false;
        for (int i = 0; i < width * height; ++i) {
            if (cpp16[i * 4 + 3] == 255) {
                tinted = cpp16[i * 4 + 0] == 0xBA && cpp16[i * 4 + 1] == 0x9A &&
                         cpp16[i * 4 + 2] == 0x51;
                break;
            }
        }
        check(tinted, "seti colour is the theme's fontColor (#519ABA)");
        check(covered > 80 && x0 >= 0 && x1 <= 15, "seti glyph fits the 16 px row");
    }
    check(nc::loadIconPremultiplied(L"assets", "no-such-icon", "normal", 16, &width, &height) ==
              nullptr,
          "unknown icon name returns null");

    // --- Scintilla RGBA buffer (straight, not premultiplied) ----------------
    int scaledWidth = 0, scaledHeight = 0;
    const unsigned char *rgba =
        nc::loadAssetRgba(L"assets", "chevron-down", "normal", 16, &scaledWidth, &scaledHeight);
    check(rgba != nullptr && scaledWidth == 16 && scaledHeight == 16, "RGBA marker buffer loads");
    if (rgba) {
        bool straight = false;
        for (int i = 0; i < scaledWidth * scaledHeight; ++i) {
            if (rgba[i * 4 + 3] > 8) {
                straight = rgba[i * 4 + 0] == 133 && rgba[i * 4 + 1] == 133 &&
                           rgba[i * 4 + 2] == 133;
                break;
            }
        }
        check(straight, "RGBA pixels are straight (not premultiplied) for Scintilla");
    }

    // --- welcome-page size: exactly 20 px, not a 16 px bitmap stretched ------
    const unsigned char *welcome =
        nc::loadIconPremultiplied(L"assets", "file-add", "normal", 20, &width, &height);
    check(welcome != nullptr && width == 20 && height == 20,
          "welcome icon rasterises at the requested 20 px");

    // --- empty-editor logo: assets/svg/logo.svg at letterpress's colour -----
    int logoWidth = 0, logoHeight = 0;
    const unsigned char *logo = nc::loadMonochromeSvgPremultiplied(
        L"assets", "\\svg\\logo.svg", 260, nc::Rgba{0, 0, 0, 255}, 0.30f, &logoWidth,
        &logoHeight);
    check(logo != nullptr && logoWidth == 260 && logoHeight == 260,
          "logo.svg rasterises to a 260 px bitmap");
    if (logo) {
        int x0, y0, x1, y1, covered;
        alphaBounds(logo, logoWidth, logoHeight, 4, 3, &x0, &y0, &x1, &y1, &covered);
        int maxAlpha = 0;
        int solidAlpha = 0;
        bool black = true;
        for (int i = 0; i < logoWidth * logoHeight; ++i) {
            const int a = logo[i * 4 + 3];
            if (a > maxAlpha) maxAlpha = a;
            if (a >= 70) ++solidAlpha;
            if (a > 0 && logo[i * 4 + 0] + logo[i * 4 + 1] + logo[i * 4 + 2] != 0) black = false;
        }
        std::printf("     logo bbox=%d,%d..%d,%d covered=%d maxAlpha=%d solid=%d\n", x0, y0, x1,
                    y1, covered, maxAlpha, solidAlpha);
        check(covered > 10000 && x0 >= 0 && y0 >= 0 && x1 <= 259 && y1 <= 259,
              "logo fills the square without touching the box edge");
        check(black, "logo is recoloured black (old letterpress colour)");
        check(maxAlpha >= 70 && maxAlpha <= 90 && solidAlpha > 5000,
              "logo solid fill is black at 30% opacity (~77 alpha)");
    }

    // --- GDI blend path used by the dialog, toast and suggestion list ------
    HDC dc = CreateCompatibleDC(nullptr);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = 16;
    bi.bmiHeader.biHeight = -16;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(dc, bmp);
    std::memset(bits, 0, 16 * 16 * 4);
    RECT box{0, 0, 16, 16};
    const bool drew = nc::drawCodiconGlyph(dc, L"assets", 0xEA76, 16, 96,
                                           nc::Rgba{255, 255, 255, 255}, box);
    nc::drawAssetIcon(dc, L"assets", "replace", "red", box, 16, 96);
    int nonZero = 0;
    const unsigned char *p = static_cast<const unsigned char *>(bits);
    for (int i = 0; i < 16 * 16; ++i) {
        if (p[i * 4 + 0] + p[i * 4 + 1] + p[i * 4 + 2] > 8) ++nonZero;
    }
    std::printf("     gdi draw glyph=%d pixels=%d\n", drew ? 1 : 0, nonZero);
    check(drew && nonZero > 60, "drawCodiconGlyph/drawAssetIcon paint into a GDI DC");
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);

    std::printf("%s\n", failures == 0 ? "ALL ICON CHECKS PASSED" : "ICON CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}
