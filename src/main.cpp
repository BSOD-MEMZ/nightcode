// NightCode - prototype shell.
//
// Vertical slice of the plan documented in docs/:
//   * Win32 window, no UI framework, no Chromium
//   * Scintilla + Lexilla as the text engine (reused, not rewritten)
//   * Theme loaded from a VS Code color theme JSON (colors + tokenColors)
//   * Native autocomplete through SCI_AUTOCSHOW
//   * Multi-cursor (Ctrl+D) through Scintilla's built-in selection API
//   * Direct2D chrome: activity bar, sidebar, tab strip, status bar
//
// Build: see build.ps1
#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlwapi.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_set>
#include <vector>

#include "Scintilla.h"
#include "SciLexer.h"
#include "ILexer.h"
#include "Lexilla.h"
#include "findbar.hpp"
#include "search.hpp"
#include "syntax.hpp"
#include "theme.hpp"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "comctl32.lib")

namespace {

// ---------------------------------------------------------------- globals

HINSTANCE g_instance = nullptr;
HWND g_main = nullptr;
HWND g_editor = nullptr;

ID2D1Factory *g_d2dFactory = nullptr;
IDWriteFactory *g_dwFactory = nullptr;
ID2D1HwndRenderTarget *g_renderTarget = nullptr;
ID2D1SolidColorBrush *g_brush = nullptr;

IDWriteTextFormat *g_fmtUi = nullptr;
IDWriteTextFormat *g_fmtUiBold = nullptr;
IDWriteTextFormat *g_fmtSection = nullptr;

nc::Theme g_theme;
int g_dpi = 96;
bool g_diag = false;
bool g_dirty = false;
bool g_demoFind = false;
bool g_demoSearch = false;
nc::FindBar g_findBar;

void writeDiagnostics(const std::wstring &path);

std::wstring g_filePath;
std::wstring g_fileName = L"untitled";
std::vector<std::wstring> g_treeEntries;
int g_selectedTreeRow = 0;
std::vector<nc::SearchMatch> g_searchResults;
bool g_showingResults = false;
std::wstring g_statusMessage;
int g_statusLine = 1;
int g_statusColumn = 1;

// Logical px -> device px.
inline int S(int px) { return MulDiv(px, g_dpi, 96); }
inline float D(float px) { return px * 96.0f / static_cast<float>(g_dpi); }

D2D1_COLOR_F toD2D(nc::Rgba c) {
    return D2D1::ColorF(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f);
}

std::string narrow(const std::wstring &w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0,
                                nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr,
                        nullptr);
    return out;
}

std::wstring widen(const std::string &s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

// ---------------------------------------------------------------- layout

struct Layout {
    RECT activityBar;
    RECT sidebar;
    RECT tabStrip;
    RECT editor;
    RECT statusBar;
};

Layout computeLayout(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    Layout l{};
    l.activityBar = {0, 0, S(g_theme.activityBarWidth), rc.bottom - S(g_theme.statusBarHeight)};
    l.sidebar = {l.activityBar.right, 0, l.activityBar.right + S(g_theme.sideBarWidth),
                 rc.bottom - S(g_theme.statusBarHeight)};
    l.tabStrip = {l.sidebar.right, 0, rc.right, S(g_theme.tabHeight)};
    l.editor = {l.sidebar.right, l.tabStrip.bottom, rc.right,
                rc.bottom - S(g_theme.statusBarHeight)};
    l.statusBar = {0, rc.bottom - S(g_theme.statusBarHeight), rc.right, rc.bottom};
    return l;
}

// ---------------------------------------------------------------- Direct2D

IDWriteTextFormat *makeFormat(const wchar_t *family, float sizeDip, DWRITE_FONT_WEIGHT weight) {
    IDWriteTextFormat *fmt = nullptr;
    if (FAILED(g_dwFactory->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL, sizeDip, L"zh-CN",
                                             &fmt))) {
        return nullptr;
    }
    fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    return fmt;
}

void rebuildTextFormats() {
    if (g_fmtUi) g_fmtUi->Release();
    if (g_fmtUiBold) g_fmtUiBold->Release();
    if (g_fmtSection) g_fmtSection->Release();
    g_fmtUi = makeFormat(L"Segoe UI", static_cast<float>(g_theme.uiFontSizePx),
                         DWRITE_FONT_WEIGHT_NORMAL);
    g_fmtUiBold = makeFormat(L"Segoe UI", static_cast<float>(g_theme.uiFontSizePx),
                             DWRITE_FONT_WEIGHT_SEMI_BOLD);
    g_fmtSection = makeFormat(L"Segoe UI", static_cast<float>(g_theme.uiFontSizePx - 2),
                              DWRITE_FONT_WEIGHT_BOLD);
}

bool ensureRenderTarget(HWND hwnd) {
    if (g_renderTarget) {
        D2D1_SIZE_U size = g_renderTarget->GetPixelSize();
        RECT rc;
        GetClientRect(hwnd, &rc);
        if (static_cast<UINT>(rc.right - rc.left) != size.width ||
            static_cast<UINT>(rc.bottom - rc.top) != size.height) {
            g_renderTarget->Resize(
                D2D1::SizeU(static_cast<UINT32>(rc.right - rc.left),
                            static_cast<UINT32>(rc.bottom - rc.top)));
        }
        return true;
    }

    RECT rc;
    GetClientRect(hwnd, &rc);
    D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT32>(rc.right - rc.left),
                                   static_cast<UINT32>(rc.bottom - rc.top));
    if (size.width == 0 || size.height == 0) return false;

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        static_cast<float>(g_dpi), static_cast<float>(g_dpi));
    D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps =
        D2D1::HwndRenderTargetProperties(hwnd, size, D2D1_PRESENT_OPTIONS_NONE);

    if (FAILED(g_d2dFactory->CreateHwndRenderTarget(props, hwndProps, &g_renderTarget))) {
        return false;
    }
    if (FAILED(g_renderTarget->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White),
                                                     &g_brush))) {
        return false;
    }
    return true;
}

void discardRenderTarget() {
    if (g_brush) {
        g_brush->Release();
        g_brush = nullptr;
    }
    if (g_renderTarget) {
        g_renderTarget->Release();
        g_renderTarget = nullptr;
    }
}

void fillRect(const RECT &r, nc::Rgba color) {
    g_brush->SetColor(toD2D(color));
    g_renderTarget->FillRectangle(
        D2D1::RectF(static_cast<float>(r.left), static_cast<float>(r.top),
                    static_cast<float>(r.right), static_cast<float>(r.bottom)),
        g_brush);
}

