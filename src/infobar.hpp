// NightCode - VS Code style notification toast (the "infobar" at the bottom
// right of the window).
//
// VS Code shows notifications as toasts stacked in the bottom-right corner
// (workbench/browser/parts/notifications): 450 px max width, 4 px radius, a
// 22 px message row with a 16 px severity codicon, and auto-dismiss after
// 10/12/15 s for info/warning/error. This widget implements the same surface
// without Electron so any shell feature can raise a notification.
#pragma once

#include <windows.h>

#include <string>

#include "theme.hpp"

namespace nc {

enum class InfobarSeverity { Info, Warning, Error };

class Infobar {
public:
    void setTheme(const Theme &theme) { theme_ = theme; }
    void setDpi(int dpi) { dpi_ = dpi > 0 ? dpi : 96; }
    void setAssetDir(std::wstring dir) { assetDir_ = std::move(dir); }

    void show(HWND owner, InfobarSeverity severity, const std::wstring &message);
    void hide();
    void reposition();
    bool visible() const { return window_ && IsWindowVisible(window_); }
    HWND hwnd() const { return window_; }
    // Diagnostics: pixels that differ from the toast background (0 = blank).
    int inkPixels() const { return inkPixels_; }
    int toastWidth() const { return width_; }
    int toastHeight() const { return height_; }

private:
    static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handle(UINT msg, WPARAM wParam, LPARAM lParam);
    void paint(HDC dc);

    HWND owner_ = nullptr;
    HWND window_ = nullptr;
    Theme theme_;
    int dpi_ = 96;
    std::wstring assetDir_;
    std::wstring message_;
    InfobarSeverity severity_ = InfobarSeverity::Info;
    int width_ = 0;
    int height_ = 0;
    int inkPixels_ = 0;
    bool hoverClose_ = false;
    RECT closeRect_{};
};

}  // namespace nc
