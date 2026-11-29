// NightCode - Copilot-style ghost text (inline completion preview).
//
// Scintilla 5.6 has no ghost-text API and inserting preview text into the document
// would pollute undo/selection, so the preview is a click-through layered popup
// positioned at the caret. `Tab` inserts the text, any other key dismisses it.
#pragma once

#include <windows.h>

#include <string>

#include "theme.hpp"

namespace nc {

class GhostText {
public:
    bool create(HWND owner, HWND editor);
    void setEditor(HWND editor) {
        if (editor_ != editor) hide();
        editor_ = editor;
    }
    void setTheme(const Theme &theme);
    void setDpi(int dpi);
    // Positions the preview at the current caret; returns false when there is no
    // selection-free caret or the text is empty.
    bool show(const std::wstring &text);
    void accept();
    void hide();
    bool visible() const;
    HWND hwnd() const { return window_; }

    // Deterministic mock completion used until a model endpoint exists.
    static std::wstring mockCompletion(const std::wstring &lineBeforeCaret);

private:
    void ensureFont();
    void destroyFont();
    void render();

    HWND owner_ = nullptr;
    HWND editor_ = nullptr;
    HWND window_ = nullptr;
    Theme theme_{};
    std::wstring text_;
    long long position_ = -1;
    int dpi_ = 96;
    HFONT font_ = nullptr;
};

}  // namespace nc
