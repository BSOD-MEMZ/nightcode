// NightCode - find / replace / go-to-line overlay.
//
// The editor find widget, anchored to the top-right of the editor area like VS
// Code's. It is a child window of the shell (not a top-level popup) so focus
// never leaves the application, and it talks to Scintilla through the target
// search API: SCI_SETTARGETRANGE + SCI_SEARCHINTARGET search the document in
// place, with no buffer copy, which is also how all-match highlighting and the
// match count are produced.
#pragma once

#include <windows.h>

#include <string>
#include <vector>

#include "theme.hpp"

namespace nc {

class FindBar {
public:
    enum class Mode { Find, Replace, Goto };

    FindBar() = default;
    ~FindBar();

    bool create(HWND owner, HWND editor);
    // The active editor changes with the tab; rebinds the search target (and
    // hides the widget if it was open on the previous document).
    void setEditor(HWND editor);
    void setTheme(const Theme &theme);
    void show(Mode mode);
    void hide();
    bool visible() const;
    void toggle(Mode mode);

    // `editorRect` is in screen coordinates (the caller has the editor HWND).
    void reposition(const RECT &editorRect);
    void focusInput();

    // Repeats the last query without showing the bar (F3 / Shift+F3).
    void findAgain(bool forward);
    // Called when the editor's caret/selection or document changed.
    void onEditorUpdate();

    // Pre-fills the query box (used by tests and --demo flags).
    void setQuery(const std::wstring &text);

    HWND hwnd() const { return window_; }

private:
    struct Match {
        long long start = 0;
        long long end = 0;
    };
    struct Geometry {
        RECT query{};
        RECT replace{};
        RECT close{};
        RECT prev{};
        RECT next{};
        RECT regex{};
        RECT word{};
        RECT caseSensitive{};
        RECT count{};
        RECT replaceOne{};
        RECT replaceAll{};
    };

    Geometry geometry() const;

    static LRESULT CALLBACK windowProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK editProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT msg, WPARAM wParam, LPARAM lParam);

    void ensureFonts();
    void destroyFonts();
    void applyLayout();
    void paint(HDC dc);
    void onQueryChanged();
    void refreshMatches(bool selectMatch);
    void selectMatch(int index);
    void findNext(bool forward);
    void replaceOne();
    void replaceAll();
    void gotoLine();
    void updateCountText();
    void clearHighlights();
    void setupIndicator();
    void toggleCaseSensitive();
    void toggleWholeWord();
    void toggleRegex();
    std::string query() const;
    std::string replacement() const;
    int flags() const;

    HWND owner_ = nullptr;
    HWND editor_ = nullptr;
    HWND window_ = nullptr;
    HWND queryEdit_ = nullptr;
    HWND replaceEdit_ = nullptr;

    Mode mode_ = Mode::Find;
    Theme theme_{};

    bool caseSensitive_ = false;
    bool wholeWord_ = false;
    bool useRegex_ = false;

    std::vector<Match> matches_;
    int current_ = -1;
    long long highlightStart_ = -1;
    long long highlightEnd_ = -1;
    long long documentLengthAtSearch_ = -1;
    long long searchAnchor_ = -1;
    bool searching_ = false;

    std::wstring countText_;
    bool countIsError_ = false;
    int hoverButton_ = -1;  // -1 none, 0 case, 1 word, 2 regex, 3 prev, 4 next, 5 close,
                            // 6 replace, 7 replace all
    int dpi_ = 96;

    HFONT uiFont_ = nullptr;
    HFONT smallFont_ = nullptr;
    HFONT monoFont_ = nullptr;
    HBRUSH editBrush_ = nullptr;
    WNDPROC oldQueryProc_ = nullptr;
    WNDPROC oldReplaceProc_ = nullptr;
    HDC memDC_ = nullptr;
    HBITMAP memBitmap_ = nullptr;
    HGDIOBJ memOld_ = nullptr;
    int memWidth_ = 0;
    int memHeight_ = 0;
};

}  // namespace nc