void fillRound(const RECT &r, nc::Rgba color, float radiusDip) {
    g_brush->SetColor(toD2D(color));
    g_renderTarget->FillRoundedRectangle(
        D2D1::RoundedRect(
            D2D1::RectF(static_cast<float>(r.left), static_cast<float>(r.top),
                        static_cast<float>(r.right), static_cast<float>(r.bottom)),
            radiusDip, radiusDip),
        g_brush);
}

void drawText(const std::wstring &text, IDWriteTextFormat *fmt, nc::Rgba color, float x, float y,
              float w, float h) {
    if (!fmt || text.empty()) return;
    g_brush->SetColor(toD2D(color));
    g_renderTarget->DrawText(text.c_str(), static_cast<UINT32>(text.size()), fmt,
                             D2D1::RectF(x, y, x + w, y + h), g_brush,
                             D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void drawIcon(int which, const RECT &box, nc::Rgba color) {
    g_brush->SetColor(toD2D(color));
    const float cx = (box.left + box.right) * 0.5f;
    const float cy = (box.top + box.bottom) * 0.5f;
    const float s = D(9);

    switch (which) {
        case 0: {  // files: two stacked sheets
            D2D1_ROUNDED_RECT sheet = D2D1::RoundedRect(
                D2D1::RectF(cx - s, cy - s * 0.9f, cx + s * 0.5f, cy + s * 0.9f), D(1), D(1));
            g_renderTarget->DrawRoundedRectangle(sheet, g_brush, D(1.2f));
            D2D1_ROUNDED_RECT back = D2D1::RoundedRect(
                D2D1::RectF(cx - s * 0.5f, cy - s * 0.5f, cx + s, cy + s * 1.0f), D(1), D(1));
            g_renderTarget->DrawRoundedRectangle(back, g_brush, D(1.2f));
            break;
        }
        case 1: {  // search
            g_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx - D(1), cy - D(1)), s * 0.8f, s * 0.8f),
                                        g_brush, D(1.3f));
            g_renderTarget->DrawLine(D2D1::Point2F(cx + s * 0.35f, cy + s * 0.35f),
                                     D2D1::Point2F(cx + s * 0.95f, cy + s * 0.95f), g_brush, D(1.3f));
            break;
        }
        case 2: {  // source control: two nodes + branch line
            g_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx - s * 0.55f, cy - s * 0.55f), D(2), D(2)),
                                        g_brush, D(1.2f));
            g_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx + s * 0.55f, cy - s * 0.55f), D(2), D(2)),
                                        g_brush, D(1.2f));
            g_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx - s * 0.55f, cy + s * 0.55f), D(2), D(2)),
                                        g_brush, D(1.2f));
            g_renderTarget->DrawLine(D2D1::Point2F(cx - s * 0.55f, cy - s * 0.3f),
                                     D2D1::Point2F(cx - s * 0.55f, cy + s * 0.3f), g_brush, D(1.2f));
            g_renderTarget->DrawLine(D2D1::Point2F(cx - s * 0.55f, cy - s * 0.55f),
                                     D2D1::Point2F(cx + s * 0.55f, cy - s * 0.55f), g_brush, D(1.2f));
            break;
        }
        case 3: {  // run: triangle
            D2D1_POINT_2F a = D2D1::Point2F(cx - s * 0.5f, cy - s * 0.7f);
            D2D1_POINT_2F b = D2D1::Point2F(cx + s * 0.75f, cy);
            D2D1_POINT_2F c = D2D1::Point2F(cx - s * 0.5f, cy + s * 0.7f);
            ID2D1PathGeometry *path = nullptr;
            if (SUCCEEDED(g_d2dFactory->CreatePathGeometry(&path)) && path) {
                ID2D1GeometrySink *sink = nullptr;
                if (SUCCEEDED(path->Open(&sink)) && sink) {
                    sink->BeginFigure(a, D2D1_FIGURE_BEGIN_FILLED);
                    sink->AddLine(b);
                    sink->AddLine(c);
                    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    sink->Close();
                    g_renderTarget->FillGeometry(path, g_brush);
                    sink->Release();
                }
                path->Release();
            }
            break;
        }
        default: {  // settings: ring + tick
            g_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), s * 0.7f, s * 0.7f),
                                        g_brush, D(1.3f));
            g_renderTarget->DrawLine(D2D1::Point2F(cx, cy - s * 0.7f),
                                     D2D1::Point2F(cx, cy - s * 1.1f), g_brush, D(1.3f));
            g_renderTarget->DrawLine(D2D1::Point2F(cx, cy + s * 0.7f),
                                     D2D1::Point2F(cx, cy + s * 1.1f), g_brush, D(1.3f));
            break;
        }
    }
}

// ---------------------------------------------------------------- editor setup

void setStyleFontSize(int style, int pixelSize) {
    // Scintilla wants hundredths of a point.
    int hundredths = MulDiv(pixelSize, 7200, g_dpi);
    SendMessageW(g_editor, SCI_STYLESETSIZEFRACTIONAL, static_cast<WPARAM>(style),
                 static_cast<LPARAM>(hundredths));
}

