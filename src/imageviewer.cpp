// NightCode - image viewer implementation (WIC decode + GDI AlphaBlend).
#include "imageviewer.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <wincodec.h>

#include "i18n.hpp"

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NC_ImageViewer";

COLORREF toColor(Rgba c) { return RGB(c.r, c.g, c.b); }

TouchConfig touchConfigFor(const Theme &theme, int dpi) {
    TouchConfig config;
    config.holdDelayMs = theme.touchHoldDelay;
    config.tapSlop = MulDiv(theme.touchTapSlop, dpi > 0 ? dpi : 96, 96);
    config.tapCountWindowMs = theme.touchTapCountWindow;
    config.pinchStepPercent = theme.touchPinchStepPercent;
    return config;
}

}  // namespace

ImageViewer::~ImageViewer() {
    releaseImage();
    releaseChecker();
    destroyFonts();
}

bool ImageViewer::create(HWND owner) {
    owner_ = owner;
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &ImageViewer::wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        if (!RegisterClassExW(&wc)) return false;
        registered = true;
    }
    window_ = CreateWindowExW(0, kClassName, L"", WS_CHILD | WS_TABSTOP, 0, 0, 100, 100,
                              owner, nullptr, GetModuleHandleW(nullptr), this);
    if (!window_) return false;
    TouchCallbacks touchCallbacks;
    touchCallbacks.pan = [this](int dx, int dy) { touchPan(dx, dy); };
    touchCallbacks.event = [this](const TouchEvent &event) { touchEvent(event); };
    touchCallbacks.zoom = [this](int steps, int x, int y) { touchZoom(steps, x, y); };
    touch_.attach(window_, std::move(touchCallbacks), touchConfigFor(theme_, dpi_));
    ensureFonts();
    return true;
}

void ImageViewer::setTheme(const Theme &theme) {
    theme_ = theme;
    touch_.setConfig(touchConfigFor(theme_, dpi_));
    releaseChecker();
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void ImageViewer::setDpi(int dpi) {
    dpi_ = dpi > 0 ? dpi : 96;
    touch_.setConfig(touchConfigFor(theme_, dpi_));
    destroyFonts();
    ensureFonts();
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void ImageViewer::ensureFonts() {
    if (uiFont_) return;
    const std::wstring family(theme_.uiFont.begin(), theme_.uiFont.end());
    uiFont_ = CreateFontW(-MulDiv(theme_.statusBarFontSizePx, dpi_, 72), 0, 0, 0, FW_NORMAL,
                          FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                          CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                          family.c_str());
}

void ImageViewer::destroyFonts() {
    if (uiFont_) DeleteObject(uiFont_);
    uiFont_ = nullptr;
}

void ImageViewer::releaseImage() {
    if (imageDC_) {
        if (oldBitmap_) SelectObject(imageDC_, oldBitmap_);
        DeleteDC(imageDC_);
        imageDC_ = nullptr;
        oldBitmap_ = nullptr;
    }
    if (bitmap_) {
        DeleteObject(bitmap_);
        bitmap_ = nullptr;
    }
    width_ = 0;
    height_ = 0;
}

void ImageViewer::releaseChecker() {
    if (checker_) DeleteObject(checker_);
    checker_ = nullptr;
}

void ImageViewer::clear() {
    releaseImage();
    path_.clear();
    failed_ = false;
    fit_ = true;
    zoom_ = 1.0;
    panX_ = panY_ = 0;
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void ImageViewer::setFile(const std::wstring &path) {
    if (path == path_ && (bitmap_ || failed_)) return;
    clear();
    path_ = path;

    IWICImagingFactory *factory = nullptr;
    IWICBitmapDecoder *decoder = nullptr;
    IWICBitmapFrameDecode *frame = nullptr;
    IWICFormatConverter *converter = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr)) {
        hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                WICDecodeMetadataCacheOnLoad, &decoder);
    }
    if (SUCCEEDED(hr)) hr = decoder->GetFrame(0, &frame);
    UINT width = 0, height = 0;
    if (SUCCEEDED(hr)) hr = frame->GetSize(&width, &height);
    if (SUCCEEDED(hr) && width > 0 && height > 0) {
        hr = factory->CreateFormatConverter(&converter);
        if (SUCCEEDED(hr)) {
            hr = converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA,
                                       WICBitmapDitherTypeNone, nullptr, 0.0,
                                       WICBitmapPaletteTypeCustom);
        }
    }
    if (SUCCEEDED(hr) && width > 0 && height > 0) {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = static_cast<LONG>(width);
        info.bmiHeader.biHeight = -static_cast<LONG>(height);
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void *bits = nullptr;
        bitmap_ = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bitmap_ || !bits) {
            hr = E_OUTOFMEMORY;
        } else {
            const UINT stride = width * 4;
            hr = converter->CopyPixels(nullptr, stride, stride * height,
                                       static_cast<BYTE *>(bits));
            if (SUCCEEDED(hr)) {
                imageDC_ = CreateCompatibleDC(nullptr);
                if (imageDC_) {
                    oldBitmap_ = SelectObject(imageDC_, bitmap_);
                    width_ = static_cast<int>(width);
                    height_ = static_cast<int>(height);
                }
            }
        }
    }
    failed_ = FAILED(hr) || !imageDC_;
    if (failed_) releaseImage();

    if (converter) converter->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (factory) factory->Release();
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void ImageViewer::show() {
    if (window_) ShowWindow(window_, SW_SHOW);
}

