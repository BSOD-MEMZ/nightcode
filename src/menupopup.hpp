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

// Non-modal inspection used by --menu-check. A popup cannot be screenshotted
// reliably (it is a captured, topmost popup), so its font, measured width and
// row hit test are reported as state instead.
struct MenuProbe {
    int fontHeight = 0;      // the pixel height actually selected into the DC
    bool fontIsTrueType = false;
    int width = 0;
    int height = 0;
    int firstRowHeight = 0;
    // hitTest() for a point: -1 = no row, otherwise the row index.
    int rowInsideMenu = -1;   // a point over the first item
    int rowAboveMenu = -1;    // y inside a row but x left of the menu
    int rowPastRight = -1;    // y inside a row but x right of the menu
};
MenuProbe probeMenuPopup(const MenuItem *items, int count, const Theme &theme);

}  // namespace nc
