#include "icons.hpp"

#include <objbase.h>
#include <wincodec.h>

#include <map>
#include <string>
#include <vector>

namespace nc {
namespace {

IWICImagingFactory *g_wic = nullptr;
std::map<std::string, HBITMAP> g_cache;

struct RgbaImage {
    std::vector<unsigned char> pixels;
    int width = 0;
    int height = 0;
};
std::map<std::string, RgbaImage> g_rgbaCache;

std::wstring toWideText(const std::string &text) {
    if (text.empty()) return std::wstring();
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                           nullptr, 0);
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
}

bool ensureWic() {
    if (g_wic) return true;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                     IID_PPV_ARGS(&g_wic));
    return g_wic != nullptr;
}

std::wstring assetPath(const std::wstring &assetDir, const std::string &name,
                       const std::string &variant, int size) {
    return assetDir + L"\\icons\\" + toWideText(name) + L"-" + toWideText(variant) + L"-" +
           std::to_wstring(size) + L".png";
}

HBITMAP loadIcon(const std::wstring &assetDir, const std::string &name,
                 const std::string &variant, int size) {
    const std::string key = name + "-" + variant + "-" + std::to_string(size);
    auto found = g_cache.find(key);
    if (found != g_cache.end()) return found->second;
    if (!ensureWic()) {
        g_cache[key] = nullptr;
        return nullptr;
    }

    const std::wstring path = assetPath(assetDir, name, variant, size);
    HBITMAP bitmap = nullptr;
    IWICBitmapDecoder *decoder = nullptr;
    if (SUCCEEDED(g_wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                   WICDecodeMetadataCacheOnDemand, &decoder))) {
        IWICBitmapFrameDecode *frame = nullptr;
        decoder->GetFrame(0, &frame);
        IWICFormatConverter *converter = nullptr;
        if (frame && SUCCEEDED(g_wic->CreateFormatConverter(&converter))) {
            if (SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA,
                                                WICBitmapDitherTypeNone, nullptr, 0.0,
                                                WICBitmapPaletteTypeCustom))) {
                BITMAPINFO info{};
                info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                info.bmiHeader.biWidth = size;
                info.bmiHeader.biHeight = -size;
                info.bmiHeader.biPlanes = 1;
                info.bmiHeader.biBitCount = 32;
                info.bmiHeader.biCompression = BI_RGB;
                void *bits = nullptr;
                bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
                if (bitmap && bits) {
                    const UINT stride = static_cast<UINT>(size) * 4;
                    if (FAILED(converter->CopyPixels(nullptr, stride, stride * size,
                                                     static_cast<BYTE *>(bits)))) {
                        DeleteObject(bitmap);
                        bitmap = nullptr;
                    }
                }
            }
            converter->Release();
        }
        if (frame) frame->Release();
        decoder->Release();
    }
    g_cache[key] = bitmap;
    return bitmap;
}

}  // namespace

void drawAssetIcon(HDC dc, const std::wstring &assetDir, const char *name, const char *variant,
                   const RECT &box, int sizePx, int dpi) {
    if (dpi <= 0) dpi = 96;
    const int size = MulDiv(sizePx, dpi, 96);
    const int preferred = size >= 24 ? 32 : 16;
    HBITMAP bitmap = loadIcon(assetDir, name, variant, preferred);
    if (!bitmap) return;

    HDC source = CreateCompatibleDC(dc);
    if (!source) return;
    HGDIOBJ previous = SelectObject(source, bitmap);
    const int x = box.left + ((box.right - box.left) - size) / 2;
    const int y = box.top + ((box.bottom - box.top) - size) / 2;
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    AlphaBlend(dc, x, y, size, size, source, 0, 0, preferred, preferred, blend);
    SelectObject(source, previous);
    DeleteDC(source);
}

