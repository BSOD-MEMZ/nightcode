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

    // Limits the search to [start, end) when inSelection is true; a negative end
    // means "to the end of the document". VS Code's "find in selection" (Alt+L).
    void setSearchScope(long long start, long long end);

    // State for automated checks (no pixels involved).
    bool preserveCase() const { return preserveCase_; }
    bool inSelection() const { return inSelection_; }
    int matchCount() const { return static_cast<int>(matches_.size()); }
    int currentMatch() const { return current_; }
    void setPreserveCase(bool on) { preserveCase_ = on; }
    // --find-check hooks: drive the replace path without synthetic keystrokes.
    void setReplacementText(const std::wstring &text);
    void replaceAllForCheck() { replaceAll(); }
    void toggleInSelectionForCheck() { toggleInSelection(); }
    void refreshForCheck() { refreshMatches(true); }
    // VS Code's preserveCase rule, exposed for the unit test (pure function).
    static std::string preserveCaseFor(const std::string &matched,
                                       const std::string &replacement);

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
        RECT preserveCase{};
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
    // Alt+P / the toggle in the replace row: keep the match's capitalisation in
    // the replacement (VS Code's `preserveCase`).
    void togglePreserveCase();
    // Alt+L: restrict the search to the selection captured when the widget opened.
    void toggleInSelection();
    // Applies the preserve-case rule to `replacement` for the matched text.
    static std::string applyPreserveCase(const std::string &matched,
                                         const std::string &replacement);
    // Query history: Alt+Up / Alt+Down cycle the last queries (VS Code keeps the
    // find widget's history per session).
    void rememberQuery();
    void recallHistory(int delta);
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
    bool preserveCase_ = false;
    bool inSelection_ = false;
    // Search window. -1 in searchEnd_ means "end of document".
    long long searchStart_ = 0;
    long long searchEnd_ = -1;
    // Most recent queries, newest last; historyIndex_ == -1 means "not browsing".
    std::vector<std::wstring> history_;
    int historyIndex_ = -1;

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
