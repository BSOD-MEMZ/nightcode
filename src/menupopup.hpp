// NightCode - custom-drawn menu popup.
//
// TrackPopupMenu draws a light, system-styled menu that clashes with the dark
// chrome, so the popup is drawn here with the theme colours instead.
#pragma once

#include <windows.h>

#include <string>

#include "theme.hpp"

namespace nc {

struct MenuItem {
    int command;        // 0 = separator
    const wchar_t *label;
    const wchar_t *shortcut;
};

// Shows the popup at screen position (x, y) and blocks until the user picks an
// item, presses Escape, or clicks elsewhere. Returns the chosen command, or 0.
int showMenuPopup(HWND owner, int x, int y, const MenuItem *items, int count,
                  const Theme &theme);

}  // namespace nc