void applyThemeToEditor() {
    if (!g_editor) return;

    SendMessageW(g_editor, SCI_STYLESETFONT, STYLE_DEFAULT,
                 reinterpret_cast<LPARAM>(g_theme.editorFont.c_str()));
    setStyleFontSize(STYLE_DEFAULT, g_theme.editorFontSizePx);
    SendMessageW(g_editor, SCI_STYLECLEARALL, 0, 0);

    const std::string &fontName = g_theme.editorFont;
    for (int style = 0; style < nc::kStyleCount; ++style) {
        SendMessageW(g_editor, SCI_STYLESETFONT, static_cast<WPARAM>(style),
                     reinterpret_cast<LPARAM>(fontName.c_str()));
        setStyleFontSize(style, g_theme.editorFontSizePx);
    }

    for (int style = 0; style < nc::kStyleCount; ++style) {
        nc::TokenRole role = nc::roleForCppStyle(style);
        const nc::TokenStyle &t = g_theme.token(role);
        SendMessageW(g_editor, SCI_STYLESETFORE, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(t.foreground.colorref()));
        SendMessageW(g_editor, SCI_STYLESETBACK, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(g_theme.editorBackground.colorref()));
        SendMessageW(g_editor, SCI_STYLESETITALIC, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(t.italic ? 1 : 0));
        SendMessageW(g_editor, SCI_STYLESETBOLD, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(t.bold ? 1 : 0));
        SendMessageW(g_editor, SCI_STYLESETUNDERLINE, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(t.underline ? 1 : 0));
    }

    // Line number margin.
    SendMessageW(g_editor, SCI_STYLESETFORE, STYLE_LINENUMBER,
                 static_cast<LPARAM>(g_theme.lineNumberForeground.colorref()));
    SendMessageW(g_editor, SCI_STYLESETBACK, STYLE_LINENUMBER,
                 static_cast<LPARAM>(g_theme.editorBackground.colorref()));
    SendMessageW(g_editor, SCI_STYLESETFONT, STYLE_LINENUMBER,
                 reinterpret_cast<LPARAM>(fontName.c_str()));
    setStyleFontSize(STYLE_LINENUMBER, g_theme.editorFontSizePx);

    // Selection / caret / current line colours (Scintilla 5 element API).
    auto setElement = [](int element, nc::Rgba c) {
        uint32_t value = (static_cast<uint32_t>(c.a) << 24) | c.colorref();
        SendMessageW(g_editor, SCI_SETELEMENTCOLOUR, static_cast<WPARAM>(element),
                     static_cast<LPARAM>(value));
    };
    setElement(SC_ELEMENT_SELECTION_BACK, g_theme.selectionBackground);
    setElement(SC_ELEMENT_SELECTION_TEXT, g_theme.editorForeground);
    setElement(SC_ELEMENT_CARET, g_theme.editorForeground);
    setElement(SC_ELEMENT_CARET_LINE_BACK, g_theme.currentLineBackground);
    // Completion list colours: this is what makes the popup look like VSCode's
    // widget instead of an unstyled Win32 listbox.
    setElement(SC_ELEMENT_LIST, g_theme.editorForeground);
    setElement(SC_ELEMENT_LIST_BACK, g_theme.widgetBackground);
    setElement(SC_ELEMENT_LIST_SELECTED, g_theme.listActiveSelectionForeground);
    setElement(SC_ELEMENT_LIST_SELECTED_BACK, g_theme.listActiveSelectionBackground);

    // Calltip uses widget colours.
    SendMessageW(g_editor, SCI_CALLTIPSETBACK,
                 static_cast<WPARAM>(g_theme.widgetBackground.colorref()), 0);
    SendMessageW(g_editor, SCI_CALLTIPSETFORE,
                 static_cast<WPARAM>(g_theme.editorForeground.colorref()), 0);

    InvalidateRect(g_editor, nullptr, TRUE);
}

void setupLexer() {
    Scintilla::ILexer5 *lexer = ::CreateLexer("cpp");
    if (lexer) {
        SendMessageW(g_editor, SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(lexer));
    }

    static const char kKeywords[] =
        "alignas alignof and and_eq asm auto bitand bitor bool break case catch char char8_t "
        "char16_t char32_t class compl concept const consteval constexpr constinit const_cast "
        "continue co_await co_return co_yield decltype default delete do double dynamic_cast "
        "else enum explicit export extern false float for friend goto if inline int long mutable "
        "namespace new noexcept not not_eq nullptr operator or or_eq private protected public "
        "register reinterpret_cast requires return short signed sizeof static static_assert "
        "static_cast struct switch template this thread_local throw true try typedef typeid "
        "typename union unsigned using virtual void volatile wchar_t while xor xor_eq "
        "override final import module";

    static const char kTypes[] =
        "std string vector map set unordered_map unordered_set shared_ptr unique_ptr weak_ptr "
        "optional variant tuple array deque list forward_list size_t int8_t int16_t int32_t "
        "int64_t uint8_t uint16_t uint32_t uint64_t intptr_t uintptr_t FILE HANDLE HWND HINSTANCE "
        "LPCWSTR LPSTR DWORD UINT BOOL RECT POINT";

    SendMessageW(g_editor, SCI_SETKEYWORDS, 0, reinterpret_cast<LPARAM>(kKeywords));
    SendMessageW(g_editor, SCI_SETKEYWORDS, 1, reinterpret_cast<LPARAM>(kTypes));
}

void configureEditor() {
    // Text rendering technology. DirectWrite gives crisper glyphs and proper
    // ligatures but costs ~21 MB of baseline working set (measured on Win10 x64);
    // GDI matches Notepad4's footprint. NIGHTCODE_GDI=1 selects the cheap path.
    const bool useGdi = std::getenv("NIGHTCODE_GDI") != nullptr;
    SendMessageW(g_editor, SCI_SETTECHNOLOGY,
                 useGdi ? SC_TECHNOLOGY_DEFAULT : SC_TECHNOLOGY_DIRECTWRITE, 0);
    setupLexer();

    SendMessageW(g_editor, SCI_SETCODEPAGE, SC_CP_UTF8, 0);
    SendMessageW(g_editor, SCI_SETTABWIDTH, 4, 0);
    SendMessageW(g_editor, SCI_SETUSETABS, 0, 0);
    SendMessageW(g_editor, SCI_SETINDENT, 4, 0);
    SendMessageW(g_editor, SCI_SETTABINDENTS, 1, 0);
    SendMessageW(g_editor, SCI_SETBACKSPACEUNINDENTS, 1, 0);
    SendMessageW(g_editor, SCI_SETWRAPMODE, SC_WRAP_NONE, 0);

    SendMessageW(g_editor, SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
    SendMessageW(g_editor, SCI_SETMARGINWIDTHN, 0, S(56));
    SendMessageW(g_editor, SCI_SETMARGINLEFT, 0, S(8));
    SendMessageW(g_editor, SCI_SETMARGINRIGHT, 0, S(8));
    SendMessageW(g_editor, SCI_SETINDENTATIONGUIDES, 1, 0);
    SendMessageW(g_editor, SCI_SETCARETWIDTH, 2, 0);
    SendMessageW(g_editor, SCI_SETCARETSTYLE, CARETSTYLE_LINE, 0);

    // Multiple selections: the VSCode "feel" upgrade that costs almost nothing.
    SendMessageW(g_editor, SCI_SETMULTIPLESELECTION, 1, 0);
    SendMessageW(g_editor, SCI_SETADDITIONALSELECTIONTYPING, 1, 0);
    SendMessageW(g_editor, SCI_SETADDITIONALCARETSBLINK, 1, 0);
    SendMessageW(g_editor, SCI_SETADDITIONALCARETSVISIBLE, 1, 0);
    SendMessageW(g_editor, SCI_SETSELECTIONMODE, SC_SEL_STREAM, 0);

    SendMessageW(g_editor, SCI_AUTOCSETSEPARATOR, '\n', 0);
    SendMessageW(g_editor, SCI_AUTOCSETIGNORECASE, 1, 0);
    SendMessageW(g_editor, SCI_AUTOCSETMAXHEIGHT, 10, 0);
    SendMessageW(g_editor, SCI_AUTOCSETMAXWIDTH, 0, 0);
    SendMessageW(g_editor, SCI_AUTOCSETFILLUPS, 0, reinterpret_cast<LPARAM>("([{"));

    applyThemeToEditor();
}

// ---------------------------------------------------------------- commands

std::string documentText() {
    size_t len = static_cast<size_t>(SendMessageW(g_editor, SCI_GETLENGTH, 0, 0));
    std::string buffer(len + 1, '\0');
    SendMessageW(g_editor, SCI_GETTEXT, static_cast<WPARAM>(len + 1),
                 reinterpret_cast<LPARAM>(buffer.data()));
    buffer.resize(len);
    return buffer;
}

bool isWordChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

void showAutocomplete() {
    std::string text = documentText();
    std::unordered_set<std::string> seen;
    std::vector<std::string> words;
    words.reserve(4096);

    auto add = [&](const std::string &w) {
        if (w.size() < 2 || w.size() > 64) return;
        if (words.size() > 4000) return;
        if (seen.insert(w).second) words.push_back(w);
    };

    std::string current;
    for (char c : text) {
        if (isWordChar(c)) {
            current.push_back(c);
        } else {
            if (!current.empty()) add(current);
            current.clear();
        }
    }
    if (!current.empty()) add(current);

    for (const char *kw : {"return", "const", "static", "struct", "class", "namespace",
                           "template", "typename", "void", "int", "char", "bool", "auto",
                           "constexpr", "for", "while", "switch", "case", "break", "continue"}) {
        add(kw);
    }

    if (words.empty()) return;
    std::sort(words.begin(), words.end());

    std::string list;
    for (const auto &w : words) {
        list += w;
        list.push_back('\n');
    }

    // Prefix length = word characters immediately before the caret.
    Sci_Position pos = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    Sci_Position start = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(pos), 1));
    int prefix = static_cast<int>(pos - start);

    SendMessageW(g_editor, SCI_AUTOCSHOW, static_cast<WPARAM>(prefix),
                 reinterpret_cast<LPARAM>(list.c_str()));
}

