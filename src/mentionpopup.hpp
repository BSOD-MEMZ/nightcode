// NightCode - workspace file mention picker for the KanadeAI composer.
//
// A non-activating popup under the caret: the composer keeps focus, so typing
// continues to filter while Up/Down/Enter are forwarded by ChatPanel's edit
// subclass. It lists workspace-relative paths, like VS Code's @ file picker.
#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "theme.hpp"

namespace nc {

class MentionPopup {
public:
    bool create(HWND owner, const Theme &theme);
    void setTheme(const Theme &theme);
    void setDpi(int dpi);
    void show(std::vector<std::wstring> items, int screenX, int screenY, int width);
    void updateItems(std::vector<std::wstring> items);
    void hide();
    bool visible() const;
    HWND hwnd() const { return window_; }

    void moveSelection(int delta);
    bool acceptSelected();
    int itemCount() const { return static_cast<int>(items_.size()); }
    void setAcceptHandler(std::function<void(const std::wstring &)> handler) {
        acceptHandler_ = std::move(handler);
    }

private:
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);

    int S(int value) const { return MulDiv(value, dpi_, 96); }
    int rowHeight() const { return S(22); }
    int visibleRows() const;
    void layout();
    void paint(HDC dc);
    int rowAt(int y) const;

    HWND owner_ = nullptr;
    HWND window_ = nullptr;
    Theme theme_{};
    std::vector<std::wstring> items_;
    int selection_ = 0;
    int scroll_ = 0;
    int dpi_ = 96;
    int hover_ = -1;
    int width_ = 0;
    HFONT font_ = nullptr;
    HFONT smallFont_ = nullptr;
    std::function<void(const std::wstring &)> acceptHandler_;
};

}  // namespace nc
