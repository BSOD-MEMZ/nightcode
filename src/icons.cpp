#include "icons.hpp"

#include <objbase.h>
#include <wincodec.h>

#include <map>
#include <string>

namespace nc {
namespace {

IWICImagingFactory *g_wic = nullptr;
std::map<std::string, HBITMAP> g_cache;

HBITMAP loadIcon(const std::wstring &assetDir, const std::string &name,
                 const std::string &variant, int size) {
    const std::string key = name + "-" + variant + "-" + std::to_string(size);
    auto found = g_cache.find(key);
    if (found != g_cache.end()) return found->second;

    if (!g_wic) {
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                         IID_PPV_ARGS(&g_wic));
        if (!g_wic) {
            g_cache[key] = nullptr;
            return nullptr;
        }
    }

    auto toWide = [](const std::string &text) {
        if (text.empty()) return std::wstring();
        const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                               static_cast<int>(text.size()), nullptr, 0);
        std::wstring wide(static_cast<size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(),
                            length);
        return wide;
    };
    const std::wstring path = assetDir + L"\\icons\\" + toWide(name) + L"-" +
                              toWide(variant) + L"-" + std::to_wstring(size) + L".png";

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

}  // namespace nc
