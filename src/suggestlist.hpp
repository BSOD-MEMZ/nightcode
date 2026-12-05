// NightCode - VS Code suggest-widget rendering for Scintilla's autocomplete popup.
//
// Scintilla's autocompletion list is a WS_POPUP window of class "ListBoxX" whose
// child is an owner-draw listbox. Out of the box it draws a 3D window edge (the
// light band the user sees along the top) and one plain text column. VS Code's
// widget instead has a 1 px `editorSuggestWidget.border` frame, a 16 px kind
// icon, the label with a bold match highlight, and the item's `detail` in a
// dimmed right-hand column (suggest.css:36-43, :103-110, :186-210, :312-325).
//
// Rather than reimplement filtering, key handling and insertion (Scintilla does
// those well), this module subclasses the popup Scintilla just created and
// replaces its frame and item painting. The list order is the order the caller
// passed to SCI_AUTOCSHOW, so WM_DRAWITEM's itemID indexes `items` directly.
#pragma once

#include <windows.h>

#include <string>
#include <vector>

#include "theme.hpp"

namespace nc {

// One suggest row. `kind` is the LSP CompletionItemKind (1..25); 0 means a plain
// word, which VS Code renders with the `symbol-text` icon. `iconName` is an
// asset base name (e.g. "seti-_html") that wins over the kind icon when set.
struct SuggestItem {
    std::string label;
    std::string detail;
    int kind = 0;
    std::string iconName;
};

// Theme values and metrics the renderer needs. Filled by the shell so this
// module does not reach into main.cpp's globals.
struct SuggestStyle {
    Rgba background{37, 37, 38, 255};          // editorSuggestWidget.background
    Rgba border{69, 69, 69, 255};              // editorSuggestWidget.border
    Rgba foreground{212, 212, 212, 255};       // editorSuggestWidget.foreground
    Rgba selectedBackground{4, 57, 94, 255};   // editorSuggestWidget.selectedBackground
    Rgba selectedForeground{255, 255, 255, 255};
    Rgba selectedIconForeground{0, 0, 0, 0};   // alpha 0 = keep the kind colour
    Rgba highlight{42, 170, 255, 255};         // editorSuggestWidget.highlightForeground
    Rgba focusHighlight{42, 170, 255, 255};    // ...focusHighlightForeground
    Rgba focusOutline{0, 0, 0, 0};             // list.focusOutline, used in high contrast
    // symbolIcon.*: the kind colours (symbolIcons.ts). Kinds whose registry entry
    // is `foreground` use symbolForeground.
    Rgba symbolForeground{204, 204, 204, 255};
    Rgba symbolMethod{177, 128, 215, 255};     // #B180D7
    Rgba symbolField{117, 190, 255, 255};      // #75BEFF
    Rgba symbolClass{238, 157, 40, 255};       // #EE9D28
    // The themed scrollbar that replaces the list's native WS_VSCROLL.
    // scrollbarSlider.* is translucent in VS Code and is blended over the widget
    // background before GDI sees it.
    Rgba scrollbarSlider{121, 121, 121, 102};        // scrollbarSlider.background
    Rgba scrollbarSliderHover{121, 121, 121, 170};   // scrollbarSlider.hoverBackground
    Rgba scrollbarSliderActive{191, 191, 191, 102};  // scrollbarSlider.activeBackground
    int scrollbarWidth = 10;      // workbench list scrollbar (listScrollbarWidth)
    int scrollbarMinSliderSize = 20;  // scrollbar.ts MINIMUM_SLIDER_SIZE
    std::string fontFamily = "Consolas";
    int fontSizePx = 14;
    int dpi = 96;
    int borderWidth = 1;   // 1, or 2 for a high-contrast theme (suggest.css:33-38)
    int width = 430;       // suggestWidget.ts getLayoutInfo defaultSize width
    int maxRows = 12;      // suggestWidget.ts defaultSize height / itemHeight
    int iconSize = 16;     // suggest.css .icon / .codicon 16 px
    int iconGap = 4;       // suggest.css .suggest-icon margin-right: 4px
    int paddingLeft = 2;   // suggest.css .contents padding-left: 2px
    int paddingRight = 10; // suggest.css .monaco-list-row padding-right: 10px
    int detailGap = 15;    // suggest.css .details-label margin-left: 1.1em
    int detailFontPercent = 85;  // suggest.css .details-label font-size: 85%
    std::wstring assetDir;
};

// Applies the suggest-widget look to the popup Scintilla created for `editor`.
// Call it immediately after SCI_AUTOCSHOW. `items` must match the list string
// in order; `typedPrefix` is the text Scintilla matched against (its
// `lengthEntered` characters), highlighted at the start of each label.
void styleSuggestPopup(HWND editor, const std::vector<SuggestItem> &items,
                       const std::string &typedPrefix, const SuggestStyle &style);

// Drops the remembered popup. Called when the list is cancelled or the editor
// that owned it goes away; the subclass is also removed on WM_NCDESTROY.
void forgetSuggestPopup(HWND editor);

// Repaints the open popup after a theme/DPI change (no-op when none is open).
void refreshSuggestPopup();

// Diagnostics for --tag-check: what the renderer did for the last popup. The
// state (not a screenshot) proves the subclass installed, the 3D edge was
// stripped, and rows were painted.
struct SuggestPopupStats {
    bool attached = false;
    int borderWidth = 0;
    int rows = 0;
    int draws = 0;
    // How many WM_DRAWITEM messages the subclass received, how many were rejected
    // before painting (itemID == -1, or past `items`), and how many found no
    // usable DC. The blank list shipped because `draws` incremented before the
    // failure, so it read as "the rows painted" while nothing reached the screen.
    int drawMessages = 0;
    int drawSkipped = 0;
    int drawFailed = 0;
    // True when the popup still has the default WS_THICKFRAME sizing frame (the
    // source of the light 3D band). SC_AUTOCOMPLETE_FIXED_SIZE must make this false.
    bool thickFrame = false;
    // How many WM_NCPAINT passes the themed frame ran, and whether any of them
    // filled the client area. A true here is the bug that blanked every row.
    int framePaints = 0;
    bool clientCovered = false;
    // The popup is composited (WS_EX_COMPOSITED) and clips its child
    // (WS_CLIPCHILDREN) so the scrollbar strip is the popup's own pixels and the
    // per-keystroke re-style does not flash.
    bool composited = false;
    bool clipChildren = false;
    // Width of the themed scrollbar the popup paints (0 when it is disabled).
    int scrollbarWidth = 0;
};
SuggestPopupStats suggestPopupStats();

// The list window currently styled, or null. Used by --suggest-shot to capture
// the widget with PrintWindow (the rows are GDI, so this is not the DirectWrite
// black-frame artefact that PrintWindow has on the editor).
HWND suggestPopupWindow();

// --suggest-shot support: the row area of the open list, and a render of it into
// an arbitrary DC (the same drawItem path the window uses). Capturing through
// PrintWindow does not work for an owner-draw listbox, so the probe draws the
// rows itself and writes that bitmap.
bool suggestListMetrics(int *width, int *height);
void renderSuggestToDc(HDC dc, int width, int height);

}  // namespace nc
