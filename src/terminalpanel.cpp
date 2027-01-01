// NightCode - bottom panel: title bar, terminal sessions, find widget.
//
// Painting is pure GDI into an offscreen bitmap (one BitBlt per frame, no
// flicker); the terminal grid is a monospace cell grid, so DirectWrite would
// only cost memory. Icons are codicon.ttf glyphs painted by src/icons.cpp.
#include "terminalpanel.hpp"

#include <commctrl.h>
#include <shlwapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <iterator>
#include <regex>

#include "i18n.hpp"
#include "icons.hpp"
#include "links.hpp"
#include "menupopup.hpp"
#include "shellintegration.hpp"
#include "wincompat.hpp"
#include "widgets.hpp"

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NightCodeTerminalPanel";

// Commands returned by the "+" chevron menu.
constexpr int kMenuNewTerminal = 1;
constexpr int kMenuProfileBase = 100;

// The 16 ANSI colours, VS Code's terminal.ansi* dark defaults.
constexpr COLORREF kPalette[16] = {
    RGB(0, 0, 0),       RGB(205, 49, 49),   RGB(13, 188, 121),  RGB(229, 229, 16),
    RGB(36, 114, 200),  RGB(188, 63, 188),  RGB(17, 168, 205),  RGB(229, 229, 229),
    RGB(102, 102, 102), RGB(241, 76, 76),   RGB(35, 209, 139),  RGB(245, 245, 67),
    RGB(59, 142, 234),  RGB(214, 112, 214), RGB(41, 184, 219),  RGB(229, 229, 229),
};

COLORREF toColor(const Rgba &c) { return RGB(c.r, c.g, c.b); }

TouchConfig touchConfigFor(const Theme &theme, int dpi) {
    TouchConfig config;
    config.holdDelayMs = theme.touchHoldDelay;
    config.tapSlop = MulDiv(theme.touchTapSlop, dpi > 0 ? dpi : 96, 96);
    config.tapCountWindowMs = theme.touchTapCountWindow;
    config.pinchStepPercent = theme.touchPinchStepPercent;
    return config;
}

// Flattens a translucent theme colour over an opaque background. GDI has no
// alpha brush; every translucent token is pre-blended before it is used.
Rgba blendOver(Rgba foreground, Rgba background) {
    const int alpha = foreground.a;
    if (alpha >= 255) return foreground;
    auto mix = [alpha](uint8_t f, uint8_t b) {
        return static_cast<uint8_t>((f * alpha + b * (255 - alpha) + 127) / 255);
    };
    return Rgba{mix(foreground.r, background.r), mix(foreground.g, background.g),
                mix(foreground.b, background.b), 255};
}

std::string utf8FromCodepoint(uint32_t cp) {
    std::string out;
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    return out;
}

std::wstring utf8ToWide(const std::string &text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring out(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(),
                        length);
    return out;
}

std::string wideToUtf8(const std::wstring &text) {
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0, nullptr,
                                           nullptr);
    if (length <= 0) return {};
    std::string out(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(),
                        length, nullptr, nullptr);
    return out;
}

void appendCodepoint(std::wstring &text, uint32_t cp) {
    if (cp <= 0xFFFF) {
        if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;
        text.push_back(static_cast<wchar_t>(cp));
        return;
    }
    if (cp > 0x10FFFF) cp = 0xFFFD;
    cp -= 0x10000;
    text.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
    text.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
}

using FontRange = std::pair<uint32_t, uint32_t>;

bool coverageContains(const std::vector<FontRange> &ranges, uint32_t cp) {
    if (ranges.empty()) return false;
    auto it = std::upper_bound(ranges.begin(), ranges.end(), cp,
                               [](uint32_t value, const FontRange &range) {
                                   return value < range.first;
                               });
    if (it == ranges.begin()) return false;
    --it;
    return cp >= it->first && cp <= it->second;
}

// GDI reports coverage for the face actually selected. Consolas answers
// "missing" for CJK, so those cells get a real CJK face instead of relying on
// font-linking, and astral code points are handled by block in the renderer.
std::vector<FontRange> fontCoverage(HDC dc, HFONT font) {
    std::vector<FontRange> result;
    if (!dc || !font) return result;
    HGDIOBJ previous = SelectObject(dc, font);
    const DWORD bytes = GetFontUnicodeRanges(dc, nullptr);
    if (bytes > 0) {
        std::vector<unsigned char> storage(bytes);
        GLYPHSET *set = reinterpret_cast<GLYPHSET *>(storage.data());
        if (GetFontUnicodeRanges(dc, set) > 0) {
            result.reserve(set->cRanges);
            for (DWORD i = 0; i < set->cRanges; ++i) {
                const uint32_t first = set->ranges[i].wcLow;
                if (set->ranges[i].cGlyphs == 0) continue;
                result.emplace_back(first, first + set->ranges[i].cGlyphs - 1);
            }
        }
    }
    SelectObject(dc, previous);
    std::sort(result.begin(), result.end());
    return result;
}

std::wstring upperCase(std::wstring text) {
    if (!text.empty()) CharUpperBuffW(text.data(), static_cast<DWORD>(text.size()));
    return text;
}

std::wstring trimTitle(const std::wstring &title) {
    // ConPTY titles are "C:\Windows\system32\cmd.exe - <program> <args>". Take
    // the program after the first separator, then its basename, then drop the
    // arguments: "cmd.exe - C:\...\pwsh.exe  -NoLogo ..." becomes "pwsh".
    std::wstring result = title;
    const size_t dash = result.find(L" - ");
    if (dash != std::wstring::npos) result = result.substr(dash + 3);
    while (!result.empty() && result.front() == L' ') result.erase(0, 1);
    const size_t slash = result.find_last_of(L"\\/");
    if (slash != std::wstring::npos && slash + 1 < result.size()) {
        result = result.substr(slash + 1);
    }
    // Drop command arguments only when the first token is an executable name;
    // a friendly title such as "Windows PowerShell" must keep its spaces.
    const size_t space = result.find_first_of(L" \t");
    if (space != std::wstring::npos && space >= 4) {
        const std::wstring first = result.substr(0, space);
        if (_wcsicmp(first.c_str() + first.size() - 4, L".exe") == 0) {
            result = first;
        }
    }
    if (!result.empty() && result.front() == L'"') result.erase(0, 1);
    if (!result.empty() && result.back() == L'"') result.pop_back();
    if (result.size() > 4) {
        const wchar_t *tail = result.c_str() + result.size() - 4;
        if (_wcsicmp(tail, L".exe") == 0) result.resize(result.size() - 4);
    }
    return result;
}

// ---- shell profile discovery (VS Code's Windows defaults) ----------------
std::wstring userHomeDirectory() {
    wchar_t value[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"USERPROFILE", value, MAX_PATH) > 0) return value;
    wchar_t drive[MAX_PATH]{};
    wchar_t path[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"HOMEDRIVE", drive, MAX_PATH) > 0 &&
        GetEnvironmentVariableW(L"HOMEPATH", path, MAX_PATH) > 0) {
        return std::wstring(drive) + path;
    }
    return {};
}

bool fileExists(const std::wstring &path) {
    if (path.empty()) return false;
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring searchExecutable(const wchar_t *name) {
    wchar_t found[MAX_PATH * 2]{};
    const DWORD length = SearchPathW(nullptr, name, nullptr,
                                     static_cast<DWORD>(std::size(found)), found, nullptr);
    return length > 0 && length < std::size(found) ? std::wstring(found) : std::wstring();
}

std::wstring comspecPath() {
    wchar_t comspec[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"COMSPEC", comspec, MAX_PATH);
    return length > 0 ? std::wstring(comspec) : std::wstring(L"cmd.exe");
}

// Starts `exe` from a cmd that switches the console to UTF-8 first. The outer
// cmd is what makes the profile's output UTF-8 without a re-render (see the
// comment in Terminal::start).
std::wstring profileCommandLine(const std::wstring &exe, const std::wstring &args,
                                const std::wstring &integrationScript = std::wstring()) {
    std::wstring inner = exe;
    if (inner.find(L' ') != std::wstring::npos) inner = L"\"" + inner + L"\"";
    if (!args.empty()) inner += L" " + args;
    // TERM_PROGRAM identifies the terminal to profile scripts and CLI tools.
    // The PowerShell integration script path travels in an environment variable
    // so a user name with spaces in %LOCALAPPDATA% cannot break the command line.
    std::wstring setup = L"chcp 65001>nul & set \"TERM_PROGRAM=nightcode\"";
    if (!integrationScript.empty()) {
        setup += L" & set \"NIGHTCODE_SHELL_INTEGRATION=" + integrationScript + L"\"";
    }
    return comspecPath() + L" /k \"" + setup + L" & " + inner + L"\"";
}

std::wstring findGitBash() {
    const wchar_t *roots[] = {L"ProgramFiles", L"ProgramFiles(x86)", L"GIT_INSTALL_ROOT"};
    for (const wchar_t *root : roots) {
        wchar_t value[MAX_PATH]{};
        const DWORD length = GetEnvironmentVariableW(root, value, MAX_PATH);
        if (length == 0) continue;
        const std::wstring path = std::wstring(value) + L"\\bin\\bash.exe";
        if (fileExists(path)) return path;
    }
    wchar_t local[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH) > 0) {
        const std::wstring path = std::wstring(local) + L"\\Programs\\Git\\bin\\bash.exe";
        if (fileExists(path)) return path;
    }
    // PATH fallbacks must not pick up WSL's System32\bash.exe.
    const std::wstring found = searchExecutable(L"bash.exe");
    if (!found.empty()) {
        std::wstring lower = found;
        for (wchar_t &c : lower) c = static_cast<wchar_t>(towlower(c));
        if (lower.find(L"\\git\\") != std::wstring::npos) return found;
    }
    return {};
}

COLORREF color256(int index) {
    if (index < 16) return kPalette[std::max(0, index)];
    if (index >= 232) {
        const int level = 8 + (index - 232) * 10;
        return RGB(level, level, level);
    }
    const int n = index - 16;
    const int r = n / 36;
    const int g = (n % 36) / 6;
    const int b = n % 6;
    auto level = [](int v) { return v == 0 ? 0 : 55 + v * 40; };
    return RGB(level(r), level(g), level(b));
}

bool isWordChar(wchar_t c) { return std::iswalnum(c) || c == L'_' || c == L'-' || c == L'.'; }

void fillRounded(HDC dc, const RECT &rect, COLORREF colour, int radius) {
    HBRUSH brush = CreateSolidBrush(colour);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);
}

void fillSolid(HDC dc, const RECT &rect, COLORREF colour) {
    HBRUSH brush = CreateSolidBrush(colour);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}

unsigned terminalCodicon(const char *name) {
    if (!name) return 0;
    struct Entry { const char *name; unsigned codepoint; };
    static const Entry kEntries[] = {
        {"plus", 0xEA60u},
        {"chevron-down", 0xEAB4u},
        {"trash", 0xEA81u},
        {"clear-all", 0xEABFu},
        {"screen-full", 0xEB4Cu},
        {"screen-normal", 0xEB4Du},
        {"close", 0xEA76u},
        {"terminal", 0xEA85u},
        {"terminal-cmd", 0xEBC4u},
        {"terminal-powershell", 0xEBC7u},
        {"terminal-bash", 0xEBCAu},
        {"error", 0xEA87u},
        {"warning", 0xEA6Cu},
        {"info", 0xEA74u},
        {"case-sensitive", 0xEAB1u},
        {"whole-word", 0xEB7Eu},
        {"regex", 0xEB38u},
        {"arrow-up", 0xEAA1u},
        {"arrow-down", 0xEA9Au},
    };
    for (const Entry &entry : kEntries) {
        if (std::strcmp(entry.name, name) == 0) return entry.codepoint;
    }
    return 0;
}

}  // namespace

TerminalPanel::TerminalPanel() = default;

TerminalPanel::~TerminalPanel() {
    for (auto &session : sessions_) {
        if (session && session->terminal) session->terminal->stop();
    }
    sessions_.clear();
    destroyFonts();
    if (editBrush_) DeleteObject(editBrush_);
    if (memDC_) {
        if (memOld_) SelectObject(memDC_, memOld_);
        DeleteDC(memDC_);
    }
    if (memBitmap_) DeleteObject(memBitmap_);
}

int TerminalPanel::px(int logical) const { return MulDiv(logical, dpi_ > 0 ? dpi_ : 96, 96); }

bool TerminalPanel::create(HWND owner) {
    if (window_) return true;
    owner_ = owner;
    dpi_ = owner ? static_cast<int>(wincompat::dpiForWindow(owner)) : 96;
    if (dpi_ <= 0) dpi_ = 96;

    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    PathRemoveFileSpecW(exePath);
    assetDir_ = std::wstring(exePath) + L"\\assets";

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &TerminalPanel::proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClassName;
    wc.style = CS_DBLCLKS;
    RegisterClassExW(&wc);

    window_ = CreateWindowExW(0, kClassName, L"", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                              0, 0, 0, 0, owner, nullptr, GetModuleHandleW(nullptr), this);
    if (!window_) return false;

    // Only the panel registers: the find EDIT stays unregistered so it keeps
    // promoted touch-to-mouse input for caret and selection.
    TouchCallbacks touchCallbacks;
    touchCallbacks.pan = [this](int dx, int dy) { touchPan(dx, dy); };
    touchCallbacks.event = [this](const TouchEvent &event) { touchEvent(event); };
    touch_.attach(window_, std::move(touchCallbacks), touchConfigFor(theme_, dpi_));

    ensureFonts();

    edit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_LEFT | ES_AUTOHSCROLL, 0, 0, 0, 0,
                            window_, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (edit_) {
        SendMessageW(edit_, EM_SETLIMITTEXT, 512, 0);
        SendMessageW(edit_, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(T(Str::TerminalFind)));
        SetWindowLongPtrW(edit_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        oldEditProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
            edit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&TerminalPanel::editProc)));
        SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
        ShowWindow(edit_, SW_HIDE);
    }
    return true;
}

LRESULT CALLBACK TerminalPanel::proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto *self = reinterpret_cast<TerminalPanel *>(
            reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->window_ = hwnd;
        return TRUE;
    }
    auto *self = reinterpret_cast<TerminalPanel *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

LRESULT CALLBACK TerminalPanel::editProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto *self = reinterpret_cast<TerminalPanel *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    if (msg == WM_KEYDOWN) {
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        if (wParam == VK_RETURN) {
            self->findNext(!shift);  // VS Code: Enter = previous match
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            self->closeFind();
            return 0;
        }
        if (wParam == VK_F3) {
            self->findNext(!shift);
            return 0;
        }
        if (alt && wParam == 'C') {
            self->toggleCaseSensitive();
            return 0;
        }
        if (alt && wParam == 'W') {
            self->toggleWholeWord();
            return 0;
        }
        if (alt && wParam == 'R') {
            self->toggleRegex();
            return 0;
        }
    }
    return CallWindowProcW(self->oldEditProc_ ? self->oldEditProc_ : DefWindowProcW, hwnd, msg,
                           wParam, lParam);
}

void TerminalPanel::destroyFonts() {
    HFONT *fonts[] = {&headerFont_, &uiFont_, &smallFont_, &countFont_, &monoFont_,
                      &boldMonoFont_};
    for (HFONT *font : fonts) {
        if (*font) {
            DeleteObject(*font);
            *font = nullptr;
        }
    }
    for (FontCoverage &fallback : fallbackFonts_) {
        if (fallback.normal) DeleteObject(fallback.normal);
        if (fallback.bold) DeleteObject(fallback.bold);
    }
    fallbackFonts_.clear();
    monoCoverage_ = FontCoverage{};
}