void addNextOccurrence() {
    Sci_Position selStart = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0));
    Sci_Position selEnd = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0));

    if (selStart == selEnd) {
        Sci_Position pos = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
        Sci_Position wordStart = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(pos), 1));
        Sci_Position wordEnd = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_WORDENDPOSITION, static_cast<WPARAM>(pos), 1));
        if (wordStart == wordEnd) return;
        SendMessageW(g_editor, SCI_SETSEL, static_cast<WPARAM>(wordStart),
                     static_cast<LPARAM>(wordEnd));
        selStart = wordStart;
        selEnd = wordEnd;
    }

    std::string needle;
    needle.resize(static_cast<size_t>(selEnd - selStart));
    {
        Sci_TextRangeFull range{};
        range.chrg.cpMin = selStart;
        range.chrg.cpMax = selEnd;
        range.lpstrText = needle.data();
        SendMessageW(g_editor, SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&range));
    }
    if (needle.empty()) return;

    // Search forward from the end of the last selection.
    size_t count = static_cast<size_t>(SendMessageW(g_editor, SCI_GETSELECTIONS, 0, 0));
    Sci_Position from = selEnd;
    for (size_t k = 0; k < count; ++k) {
        Sci_Position e = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETSELECTIONNEND, static_cast<WPARAM>(k), 0));
        if (e > from) from = e;
    }

    size_t len = static_cast<size_t>(SendMessageW(g_editor, SCI_GETLENGTH, 0, 0));
    SendMessageW(g_editor, SCI_SETTARGETSTART, static_cast<WPARAM>(from), 0);
    SendMessageW(g_editor, SCI_SETTARGETEND, static_cast<WPARAM>(len), 0);
    Sci_Position found = static_cast<Sci_Position>(SendMessageW(
        g_editor, SCI_SEARCHINTARGET, static_cast<WPARAM>(needle.size()),
        reinterpret_cast<LPARAM>(needle.c_str())));

    if (found < 0) return;
    SendMessageW(g_editor, SCI_ADDSELECTION, static_cast<WPARAM>(found),
                 static_cast<LPARAM>(found + static_cast<Sci_Position>(needle.size())));
    SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
}

// ---------------------------------------------------------------- painting

void paintActivityBar(const Layout &l) {
    fillRect(l.activityBar, g_theme.activityBarBackground);

    const int iconCount = 5;
    const int iconSize = S(48);
    for (int k = 0; k < iconCount; ++k) {
        RECT box = {l.activityBar.left, l.activityBar.top + k * iconSize, l.activityBar.right,
                    l.activityBar.top + (k + 1) * iconSize};
        nc::Rgba tint = (k == 0) ? g_theme.statusBarForeground : nc::Rgba{133, 133, 133, 255};
        drawIcon(k, box, tint);
        if (k == 0) {
            // 2px active indicator, exactly like VS Code.
            RECT indicator = {l.activityBar.left, box.top + S(10), l.activityBar.left + S(2),
                              box.bottom - S(10)};
            fillRect(indicator, g_theme.activityBarBackground);
            fillRect(indicator, nc::Rgba{255, 255, 255, 255});
        }
    }
}

