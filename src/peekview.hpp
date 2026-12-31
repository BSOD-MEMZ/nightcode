// NightCode - VS Code Peek Definition widget (ReferenceWidget in a zone).
//
// VS Code opens Peek Definition as an inline zone below the symbol line: a
// header with the target file name / directory / "Definitions (N)" meta and a
// close action, then a split body with the read-only preview editor on the left
// (70 %, peekViewEditor.background) and the reference tree on the right (30 %,
// peekViewResult.background). The symbol range is highlighted with
// peekViewEditor.matchHighlightBackground and the tree rows show a one-line
// source snippet with peekViewResult.matchHighlightBackground behind the match.
//
// Scintilla has no view zones, so the widget is an owned popup positioned at the
// line's screen coordinates (AGENTS.md: overlays above Scintilla must not be
// child windows). It still uses a real Scintilla child for the preview so syntax
// colours, line numbers, selection and scrolling match the main editor.
#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "languages.hpp"
#include "theme.hpp"

namespace nc {

struct PeekLocation {
    std::wstring path;
    int line = 0;          // 0-based start line
    int character = 0;     // UTF-16 column of the symbol
    int endLine = 0;       // range end for the match highlight
    int endCharacter = 0;
};

class PeekView {
public:
    using TextLoader = std::function<std::string(const std::wstring &path)>;
    using OpenHandler = std::function<void(const PeekLocation &location)>;
    using CloseHandler = std::function<void()>;

    PeekView() = default;
    ~PeekView();

    bool create(HWND owner, const std::wstring &assetDir);
    void setTheme(const Theme &theme);
    void setDpi(int dpi);
    void setUseDirectWrite(bool enabled);
    void setTextLoader(TextLoader loader) { textLoader_ = std::move(loader); }
    void setOpenHandler(OpenHandler handler) { openHandler_ = std::move(handler); }
    void setCloseHandler(CloseHandler handler) { closeHandler_ = std::move(handler); }

    // Opens the widget in its "Loading..." state anchored to the given editor
    // line/column (0-based line, UTF-16 column). `sourcePath` picks the nearest
    // result once locations arrive.
    void showLoading(HWND editor, int line, int character, const std::wstring &sourcePath);
    void setLocations(std::vector<PeekLocation> locations);
    void close();
    bool visible() const { return visible_; }
    HWND hwnd() const { return window_; }

    // Recomputes the screen position after the anchor editor scrolls/resizes.
    void reposition();
    // Re-renders after a theme/DPI change.
    void refresh();

    // State for automated checks (no pixels involved).
    int locationCount() const { return static_cast<int>(entries_.size()); }
    int selectedIndex() const { return selected_; }
    int selectedLine() const;
    bool previewFocused() const;
    bool loading() const { return loading_; }
    const Theme &theme() const { return theme_; }

private:
    struct Entry {
        PeekLocation location;
        int group = 0;
        std::wstring previewText;
        int highlightStart = 0;  // UTF-16 offsets in previewText
        int highlightEnd = 0;
        bool hasPreview = false;
    };

    struct Group {
        std::wstring path;
        std::wstring fileName;
        std::wstring dirName;
        std::string text;
        std::vector<size_t> lineStarts;
        bool textLoaded = false;
        bool expanded = true;
        std::vector<int> entries;
    };

    struct Row {
        int group = 0;
        int entry = -1;  // -1 for a file group row
    };

    static LRESULT CALLBACK windowProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK previewProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    LRESULT handle(UINT msg, WPARAM wParam, LPARAM lParam);

    void ensureFonts();
    void destroyFonts();
    void applyPreviewStyles(LanguageId language);
    void applyPreviewLanguage(LanguageId language);
    void configurePreviewEditor();
    int scale(int dip) const { return MulDiv(dip, dpi_, 96); }

    void computeGeometry(bool adjustEditorScroll);
    void layoutWindow(bool adjustEditorScroll);
    void rebuildGroups(std::vector<PeekLocation> locations);
    void rebuildRows();
    void computeEntryPreviews(Group &group);
    void selectEntry(int index, bool ensurePreview = true);
    void selectNearest(const std::wstring &sourcePath, int line, int character);
    void selectRelative(int delta);
    void updateTitle();
    void showPreviewForSelection();
    void openSelected();
    void ensureTreeRowVisible(int row);
    void ensurePreviewRowVisible();

    void paint(HDC dc);
    void paintHeader(HDC dc);
    void paintTree(HDC dc);
    int rowHeight() const { return scale(23); }
    int rowAtPoint(POINT pt) const;
    int selectedRowIndex() const;
    int splitX() const;
    RECT previewRect() const;
    RECT treeRect() const;
    RECT headerRect() const;
    RECT closeRect() const;
    int treeTop() const;
    bool currentLocation(PeekLocation *out) const;

    void closeInternal(bool focusEditor);
    void onTreeClick(POINT pt, bool doubleClick);
    void onSplitDrag(int x);

    HWND owner_ = nullptr;
    HWND editor_ = nullptr;
    HWND window_ = nullptr;
    HWND preview_ = nullptr;
    std::wstring assetDir_;
    Theme theme_{};
    int dpi_ = 96;
    bool useDirectWrite_ = false;
    TextLoader textLoader_;
    OpenHandler openHandler_;
    CloseHandler closeHandler_;

    bool visible_ = false;
    bool loading_ = true;
    bool windowShown_ = false;
    bool layingOut_ = false;
    bool draggingSplit_ = false;
    double splitRatio_ = 0.7;

    int anchorLine_ = 0;
    int anchorCharacter_ = 0;
    std::wstring sourcePath_;
    int arrowX_ = 0;

    std::vector<Entry> entries_;
    std::vector<Group> groups_;
    std::vector<Row> rows_;
    int selected_ = -1;
    int totalLocations_ = 0;
    std::wstring titleMeta_;
    int treeScroll_ = 0;
    int hoverRow_ = -1;
    int hoverPart_ = 0;  // 0 none, 1 close, 2 title
    int currentPreviewGroup_ = -1;
    LanguageId previewLanguage_ = LanguageId::PlainText;

    HFONT uiFont_ = nullptr;
    HFONT smallFont_ = nullptr;

    RECT bounds_{};
    int windowWidth_ = 0;
    int windowHeight_ = 0;
    int arrowHeight_ = 0;
    int headHeight_ = 0;
    int bodyTop_ = 0;
    int bodyHeight_ = 0;
    int previewWidth_ = 0;
};

}  // namespace nc
