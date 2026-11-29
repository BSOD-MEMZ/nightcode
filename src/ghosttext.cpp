#include "ghosttext.hpp"

#include <algorithm>
#include <cwchar>

#include "ILexer.h"
#include "Scintilla.h"

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NC_GhostText";

bool endsWith(const std::wstring &text, const wchar_t *suffix) {
    const size_t length = wcslen(suffix);
    return text.size() >= length && text.compare(text.size() - length, length, suffix) == 0;
}

std::wstring trimRight(std::wstring text) {
    while (!text.empty() && (text.back() == L' ' || text.back() == L'\t')) text.pop_back();
    return text;
}

}  // namespace

bool GhostText::create(HWND owner, HWND editor) {
    if (window_) return true;
    owner_ = owner;
    editor_ = editor;
    dpi_ = owner ? static_cast<int>(GetDpiForWindow(owner)) : 96;
    if (dpi_ <= 0) dpi_ = 96;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE |
                                  WS_EX_TOOLWINDOW,
                              kClassName, L"", WS_POPUP, 0, 0, 0, 0, owner, nullptr,
                              GetModuleHandleW(nullptr), nullptr);
    if (!window_) return false;
    ensureFont();
    return true;
}

void GhostText::destroyFont() {
    if (font_) {
        DeleteObject(font_);
        font_ = nullptr;
    }
}

void GhostText::ensureFont() {
    destroyFont();
    font_ = CreateFontW(-MulDiv(theme_.editorFontSizePx, dpi_, 96), 0, 0, 0, FW_NORMAL, FALSE,
                        FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Consolas");
}

void GhostText::setTheme(const Theme &theme) {
    theme_ = theme;
    ensureFont();
    if (visible()) hide();
}

void GhostText::setDpi(int dpi) {
    if (dpi <= 0 || dpi == dpi_) return;
    dpi_ = dpi;
    ensureFont();
    if (visible()) hide();
}

bool GhostText::visible() const { return window_ && IsWindowVisible(window_); }

bool GhostText::show(const std::wstring &text) {
    if (!window_ || !editor_ || text.empty()) return false;
    const long long length = SendMessageW(editor_, SCI_GETLENGTH, 0, 0);
    const long long position = SendMessageW(editor_, SCI_GETCURRENTPOS, 0, 0);
    if (position < 0 || position > length) return false;
    const long long selectionEnd = SendMessageW(editor_, SCI_GETSELECTIONEND, 0, 0);
    if (selectionEnd != position) return false;  // only preview at a collapsed caret

    text_ = text;
    position_ = position;
    render();
    return true;
}

void GhostText::accept() {
    if (!visible() || !editor_ || position_ < 0) return;
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, text_.c_str(),
                                          static_cast<int>(text_.size()), nullptr, 0, nullptr,
                                          nullptr);
    std::string utf8(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text_.c_str(), static_cast<int>(text_.size()), utf8.data(),
                        bytes, nullptr, nullptr);
    SendMessageW(editor_, SCI_INSERTTEXT, static_cast<WPARAM>(position_),
                 reinterpret_cast<LPARAM>(utf8.c_str()));
    SendMessageW(editor_, SCI_GOTOPOS, static_cast<WPARAM>(position_ + bytes), 0);
    hide();
}

void GhostText::hide() {
    if (window_) ShowWindow(window_, SW_HIDE);
    position_ = -1;
    text_.clear();
}

