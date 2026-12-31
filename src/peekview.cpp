#include "peekview.hpp"

#include <windowsx.h>
#include <commctrl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string_view>

#include "ILexer.h"
#include "Lexilla.h"
#include "Scintilla.h"
#include "i18n.hpp"
#include "icons.hpp"
#include "lsp.hpp"
#include "syntax.hpp"

namespace nc {
namespace {

constexpr wchar_t kPeekClass[] = L"NC_PeekView";
constexpr wchar_t kPreviewClass[] = L"Scintilla";
constexpr int kPreviewIndicator = 0;
constexpr unsigned kCloseGlyph = 0xEA76u;
constexpr unsigned kChevronDownGlyph = 0xEAB4u;
constexpr unsigned kChevronRightGlyph = 0xEAB6u;
constexpr int kPeekHeightInLines = 18;
constexpr int kRowHeightDip = 23;

COLORREF toColor(const Rgba &c) { return RGB(c.r, c.g, c.b); }

Rgba blendOver(const Rgba &top, const Rgba &bottom) {
    const int alpha = std::clamp(static_cast<int>(top.a), 0, 255);
    auto mix = [alpha](uint8_t f, uint8_t b) {
        return static_cast<uint8_t>((static_cast<int>(f) * alpha +
                                     static_cast<int>(b) * (255 - alpha) + 127) /
                                    255);
    };
    return Rgba{mix(top.r, bottom.r), mix(top.g, bottom.g), mix(top.b, bottom.b), 255};
}

void fillSolid(HDC dc, const RECT &rc, COLORREF colour) {
    HBRUSH brush = CreateSolidBrush(colour);
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
}

std::wstring widen(const std::string &text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(),
                        length);
    return wide;
}

std::wstring trimLeft(std::wstring text) {
    size_t i = 0;
    while (i < text.size() && (text[i] == L' ' || text[i] == L'\t')) ++i;
    return text.substr(i);
}

std::wstring trimRight(std::wstring text) {
    size_t n = text.size();
    while (n > 0 && (text[n - 1] == L' ' || text[n - 1] == L'\t' || text[n - 1] == L'\r' ||
                     text[n - 1] == L'\n')) {
        --n;
    }
    text.resize(n);
    return text;
}

bool isWordCharW(wchar_t c) {
    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
           (c >= L'0' && c <= L'9') || c == L'_';
}

bool samePath(const std::wstring &a, const std::wstring &b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

bool pointIn(const RECT &rc, POINT pt) {
    return pt.x >= rc.left && pt.x < rc.right && pt.y >= rc.top && pt.y < rc.bottom;
}

std::wstring fileNameOf(const std::wstring &path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring dirNameOf(const std::wstring &path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

std::string editorLineUtf8(HWND editor, int line) {
    if (!editor || !IsWindow(editor)) return {};
    const int length = static_cast<int>(SendMessageW(editor, SCI_LINELENGTH,
                                                     static_cast<WPARAM>(line), 0));
    if (length <= 0) return {};
    std::string text(static_cast<size_t>(length) + 1, '\0');
    const int copied = static_cast<int>(SendMessageW(
        editor, SCI_GETLINE, static_cast<WPARAM>(line),
        reinterpret_cast<LPARAM>(text.data())));
    text.resize(static_cast<size_t>(std::max(0, copied)));
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    return text;
}

void drawTextAt(HDC dc, const std::wstring &text, HFONT font, COLORREF colour, int x,
                const RECT &verticalRef, UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE |
                                                          DT_NOPREFIX | DT_END_ELLIPSIS) {
    if (text.empty()) return;
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, colour);
    SetBkMode(dc, TRANSPARENT);
    RECT rc = verticalRef;
    rc.left = x;
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &rc, flags);
    SelectObject(dc, old);
}

}  // namespace

PeekView::~PeekView() {
    destroyFonts();
    if (preview_ && IsWindow(preview_)) DestroyWindow(preview_);
    if (window_ && IsWindow(window_)) DestroyWindow(window_);
}

bool PeekView::create(HWND owner, const std::wstring &assetDir) {
    owner_ = owner;
    assetDir_ = assetDir;
    if (window_ && IsWindow(window_)) return true;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
        wc.lpfnWndProc = windowProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kPeekClass;
        if (!RegisterClassExW(&wc)) return false;
        registered = true;
    }

    window_ = CreateWindowExW(WS_EX_TOOLWINDOW, kPeekClass, L"",
                              WS_POPUP | WS_CLIPCHILDREN, 0, 0, 10, 10, owner, nullptr,
                              GetModuleHandleW(nullptr), nullptr);
    if (!window_) return false;
    SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    ensureFonts();