void ImageViewer::hide() {
    if (window_) ShowWindow(window_, SW_HIDE);
}

bool ImageViewer::visible() const { return window_ && IsWindowVisible(window_); }

void ImageViewer::reposition(const RECT &rect) {
    if (!window_) return;
    SetWindowPos(window_, HWND_TOP, rect.left, rect.top, rect.right - rect.left,
                 rect.bottom - rect.top, SWP_NOACTIVATE);
    InvalidateRect(window_, nullptr, TRUE);
}

double ImageViewer::fitZoom(const RECT &client) const {
    if (width_ <= 0 || height_ <= 0) return 1.0;
    const double availableW =
        std::max(1, static_cast<int>(client.right - client.left) - S(40));
    const double availableH =
        std::max(1, static_cast<int>(client.bottom - client.top) - S(40));
    return std::min({1.0, availableW / width_, availableH / height_});
}

RECT ImageViewer::imageRect(const RECT &client) const {
    const double scale = fit_ ? fitZoom(client) : zoom_;
    const int drawW = std::max(1, static_cast<int>(std::lround(width_ * scale)));
    const int drawH = std::max(1, static_cast<int>(std::lround(height_ * scale)));
    const int x = (client.right - client.left - drawW) / 2 + panX_;
    const int y = (client.bottom - client.top - drawH) / 2 + panY_;
    return RECT{x, y, x + drawW, y + drawH};
}

void ImageViewer::clampPan(const RECT &client) {
    const double scale = fit_ ? fitZoom(client) : zoom_;
    const int drawW = static_cast<int>(std::lround(width_ * scale));
    const int drawH = static_cast<int>(std::lround(height_ * scale));
    const int maxX =
        std::max(0, (drawW - static_cast<int>(client.right - client.left)) / 2 + S(40));
    const int maxY =
        std::max(0, (drawH - static_cast<int>(client.bottom - client.top)) / 2 + S(40));
    panX_ = std::clamp(panX_, -maxX, maxX);
    panY_ = std::clamp(panY_, -maxY, maxY);
}

void ImageViewer::zoomAt(double factor) {
    RECT client{};
    GetClientRect(window_, &client);
    const double current = fit_ ? fitZoom(client) : zoom_;
    fit_ = false;
    zoom_ = std::clamp(current * factor, 0.05, 16.0);
    clampPan(client);
    InvalidateRect(window_, nullptr, TRUE);
}

