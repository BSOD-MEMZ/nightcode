// NightCode - VS Code style modal dialog.
//
// VS Code renders its modal dialogs in the workbench (base/browser/ui/dialog/
// dialog.ts + dialog.css): a 30% black scrim over the whole window and a
// 500 px-minimum rounded box with a 48 px codicon, an 18/22 px message, a
// 13/22 px detail line and right-aligned text buttons. MessageBoxW on Windows
// looks like Windows XP, so the shell uses this widget for every modal prompt.
#pragma once

#include <windows.h>

#include <string>
#include <vector>

#include "theme.hpp"

namespace nc {

enum class DialogIcon { None, Info, Warning, Error };

struct DialogButton {
    std::wstring label;
    int id = 0;
    bool primary = false;
    bool cancel = false;
};

class VcDialog {
public:
    void setTheme(const Theme &theme) { theme_ = theme; }
    void setDpi(int dpi) { dpi_ = dpi > 0 ? dpi : 96; }
    void setAssetDir(std::wstring dir) { assetDir_ = std::move(dir); }

    // Blocks until a button is pressed, Escape (cancelId), or the dialog is
    // closed. Returns the id of the chosen button, or cancelId.
    int showModal(HWND owner, const std::wstring &message, const std::wstring &detail,
                  DialogIcon icon, const std::vector<DialogButton> &buttons, int defaultId,
                  int cancelId);

    bool visible() const { return box_ && IsWindowVisible(box_); }

    // Diagnostics: size of the last painted box and how many pixels differ from
    // its background (0 means the widget painted nothing).
    int boxWidth() const { return width_; }
    int boxHeight() const { return height_; }
    int inkPixels() const { return inkPixels_; }
    // --demo-dialog: close itself after `ms`, so an automated run cannot hang on
    // a modal widget.
    void setAutoCloseMs(int ms) { autoCloseMs_ = ms; }

private:
    static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK scrimProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    LRESULT handle(UINT msg, WPARAM wParam, LPARAM lParam);
    void paint(HDC dc);
    void layout();
    void finish(int id);
    int buttonAt(POINT point) const;

    HWND owner_ = nullptr;
    HWND box_ = nullptr;
    HWND scrim_ = nullptr;
    Theme theme_;
    int dpi_ = 96;
    std::wstring assetDir_;
    std::wstring message_;
    std::wstring detail_;
    DialogIcon icon_ = DialogIcon::None;
    std::vector<DialogButton> buttons_;
    std::vector<RECT> buttonRects_;
    int defaultId_ = 0;
    int cancelId_ = 0;
    int hover_ = -1;
    int pressed_ = -1;
    bool done_ = false;
    int result_ = 0;
    int width_ = 0;
    int height_ = 0;
    int inkPixels_ = 0;
    int autoCloseMs_ = 0;
    RECT iconRect_{};
    RECT messageRect_{};
    RECT detailRect_{};
};

}  // namespace nc