namespace {

bool g_codiconRegistered = false;
std::map<int, HFONT> g_codiconFonts;

HFONT codiconFont(int pixelSize) {
    auto found = g_codiconFonts.find(pixelSize);
    if (found != g_codiconFonts.end()) return found->second;
    HFONT font = CreateFontW(-pixelSize, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"codicon");
    g_codiconFonts[pixelSize] = font;
    return font;
}

}  // namespace

bool drawCodiconGlyph(HDC dc, const std::wstring &assetDir, unsigned codepoint, int sizePx,
                      int dpi, Rgba colour, const RECT &box) {
    if (!dc || sizePx <= 0) return false;
    if (!g_codiconRegistered) {
        const std::wstring path = assetDir + L"\\fonts\\codicon.ttf";
        if (AddFontResourceExW(path.c_str(), FR_PRIVATE, nullptr) > 0) {
            g_codiconRegistered = true;
        } else {
            return false;
        }
    }
    if (dpi <= 0) dpi = 96;
    HFONT font = codiconFont(MulDiv(sizePx, dpi, 96));
    if (!font) return false;

    wchar_t glyph[2] = {static_cast<wchar_t>(codepoint), 0};
    HGDIOBJ oldFont = SelectObject(dc, font);
    const int oldMode = SetBkMode(dc, TRANSPARENT);
    const COLORREF oldColour = SetTextColor(dc, RGB(colour.r, colour.g, colour.b));
    SIZE extent{};
    GetTextExtentPoint32W(dc, glyph, 1, &extent);
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    const int x = box.left + ((box.right - box.left) - extent.cx) / 2;
    const int y = box.top + ((box.bottom - box.top) - metrics.tmHeight) / 2;
    TextOutW(dc, x, y, glyph, 1);
    SetTextColor(dc, oldColour);
    SetBkMode(dc, oldMode);
    SelectObject(dc, oldFont);
    return true;
}

const unsigned char *loadAssetRgba(const std::wstring &assetDir, const char *name,
                                   const char *variant, int size, int *width, int *height) {
    if (width) *width = 0;
    if (height) *height = 0;
    if (!name || size <= 0) return nullptr;
    const std::string key = std::string(name) + "-" + (variant ? variant : "normal") + "-" +
                            std::to_string(size);
    auto found = g_rgbaCache.find(key);
    if (found == g_rgbaCache.end()) {
        RgbaImage image;
        if (ensureWic()) {
            const std::wstring path = assetPath(assetDir, name, variant ? variant : "normal", size);
            IWICBitmapDecoder *decoder = nullptr;
            if (SUCCEEDED(g_wic->CreateDecoderFromFilename(
                    path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                    &decoder))) {
                IWICBitmapFrameDecode *frame = nullptr;
                decoder->GetFrame(0, &frame);
                IWICFormatConverter *converter = nullptr;
                if (frame && SUCCEEDED(g_wic->CreateFormatConverter(&converter))) {
                    // Scintilla wants R,G,B,A in that byte order, not premultiplied.
                    if (SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA,
                                                        WICBitmapDitherTypeNone, nullptr, 0.0,
                                                        WICBitmapPaletteTypeCustom))) {
                        UINT w = 0, h = 0;
                        if (SUCCEEDED(converter->GetSize(&w, &h)) && w == static_cast<UINT>(size) &&
                            h == static_cast<UINT>(size)) {
                            image.pixels.resize(static_cast<size_t>(size) * size * 4);
                            if (SUCCEEDED(converter->CopyPixels(nullptr, static_cast<UINT>(size) * 4,
                                                                static_cast<UINT>(image.pixels.size()),
                                                                image.pixels.data()))) {
                                image.width = size;
                                image.height = size;
                            }
                        }
                    }
                    converter->Release();
                }
                if (frame) frame->Release();
                decoder->Release();
            }
        }
        found = g_rgbaCache.emplace(key, std::move(image)).first;
    }
    if (found->second.pixels.empty()) return nullptr;
    if (width) *width = found->second.width;
    if (height) *height = found->second.height;
    return found->second.pixels.data();
}

}  // namespace nc