// Zoom while keeping the image point under (x, y) fixed. The touch pinch
// passes the gesture midpoint; wheel and keyboard zoom still use the centre.
void ImageViewer::zoomAtPoint(double factor, int x, int y) {
    if (!window_) return;
    RECT client{};
    GetClientRect(window_, &client);
    const double current = fit_ ? fitZoom(client) : zoom_;
    const double target = std::clamp(current * factor, 0.05, 16.0);
    const double scale = current > 0 ? current : 1.0;
    const RECT box = imageRect(client);
    const double u = (x - box.left) / scale;
    const double v = (y - box.top) / scale;
    const int newW = std::max(1, static_cast<int>(std::lround(width_ * target)));
    const int newH = std::max(1, static_cast<int>(std::lround(height_ * target)));
    const double newLeft = x - u * target;
    const double newTop = y - v * target;
    fit_ = false;
    zoom_ = target;
    panX_ = static_cast<int>(
        std::lround(newLeft - (client.right - client.left - newW) / 2.0));
    panY_ = static_cast<int>(
        std::lround(newTop - (client.bottom - client.top - newH) / 2.0));
    clampPan(client);
    InvalidateRect(window_, nullptr, TRUE);
}

void ImageViewer::dispatchTouchForTest(const TouchPoint *points, size_t count, long long nowMs) {
    touch_.dispatch(points, count, nowMs);
}

void ImageViewer::touchEvent(const TouchEvent &event) {
    if (event.type == TouchEventType::Tap && window_) SetFocus(window_);
    // Hold/context is a no-op in the image viewer.
}

void ImageViewer::touchPan(int dx, int dy) {
    if ((dx == 0 && dy == 0) || !window_) return;
    panX_ += dx;
    panY_ += dy;
    RECT client{};
    GetClientRect(window_, &client);
    clampPan(client);
    InvalidateRect(window_, nullptr, TRUE);
}

void ImageViewer::touchZoom(int steps, int x, int y) {
    if (steps == 0) return;
    zoomAtPoint(std::pow(1.25, static_cast<double>(steps)), x, y);
}

void ImageViewer::paint(HDC dc) {
    RECT client{};
    GetClientRect(window_, &client);
    if (!checker_) {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = 16;
        info.bmiHeader.biHeight = -16;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void *bits = nullptr;
        HBITMAP tile = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (tile && bits) {
            const COLORREF a = toColor(theme_.editorBackground);
            const COLORREF b = RGB(std::min(255, static_cast<int>(GetRValue(a)) + 7),
                                   std::min(255, static_cast<int>(GetGValue(a)) + 7),
                                   std::min(255, static_cast<int>(GetBValue(a)) + 8));
            auto *pixels = static_cast<uint32_t *>(bits);
            for (int y = 0; y < 16; ++y) {
                for (int x = 0; x < 16; ++x) {
                    const bool light = ((x / 8) + (y / 8)) % 2 == 0;
                    const COLORREF c = light ? b : a;
                    pixels[y * 16 + x] =
                        (static_cast<uint32_t>(GetRValue(c)) << 16) |
                        (static_cast<uint32_t>(GetGValue(c)) << 8) | GetBValue(c);
                }
            }
            checker_ = CreatePatternBrush(tile);
        }
        if (tile) DeleteObject(tile);
    }
    HBRUSH background = checker_ ? checker_ : CreateSolidBrush(toColor(theme_.editorBackground));
    FillRect(dc, &client, background);
    if (background != checker_) DeleteObject(background);

    if (!bitmap_ || width_ <= 0 || height_ <= 0) {
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, toColor(theme_.descriptionForeground));
        HGDIOBJ oldFont = SelectObject(dc, uiFont_);
        RECT center{0, 0, client.right, client.bottom};
        DrawTextW(dc, T(failed_ ? Str::ImageLoadFailed : Str::NoImage), -1, &center,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, oldFont);
        return;
    }

    const RECT target = imageRect(client);
    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;
    AlphaBlend(dc, target.left, target.top, target.right - target.left,
               target.bottom - target.top, imageDC_, 0, 0, width_, height_, blend);

    const double scale = fit_ ? fitZoom(client) : zoom_;
    wchar_t info[128];
    swprintf_s(info, L"%d × %d   %.0f%%", width_, height_, scale * 100.0);
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(dc, uiFont_);
    SIZE extent{};
    GetTextExtentPoint32W(dc, info, static_cast<int>(wcslen(info)), &extent);
    RECT label{client.right - extent.cx - S(24), client.bottom - extent.cy - S(20),
               client.right - S(8), client.bottom - S(4)};
    HBRUSH labelBackground = CreateSolidBrush(toColor(theme_.widgetBackground));
    FillRect(dc, &label, labelBackground);
    DeleteObject(labelBackground);
    SetTextColor(dc, toColor(theme_.descriptionForeground));
    DrawTextW(dc, info, -1, &label, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, oldFont);
}

