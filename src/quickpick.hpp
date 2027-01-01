// NightCode - command palette window (VS Code quick input).
//
// The palette used to be painted by the shell inside the editor rect, which
// cannot work: the Scintilla child is above the parent's surface, so the widget
// was clipped away no matter what region the painter punched out. It is now a
// child overlay of the main window, above the editor, with a real EDIT field so
// IME and caret handling come for free.
#pragma once

#include <windows.h>

#include <functional>
#include <set>
#include <string>
#include <vector>

#include "palette.hpp"
#include "theme.hpp"

namespace nc {

class CommandPalette {
public:
    CommandPalette() = default;
    ~CommandPalette();

    bool create(HWND owner, const Theme &theme);
    void setTheme(const Theme &theme);
    // Directory holding assets/icons (for the quick-pick entry icons). Optional:
    // without it entries simply draw their label only.
    void setAssetDir(std::wstring dir) { assetDir_ = std::move(dir); }
    void setItems(std::vector<PaletteItem> items);
    // One-shot QuickInput box. Escape discards the callback; Enter may submit
    // an empty value (e.g. Git's optional stash message).
    void setInputHandler(std::function<void(std::wstring)> handler);
    bool inputActive() const { return visible() && static_cast<bool>(inputHandler_); }

    // Called with the command id when the user accepts an entry.
    void setAcceptHandler(std::function<void(int)> handler);
    // Multi-select quick pick (VS Code quickInput.canSelectMany = true, the
    // history item reference picker): rows carry checkboxes, Space toggles the
    // highlighted row, Enter accepts every checked entry. The handler receives
    // the checked command ids in item order. Reset by hide(); call before show().
    void setMultiSelect(bool enabled, const std::vector<int> &initiallyChecked = {});
    void setMultiAcceptHandler(std::function<void(std::vector<int>)> handler);
    // Called after a checkbox is newly checked, with the whole checked set; lets
    // an exclusive entry (the history picker's "All"/"Auto") clear the rest.
    void setMultiToggleHandler(std::function<void(int, std::set<int> &)> handler) {
        multiToggleHandler_ = std::move(handler);
    }
    // Called when the typed query changes (Quick Open switches between the
    // recently-opened list and workspace file results).
    void setQueryChangedHandler(std::function<void(const std::wstring &)> handler) {
        queryChangedHandler_ = std::move(handler);
    }
    // The currently visible labels, for the state probes (no window pixels).
    std::vector<std::wstring> resultLabels() const;
    // Called when the palette closes without running a command (Escape/click
    // outside); the shell restores editor focus.
    void setCloseHandler(std::function<void()> handler);

    void show();
    void hide();
    bool visible() const;
    bool created() const { return window_ != nullptr; }
    HWND hwnd() const { return window_; }
    void setQuery(const std::wstring &query);
    void cycle(int delta);
    void acceptSelection() { if (visible()) accept(); }

    // The command palette prefixes its input with ">"; Quick Open has no prefix
    // and shows a placeholder inside the empty input instead. Both reset when the
    // next palette is opened by the shell.
    void setPrefix(const std::wstring &prefix);
    void setPlaceholder(const std::wstring &placeholder);

    // Re-anchors the palette to the workbench client rectangle (client
    // coordinates of the main window). The quick input is sized and positioned
    // from that container, exactly like VS Code's quickInputController, so it
    // hangs from the title bar rather than from the editor area.
    void reposition(const RECT &containerRect);

private:
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK editProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT msg, WPARAM wParam, LPARAM lParam);

    int px(int logical) const;
    void ensureFonts();
    void destroyFonts();
    void relayout();
    void ensureSelectionVisible();
    void paint(HDC dc);
    void accept();
    void toggleChecked(int command);
    int visibleRows() const;
    int rowAt(int y) const;

    HWND window_ = nullptr;
    HWND owner_ = nullptr;
    HWND edit_ = nullptr;
    WNDPROC oldEditProc_ = nullptr;
    Theme theme_{};
    PaletteModel model_;
    std::function<void(int, std::set<int> &)> multiToggleHandler_;
    std::function<void(int)> acceptHandler_;
    std::function<void(std::vector<int>)> multiAcceptHandler_;
    bool multiSelect_ = false;
    std::set<int> checked_;
    std::function<void(std::wstring)> inputHandler_;
    std::function<void(const std::wstring &)> queryChangedHandler_;
    std::function<void()> closeHandler_;

    int dpi_ = 96;
    int scroll_ = 0;
    int hover_ = -1;
    std::wstring prefix_ = L">";
    std::wstring placeholder_;
    std::wstring assetDir_;
    HFONT uiFont_ = nullptr;
    HFONT smallFont_ = nullptr;
    HBRUSH editBrush_ = nullptr;
    HDC memDC_ = nullptr;
    HBITMAP memBitmap_ = nullptr;
    HGDIOBJ memOld_ = nullptr;
    int memWidth_ = 0;
    int memHeight_ = 0;
    RECT containerRect_{};
};

}  // namespace nc