void paintSidebar(const Layout &l) {
    fillRect(l.sidebar, g_theme.sideBarBackground);

    RECT header = {l.sidebar.left + S(16), l.sidebar.top, l.sidebar.right, l.sidebar.top + S(36)};
    drawText(g_showingResults ? L"SEARCH RESULTS" : L"EXPLORER", g_fmtSection,
             nc::Rgba{187, 187, 187, 255}, static_cast<float>(header.left),
             static_cast<float>(header.top), static_cast<float>(header.right - header.left),
             static_cast<float>(header.bottom - header.top));

    int row = S(22);  // VS Code list row height
    int y = header.bottom + S(4);

    if (g_showingResults) {
        for (size_t k = 0; k < g_searchResults.size(); ++k) {
            if (y + row > l.sidebar.bottom) break;
            RECT item = {l.sidebar.left, y, l.sidebar.right, y + row};
            if (static_cast<int>(k) == g_selectedTreeRow) {
                fillRect(item, g_theme.listActiveSelectionBackground);
            }
            const nc::SearchMatch &m = g_searchResults[k];
            std::wstring label = PathFindFileNameW(m.path.c_str());
            label += L":" + std::to_wstring(m.line) + L"  " + widen(m.preview);
            drawText(label, g_fmtUi, nc::Rgba{204, 204, 204, 255},
                     static_cast<float>(item.left + S(12)), static_cast<float>(item.top),
                     static_cast<float>(item.right - item.left - S(16)),
                     static_cast<float>(row));
            y += row;
        }
        if (g_searchResults.empty()) {
            drawText(L"No results", g_fmtUi, nc::Rgba{133, 133, 133, 255},
                     static_cast<float>(l.sidebar.left + S(16)), static_cast<float>(y),
                     static_cast<float>(l.sidebar.right - l.sidebar.left - S(32)),
                     static_cast<float>(row));
        }
    } else {
        for (size_t k = 0; k < g_treeEntries.size(); ++k) {
            RECT item = {l.sidebar.left, y, l.sidebar.right, y + row};
            if (static_cast<int>(k) == g_selectedTreeRow) {
                fillRect(item, g_theme.listActiveSelectionBackground);
            }
            std::wstring label = g_treeEntries[k];
            drawText(label, g_fmtUi, nc::Rgba{204, 204, 204, 255},
                     static_cast<float>(item.left + S(24)), static_cast<float>(item.top),
                     static_cast<float>(item.right - item.left - S(32)),
                     static_cast<float>(row));
            y += row;
            if (y > l.sidebar.bottom - row) break;
        }
    }

    // 1px separator between sidebar and editor.
    RECT sep = {l.sidebar.right - 1, l.sidebar.top, l.sidebar.right, l.sidebar.bottom};
    fillRect(sep, g_theme.border);
}

void paintTabStrip(const Layout &l) {
    fillRect(l.tabStrip, g_theme.tabInactiveBackground);

    RECT tab = {l.tabStrip.left, l.tabStrip.top, l.tabStrip.left + S(160), l.tabStrip.bottom};
    fillRect(tab, g_theme.tabActiveBackground);
    // Top accent line marks the active tab.
    RECT accent = {tab.left, tab.top, tab.right, tab.top + S(1)};
    fillRect(accent, g_theme.statusBarBackground);

    drawText(g_fileName, g_fmtUi, g_theme.tabActiveForeground,
             static_cast<float>(tab.left + S(12)), static_cast<float>(tab.top),
             static_cast<float>(tab.right - tab.left - S(28)),
             static_cast<float>(tab.bottom - tab.top));

    // Dirty dot, only when the document has unsaved changes.
    if (g_dirty) {
        g_brush->SetColor(toD2D(nc::Rgba{210, 210, 210, 255}));
        g_renderTarget->FillEllipse(
            D2D1::Ellipse(D2D1::Point2F(static_cast<float>(tab.right - S(12)),
                                        static_cast<float>((tab.top + tab.bottom) / 2)),
                          D(3), D(3)),
            g_brush);
    }

    RECT sep = {l.tabStrip.left, l.tabStrip.bottom - 1, l.tabStrip.right, l.tabStrip.bottom};
    fillRect(sep, g_theme.border);
}

void paintStatusBar(const Layout &l) {
    fillRect(l.statusBar, g_theme.statusBarBackground);

    std::wstring left = L"  \u2726  " + g_fileName;
    drawText(left, g_fmtUi, g_theme.statusBarForeground,
             static_cast<float>(l.statusBar.left + S(4)),
             static_cast<float>(l.statusBar.top),
             static_cast<float>(l.statusBar.right - l.statusBar.left),
             static_cast<float>(l.statusBar.bottom - l.statusBar.top));

    wchar_t buffer[160];
    if (!g_statusMessage.empty()) {
        swprintf_s(buffer, L"%s", g_statusMessage.c_str());
    } else {
        swprintf_s(buffer, L"Ln %d, Col %d    UTF-8    C++    ", g_statusLine, g_statusColumn);
    }
    float width = D(S(240));
    drawText(buffer, g_fmtUi, g_theme.statusBarForeground,
             static_cast<float>(l.statusBar.right) - width,
             static_cast<float>(l.statusBar.top), width,
             static_cast<float>(l.statusBar.bottom - l.statusBar.top));
}

void paint() {
    if (!ensureRenderTarget(g_main)) return;
    PAINTSTRUCT ps;
    BeginPaint(g_main, &ps);

    g_renderTarget->BeginDraw();
    g_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());

    RECT client;
    GetClientRect(g_main, &client);
    fillRect(client, g_theme.editorBackground);

    Layout l = computeLayout(g_main);
    paintActivityBar(l);
    paintSidebar(l);
    paintTabStrip(l);
    paintStatusBar(l);

    HRESULT hr = g_renderTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) discardRenderTarget();

    EndPaint(g_main, &ps);
}

// ---------------------------------------------------------------- window

void layoutChildren() {
    if (!g_editor) return;
    Layout l = computeLayout(g_main);
    SetWindowPos(g_editor, nullptr, l.editor.left, l.editor.top,
                 l.editor.right - l.editor.left, l.editor.bottom - l.editor.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);

    // Keep the find widget anchored to the editor's top-right corner.
    RECT editorScreen{};
    GetWindowRect(g_editor, &editorScreen);
    g_findBar.reposition(editorScreen);
}

void updateStatusFromCaret() {
    if (!g_editor) return;
    Sci_Position pos = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    Sci_Position line = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_LINEFROMPOSITION, static_cast<WPARAM>(pos), 0));
    int column = static_cast<int>(
        SendMessageW(g_editor, SCI_GETCOLUMN, static_cast<WPARAM>(pos), 0));
    g_statusLine = static_cast<int>(line) + 1;
    g_statusColumn = column + 1;
    InvalidateRect(g_main, nullptr, FALSE);
}