LRESULT CALLBACK ImageViewer::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ImageViewer *self = nullptr;
    if (msg == WM_NCCREATE) {
        auto *create = reinterpret_cast<CREATESTRUCTW *>(lParam);
        self = static_cast<ImageViewer *>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->window_ = hwnd;
    } else {
        self = reinterpret_cast<ImageViewer *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

LRESULT ImageViewer::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (isTouchMouseMessage(msg) && isTouchPromotedMouseInput()) return 0;
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(window_, &ps);
            if (dc) paint(dc);
            EndPaint(window_, &ps);
            return 0;
        }
        case WM_SIZE:
            InvalidateRect(window_, nullptr, TRUE);
            return 0;
        case WM_TOUCH:
            touch_.handleTouchMessage(wParam, lParam);
            return 0;
        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
        case WM_POINTERCAPTURECHANGED:
            touch_.handlePointerMessage(msg, wParam, lParam);
            return 0;
        case WM_TIMER:
            if (wParam == kTouchInertiaTimerId) {
                touch_.tickInertia(static_cast<long long>(GetTickCount64()));
                return 0;
            }
            break;
        case WM_MOUSEWHEEL: {
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (GetKeyState(VK_CONTROL) & 0x8000) {
                zoomAt(delta > 0 ? 1.15 : 1.0 / 1.15);
            } else {
                RECT client{};
                GetClientRect(window_, &client);
                panY_ += delta / WHEEL_DELTA * S(40);
                clampPan(client);
                InvalidateRect(window_, nullptr, TRUE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN:
            SetFocus(window_);
            dragging_ = true;
            dragStart_ = POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            dragPanX_ = panX_;
            dragPanY_ = panY_;
            SetCapture(window_);
            SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
            return 0;
        case WM_MOUSEMOVE:
            if (!dragging_) return 0;
            panX_ = dragPanX_ + GET_X_LPARAM(lParam) - dragStart_.x;
            panY_ = dragPanY_ + GET_Y_LPARAM(lParam) - dragStart_.y;
            {
                RECT client{};
                GetClientRect(window_, &client);
                clampPan(client);
            }
            InvalidateRect(window_, nullptr, TRUE);
            return 0;
        case WM_LBUTTONUP:
            if (dragging_) {
                dragging_ = false;
                ReleaseCapture();
            }
            return 0;
        case WM_KEYDOWN:
            switch (wParam) {
                case VK_ADD:
                case VK_OEM_PLUS: zoomAt(1.25); return 0;
                case VK_SUBTRACT:
                case VK_OEM_MINUS: zoomAt(1.0 / 1.25); return 0;
                case '0':
                    fit_ = true;
                    panX_ = panY_ = 0;
                    InvalidateRect(window_, nullptr, TRUE);
                    return 0;
                case '1':
                    fit_ = false;
                    zoom_ = 1.0;
                    panX_ = panY_ = 0;
                    InvalidateRect(window_, nullptr, TRUE);
                    return 0;
                default: break;
            }
            break;
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS | DLGC_WANTCHARS;
        case WM_DESTROY:
            touch_.detach();
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window_, msg, wParam, lParam);
}

}  // namespace nc
