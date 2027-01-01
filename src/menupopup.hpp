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
    int command;        // 0 = separator (when submenu is null)
    const wchar_t *label;
    const wchar_t *shortcut;
    // A submenu row is drawn with a chevron and opens its items beside the
    // parent row. `command` is ignored for such a row. One level is what VS
    // Code's Manage menu uses, and this popup supports exactly that level.
    const MenuItem *submenu = nullptr;
    int submenuCount = 0;
    // VS Code's toggle/radio actions (the minimap context menu): a checked row
    // draws the codicon check glyph in the icon gutter before the label.
    bool checked = false;
};

// Shows the popup at screen position (x, y) and blocks until the user picks an
// item, presses Escape, or clicks elsewhere. Returns the chosen command, or 0.
// `assetDir` is needed only to rasterise the submenu chevron from codicon.ttf.
int showMenuPopup(HWND owner, int x, int y, const MenuItem *items, int count,
                  const Theme &theme, const std::wstring &assetDir = L"");

// True while a menu popup is running its modal loop. The shell checks this from
// its touch handler so a finger landing outside the menu dismisses it instead of
// clicking the control behind it.
bool menuPopupVisible();

// Asks the active popup (if any) to close on the next loop iteration. Safe to
// call from a touch handler on the UI thread.
void dismissMenuPopup();

// Measures the popup before it is shown, with the owner DPI and the same font
// and layout the modal popup uses. A caller that has to run VS Code's layout2d()
// anchor math (the activity-bar Manage menu) needs the size first.
struct MenuMetrics {
    int width = 0;
    int height = 0;
};
MenuMetrics measureMenuPopup(HWND owner, const MenuItem *items, int count,
                             const Theme &theme, const std::wstring &assetDir = L"");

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
MenuProbe probeMenuPopup(const MenuItem *items, int count, const Theme &theme,
                         const std::wstring &assetDir = L"");

}  // namespace nc
