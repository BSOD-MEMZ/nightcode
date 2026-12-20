// NightCode - read-only image viewer.
//
// Decodes PNG/JPEG/GIF/BMP/ICO/TIFF/WebP through WIC and paints the frame in a
// child window over the editor area. Supports fit/actual size, wheel zoom
// (Ctrl+wheel or +/-), drag panning and a transparency checkerboard.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

#include "theme.hpp"
#include "touchwin.hpp"

namespace nc {

class ImageViewer {
public:
    ~ImageViewer();

    bool create(HWND owner);
    void setTheme(const Theme &theme);
    void setDpi(int dpi);
    void setFile(const std::wstring &path);
    void clear();
    void show();
    void hide();
    bool visible() const;
    void reposition(const RECT &rect);
    HWND hwnd() const { return window_; }

    int imageWidth() const { return width_; }
    int imageHeight() const { return height_; }
    bool hasImage() const { return bitmap_ != nullptr; }

    // Probe hooks for --touch-panels-check; safe without a digitizer.
    double zoomForTest() const { return zoom_; }
    POINT panForTest() const { return POINT{panX_, panY_}; }
    void dispatchTouchForTest(const TouchPoint *points, size_t count, long long nowMs);

private:
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);
    void ensureFonts();
    void destroyFonts();
    int S(int value) const { return MulDiv(value, dpi_, 96); }
    void releaseImage();
    void releaseChecker();
    void paint(HDC dc);
    void zoomAt(double factor);
    void zoomAtPoint(double factor, int x, int y);
    void touchEvent(const TouchEvent &event);
    void touchPan(int dx, int dy);
    void touchZoom(int steps, int x, int y);
    double fitZoom(const RECT &client) const;
    RECT imageRect(const RECT &client) const;
    void clampPan(const RECT &client);

    HWND owner_ = nullptr;
    HWND window_ = nullptr;
    Theme theme_{};
    int dpi_ = 96;
    HFONT uiFont_ = nullptr;

    std::wstring path_;
    int width_ = 0;
    int height_ = 0;
    HBITMAP bitmap_ = nullptr;
    HDC imageDC_ = nullptr;
    HGDIOBJ oldBitmap_ = nullptr;

    double zoom_ = 1.0;
    bool fit_ = true;
    TouchWindow touch_;
    int panX_ = 0;
    int panY_ = 0;
    bool dragging_ = false;
    POINT dragStart_{};
    int dragPanX_ = 0;
    int dragPanY_ = 0;
    bool failed_ = false;
    HBRUSH checker_ = nullptr;
};

}  // namespace nc