void openFile(const std::wstring &path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;

    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    if (size.QuadPart <= 0) {
        SendMessageW(g_editor, SCI_CLEARALL, 0, 0);
        CloseHandle(file);
        return;
    }

    // Memory map instead of reading into a heap buffer: no zero-fill, no copy,
    // pages come straight from the file cache.
    HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    const char *view = mapping
                           ? static_cast<const char *>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0))
                           : nullptr;
    if (!view) {
        if (mapping) CloseHandle(mapping);
        CloseHandle(file);
        return;
    }

    g_filePath = path;
    const wchar_t *base = PathFindFileNameW(path.c_str());
    g_fileName = base ? base : L"untitled";

    size_t length = static_cast<size_t>(size.QuadPart);

    // Large-file degradation, the same trade VS Code makes above ~50 MB: above
    // 20 MB stop tokenising so opening stays O(bytes copied) instead of
    // O(bytes parsed + styled).
    constexpr size_t kStylingLimit = 20u * 1024u * 1024u;
    if (length > kStylingLimit) {
        Scintilla::ILexer5 *nullLexer = ::CreateLexer("null");
        if (nullLexer) {
            SendMessageW(g_editor, SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(nullLexer));
        }
        SendMessageW(g_editor, SCI_SETWRAPMODE, SC_WRAP_NONE, 0);
    } else {
        Scintilla::ILexer5 *cppLexer = ::CreateLexer("cpp");
        if (cppLexer) {
            SendMessageW(g_editor, SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(cppLexer));
        }
    }

    size_t offset = 0;
    if (length >= 3 && static_cast<unsigned char>(view[0]) == 0xEF &&
        static_cast<unsigned char>(view[1]) == 0xBB &&
        static_cast<unsigned char>(view[2]) == 0xBF) {
        offset = 3;  // UTF-8 BOM
    }

    // Batch the load: no redraw, no undo, one append with an explicit length
    // (a mapped view is not NUL terminated, so SCI_SETTEXT is unsafe here).
    SendMessageW(g_editor, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_editor, SCI_SETUNDOCOLLECTION, 0, 0);
    SendMessageW(g_editor, SCI_CLEARALL, 0, 0);
    SendMessageW(g_editor, SCI_APPENDTEXT, static_cast<WPARAM>(length - offset),
                 reinterpret_cast<LPARAM>(view + offset));
    SendMessageW(g_editor, SCI_SETUNDOCOLLECTION, 1, 0);
    SendMessageW(g_editor, SCI_SETEMPTYSELECTION, 0, 0);
    SendMessageW(g_editor, SCI_GOTOPOS, 0, 0);
    SendMessageW(g_editor, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_editor, nullptr, TRUE);

    UnmapViewOfFile(view);
    CloseHandle(mapping);
    CloseHandle(file);
}

void populateTree(const std::wstring &directory) {
    g_treeEntries.clear();
    WIN32_FIND_DATAW data{};
    std::wstring pattern = directory + L"\\*";
    HANDLE find = FindFirstFileW(pattern.c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return;

    std::vector<std::wstring> dirs, files;
    do {
        if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) continue;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            dirs.push_back(data.cFileName);
        } else {
            files.push_back(data.cFileName);
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);

    std::sort(dirs.begin(), dirs.end());
    std::sort(files.begin(), files.end());
    for (auto &d : dirs) g_treeEntries.push_back(L"\u25B8 " + d);
    for (auto &f : files) g_treeEntries.push_back(L"  " + f);
    if (g_treeEntries.size() > 200) g_treeEntries.resize(200);
}

// ---------------------------------------------------------------- find in files

std::string currentQueryFromEditor() {
    auto getRange = [](Sci_Position from, Sci_Position to) {
        std::string text(static_cast<size_t>(to - from), '\0');
        Sci_TextRangeFull range{};
        range.chrg.cpMin = from;
        range.chrg.cpMax = to;
        range.lpstrText = text.data();
        SendMessageW(g_editor, SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&range));
        return text;
    };

    Sci_Position selStart = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0));
    Sci_Position selEnd = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0));
    if (selEnd > selStart) return getRange(selStart, selEnd);

    Sci_Position pos = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    Sci_Position start = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(pos), 1));
    Sci_Position end = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_WORDENDPOSITION, static_cast<WPARAM>(pos), 1));
    if (end <= start) return {};
    return getRange(start, end);
}

void runFindInFilesWith(const std::string &query) {
    if (query.empty()) return;

    nc::SearchRequest request;
    request.query = query;
    request.includeExtensions = {".cpp", ".h",   ".hpp", ".c",  ".cc",  ".cxx",
                                 ".md",  ".txt", ".json", ".ps1", ".py", ".rs"};

    if (!g_filePath.empty()) {
        wchar_t dir[MAX_PATH]{};
        wcscpy_s(dir, g_filePath.c_str());
        PathRemoveFileSpecW(dir);
        request.root = dir;
    } else {
        wchar_t cwd[MAX_PATH]{};
        GetCurrentDirectoryW(MAX_PATH, cwd);
        request.root = cwd;
    }

    const nc::SearchResult result = nc::findInFiles(request);
    g_searchResults = result.matches;
    g_showingResults = true;
    g_selectedTreeRow = 0;

    wchar_t status[160];
    swprintf_s(status, L"%d matches in %d files (%.0f ms)", static_cast<int>(g_searchResults.size()),
               result.filesMatched, result.elapsedMs);
    g_statusMessage = status;

    InvalidateRect(g_main, nullptr, FALSE);
}

void runFindInFiles() {
    const std::string query = currentQueryFromEditor();
    if (query.empty()) return;
    runFindInFilesWith(query);
}

void openSearchResult(size_t index) {
    if (index >= g_searchResults.size()) return;
    const nc::SearchMatch &m = g_searchResults[index];
    if (m.path != g_filePath) openFile(m.path);
    SendMessageW(g_editor, SCI_GOTOLINE, static_cast<WPARAM>(m.line - 1), 0);
    SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
    SetFocus(g_editor);
    InvalidateRect(g_main, nullptr, FALSE);
}

// ---------------------------------------------------------------- documents

void updateTitle() {
    std::wstring title = (g_dirty ? L"\u25CF " : L"") + g_fileName + L" \u2014 NightCode";
    SetWindowTextW(g_main, title.c_str());
}

bool writeDocument(const std::wstring &path) {
    const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
    std::string text(static_cast<size_t>(length) + 1, '\0');
    SendMessageW(g_editor, SCI_GETTEXT, static_cast<WPARAM>(length + 1),
                 reinterpret_cast<LPARAM>(text.data()));
    text.resize(static_cast<size_t>(length));

    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    DWORD written = 0;
    BOOL ok = TRUE;
    if (!text.empty()) {
        ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    }
    CloseHandle(file);
    if (!ok || written != text.size()) return false;

    SendMessageW(g_editor, SCI_SETSAVEPOINT, 0, 0);
    g_dirty = false;
    updateTitle();
    return true;
}

void saveDocument(bool saveAs) {
    std::wstring target = g_filePath;
    if (saveAs || target.empty()) {
        wchar_t buffer[MAX_PATH]{};
        if (!target.empty()) wcscpy_s(buffer, target.c_str());
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = g_main;
        ofn.lpstrFilter = L"All Files\0*.*\0C/C++ Source\0*.cpp;*.h;*.hpp\0";
        ofn.lpstrFile = buffer;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        if (!GetSaveFileNameW(&ofn)) return;
        target = buffer;
    }
    if (writeDocument(target)) {
        g_filePath = target;
        const wchar_t *base = PathFindFileNameW(target.c_str());
        g_fileName = base ? base : L"untitled";
        updateTitle();
    }
}