void TerminalPanel::ensureFonts() {
    destroyFonts();
    const wchar_t *uiFamily = uiFontFamily();
    auto make = [this](int sizePx, int weight, const wchar_t *family, DWORD pitch) {
        return CreateFontW(-px(sizePx), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, pitch, family);
    };
    headerFont_ = make(theme_.panelTabFontSize, FW_NORMAL, uiFamily, DEFAULT_PITCH | FF_DONTCARE);
    uiFont_ = make(theme_.uiFontSizePx, FW_NORMAL, uiFamily, DEFAULT_PITCH | FF_DONTCARE);
    smallFont_ = make(10, FW_NORMAL, uiFamily, DEFAULT_PITCH | FF_DONTCARE);
    countFont_ = make(12, FW_NORMAL, uiFamily, DEFAULT_PITCH | FF_DONTCARE);
    monoFont_ = make(theme_.editorFontSizePx, FW_NORMAL, L"Consolas", FIXED_PITCH);
    boldMonoFont_ = make(theme_.editorFontSizePx, FW_BOLD, L"Consolas", FIXED_PITCH);

    if (edit_) {
        SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
        InvalidateRect(edit_, nullptr, TRUE);
    }

    // Cell metrics come from the monospace font, not from a guess. The panel is
    // a grid; every drawing coordinate is an integer multiple of these.
    HDC dc = GetDC(window_);
    if (dc) {
        monoCoverage_.normal = monoFont_;
        monoCoverage_.bold = boldMonoFont_;
        monoCoverage_.ranges = fontCoverage(dc, monoFont_);
        auto addFallback = [&](const wchar_t *family, bool cjk, bool emoji) {
            FontCoverage fallback;
            fallback.normal = make(theme_.editorFontSizePx, FW_NORMAL, family,
                                   DEFAULT_PITCH | FF_DONTCARE);
            fallback.bold = make(theme_.editorFontSizePx, FW_BOLD, family,
                                 DEFAULT_PITCH | FF_DONTCARE);
            fallback.ranges = fontCoverage(dc, fallback.normal);
            fallback.cjk = cjk;
            fallback.emoji = emoji;
            if (fallback.ranges.empty()) {
                if (fallback.normal) DeleteObject(fallback.normal);
                if (fallback.bold) DeleteObject(fallback.bold);
                return;
            }
            fallbackFonts_.push_back(std::move(fallback));
        };
        addFallback(L"Microsoft YaHei UI", true, false);
        addFallback(L"SimSun", true, false);
        addFallback(L"Segoe UI Symbol", false, false);
        addFallback(L"Segoe UI Emoji", false, true);
        addFallback(L"Segoe UI", false, false);

        HGDIOBJ previous = SelectObject(dc, monoFont_);
        TEXTMETRICW metrics{};
        GetTextMetricsW(dc, &metrics);
        cellHeight_ = std::max<int>(1, metrics.tmHeight);
        SIZE size{};
        GetTextExtentPoint32W(dc, L"M", 1, &size);
        cellWidth_ = std::max<int>(1, size.cx);
        SelectObject(dc, previous);
        ReleaseDC(window_, dc);
    }
}

// Picks the face for one code point. ASCII stays on Consolas (the grid's
// monospace face); other BMP glyphs use the first fallback whose reported
// coverage contains them. Astral code points are not in GDI's BMP ranges, so
// they are routed by block: CJK extension planes, emoji, then symbol faces.
HFONT TerminalPanel::fontForCodepoint(uint32_t codepoint, bool bold) const {
    if (codepoint >= 0x20 && codepoint < 0x7F) return bold ? boldMonoFont_ : monoFont_;
    if (codepoint <= 0xFFFF) {
        if (coverageContains(monoCoverage_.ranges, codepoint)) {
            return bold ? boldMonoFont_ : monoFont_;
        }
        for (const FontCoverage &fallback : fallbackFonts_) {
            if (!coverageContains(fallback.ranges, codepoint)) continue;
            HFONT font = bold && fallback.bold ? fallback.bold : fallback.normal;
            if (font) return font;
        }
        return bold ? boldMonoFont_ : monoFont_;
    }
    if (codepoint >= 0x20000 && codepoint <= 0x3FFFD) {
        for (const FontCoverage &fallback : fallbackFonts_) {
            if (fallback.cjk && fallback.normal) return fallback.normal;
        }
    }
    if (codepoint >= 0x1F000 && codepoint <= 0x1FAFF) {
        for (const FontCoverage &fallback : fallbackFonts_) {
            if (fallback.emoji && fallback.normal) return fallback.normal;
        }
    }
    // Other astral blocks (mathematical alphanumerics, symbols) live in the
    // proportional symbol/UI faces rather than in the CJK first fallback.
    for (const FontCoverage &fallback : fallbackFonts_) {
        if (!fallback.emoji && !fallback.cjk && fallback.normal) return fallback.normal;
    }
    for (const FontCoverage &fallback : fallbackFonts_) {
        if (!fallback.emoji && fallback.normal) return fallback.normal;
    }
    return bold ? boldMonoFont_ : monoFont_;
}