void GhostText::render() {
    if (!editor_ || !window_) return;
    const long long line = SendMessageW(editor_, SCI_LINEFROMPOSITION,
                                        static_cast<WPARAM>(position_), 0);
    const int x = static_cast<int>(
        SendMessageW(editor_, SCI_POINTXFROMPOSITION, 0, static_cast<LPARAM>(position_)));
    const int y = static_cast<int>(
        SendMessageW(editor_, SCI_POINTYFROMPOSITION, 0, static_cast<LPARAM>(position_)));
    int lineHeight = static_cast<int>(
        SendMessageW(editor_, SCI_TEXTHEIGHT, static_cast<WPARAM>(line), 0));
    if (lineHeight <= 0) lineHeight = MulDiv(theme_.editorFontSizePx + 4, dpi_, 96);

    HDC screen = GetDC(nullptr);
    HDC measure = CreateCompatibleDC(screen);
    HGDIOBJ old = SelectObject(measure, font_);
    SIZE extent{};
    GetTextExtentPoint32W(measure, text_.c_str(), static_cast<int>(text_.size()), &extent);
    SelectObject(measure, old);
    DeleteDC(measure);

    const int width = std::max<int>(1, extent.cx + MulDiv(4, dpi_, 96));
    const int height = std::max<int>(1, lineHeight);

    RECT editorClient{};
    GetClientRect(editor_, &editorClient);
    if (x < 0 || y < 0 || x + width > editorClient.right ||
        y + height > editorClient.bottom) {
        hide();
        ReleaseDC(nullptr, screen);
        return;
    }

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap || !bits) {
        if (bitmap) DeleteObject(bitmap);
        ReleaseDC(nullptr, screen);
        return;
    }

    HDC mem = CreateCompatibleDC(screen);
    HGDIOBJ previous = SelectObject(mem, bitmap);
    RECT all{0, 0, width, height};
    HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(mem, &all, black);
    DeleteObject(black);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, RGB(255, 255, 255));
    HGDIOBJ oldFont = SelectObject(mem, font_);
    TextOutW(mem, MulDiv(2, dpi_, 96), 0, text_.c_str(), static_cast<int>(text_.size()));
    SelectObject(mem, oldFont);

    // GDI gives us coverage in the RGB channels; turn it into premultiplied
    // alpha for UpdateLayeredWindow. 45% matches VS Code's ghost-text opacity.
    auto *pixels = static_cast<uint32_t *>(bits);
    const int opacity = 115;  // 255 * 0.45
    const int r = theme_.editorForeground.r;
    const int g = theme_.editorForeground.g;
    const int b = theme_.editorForeground.b;
    for (int i = 0; i < width * height; ++i) {
        const uint32_t pixel = pixels[i];
        const int coverage = std::max<int>({static_cast<int>(pixel & 0xFF),
                                            static_cast<int>((pixel >> 8) & 0xFF),
                                            static_cast<int>((pixel >> 16) & 0xFF)});
        const int alpha = coverage * opacity / 255;
        const auto channel = [alpha](int value) {
            return static_cast<uint32_t>(value * alpha / 255) & 0xFF;
        };
        pixels[i] = (static_cast<uint32_t>(alpha) << 24) | (channel(r) << 16) |
                    (channel(g) << 8) | channel(b);
    }

    POINT origin{0, 0};
    ClientToScreen(editor_, &origin);
    POINT destination{origin.x + x, origin.y + y};
    SIZE size{width, height};
    POINT source{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(window_, screen, &destination, &size, mem, &source, 0, &blend,
                        ULW_ALPHA);
    ShowWindow(window_, SW_SHOWNA);

    SelectObject(mem, previous);
    DeleteDC(mem);
    DeleteObject(bitmap);
    ReleaseDC(nullptr, screen);
}

std::wstring GhostText::mockCompletion(const std::wstring &lineBeforeCaret) {
    const std::wstring line = trimRight(lineBeforeCaret);
    if (line.empty()) return L"// TODO: ";
    if (endsWith(line, L"std::")) return L"vector<int>";
    if (endsWith(line, L"ret")) return L"urn 0;";
    if (endsWith(line, L"for")) return L" (int i = 0; i < n; ++i) {";
    if (endsWith(line, L"if")) return L" (condition) {";
    if (endsWith(line, L"//")) return L" TODO";
    return {};
}

}  // namespace nc