void openDocumentDialog() {
    wchar_t buffer[MAX_PATH]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_main;
    ofn.lpstrFilter = L"All Files\0*.*\0C/C++ Source\0*.cpp;*.h;*.hpp\0Text\0*.txt\0";
    ofn.lpstrFile = buffer;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&ofn)) openFile(buffer);
}

void newDocument() {
    SendMessageW(g_editor, SCI_SETUNDOCOLLECTION, 0, 0);
    SendMessageW(g_editor, SCI_CLEARALL, 0, 0);
    SendMessageW(g_editor, SCI_SETUNDOCOLLECTION, 1, 0);
    SendMessageW(g_editor, SCI_SETEMPTYSELECTION, 0, 0);
    SendMessageW(g_editor, SCI_SETSAVEPOINT, 0, 0);
    g_filePath.clear();
    g_fileName = L"untitled";
    g_dirty = false;
    updateTitle();
}

// ---------------------------------------------------------------- accelerators

LRESULT CALLBACK editorSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                UINT_PTR, DWORD_PTR) {
    if (msg == WM_KEYDOWN) {
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

        if (ctrl && wParam == 'F' && shift) {
            runFindInFiles();
            return 0;
        }
        if (ctrl && wParam == 'E') {
            g_showingResults = false;
            g_selectedTreeRow = 0;
            InvalidateRect(g_main, nullptr, FALSE);
            return 0;
        }
        if (ctrl) {
            switch (wParam) {
                case 'D': addNextOccurrence(); return 0;
                case 'F': g_findBar.toggle(nc::FindBar::Mode::Find); return 0;
                case 'H': g_findBar.toggle(nc::FindBar::Mode::Replace); return 0;
                case 'G': g_findBar.show(nc::FindBar::Mode::Goto); return 0;
                case 'S': saveDocument(shift); return 0;
                case 'O': openDocumentDialog(); return 0;
                case 'N': newDocument(); return 0;
                default: break;
            }
        }
        if (wParam == VK_F3) {
            g_findBar.findAgain(!shift);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            g_findBar.hide();
        }
    }
    if (msg == WM_CHAR) {
        // Auto-pop the completion list after an identifier character, but only
        // once the user has typed two of them (avoids noise on every keystroke).
        if (isWordChar(static_cast<char>(wParam & 0x7F)) && !SendMessageW(hwnd, SCI_AUTOCACTIVE, 0, 0)) {
            LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
            Sci_Position pos = static_cast<Sci_Position>(SendMessageW(hwnd, SCI_GETCURRENTPOS, 0, 0));
            Sci_Position start = static_cast<Sci_Position>(
                SendMessageW(hwnd, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(pos), 1));
            if (pos - start >= 2) showAutocomplete();
            return result;
        }
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK mainProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            SetWindowSubclass(g_editor, editorSubclass, 1, 0);
            layoutChildren();
            return 0;
        }
        case WM_SIZE: {
            layoutChildren();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_DPICHANGED: {
            g_dpi = HIWORD(wParam);
            RECT *suggested = reinterpret_cast<RECT *>(lParam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            rebuildTextFormats();
            discardRenderTarget();
            if (g_editor) {
                SendMessageW(g_editor, SCI_SETMARGINWIDTHN, 0, S(56));
                SendMessageW(g_editor, SCI_SETMARGINLEFT, 0, S(8));
                applyThemeToEditor();
            }
            layoutChildren();
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            paint();
            return 0;
        case WM_NOTIFY: {
            NMHDR *nm = reinterpret_cast<NMHDR *>(lParam);
            if (nm->hwndFrom == g_editor) {
                if (nm->code == SCN_UPDATEUI) {
                    updateStatusFromCaret();
                } else if (nm->code == SCN_SAVEPOINTLEFT) {
                    g_dirty = true;
                    updateTitle();
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (nm->code == SCN_SAVEPOINTREACHED) {
                    g_dirty = false;
                    updateTitle();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        }
        case WM_TIMER:
            if (wParam == 1) {
                KillTimer(hwnd, 1);
                if (g_diag) {
                    wchar_t path[MAX_PATH]{};
                    GetModuleFileNameW(nullptr, path, MAX_PATH);
                    PathRemoveFileSpecW(path);
                    std::wstring log = std::wstring(path) + L"\\nightcode-diag.txt";
                    writeDiagnostics(log);
                }
                showAutocomplete();
            }
            if (wParam == 2) {
                KillTimer(hwnd, 2);
                g_findBar.show(nc::FindBar::Mode::Replace);
                g_findBar.setQuery(L"add");
            }
            if (wParam == 3) {
                KillTimer(hwnd, 3);
                runFindInFilesWith("add");
            }
            return 0;
        case WM_LBUTTONDOWN: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            Layout layout = computeLayout(hwnd);
            if (PtInRect(&layout.sidebar, pt)) {
                const int row = S(22);
                const int top = S(36) + S(4);
                const int index = (pt.y - top) / row;
                if (index >= 0) {
                    if (g_showingResults &&
                        static_cast<size_t>(index) < g_searchResults.size()) {
                        g_selectedTreeRow = index;
                        openSearchResult(static_cast<size_t>(index));
                    } else if (!g_showingResults &&
                               static_cast<size_t>(index) < g_treeEntries.size()) {
                        g_selectedTreeRow = index;
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                }
                return 0;
            }
            return 0;
        }
        case WM_SETFOCUS:
            if (g_editor) SetFocus(g_editor);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// Loads a theme from themes/<name>.json next to the executable, falling back to
// the built-in Dark+ values.
void loadTheme() {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    PathRemoveFileSpecW(exePath);

    std::wstring candidate = std::wstring(exePath) + L"\\themes\\dark_plus.json";
    std::string error;
    if (!g_theme.loadFromFile(narrow(candidate), &error)) {
        OutputDebugStringA("[nightcode] theme: ");
        OutputDebugStringA(error.c_str());
        OutputDebugStringA("\n");
    }
}

int runMessageLoop() {
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

// ---------------------------------------------------------------- diagnostics

// Writes the state that matters when "the colours look wrong": which lexer is
// attached, what colours each style actually holds, and which styles the first
// lines of text ended up with.
void writeDiagnostics(const std::wstring &path) {
    FILE *f = nullptr;
    _wfopen_s(&f, path.c_str(), L"w");
    if (!f) return;

    std::fprintf(f, "lexer=%lld language=%s\n",
                 static_cast<long long>(SendMessageW(g_editor, SCI_GETLEXER, 0, 0)),
                 [&] {
                     static char buf[128]{};
                     SendMessageW(g_editor, SCI_GETLEXERLANGUAGE, 0,
                                  reinterpret_cast<LPARAM>(buf));
                     return buf;
                 }());

    std::fprintf(f, "theme=%s\n", g_theme.name.c_str());
    for (int role = 0; role < static_cast<int>(nc::TokenRole::Count); ++role) {
        const nc::TokenStyle &t = g_theme.tokens[static_cast<size_t>(role)];
        std::fprintf(f, "role[%2d] fg=%s bg=%s italic=%d\n", role,
                     nc::toHex(t.foreground).c_str(), nc::toHex(t.background).c_str(),
                     t.italic ? 1 : 0);
    }

    // Round-trip probe: does SCI_STYLESETFORE stick at all?
    SendMessageW(g_editor, SCI_STYLESETFORE, 5, 0x0000FF);
    std::fprintf(f, "probe set=0x0000FF get=0x%06lX\n",
                 static_cast<unsigned long>(SendMessageW(g_editor, SCI_STYLEGETFORE, 5, 0)));

    for (int style = 0; style < 12; ++style) {
        std::fprintf(f, "style[%2d] fore=%06lX back=%06lX role=%d\n", style,
                     static_cast<unsigned long>(
                         SendMessageW(g_editor, SCI_STYLEGETFORE, style, 0)),
                     static_cast<unsigned long>(
                         SendMessageW(g_editor, SCI_STYLEGETBACK, style, 0)),
                     static_cast<int>(nc::roleForCppStyle(style)));
    }

    // First 12 lines: show the style id assigned to the first non-space char.
    long long lines = SendMessageW(g_editor, SCI_GETLINECOUNT, 0, 0);
    for (long long line = 0; line < lines && line < 12; ++line) {
        Sci_Position start = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
        Sci_Position end = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETLINEENDPOSITION, static_cast<WPARAM>(line), 0));
        int styles[8];
        int count = 0;
        for (Sci_Position p = start; p < end && count < 8; p += 4) {
            styles[count++] = static_cast<int>(SendMessageW(g_editor, SCI_GETSTYLEAT, p, 0));
        }
        std::fprintf(f, "line[%2lld]", line);
        for (int k = 0; k < count; ++k) std::fprintf(f, " %d", styles[k]);
        std::fprintf(f, "\n");
    }
    std::fclose(f);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR commandLine, int) {    g_instance = instance;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HDC screen = GetDC(nullptr);
    g_dpi = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(nullptr, screen);
    if (g_dpi <= 0) g_dpi = 96;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    InitCommonControls();

    loadTheme();

    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &g_d2dFactory))) return 1;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown **>(&g_dwFactory)))) {
        return 1;
    }
    rebuildTextFormats();

    if (!Scintilla_RegisterClasses(instance)) return 1;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = mainProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"NightCodeMain";
    RegisterClassExW(&wc);

    g_main = CreateWindowExW(WS_EX_APPWINDOW | WS_CLIPCHILDREN, L"NightCodeMain",
                             L"NightCode", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                             S(1180), S(760), nullptr, nullptr, instance, nullptr);
    if (!g_main) return 1;

    // Dark title bar + rounded corners on Windows 11.
    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_main, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    int corner = 2;  // DWMWCP_ROUND
    DwmSetWindowAttribute(g_main, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));

    g_editor = CreateWindowExW(0, L"Scintilla", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                               0, 0, 100, 100, g_main, nullptr, instance, nullptr);
    if (!g_editor) return 1;

    configureEditor();

    if (g_findBar.create(g_main, g_editor)) {
        g_findBar.setTheme(g_theme);
    }

    std::wstring directory;
    std::wstring fileToOpen;
    bool demoMode = false;
    if (commandLine && *commandLine) {
        int argc = 0;
        LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv) {
            for (int k = 1; k < argc; ++k) {
                std::wstring arg = argv[k];
                if (arg == L"--demo") {
                    demoMode = true;
                } else if (arg == L"--demo-find") {
                    g_demoFind = true;
                } else if (arg == L"--demo-search") {
                    g_demoSearch = true;
                } else if (arg == L"--diag") {
                    g_diag = true;
                    demoMode = true;
                } else if (PathFileExistsW(arg.c_str())) {
                    fileToOpen = arg;
                }
            }
            LocalFree(argv);
        }
        if (!fileToOpen.empty()) {
            wchar_t dirBuffer[MAX_PATH]{};
            wcscpy_s(dirBuffer, fileToOpen.c_str());
            PathRemoveFileSpecW(dirBuffer);
            directory = dirBuffer;
        }
    }
    if (directory.empty()) {
        wchar_t cwd[MAX_PATH]{};
        GetCurrentDirectoryW(MAX_PATH, cwd);
        directory = cwd;
    }

    populateTree(directory);
    if (!fileToOpen.empty()) openFile(fileToOpen);
    layoutChildren();

    ShowWindow(g_main, SW_SHOW);

    // Keep the window inside the work area: a prototype should never open
    // partially hidden behind the taskbar.
    {
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        int width = std::min<int>(S(1180), (work.right - work.left) - S(80));
        int height = std::min<int>(S(760), (work.bottom - work.top) - S(80));
        int x = work.left + ((work.right - work.left) - width) / 2;
        int y = work.top + ((work.bottom - work.top) - height) / 2;
        SetWindowPos(g_main, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    UpdateWindow(g_main);
    SetFocus(g_editor);

    if (demoMode) {
        // Deterministic state for screenshots and benchmarks: caret at the end of
        // the document with the completion list open.
        Sci_Position end = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETLENGTH, 0, 0));
        SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(end), 0);
        SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
        SetTimer(g_main, 1, 350, nullptr);
    }
    if (g_demoFind) {
        SetTimer(g_main, 2, 400, nullptr);
    }
    if (g_demoSearch) {
        SetTimer(g_main, 3, 400, nullptr);
    }

    int result = runMessageLoop();

    Scintilla_ReleaseResources();
    discardRenderTarget();
    if (g_fmtUi) g_fmtUi->Release();
    if (g_fmtUiBold) g_fmtUiBold->Release();
    if (g_fmtSection) g_fmtSection->Release();
    if (g_dwFactory) g_dwFactory->Release();
    if (g_d2dFactory) g_d2dFactory->Release();
    CoUninitialize();
    return result;
}
