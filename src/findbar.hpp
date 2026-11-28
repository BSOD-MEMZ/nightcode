// NightCode - find / replace / go-to-line overlay.
//
// A small top-level popup pinned to the top-right of the editor area, the way
// VS Code's find widget sits. It talks to Scintilla directly through the target
// search API (SCI_SETTARGETRANGE + SCI_SEARCHINTARGET) so it works on the current
// document without a separate buffer copy.
#pragma once

#include <windows.h>

#include <string>

#include "theme.hpp"

namespace nc {

class FindBar {
public:
    enum class Mode { Find, Replace, Goto };

    FindBar() = default;
    ~FindBar();

    bool create(HWND owner, HWND editor);
    void setTheme(const Theme &theme);
    void show(Mode mode);
    void hide();
    void toggle(Mode mode);
    bool visible() const { return window_ != nullptr; }

    // Re-anchors the popup inside `editorRect` (screen coordinates).
    void reposition(const RECT &editorRect);
    void focusInput();

    // Repeats the last query without showing the bar (F3 / Shift+F3).
    void findAgain(bool forward);

    // Pre-fills the query box (used by tests and --demo).
    void setQuery(const std::wstring &text);

    // Called by the owner when the editor loses/gains focus or resizes.
    HWND hwnd() const { return window_; }

private:
    struct Geometry {
        RECT query{};
        RECT replace{};
        RECT close{};
        RECT prev{};
        RECT next{};
        RECT regex{};
        RECT word{};
        RECT caseSensitive{};
        RECT status{};
        RECT replaceOne{};
        RECT replaceAll{};
    };

    Geometry geometry() const;

    static LRESULT CALLBACK windowProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT msg, WPARAM wParam, LPARAM lParam);

    void createChildren();
    void applyLayout();
    void paint(HDC dc);
    void onQueryChanged();
    void findNext(bool forward);
    void replaceOne();
    void replaceAll();
    void gotoLine();
    void updateMatchCount();
    std::string query() const;
    int runSearch(long long from, bool forward, long long *matchStart, long long *matchEnd) const;
    int countMatches() const;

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

    int matchCount_ = -1;   // -1 = not computed
    int currentMatch_ = 0;  // 1-based index of the match at the caret, 0 = unknown
    bool statusIsError_ = false;
    std::wstring status_;
};

}  // namespace nc