void TerminalPanel::setTheme(const Theme &theme) {
    theme_ = theme;
    touch_.setConfig(touchConfigFor(theme_, dpi_));
    ensureFonts();
    if (editBrush_) {
        DeleteObject(editBrush_);
        editBrush_ = nullptr;
    }
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void TerminalPanel::setActionHandler(ActionHandler handler) {
    actionHandler_ = std::move(handler);
}

void TerminalPanel::setLinkHandler(LinkHandler handler) { linkHandler_ = std::move(handler); }

void TerminalPanel::setProblemCount(int errors, int warnings) {
    if (errors == errors_ && warnings == warnings_) return;
    errors_ = std::max(0, errors);
    warnings_ = std::max(0, warnings);
    if (window_) InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::setProblems(std::vector<Problem> problems) {
    problems_ = std::move(problems);
    if (window_) InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::setProblemHandler(std::function<void(int)> handler) {
    problemHandler_ = std::move(handler);
}

void TerminalPanel::setMaximized(bool maximized) {
    if (maximized_ == maximized) return;
    maximized_ = maximized;
    if (window_) InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::layout(const RECT &rect) {
    if (!window_) return;
    SetWindowPos(window_, HWND_TOP, rect.left, rect.top, rect.right - rect.left,
                 rect.bottom - rect.top, SWP_NOACTIVATE);
    ensureSize();
    if (visible_) ensureSession();
    updateFindGeometry();
}

void TerminalPanel::show() {
    if (!window_) return;
    visible_ = true;
    ShowWindow(window_, SW_SHOW);
    ensureSize();
    ensureSession();
    SetFocus(window_);
    InvalidateRect(window_, nullptr, TRUE);
}

void TerminalPanel::showProblems() {
    if (!window_) return;
    view_ = View::Problems;
    visible_ = true;
    ShowWindow(window_, SW_SHOW);
    ensureSize();
    updateFindGeometry();
    SetFocus(window_);
    InvalidateRect(window_, nullptr, TRUE);
}

void TerminalPanel::appendOutput(const std::wstring &channel, const std::wstring &message) {
    constexpr size_t kMaxOutputLines = 2000;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t prefix[128]{};
    _snwprintf_s(prefix, std::size(prefix), _TRUNCATE, L"[%02d:%02d:%02d] [%s] ",
                 st.wHour, st.wMinute, st.wSecond, channel.c_str());

    size_t added = 0;
    size_t start = 0;
    while (start <= message.size()) {
        size_t end = message.find_first_of(L"\r\n", start);
        std::wstring part = (end == std::wstring::npos)
            ? message.substr(start)
            : message.substr(start, end - start);
        if (!part.empty() || added == 0) {
            outputLines_.push_back((added == 0 ? std::wstring(prefix) : std::wstring(L"    ")) + part);
            ++added;
        }
        if (end == std::wstring::npos) break;
        if (message[end] == L'\r' && end + 1 < message.size() && message[end + 1] == L'\n') {
            start = end + 2;
        } else {
            start = end + 1;
        }
    }
    while (outputLines_.size() > kMaxOutputLines) {
        outputLines_.pop_front();
    }
    if (outputScrollOffset_ > 0) {
        outputScrollOffset_ = std::min(outputScrollOffset_ + static_cast<int>(added),
                                       std::max(0, static_cast<int>(outputLines_.size()) - 1));
    }
    if (window_ && visible_ && view_ == View::Output) {
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void TerminalPanel::clearOutput() {
    outputLines_.clear();
    outputScrollOffset_ = 0;
    if (window_ && visible_ && view_ == View::Output) {
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void TerminalPanel::showOutput() {
    if (!window_) return;
    view_ = View::Output;
    visible_ = true;
    ShowWindow(window_, SW_SHOW);
    ensureSize();
    updateFindGeometry();
    SetFocus(window_);
    InvalidateRect(window_, nullptr, TRUE);
}

void TerminalPanel::hide() {
    visible_ = false;
    if (window_) ShowWindow(window_, SW_HIDE);
}

void TerminalPanel::toggle() {
    if (visible_) {
        hide();
    } else {
        show();
    }
}

void TerminalPanel::ensureSize() {
    if (!window_) return;
    Bounds bounds{};
    composeBounds(&bounds);
    const int width = bounds.grid.right - bounds.grid.left;
    const int height = bounds.grid.bottom - bounds.grid.top;
    if (width <= 4 || height <= 4) return;

    const int columns = std::max(20, width / std::max(1, cellWidth_));
    const int rows = std::max(5, height / std::max(1, cellHeight_));
    if (columns == gridColumns_ && rows == gridRows_) return;
    gridColumns_ = columns;
    gridRows_ = rows;
    // Resizing the pseudo console is not free: it makes the shell redraw. It is
    // only issued here when the cell count actually changed.
    for (auto &session : sessions_) {
        if (session && session->terminal && session->started) {
            session->terminal->resize(columns, rows);
        }
    }
    if (window_) InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::composeBounds(Bounds *b) const {
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    const int header = px(theme_.panelTitleHeight);
    b->header = RECT{0, 0, width, header};
    b->body = RECT{0, header, width, height};

    // Composite tabs: text only (workbench.panel.showLabels defaults to true).
    HDC dc = GetDC(window_);
    const int padding = px(theme_.panelTabPaddingX);
    int x = px(theme_.panelTitlePaddingX);
    for (int i = 0; i < 5; ++i) {
        Str id = Str::Problems;
        switch (i) {
            case 0: id = Str::Problems; break;
            case 1: id = Str::Output; break;
            case 2: id = Str::DebugConsole; break;
            case 3: id = Str::Terminal; break;
            default: id = Str::Ports; break;
        }
        std::wstring label = upperCase(T(id));
        SIZE size{};
        if (dc) {
            HGDIOBJ previous = SelectObject(dc, headerFont_);
            GetTextExtentPoint32W(dc, label.c_str(), static_cast<int>(label.size()), &size);
            SelectObject(dc, previous);
        }
        int tabWidth = size.cx + 2 * padding;
        if (i == 0 && (errors_ + warnings_) > 0) {
            wchar_t badgeText[16]{};
            _snwprintf_s(badgeText, std::size(badgeText), _TRUNCATE, L"%d", errors_ + warnings_);
            SIZE badgeSize{};
            if (dc) {
                HGDIOBJ oldBadge = SelectObject(dc, smallFont_);
                GetTextExtentPoint32W(dc, badgeText, static_cast<int>(wcslen(badgeText)),
                                      &badgeSize);
                SelectObject(dc, oldBadge);
            }
            // Same metrics as paintHeader's badge (widgets.hpp PanelTitle kind).
            const nc::widget::BadgeMetrics badgeMetrics = nc::widget::badgeMetrics(
                theme_, nc::widget::BadgeKind::PanelTitle, badgeSize.cx, dpi_);
            tabWidth += badgeMetrics.width + px(6);
        }
        b->viewTab[i] = RECT{x, 0, x + tabWidth, header};
        b->viewTabLabel[i] = RECT{x + padding, 0, x + padding + size.cx, header};
        x += tabWidth;
    }

    // Title actions, right aligned. The terminal view adds New / Kill / Clear in
    // front of the panel's global Maximize / Hide actions.
    const int action = px(theme_.panelActionSize);
    const int gap = px(theme_.panelActionGap);
    int right = width - px(theme_.panelTitlePaddingX);
    auto place = [&](RECT &target) {
        const int top = (header - action) / 2;
        target = RECT{right - action, top, right, top + action};
        right -= action + gap;
    };
    b->actionClose = RECT{};
    b->actionMaximize = RECT{};
    b->actionNew = RECT{};
    b->actionNewDropdown = RECT{};
    b->actionKill = RECT{};
    b->actionClear = RECT{};
    b->sessionPill = RECT{};
    if (view_ == View::Terminal) {
        place(b->actionClose);
        place(b->actionMaximize);
        right -= px(12);  // global-actions separator (1 px line, 4 + 8 px margins)
        place(b->actionClear);
        place(b->actionKill);
        // VS Code's New Terminal is a split button: the primary "+" plus a
        // chevron segment for the profile dropdown.
        const int dropdownWidth = px(theme_.panelActionDropdownWidth);
        const int top = (header - action) / 2;
        b->actionNewDropdown = RECT{right - dropdownWidth, top, right, top + action};
        right -= dropdownWidth;
        place(b->actionNew);
        // With one session the tabs list is hidden; the title shows that single
        // terminal instead, exactly like VS Code's single-tab title item.
        if (sessions_.size() == 1 && !sessions_.empty()) {
            SIZE size{};
            if (dc) {
                HGDIOBJ previous = SelectObject(dc, uiFont_);
                GetTextExtentPoint32W(dc, sessions_[0]->title.c_str(),
                                      static_cast<int>(sessions_[0]->title.size()), &size);
                SelectObject(dc, previous);
            }
            const int pillWidth =
                std::min(width / 3, static_cast<int>(size.cx) + px(16 + 4 + 8 + 8));
            if (right - pillWidth > x + padding) {
                b->sessionPill = RECT{right - pillWidth, 0, right, header};
            }
        }
    } else {
        place(b->actionClose);
        place(b->actionMaximize);
        if (view_ == View::Output) {
            right -= px(12);
            place(b->actionClear);
        }
    }

    const bool terminalView = (view_ == View::Terminal);
    const int tabListWidth = px(theme_.terminalTabListWidth);
    b->hasTabList = terminalView && sessions_.size() > 1 && width > px(320);
    if (b->hasTabList) {
        const int listWidth = std::min(tabListWidth, std::max(px(90), width / 3));
        b->tabList = RECT{width - listWidth, header, width, height};
    } else {
        b->tabList = RECT{};
    }
    const int contentRight = b->hasTabList ? b->tabList.left : width;
    const int scrollbarWidth = px(theme_.scrollbarWidth);
    b->grid = RECT{px(theme_.terminalLeftPadding), header, contentRight - scrollbarWidth - px(2),
                   height};
    b->scrollbar = RECT{contentRight - scrollbarWidth, header, contentRight, height};
    if (b->grid.right < b->grid.left) b->grid.right = b->grid.left;
    if (b->scrollbar.left < b->grid.right) b->scrollbar.left = b->grid.right;

    // Session rows (right hand list, 22 px rows, 120 px wide by default).
    b->sessionRowCount = 0;
    b->sessionRowOffset = tabListOffset_;
    if (b->hasTabList) {
        const int rowHeight = px(theme_.terminalTabHeight);
        const int visibleRows = std::max(0, (height - header - px(4)) / std::max(1, rowHeight));
        const int start = std::min(tabListOffset_, std::max(0, static_cast<int>(sessions_.size()) - 1));
        b->sessionRowOffset = start;
        const int rows = std::min({visibleRows, 16, static_cast<int>(sessions_.size()) - start});
        for (int i = 0; i < rows; ++i) {
            b->sessionRow[i] = RECT{b->tabList.left, header + i * rowHeight, b->tabList.right,
                                    header + (i + 1) * rowHeight};
        }
        b->sessionRowCount = rows;
    }

    // Problems rows: 22 px, one line per diagnostic, message then location.
    b->problemRowCount = 0;
    if (view_ == View::Problems) {
        const int rowHeight = px(theme_.listRowHeight);
        const int rows = std::min({16, static_cast<int>(problems_.size()),
                                   std::max(0, (height - header - px(8)) / std::max(1, rowHeight))});
        for (int i = 0; i < rows; ++i) {
            b->problemRow[i] = RECT{0, header + i * rowHeight, width,
                                    header + (i + 1) * rowHeight};
        }
        b->problemRowCount = rows;
    }

    // Find widget: 419 px wide, top right of the terminal, 33 px tall.
    b->findBox = RECT{};
    if (findOpen_ && terminalView) {
        const int available = b->grid.right - b->grid.left - px(60);
        const int boxWidth = std::max(px(260), std::min(px(theme_.terminalFindWidth), available));
        const int boxHeight = px(34);
        const int boxRight = b->grid.right - px(18);
        const int boxLeft = std::max(static_cast<int>(b->grid.left) + px(8),
                                     boxRight - boxWidth);
        const int boxTop = b->body.top + px(6);
        b->findBox = RECT{boxLeft, boxTop, boxLeft + boxWidth, boxTop + boxHeight};
        const int inner = px(4);
        const int button = px(theme_.terminalFindButtonSize);
        const int buttonGap = px(3);
        int cursor = b->findBox.right - inner;
        for (int i = 2; i >= 0; --i) {
            b->findNav[i] = RECT{cursor - button, b->findBox.top + (boxHeight - button) / 2,
                                 cursor, b->findBox.top + (boxHeight + button) / 2};
            cursor -= button + buttonGap;
        }
        cursor -= px(3);
        const int countWidth = px(theme_.terminalFindCountWidth);
        b->findCount = RECT{cursor - countWidth, b->findBox.top, cursor, b->findBox.bottom};
        cursor -= countWidth;
        const int editRight = cursor - px(2);
        const int togglesWidth = 3 * button + 2 * px(2) + px(2);
        b->findEdit = RECT{b->findBox.left + inner, b->findBox.top + inner,
                           editRight - togglesWidth, b->findBox.bottom - inner};
        int toggle = editRight - px(2);
        const int toggleTop = b->findBox.top + (boxHeight - button) / 2;
        for (int i = 2; i >= 0; --i) {
            b->findButton[i] = RECT{toggle - button, toggleTop, toggle, toggleTop + button};
            toggle -= button + px(2);
        }
    }
    if (dc) ReleaseDC(window_, dc);
}

TerminalPanel::Hit TerminalPanel::hitTest(int x, int y) {
    Bounds b{};
    composeBounds(&b);
    POINT point{x, y};
    auto hit = [&point](const RECT &rect) { return PtInRect(&rect, point) != 0; };

    if (findOpen_) {
        for (int i = 0; i < 3; ++i) {
            if (hit(b.findButton[i])) return Hit{Target::FindCase, i};
        }
        if (hit(b.findNav[0])) return Hit{Target::FindPrev, 0};
        if (hit(b.findNav[1])) return Hit{Target::FindNext, 0};
        if (hit(b.findNav[2])) return Hit{Target::FindClose, 0};
    }
    if (hit(b.header)) {
        for (int i = 0; i < 5; ++i) {
            if (hit(b.viewTab[i])) return Hit{Target::ViewTab, i};
        }
        if (hit(b.actionNewDropdown)) return Hit{Target::ActionNewDropdown, 0};
        if (hit(b.actionNew)) return Hit{Target::ActionNew, 0};
        if (hit(b.actionKill)) return Hit{Target::ActionKill, 0};
        if (hit(b.actionClear)) return Hit{Target::ActionClear, 0};
        if (hit(b.actionMaximize)) return Hit{Target::ActionMaximize, 0};
        if (hit(b.actionClose)) return Hit{Target::ActionClose, 0};
        if (hit(b.sessionPill)) return Hit{Target::SessionPill, 0};
        return Hit{};
    }
    if (b.hasTabList) {
        for (int i = 0; i < b.sessionRowCount; ++i) {
            if (hit(b.sessionRow[i])) {
                return Hit{Target::SessionRow, b.sessionRowOffset + i};
            }
        }
        if (hit(b.tabList)) return Hit{};
    }
    if (view_ == View::Problems) {
        for (int i = 0; i < b.problemRowCount; ++i) {
            if (hit(b.problemRow[i])) return Hit{Target::ProblemRow, i};
        }
    }
    if (hit(b.scrollbar)) return Hit{Target::Scrollbar, 0};
    if (hit(b.grid)) return Hit{Target::Grid, 0};
    return Hit{};
}

void TerminalPanel::setView(View view) {
    if (view_ == view) return;
    view_ = view;
    clearHoverLink();
    if (view_ == View::Terminal) ensureSession();
    updateFindGeometry();
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

const TerminalPanel::Session *TerminalPanel::active() const {
    if (activeSession_ < 0 || activeSession_ >= static_cast<int>(sessions_.size())) return nullptr;
    return sessions_[static_cast<size_t>(activeSession_)].get();
}

TerminalPanel::Session *TerminalPanel::active() {
    if (activeSession_ < 0 || activeSession_ >= static_cast<int>(sessions_.size())) return nullptr;
    return sessions_[static_cast<size_t>(activeSession_)].get();
}

std::wstring TerminalPanel::processTitle() const {
    wchar_t comspec[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"COMSPEC", comspec, MAX_PATH);
    const std::wstring command = (length > 0) ? std::wstring(comspec) : std::wstring(L"cmd.exe");
    return trimTitle(command);
}

void TerminalPanel::ensureProfiles() {
    if (!profiles_.empty()) return;
    profiles_.clear();

    // These are VS Code's detected Windows profiles. The command is built here
    // (not at the call site) because the PowerShell profiles carry the shell
    // integration script, which is written lazily to %LOCALAPPDATA%.
    // OSC 633 needs a console that understands VT sequences. ConPTY does;
    // Windows 7's console does not, so the WinPTY fallback would print the
    // integration escapes literally into the terminal grid.
    const bool integrationUsable = shellIntegrationEnabled_ && Terminal::conPtyAvailable();
    const std::wstring integrationScript =
        integrationUsable ? ensurePowerShellIntegrationScript() : std::wstring();
    std::wstring powershellArgs;
    if (!integrationScript.empty()) {
        powershellArgs =
            L"-NoLogo -ExecutionPolicy Bypass -NoExit -Command . $env:NIGHTCODE_SHELL_INTEGRATION";
    }

    Profile commandPrompt;
    commandPrompt.name = T(Str::ProfileCommandPrompt);
    commandPrompt.icon = "terminal-cmd";
    commandPrompt.key = L"Command Prompt";
    commandPrompt.command = profileCommandLine(comspecPath(), L"");
    profiles_.push_back(commandPrompt);

    wchar_t systemRoot[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"SystemRoot", systemRoot, MAX_PATH) > 0) {
        const std::wstring powershell =
            std::wstring(systemRoot) +
            L"\\System32\\WindowsPowerShell\\v1.0\\powershell.exe";
        if (fileExists(powershell)) {
            profiles_.push_back(Profile{T(Str::ProfileWindowsPowerShell),
                                        profileCommandLine(powershell, powershellArgs,
                                                           integrationScript),
                                        "terminal-powershell", L"Windows PowerShell"});
        }
    }

    std::wstring pwsh = searchExecutable(L"pwsh.exe");
    if (pwsh.empty()) {
        wchar_t programFiles[MAX_PATH]{};
        if (GetEnvironmentVariableW(L"ProgramFiles", programFiles, MAX_PATH) > 0) {
            const std::wstring candidate =
                std::wstring(programFiles) + L"\\PowerShell\\7\\pwsh.exe";
            if (fileExists(candidate)) pwsh = candidate;
        }
    }
    if (!pwsh.empty()) {
        profiles_.push_back(
            Profile{T(Str::ProfilePowerShell7),
                    profileCommandLine(pwsh, powershellArgs, integrationScript),
                    "terminal-powershell", L"PowerShell 7"});
    }

    const std::wstring bash = findGitBash();
    if (!bash.empty()) {
        profiles_.push_back(Profile{T(Str::ProfileGitBash),
                                    profileCommandLine(bash, L"--login -i"),
                                    "terminal-bash", L"Git Bash"});
    }
    chooseDefaultProfile();
}

// terminal.integrated.defaultProfile.windows: empty/"Automatic" picks the
// modern shell (PowerShell 7, Windows PowerShell, Command Prompt, Git Bash);
// an explicit profile key wins when that shell is installed, and an unknown
// key falls back to automatic rather than failing to start a terminal.
void TerminalPanel::chooseDefaultProfile() {
    defaultProfile_ = 0;
    if (profiles_.empty()) return;
    auto findProfile = [this](const std::wstring &key) {
        for (size_t i = 0; i < profiles_.size(); ++i) {
            if (_wcsicmp(profiles_[i].key.c_str(), key.c_str()) == 0) return static_cast<int>(i);
            if (_wcsicmp(profiles_[i].name.c_str(), key.c_str()) == 0) return static_cast<int>(i);
        }
        return -1;
    };
    if (!preferredProfile_.empty()) {
        const int explicitIndex = findProfile(preferredProfile_);
        if (explicitIndex >= 0) {
            defaultProfile_ = explicitIndex;
            return;
        }
    }
    for (const wchar_t *key : {L"PowerShell 7", L"Windows PowerShell", L"Command Prompt",
                               L"Git Bash"}) {
        const int index = findProfile(key);
        if (index >= 0) {
            defaultProfile_ = index;
            return;
        }
    }
}

void TerminalPanel::setDefaultProfile(const std::wstring &key) {
    if (key == preferredProfile_) return;
    preferredProfile_ = key;
    if (!profiles_.empty()) chooseDefaultProfile();
}

void TerminalPanel::setShellIntegrationEnabled(bool enabled) {
    if (enabled == shellIntegrationEnabled_) return;
    shellIntegrationEnabled_ = enabled;
    // Rebuild the profile command lines on the next session. Existing sessions
    // keep their current script until they exit; no running command is killed.
    profiles_.clear();
    defaultProfile_ = 0;
}

void TerminalPanel::setWorkingDirectory(const std::wstring &path) {
    const std::wstring next = path.empty() ? userHomeDirectory() : path;
    if (next == workingDirectory_) return;
    workingDirectory_ = next;
    restartIdleSessionsInWorkingDirectory();
}

// The terminal panel can be opened before the user opens a workspace folder
// (and the shell window is not reloaded the way VS Code reloads a window), so
// an untouched terminal would otherwise stay in NightCode's own directory.
// A shell with no input yet is safe to respawn in the new folder; one the user
// is already driving is left alone, because killing a running build/REPL would
// be worse than a stale prompt.
void TerminalPanel::restartIdleSessionsInWorkingDirectory() {
    if (!window_ || sessions_.empty()) return;
    ensureProfiles();
    if (profiles_.empty()) return;
    bool restarted = false;
    for (auto &session : sessions_) {
        if (!session || !session->terminal || session->receivedInput) continue;
        const int profileIndex = std::clamp(
            session->profileIndex, 0, static_cast<int>(profiles_.size()) - 1);
        stopSession(*session);
        startSession(*session, profiles_[static_cast<size_t>(profileIndex)]);
        session->profileIndex = profileIndex;
        restarted = true;
    }
    if (restarted) {
        updateFindGeometry();
        if (findOpen_) refreshFindMatches();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void TerminalPanel::startSession(Session &session) {
    ensureProfiles();
    if (!profiles_.empty()) startSession(session, profiles_[static_cast<size_t>(defaultProfile_)]);
    session.profileIndex = defaultProfile_;
}

void TerminalPanel::startSession(Session &session, const Profile &profile) {
    session.terminal = std::make_unique<Terminal>();
    session.title = profile.name;
    session.icon = profile.icon;
    session.receivedInput = false;
    if (!Terminal::available()) {
        session.started = false;
        return;
    }
    const int columns = std::max(20, gridColumns_);
    const int rows = std::max(5, gridRows_);
    const std::wstring directory =
        workingDirectory_.empty() ? userHomeDirectory() : workingDirectory_;
    session.started = session.terminal->start(columns, rows, profile.command, directory);
    session.viewOffset = 0;
    session.bytesAtStart = 0;
    session.hasSelection = false;
}

void TerminalPanel::ensureSession() {
    if (!sessions_.empty()) {
        if (activeSession_ < 0) activeSession_ = 0;
        return;
    }
    if (!window_ || !visible_) return;
    if (gridColumns_ <= 0 || gridRows_ <= 0) ensureSize();
    if (gridColumns_ <= 0 || gridRows_ <= 0) return;

    auto session = std::make_unique<Session>();
    startSession(*session);
    sessions_.push_back(std::move(session));
    activeSession_ = 0;
    ensureSize();
    updateFindGeometry();
    InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::newSession() {
    ensureProfiles();
    newSessionWithProfile(defaultProfile_);
}

void TerminalPanel::newSessionWithProfile(int profileIndex) {
    if (!window_) return;
    ensureProfiles();
    if (profiles_.empty()) return;
    profileIndex = std::clamp(profileIndex, 0, static_cast<int>(profiles_.size()) - 1);
    view_ = View::Terminal;
    // Insert the session first and recompute the layout so the shell starts at
    // its final grid size. Resizing a ConPTY immediately after CreateProcess
    // races its first paint: the resize re-render can be empty and wipe the
    // banner/prompt that was queued at the same time.
    sessions_.push_back(std::make_unique<Session>());
    activeSession_ = static_cast<int>(sessions_.size()) - 1;
    tabListOffset_ = std::max(0, activeSession_ - 15);
    ensureSize();
    startSession(*sessions_[static_cast<size_t>(activeSession_)],
                 profiles_[static_cast<size_t>(profileIndex)]);
    sessions_[static_cast<size_t>(activeSession_)]->profileIndex = profileIndex;
    ensureSize();
    updateFindGeometry();
    if (findOpen_) refreshFindMatches();
    SetFocus(window_);
    InvalidateRect(window_, nullptr, TRUE);
}

void TerminalPanel::showNewTerminalMenu() {
    if (!window_) return;
    ensureProfiles();
    if (profiles_.empty()) return;

    // The menu stores pointers, so build the default-decorated labels first
    // and reserve before taking c_str().
    std::vector<std::wstring> labels;
    labels.reserve(profiles_.size());
    for (size_t i = 0; i < profiles_.size(); ++i) {
        if (static_cast<int>(i) == defaultProfile_) {
            // VS Code marks the default profile: "Command Prompt (Default)".
            wchar_t buffer[256]{};
            _snwprintf_s(buffer, std::size(buffer), _TRUNCATE, T(Str::DefaultProfileName),
                         profiles_[i].name.c_str());
            labels.emplace_back(buffer);
        } else {
            labels.push_back(profiles_[i].name);
        }
    }

    std::vector<MenuItem> items;
    items.reserve(profiles_.size() + 3);
    items.push_back(MenuItem{kMenuNewTerminal, T(Str::NewTerminal), L"Ctrl+Shift+`"});
    items.push_back(MenuItem{0, nullptr, nullptr});
    for (size_t i = 0; i < profiles_.size(); ++i) {
        items.push_back(MenuItem{kMenuProfileBase + static_cast<int>(i), labels[i].c_str(),
                                 nullptr});
    }

    Bounds bounds{};
    composeBounds(&bounds);
    POINT anchor{bounds.actionNewDropdown.left, bounds.header.bottom};
    ClientToScreen(window_, &anchor);
    const int chosen =
        showMenuPopup(window_, anchor.x, anchor.y, items.data(),
                      static_cast<int>(items.size()), theme_);
    if (chosen >= kMenuProfileBase) {
        newSessionWithProfile(chosen - kMenuProfileBase);
    } else if (chosen == kMenuNewTerminal) {
        newSession();
    }
}

void TerminalPanel::stopSession(Session &session) {
    if (session.terminal) session.terminal->stop();
    session.started = false;
}

void TerminalPanel::setActiveSession(int index) {
    if (index < 0 || index >= static_cast<int>(sessions_.size())) return;
    if (activeSession_ == index) return;
    activeSession_ = index;
    clearHoverLink();
    if (findOpen_) refreshFindMatches();
    InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::nextSession() {
    if (sessions_.size() < 2) return;
    setActiveSession((activeSession_ + 1) % static_cast<int>(sessions_.size()));
}

void TerminalPanel::previousSession() {
    const int count = static_cast<int>(sessions_.size());
    if (count < 2) return;
    setActiveSession((activeSession_ + count - 1) % count);
}

void TerminalPanel::killActiveSession() {
    if (activeSession_ < 0 || activeSession_ >= static_cast<int>(sessions_.size())) return;
    clearHoverLink();
    stopSession(*sessions_[static_cast<size_t>(activeSession_)]);
    sessions_.erase(sessions_.begin() + activeSession_);
    if (sessions_.empty()) {
        activeSession_ = -1;
        ensureSession();
    } else if (activeSession_ >= static_cast<int>(sessions_.size())) {
        activeSession_ = static_cast<int>(sessions_.size()) - 1;
    }
    tabListOffset_ = std::clamp(tabListOffset_, 0,
                                std::max(0, static_cast<int>(sessions_.size()) - 1));
    ensureSize();
    updateFindGeometry();
    if (findOpen_) refreshFindMatches();
    InvalidateRect(window_, nullptr, TRUE);
}

void TerminalPanel::clearActiveSession() {
    Session *session = active();
    if (!session || !session->terminal) return;
    VtScreen &screen = session->terminal->screen();
    screen.clearScrollback();
    screen.feed("\x1b[2J\x1b[H", 7);
    screen.clearDirty();
    session->viewOffset = 0;
    clearSelection();
    if (findOpen_) refreshFindMatches();
    InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::pump() {
    if (!window_) return;
    if (sessions_.empty() && visible_) ensureSession();
    bool dirty = false;
    for (auto &session : sessions_) {
        if (!session || !session->terminal) continue;
        session->terminal->pump();
        VtScreen &screen = session->terminal->screen();
        if (screen.scrolledLines() > 0) {
            if (session->viewOffset > 0) {
                session->viewOffset = std::min(screen.scrollbackLines(),
                                                session->viewOffset + screen.scrolledLines());
            }
            if (session.get() == active()) linkHoverActive_ = false;
        }
        screen.clearScrollFlag();
        if (screen.dirty()) {
            screen.clearDirty();
            if (session.get() == active()) dirty = true;
        }
        if (screen.titleChanged()) {
            screen.clearTitleChanged();
            const std::wstring title = trimTitle(screen.title());
            if (!title.empty() && title != session->title) {
                session->title = title;
                dirty = true;
            }
        }
    }
    if (dirty) InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::focusTerminal() {
    view_ = View::Terminal;
    ensureSession();
    if (window_) {
        SetFocus(window_);
        InvalidateRect(window_, nullptr, TRUE);
    }
}

size_t TerminalPanel::receivedBytes() const {
    size_t total = 0;
    for (const auto &session : sessions_) {
        if (session && session->terminal) total += session->terminal->receivedBytes();
    }
    return total;
}

size_t TerminalPanel::writtenBytes() const {
    size_t total = 0;
    for (const auto &session : sessions_) {
        if (session && session->terminal) total += session->terminal->writtenBytes();
    }
    return total;
}

const std::string &TerminalPanel::sample() const {
    const Session *session = active();
    if (session && session->terminal) return session->terminal->sample();
    static const std::string empty;
    return empty;
}

const VtScreen &TerminalPanel::screen() const {
    const Session *session = active();
    if (session && session->terminal) return session->terminal->screen();
    static VtScreen empty(1, 1);
    return empty;
}

const std::wstring &TerminalPanel::sessionTitle(int index) const {
    static const std::wstring empty;
    if (index < 0 || index >= static_cast<int>(sessions_.size())) return empty;
    return sessions_[static_cast<size_t>(index)]->title;
}

bool TerminalPanel::sessionRunning(int index) const {
    if (index < 0 || index >= static_cast<int>(sessions_.size())) return false;
    const Session &session = *sessions_[static_cast<size_t>(index)];
    return session.terminal && session.terminal->running();
}

unsigned long TerminalPanel::sessionReadError(int index) const {
    if (index < 0 || index >= static_cast<int>(sessions_.size())) return 0;
    const Session &session = *sessions_[static_cast<size_t>(index)];
    return session.terminal ? session.terminal->lastReadError() : 0;
}

std::wstring TerminalPanel::sessionDetail(int index) const {
    if (index < 0 || index >= static_cast<int>(sessions_.size())) return {};
    const Session &session = *sessions_[static_cast<size_t>(index)];
    if (!session.terminal) return L"start=0x0 resizes=0 cwd= shell=0";
    const VtScreen &screen = session.terminal->screen();
    const std::wstring cwd = screen.currentDirectory().empty()
                                 ? session.terminal->workingDirectory()
                                 : screen.currentDirectory();
    wchar_t buffer[768]{};
    _snwprintf_s(buffer, std::size(buffer), _TRUNCATE,
                 L"start=%dx%d resizes=%d cwd=%ls shell=%d", session.terminal->startColumns(),
                 session.terminal->startRows(), session.terminal->resizeCount(), cwd.c_str(),
                 screen.shellIntegrationActive() ? 1 : 0);
    return buffer;
}

const wchar_t *TerminalPanel::viewName() const {
    switch (view_) {
        case View::Problems: return T(Str::Problems);
        case View::Output: return T(Str::Output);
        case View::DebugConsole: return T(Str::DebugConsole);
        case View::Terminal: return T(Str::Terminal);
        case View::Ports: return T(Str::Ports);
    }
    return T(Str::Terminal);
}

// ----------------------------------------------------------------- painting

void TerminalPanel::drawIcon(HDC dc, const char *name, const char *variant, const RECT &box,
                             int sizePx) {
    if (const unsigned codepoint = terminalCodicon(name)) {
        Rgba colour = theme_.iconForeground;
        if (variant) {
            if (std::strcmp(variant, "red") == 0) colour = theme_.editorErrorForeground;
            else if (std::strcmp(variant, "yellow") == 0) colour = theme_.editorWarningForeground;
            else if (std::strcmp(variant, "blue") == 0) colour = theme_.editorInfoForeground;
            else if (std::strcmp(variant, "active") == 0) colour = theme_.foreground;
        }
        nc::drawCodiconGlyph(dc, assetDir_, codepoint, sizePx, dpi_, colour, box);
        return;
    }
    nc::drawAssetIcon(dc, assetDir_, name, variant, box, sizePx, dpi_);
}

HBITMAP TerminalPanel::memoryBitmap(HDC dc, int width, int height) {
    if (memDC_ && memWidth_ == width && memHeight_ == height) return memBitmap_;
    if (memDC_) {
        if (memOld_) SelectObject(memDC_, memOld_);
        DeleteDC(memDC_);
        memDC_ = nullptr;
        memOld_ = nullptr;
    }
    if (memBitmap_) {
        DeleteObject(memBitmap_);
        memBitmap_ = nullptr;
    }
    memDC_ = CreateCompatibleDC(dc);
    if (!memDC_) return nullptr;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = std::max(1, width);
    info.bmiHeader.biHeight = -std::max(1, height);
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    memBitmap_ = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!memBitmap_) {
        DeleteDC(memDC_);
        memDC_ = nullptr;
        return nullptr;
    }
    memOld_ = SelectObject(memDC_, memBitmap_);
    memWidth_ = width;
    memHeight_ = height;
    return memBitmap_;
}

void TerminalPanel::paint(HDC dc) {
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    if (width <= 0 || height <= 0) return;

    HDC target = dc;
    if (memoryBitmap(dc, width, height)) target = memDC_;

    HBRUSH background = CreateSolidBrush(toColor(theme_.panelBackground));
    FillRect(target, &client, background);
    DeleteObject(background);

    Bounds bounds{};
    composeBounds(&bounds);
    paintHeader(target, bounds);
    if (view_ == View::Terminal) {
        paintTerminal(target, bounds);
        paintSessionList(target, bounds);
        paintScrollbar(target, bounds);
        paintFind(target, bounds);
    } else if (view_ == View::Problems) {
        paintProblems(target, bounds);
    } else if (view_ == View::Output) {
        paintOutput(target, bounds);
    } else {
        paintEmptyView(target, bounds);
    }

    if (target != dc) BitBlt(dc, 0, 0, width, height, target, 0, 0, SRCCOPY);
}

void TerminalPanel::paintHeader(HDC dc, const Bounds &bounds) {
    SetBkMode(dc, TRANSPARENT);
    const int headerHeight = bounds.header.bottom;

    // 1 px panel.border along the top, like .part.panel.bottom .composite.title.
    RECT border{0, 0, bounds.header.right, std::max(1, px(1))};
    HBRUSH borderBrush = CreateSolidBrush(toColor(theme_.panelBorder));
    FillRect(dc, &border, borderBrush);
    DeleteObject(borderBrush);

    // Composite tabs: 11 px, uppercase, no icons; 1 px active indicator inset by
    // 10 px on both sides and sitting 6 px above the bottom edge.
    HGDIOBJ previous = SelectObject(dc, headerFont_);
    for (int i = 0; i < 5; ++i) {
        Str id = Str::Problems;
        switch (i) {
            case 0: id = Str::Problems; break;
            case 1: id = Str::Output; break;
            case 2: id = Str::DebugConsole; break;
            case 3: id = Str::Terminal; break;
            default: id = Str::Ports; break;
        }
        const bool active = static_cast<int>(view_) == i;
        const bool hovered = hoverTarget_ == static_cast<int>(Target::ViewTab) && hoverIndex_ == i;
        COLORREF colour = toColor(active || hovered ? theme_.panelTitleActiveForeground
                                                    : theme_.panelTitleInactiveForeground);
        SetTextColor(dc, colour);
        std::wstring label = upperCase(T(id));
        RECT text = bounds.viewTab[i];
        text.bottom = headerHeight;
        DrawTextW(dc, label.c_str(), static_cast<int>(label.size()), &text,
                  DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        if (active) {
            const int inset = px(theme_.panelTabIndicatorInset);
            RECT indicator{bounds.viewTab[i].left + inset, headerHeight - px(6),
                           bounds.viewTab[i].right - inset, headerHeight - px(6) + std::max(1, px(1))};
            HBRUSH brush = CreateSolidBrush(toColor(theme_.panelTitleActiveBorder));
            FillRect(dc, &indicator, brush);
            DeleteObject(brush);
        }
        if (i == 0 && (errors_ + warnings_) > 0) {
            wchar_t count[16]{};
            _snwprintf_s(count, std::size(count), _TRUNCATE, L"%d", errors_ + warnings_);
            HGDIOBJ oldFont = SelectObject(dc, smallFont_);
            SIZE countSize{};
            GetTextExtentPoint32W(dc, count, static_cast<int>(wcslen(count)), &countSize);
            SelectObject(dc, oldFont);
            // Panel tab badge: .badge .badge-content (1.104 paneCompositePart.css:194-206),
            // 16 px tall, radius 10, 10 px text, left of the tab after a 4 px gap.
            const RECT anchor{bounds.viewTabLabel[i].right + px(4), 0,
                              bounds.viewTabLabel[i].right + px(4), headerHeight};
            nc::widget::paintBadge(dc, anchor, count, countSize.cx, smallFont_,
                                   nc::widget::BadgeKind::PanelTitle, theme_, dpi_, false);
        }
    }
    SelectObject(dc, previous);

    if (view_ != View::Terminal) {
        if (view_ == View::Output && bounds.actionClear.right > bounds.actionClear.left) {
            if (hoverTarget_ == static_cast<int>(Target::ActionClear)) {
                RECT box = bounds.actionClear;
                InflateRect(&box, -px(1), -px(1));
                fillRounded(dc, box,
                            toColor(blendOver(theme_.toolbarHoverBackground, theme_.panelBackground)),
                            px(5));
            }
            drawIcon(dc, "clear-all", "muted", bounds.actionClear, theme_.panelActionIconSize);
        }
        // Only the two global actions exist for the other panel views.
        if (hoverTarget_ == static_cast<int>(Target::ActionMaximize)) {
            RECT box = bounds.actionMaximize;
            InflateRect(&box, -px(1), -px(1));
            fillRounded(dc, box,
                        toColor(blendOver(theme_.toolbarHoverBackground, theme_.panelBackground)),
                        px(5));
        }
        drawIcon(dc, maximized_ ? "screen-normal" : "screen-full", "muted", bounds.actionMaximize,
                 theme_.panelActionIconSize);
        if (hoverTarget_ == static_cast<int>(Target::ActionClose)) {
            RECT box = bounds.actionClose;
            InflateRect(&box, -px(1), -px(1));
            fillRounded(dc, box,
                        toColor(blendOver(theme_.toolbarHoverBackground, theme_.panelBackground)),
                        px(5));
        }
        drawIcon(dc, "close", "muted", bounds.actionClose, theme_.panelActionIconSize);
        return;
    }

    // ---- terminal title actions ------------------------------------------
    const struct {
        Target target;
        RECT rect;
        const char *icon;
    } actions[] = {
        {Target::ActionNew, bounds.actionNew, "plus"},
        {Target::ActionKill, bounds.actionKill, "trash"},
        {Target::ActionClear, bounds.actionClear, "clear-all"},
        {Target::ActionMaximize, bounds.actionMaximize,
         maximized_ ? "screen-normal" : "screen-full"},
        {Target::ActionClose, bounds.actionClose, "close"},
    };
    for (const auto &action : actions) {
        if (action.rect.right <= action.rect.left) continue;
        const bool hovered = hoverTarget_ == static_cast<int>(action.target);
        if (hovered) {
            RECT box = action.rect;
            InflateRect(&box, -px(1), -px(1));
            fillRounded(dc, box,
                        toColor(blendOver(theme_.toolbarHoverBackground, theme_.panelBackground)),
                        px(5));
        }
        drawIcon(dc, action.icon, "muted", action.rect, theme_.panelActionIconSize);
    }

    // Chevron half of the New Terminal split button (profile dropdown).
    if (bounds.actionNewDropdown.right > bounds.actionNewDropdown.left) {
        if (hoverTarget_ == static_cast<int>(Target::ActionNewDropdown)) {
            RECT box = bounds.actionNewDropdown;
            InflateRect(&box, -px(1), -px(1));
            fillRounded(dc, box,
                        toColor(blendOver(theme_.toolbarHoverBackground, theme_.panelBackground)),
                        px(5));
        }
        const int chevron = theme_.panelActionDropdownWidth;
        drawIcon(dc, "chevron-down", "muted", bounds.actionNewDropdown, chevron);
    }

    // Separator between view actions and the panel's global actions.
    if (bounds.actionMaximize.right > 0) {
        const int x = bounds.actionMaximize.left - px(6);
        RECT separator{x, (headerHeight - px(16)) / 2, x + std::max(1, px(1)),
                       (headerHeight + px(16)) / 2};
        HBRUSH brush = CreateSolidBrush(
            toColor(blendOver(theme_.disabledForeground, theme_.panelBackground)));
        FillRect(dc, &separator, brush);
        DeleteObject(brush);
    }

    // Single terminal title item (tabs are hidden for one session).
    if (bounds.sessionPill.right > bounds.sessionPill.left) {
        const bool hovered = hoverTarget_ == static_cast<int>(Target::SessionPill);
        if (hovered) {
            RECT box = bounds.sessionPill;
            InflateRect(&box, -px(1), -px(3));
            fillRounded(dc, box,
                        toColor(blendOver(theme_.toolbarHoverBackground, theme_.panelBackground)),
                        px(5));
        }
        RECT iconBox{bounds.sessionPill.left + px(4), 0, bounds.sessionPill.left + px(20),
                     headerHeight};
        drawIcon(dc, sessions_.empty() ? "terminal" : sessions_[0]->icon, "muted", iconBox, 16);
        RECT text{bounds.sessionPill.left + px(24), 0, bounds.sessionPill.right - px(6),
                  headerHeight};
        HGDIOBJ oldFont = SelectObject(dc, uiFont_);
        SetTextColor(dc, toColor(theme_.panelTitleActiveForeground));
        const std::wstring &title = sessions_.empty() ? std::wstring() : sessions_[0]->title;
        DrawTextW(dc, title.c_str(), static_cast<int>(title.size()), &text,
                  DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        SelectObject(dc, oldFont);
    }
}

void TerminalPanel::paintProblems(HDC dc, const Bounds &bounds) {
    SetBkMode(dc, TRANSPARENT);
    if (problems_.empty()) {
        HGDIOBJ oldFont = SelectObject(dc, uiFont_);
        SetTextColor(dc, toColor(theme_.descriptionForeground));
        RECT text = bounds.body;
        text.left += px(20);
        text.right -= px(20);
        DrawTextW(dc, T(Str::NoProblems), -1, &text,
                  DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS);
        SelectObject(dc, oldFont);
        return;
    }

    HGDIOBJ oldFont = SelectObject(dc, uiFont_);
    for (int i = 0; i < bounds.problemRowCount; ++i) {
        const RECT &row = bounds.problemRow[i];
        const Problem &problem = problems_[static_cast<size_t>(i)];
        if (hoverTarget_ == static_cast<int>(Target::ProblemRow) && hoverIndex_ == i) {
            fillSolid(dc, row, toColor(theme_.listHoverBackground));
        }
        const bool isError = problem.severity == 1;
        RECT iconBox{px(12), row.top, px(12) + px(16), row.bottom};
        const char *colour = isError ? "red" : (problem.severity == 2 ? "yellow" : "blue");
        drawIcon(dc, isError ? "error" : (problem.severity == 2 ? "warning" : "info"), colour,
                 iconBox, 16);
        const int messageRight = row.right - std::min<int>(px(320), row.right / 2);
        RECT message{iconBox.right + px(8), row.top, messageRight, row.bottom};
        SetTextColor(dc, toColor(theme_.terminalForeground));
        DrawTextW(dc, problem.message.c_str(), static_cast<int>(problem.message.size()),
                  &message, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        RECT location{messageRight, row.top, row.right - px(12), row.bottom};
        SetTextColor(dc, toColor(theme_.descriptionForeground));
        const std::wstring name = [&] {
            const size_t slash = problem.file.find_last_of(L"\\/");
            return slash == std::wstring::npos ? problem.file : problem.file.substr(slash + 1);
        }();
        wchar_t position[64]{};
        _snwprintf_s(position, std::size(position), _TRUNCATE, T(Str::LnCol), problem.line,
                     problem.column);
        const std::wstring shown = name + L"  " + position;
        DrawTextW(dc, shown.c_str(), static_cast<int>(shown.size()), &location,
                  DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    SelectObject(dc, oldFont);
}

void TerminalPanel::paintOutput(HDC dc, const Bounds &bounds) {
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(dc, monoFont_);
    const int lineHeight = std::max(px(16), cellHeight_);
    const int padX = px(12);
    const int padY = px(6);
    const int areaHeight = std::max(0, static_cast<int>(bounds.body.bottom - bounds.body.top) - padY * 2);
    const int visibleRows = std::max(1, areaHeight / lineHeight);
    if (outputLines_.empty()) {
        SetTextColor(dc, toColor(theme_.descriptionForeground));
        RECT text{bounds.grid.left + padX, bounds.body.top + padY,
                  bounds.grid.right - padX, bounds.body.bottom - padY};
        const wchar_t *emptyHint = L"No output yet.";
        DrawTextW(dc, emptyHint, -1, &text, DT_SINGLELINE | DT_TOP | DT_END_ELLIPSIS);
        SelectObject(dc, oldFont);
        return;
    }

    const int total = static_cast<int>(outputLines_.size());
    const int maxOffset = std::max(0, total - visibleRows);
    outputScrollOffset_ = std::clamp(outputScrollOffset_, 0, maxOffset);
    const int endIndex = total - outputScrollOffset_;
    const int startIndex = std::max(0, endIndex - visibleRows);

    SetTextColor(dc, toColor(theme_.terminalForeground));
    for (int i = startIndex; i < endIndex; ++i) {
        const int rowIdx = i - startIndex;
        RECT row{bounds.grid.left + padX, bounds.body.top + padY + rowIdx * lineHeight,
                 bounds.grid.right - px(4), bounds.body.top + padY + (rowIdx + 1) * lineHeight};
        const std::wstring &line = outputLines_[static_cast<size_t>(i)];
        DrawTextW(dc, line.c_str(), static_cast<int>(line.size()), &row,
                  DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    SelectObject(dc, oldFont);

    if (total > visibleRows) {
        const int trackTop = bounds.scrollbar.top + px(2);
        const int trackHeight = bounds.scrollbar.bottom - px(2) - trackTop;
        if (trackHeight > 0) {
            const int thumbHeight =
                std::max(px(theme_.scrollbarMinSliderSize), trackHeight * visibleRows / total);
            const int thumbTop = trackTop + (trackHeight - thumbHeight) *
                                                (maxOffset - outputScrollOffset_) / std::max(1, maxOffset);
            RECT thumb{bounds.scrollbar.left + px(2), thumbTop, bounds.scrollbar.right - px(2),
                       thumbTop + thumbHeight};
            nc::widget::paintScrollbarThumb(dc, thumb, nc::widget::ScrollbarState::Normal,
                                            theme_.panelBackground, theme_, dpi_);
        }
    }
}

void TerminalPanel::paintEmptyView(HDC dc, const Bounds &bounds) {
    // Debug Console / Ports have no native content yet.
    (void)dc;
    (void)bounds;
}

void TerminalPanel::paintTerminal(HDC dc, const Bounds &bounds) {
    const Session *session = active();
    if (!session || !session->terminal || !session->started) {
        SetBkMode(dc, TRANSPARENT);
        HGDIOBJ oldFont = SelectObject(dc, monoFont_);
        SetTextColor(dc, toColor(theme_.terminalForeground));
        RECT text = bounds.grid;
        text.left += px(4);
        DrawTextW(dc, T(Terminal::available() ? Str::ShellStarting : Str::ConPtyUnavailable), -1,
                  &text, DT_SINGLELINE | DT_TOP | DT_END_ELLIPSIS);
        SelectObject(dc, oldFont);
        return;
    }

    const VtScreen &screen = session->terminal->screen();
    const int columns = screen.columns();
    const int rows = screen.rows();
    const int total = screen.totalLines();
    const int top = std::max(0, total - rows - session->viewOffset);
    const int left = bounds.grid.left;
    const int topY = bounds.grid.top;

    SetBkMode(dc, TRANSPARENT);

    // 1. Cell backgrounds (SGR 40-47 / 100-107 / 48;n;m).
    for (int row = 0; row < rows; ++row) {
        const int line = top + row;
        if (line >= total) break;
        const int y = topY + row * cellHeight_;
        int column = 0;
        while (column < columns) {
            const TermCell &cell = screen.lineCell(line, column);
            const bool transparent = (cell.background == 16 && !cell.bgTrue);
            if (transparent) {
                ++column;
                continue;
            }
            const uint8_t background = cell.background;
            const bool trueBackground = cell.bgTrue;
            const uint32_t trueValue = cell.trueBg;
            const int start = column;
            while (column < columns) {
                const TermCell &run = screen.lineCell(line, column);
                if (run.background != background || run.bgTrue != trueBackground ||
                    run.trueBg != trueValue) {
                    break;
                }
                ++column;
            }
            const COLORREF colour =
                trueBackground ? RGB((trueValue >> 16) & 0xFF, (trueValue >> 8) & 0xFF,
                                     trueValue & 0xFF)
                               : color256(background);
            RECT rect{left + start * cellWidth_, y, left + column * cellWidth_,
                      y + cellHeight_};
            HBRUSH brush = CreateSolidBrush(colour);
            FillRect(dc, &rect, brush);
            DeleteObject(brush);
        }
    }

    // 2. Selection. A translucent terminal.selectionBackground is flattened onto
    // the terminal background once, then used as an opaque fill.
    if (session->hasSelection) {
        int startLine = session->selAnchorLine;
        int startColumn = session->selAnchorColumn;
        int endLine = session->selFocusLine;
        int endColumn = session->selFocusColumn;
        if (endLine < startLine || (endLine == startLine && endColumn < startColumn)) {
            std::swap(startLine, endLine);
            std::swap(startColumn, endColumn);
        }
        if (endColumn == 0 && endLine > startLine) {
            --endLine;
            endColumn = columns;
        }
        const COLORREF selection =
            toColor(blendOver(theme_.terminalSelectionBackground, theme_.panelBackground));
        for (int row = 0; row < rows; ++row) {
            const int line = top + row;
            if (line < startLine || line > endLine) continue;
            int from = (line == startLine) ? startColumn : 0;
            int to = (line == endLine) ? endColumn : columns;
            from = std::clamp(from, 0, columns);
            to = std::clamp(to, 0, columns);
            if (to <= from) continue;
            RECT rect{left + from * cellWidth_, topY + row * cellHeight_,
                      left + to * cellWidth_, topY + (row + 1) * cellHeight_};
            HBRUSH brush = CreateSolidBrush(selection);
            FillRect(dc, &rect, brush);
            DeleteObject(brush);
        }
    }

    // 3. Find matches (all in view, current one highlighted differently).
    if (findOpen_ && !matches_.empty()) {
        const COLORREF current =
            toColor(blendOver(theme_.findMatchBackground, theme_.panelBackground));
        const COLORREF highlight =
            toColor(blendOver(theme_.findMatchHighlight, theme_.panelBackground));
        for (size_t i = 0; i < matches_.size(); ++i) {
            const Match &match = matches_[i];
            if (match.line < top || match.line >= top + rows) continue;
            const int row = match.line - top;
            RECT rect{left + match.start * cellWidth_, topY + row * cellHeight_,
                      left + match.end * cellWidth_, topY + (row + 1) * cellHeight_};
            HBRUSH brush = CreateSolidBrush(static_cast<int>(i) == currentMatch_ ? current
                                                                                : highlight);
            FillRect(dc, &rect, brush);
            DeleteObject(brush);
        }
    }

    // 4. Text. ASCII stays on Consolas and is drawn a run at a time; wide
    // glyphs, combining marks and astral code points are drawn cell by cell at
    // their exact column with a fallback face, because their advance width is
    // not the monospace cell width.
    auto cellColour = [this](const TermCell &cell) {
        if (cell.fgTrue) {
            return RGB((cell.trueFg >> 16) & 0xFF, (cell.trueFg >> 8) & 0xFF, cell.trueFg & 0xFF);
        }
        if (cell.foreground == 16) return toColor(theme_.terminalForeground);
        return color256(cell.foreground);
    };
    auto drawUnderline = [this, dc](int x, int width, int y, COLORREF colour) {
        RECT lineRect{x, y + cellHeight_ - px(2), x + width,
                      y + cellHeight_ - px(2) + std::max(1, px(1))};
        HBRUSH brush = CreateSolidBrush(colour);
        FillRect(dc, &lineRect, brush);
        DeleteObject(brush);
    };
    HGDIOBJ previous = SelectObject(dc, monoFont_);
    std::wstring glyph;
    std::wstring run;
    for (int row = 0; row < rows; ++row) {
        const int line = top + row;
        if (line >= total) break;
        const int y = topY + row * cellHeight_;
        int column = 0;
        while (column < columns) {
            const TermCell &cell = screen.lineCell(line, column);
            if (cell.width == 0) {  // right half of a wide glyph, already drawn
                ++column;
                continue;
            }
            const COLORREF colour = cellColour(cell);
            const bool bold = cell.bold;
            const bool underline = cell.underline;
            const bool ascii = cell.width == 1 && cell.combining == 0 &&
                               cell.codepoint >= 0x20 && cell.codepoint < 0x7F;
            if (ascii) {
                const int start = column;
                run.clear();
                while (column < columns) {
                    const TermCell &next = screen.lineCell(line, column);
                    if (next.width != 1 || next.combining != 0 || next.codepoint < 0x20 ||
                        next.codepoint >= 0x7F || cellColour(next) != colour ||
                        next.bold != bold || next.underline != underline) {
                        break;
                    }
                    run.push_back(static_cast<wchar_t>(next.codepoint));
                    ++column;
                }
                const size_t last = run.find_last_not_of(L' ');
                if (last == std::wstring::npos) continue;
                const int x = left + start * cellWidth_;
                SelectObject(dc, bold && boldMonoFont_ ? boldMonoFont_ : monoFont_);
                SetTextColor(dc, colour);
                TextOutW(dc, x, y, run.c_str(), static_cast<int>(run.size()));
                if (underline) drawUnderline(x, static_cast<int>(run.size()) * cellWidth_, y, colour);
                continue;
            }

            uint32_t codepoint = cell.codepoint == 0 ? static_cast<uint32_t>(L' ') : cell.codepoint;
            const int cells = std::max(1, static_cast<int>(cell.width));
            if (codepoint != L' ' || cell.combining != 0) {
                glyph.clear();
                appendCodepoint(glyph, codepoint);
                if (cell.combining != 0) appendCodepoint(glyph, cell.combining);
                const int x = left + column * cellWidth_;
                const int width = cells * cellWidth_;
                HFONT font = fontForCodepoint(cell.codepoint, bold);
                SelectObject(dc, font ? font : monoFont_);
                SetTextColor(dc, colour);
                RECT clip{x, y, x + width, y + cellHeight_};
                ExtTextOutW(dc, x, y, ETO_CLIPPED, &clip, glyph.c_str(),
                            static_cast<UINT>(glyph.size()), nullptr);
                if (underline) drawUnderline(x, width, y, colour);
            }
            column += cells;
        }
    }

    // 4b. Ctrl+hover link underline. The link keeps its own text colour; the
    // underline and hand cursor are the affordance (VS Code's terminal link
    // preview does not recolour the output).
    if (linkHoverActive_ && columns > 0 && linkHoverLine_ >= top &&
        linkHoverLine_ < top + rows) {
        const int row = linkHoverLine_ - top;
        const int startColumn = std::clamp(linkHoverStart_, 0, columns);
        const int endColumn = std::clamp(linkHoverEnd_, 0, columns);
        if (endColumn > startColumn) {
            const COLORREF colour = cellColour(screen.lineCell(linkHoverLine_, startColumn));
            RECT underlineRect{left + startColumn * cellWidth_,
                               topY + row * cellHeight_ + cellHeight_ - px(2),
                               left + endColumn * cellWidth_,
                               topY + row * cellHeight_ + cellHeight_ - px(2) + std::max(1, px(1))};
            HBRUSH brush = CreateSolidBrush(colour);
            FillRect(dc, &underlineRect, brush);
            DeleteObject(brush);
        }
    }

    // 5. Cursor. A filled block like xterm, hollow when the panel lost focus.
    if (session->viewOffset == 0 && screen.cursorVisible() && top + screen.cursorRow() < total &&
        columns > 0) {
        const int row = screen.cursorRow();
        // A line that just filled the last column leaves the cursor at
        // ``columns`` until the next glyph arrives (pending wrap); draw it on
        // the last cell instead of outside the grid.
        const int column = std::clamp(screen.cursorColumn(), 0, columns - 1);
        const TermCell &cursorCell = screen.lineCell(top + row, column);
        const int cursorCells =
            (cursorCell.width == 2 && column + 1 < columns) ? 2 : 1;
        RECT caret{left + column * cellWidth_, topY + row * cellHeight_,
                   left + (column + cursorCells) * cellWidth_, topY + (row + 1) * cellHeight_};
        const bool focused = GetFocus() == window_;
        if (focused) {
            HBRUSH brush = CreateSolidBrush(toColor(theme_.terminalForeground));
            FillRect(dc, &caret, brush);
            DeleteObject(brush);
            if (cursorCell.width != 0 &&
                (cursorCell.codepoint > L' ' || cursorCell.combining != 0)) {
                glyph.clear();
                appendCodepoint(glyph, cursorCell.codepoint);
                if (cursorCell.combining != 0) appendCodepoint(glyph, cursorCell.combining);
                HFONT font = fontForCodepoint(cursorCell.codepoint, false);
                SelectObject(dc, font ? font : monoFont_);
                SetTextColor(dc, toColor(theme_.panelBackground));
                RECT clip = caret;
                ExtTextOutW(dc, caret.left, caret.top, ETO_CLIPPED, &clip, glyph.c_str(),
                            static_cast<UINT>(glyph.size()), nullptr);
            }
        } else {
            HBRUSH brush = CreateSolidBrush(toColor(theme_.terminalForeground));
            FrameRect(dc, &caret, brush);
            DeleteObject(brush);
        }
    }
    SelectObject(dc, previous);
}

void TerminalPanel::paintSessionList(HDC dc, const Bounds &bounds) {
    if (!bounds.hasTabList) return;
    // 1 px border on the left (terminal.border defaults to panel.border).
    RECT border{bounds.tabList.left, bounds.tabList.top,
                bounds.tabList.left + std::max(1, px(1)), bounds.tabList.bottom};
    HBRUSH borderBrush = CreateSolidBrush(toColor(theme_.panelBorder));
    FillRect(dc, &border, borderBrush);
    DeleteObject(borderBrush);

    for (int i = 0; i < bounds.sessionRowCount; ++i) {
        const int index = bounds.sessionRowOffset + i;
        if (index < 0 || index >= static_cast<int>(sessions_.size())) break;
        const RECT &row = bounds.sessionRow[i];
        const bool activeRow = index == activeSession_;
        const bool hovered = hoverTarget_ == static_cast<int>(Target::SessionRow) &&
                             hoverIndex_ == index;
        if (activeRow) {
            HBRUSH brush = CreateSolidBrush(toColor(theme_.listActiveSelectionBackground));
            FillRect(dc, &row, brush);
            DeleteObject(brush);
            RECT marker{row.left, row.top, row.left + std::max(1, px(1)), row.bottom};
            HBRUSH markerBrush = CreateSolidBrush(toColor(theme_.terminalTabActiveBorder));
            FillRect(dc, &marker, markerBrush);
            DeleteObject(markerBrush);
        } else if (hovered) {
            HBRUSH brush = CreateSolidBrush(toColor(theme_.listHoverBackground));
            FillRect(dc, &row, brush);
            DeleteObject(brush);
        }

        RECT iconBox{row.left + px(8), row.top, row.left + px(8) + px(16), row.bottom};
        const unsigned iconCp = terminalCodicon(sessions_[static_cast<size_t>(index)]->icon);
        if (iconCp) {
            nc::drawCodiconGlyph(dc, assetDir_, iconCp, 16, dpi_,
                                 activeRow ? theme_.listActiveSelectionForeground
                                           : theme_.iconForeground,
                                 iconBox);
        } else {
            drawIcon(dc, sessions_[static_cast<size_t>(index)]->icon,
                     activeRow ? "active" : "muted", iconBox, 16);
        }
        RECT text{iconBox.right + px(4), row.top, row.right - px(4), row.bottom};
        HGDIOBJ oldFont = SelectObject(dc, uiFont_);
        SetTextColor(dc, toColor(activeRow ? theme_.listActiveSelectionForeground
                                          : theme_.terminalForeground));
        const std::wstring &title = sessions_[static_cast<size_t>(index)]->title;
        DrawTextW(dc, title.c_str(), static_cast<int>(title.size()), &text,
                  DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        SelectObject(dc, oldFont);
    }
}

void TerminalPanel::paintScrollbar(HDC dc, const Bounds &bounds) {
    const Session *session = active();
    if (!session || !session->terminal) return;
    const VtScreen &screen = session->terminal->screen();
    const int total = screen.totalLines();
    if (total <= screen.rows()) return;

    const int trackTop = bounds.scrollbar.top + px(2);
    const int trackHeight = bounds.scrollbar.bottom - px(2) - trackTop;
    if (trackHeight <= 0) return;
    const int thumbHeight =
        std::max(px(theme_.scrollbarMinSliderSize), trackHeight * screen.rows() / total);
    const int maxOffset = std::max(1, screen.scrollbackLines());
    const int fromBottom = session->viewOffset;
    const int thumbTop = trackTop + (trackHeight - thumbHeight) *
                                         (maxOffset - std::min(fromBottom, maxOffset)) / maxOffset;
    RECT thumb{bounds.scrollbar.left + px(2), thumbTop, bounds.scrollbar.right - px(2),
               thumbTop + thumbHeight};
    nc::widget::paintScrollbarThumb(dc, thumb, nc::widget::ScrollbarState::Normal,
                                    theme_.panelBackground, theme_, dpi_);
}

void TerminalPanel::paintFind(HDC dc, const Bounds &bounds) {
    if (!findOpen_ || bounds.findBox.right <= bounds.findBox.left) return;
    HBRUSH background = CreateSolidBrush(toColor(theme_.widgetBackground));
    FillRect(dc, &bounds.findBox, background);
    DeleteObject(background);
    HBRUSH border = CreateSolidBrush(toColor(theme_.widgetBorder));
    FrameRect(dc, &bounds.findBox, border);
    DeleteObject(border);

    // Input field behind the EDIT child.
    HBRUSH input = CreateSolidBrush(toColor(theme_.inputBackground));
    RECT inputRect = bounds.findEdit;
    inputRect.right = bounds.findButton[0].left - px(2);
    FillRect(dc, &inputRect, input);
    DeleteObject(input);

    const bool hoveredCase = hoverTarget_ == static_cast<int>(Target::FindCase) && hoverIndex_ == 0;
    const bool hoveredWord = hoverTarget_ == static_cast<int>(Target::FindCase) && hoverIndex_ == 1;
    const bool hoveredRegex = hoverTarget_ == static_cast<int>(Target::FindCase) && hoverIndex_ == 2;
    const bool hoveredPrev = hoverTarget_ == static_cast<int>(Target::FindPrev);
    const bool hoveredNext = hoverTarget_ == static_cast<int>(Target::FindNext);
    const bool hoveredClose = hoverTarget_ == static_cast<int>(Target::FindClose);
    const struct {
        RECT rect;
        bool hovered;
    } buttons[] = {
        {bounds.findNav[0], hoveredPrev},
        {bounds.findNav[1], hoveredNext},
        {bounds.findNav[2], hoveredClose},
    };
    for (const auto &button : buttons) {
        if (!button.hovered) continue;
        nc::gdi::fillRounded(
            dc, button.rect,
            toColor(blendOver(theme_.toolbarHoverBackground, theme_.widgetBackground)), px(5));
    }
    // Aa / ab / .* toggles: shared inputOption geometry + colours. Checked fill is
    // inputOption.activeBackground over input.background, hover is
    // inputOption.hoverBackground, and the foreground flips on light themes.
    auto drawToggle = [&](const RECT &rect, const char *icon, bool active, bool hovered) {
        const nc::widget::OptionPaint paint = nc::widget::inputOptionPaint(
            theme_, dpi_, theme_.inputBackground, active, hovered);
        if (paint.background.a > 0) {
            nc::gdi::fillRounded(dc, rect, toColor(paint.background), paint.radius);
        }
        if (paint.border.a > 0) {
            nc::gdi::frameRounded(dc, rect, toColor(paint.border), paint.radius);
        }
        const unsigned cp = terminalCodicon(icon);
        nc::drawCodiconGlyph(dc, assetDir_, cp, 16, dpi_, paint.foreground, rect);
    };
    drawToggle(bounds.findButton[0], "case-sensitive", caseSensitive_, hoveredCase);
    drawToggle(bounds.findButton[1], "whole-word", wholeWord_, hoveredWord);
    drawToggle(bounds.findButton[2], "regex", regex_, hoveredRegex);
    drawIcon(dc, "arrow-up", "muted", bounds.findNav[0], 16);
    drawIcon(dc, "arrow-down", "muted", bounds.findNav[1], 16);
    drawIcon(dc, "close", "muted", bounds.findNav[2], 16);

    HGDIOBJ oldFont = SelectObject(dc, countFont_);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, toColor(countError_ ? theme_.editorErrorForeground
                                         : theme_.descriptionForeground));
    RECT count = bounds.findCount;
    count.left += px(5);
    DrawTextW(dc, countText_.c_str(), static_cast<int>(countText_.size()), &count,
              DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    SelectObject(dc, oldFont);
}

// -------------------------------------------------------------- find widget

std::wstring TerminalPanel::findQuery() const {
    if (!edit_) return {};
    wchar_t buffer[512]{};
    const int length = GetWindowTextW(edit_, buffer, static_cast<int>(std::size(buffer)));
    if (length <= 0) return {};
    return std::wstring(buffer, static_cast<size_t>(length));
}

void TerminalPanel::openFind() {
    if (!window_) return;
    if (view_ != View::Terminal) setView(View::Terminal);
    findOpen_ = true;
    if (edit_) {
        SetWindowTextW(edit_, L"");
        updateFindGeometry();
        ShowWindow(edit_, SW_SHOW);
        SetFocus(edit_);
    }
    refreshFindMatches();
    InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::setFindQuery(const std::wstring &query) {
    if (!edit_) return;
    if (!findOpen_) openFind();
    SetWindowTextW(edit_, query.c_str());
    refreshFindMatches();
}

void TerminalPanel::closeFind() {
    if (!findOpen_) return;
    findOpen_ = false;
    if (edit_) ShowWindow(edit_, SW_HIDE);
    matches_.clear();
    currentMatch_ = -1;
    countText_.clear();
    if (window_) {
        SetFocus(window_);
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void TerminalPanel::updateFindGeometry() {
    if (!window_ || !edit_) return;
    // The widget belongs to the terminal view; switching to Problems/Output hides
    // it without discarding the query, and coming back shows it again.
    if (!findOpen_ || view_ != View::Terminal) {
        ShowWindow(edit_, SW_HIDE);
        return;
    }
    Bounds bounds{};
    composeBounds(&bounds);
    if (bounds.findEdit.right <= bounds.findEdit.left) {
        ShowWindow(edit_, SW_HIDE);
        return;
    }
    SetWindowPos(edit_, HWND_TOP, bounds.findEdit.left, bounds.findEdit.top,
                 bounds.findEdit.right - bounds.findEdit.left,
                 bounds.findEdit.bottom - bounds.findEdit.top, SWP_NOACTIVATE);
    ShowWindow(edit_, SW_SHOW);
}

void TerminalPanel::updateFindCountText() {
    countError_ = false;
    if (query_.empty()) {
        countText_.clear();
        return;
    }
    if (matches_.empty()) {
        countText_ = T(Str::TerminalNoResults);
        countError_ = true;
        return;
    }
    wchar_t buffer[64]{};
    _snwprintf_s(buffer, std::size(buffer), _TRUNCATE, T(Str::TerminalMatchCount),
                 currentMatch_ + 1, static_cast<int>(matches_.size()));
    countText_ = buffer;
}

void TerminalPanel::refreshFindMatches() {
    query_ = findQuery();
    matches_.clear();
    currentMatch_ = -1;
    const Session *session = active();
    if (!query_.empty() && session && session->terminal) {
        const VtScreen &screen = session->terminal->screen();
        const int limit = 20000;
        std::wregex expression;
        bool usableRegex = false;
        if (regex_) {
            try {
                auto flags = std::regex::ECMAScript;
                if (!caseSensitive_) flags |= std::regex::icase;
                expression = std::wregex(query_, flags);
                usableRegex = true;
            } catch (const std::regex_error &) {
                usableRegex = false;
            }
        }
        for (int line = 0; line < screen.totalLines() && static_cast<int>(matches_.size()) < limit;
             ++line) {
            std::vector<int> columnStart, columnEnd;
            const std::wstring text = screen.lineText(line, &columnStart, &columnEnd);
            if (text.empty()) continue;
            auto cellRange = [&](int start, int end) {
                // A match spans whole glyphs: take the leading column of its
                // first code unit and the trailing column of its last one.
                return Match{line, columnStart[static_cast<size_t>(start)],
                             columnEnd[static_cast<size_t>(end - 1)]};
            };
            if (regex_ && usableRegex) {
                for (std::wsregex_iterator it(text.begin(), text.end(), expression), end;
                     it != end; ++it) {
                    const int start = static_cast<int>(it->position());
                    const int finish = start + static_cast<int>(it->length());
                    if (finish <= start) continue;
                    if (wholeWord_ &&
                        ((start > 0 && isWordChar(text[static_cast<size_t>(start - 1)])) ||
                         (finish < static_cast<int>(text.size()) &&
                          isWordChar(text[static_cast<size_t>(finish)])))) {
                        continue;
                    }
                    matches_.push_back(cellRange(start, finish));
                    if (static_cast<int>(matches_.size()) >= limit) break;
                }
            } else {
                std::wstring haystack = text;
                std::wstring needle = query_;
                if (!caseSensitive_) {
                    for (wchar_t &ch : haystack) ch = std::towlower(ch);
                    for (wchar_t &ch : needle) ch = std::towlower(ch);
                }
                for (size_t position = haystack.find(needle); position != std::wstring::npos;
                     position = haystack.find(needle, position + 1)) {
                    const int start = static_cast<int>(position);
                    const int finish = start + static_cast<int>(needle.size());
                    if (wholeWord_ &&
                        ((start > 0 && isWordChar(text[static_cast<size_t>(start - 1)])) ||
                         (finish < static_cast<int>(text.size()) &&
                          isWordChar(text[static_cast<size_t>(finish)])))) {
                        continue;
                    }
                    matches_.push_back(cellRange(start, finish));
                    if (static_cast<int>(matches_.size()) >= limit) break;
                    if (position + 1 >= haystack.size()) break;
                }
            }
        }
        if (!matches_.empty()) {
            currentMatch_ = 0;
            revealMatch();
        }
    }
    updateFindCountText();
    if (window_) InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::findNext(bool forward) {
    if (matches_.empty()) return;
    const int count = static_cast<int>(matches_.size());
    currentMatch_ = (currentMatch_ + (forward ? 1 : count - 1)) % count;
    if (currentMatch_ < 0) currentMatch_ = 0;
    revealMatch();
    updateFindCountText();
    InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::revealMatch() {
    if (currentMatch_ < 0 || currentMatch_ >= static_cast<int>(matches_.size())) return;
    Session *session = active();
    if (!session) return;
    const int line = matches_[static_cast<size_t>(currentMatch_)].line;
    const int total = session->terminal->screen().totalLines();
    const int rows = std::max(1, gridRows_);
    const int top = total - rows - session->viewOffset;
    if (line < top) {
        session->viewOffset = std::clamp(total - rows - line, 0,
                                         session->terminal->screen().scrollbackLines());
    } else if (line >= top + rows) {
        session->viewOffset = std::clamp(total - rows - (line - rows + 1), 0,
                                         session->terminal->screen().scrollbackLines());
    }
}

void TerminalPanel::toggleCaseSensitive() {
    caseSensitive_ = !caseSensitive_;
    refreshFindMatches();
}

void TerminalPanel::toggleWholeWord() {
    wholeWord_ = !wholeWord_;
    refreshFindMatches();
}

void TerminalPanel::toggleRegex() {
    regex_ = !regex_;
    refreshFindMatches();
}

// --------------------------------------------------------------- selection

bool TerminalPanel::cellFromPoint(int x, int y, int *line, int *column) const {
    Bounds bounds{};
    composeBounds(&bounds);
    POINT point{x, y};
    if (!PtInRect(&bounds.grid, point)) return false;
    const Session *session = active();
    if (!session || !session->terminal) return false;
    const VtScreen &screen = session->terminal->screen();
    const int total = screen.totalLines();
    const int rows = screen.rows();
    const int top = std::max(0, total - rows - session->viewOffset);
    int columnIndex = (x - bounds.grid.left) / std::max(1, cellWidth_);
    int rowIndex = (y - bounds.grid.top) / std::max(1, cellHeight_);
    columnIndex = std::clamp(columnIndex, 0, std::max(0, screen.columns() - 1));
    rowIndex = std::clamp(rowIndex, 0, std::max(0, rows - 1));
    *line = std::clamp(top + rowIndex, 0, std::max(0, total - 1));
    *column = columnIndex;
    return true;
}

void TerminalPanel::beginSelection(int x, int y, bool extend) {
    Session *session = active();
    if (!session) return;
    int line = 0, column = 0;
    if (!cellFromPoint(x, y, &line, &column)) return;
    if (!extend || !session->hasSelection) {
        session->selAnchorLine = line;
        session->selAnchorColumn = column;
    }
    session->selFocusLine = line;
    session->selFocusColumn = column;
    session->hasSelection = true;
}

void TerminalPanel::updateSelection(int x, int y) {
    Session *session = active();
    if (!session) return;
    int line = 0, column = 0;
    if (!cellFromPoint(x, y, &line, &column)) return;
    session->selFocusLine = line;
    session->selFocusColumn = column;
    session->hasSelection = true;
    InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::selectWordAt(int line, int column) {
    Session *session = active();
    if (!session || !session->terminal) return;
    const VtScreen &screen = session->terminal->screen();
    const int columns = screen.columns();
    if (columns <= 0) return;
    auto wordAt = [&screen, line, columns](int c) {
        const TermCell &cell = screen.lineCell(line, c);
        if (cell.width == 0 || cell.codepoint == 0 || cell.codepoint > 0xFFFF) return false;
        return isWordChar(static_cast<wchar_t>(cell.codepoint));
    };
    int start = std::clamp(column, 0, columns - 1);
    if (screen.lineCell(line, start).width == 0 && start > 0) --start;  // click on the right half
    if (!wordAt(start) && start > 0) {
        // Clicking just past a word should select that word.
        --start;
        if (screen.lineCell(line, start).width == 0 && start > 0) --start;
    }
    if (!wordAt(start)) {
        session->hasSelection = false;
        return;
    }
    int from = start;
    while (from > 0) {
        int previous = from - 1;
        if (screen.lineCell(line, previous).width == 0 && previous > 0) --previous;
        if (!wordAt(previous)) break;
        from = previous;
    }
    int to = start + std::max(1, static_cast<int>(screen.lineCell(line, start).width));
    while (to < columns) {
        if (screen.lineCell(line, to).width == 0) {
            ++to;
            continue;
        }
        if (!wordAt(to)) break;
        to += std::max(1, static_cast<int>(screen.lineCell(line, to).width));
    }
    session->selAnchorLine = line;
    session->selAnchorColumn = from;
    session->selFocusLine = line;
    session->selFocusColumn = to;
    session->hasSelection = true;
    InvalidateRect(window_, nullptr, FALSE);
}

bool TerminalPanel::hasSelection() const {
    const Session *session = active();
    if (!session || !session->hasSelection) return false;
    return session->selAnchorLine != session->selFocusLine ||
           session->selAnchorColumn != session->selFocusColumn;
}

std::wstring TerminalPanel::selectionText() const {
    const Session *session = active();
    if (!session || !session->terminal) return {};
    int startLine = session->selAnchorLine;
    int startColumn = session->selAnchorColumn;
    int endLine = session->selFocusLine;
    int endColumn = session->selFocusColumn;
    if (endLine < startLine || (endLine == startLine && endColumn < startColumn)) {
        std::swap(startLine, endLine);
        std::swap(startColumn, endColumn);
    }
    const VtScreen &screen = session->terminal->screen();
    if (endColumn == 0 && endLine > startLine) {
        --endLine;
        endColumn = screen.columns();
    }
    std::wstring result;
    const int columns = screen.columns();
    for (int line = startLine; line <= endLine; ++line) {
        const int from = std::clamp((line == startLine) ? startColumn : 0, 0, columns);
        const int to = std::clamp((line == endLine) ? endColumn : columns, 0, columns);
        std::wstring piece;
        for (int column = 0; column < columns; ++column) {
            const TermCell &cell = screen.lineCell(line, column);
            if (cell.width == 0) continue;  // emitted with its left half
            const int cellCells = std::max(1, static_cast<int>(cell.width));
            // Include a double-width glyph when either half is selected, so a
            // drag that starts/ends on its right half still copies the glyph.
            if (column >= to || column + cellCells <= from) continue;
            const uint32_t codepoint = cell.codepoint == 0 ? static_cast<uint32_t>(L' ')
                                                           : cell.codepoint;
            appendCodepoint(piece, codepoint);
            if (cell.combining != 0) appendCodepoint(piece, cell.combining);
        }
        const size_t last = piece.find_last_not_of(L' ');
        if (last != std::wstring::npos) piece.resize(last + 1);
        result += piece;
        if (line != endLine) result.append(L"\r\n");
    }
    return result;
}

void TerminalPanel::clearSelection() {
    Session *session = active();
    if (!session) return;
    session->hasSelection = false;
    InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::copySelection(bool clear) {
    if (!hasSelection()) return;
    const std::wstring text = selectionText();
    if (!text.empty() && OpenClipboard(window_)) {
        EmptyClipboard();
        const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (memory) {
            void *destination = GlobalLock(memory);
            if (destination) {
                memcpy(destination, text.c_str(), bytes);
                GlobalUnlock(memory);
                SetClipboardData(CF_UNICODETEXT, memory);
            } else {
                GlobalFree(memory);
            }
        }
        CloseClipboard();
    }
    if (clear) clearSelection();
}

void TerminalPanel::paste() {
    if (!OpenClipboard(window_)) return;
    std::string text;
    if (HANDLE handle = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t *wide = static_cast<const wchar_t *>(GlobalLock(handle))) {
            text = wideToUtf8(wide);
            GlobalUnlock(handle);
        }
    }
    CloseClipboard();
    if (text.empty()) return;
    // A pasted newline must execute in cmd, which expects CR.
    std::string converted;
    converted.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
        converted.push_back(text[i] == '\n' ? '\r' : text[i]);
    }
    sendText(converted);
}

void TerminalPanel::sendText(const std::string &utf8) {
    Session *session = active();
    if (!session || !session->terminal || utf8.empty()) return;
    session->receivedInput = true;
    session->terminal->write(utf8);
    if (session->viewOffset != 0) {
        session->viewOffset = 0;
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void TerminalPanel::scrollBy(int lines) {
    Session *session = active();
    if (!session || !session->terminal) return;
    const int limit = session->terminal->screen().scrollbackLines();
    const int next = std::clamp(session->viewOffset + lines, 0, limit);
    if (next == session->viewOffset) return;
    session->viewOffset = next;
    clearHoverLink();
    InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::scrollToBottom() {
    Session *session = active();
    if (!session) return;
    if (session->viewOffset == 0) return;
    session->viewOffset = 0;
    clearHoverLink();
    InvalidateRect(window_, nullptr, FALSE);
}

// ---------------------------------------------------------------- links

// Finds the URL or file path under one cell. The grid is converted to one byte
// per column (non-ASCII cells become spaces), so a URL scanner's byte offsets
// are cell columns and wide glyphs cannot shift a highlight. URLs come from the
// editor's LinkComputer; absolute and cwd-relative Windows paths are accepted
// when they exist on disk. File URLs are left as URLs for the shell to open.
std::wstring TerminalPanel::linkAtCell(int line, int column, int *start, int *end) const {
    const Session *session = active();
    if (!session || !session->terminal) return {};
    const VtScreen &screen = session->terminal->screen();
    const int columns = screen.columns();
    if (column < 0 || column >= columns) return {};

    std::string text(static_cast<size_t>(columns), ' ');
    for (int c = 0; c < columns; ++c) {
        const TermCell &cell = screen.lineCell(line, c);
        if (cell.width == 1 && cell.codepoint >= 0x20 && cell.codepoint < 0x7F) {
            text[static_cast<size_t>(c)] = static_cast<char>(cell.codepoint);
        }
    }
    std::vector<unsigned char> covered(static_cast<size_t>(columns), 0);
    auto covers = [column](int s, int e) { return column >= s && column < e; };
    for (const EditorLink &link : nc::computeUrlLinks(text)) {
        const int s = static_cast<int>(link.start);
        const int e = static_cast<int>(link.end);
        if (s < 0 || e > columns || e <= s) continue;
        for (int c = s; c < e; ++c) covered[static_cast<size_t>(c)] = 1;
        if (covers(s, e)) {
            if (start) *start = s;
            if (end) *end = e;
            return utf8ToWide(link.target);
        }
    }

    const std::wstring cwd =
        !screen.currentDirectory().empty() ? screen.currentDirectory() : workingDirectory_;
    int i = 0;
    while (i < columns) {
        while (i < columns && text[static_cast<size_t>(i)] == ' ') ++i;
        if (i >= columns) break;
        const int tokenStart = i;
        while (i < columns) {
            const char ch = text[static_cast<size_t>(i)];
            if (ch == ' ' || ch == '"' || ch == '\'' || ch == '<' || ch == '>' || ch == '|') break;
            ++i;
        }
        int s = tokenStart;
        int e = i;
        if (e <= s) {
            ++i;
            continue;
        }
        bool overlaps = false;
        for (int c = s; c < e; ++c) {
            if (covered[static_cast<size_t>(c)]) overlaps = true;
        }
        if (overlaps) continue;
        while (s < e && (text[static_cast<size_t>(s)] == '(' ||
                         text[static_cast<size_t>(s)] == '[' ||
                         text[static_cast<size_t>(s)] == '{')) {
            ++s;
        }
        while (e > s) {
            const char last = text[static_cast<size_t>(e - 1)];
            if (last != '.' && last != ',' && last != ';' && last != ':' && last != ')' &&
                last != ']' && last != '}') {
                break;
            }
            --e;
        }
        if (e <= s) continue;
        const std::string token = text.substr(static_cast<size_t>(s), static_cast<size_t>(e - s));
        if (token.find("://") != std::string::npos) continue;
        if (token.find('\\') == std::string::npos && token.find('/') == std::string::npos &&
            token.find('.') == std::string::npos) {
            continue;
        }
        const std::wstring raw = utf8ToWide(token);
        const bool drive = raw.size() >= 3 &&
                           ((raw[0] >= L'a' && raw[0] <= L'z') ||
                            (raw[0] >= L'A' && raw[0] <= L'Z')) &&
                           raw[1] == L':' && (raw[2] == L'\\' || raw[2] == L'/');
        const bool unc = raw.rfind(L"\\\\", 0) == 0;
        std::wstring resolved = raw;
        if (!drive && !unc) {
            if (cwd.empty()) continue;
            resolved = (std::filesystem::path(cwd) / std::filesystem::path(raw))
                           .lexically_normal()
                           .wstring();
        }
        if (GetFileAttributesW(resolved.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        if (covers(s, e)) {
            if (start) *start = s;
            if (end) *end = e;
            return resolved;
        }
    }
    return {};
}

void TerminalPanel::updateHoverLink(int x, int y) {
    bool active = false;
    int line = 0;
    int start = 0;
    int end = 0;
    if ((GetKeyState(VK_CONTROL) & 0x8000) && view_ == View::Terminal &&
        hitTest(x, y).target == Target::Grid) {
        int cellLine = 0;
        int cellColumn = 0;
        if (cellFromPoint(x, y, &cellLine, &cellColumn) &&
            !linkAtCell(cellLine, cellColumn, &start, &end).empty()) {
            active = true;
            line = cellLine;
        }
    }
    if (active == linkHoverActive_ && line == linkHoverLine_ && start == linkHoverStart_ &&
        end == linkHoverEnd_) {
        return;
    }
    linkHoverActive_ = active;
    linkHoverLine_ = line;
    linkHoverStart_ = start;
    linkHoverEnd_ = end;
    if (window_) InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::clearHoverLink() {
    if (!linkHoverActive_) return;
    linkHoverActive_ = false;
    if (window_) InvalidateRect(window_, nullptr, FALSE);
}

void TerminalPanel::activateLinkAt(int x, int y) {
    int line = 0;
    int column = 0;
    if (!cellFromPoint(x, y, &line, &column)) return;
    const std::wstring target = linkAtCell(line, column);
    if (!target.empty() && linkHandler_) linkHandler_(target);
}

// ---------------------------------------------------------------- touch

int TerminalPanel::viewOffsetForTest() const {
    const Session *session = active();
    return session ? session->viewOffset : 0;
}

std::wstring TerminalPanel::wordSelectionForTest() const { return selectionText(); }

void TerminalPanel::dispatchTouchForTest(const TouchPoint *points, size_t count, long long nowMs) {
    touch_.dispatch(points, count, nowMs);
}

void TerminalPanel::rightClickAt(int x, int y) {
    const Hit hit = hitTest(x, y);
    if (hit.target != Target::Grid) return;
    // VS Code's Windows default is copyPaste: a selection is copied and
    // cleared, otherwise the clipboard is pasted.
    if (hasSelection()) {
        copySelection(true);
    } else {
        paste();
    }
}

void TerminalPanel::touchEvent(const TouchEvent &event) {
    switch (event.type) {
        case TouchEventType::Start:
            if (touch_.gesture().activeCount() == 1) {
                touchOnGrid_ = hitTest(event.x, event.y).target == Target::Grid;
                touchPanned_ = false;
                touchPanCarry_ = 0;
                touchTwoFinger_ = false;
            } else if (touch_.gesture().activeCount() == 2) {
                // A two-finger tap is the terminal's right-click gesture; a
                // moving pinch cancels it below and is a no-op. A second finger
                // added to an already-scrolling drag is not a two-finger tap.
                touchTwoFinger_ = !touchPanned_;
                touchTwoFingerX_ = event.x;
                touchTwoFingerY_ = event.y;
            }
            break;
        case TouchEventType::Pinch:
            touchTwoFinger_ = false;
            break;
        case TouchEventType::Tap:
            if (event.tapCount >= 2 && view_ == View::Terminal) {
                int line = 0;
                int column = 0;
                if (cellFromPoint(event.x, event.y, &line, &column)) {
                    if (window_) SetFocus(window_);
                    selectWordAt(line, column);
                    return;
                }
            }
            touchClickAt(event.x, event.y);
            break;
        case TouchEventType::ContextMenu:
            // Hold is the same copy/paste action as WM_RBUTTONDOWN.
            rightClickAt(event.x, event.y);
            break;
        case TouchEventType::End:
            if (touchTwoFinger_ && touch_.gesture().activeCount() == 0) {
                touchTwoFinger_ = false;
                rightClickAt(touchTwoFingerX_, touchTwoFingerY_);
            }
            break;
        case TouchEventType::Change:
            break;
    }
}

void TerminalPanel::touchPan(int, int dy) {
    touchPanned_ = true;
    touchTwoFinger_ = false;
    if (!touchOnGrid_ || dy == 0) return;
    touchPanCarry_ += dy;
    const int height = std::max(1, cellHeight_);
    const int rows = touchPanCarry_ / height;
    if (rows == 0) return;
    touchPanCarry_ -= rows * height;
    scrollBy(rows);
}

void TerminalPanel::touchClickAt(int x, int y) {
    if (!window_) return;
    const LPARAM at = MAKELPARAM(x, y);
    TouchReplayGuard replay;
    SendMessageW(window_, WM_LBUTTONDOWN, MK_LBUTTON, at);
    SendMessageW(window_, WM_LBUTTONUP, 0, at);
}

void TerminalPanel::charInput(uint32_t codepoint) {
    // A UTF-16 surrogate pair arrives as two WM_CHAR messages.
    if (codepoint >= 0xD800 && codepoint <= 0xDBFF) {
        pendingHighSurrogate_ = static_cast<wchar_t>(codepoint);
        return;
    }
    if (codepoint >= 0xDC00 && codepoint <= 0xDFFF && pendingHighSurrogate_) {
        const uint32_t high = static_cast<uint32_t>(pendingHighSurrogate_) - 0xD800;
        const uint32_t low = codepoint - 0xDC00;
        pendingHighSurrogate_ = 0;
        sendText(utf8FromCodepoint(0x10000 + (high << 10) + low));
        return;
    }
    pendingHighSurrogate_ = 0;
    sendText(utf8FromCodepoint(codepoint));
}

void TerminalPanel::keyDown(UINT key, bool ctrl, bool shift, bool alt) {
    if (ctrl && shift && key == VK_OEM_3) {
        newSession();
        return;
    }
    if (ctrl && key == VK_OEM_3) {
        PostMessageW(owner_, kTerminalPanelToggle, 0, 0);
        return;
    }
    if (view_ != View::Terminal) return;
    if (ctrl && shift && key == 'C') {
        if (hasSelection()) copySelection(false);
        return;
    }
    if (ctrl && !alt && key == 'C') {
        if (hasSelection()) {
            copySelection(true);
        } else {
            sendText("\x03");
        }
        return;
    }
    if (ctrl && !alt && key == 'V') {
        paste();
        return;
    }
    if (ctrl && !alt && !shift && key == 'F') {
        openFind();
        return;
    }
    if (ctrl && !alt && key == VK_END) {
        scrollToBottom();
        return;
    }
    if (ctrl && !alt && key == VK_HOME) {
        Session *session = active();
        if (session && session->terminal) {
            session->viewOffset = session->terminal->screen().scrollbackLines();
            InvalidateRect(window_, nullptr, FALSE);
        }
        return;
    }
    if (ctrl && alt && key == VK_PRIOR) {
        scrollBy(1);
        return;
    }
    if (ctrl && alt && key == VK_NEXT) {
        scrollBy(-1);
        return;
    }
    if (shift && key == VK_PRIOR) {
        scrollBy(std::max(1, gridRows_ - 1));
        return;
    }
    if (shift && key == VK_NEXT) {
        scrollBy(-std::max(1, gridRows_ - 1));
        return;
    }
    if (ctrl && key == VK_NEXT) {
        nextSession();
        return;
    }
    if (ctrl && key == VK_PRIOR) {
        previousSession();
        return;
    }
    if (key == VK_ESCAPE) {
        if (hasSelection()) {
            clearSelection();
            return;
        }
        if (findOpen_) {
            closeFind();
            return;
        }
    }
    // Every other Ctrl+letter goes to the shell as its ASCII control byte.
    // PSReadLine (Ctrl+R history, Ctrl+A/E line ends, Ctrl+K/U kill, Ctrl+W
    // word delete, Ctrl+Z undo, ...) and readline-style programs bind these on
    // the terminal side; swallowing them is why a PowerShell 7 session looked
    // like it had no completion/history support.
    if (ctrl && !alt && key >= 'A' && key <= 'Z') {
        sendText(std::string(1, static_cast<char>(key - 'A' + 1)));
        return;
    }
    if (ctrl && !alt && key == VK_SPACE) {
        sendText(std::string(1, '\0'));  // Ctrl+Space: PSReadLine menu complete
        return;
    }
    if (ctrl && !alt && key == VK_OEM_4) {
        sendText("\x1b");  // Ctrl+[ is Escape in readline/PSReadLine
        return;
    }
    if (shift && !ctrl && key == VK_TAB) {
        sendText("\x1b[Z");  // back-tab
        return;
    }
    // Modified cursor keys are xterm CSI 1;<modifier><direction>; Ctrl+Left/
    // Right is word movement and Shift+Left/Right extends a PSReadLine
    // selection. Sending the plain arrow made both look broken.
    if (key >= VK_LEFT && key <= VK_DOWN && (ctrl || shift) && !alt) {
        static const char *kArrows[] = {"D", "A", "C", "B"};  // left, up, right, down
        const int modifier = 1 + (shift ? 1 : 0) + (ctrl ? 4 : 0);
        sendText(std::string("\x1b[1;") + std::to_string(modifier) + kArrows[key - VK_LEFT]);
        return;
    }
    switch (key) {
        case VK_RETURN: sendText("\r"); break;
        case VK_BACK: sendText("\x7f"); break;
        case VK_TAB: sendText("\t"); break;
        case VK_ESCAPE: sendText("\x1b"); break;
        case VK_UP: sendText("\x1b[A"); break;
        case VK_DOWN: sendText("\x1b[B"); break;
        case VK_RIGHT: sendText("\x1b[C"); break;
        case VK_LEFT: sendText("\x1b[D"); break;
        case VK_HOME: sendText("\x1b[H"); break;
        case VK_END: sendText("\x1b[F"); break;
        case VK_DELETE: sendText("\x1b[3~"); break;
        case VK_INSERT: sendText("\x1b[2~"); break;
        case VK_PRIOR: sendText("\x1b[5~"); break;
        case VK_NEXT: sendText("\x1b[6~"); break;
        case VK_F1: case VK_F2: case VK_F3: case VK_F4:
        case VK_F5: case VK_F6: case VK_F7: case VK_F8:
        case VK_F9: case VK_F10: case VK_F11: case VK_F12: {
            static const char *kSequences[] = {
                "\x1bOP", "\x1bOQ", "\x1bOR", "\x1bOS", "\x1b[15~", "\x1b[17~",
                "\x1b[18~", "\x1b[19~", "\x1b[20~", "\x1b[21~", "\x1b[23~", "\x1b[24~",
            };
            sendText(kSequences[key - VK_F1]);
            break;
        }
        default: break;
    }
}

// ----------------------------------------------------------------- messages

LRESULT TerminalPanel::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (isTouchMouseMessage(msg) && isTouchPromotedMouseInput()) return 0;
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(window_, &ps);
            paint(dc);
            EndPaint(window_, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_TOUCH:
            touch_.handleTouchMessage(wParam, lParam);
            return 0;
        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
        case WM_POINTERCAPTURECHANGED:
            touch_.handlePointerMessage(msg, wParam, lParam);
            return 0;
        case WM_TIMER:
            if (wParam == kTouchInertiaTimerId) {
                touch_.tickInertia(static_cast<long long>(GetTickCount64()));
                return 0;
            }
            break;
        case WM_SIZE:
            if (memDC_) {
                if (memOld_) SelectObject(memDC_, memOld_);
                DeleteDC(memDC_);
                memDC_ = nullptr;
                memOld_ = nullptr;
            }
            if (memBitmap_) {
                DeleteObject(memBitmap_);
                memBitmap_ = nullptr;
            }
            memWidth_ = 0;
            memHeight_ = 0;
            ensureSize();
            updateFindGeometry();
            InvalidateRect(window_, nullptr, TRUE);
            return 0;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            if (msg == WM_KILLFOCUS) clearHoverLink();
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                POINT point{};
                GetCursorPos(&point);
                ScreenToClient(window_, &point);
                const Hit hit = hitTest(point.x, point.y);
                const bool text = hit.target == Target::Grid;
                if (text && (GetKeyState(VK_CONTROL) & 0x8000)) {
                    int line = 0, column = 0;
                    if (cellFromPoint(point.x, point.y, &line, &column) &&
                        !linkAtCell(line, column).empty()) {
                        SetCursor(LoadCursorW(nullptr, IDC_HAND));
                        return TRUE;
                    }
                }
                SetCursor(LoadCursorW(nullptr, text ? IDC_IBEAM : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE: {
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            if (selecting_) {
                clearHoverLink();
                updateSelection(x, y);
                return 0;
            }
            const Hit hit = hitTest(x, y);
            const int target = static_cast<int>(hit.target);
            if (target != hoverTarget_ || hit.index != hoverIndex_) {
                hoverTarget_ = target;
                hoverIndex_ = hit.index;
                InvalidateRect(window_, nullptr, FALSE);
            }
            updateHoverLink(x, y);
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
            TrackMouseEvent(&track);
            return 0;
        }
        case WM_MOUSELEAVE:
            clearHoverLink();
            if (hoverTarget_ != -1) {
                hoverTarget_ = -1;
                hoverIndex_ = -1;
                InvalidateRect(window_, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            SetFocus(window_);
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            const Hit hit = hitTest(x, y);
            if (hit.target == Target::Grid && (GetKeyState(VK_CONTROL) & 0x8000)) {
                activateLinkAt(x, y);
                return 0;
            }
            switch (hit.target) {
                case Target::ViewTab: setView(static_cast<View>(hit.index)); break;
                case Target::ActionNew: newSession(); break;
                case Target::ActionNewDropdown: showNewTerminalMenu(); break;
                case Target::ActionKill: killActiveSession(); break;
                case Target::ActionClear:
                    if (view_ == View::Output) clearOutput();
                    else clearActiveSession();
                    break;
                case Target::ActionMaximize:
                    if (actionHandler_) {
                        actionHandler_(maximized_ ? PanelAction::Restore : PanelAction::Maximize);
                    }
                    break;
                case Target::ActionClose:
                    if (actionHandler_) actionHandler_(PanelAction::Close);
                    break;
                case Target::SessionPill: focusTerminal(); break;
                case Target::SessionRow: setActiveSession(hit.index); break;
                case Target::ProblemRow:
                    if (problemHandler_) problemHandler_(hit.index);
                    break;
                case Target::Grid:
                    beginSelection(x, y, false);
                    selecting_ = true;
                    SetCapture(window_);
                    InvalidateRect(window_, nullptr, FALSE);
                    break;
                case Target::Scrollbar: {
                    Bounds bounds{};
                    composeBounds(&bounds);
                    const int height =
                        std::max<int>(1, bounds.scrollbar.bottom - bounds.scrollbar.top);
                    const double ratio =
                        std::clamp(static_cast<double>(y - bounds.scrollbar.top) / height, 0.0, 1.0);
                    if (view_ == View::Output) {
                        const int maxOffset =
                            std::max(0, static_cast<int>(outputLines_.size()) - 1);
                        outputScrollOffset_ =
                            std::clamp(static_cast<int>((1.0 - ratio) * maxOffset), 0, maxOffset);
                        InvalidateRect(window_, nullptr, FALSE);
                        break;
                    }
                    Session *session = active();
                    if (session && session->terminal) {
                        const int limit = session->terminal->screen().scrollbackLines();
                        session->viewOffset =
                            std::clamp(static_cast<int>((1.0 - ratio) * limit), 0, limit);
                        InvalidateRect(window_, nullptr, FALSE);
                    }
                    break;
                }
                case Target::FindCase:
                    if (hit.index == 0) toggleCaseSensitive();
                    else if (hit.index == 1) toggleWholeWord();
                    else toggleRegex();
                    break;
                case Target::FindPrev: findNext(false); break;
                case Target::FindNext: findNext(true); break;
                case Target::FindClose: closeFind(); break;
                default: break;
            }
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            const Hit hit = hitTest(x, y);
            if (hit.target == Target::Grid) {
                int line = 0, column = 0;
                if (cellFromPoint(x, y, &line, &column)) selectWordAt(line, column);
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (selecting_) {
                selecting_ = false;
                ReleaseCapture();
            }
            return 0;
        case WM_RBUTTONDOWN:
            rightClickAt(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_MBUTTONDOWN: {
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            const Hit hit = hitTest(x, y);
            if (hit.target == Target::SessionRow) {
                setActiveSession(hit.index);
                killActiveSession();
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(window_, &point);
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (delta == 0) return 0;
            const int step = delta > 0 ? 3 : -3;
            const Hit hit = hitTest(point.x, point.y);
            if (hit.target == Target::SessionRow) {
                const int maxOffset = std::max(0, static_cast<int>(sessions_.size()) - 1);
                tabListOffset_ = std::clamp(tabListOffset_ - step, 0, maxOffset);
                InvalidateRect(window_, nullptr, FALSE);
            } else if (view_ == View::Output) {
                const int maxOffset = std::max(0, static_cast<int>(outputLines_.size()) - 1);
                outputScrollOffset_ = std::clamp(outputScrollOffset_ + step, 0, maxOffset);
                InvalidateRect(window_, nullptr, FALSE);
            } else {
                scrollBy(step);
            }
            return 0;
        }
        case WM_KEYDOWN: {
            const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
            if (wParam == VK_CONTROL || wParam == VK_LCONTROL || wParam == VK_RCONTROL) {
                POINT point{};
                GetCursorPos(&point);
                ScreenToClient(window_, &point);
                updateHoverLink(point.x, point.y);
            }
            keyDown(static_cast<UINT>(wParam), ctrl, shift, alt);
            return 0;
        }
        case WM_KEYUP:
            if (wParam == VK_CONTROL || wParam == VK_LCONTROL || wParam == VK_RCONTROL) {
                POINT point{};
                GetCursorPos(&point);
                ScreenToClient(window_, &point);
                updateHoverLink(point.x, point.y);
                return 0;
            }
            break;
        case WM_CHAR: {
            const uint32_t codepoint = static_cast<uint32_t>(wParam);
            if (codepoint < 0x20) return 0;
            if (codepoint == 0x7F) return 0;
            charInput(codepoint);
            return 0;
        }
        case WM_COMMAND:
            if (reinterpret_cast<HWND>(lParam) == edit_ && HIWORD(wParam) == EN_CHANGE) {
                refreshFindMatches();
                return 0;
            }
            break;
        case WM_CTLCOLOREDIT:
            if (reinterpret_cast<HWND>(lParam) == edit_) {
                HDC dc = reinterpret_cast<HDC>(wParam);
                SetTextColor(dc, toColor(theme_.inputForeground));
                SetBkColor(dc, toColor(theme_.inputBackground));
                if (!editBrush_) {
                    editBrush_ = CreateSolidBrush(toColor(theme_.inputBackground));
                }
                return reinterpret_cast<LRESULT>(editBrush_);
            }
            break;
        case WM_DESTROY:
            touch_.detach();
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window_, msg, wParam, lParam);
}

}  // namespace nc