    preview_ = CreateWindowExW(0, kPreviewClass, L"", WS_CHILD, 0, 0, 10, 10, window_, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
    if (!preview_) return false;
    SetWindowSubclass(preview_, previewProc, 1, reinterpret_cast<DWORD_PTR>(this));
    configurePreviewEditor();
    applyPreviewStyles(LanguageId::PlainText);
    ShowWindow(preview_, SW_HIDE);
    return true;
}

void PeekView::setTheme(const Theme &theme) {
    theme_ = theme;
    ensureFonts();
    if (preview_) {
        currentPreviewGroup_ = -1;
        configurePreviewEditor();
        applyPreviewLanguage(previewLanguage_);
        if (visible_ && !loading_ && selected_ >= 0) showPreviewForSelection();
    }
    if (window_ && visible_) InvalidateRect(window_, nullptr, TRUE);
}

void PeekView::setDpi(int dpi) {
    dpi_ = dpi > 0 ? dpi : 96;
    ensureFonts();
    if (preview_) {
        currentPreviewGroup_ = -1;
        configurePreviewEditor();
        applyPreviewLanguage(previewLanguage_);
    }
    if (visible_) {
        reposition();
        if (!loading_ && selected_ >= 0) showPreviewForSelection();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void PeekView::setUseDirectWrite(bool enabled) {
    useDirectWrite_ = enabled;
    if (preview_) {
        SendMessageW(preview_, SCI_SETTECHNOLOGY,
                     useDirectWrite_ ? SC_TECHNOLOGY_DIRECTWRITEDC : SC_TECHNOLOGY_DEFAULT, 0);
        SendMessageW(preview_, SCI_SETBUFFEREDDRAW, useDirectWrite_ ? 0 : 1, 0);
        InvalidateRect(preview_, nullptr, TRUE);
    }
}

void PeekView::destroyFonts() {
    for (HFONT *font : {&uiFont_, &smallFont_}) {
        if (*font) {
            DeleteObject(*font);
            *font = nullptr;
        }
    }
}

void PeekView::ensureFonts() {
    destroyFonts();
    const wchar_t *family = uiFontFamily();
    const int uiSize = scale(theme_.uiFontSizePx > 0 ? theme_.uiFontSizePx : 13);
    const int smallSize = scale(std::max(9, (theme_.uiFontSizePx > 0 ? theme_.uiFontSizePx : 13) * 9 / 10));
    uiFont_ = CreateFontW(-uiSize, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                          OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                          DEFAULT_PITCH | FF_DONTCARE, family);
    smallFont_ = CreateFontW(-smallSize, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family);
}

void PeekView::configurePreviewEditor() {
    if (!preview_) return;
    SendMessageW(preview_, SCI_SETCODEPAGE, SC_CP_UTF8, 0);
    SendMessageW(preview_, SCI_SETTECHNOLOGY,
                 useDirectWrite_ ? SC_TECHNOLOGY_DIRECTWRITEDC : SC_TECHNOLOGY_DEFAULT, 0);
    SendMessageW(preview_, SCI_SETBUFFEREDDRAW, useDirectWrite_ ? 0 : 1, 0);
    SendMessageW(preview_, SCI_SETREADONLY, 1, 0);
    SendMessageW(preview_, SCI_SETWRAPMODE, SC_WRAP_NONE, 0);
    SendMessageW(preview_, SCI_SETVSCROLLBAR, 0, 0);
    SendMessageW(preview_, SCI_SETHSCROLLBAR, 0, 0);
    SendMessageW(preview_, SCI_SETCARETWIDTH, 0, 0);
    SendMessageW(preview_, SCI_SETCARETLINEVISIBLE, 0, 0);
    SendMessageW(preview_, SCI_SETMOUSEDWELLTIME, 0, 0);
    SendMessageW(preview_, SCI_SETLAYOUTCACHE, SC_CACHE_PAGE, 0);
    SendMessageW(preview_, SCI_SETIDLESTYLING, SC_IDLESTYLING_TOVISIBLE, 0);
    SendMessageW(preview_, SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
    SendMessageW(preview_, SCI_SETMARGINLEFT, 0, scale(6));
    SendMessageW(preview_, SCI_SETMARGINRIGHT, 0, scale(6));
    SendMessageW(preview_, SCI_SETMARGINWIDTHN, 0, scale(44));
    SendMessageW(preview_, SCI_SETMARGINWIDTHN, 1, 0);
    SendMessageW(preview_, SCI_SETMARGINWIDTHN, 2, 0);
}

void PeekView::applyPreviewStyles(LanguageId lang) {
    if (!preview_) return;
    const std::string &font = theme_.editorFont;
    const int hundredths = MulDiv(theme_.editorFontSizePx, 7200, dpi_);
    SendMessageW(preview_, SCI_STYLESETFONT, STYLE_DEFAULT,
                 reinterpret_cast<LPARAM>(font.c_str()));
    SendMessageW(preview_, SCI_STYLESETSIZEFRACTIONAL, STYLE_DEFAULT,
                 static_cast<LPARAM>(hundredths));
    SendMessageW(preview_, SCI_STYLESETBACK, STYLE_DEFAULT,
                 static_cast<LPARAM>(theme_.peekViewEditorBackground.colorref()));
    SendMessageW(preview_, SCI_STYLESETFORE, STYLE_DEFAULT,
                 static_cast<LPARAM>(theme_.editorForeground.colorref()));
    SendMessageW(preview_, SCI_STYLECLEARALL, 0, 0);

    for (int style = 0; style < kStyleCount; ++style) {
        const TokenStyle &ts = theme_.token(roleForStyle(lang, style));
        SendMessageW(preview_, SCI_STYLESETFONT, static_cast<WPARAM>(style),
                     reinterpret_cast<LPARAM>(font.c_str()));
        SendMessageW(preview_, SCI_STYLESETSIZEFRACTIONAL, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(hundredths));
        SendMessageW(preview_, SCI_STYLESETFORE, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(ts.foreground.colorref()));
        SendMessageW(preview_, SCI_STYLESETBACK, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(theme_.peekViewEditorBackground.colorref()));
        SendMessageW(preview_, SCI_STYLESETITALIC, static_cast<WPARAM>(style),
                     ts.italic ? 1 : 0);
        SendMessageW(preview_, SCI_STYLESETBOLD, static_cast<WPARAM>(style),
                     ts.bold ? 1 : 0);
        SendMessageW(preview_, SCI_STYLESETUNDERLINE, static_cast<WPARAM>(style),
                     ts.underline ? 1 : 0);
    }
    SendMessageW(preview_, SCI_STYLESETFONT, STYLE_LINENUMBER,
                 reinterpret_cast<LPARAM>(font.c_str()));
    SendMessageW(preview_, SCI_STYLESETSIZEFRACTIONAL, STYLE_LINENUMBER,
                 static_cast<LPARAM>(hundredths));
    SendMessageW(preview_, SCI_STYLESETFORE, STYLE_LINENUMBER,
                 static_cast<LPARAM>(theme_.lineNumberForeground.colorref()));
    SendMessageW(preview_, SCI_STYLESETBACK, STYLE_LINENUMBER,
                 static_cast<LPARAM>(theme_.peekViewEditorGutterBackground.colorref()));

    SendMessageW(preview_, SCI_SETSELBACK, 1,
                 static_cast<LPARAM>(theme_.selectionBackground.colorref()));
    SendMessageW(preview_, SCI_SETSELFORE, 1,
                 static_cast<LPARAM>(theme_.selectionForeground.colorref()));

    // peekViewEditor.matchHighlightBackground: `.reference-decoration` is a
    // background box; the dark default has no border, HC themes use a border.
    const Rgba &match = theme_.peekViewEditorMatchHighlight;
    const Rgba &border = theme_.peekViewEditorMatchHighlightBorder;
    SendMessageW(preview_, SCI_INDICSETSTYLE, kPreviewIndicator, INDIC_STRAIGHTBOX);
    SendMessageW(preview_, SCI_INDICSETFORE, kPreviewIndicator,
                 static_cast<LPARAM>(match.colorref()));
    SendMessageW(preview_, SCI_INDICSETALPHA, kPreviewIndicator, match.a);
    SendMessageW(preview_, SCI_INDICSETOUTLINEALPHA, kPreviewIndicator,
                 border.a > 0 ? 255 : 0);
    SendMessageW(preview_, SCI_INDICSETUNDER, kPreviewIndicator, 1);
}

void PeekView::applyPreviewLanguage(LanguageId lang) {
    if (!preview_) return;
    previewLanguage_ = lang;
    const LanguageDef &def = nc::language(lang);
    Scintilla::ILexer5 *lexer = def.lexer ? ::CreateLexer(def.lexer) : nullptr;
    if (!lexer) lexer = ::CreateLexer("null");
    if (lexer) SendMessageW(preview_, SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(lexer));
    for (int set = 0; set < 9; ++set) {
        if (!def.keywords[set]) continue;
        SendMessageW(preview_, SCI_SETKEYWORDS, static_cast<WPARAM>(set),
                     reinterpret_cast<LPARAM>(def.keywords[set]));
    }
    for (const LanguageProperty &property : def.properties) {
        if (!property.name) continue;
        SendMessageW(preview_, SCI_SETPROPERTY, reinterpret_cast<WPARAM>(property.name),
                     reinterpret_cast<LPARAM>(property.value));
    }
    applyPreviewStyles(lang);
}

void PeekView::showLoading(HWND editor, int line, int character,
                           const std::wstring &sourcePath) {
    if (!window_ && !create(owner_, assetDir_)) return;
    if (!editor || !IsWindow(editor)) return;
    editor_ = editor;
    anchorLine_ = std::max(0, line);
    anchorCharacter_ = std::max(0, character);
    sourcePath_ = sourcePath;
    loading_ = true;
    entries_.clear();
    groups_.clear();
    rows_.clear();
    selected_ = -1;
    totalLocations_ = 0;
    treeScroll_ = 0;
    hoverRow_ = -1;
    hoverPart_ = 0;
    currentPreviewGroup_ = -1;
    titleMeta_.clear();
    if (preview_) ShowWindow(preview_, SW_HIDE);

    layingOut_ = true;
    computeGeometry(true);
    layingOut_ = false;
    visible_ = true;
    if (window_) {
        SetWindowPos(window_, HWND_TOP, bounds_.left, bounds_.top,
                     bounds_.right - bounds_.left, bounds_.bottom - bounds_.top,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
        windowShown_ = true;
        InvalidateRect(window_, nullptr, TRUE);
        SetFocus(window_);
    }
}

void PeekView::computeGeometry(bool adjustEditorScroll) {
    if (!window_ || !editor_ || !IsWindow(editor_)) return;
    RECT client{};
    GetClientRect(editor_, &client);
    const int clientWidth = client.right - client.left;
    const int clientHeight = client.bottom - client.top;
    if (clientWidth <= 0 || clientHeight <= 0) return;
    POINT origin{0, 0};
    ClientToScreen(editor_, &origin);

    const Sci_Position lineStart = std::max<Sci_Position>(
        0, static_cast<Sci_Position>(SendMessageW(editor_, SCI_POSITIONFROMLINE,
                                                  static_cast<WPARAM>(anchorLine_), 0)));
    const int lineHeight = std::max<int>(
        1, static_cast<int>(SendMessageW(editor_, SCI_TEXTHEIGHT,
                                         static_cast<WPARAM>(anchorLine_), 0)));
    arrowHeight_ = std::max(scale(2), static_cast<int>(std::lround(lineHeight / 3.0)));
    headHeight_ = static_cast<int>(std::ceil(lineHeight * 1.2));
    const int maximumLines =
        std::max(12, static_cast<int>(std::floor((static_cast<double>(clientHeight) /
                                                   lineHeight) *
                                                  0.8)));
    const int lines = std::min(kPeekHeightInLines, maximumLines);
    const int totalHeight = lines * lineHeight;
    const int containerHeight = std::max(headHeight_ + scale(80), totalHeight - 2 * arrowHeight_);
    const int winW = clientWidth;
    const int winH = containerHeight + arrowHeight_;

    int y = static_cast<int>(SendMessageW(editor_, SCI_POINTYFROMPOSITION, 0,
                                          static_cast<LPARAM>(lineStart))) +
            lineHeight;
    if (adjustEditorScroll && y + winH > clientHeight) {
        const int over = y + winH - clientHeight;
        const int scrollLines = (over + lineHeight - 1) / lineHeight;
        SendMessageW(editor_, SCI_LINESCROLL, 0, static_cast<LPARAM>(scrollLines));
        y = static_cast<int>(SendMessageW(editor_, SCI_POINTYFROMPOSITION, 0,
                                          static_cast<LPARAM>(lineStart))) +
            lineHeight;
        if (y + winH > clientHeight) y = std::max(0, clientHeight - winH);
    }
    if (y < -lineHeight) y = -lineHeight;
    if (y > clientHeight) y = clientHeight;

    const std::string anchorLineText = editorLineUtf8(editor_, anchorLine_);
    const int anchorByte = LspClient::utf16ToByteOffset(anchorLineText, anchorCharacter_);
    const Sci_Position anchorPos =
        static_cast<Sci_Position>(lineStart) +
        static_cast<Sci_Position>(std::max(0, anchorByte));
    const int anchorX = static_cast<int>(SendMessageW(editor_, SCI_POINTXFROMPOSITION, 0,
                                                      static_cast<LPARAM>(anchorPos)));

    windowWidth_ = winW;
    windowHeight_ = winH;
    bodyTop_ = arrowHeight_ + headHeight_ + 1;
    bodyHeight_ = std::max(1, winH - bodyTop_);
    const int minPreview = std::min(scale(200), std::max(scale(80), winW / 2));
    const int minTree = std::min(scale(100), std::max(scale(60), winW / 3));
    const int maxPreview = std::max(minPreview, winW - minTree);
    previewWidth_ = std::clamp(static_cast<int>(std::lround(winW * splitRatio_)), minPreview,
                               maxPreview);
    arrowX_ = std::clamp(anchorX, scale(12), std::max(scale(12), winW - scale(12)));

    bounds_ = RECT{origin.x, origin.y + y, origin.x + winW, origin.y + y + winH};
    SetWindowPos(window_, HWND_TOP, bounds_.left, bounds_.top, winW, winH, SWP_NOACTIVATE);
    if (preview_) {
        const RECT pr = previewRect();
        MoveWindow(preview_, pr.left, pr.top,
                   std::max(1, static_cast<int>(pr.right - pr.left)),
                   std::max(1, static_cast<int>(pr.bottom - pr.top)), TRUE);
    }
    windowShown_ = (GetWindowLongPtrW(window_, GWL_STYLE) & WS_VISIBLE) != 0;
}

void PeekView::layoutWindow(bool adjustEditorScroll) {
    if (layingOut_) return;
    layingOut_ = true;
    computeGeometry(adjustEditorScroll);
    layingOut_ = false;
}

void PeekView::reposition() {
    if (!visible_ || layingOut_ || !window_ || !editor_ || !IsWindow(editor_)) return;
    layingOut_ = true;
    computeGeometry(false);
    if (window_) {
        const int lineHeight = std::max<int>(
            1, static_cast<int>(SendMessageW(editor_, SCI_TEXTHEIGHT,
                                             static_cast<WPARAM>(anchorLine_), 0)));
        RECT client{};
        GetClientRect(editor_, &client);
        const Sci_Position lineStart = std::max<Sci_Position>(
            0, static_cast<Sci_Position>(SendMessageW(editor_, SCI_POSITIONFROMLINE,
                                                      static_cast<WPARAM>(anchorLine_), 0)));
        const int lineY = static_cast<int>(SendMessageW(editor_, SCI_POINTYFROMPOSITION, 0,
                                                        static_cast<LPARAM>(lineStart)));
        const bool onScreen = lineY + lineHeight > 0 && lineY < client.bottom;
        if (!onScreen && windowShown_) {
            ShowWindow(window_, SW_HIDE);
            windowShown_ = false;
        } else if (onScreen && !windowShown_) {
            SetWindowPos(window_, HWND_TOP, bounds_.left, bounds_.top,
                         bounds_.right - bounds_.left, bounds_.bottom - bounds_.top,
                         SWP_NOACTIVATE | SWP_SHOWWINDOW);
            windowShown_ = true;
        }
    }
    layingOut_ = false;
    if (!loading_ && window_ && windowShown_) InvalidateRect(window_, nullptr, TRUE);
}

void PeekView::refresh() {
    ensureFonts();
    if (preview_) {
        currentPreviewGroup_ = -1;
        applyPreviewLanguage(previewLanguage_);
        if (visible_ && !loading_ && selected_ >= 0) showPreviewForSelection();
    }
    if (window_ && visible_) InvalidateRect(window_, nullptr, TRUE);
}

void PeekView::rebuildGroups(std::vector<PeekLocation> locations) {
    entries_.clear();
    groups_.clear();
    rows_.clear();
    selected_ = -1;
    treeScroll_ = 0;

    std::stable_sort(locations.begin(), locations.end(),
                     [](const PeekLocation &a, const PeekLocation &b) {
                         const int byPath = _wcsicmp(a.path.c_str(), b.path.c_str());
                         if (byPath != 0) return byPath < 0;
                         if (a.line != b.line) return a.line < b.line;
                         if (a.character != b.character) return a.character < b.character;
                         if (a.endLine != b.endLine) return a.endLine < b.endLine;
                         return a.endCharacter < b.endCharacter;
                     });

    for (const PeekLocation &loc : locations) {
        if (!entries_.empty()) {
            const PeekLocation &prev = entries_.back().location;
            if (samePath(prev.path, loc.path) && prev.line == loc.line &&
                prev.character == loc.character && prev.endLine == loc.endLine &&
                prev.endCharacter == loc.endCharacter) {
                continue;
            }
        }
        if (groups_.empty() || !samePath(groups_.back().path, loc.path)) {
            Group group;
            group.path = loc.path;
            group.fileName = fileNameOf(loc.path);
            group.dirName = dirNameOf(loc.path);
            groups_.push_back(std::move(group));
        }
        Entry entry;
        entry.location = loc;
        entry.group = static_cast<int>(groups_.size()) - 1;
        entries_.push_back(std::move(entry));
        groups_.back().entries.push_back(static_cast<int>(entries_.size()) - 1);
    }
    totalLocations_ = static_cast<int>(entries_.size());
    for (Group &group : groups_) computeEntryPreviews(group);
    titleMeta_ = std::wstring(T(Str::PeekDefinitions)) + L" (" +
                 std::to_wstring(totalLocations_) + L")";
    rebuildRows();
}

void PeekView::rebuildRows() {
    rows_.clear();
    if (groups_.size() == 1) {
        for (int entry : groups_[0].entries) rows_.push_back(Row{0, entry});
    } else {
        for (int g = 0; g < static_cast<int>(groups_.size()); ++g) {
            rows_.push_back(Row{g, -1});
            if (!groups_[static_cast<size_t>(g)].expanded) continue;
            for (int entry : groups_[static_cast<size_t>(g)].entries) {
                rows_.push_back(Row{g, entry});
            }
        }
    }
    const int content = static_cast<int>(rows_.size()) * rowHeight();
    const int view = std::max(0, bodyHeight_ - 3);
    treeScroll_ = std::clamp(treeScroll_, 0, std::max(0, content - view));
}

void PeekView::computeEntryPreviews(Group &group) {
    if (!group.textLoaded) {
        group.text = textLoader_ ? textLoader_(group.path) : std::string();
        group.lineStarts.clear();
        group.lineStarts.push_back(0);
        for (size_t i = 0; i < group.text.size(); ++i) {
            if (group.text[i] == '\n') group.lineStarts.push_back(i + 1);
        }
        group.textLoaded = true;
    }
    const int lineCount = static_cast<int>(group.lineStarts.size());
    for (int index : group.entries) {
        Entry &entry = entries_[static_cast<size_t>(index)];
        entry.hasPreview = false;
        entry.previewText.clear();
        if (lineCount <= 0 || group.text.empty()) continue;
        const int line = std::clamp(entry.location.line, 0, lineCount - 1);
        const size_t startOffset = group.lineStarts[static_cast<size_t>(line)];
        size_t endOffset = line + 1 < lineCount
                               ? group.lineStarts[static_cast<size_t>(line + 1)]
                               : group.text.size();
        while (endOffset > startOffset &&
               (group.text[endOffset - 1] == '\n' || group.text[endOffset - 1] == '\r')) {
            --endOffset;
        }
        const std::wstring wideLine = widen(group.text.substr(startOffset, endOffset - startOffset));
        if (wideLine.empty()) continue;
        const int length = static_cast<int>(wideLine.size());
        const int start = std::clamp(entry.location.character, 0, length);
        const int end = std::clamp(
            entry.location.endLine == entry.location.line ? entry.location.endCharacter : length,
            start, length);
        int beforeStart = std::max(0, start - 8);
        while (beforeStart > 0 && isWordCharW(wideLine[static_cast<size_t>(beforeStart - 1)])) {
            --beforeStart;
        }
        std::wstring before = trimLeft(wideLine.substr(static_cast<size_t>(beforeStart),
                                                       static_cast<size_t>(start - beforeStart)));
        const std::wstring inside =
            wideLine.substr(static_cast<size_t>(start), static_cast<size_t>(end - start));
        const std::wstring after =
            trimRight(wideLine.substr(static_cast<size_t>(end)));
        entry.previewText = before + inside + after;
        entry.highlightStart = static_cast<int>(before.size());
        entry.highlightEnd = entry.highlightStart + static_cast<int>(inside.size());
        entry.hasPreview = true;
    }
}

void PeekView::selectNearest(const std::wstring &sourcePath, int line, int character) {
    if (entries_.empty()) {
        selected_ = -1;
        return;
    }
    int best = 0;
    long long bestScore = -1;
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
        const PeekLocation &loc = entries_[static_cast<size_t>(i)].location;
        long long score = 0;
        if (!sourcePath.empty() && samePath(loc.path, sourcePath)) score += 1LL << 40;
        score += std::max(0, 1000000 - std::abs(loc.line - line) * 100 -
                                      std::abs(loc.character - character));
        if (score > bestScore) {
            bestScore = score;
            best = i;
        }
    }
    selectEntry(best, true);
}

void PeekView::selectEntry(int index, bool ensurePreview) {
    if (index < 0 || index >= static_cast<int>(entries_.size())) return;
    selected_ = index;
    if (ensurePreview) showPreviewForSelection();
    ensureTreeRowVisible(selectedRowIndex());
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void PeekView::selectRelative(int delta) {
    const int count = static_cast<int>(entries_.size());
    if (count <= 0) return;
    int next = selected_ < 0 ? 0 : selected_ + delta;
    next %= count;
    if (next < 0) next += count;
    selectEntry(next, true);
}

bool PeekView::currentLocation(PeekLocation *out) const {
    if (!out || selected_ < 0 || selected_ >= static_cast<int>(entries_.size())) return false;
    *out = entries_[static_cast<size_t>(selected_)].location;
    return true;
}

int PeekView::selectedLine() const {
    if (selected_ < 0 || selected_ >= static_cast<int>(entries_.size())) return -1;
    return entries_[static_cast<size_t>(selected_)].location.line;
}

bool PeekView::previewFocused() const {
    return preview_ && GetFocus() == preview_;
}

void PeekView::showPreviewForSelection() {
    if (!preview_ || selected_ < 0 || selected_ >= static_cast<int>(entries_.size())) return;
    const Entry &entry = entries_[static_cast<size_t>(selected_)];
    if (entry.group < 0 || entry.group >= static_cast<int>(groups_.size())) return;
    Group &group = groups_[static_cast<size_t>(entry.group)];
    if (!group.textLoaded) computeEntryPreviews(group);

    const bool groupChanged = currentPreviewGroup_ != entry.group;
    if (groupChanged) {
        currentPreviewGroup_ = entry.group;
        const LanguageId languageId = languageIdForPath(group.path);
        applyPreviewLanguage(languageId);
        SendMessageW(preview_, WM_SETREDRAW, FALSE, 0);
        SendMessageW(preview_, SCI_SETREADONLY, 0, 0);
        SendMessageW(preview_, SCI_CLEARALL, 0, 0);
        SendMessageW(preview_, SCI_SETTEXT, 0,
                     reinterpret_cast<LPARAM>(group.text.c_str()));
        SendMessageW(preview_, SCI_EMPTYUNDOBUFFER, 0, 0);
        SendMessageW(preview_, SCI_SETREADONLY, 1, 0);
        SendMessageW(preview_, SCI_COLOURISE, 0, -1);
    const int maxLine = std::max(1, static_cast<int>(SendMessageW(
    preview_, SCI_GETLINECOUNT, 0, 0)));
    const std::string digits = std::to_string(std::max(100, maxLine));
        const int numberWidth = static_cast<int>(SendMessageW(
                                    preview_, SCI_TEXTWIDTH, STYLE_LINENUMBER,
                                    reinterpret_cast<LPARAM>(digits.c_str()))) +
                                scale(14);
        SendMessageW(preview_, SCI_SETMARGINWIDTHN, 0, numberWidth);
        SendMessageW(preview_, SCI_SETFIRSTVISIBLELINE, 0, 0);
        SendMessageW(preview_, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(preview_, nullptr, TRUE);
    }

    // Highlight the definition range with peekViewEditor.matchHighlightBackground.
    const long long length = static_cast<long long>(SendMessageW(preview_, SCI_GETLENGTH, 0, 0));
    SendMessageW(preview_, SCI_SETINDICATORCURRENT, kPreviewIndicator, 0);
    SendMessageW(preview_, SCI_INDICATORCLEARRANGE, 0, static_cast<LPARAM>(length));
    auto byteAt = [&](int line, int column) -> long long {
        if (line < 0 || line >= static_cast<int>(group.lineStarts.size()))
            return static_cast<long long>(group.text.size());
        const size_t start = group.lineStarts[static_cast<size_t>(line)];
        size_t end = line + 1 < static_cast<int>(group.lineStarts.size())
                         ? group.lineStarts[static_cast<size_t>(line + 1)]
                         : group.text.size();
        while (end > start && (group.text[end - 1] == '\n' || group.text[end - 1] == '\r')) --end;
        const std::string lineText = group.text.substr(start, end - start);
        return static_cast<long long>(start) +
               LspClient::utf16ToByteOffset(lineText, column);
    };
    long long startByte = byteAt(entry.location.line, entry.location.character);
    long long endByte = byteAt(entry.location.endLine, entry.location.endCharacter);
    if (endByte <= startByte) endByte = startByte + 1;
    startByte = std::clamp<long long>(startByte, 0, length);
    endByte = std::clamp<long long>(endByte, startByte, length);
    if (endByte > startByte) {
        SendMessageW(preview_, SCI_INDICATORFILLRANGE, static_cast<WPARAM>(startByte),
                     static_cast<LPARAM>(endByte - startByte));
    }

    // Reveal the selected definition near the centre of the preview, like
    // `revealRangeInCenter` (also when moving between locations in one file).
    {
        RECT pr{};
        GetClientRect(preview_, &pr);
        const int lineHeight = std::max<int>(
            1, static_cast<int>(SendMessageW(preview_, SCI_TEXTHEIGHT, 0, 0)));
        const int visibleLines =
            std::max(1, static_cast<int>(pr.bottom - pr.top) / lineHeight);
        const int targetLine = std::max(0, entry.location.line);
        const int first = std::max(0, targetLine - visibleLines / 2);
        SendMessageW(preview_, SCI_SETFIRSTVISIBLELINE, static_cast<WPARAM>(first), 0);
        InvalidateRect(preview_, nullptr, TRUE);
    }
}

void PeekView::updateTitle() {
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void PeekView::setLocations(std::vector<PeekLocation> locations) {
    if (!visible_ || !window_) return;
    if (locations.empty()) {
        closeInternal(true);
        return;
    }
    loading_ = false;
    rebuildGroups(std::move(locations));
    currentPreviewGroup_ = -1;
    if (preview_) {
        const RECT pr = previewRect();
        MoveWindow(preview_, pr.left, pr.top,
                   std::max(1, static_cast<int>(pr.right - pr.left)),
                   std::max(1, static_cast<int>(pr.bottom - pr.top)), TRUE);
        ShowWindow(preview_, SW_SHOW);
    }
    selectNearest(sourcePath_, anchorLine_, anchorCharacter_);
    SetFocus(window_);
    InvalidateRect(window_, nullptr, TRUE);
}

void PeekView::closeInternal(bool focusEditor) {
    if (!visible_) return;
    visible_ = false;
    loading_ = false;
    draggingSplit_ = false;
    if (window_ && GetCapture() == window_) ReleaseCapture();
    if (window_ && IsWindow(window_)) {
        ShowWindow(window_, SW_HIDE);
        windowShown_ = false;
    }
    if (preview_) {
        ShowWindow(preview_, SW_HIDE);
        if (IsWindow(preview_)) {
            SendMessageW(preview_, SCI_SETREADONLY, 0, 0);
            SendMessageW(preview_, SCI_CLEARALL, 0, 0);
            SendMessageW(preview_, SCI_SETREADONLY, 1, 0);
        }
    }
    entries_.clear();
    groups_.clear();
    rows_.clear();
    selected_ = -1;
    totalLocations_ = 0;
    treeScroll_ = 0;
    hoverRow_ = -1;
    hoverPart_ = 0;
    currentPreviewGroup_ = -1;
    titleMeta_.clear();
    if (focusEditor && editor_ && IsWindow(editor_)) SetFocus(editor_);
    if (closeHandler_) closeHandler_();
}

void PeekView::close() { closeInternal(true); }

void PeekView::openSelected() {
    if (loading_ || selected_ < 0 || selected_ >= static_cast<int>(entries_.size())) return;
    const PeekLocation location = entries_[static_cast<size_t>(selected_)].location;
    closeInternal(false);
    if (openHandler_) openHandler_(location);
}

void PeekView::ensureTreeRowVisible(int row) {
    if (row < 0) return;
    const int rh = rowHeight();
    const int viewHeight = std::max(1, bodyHeight_ - 3);
    const int top = row * rh;
    if (top < treeScroll_) treeScroll_ = top;
    if (top + rh > treeScroll_ + viewHeight) treeScroll_ = top + rh - viewHeight;
    const int content = static_cast<int>(rows_.size()) * rh;
    treeScroll_ = std::clamp(treeScroll_, 0, std::max(0, content - viewHeight));
}

void PeekView::ensurePreviewRowVisible() {}

void PeekView::paint(HDC dc) {
    if (!window_) return;
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) return;

    fillSolid(dc, client, toColor(theme_.editorBackground));

    // Upward arrow pointing from the widget to the symbol line (ZoneWidget.Arrow:
    // border triangle of height round(lineHeight / 3), centered on the symbol).
    if (arrowHeight_ > 0) {
        POINT points[3] = {{arrowX_, 0},
                           {arrowX_ - arrowHeight_, arrowHeight_},
                           {arrowX_ + arrowHeight_, arrowHeight_}};
        HBRUSH brush = CreateSolidBrush(toColor(theme_.peekViewBorder));
        HGDIOBJ old = SelectObject(dc, brush);
        HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
        Polygon(dc, points, 3);
        SelectObject(dc, oldPen);
        SelectObject(dc, old);
        DeleteObject(brush);
    }

    const RECT header = headerRect();
    fillSolid(dc, header, toColor(theme_.peekViewTitleBackground));
    RECT body{0, bodyTop_, width, height - 1};
    if (!loading_) {
        RECT tree = treeRect();
        tree.bottom = height - 1;
        fillSolid(dc, tree, toColor(theme_.peekViewResultsBackground));
        RECT preview{0, bodyTop_, previewWidth_, height - 1};
        fillSolid(dc, preview, toColor(theme_.peekViewEditorBackground));
    } else {
        fillSolid(dc, body, toColor(theme_.peekViewEditorBackground));
    }

    // container border-top / border-bottom and the body border-top, 1 px
    // peekView.border.
    HPEN pen = CreatePen(PS_SOLID, 1, toColor(theme_.peekViewBorder));
    HGDIOBJ oldPen = SelectObject(dc, pen);
    auto hline = [&](int y) {
        MoveToEx(dc, 0, y, nullptr);
        LineTo(dc, width, y);
    };
    hline(header.top);
    if (bodyTop_ - 1 >= 0) hline(bodyTop_ - 1);
    hline(height - 1);
    SelectObject(dc, oldPen);
    DeleteObject(pen);

    paintHeader(dc);
    if (!loading_) paintTree(dc);
}

RECT PeekView::headerRect() const {
    return RECT{0, arrowHeight_, windowWidth_, arrowHeight_ + headHeight_};
}

RECT PeekView::closeRect() const {
    const int size = scale(24);
    const int right = windowWidth_ - scale(2);
    const RECT h = headerRect();
    return RECT{right - size, h.top, right, h.bottom};
}

RECT PeekView::previewRect() const {
    return RECT{0, bodyTop_, previewWidth_, std::max(bodyTop_ + 1, windowHeight_ - 1)};
}

RECT PeekView::treeRect() const {
    return RECT{previewWidth_, bodyTop_, windowWidth_,
                std::max(bodyTop_ + 1, windowHeight_ - 1)};
}

int PeekView::treeTop() const { return bodyTop_; }

int PeekView::splitX() const { return previewWidth_; }

int PeekView::selectedRowIndex() const {
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
        if (rows_[static_cast<size_t>(i)].entry >= 0 &&
            rows_[static_cast<size_t>(i)].entry == selected_) {
            return i;
        }
    }
    return -1;
}

void PeekView::paintHeader(HDC dc) {
    const RECT hdr = headerRect();
    if (loading_) {
        drawTextAt(dc, T(Str::PeekLoading), uiFont_, toColor(theme_.peekViewTitleForeground),
                   hdr.left + scale(20), hdr);
    } else if (selected_ >= 0 && selected_ < static_cast<int>(entries_.size())) {
        const Group &group = groups_[static_cast<size_t>(entries_[static_cast<size_t>(selected_)].group)];
        const std::wstring &primary = group.fileName;
        const std::wstring &secondary = group.dirName;
        const int left = hdr.left + scale(20);
        const int rightLimit = closeRect().left - scale(8);
        const int avail = std::max(0, rightLimit - left);

        HGDIOBJ oldFont = SelectObject(dc, uiFont_);
        SIZE primarySize{};
        GetTextExtentPoint32W(dc, primary.c_str(), static_cast<int>(primary.size()),
                              &primarySize);
        SIZE dashSize{};
        const wchar_t *dash = L"-";
        GetTextExtentPoint32W(dc, dash, 1, &dashSize);
        HGDIOBJ smallOld = SelectObject(dc, smallFont_);
        SIZE secondarySize{};
        if (!secondary.empty()) {
            GetTextExtentPoint32W(dc, secondary.c_str(), static_cast<int>(secondary.size()),
                                  &secondarySize);
        }
        SelectObject(dc, uiFont_);
        SIZE metaSize{};
        GetTextExtentPoint32W(dc, titleMeta_.c_str(), static_cast<int>(titleMeta_.size()),
                              &metaSize);
        SelectObject(dc, smallOld);
        SelectObject(dc, oldFont);

        const int gap = scale(6);
        const int metaGap = scale(4) + dashSize.cx + scale(4);
        const int total = primarySize.cx + (secondary.empty() ? 0 : gap + secondarySize.cx) +
                          (titleMeta_.empty() ? 0 : metaGap + metaSize.cx);
        if (total <= avail) {
            int x = left;
            drawTextAt(dc, primary, uiFont_, toColor(theme_.peekViewTitleForeground), x, hdr,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            x += primarySize.cx;
            if (!secondary.empty()) {
                x += gap;
                drawTextAt(dc, secondary, smallFont_,
                           toColor(theme_.peekViewTitleInfoForeground), x, hdr,
                           DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                x += secondarySize.cx;
            }
            if (!titleMeta_.empty()) {
                x += scale(4);
                drawTextAt(dc, L"-", uiFont_,
                           toColor(theme_.peekViewTitleInfoForeground), x, hdr,
                           DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                x += dashSize.cx + scale(4);
                drawTextAt(dc, titleMeta_, uiFont_,
                           toColor(theme_.peekViewTitleInfoForeground), x, hdr,
                           DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        } else {
            RECT rc{left, hdr.top, rightLimit, hdr.bottom};
            HGDIOBJ prev = SelectObject(dc, uiFont_);
            SetTextColor(dc, toColor(theme_.peekViewTitleForeground));
            SetBkMode(dc, TRANSPARENT);
            DrawTextW(dc, primary.c_str(), static_cast<int>(primary.size()), &rc,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            SelectObject(dc, prev);
        }
    }

    const RECT cr = closeRect();
    if (hoverPart_ == 1) {
        const Rgba hover = blendOver(theme_.toolbarHoverBackground,
                                     theme_.peekViewTitleBackground);
        const int radius = scale(5);
        HBRUSH brush = CreateSolidBrush(toColor(hover));
        HGDIOBJ oldBrush = SelectObject(dc, brush);
        HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
        RoundRect(dc, cr.left + scale(2), cr.top + scale(2), cr.right - scale(2),
                  cr.bottom - scale(2), radius * 2, radius * 2);
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(brush);
    }
    RECT glyph = cr;
    const int icon = scale(16);
    glyph.left = (cr.left + cr.right - icon) / 2;
    glyph.right = glyph.left + icon;
    glyph.top = (cr.top + cr.bottom - icon) / 2;
    glyph.bottom = glyph.top + icon;
    drawCodiconGlyph(dc, assetDir_, kCloseGlyph, 16, dpi_, theme_.iconForeground, glyph);
}

int PeekView::rowAtPoint(POINT pt) const {
    const RECT tr = treeRect();
    if (!pointIn(tr, pt)) return -1;
    const int contentY = pt.y - tr.top + treeScroll_;
    if (contentY < 0) return -1;
    const int index = contentY / rowHeight();
    if (index < 0 || index >= static_cast<int>(rows_.size())) return -1;
    return index;
}

void PeekView::paintTree(HDC dc) {
    const RECT tr = treeRect();
    if (tr.right <= tr.left || tr.bottom <= tr.top) return;
    const int rh = rowHeight();
    const int save = SaveDC(dc);
    IntersectClipRect(dc, tr.left, tr.top, tr.right, tr.bottom);
    SetBkMode(dc, TRANSPARENT);

    const Rgba resultBg = theme_.peekViewResultsBackground;
    const Rgba selectionBg =
        blendOver(theme_.peekViewResultsSelectionBackground, resultBg);
    const Rgba hoverBg = blendOver(theme_.listHoverBackground, resultBg);
    const Rgba matchBg = blendOver(theme_.peekViewResultsMatchHighlight, resultBg);

    const int firstRow = treeScroll_ / rh;
    const int offset = treeScroll_ % rh;
    int y = tr.top - offset;
    for (int i = firstRow; i < static_cast<int>(rows_.size()); ++i) {
        RECT rowRc{tr.left, y, tr.right, y + rh};
        if (rowRc.top >= tr.bottom) break;
        const Row &row = rows_[static_cast<size_t>(i)];
        const bool selected = row.entry >= 0 && row.entry == selected_;
        if (selected) {
            fillSolid(dc, rowRc, toColor(selectionBg));
        } else if (i == hoverRow_) {
            fillSolid(dc, rowRc, toColor(hoverBg));
        }
        if (row.entry < 0) {
            if (row.group < 0 || row.group >= static_cast<int>(groups_.size())) {
                y += rh;
                continue;
            }
            const Group &group = groups_[static_cast<size_t>(row.group)];
            int x = tr.left + scale(6);
            const RECT chevron{x, y, x + scale(16), y + rh};
            drawCodiconGlyph(dc, assetDir_,
                             group.expanded ? kChevronDownGlyph : kChevronRightGlyph,
                             16, dpi_,
                             selected ? theme_.peekViewResultsSelectionForeground
                                      : theme_.peekViewResultsLineForeground,
                             chevron);
            x += scale(16) + scale(2);
            const COLORREF fileFg = toColor(selected ? theme_.peekViewResultsSelectionForeground
                                                      : theme_.peekViewResultsFileForeground);
            const COLORREF dirFg = toColor(selected ? theme_.peekViewResultsSelectionForeground
                                                     : theme_.peekViewResultsLineForeground);
            HGDIOBJ old = SelectObject(dc, uiFont_);
            SIZE nameSize{};
            GetTextExtentPoint32W(dc, group.fileName.c_str(),
                                  static_cast<int>(group.fileName.size()), &nameSize);
            SelectObject(dc, old);
            RECT nameRc{x, y, tr.right - scale(34), y + rh};
            drawTextAt(dc, group.fileName, uiFont_, fileFg, x, nameRc);
            const int dirX = x + std::min<int>(
                static_cast<int>(nameSize.cx),
                std::max(0, static_cast<int>(tr.right) - scale(34) - x));
            if (dirX < tr.right - scale(34)) {
                RECT dirRc{dirX + scale(4), y, tr.right - scale(34), y + rh};
                drawTextAt(dc, group.dirName, smallFont_, dirFg, dirX + scale(4), dirRc);
            }
            // Count badge right-aligned, 12 px margin (reference-file .count).
            const std::wstring count = std::to_wstring(group.entries.size());
            HGDIOBJ bf = SelectObject(dc, smallFont_);
            SIZE countSize{};
            GetTextExtentPoint32W(dc, count.c_str(), static_cast<int>(count.size()),
                                  &countSize);
            SelectObject(dc, bf);
            const int badgeW =
                std::max(scale(18), static_cast<int>(countSize.cx) + scale(10));
            const int badgeH = scale(16);
            RECT badge{tr.right - scale(12) - badgeW, y + (rh - badgeH) / 2,
                       tr.right - scale(12), y + (rh + badgeH) / 2};
            HBRUSH badgeBrush = CreateSolidBrush(toColor(theme_.badgeBackground));
            HGDIOBJ oldBrush = SelectObject(dc, badgeBrush);
            HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
            RoundRect(dc, badge.left, badge.top, badge.right, badge.bottom, badgeH, badgeH);
            SelectObject(dc, oldPen);
            SelectObject(dc, oldBrush);
            DeleteObject(badgeBrush);
            drawTextAt(dc, count, smallFont_,
                       toColor(selected ? theme_.badgeForeground : theme_.badgeForeground),
                       badge.left + (badgeW - countSize.cx) / 2, badge,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        } else {
            const Entry &entry = entries_[static_cast<size_t>(row.entry)];
            const int indent = groups_.size() > 1 ? scale(18) : 0;
            const int x = tr.left + scale(6) + indent;
            RECT textRc{x, y, tr.right - scale(6), y + rh};
            const COLORREF fg = selected
                                    ? toColor(theme_.peekViewResultsSelectionForeground)
                                    : toColor(theme_.peekViewResultsLineForeground);
            if (entry.hasPreview) {
                HGDIOBJ old = SelectObject(dc, uiFont_);
                SIZE prefix{};
                SIZE match{};
                const int length = static_cast<int>(entry.previewText.size());
                const int hs = std::clamp(entry.highlightStart, 0, length);
                const int he = std::clamp(entry.highlightEnd, hs, length);
                if (hs > 0) {
                    GetTextExtentPoint32W(dc, entry.previewText.c_str(), hs, &prefix);
                }
                if (he > hs) {
                    GetTextExtentPoint32W(dc, entry.previewText.c_str() + hs, he - hs, &match);
                }
                SelectObject(dc, old);
                const int hlLeft = x + prefix.cx;
                const int hlRight = std::min(static_cast<int>(textRc.right),
                                             hlLeft + static_cast<int>(match.cx));
                if (hlRight > hlLeft && hlLeft < textRc.right) {
                    RECT hl{hlLeft, y + scale(3), hlRight, y + rh - scale(3)};
                    fillSolid(dc, hl, toColor(selected ? matchBg : matchBg));
                }
                HGDIOBJ prev = SelectObject(dc, uiFont_);
                SetTextColor(dc, fg);
                SetBkMode(dc, TRANSPARENT);
                DrawTextW(dc, entry.previewText.c_str(), length, &textRc,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS |
                              DT_NOPREFIX | DT_EXPANDTABS);
                SelectObject(dc, prev);
            } else {
                std::wstring fallback = fileNameOf(entry.location.path) + L":" +
                                        std::to_wstring(entry.location.line + 1) + L":" +
                                        std::to_wstring(entry.location.character + 1);
                drawTextAt(dc, fallback, uiFont_, fg, x, textRc);
            }
        }
        y += rh;
    }
    RestoreDC(dc, save);
}

LRESULT CALLBACK PeekView::previewProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                       UINT_PTR, DWORD_PTR ref) {
    auto *self = reinterpret_cast<PeekView *>(ref);
    if (self && msg == WM_KEYDOWN) {
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        if (wParam == VK_ESCAPE) {
            self->closeInternal(true);
            return 0;
        }
        if (wParam == VK_F4) {
            self->selectRelative(shift ? -1 : 1);
            return 0;
        }
        if (wParam == VK_TAB) {
            if (self->window_) SetFocus(self->window_);
            return 0;
        }
        if (wParam == VK_RETURN && (GetKeyState(VK_CONTROL) & 0x8000)) {
            self->openSelected();
            return 0;
        }
    }
    if (self && msg == WM_LBUTTONDBLCLK) {
        self->openSelected();
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK PeekView::windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto *self = reinterpret_cast<PeekView *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) return self->handle(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT PeekView::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(window_, &ps);
            if (dc) {
                paint(dc);
                EndPaint(window_, &ps);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (draggingSplit_) {
                const int minPreview = std::min(scale(200), std::max(scale(80), windowWidth_ / 2));
                const int minTree = std::min(scale(100), std::max(scale(60), windowWidth_ / 3));
                const int newPreview = std::clamp(static_cast<int>(pt.x), minPreview,
                                                  std::max(minPreview, windowWidth_ - minTree));
                if (windowWidth_ > 0) splitRatio_ = static_cast<double>(newPreview) / windowWidth_;
                layoutWindow(false);
                InvalidateRect(window_, nullptr, TRUE);
                return 0;
            }
            int part = 0;
            if (pointIn(closeRect(), pt)) {
                part = 1;
            } else if (pointIn(headerRect(), pt)) {
                part = 2;
            }
            const int row = rowAtPoint(pt);
            if (part != hoverPart_ || row != hoverRow_) {
                hoverPart_ = part;
                hoverRow_ = row;
                InvalidateRect(window_, nullptr, TRUE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            if (hoverPart_ != 0 || hoverRow_ != -1) {
                hoverPart_ = 0;
                hoverRow_ = -1;
                InvalidateRect(window_, nullptr, TRUE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (pointIn(closeRect(), pt)) {
                closeInternal(true);
                return 0;
            }
            if (pointIn(headerRect(), pt) && !loading_) {
                openSelected();
                return 0;
            }
            const RECT tr = treeRect();
            if (pointIn(tr, pt)) {
                const int split = splitX();
                if (std::abs(pt.x - split) <= scale(3) && pt.y >= bodyTop_) {
                    draggingSplit_ = true;
                    SetCapture(window_);
                    return 0;
                }
                const int row = rowAtPoint(pt);
                if (row >= 0) {
                    const Row &entryRow = rows_[static_cast<size_t>(row)];
                    if (entryRow.entry < 0) {
                        const Group &g = groups_[static_cast<size_t>(entryRow.group)];
                        const int twistyLeft = tr.left + scale(6);
                        const bool onTwisty = pt.x >= twistyLeft && pt.x <= twistyLeft + scale(16);
                        if (onTwisty) groups_[static_cast<size_t>(entryRow.group)].expanded = !g.expanded;
                        rebuildRows();
                        InvalidateRect(window_, nullptr, TRUE);
                    } else {
                        selectEntry(entryRow.entry, true);
                    }
                }
                SetFocus(window_);
                return 0;
            }
            if (std::abs(pt.x - splitX()) <= scale(3) && pt.y >= bodyTop_) {
                draggingSplit_ = true;
                SetCapture(window_);
            }
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const int row = rowAtPoint(pt);
            if (row >= 0 && rows_[static_cast<size_t>(row)].entry >= 0) {
                selectEntry(rows_[static_cast<size_t>(row)].entry, true);
                openSelected();
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (draggingSplit_) {
                draggingSplit_ = false;
                if (GetCapture() == window_) ReleaseCapture();
            }
            return 0;
        case WM_CAPTURECHANGED:
            draggingSplit_ = false;
            return 0;
        case WM_MOUSEWHEEL: {
            if (loading_) return 0;
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            const int rows = (delta / WHEEL_DELTA) * 3;
            const int content = static_cast<int>(rows_.size()) * rowHeight();
            const int viewHeight = std::max(1, bodyHeight_ - 3);
            treeScroll_ = std::clamp(treeScroll_ - rows * rowHeight(), 0,
                                     std::max(0, content - viewHeight));
            InvalidateRect(window_, nullptr, TRUE);
            return 0;
        }
        case WM_SETCURSOR: {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(window_, &pt);
            if (draggingSplit_) {
                SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
                return TRUE;
            }
            if (pointIn(closeRect(), pt) ||
                (!loading_ && pointIn(headerRect(), pt))) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            if (std::abs(pt.x - splitX()) <= scale(3) && pt.y >= bodyTop_) {
                SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
                return TRUE;
            }
            return DefWindowProcW(window_, msg, wParam, lParam);
        }
        case WM_KEYDOWN: {
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (wParam == VK_ESCAPE) {
                closeInternal(true);
                return 0;
            }
            if (wParam == VK_F4) {
                selectRelative(shift ? -1 : 1);
                return 0;
            }
            if (wParam == VK_UP) {
                selectRelative(shift ? -1 : -1);
                return 0;
            }
            if (wParam == VK_DOWN) {
                selectRelative(1);
                return 0;
            }
            if (wParam == VK_HOME) {
                selectEntry(0, true);
                return 0;
            }
            if (wParam == VK_END) {
                selectEntry(static_cast<int>(entries_.size()) - 1, true);
                return 0;
            }
            if (wParam == VK_RETURN) {
                openSelected();
                return 0;
            }
            if (wParam == VK_TAB && preview_) {
                SetFocus(preview_);
                return 0;
            }
            return 0;
        }
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            if (window_ && visible_) InvalidateRect(window_, nullptr, TRUE);
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) {
                // Do not close when focus moves to an owned child or menu; VS Code
                // keeps the peek open until Escape / the close action.
            }
            return 0;
        default:
            return DefWindowProcW(window_, msg, wParam, lParam);
    }
}

}  // namespace nc
