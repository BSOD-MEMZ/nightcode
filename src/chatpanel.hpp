// NightCode - Copilot-style chat sidebar (frontend shell).
//
// This is a native Win32 child window docked on the right, not a webview. It owns
// the message list, the composer, the context chip and the header actions. No
// network code lives here: `ChatMockReply` is appended so the shell can be tested
// before an OpenAI-compatible endpoint is wired in.
#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "theme.hpp"

namespace nc {

class ChatPanel {
public:
    bool create(HWND owner, const std::wstring &assetDir);
    void setTheme(const Theme &theme);
    void setEditorContext(const std::wstring &fileName);
    void show();
    void hide();
    void toggle();
    bool visible() const;
    void reposition(const RECT &rect);
    void setCloseHandler(std::function<void()> handler) { closeHandler_ = std::move(handler); }
    HWND hwnd() const { return window_; }

private:
    struct Message {
        bool user = false;
        std::wstring text;
    };

    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK editProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);

    void ensureFonts();
    void destroyFonts();
    int S(int value) const { return MulDiv(value, dpi_, 96); }
    void layout();
    void paint(HDC dc);
    void addMessage(bool user, std::wstring text);
    void send();
    void clear();
    void showPlaceholder();
    void clearPlaceholder();
    bool hasInput() const;
    void scrollToBottom();
    int textHeight(HDC dc, HFONT font, const std::wstring &text, int width) const;
    int contentHeight(HDC dc, int width) const;
    int maxScroll() const;

    HWND owner_ = nullptr;
    HWND window_ = nullptr;
    HWND input_ = nullptr;
    std::wstring assetDir_;
    std::wstring editorContext_;
    Theme theme_{};
    std::vector<Message> messages_;
    int pendingReplies_ = 0;
    int scroll_ = 0;
    bool placeholder_ = false;
    int dpi_ = 96;
    HFONT uiFont_ = nullptr;
    HFONT smallFont_ = nullptr;
    HBRUSH inputBrush_ = nullptr;
    WNDPROC oldEditProc_ = nullptr;
    HDC memDC_ = nullptr;
    HBITMAP memBitmap_ = nullptr;
    HGDIOBJ memOld_ = nullptr;
    int memWidth_ = 0;
    int memHeight_ = 0;
    RECT header_{};
    RECT list_{};
    RECT composer_{};
    RECT editRect_{};
    RECT sendRect_{};
    RECT newRect_{};
    RECT closeRect_{};
    RECT chipRect_{};
    int hover_ = -1;  // -1 none, 0 new, 1 close, 2 send
    std::function<void()> closeHandler_;
};

}  // namespace nc
