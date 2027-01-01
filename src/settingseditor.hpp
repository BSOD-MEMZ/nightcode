// NightCode - the Settings editor.
//
// VS Code renders `workbench.action.openSettings` in an editor tab: a centred
// 1200 px pane with a search box, a table-of-contents tree on the left and a
// settings tree on the right. NightCode bans WebView2, so the same surface is a
// GDI child window over the editor area, laid out from the metrics in
// docs/ref-settings-ui.md (every number there cites a VS Code file:line).
//
// The values themselves live in nc::Settings (settings.hpp); this module only
// reads and writes through settingGet/settingSet, so a row can never show a
// setting the rest of the app does not honour.
#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "settings.hpp"
#include "theme.hpp"
#include "touchwin.hpp"

namespace nc {

class SettingsEditor {
public:
    bool create(HWND owner, const std::wstring &assetDir);
    void setTheme(const Theme &theme);
    void setDpi(int dpi);
    void show();
    void hide();
    bool visible() const;
    void reposition(const RECT &rect);
    HWND hwnd() const { return window_; }

    // Binds the live settings object. The editor mutates it in place and then
    // calls `apply` so the shell can re-apply the change (theme, editor fonts).
    void bind(Settings *settings, std::function<void()> apply);
    // Rebuilds the visible rows from the settings (after an external reload).
    void reload();
    // The installed colour themes (bundled + extension), so the workbench.colorTheme
    // dropdown lists real choices instead of only the five compiled labels.
    void setThemeChoices(std::vector<std::wstring> labels);
    // Rebuilds the label/description strings, cue banner and fonts after the
    // display language changes.
    void refreshLanguage();

    // Test seam: the search query and the resulting row count, for --settings-ui-check.
    void setQueryForTest(const std::wstring &query);
    void selectCategoryForTest(const std::string &category, const std::string &subcategory) {
        selectCategory(category, subcategory);
    }
    int tocRowAtForTest(POINT point) const { return tocRowAt(point); }
    int tocHitTestRowForTest(int row) const;
    void clickTocRowForTest(int row);
    std::string selectedCategoryForTest() const { return selectedCategory_; }
    std::string selectedSubcategoryForTest() const { return selectedSubcategory_; }
    RECT searchBoxForTest() const { return searchBox_; }
    RECT clearButtonForTest() const { return searchClear_; }
    RECT filterButtonForTest() const { return searchFilter_; }
    std::wstring diagnostics() const;

private:
    // One row in the settings tree: either a group header or a setting.
    struct Row {
        bool header = false;
        int headerLevel = 1;         // 1 = category, 2 = subcategory
        std::wstring title;          // header text, or the setting's label
        std::wstring description;    // setting rows only
        std::string key;             // setting rows only
        int type = 0;                // SettingValueType
        std::string value;           // current value, as the accessor stores it
        bool modified = false;
        std::vector<std::wstring> choices;
        std::vector<std::string> values;
        // Geometry, filled by layout().
        int top = 0;
        int height = 0;
        int labelHeight = 0;
        RECT control{};
        std::vector<RECT> choiceBoxes;
    };

    struct TocRow {
        std::wstring label;
        int depth = 0;
        std::string category;     // top-level name this row selects
        std::string subcategory;  // empty for the top-level row
        int top = 0;
        int height = 0;
    };

    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);

    void ensureFonts();
    void destroyFonts();
    int S(int value) const { return MulDiv(value, dpi_, 96); }
    void layout();
    void paint(HDC dc, const RECT &dirty);
    void paintHeader(HDC dc);
    void paintHeaderControls(HDC dc);
    void paintToc(HDC dc);
    void paintRows(HDC dc, const RECT &dirty);
    void paintRow(HDC dc, int index);
    void paintNoResults(HDC dc);
    COLORREF settingsBorderColor() const;

    // Rebuilds `rows_` from the descriptors, applying the query and the selected
    // TOC category. Returns the number of setting rows (not headers).
    int rebuildRows();
    void rebuildToc();
    void selectCategory(const std::string &category, const std::string &subcategory);
    void setQuery(const std::wstring &query);
    void applyQueryFromEdit(const std::wstring &query);
    void toggleQueryToken(const std::wstring &token);
    void insertQueryText(const std::wstring &text);
    void showFilterPopup();
    std::wstring resultCountText() const;
    bool noResults() const;
    bool matchesQuery(const SettingDescriptor &descriptor) const;

    // Writes one value back through settingSet + apply, then reloads the row.
    void commit(int rowIndex, const std::string &value);
    void commitBool(int rowIndex);
    void commitEnum(int rowIndex, int choiceIndex);
    void commitText(int rowIndex, const std::wstring &text);
    void handleEnumPopup(int rowIndex);
    int rowAt(POINT point) const;
    int tocRowAt(POINT point) const;
    void scrollBy(int delta);
    void clampScroll();
    // Touch: drag scrolls the list (or the TOC when it started there), a tap
    // replays a click through the same hit test as the mouse.
    void touchPan(int dx, int dy);
    void touchEvent(const TouchEvent &event);
    void touchClickAt(int x, int y);
    int contentHeight() const;
    int maxScroll() const;
    RECT tocRect() const;
    RECT listRect() const;
    RECT searchRect() const;
    void ensureCaretVisible(int rowIndex);
    void beginEdit(int rowIndex);
    void endEdit(bool commit);

    HWND owner_ = nullptr;
    HWND window_ = nullptr;
    HWND edit_ = nullptr;        // the search box, a real EDIT
    HWND valueEdit_ = nullptr;   // the inline value editor, created on demand
    std::wstring assetDir_;
    Theme theme_{};
    int dpi_ = 96;
    Settings *settings_ = nullptr;
    std::function<void()> apply_;

    std::vector<Row> rows_;
    std::vector<TocRow> toc_;
    std::vector<std::wstring> themeLabels_;
    std::wstring query_;
    std::string selectedCategory_;
    std::string selectedSubcategory_;
    int scroll_ = 0;
    int tocScroll_ = 0;
    int hoverRow_ = -1;
    int hoverToc_ = -1;
    bool hoverSearchClear_ = false;
    bool hoverSearchFilter_ = false;
    int editingRow_ = -1;
    int settingCount_ = 0;

    HFONT uiFont_ = nullptr;
    HFONT boldFont_ = nullptr;
    HFONT titleFont_ = nullptr;
    HFONT groupFont1_ = nullptr;
    HFONT groupFont2_ = nullptr;
    HFONT smallFont_ = nullptr;
    HFONT monoFont_ = nullptr;
    HBRUSH backgroundBrush_ = nullptr;
    HBRUSH inputBrush_ = nullptr;

    HDC memDC_ = nullptr;
    HBITMAP memBitmap_ = nullptr;
    HGDIOBJ memOld_ = nullptr;
    int memWidth_ = 0;
    int memHeight_ = 0;

    TouchWindow touch_;
    bool touchInToc_ = false;

    RECT pane_{};             // the centred 1200 px Settings pane
    RECT header_{};           // the header's inner box (24 px side padding applied)
    RECT headerTabs_{};       // the User tab row under the search box
    RECT userTab_{};
    RECT searchBox_{};
    RECT searchClear_{};
    RECT searchFilter_{};
    RECT countBadge_{};
    RECT tocPanel_{};
    RECT listPanel_{};
    RECT divider_{};
};

}  // namespace nc
