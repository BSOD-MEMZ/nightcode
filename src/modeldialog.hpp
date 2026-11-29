// NightCode - KanadeAI model/provider dialog.
//
// A small owned popup, like FindBar: dark GDI chrome with native EDIT controls
// for the fields that need IME and caret handling. The left column lists the
// built-in provider templates (DeepSeek, Claude, OpenAI, GLM, Kimi, custom).
#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "ai.hpp"
#include "theme.hpp"

namespace nc {

class ModelDialog {
public:
    bool create(HWND owner, const Theme &theme, const std::wstring &assetDir);
    void setTheme(const Theme &theme);
    void setDpi(int dpi);
    void show();
    void hide();
    bool visible() const;
    HWND hwnd() const { return window_; }
    void setSavedHandler(std::function<void()> handler) { savedHandler_ = std::move(handler); }

private:
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);

    int S(int value) const { return MulDiv(value, dpi_, 96); }
    void ensureFonts();
    void destroyFonts();
    void layout();
    void paint(HDC dc);
    void fillFromPreset(int index);
    void syncFields();
    void save();
    void removeProvider();
    void showEffortMenu();
    std::wstring fieldText(HWND edit) const;
    void setFieldText(HWND edit, const std::wstring &text);
    std::vector<std::string> effortOptions() const;

    HWND owner_ = nullptr;
    HWND window_ = nullptr;
    HWND baseEdit_ = nullptr;
    HWND keyEdit_ = nullptr;
    HWND modelEdit_ = nullptr;
    HWND tokensEdit_ = nullptr;
    std::wstring assetDir_;
    Theme theme_{};
    AiProviderStore store_;
    std::string providerId_;
    std::string providerLabel_;
    std::string kind_ = "deepseek";
    AiWire wire_ = AiWire::Chat;
    std::string baseUrl_;
    std::string apiKey_;
    std::string model_;
    std::string effort_ = "high";
    int maxTokens_ = 8192;
    int presetIndex_ = 0;
    int dpi_ = 96;
    int hover_ = 0;
    std::wstring error_;

    RECT presetRects_[8]{};
    RECT effortRect_{};
    RECT saveRect_{};
    RECT cancelRect_{};
    RECT deleteRect_{};
    RECT closeRect_{};

    HFONT uiFont_ = nullptr;
    HFONT titleFont_ = nullptr;
    HFONT smallFont_ = nullptr;
    HFONT boldFont_ = nullptr;
    HBRUSH editBrush_ = nullptr;

    std::function<void()> savedHandler_;
};

}  // namespace nc
