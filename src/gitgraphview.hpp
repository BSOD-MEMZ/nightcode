// NightCode - commit graph view.
//
// A child window over the editor area (like MarkdownPreview and HexViewer), because
// the graph needs the whole editor width: lanes, subject, author and date do not fit
// a 300 px sidebar. The lane geometry is the one VS Code's Source Control Graph uses:
// 14 px per lane, a 7 px dot per commit, and one curve per parent edge.
//
// The history itself comes from src/gitgraph.*, which shells out to `git log`.
#pragma once

#include <windows.h>

#include <string>
#include <vector>

#include "gitgraph.hpp"
#include "i18n.hpp"
#include "theme.hpp"

namespace nc {

class GitGraphView {
public:
    ~GitGraphView();

    bool create(HWND owner);
    void setTheme(const Theme &theme);
    void setDpi(int dpi);
    void show();
    void hide();
    bool visible() const;
    void reposition(const RECT &rect);
    HWND hwnd() const { return window_; }

    // Loads `git log` for `repo` and repaints. Returns false when git failed, with
    // `message` holding the reason the view then displays.
    bool load(const std::wstring &repo, std::wstring *message);
    // Re-reads the same repository (F5).
    bool refresh();

    const std::vector<GitCommit> &commits() const { return commits_; }
    // The commit the user last clicked, or -1.
    int selected() const { return selected_; }
    // Hash of the selected commit, empty when none.
    std::wstring selectedHash() const;

private:
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);
    void ensureFonts();
    void destroyFonts();
    int S(int value) const { return MulDiv(value, dpi_, 96); }
    int rowHeight() const { return S(22); }
    int headerHeight() const { return S(26); }
    int laneWidth() const { return S(14); }
    int laneCount() const;
    int visibleRows() const;
    void clampScroll();
    void paint(HDC dc);
    void paintRow(HDC dc, int index, int y, int rowHeight, const RECT &client);
    // Recomputes lanes_ from the loaded commits: a lane is occupied on row r when a
    // commit at or above r has a parent at or below r in that lane.
    void computeLaneOccupancy();
    void scrollThumb(HDC dc, const RECT &client);
    RECT thumbRect(const RECT &client) const;

    HWND owner_ = nullptr;
    HWND window_ = nullptr;
    Theme theme_{};
    int dpi_ = 96;
    HFONT font_ = nullptr;
    HFONT monoFont_ = nullptr;
    HFONT headerFont_ = nullptr;

    std::wstring repo_;
    std::wstring error_;
    std::vector<GitCommit> commits_;
    // Per-row lane occupancy: `lanes_[row]` holds every lane that has a line crossing
    // that row. Without it, scrolling would drop the vertical segments whose commit
    // is above the viewport.
    std::vector<std::vector<int>> lanes_;
    int scrollRow_ = 0;
    int selected_ = -1;
    bool dragging_ = false;
    int dragOffset_ = 0;
};

}  // namespace nc
