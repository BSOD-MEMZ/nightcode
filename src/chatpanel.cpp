#include "chatpanel.hpp"

#include <windowsx.h>
#include <shlwapi.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "i18n.hpp"
#include "icons.hpp"
#include "widgets.hpp"
#include "json.hpp"
#include "menupopup.hpp"
#include "wincompat.hpp"

namespace nc {
namespace {

namespace fs = std::filesystem;

std::shared_ptr<ChatMarkdownCache> makeMarkdownCache() {
    return std::shared_ptr<ChatMarkdownCache>(
        createChatMarkdownCache(), [](ChatMarkdownCache *cache) {
            if (cache) destroyChatMarkdownCache(cache);
        });
}

// The session directory lives in ChatSessionStore (chatsessions.cpp): the same
// AppData-then-exe-directory fallback, plus ordering and deletion, unit tested.
// The panel still reads and writes the file bodies itself, because the JSON keeps
// provider/model/tool fields the store does not need.

bool readSessionText(const fs::path &path, std::string &text) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 8 * 1024 * 1024) {
        CloseHandle(file);
        return false;
    }
    text.resize(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    const bool ok = ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &read, nullptr);
    CloseHandle(file);
    if (!ok) return false;
    text.resize(read);
    return true;
}

bool writeSessionText(const fs::path &path, const std::string &text) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written,
                              nullptr) &&
                    written == text.size();
    CloseHandle(file);
    return ok;
}

long long fileTimeNow() {
    FILETIME fileTime{};
    GetSystemTimeAsFileTime(&fileTime);
    ULARGE_INTEGER value{};
    value.LowPart = fileTime.dwLowDateTime;
    value.HighPart = fileTime.dwHighDateTime;
    return static_cast<long long>(value.QuadPart);
}

int jsonIntValue(const Json &value, const char *key, int fallback) {
    const Json *found = value.find(key);
    if (!found || found->type != Json::Type::Number) return fallback;
    return static_cast<int>(found->numberValue);
}

bool jsonBoolValue(const Json &value, const char *key, bool fallback) {
    const Json *found = value.find(key);
    if (!found || found->type != Json::Type::Bool) return fallback;
    return found->boolValue;
}

std::string jsonStringValue(const Json &value, const char *key,
                            const std::string &fallback = {}) {
    const Json *found = value.find(key);
    return found ? found->asString(fallback) : fallback;
}

constexpr wchar_t kClassName[] = L"NC_ChatPanel";
constexpr int kIdInput = 2001;

constexpr int kHoverNewChat = 1;
constexpr int kHoverHistory = 2;
constexpr int kHoverMore = 3;
constexpr int kHoverSend = 4;
constexpr int kHoverAttach = 5;
constexpr int kHoverMode = 6;
constexpr int kHoverModel = 7;
constexpr int kHoverChipClose = 8;
constexpr int kHoverScrollDown = 9;
constexpr int kHoverScrollbar = 10;

constexpr int kMenuModeAsk = 101;
constexpr int kMenuModeEdit = 102;
constexpr int kMenuModeAgent = 103;
constexpr int kMenuModelBase = 200;
constexpr int kMenuManageModels = 299;
constexpr int kMenuHistoryBase = 400;
constexpr int kMenuSessionOpen = 501;
constexpr int kMenuSessionDelete = 502;
constexpr int kMenuHideChat = 900;
constexpr int kMenuNoHistory = 901;
constexpr int kMenuCompact = 902;  // dsh-command-compact's /compact trigger
constexpr int kMenuUndoAiEdit = 903;  // restore the last file-tool checkpoint

COLORREF toColor(const Rgba &c) { return RGB(c.r, c.g, c.b); }

COLORREF blend(const Rgba &foreground, const Rgba &background) {
    if (foreground.a >= 255) return toColor(foreground);
    if (foreground.a <= 0) return toColor(background);
    const int a = foreground.a;
    auto mix = [a](uint8_t f, uint8_t b) {
        return static_cast<uint8_t>((f * a + b * (255 - a) + 127) / 255);
    };
    Rgba out{mix(foreground.r, background.r), mix(foreground.g, background.g),
             mix(foreground.b, background.b), 255};
    return toColor(out);
}

TouchConfig touchConfigFor(const Theme &theme, int dpi) {
    TouchConfig config;
    config.holdDelayMs = theme.touchHoldDelay;
    config.tapSlop = MulDiv(theme.touchTapSlop, dpi > 0 ? dpi : 96, 96);
    config.tapCountWindowMs = theme.touchTapCountWindow;
    config.pinchStepPercent = theme.touchPinchStepPercent;
    return config;
}

void fillRounded(HDC dc, const RECT &rect, COLORREF colour, int radius) {
    if (rect.right <= rect.left || rect.bottom <= rect.top) return;
    if (radius <= 0) {
        HBRUSH brush = CreateSolidBrush(colour);
        FillRect(dc, &rect, brush);
        DeleteObject(brush);
        return;
    }
    HBRUSH brush = CreateSolidBrush(colour);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);
}

void frameRounded(HDC dc, const RECT &rect, COLORREF colour, int radius) {
    if (rect.right <= rect.left || rect.bottom <= rect.top) return;
    HPEN pen = CreatePen(PS_SOLID, 1, colour);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    if (radius <= 0) {
        Rectangle(dc, rect.left, rect.top, rect.right, rect.bottom);
    } else {
        RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    }
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

RECT offsetRect(const RECT &rect, int dx, int dy) {
    RECT out = rect;
    OffsetRect(&out, dx, dy);
    return out;
}

std::wstring trimCopy(const std::wstring &text) {
    size_t first = 0;
    while (first < text.size() && iswspace(text[first])) ++first;
    size_t last = text.size();
    while (last > first && iswspace(text[last - 1])) --last;
    return text.substr(first, last - first);
}

std::wstring upperCase(std::wstring text) {
    if (!text.empty()) CharUpperBuffW(text.data(), static_cast<DWORD>(text.size()));
    return text;
}

std::wstring lowerCase(std::wstring text) {
    if (!text.empty()) CharLowerBuffW(text.data(), static_cast<DWORD>(text.size()));
    return text;
}

const char *fileIconFor(const std::wstring &name) {
    const size_t dot = name.find_last_of(L'.');
    std::wstring extension = dot == std::wstring::npos ? L"" : name.substr(dot + 1);
    std::transform(extension.begin(), extension.end(), extension.begin(), towlower);
    if (extension == L"c") return "seti-_c";
    if (extension == L"cc" || extension == L"cpp" || extension == L"cxx" || extension == L"h" ||
        extension == L"hpp" || extension == L"hxx" || extension == L"hh") {
        return "seti-_cpp";
    }
    if (extension == L"ts" || extension == L"tsx") return "seti-_typescript";
    if (extension == L"js" || extension == L"jsx") return "seti-_javascript";
    if (extension == L"json") return "seti-_json";
    if (extension == L"md") return "seti-_markdown";
    if (extension == L"css") return "seti-_css";
    if (extension == L"html" || extension == L"htm") return "seti-_html";
    if (extension == L"py") return "seti-_python";
    if (extension == L"rs") return "seti-_rust";
    if (extension == L"go") return "seti-_go";
    if (extension == L"java") return "seti-_java";
    return "seti-_default";
}

// Measures one line of text with `font`. The shell's drawText path caches a
// DirectWrite layout; the chat panel is GDI, so this is GetTextExtentPoint32 on
// the paint DC with the font selected for the duration of the call.
int measureTextWidth(HDC dc, const std::wstring &text) {
    if (text.empty()) return 0;
    SIZE size{};
    GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
    return size.cx;
}

const wchar_t *modeLabel(int mode) {    switch (mode) {
        case 1: return T(Str::ChatModeEdit);
        case 2: return T(Str::ChatModeAgent);
        default: return T(Str::ChatModeAsk);
    }
}

unsigned chatCodicon(const char *name) {
    if (!name) return 0;
    struct Entry { const char *name; unsigned codepoint; };
    static const Entry kEntries[] = {
        {"plus", 0xEA60u},
        {"history", 0xEA82u},
        {"more", 0xEA7Cu},
        {"chat-sparkle", 0xEC4Fu},
        {"close", 0xEA76u},
        {"attach", 0xEC34u},
        {"chevron-down", 0xEAB4u},
        {"chevron-right", 0xEAB6u},
        {"stop-circle", 0xEBA5u},
        {"arrow-up", 0xEAA1u},
        {"loading", 0xEABEu},
        {"check", 0xEAB2u},
        {"error", 0xEA87u},
        {"copy", 0xEBCCu},
        {"thumbsup", 0xEB6Cu},
        {"thumbsdown", 0xEB6Bu},
        {"refresh", 0xEB37u},
    };
    for (const Entry &entry : kEntries) {
        if (std::strcmp(entry.name, name) == 0) return entry.codepoint;
    }
    return 0;
}

constexpr int kToolLineGap = 6;
// Streaming relayout cadence: 10 re-measures per second cap the per-chunk
// layout cost while a reply streams (drainAi otherwise runs once per posted
// SSE event, which can be hundreds of times per second).
constexpr ULONGLONG kStreamRelayoutIntervalMs = 100;

}  // namespace

bool ChatPanel::create(HWND owner, const std::wstring &assetDir) {
    if (window_) return true;
    owner_ = owner;
    assetDir_ = assetDir;
    dpi_ = owner ? static_cast<int>(wincompat::dpiForWindow(owner)) : 96;
    if (dpi_ <= 0) dpi_ = 96;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = &ChatPanel::wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    window_ = CreateWindowExW(0, kClassName, L"", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                              0, 0, 0, 0, owner, nullptr, GetModuleHandleW(nullptr), this);
    if (!window_) return false;
    ensureFonts();

    TouchCallbacks touchCallbacks;
    touchCallbacks.pan = [this](int dx, int dy) { touchPan(dx, dy); };
    touchCallbacks.event = [this](const TouchEvent &event) { touchEvent(event); };
    touch_.attach(window_, std::move(touchCallbacks), touchConfigFor(theme_, dpi_));

    input_ = CreateWindowExW(0, L"EDIT", L"",
                             WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_LEFT,
                             0, 0, 10, 10, window_,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdInput)),
                             GetModuleHandleW(nullptr), nullptr);
    if (input_) {
        SendMessageW(input_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
        SendMessageW(input_, EM_SETLIMITTEXT, 16384, 0);
        SendMessageW(input_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(S(6), S(6)));
        SetWindowLongPtrW(input_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        oldEditProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
            input_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&ChatPanel::editProc)));
        showPlaceholder();
    }
    ShowWindow(window_, SW_HIDE);
    if (mention_.create(owner_, theme_)) {
        mention_.setAcceptHandler([this](const std::wstring &path) { insertMention(path); });
    }

    // The native agent backend is configured here so the demo conversation keeps
    // working when no credentials exist; send() reports the missing key instead of
    // silently pretending to answer.
    ai_.configure(loadAiConfig());
    ai_.setNotify(window_, kAiEventMessage);
    ai_.setToolsEnabled(true);
    reloadModels();
    refreshSessionList();
    return true;
}

void ChatPanel::reloadModels() {
    AiProviderStore store = loadAiProviderStore();
    models_ = store.providers;
    if (models_.empty()) models_.push_back(aiConfigForPreset("deepseek"));
    modelIndex_ = 0;
    bool found = false;
    for (int i = 0; i < static_cast<int>(models_.size()); ++i) {
        if (models_[i].providerId == store.active) {
            modelIndex_ = i;
            found = true;
            break;
        }
    }
    if (!found) {
        for (int i = 0; i < static_cast<int>(models_.size()); ++i) {
            if (models_[i].providerId == ai_.config().providerId) {
                modelIndex_ = i;
                break;
            }
        }
    }
    modelIndex_ = std::clamp(modelIndex_, 0, static_cast<int>(models_.size()) - 1);
    ai_.configure(models_[modelIndex_]);
    updateModelLabel();
}

void ChatPanel::typeForTest(const std::wstring &text) {
    if (!input_) return;
    SetWindowTextW(input_, text.c_str());
    const int length = GetWindowTextLengthW(input_);
    SendMessageW(input_, EM_SETSEL, static_cast<WPARAM>(length), static_cast<LPARAM>(length));
    placeholder_ = false;
    updateMention();
}

std::wstring ChatPanel::mentionDiagnostics() const {
    wchar_t buffer[256]{};
    swprintf_s(buffer, L"mention_visible=%d mention_items=%d mention_cache=%zu",
               mention_.visible() ? 1 : 0, mention_.itemCount(), mentionCache_.size());
    return buffer;
}

// Probe hooks for the streaming-relayout benchmark (chatpanel.hpp).
void ChatPanel::aiEventsForTest(const std::vector<AiEvent> &events) {
    const size_t countBefore = messages_.size();
    for (const AiEvent &event : events) handleAiEvent(event);
    finishDrain(countBefore);
}

void ChatPanel::userMessageForTest(const std::wstring &text) {
    addMessage(Role::User, text, true);
}

void ChatPanel::relayoutMessagesForTest() { relayoutMessages(); }

std::vector<std::pair<int, int>> ChatPanel::messageSpansForTest() const {
    std::vector<std::pair<int, int>> spans;
    spans.reserve(layouts_.size());
    for (const MessageLayout &layout : layouts_) {
        spans.emplace_back(layout.top, layout.height);
    }
    return spans;
}

std::wstring ChatPanel::acceptMentionForTest() {
    mention_.acceptSelected();
    return inputText();
}

std::string ChatPanel::promptForTest() const { return composePrompt(inputText()); }

void ChatPanel::updateModelLabel() {
    if (models_.empty()) {
        modelLabel_ = T(Str::ChatNoModel);
        return;
    }
    const int index = std::clamp(modelIndex_, 0, static_cast<int>(models_.size()) - 1);
    modelLabel_ = widenUtf8(models_[index].model);
}

void ChatPanel::destroyFonts() {
    for (HFONT *font : {&uiFont_, &boldFont_, &italicFont_, &boldItalicFont_, &h1Font_, &h2Font_,
                        &h3Font_, &codeFont_, &smallFont_, &titleFont_, &welcomeTitleFont_,
                        &welcomeMessageFont_}) {
        if (*font) {
            DeleteObject(*font);
            *font = nullptr;
        }
    }
}

void ChatPanel::ensureFonts() {
    destroyFonts();
    const wchar_t *family = uiFontFamily();
    auto make = [this, family](int sizePx, int weight, bool italic, const wchar_t *face) {
        return CreateFontW(-MulDiv(sizePx, dpi_, 96), 0, 0, 0, weight, italic ? TRUE : FALSE,
                           FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, face ? face : family);
    };
    uiFont_ = make(theme_.chatBodyFontSize, FW_NORMAL, false, nullptr);
    boldFont_ = make(theme_.chatBodyFontSize, FW_SEMIBOLD, false, nullptr);
    italicFont_ = make(theme_.chatBodyFontSize, FW_NORMAL, true, nullptr);
    boldItalicFont_ = make(theme_.chatBodyFontSize, FW_SEMIBOLD, true, nullptr);
    h1Font_ = make(theme_.chatHeading1Size, FW_SEMIBOLD, false, nullptr);
    h2Font_ = make(theme_.chatHeading2Size, FW_SEMIBOLD, false, nullptr);
    h3Font_ = make(theme_.chatHeading3Size, FW_SEMIBOLD, false, nullptr);
    codeFont_ = make(theme_.chatCodeFontSize, FW_NORMAL, false, L"Consolas");
    smallFont_ = make(theme_.chatSmallFontSize, FW_NORMAL, false, nullptr);
    titleFont_ = make(theme_.sectionFontSizePx, FW_NORMAL, false, nullptr);
    welcomeTitleFont_ = make(theme_.chatWelcomeTitleSize, FW_SEMIBOLD, false, nullptr);
    welcomeMessageFont_ = make(theme_.chatWelcomeMessageSize, FW_NORMAL, false, nullptr);
    if (input_) {
        SendMessageW(input_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
        SendMessageW(input_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(S(6), S(6)));
        InvalidateRect(input_, nullptr, TRUE);
    }
}

ChatFontSet ChatPanel::fonts() const {
    ChatFontSet set;
    set.body = uiFont_;
    set.bold = boldFont_;
    set.italic = italicFont_;
    set.boldItalic = boldItalicFont_;
    set.h1 = h1Font_;
    set.h2 = h2Font_;
    set.h3 = h3Font_;
    set.code = codeFont_;
    set.small = smallFont_;
    set.bodyLine = S(theme_.chatBodyLineHeight);
    set.codeLine = S(theme_.chatCodeFontSize + 6);
    set.bodySize = S(theme_.chatBodyFontSize);
    set.smallSize = S(theme_.chatSmallFontSize);
    set.h1Size = S(theme_.chatHeading1Size);
    set.h2Size = S(theme_.chatHeading2Size);
    set.h3Size = S(theme_.chatHeading3Size);
    set.spaceWidth = S(4);
    return set;
}

ChatMarkdownStyle ChatPanel::markdownStyle() const {
    ChatMarkdownStyle style;
    style.text = toColor(theme_.foreground);
    style.muted = toColor(theme_.descriptionForeground);
    style.link = toColor(theme_.textLinkForeground);
    style.codeText = toColor(theme_.textPreformatForeground);
    style.codeBackground = toColor(theme_.editorBackground);
    style.codeBorder = blend(theme_.chatRequestBorder, theme_.editorBackground);
    style.blockBorder = toColor(theme_.widgetBorder);
    style.quoteBackground = toColor(theme_.widgetBackground);
    style.quoteBorder = toColor(theme_.widgetBorder);
    style.toolbarBackground = toColor(theme_.editorBackground);
    style.toolbarForeground = toColor(theme_.iconForeground);
    style.toolbarBorder = blend(theme_.chatRequestBorder, theme_.editorBackground);
    for (int role = 0; role < static_cast<int>(TokenRole::Count); ++role) {
        style.token[role] = toColor(theme_.token(static_cast<TokenRole>(role)).foreground);
    }
    style.codeBlockRadius = S(theme_.chatCodeBlockRadius);
    style.codeBlockPadding = S(theme_.chatCodeBlockPadding);
    style.codeBlockToolbarHeight = S(theme_.chatCodeBlockToolbarHeight);
    style.codeBlockToolbarTop = S(theme_.chatCodeBlockToolbarTop);
    return style;
}

void ChatPanel::setTheme(const Theme &theme) {
    theme_ = theme;
    touch_.setConfig(touchConfigFor(theme_, dpi_));
    ensureFonts();
    mention_.setTheme(theme_);
    if (input_) SendMessageW(input_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
    if (inputBrush_) {
        DeleteObject(inputBrush_);
        inputBrush_ = nullptr;
    }
    if (window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void ChatPanel::setDpi(int dpi) {
    if (dpi <= 0 || dpi == dpi_) return;
    dpi_ = dpi;
    touch_.setConfig(touchConfigFor(theme_, dpi_));
    mention_.setDpi(dpi);
    ensureFonts();
    if (input_) SendMessageW(input_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
    if (window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void ChatPanel::setEditorContext(const std::wstring &fileName) {
    if (editorContext_ == fileName) return;
    editorContext_ = fileName;
    if (window_ && visible()) {
        layoutComposer();
        list_.bottom = composer_.top;
        clampScroll();
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void ChatPanel::setAiHost(AiHost *host) {
    host_ = host;
    ai_.setHost(host);
    if (host) ai_.setWorkspace(host->workspaceRoot());
}

void ChatPanel::ask(const std::wstring &prompt) {
    if (!window_ || !input_ || prompt.empty()) return;
    SetWindowTextW(input_, prompt.c_str());
    placeholder_ = false;
    send();
}

void ChatPanel::setMode(int mode) {
    mode_ = static_cast<Mode>(std::clamp(mode, 0, 2));
    layoutComposer();
    InvalidateRect(window_, nullptr, FALSE);
}

bool ChatPanel::visible() const { return window_ && IsWindowVisible(window_); }

void ChatPanel::show() {
    if (!window_) return;
    ShowWindow(window_, SW_SHOW);
    layout();
    if (stickToBottom_) scrollToBottom();
    if (input_) SetFocus(input_);
    InvalidateRect(window_, nullptr, TRUE);
}

void ChatPanel::hide() {
    if (!window_) return;
    mention_.hide();
    saveSession();
    ShowWindow(window_, SW_HIDE);
    if (owner_) SetFocus(owner_);
}

void ChatPanel::hideAndNotify() {
    hide();
    if (closeHandler_) closeHandler_();
}

void ChatPanel::toggle() {
    if (visible()) {
        hideAndNotify();
    } else {
        show();
    }
}

void ChatPanel::reposition(const RECT &rect) {
    if (!window_) return;
    SetWindowPos(window_, nullptr, rect.left, rect.top, rect.right - rect.left,
                 rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE);
    layout();
}

// ---------------------------------------------------------------- geometry

int ChatPanel::chipHeight() const {
    return (contextAttached_ && !editorContext_.empty())
               ? S(theme_.chatAttachmentHeight) + S(theme_.chatInputPadding)
               : 0;
}

int ChatPanel::inputLineCount(int textWidth) const {
    if (!input_) return 1;
    const int length = GetWindowTextLengthW(input_);
    if (length <= 0) return 1;
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(input_, text.data(), length + 1);
    text.resize(static_cast<size_t>(length));
    HDC dc = GetDC(input_);
    HGDIOBJ old = SelectObject(dc, uiFont_);
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    RECT rect{0, 0, std::max<int>(1, textWidth), 0};
    DrawTextW(dc, text.c_str(), -1, &rect, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old);
    ReleaseDC(input_, dc);
    return std::max<int>(1, (rect.bottom + metrics.tmHeight - 1) / std::max<int>(1, metrics.tmHeight));
}

int ChatPanel::editorHeightFor(int width) const {
    const int containerWidth = std::max<int>(1, width - 2 * S(theme_.chatInputMarginX));
    const int textWidth = containerWidth - 2 * (S(theme_.chatInputPadding) + S(1)) -
                          2 * S(theme_.chatInputPadding);
    const int lines = inputLineCount(textWidth);
    int height = std::max<int>(S(theme_.chatInputLineHeight) + 2 * S(theme_.chatInputEditorPadY),
                               lines * S(theme_.chatInputLineHeight) +
                                   2 * S(theme_.chatInputEditorPadY));
    const int fixed = chipHeight() + S(4) + S(theme_.chatActionSize) +
                      S(theme_.chatInputPadding) + S(theme_.chatInputPaddingTop) +
                      S(theme_.chatInputPaddingBottom);
    const int minEditor = S(theme_.chatInputLineHeight + 2 * theme_.chatInputEditorPadY);
    const int maxEditor = std::max<int>(minEditor, S(theme_.chatInputMaxHeight) - fixed);
    return std::min(height, maxEditor);
}

int ChatPanel::composerHeightFor(int width) const {
    const int editor = editorHeightFor(width);
    const int fixed = chipHeight() + S(4) + S(theme_.chatActionSize) +
                      S(theme_.chatInputPadding) + S(theme_.chatInputPaddingTop) +
                      S(theme_.chatInputPaddingBottom);
    return std::max<int>(S(theme_.chatInputMinHeight), fixed + editor);
}

void ChatPanel::layoutComposer() {
    if (!window_) return;
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    const int composerHeight = composerHeightFor(width);
    composer_ = {0, height - composerHeight, width, height};

    const int left = S(theme_.chatInputMarginX);
    const int right = width - S(theme_.chatInputMarginX);
    inputPart_ = {left, composer_.top + S(theme_.chatInputPaddingTop), right,
                  height - S(theme_.chatInputPaddingBottom)};
    inputContainer_ = inputPart_;

    const int pad = S(theme_.chatInputPadding);
    const int padY = S(theme_.chatInputEditorPadY);
    int y = inputContainer_.top;
    if (contextAttached_ && !editorContext_.empty()) {
        y += S(theme_.chatInputPadding);
        chipRect_ = {inputContainer_.left + pad + S(1), y,
                     inputContainer_.right - pad - S(1),
                     y + S(theme_.chatAttachmentHeight)};
        chipClose_ = {chipRect_.right - S(theme_.chatActionSize - 2), chipRect_.top + S(2),
                      chipRect_.right - S(1), chipRect_.bottom - S(2)};
        y = chipRect_.bottom + S(theme_.chatInputPadding);
    } else {
        chipRect_ = RECT{};
        chipClose_ = RECT{};
        y += padY;
    }

    const int border = S(1);
    const int textHeight = editorHeightFor(width) - 2 * padY;
    editRect_ = {inputContainer_.left + pad + border, y, inputContainer_.right - pad - border,
                 y + textHeight};
    y = editRect_.bottom + padY + S(theme_.spacingUnit);
    attachRect_ = {inputContainer_.left + pad, y, inputContainer_.left + pad + S(theme_.chatActionSize),
                   y + S(theme_.chatActionSize)};
    const int modeWidth =
        S(28) + [&] {
            HDC dc = GetDC(window_);
            HGDIOBJ old = SelectObject(dc, smallFont_);
            SIZE size{};
            GetTextExtentPoint32W(dc, modeLabel(static_cast<int>(mode_)),
                                  static_cast<int>(wcslen(modeLabel(static_cast<int>(mode_)))),
                                  &size);
            SelectObject(dc, old);
            ReleaseDC(window_, dc);
            return size.cx;
        }();
    modeRect_ = {attachRect_.right + S(2), y, attachRect_.right + S(2) + modeWidth,
                 y + S(theme_.chatActionSize)};
    sendRect_ = {inputContainer_.right - pad - S(theme_.chatActionSize), y,
                 inputContainer_.right - pad, y + S(theme_.chatActionSize)};
    HDC measureDc = GetDC(window_);
    HGDIOBJ measureFont = SelectObject(measureDc, smallFont_);
    SIZE modelSize{};
    GetTextExtentPoint32W(measureDc, modelLabel_.c_str(),
                          static_cast<int>(modelLabel_.size()), &modelSize);
    SelectObject(measureDc, measureFont);
    ReleaseDC(window_, measureDc);
    const int modelWidth = std::max(
        0, std::min<int>(modelSize.cx + S(24), sendRect_.left - modeRect_.right - S(10)));
    modelRect_ = {modeRect_.right + S(4), y, modeRect_.right + S(4) + modelWidth,
                  y + S(theme_.chatActionSize)};

    if (input_) {
        SetWindowPos(input_, nullptr, editRect_.left, editRect_.top,
                     std::max<int>(1, editRect_.right - editRect_.left),
                     std::max<int>(1, editRect_.bottom - editRect_.top),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void ChatPanel::layout() {
    if (!window_) return;
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    if (width <= 0 || height <= 0) return;
    header_ = {0, 0, width, S(theme_.chatHeaderHeight)};
    layoutComposer();
    list_ = {0, header_.bottom, width, composer_.top};
    const int padding = S(theme_.chatMessagePaddingX);
    const int gap = S(theme_.spacingUnit / 2);
    const int action = S(theme_.chatActionSize);
    const int rightPad = S(theme_.spacingUnit * 2);
    moreRect_ = {width - rightPad - action, (header_.bottom - action) / 2,
                 width - rightPad, (header_.bottom - action) / 2 + action};
    historyRect_ = {moreRect_.left - gap - action, moreRect_.top, moreRect_.left - gap,
                    moreRect_.bottom};
    newChatRect_ = {historyRect_.left - gap - action, moreRect_.top, historyRect_.left - gap,
                    historyRect_.bottom};
    relayoutMessages();
    clampScroll();
    if (stickToBottom_) scroll_ = maxScroll();
    scrollDownRect_ = RECT{};
    (void)padding;
    InvalidateRect(window_, nullptr, FALSE);
}

void ChatPanel::relayoutMessages() {
    // Keep the previous layouts (and thus their parsed-markdown caches) while
    // rebuilding, so a resize or a new message does not throw away every
    // document the next scroll frame would otherwise re-parse.
    std::vector<MessageLayout> previous = std::move(layouts_);
    layouts_.clear();
    if (!window_) return;
    HDC dc = GetDC(window_);
    int y = 0;
    for (size_t index = 0; index < messages_.size(); ++index) {
        const MessageLayout *reuse = index < previous.size() ? &previous[index] : nullptr;
        layouts_.push_back(measureMessage(index, dc, y, reuse));
        y = layouts_.back().top + layouts_.back().height;
    }
    ReleaseDC(window_, dc);
}

// Measures one message at cumulative offset y. The full rebuild
// (relayoutMessages) and the streaming fast path (relayoutStreamingMessage)
// share this body, so both produce identical geometry.
ChatPanel::MessageLayout ChatPanel::measureMessage(size_t index, HDC dc, int y,
                                                   const MessageLayout *reuse) const {
    const Message &message = messages_[index];
    MessageLayout layout;
    layout.top = y;
    std::shared_ptr<ChatMarkdownCache> textCache = reuse ? reuse->textCache : nullptr;
    if (!textCache) textCache = makeMarkdownCache();
    std::shared_ptr<ChatMarkdownCache> reasoningCache =
        reuse ? reuse->reasoningCache : nullptr;
    layout.textCache = textCache;
    layout.reasoningCache = reasoningCache;
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int padding = S(theme_.chatMessagePaddingX);
    const int contentWidth = std::max(1, width - 2 * padding);
    const int bubblePadX = S(theme_.chatBubblePaddingX);
    const int bubblePadY = S(theme_.chatBubblePaddingY);
    const int maxBubble = contentWidth * theme_.chatBubbleMaxPercent / 100;

    const int topPad = index == 0 ? (message.role == Role::User
                                        ? S(theme_.chatFirstItemPaddingTop)
                                        : S(theme_.spacingUnit * 2))
                                 : S(theme_.chatMessagePaddingY);
    y += topPad;

    if (message.role == Role::User) {
        ChatMarkdownResult wide =
            layoutChatMarkdownCached(dc, textCache.get(), message.text, 10000, fonts(),
                                     markdownStyle(), dpi_, false, 0, 0, -1, 0, 0);
        int natural = wide.naturalWidth;
        if (!wide.codeBlocks.empty()) natural = std::max(natural, S(theme_.chatCodeBubbleMinWidth));
        const int bubbleWidth =
            std::min(maxBubble, std::max(S(theme_.chatBubbleMinWidth), natural + 2 * bubblePadX));
        const int innerWidth = std::max(1, bubbleWidth - 2 * bubblePadX);
        ChatMarkdownResult measured = layoutChatMarkdownCached(
            dc, textCache.get(), message.text, innerWidth, fonts(), markdownStyle(), dpi_, false,
            0, 0, -1, 0, 0);
        const int bubbleHeight = measured.height + 2 * bubblePadY;
        layout.bubble = {padding + contentWidth - bubbleWidth, y,
                         padding + contentWidth, y + bubbleHeight};
        layout.content = {layout.bubble.left + bubblePadX, layout.bubble.top + bubblePadY,
                          layout.bubble.right - bubblePadX,
                          layout.bubble.bottom - bubblePadY};
        layout.code = std::move(measured.codeBlocks);
        y += bubbleHeight + S(theme_.chatMessagePaddingY);
    } else {
        const int detailGap = S(theme_.spacingUnit * 2);
        const int detailHeight = S(theme_.chatSmallFontSize + 5);
        const int detail = message.complete ? 0 : detailHeight + detailGap;
        const int toolLine =
            message.tools.empty() ? 0 : S(theme_.chatSmallFontSize + kToolLineGap);
        const int toolsHeight = static_cast<int>(message.tools.size()) * toolLine;
        // The collapsible reasoning part comes first, above the tool rows and
        // the answer: chatListRenderer renders content parts in arrival order
        // and the thinking part is the first one.
        int reasoningHeight = 0;
        if (!message.reasoning.empty()) {
            // chat.css:1906 — 2 px vertical padding around an 18 px line.
            const int headerHeight = S(22);
            int textHeight = 0;
            if (message.reasoningExpanded) {
                if (!reasoningCache) reasoningCache = makeMarkdownCache();
                layout.reasoningCache = reasoningCache;
                ChatMarkdownStyle reasoningStyle = markdownStyle();
                reasoningStyle.text = toColor(theme_.descriptionForeground);
                ChatMarkdownResult body = layoutChatMarkdownCached(
                    dc, reasoningCache.get(), message.reasoning,
                    contentWidth - 2 * S(3) - 2 * S(12), fonts(), reasoningStyle, dpi_, false, 0, 0,
                    -1, 0, 0);
                // chat.css:1831 body padding 4px 3px, chat.css:2675 run padding 6px 12px.
                textHeight = body.height + 2 * S(6) + 2 * S(4);
            }
            layout.reasoningTextHeight = textHeight;
            reasoningHeight = headerHeight + (textHeight > 0 ? textHeight + S(2) : 0);
            layout.reasoningHeader = {padding, y + S(theme_.spacingUnit * 2),
                                      width - padding,
                                      y + S(theme_.spacingUnit * 2) + headerHeight};
            // The fit-content header button: chevron 12 px, 4 px gap, label,
            // 2/6 px padding (chat.css:1886-1899).
            {
                HGDIOBJ oldFont = SelectObject(dc, smallFont_);
                const std::wstring label = message.reasoningDone
                                               ? T(Str::ChatReasoningDone)
                                               : T(Str::ChatReasoningTitle);
                layout.reasoningButton = {
                    layout.reasoningHeader.left, layout.reasoningHeader.top + S(2),
                    layout.reasoningHeader.left + S(2) + S(12) + S(4) +
                        measureTextWidth(dc, label) + S(6),
                    layout.reasoningHeader.bottom - S(2)};
                SelectObject(dc, oldFont);
            }
            if (textHeight > 0) {
                layout.reasoningBody = {padding, layout.reasoningHeader.bottom + S(2),
                                        width - padding,
                                        layout.reasoningHeader.bottom + S(2) + textHeight};
            }
        }
        layout.reasoningTop = y + S(theme_.spacingUnit * 2);
        layout.reasoningHeight = reasoningHeight;
        layout.toolsTop = y + S(theme_.spacingUnit * 2) + reasoningHeight + detail;
        layout.toolsHeight = toolsHeight;
        const int contentTop = layout.toolsTop + toolsHeight;
        layout.content = {padding, contentTop, width - padding, contentTop};
        ChatMarkdownResult measured = layoutChatMarkdownCached(
            dc, textCache.get(), message.text, contentWidth, fonts(), markdownStyle(), dpi_,
            false, 0, 0, -1, 0, 0);
        layout.code = measured.codeBlocks;
        const int markdownHeight = measured.height;
        layout.content.bottom = layout.content.top + markdownHeight;
        layout.showFooter = message.complete;
        if (message.complete) {
            layout.footer = {padding,
                             layout.content.bottom + S(theme_.chatFooterPaddingTop),
                             width - padding,
                             layout.content.bottom + S(theme_.chatFooterPaddingTop) +
                                 S(theme_.chatFooterHeight)};
            const int action = S(theme_.chatActionSize);
            const int gap = S(4);
            int x = layout.footer.left;
            for (int actionIndex = 0; actionIndex < 4; ++actionIndex) {
                layout.actions[actionIndex] = {x, layout.footer.top, x + action,
                                               layout.footer.top + action};
                x += action + gap;
            }
            y += S(theme_.spacingUnit * 2) + reasoningHeight + detail + toolsHeight +
                 markdownHeight + S(theme_.chatFooterPaddingTop) +
                 S(theme_.chatFooterHeight) + S(theme_.chatMessagePaddingY);
        } else {
            y += S(theme_.spacingUnit * 2) + reasoningHeight + detail + toolsHeight +
                 markdownHeight + S(theme_.chatMessagePaddingY);
        }
    }
    layout.height = y - layout.top;
    return layout;
}

// Streaming fast path: drainAi used to rebuild the layout of every message on
// every queued AI event - a user bubble is measured twice (natural width at
// 10000 px, then final width), so a long conversation re-measured megabytes of
// markdown per SSE chunk. Only the streaming message changes between drains;
// reuse the cached layouts for everything before it and re-measure just the
// last one. Falls back to the full rebuild whenever the cache could be stale.
void ChatPanel::relayoutStreamingMessage() {
    if (layouts_.size() != messages_.size() || messages_.size() < 2) {
        relayoutMessages();
        return;
    }
    const MessageLayout &previous = layouts_[layouts_.size() - 2];
    HDC dc = GetDC(window_);
    layouts_.back() =
        measureMessage(messages_.size() - 1, dc, previous.top + previous.height, &layouts_.back());
    ReleaseDC(window_, dc);
}

int ChatPanel::contentHeight() const {
    if (layouts_.empty()) return 0;
    return layouts_.back().top + layouts_.back().height + S(theme_.spacingUnit * 2);
}

int ChatPanel::maxScroll() const {
    const int view = list_.bottom - list_.top;
    return std::max<int>(0, contentHeight() - view);
}

void ChatPanel::scrollToBottom() {
    scroll_ = maxScroll();
    stickToBottom_ = true;
    if (window_) InvalidateRect(window_, &list_, FALSE);
}

void ChatPanel::clampScroll() {
    scroll_ = std::max(0, std::min(scroll_, maxScroll()));
    if (scroll_ >= maxScroll() - 1) stickToBottom_ = true;
}

// ---------------------------------------------------------------- touch

void ChatPanel::dispatchTouchForTest(const TouchPoint *points, size_t count, long long nowMs) {
    touch_.dispatch(points, count, nowMs);
}

void ChatPanel::touchEvent(const TouchEvent &event) {
    if (event.type == TouchEventType::Start && touch_.gesture().activeCount() == 1) {
        POINT point{event.x, event.y};
        touchOnList_ = PtInRect(&list_, point) != 0;
    } else if (event.type == TouchEventType::Tap) {
        // Replay through WM_LBUTTONDOWN/UP so header, code-copy and footer
        // actions keep their one hit-test implementation.
        touchClickAt(event.x, event.y);
    }
    // Hold/context and pinch are no-ops in the chat panel today (no menu).
}

void ChatPanel::touchPan(int, int dy) {
    if (!touchOnList_ || dy == 0) return;
    scroll_ = std::clamp(scroll_ - dy, 0, maxScroll());
    stickToBottom_ = atBottom();
    if (window_) InvalidateRect(window_, &list_, FALSE);
}

void ChatPanel::touchClickAt(int x, int y) {
    if (!window_) return;
    const LPARAM at = MAKELPARAM(x, y);
    TouchReplayGuard replay;
    SendMessageW(window_, WM_LBUTTONDOWN, MK_LBUTTON, at);
    SendMessageW(window_, WM_LBUTTONUP, 0, at);
}

// ---------------------------------------------------------------- messages

void ChatPanel::addMessage(Role role, std::wstring text, bool complete) {
    Message message;
    message.role = role;
    message.text = std::move(text);
    message.complete = complete;
    messages_.push_back(std::move(message));
}

std::string ChatPanel::composePrompt(const std::wstring &text) const {
    std::wstring attachments;
    if (host_) {
        int attached = 0;
        for (size_t i = 0; i < text.size() && attached < 5; ++i) {
            if (text[i] != L'@') continue;
            if (i > 0 && !iswspace(text[i - 1])) continue;
            size_t cursor = i + 1;
            std::wstring path;
            if (cursor < text.size() && text[cursor] == L'"') {
                const size_t close = text.find(L'"', cursor + 1);
                if (close == std::wstring::npos) continue;
                path = text.substr(cursor + 1, close - cursor - 1);
                i = close;
            } else {
                while (cursor < text.size() && !iswspace(text[cursor]) &&
                       text[cursor] != L'@') {
                    path.push_back(text[cursor++]);
                }
                i = cursor - 1;
            }
            if (path.empty()) continue;
            std::string content;
            if (!host_->readWorkspaceFile(path, content)) continue;
            if (content.size() > 24 * 1024) content = content.substr(0, 24 * 1024) + "\n...";
            attachments += L"<file path=\"" + path + L"\">\n" + widenUtf8(content) +
                           L"\n</file>\n";
            ++attached;
        }
    }

    std::wstring prompt;
    if (!attachments.empty()) {
        prompt += L"<attachments>\n" + attachments + L"</attachments>\n\n";
    }
    prompt += L"<context>\nCurrent time: " + aiCurrentTimeLabel() + L"\n";
    if (host_ && contextAttached_) {
        const std::wstring file = host_->activeFile();
        const std::string selection = host_->activeSelection();
        if (!file.empty()) prompt += L"Active file: " + file + L"\n";
        if (!selection.empty()) {
            std::wstring wide = widenUtf8(selection);
            if (wide.size() > 8000) wide = wide.substr(0, 8000) + L"\n...";
            prompt += L"Selected text:\n```\n" + wide + L"\n```\n";
        }
    }
    prompt += L"</context>\n\n";
    prompt += text;
    return narrowUtf8(prompt);
}

const std::vector<std::wstring> &ChatPanel::mentionFiles() {
    const ULONGLONG now = GetTickCount64();
    if (mentionCache_.empty() || mentionCacheAt_ == 0 || now - mentionCacheAt_ > 5000) {
        mentionCache_ = host_ ? host_->workspaceFiles() : std::vector<std::wstring>();
        mentionCacheAt_ = now;
    }
    return mentionCache_;
}

void ChatPanel::updateMention() {
    if (!input_ || !host_) {
        mention_.hide();
        return;
    }
    const std::wstring text = inputText();
    DWORD start = 0;
    DWORD end = 0;
    SendMessageW(input_, EM_GETSEL, reinterpret_cast<WPARAM>(&start),
                 reinterpret_cast<LPARAM>(&end));
    const size_t caret = std::min<size_t>(start, text.size());
    size_t at = std::wstring::npos;
    for (size_t i = caret; i > 0; --i) {
        const wchar_t c = text[i - 1];
        if (c == L'\n') break;
        if (c == L'@') {
            if (i == 1 || iswspace(text[i - 2])) {
                at = i - 1;
                break;
            }
        }
    }
    if (at == std::wstring::npos) {
        mention_.hide();
        return;
    }
    std::wstring query = text.substr(at + 1, caret - at - 1);
    if (query.size() > 80 || query.find(L'"') != std::wstring::npos ||
        query.find(L'\n') != std::wstring::npos) {
        mention_.hide();
        return;
    }
    const std::wstring lowered = lowerCase(query);
    std::vector<std::wstring> matches;
    for (const std::wstring &file : mentionFiles()) {
        if (lowered.empty() || lowerCase(file).find(lowered) != std::wstring::npos) {
            matches.push_back(file);
            if (matches.size() >= 50) break;
        }
    }
    if (matches.empty()) {
        mention_.hide();
        return;
    }
    mentionStart_ = at;
    LRESULT position = SendMessageW(input_, EM_POSFROMCHAR, static_cast<WPARAM>(caret), 0);
    POINT point{0, editRect_.bottom - editRect_.top};
    if (position != -1) {
        point.x = GET_X_LPARAM(position);
        point.y = GET_Y_LPARAM(position);
    }
    ClientToScreen(input_, &point);
    RECT client{};
    GetClientRect(window_, &client);
    const int width = std::max<int>(S(220), client.right - 2 * S(theme_.chatInputMarginX));
    if (mention_.visible()) {
        mention_.updateItems(std::move(matches));
    } else {
        mention_.show(std::move(matches), point.x, point.y + S(22), width);
    }
}

void ChatPanel::insertMention(const std::wstring &path) {
    if (!input_) return;
    DWORD start = 0;
    DWORD end = 0;
    SendMessageW(input_, EM_GETSEL, reinterpret_cast<WPARAM>(&start),
                 reinterpret_cast<LPARAM>(&end));
    const size_t caret = start;
    const size_t from = std::min(mentionStart_, caret);
    std::wstring token = path.find(L' ') == std::wstring::npos ? L"@" + path + L" "
                                                               : L"@\"" + path + L"\" ";
    SendMessageW(input_, EM_SETSEL, static_cast<WPARAM>(from), static_cast<LPARAM>(caret));
    SendMessageW(input_, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(token.c_str()));
    mention_.hide();
    placeholder_ = false;
    SetFocus(input_);
}

void ChatPanel::send() {
    const std::wstring text = trimCopy(inputText());
    if (text.empty() || streaming_) return;
    mention_.hide();
    const std::string prompt = composePrompt(text);
    addMessage(Role::User, text);
    SetWindowTextW(input_, L"");
    addMessage(Role::Assistant, L"", false);
    relayoutMessages();
    stickToBottom_ = true;
    layoutComposer();
    list_.bottom = composer_.top;
    scrollToBottom();
    InvalidateRect(window_, nullptr, FALSE);
    showPlaceholder();
    if (input_) SetFocus(input_);

    if (host_) ai_.setWorkspace(host_->workspaceRoot());
    ai_.setPermission(mode_ == Mode::Ask
                          ? AiPermission::ViewOnly
                          : (mode_ == Mode::Edit ? AiPermission::WorkspaceWrite
                                                 : AiPermission::FullAccess));
    if (!ai_.config().valid()) ai_.configure(loadAiConfig());
    if (!ai_.config().valid()) {
        activity_.clear();
        messages_.back().text = T(Str::ChatNoApiKey);
        messages_.back().complete = true;
        relayoutMessages();
        InvalidateRect(window_, nullptr, FALSE);
        return;
    }
    if (!ai_.prompt(prompt)) {
        activity_.clear();
        messages_.back().text = T(Str::ChatError);
        messages_.back().complete = true;
        relayoutMessages();
        InvalidateRect(window_, nullptr, FALSE);
        return;
    }
    streaming_ = true;
    activity_ = T(Str::ChatThinking);
    relayoutMessages();
    InvalidateRect(window_, nullptr, FALSE);
}

void ChatPanel::drainAi() {
    if (!window_) return;
    AiEvent event;
    bool changed = false;
    const size_t countBefore = messages_.size();
    while (ai_.poll(event)) {
        handleAiEvent(event);
        changed = true;
    }
    if (!changed) return;
    finishDrain(countBefore);
}

// Shared tail of drainAi: relayout, stick-to-bottom and repaint. Streaming
// chunks only move the last message, so while a turn streams the re-measure is
// throttled to kStreamRelayoutIntervalMs (the skipped pass is flushed by the
// next drain or by the final event, which rebuilds everything anyway) and
// re-measures just the streaming message instead of the whole transcript.
void ChatPanel::finishDrain(size_t countBefore) {
    const bool sameStructure = countBefore == messages_.size();
    const bool complete = !messages_.empty() && messages_.back().complete;
    const ULONGLONG now = GetTickCount64();
    // The interval is measured from the start of the last flush and grows with
    // the flush's own cost (self-pacing, 100 ms floor): a slow flush that is
    // stamped after completion would make the very next drain immediately due
    // again, and the cap would never engage.
    const ULONGLONG interval = std::max(kStreamRelayoutIntervalMs,
                                        lastStreamRelayoutCostMs_ * 3);
    if (sameStructure && !complete && now - lastStreamRelayoutAt_ < interval) {
        pendingStreamRelayout_ = true;
    } else {
        const ULONGLONG started = GetTickCount64();
        if (sameStructure) {
            relayoutStreamingMessage();
        } else {
            relayoutMessages();
        }
        lastStreamRelayoutAt_ = started;
        lastStreamRelayoutCostMs_ = GetTickCount64() - started;
        pendingStreamRelayout_ = false;
    }
    if (stickToBottom_) scroll_ = maxScroll();
    InvalidateRect(window_, &list_, FALSE);
    InvalidateRect(window_, &header_, FALSE);
}

void ChatPanel::handleAiEvent(const AiEvent &event) {
    switch (event.kind) {
        case AiEventKind::Text: {
            if (messages_.empty() || messages_.back().role != Role::Assistant ||
                messages_.back().complete) {
                addMessage(Role::Assistant, L"", false);
            }
            // `chat.agent.thinkingStyle: 'collapsedPreview'` — the thinking part is
            // expanded while it streams and collapses the instant the first
            // non-thinking content part arrives (chatListRenderer.ts:1191-1199).
            Message &message = messages_.back();
            if (!message.reasoning.empty() && !message.reasoningDone) {
                message.reasoningDone = true;
                message.reasoningExpanded = false;
            }
            message.text += widenUtf8(event.text);
            message.complete = false;
            activity_.clear();
            streaming_ = true;
            break;
        }
        case AiEventKind::Reasoning:
            // The reasoning stream is rendered as a collapsible "Thinking..." part
            // (VS Code 1.104 chatThinkingContentPart.ts): the text accumulates into
            // the message's own `reasoning`, and the part is expanded while it
            // streams and collapses at the first non-reasoning content
            // (`chat.agent.thinkingStyle: collapsedPreview`, chatListRenderer.ts:1191-1199).
            if (messages_.empty() || messages_.back().role != Role::Assistant) {
                addMessage(Role::Assistant, L"", false);
            }
            messages_.back().reasoning += widenUtf8(event.text);
            messages_.back().complete = false;
            // Expanded while streaming (chat.agent.thinkingStyle collapsedPreview).
            messages_.back().reasoningExpanded = true;
            activity_ = T(Str::ChatThinking);
            break;
        case AiEventKind::ContextUsage:
            // The worker republished the measurement; the status bar reads it on
            // its next paint, so only the shell needs waking.
            if (owner_) InvalidateRect(owner_, nullptr, FALSE);
            break;
        case AiEventKind::Compacted: {
            // A condensation replaced older history. DSH appends one collapsed
            // notice row (CompactionItem); this is that row's text.
            if (messages_.empty() || messages_.back().role != Role::Assistant ||
                messages_.back().complete) {
                addMessage(Role::Assistant, L"", true);
            }
            Message &message = messages_.back();
            std::wstring notice = T(Str::ChatCompactDone);
            if (!event.text.empty()) {
                notice += L" \u00B7 ";
                notice += widenUtf8(event.text);
            }
            if (!message.text.empty()) message.text += L"\n\n";
            message.text += notice;
            message.complete = true;
            break;
        }
        case AiEventKind::ToolStart: {
            if (messages_.empty() || messages_.back().role != Role::Assistant) {
                addMessage(Role::Assistant, L"", false);
            }
            Message &message = messages_.back();
            ToolNote note;
            note.name = widenUtf8(event.text);
            note.detail = widenUtf8(event.detail);
            note.running = true;
            message.tools.push_back(std::move(note));
            message.complete = false;
            activity_ = message.tools.back().detail;
            break;
        }
        case AiEventKind::ToolEnd: {
            const std::wstring name = widenUtf8(event.text);
            if (!messages_.empty() && messages_.back().role == Role::Assistant) {
                auto &tools = messages_.back().tools;
                for (auto it = tools.rbegin(); it != tools.rend(); ++it) {
                    if (it->running && it->name == name) {
                        it->running = false;
                        it->ok = event.ok;
                        break;
                    }
                }
            }
            activity_.clear();
            break;
        }
        case AiEventKind::Todo: {
            // DSH renders the session's latest todo/write as a checklist block in
            // the transcript; the same Markdown task list goes into the running
            // answer so the user sees the plan next to the work.
            if (messages_.empty() || messages_.back().role != Role::Assistant ||
                messages_.back().complete) {
                addMessage(Role::Assistant, L"", false);
            }
            Message &message = messages_.back();
            if (!message.text.empty()) message.text += L"\n\n";
            message.text += widenUtf8(event.text);
            message.complete = false;
            activity_.clear();
            streaming_ = true;
            break;
        }
        case AiEventKind::Status:
            activity_ = widenUtf8(event.text);
            break;
        case AiEventKind::Error: {
            std::wstring label = T(Str::ChatError);
            if (!event.text.empty()) label += L"\n\n" + widenUtf8(event.text);
            if (messages_.empty() || messages_.back().role != Role::Assistant) {
                addMessage(Role::Assistant, label, true);
            } else {
                Message &message = messages_.back();
                if (!message.text.empty()) message.text += L"\n\n";
                message.text += label;
                message.complete = true;
            }
            streaming_ = false;
            activity_.clear();
            break;
        }
        case AiEventKind::Done:
            finishStream();
            saveSession();
            if (doneHandler_) {
                auto handler = doneHandler_;
                handler();
            }
            break;
    }
}

void ChatPanel::finishStream() {
    streaming_ = false;
    activity_.clear();
    if (!messages_.empty() && messages_.back().role == Role::Assistant) {
        messages_.back().complete = true;
    }
    relayoutMessages();
    clampScroll();
    if (stickToBottom_) scroll_ = maxScroll();
    InvalidateRect(window_, nullptr, FALSE);
}

void ChatPanel::stopStream() {
    if (!streaming_) return;
    ai_.cancel();
    streaming_ = false;
    activity_ = T(Str::ChatStopped);
    if (!messages_.empty() && messages_.back().role == Role::Assistant) {
        if (messages_.back().text.empty() && messages_.back().tools.empty()) {
            messages_.back().text = T(Str::ChatStopped);
        }
        messages_.back().complete = true;
    }
    relayoutMessages();
    InvalidateRect(window_, nullptr, FALSE);
    saveSession();
}

void ChatPanel::clear() {
    if (streaming_) stopStream();
    saveSession();
    ai_.reset();
    messages_.clear();
    layouts_.clear();
    sessionId_.clear();
    scroll_ = 0;
    stickToBottom_ = true;
    if (input_) {
        placeholder_ = false;
        SetWindowTextW(input_, L"");
        showPlaceholder();
    }
    refreshSessionList();
    layout();
    InvalidateRect(window_, nullptr, TRUE);
}

void ChatPanel::startNewSession() {
    if (streaming_) stopStream();
    saveSession();
    ai_.reset();
    messages_.clear();
    layouts_.clear();
    sessionId_.clear();
    scroll_ = 0;
    stickToBottom_ = true;
    relayoutMessages();
    layout();
    InvalidateRect(window_, nullptr, TRUE);
}

void ChatPanel::archiveCurrentSession() { saveSession(); }

void ChatPanel::saveSession() {
    if (messages_.empty() || !window_) return;
    if (sessionId_.empty()) {
        sessionId_ = ChatSessionStore::newId(fileTimeNow());
    }
    // The title is the first user line, whitespace-collapsed and truncated — the
    // rule VS Code's Copilot Chat uses to name a conversation, and the same one
    // the history picker shows.
    std::wstring firstUser;
    for (const Message &message : messages_) {
        if (message.role == Role::User) {
            firstUser = message.text;
            break;
        }
    }
    const std::wstring title = ChatSessionStore::deriveTitle(firstUser, T(Str::ChatTitle));

    Json root = Json::makeObject();
    root.set("version", Json::makeNumber(1));
    root.set("id", Json::makeString(narrowUtf8(sessionId_)));
    root.set("title", Json::makeString(narrowUtf8(title)));
    root.set("updated", Json::makeNumber(static_cast<double>(fileTimeNow())));
    root.set("mode", Json::makeNumber(static_cast<int>(mode_)));
    const AiConfig &config = ai_.config();
    root.set("providerId", Json::makeString(config.providerId));
    root.set("model", Json::makeString(config.model));
    root.set("effort", Json::makeString(config.effort));

    Json messages = Json::makeArray();
    for (const Message &message : messages_) {
        Json entry = Json::makeObject();
        entry.set("role", Json::makeString(message.role == Role::User ? "user" : "assistant"));
        entry.set("text", Json::makeString(narrowUtf8(message.text)));
        if (!message.tools.empty()) {
            Json tools = Json::makeArray();
            for (const ToolNote &tool : message.tools) {
                Json note = Json::makeObject();
                note.set("name", Json::makeString(narrowUtf8(tool.name)));
                note.set("detail", Json::makeString(narrowUtf8(tool.detail)));
                note.set("running", Json::makeBool(tool.running));
                note.set("ok", Json::makeBool(tool.ok));
                tools.push(std::move(note));
            }
            entry.set("tools", std::move(tools));
        }
        messages.push(std::move(entry));
    }
    root.set("messages", std::move(messages));

    const Json history = Json::parse(ai_.exportHistoryJson());
    if (history.isArray()) root.set("history", history);

    const fs::path path = ChatSessionStore::pathForId(sessionId_);
    if (!writeSessionText(path, root.dump())) return;
    refreshSessionList();
}

void ChatPanel::refreshSessionList() {
    // The store does the scanning, ordering and title parsing (and is unit tested);
    // the panel only needs the entries for its menu.
    sessions_.refresh(50);
    history_.clear();
    history_.reserve(sessions_.entries().size());
    for (const ChatSessionEntry &entry : sessions_.entries()) {
        Session session;
        session.title = entry.title;
        session.path = entry.path;
        session.updated = entry.updated;
        session.id = entry.id;
        history_.push_back(std::move(session));
    }
}

void ChatPanel::loadSessionFile(const std::wstring &path) {
    std::string text;
    if (!readSessionText(fs::path(path), text)) return;
    const Json root = Json::parse(text);
    if (!root.isObject()) return;
    if (streaming_) stopStream();
    ai_.reset();
    messages_.clear();
    sessionId_ = widenUtf8(jsonStringValue(root, "id"));
    mode_ = static_cast<Mode>(std::clamp(jsonIntValue(root, "mode", 0), 0, 2));

    if (const Json *messages = root.find("messages"); messages && messages->isArray()) {
        for (const Json &entry : messages->arrayValue) {
            if (!entry.isObject()) continue;
            Message message;
            message.role = jsonStringValue(entry, "role") == "user" ? Role::User : Role::Assistant;
            message.text = widenUtf8(jsonStringValue(entry, "text"));
            message.complete = true;
            if (const Json *tools = entry.find("tools"); tools && tools->isArray()) {
                for (const Json &note : tools->arrayValue) {
                    ToolNote tool;
                    tool.name = widenUtf8(jsonStringValue(note, "name"));
                    tool.detail = widenUtf8(jsonStringValue(note, "detail"));
                    tool.running = jsonBoolValue(note, "running", false);
                    tool.ok = jsonBoolValue(note, "ok", true);
                    message.tools.push_back(std::move(tool));
                }
            }
            messages_.push_back(std::move(message));
        }
    }
    if (const Json *history = root.find("history"); history && history->isArray()) {
        ai_.importHistoryJson(history->dump());
    }

    const std::string providerId = jsonStringValue(root, "providerId");
    const std::string model = jsonStringValue(root, "model");
    const std::string effort = jsonStringValue(root, "effort");
    if (!providerId.empty()) {
        for (int i = 0; i < static_cast<int>(models_.size()); ++i) {
            if (models_[i].providerId != providerId) continue;
            AiConfig config = models_[i];
            if (!model.empty()) config.model = model;
            if (!effort.empty()) config.effort = effort;
            ai_.configure(config);
            modelIndex_ = i;
            updateModelLabel();
            break;
        }
    }

    scroll_ = 0;
    stickToBottom_ = true;
    layout();
    scrollToBottom();
    InvalidateRect(window_, nullptr, TRUE);
}

void ChatPanel::restoreLastSession() {
    refreshSessionList();
    if (!history_.empty()) loadSessionFile(history_.front().path);
}

bool ChatPanel::compactNow(std::string *error) {    if (streaming_) {
        if (error) *error = nc::compactFailureMessage("busy");
        return false;
    }
    std::string failure;
    if (!ai_.compactNow(&failure)) {
        if (error) *error = failure;
        return false;
    }
    // The condense() replaced older history, so the visible conversation no longer
    // matches the model's. Append the durable notice DSH shows, with the numbers
    // the operation reported (dsh-client-ui-chat CompactionItem).
    const nc::ContextState state = ai_.contextState();
    if (messages_.empty() || messages_.back().role != Role::Assistant) {
        addMessage(Role::Assistant, L"", true);
    }
    std::wstring notice = nc::T(nc::Str::ChatCompactDone);
    if (state.lastCompactedItems > 0) {
        notice += L" \u00B7 ";
        notice += widenUtf8(nc::compactCommandReport(
            static_cast<size_t>(state.lastCompactedItems), state.lastCompactedTokens));
    }
    addMessage(Role::Assistant, notice, true);
    relayoutMessages();
    scrollToBottom();
    InvalidateRect(window_, nullptr, FALSE);
    saveSession();
    return true;
}

void ChatPanel::showDemoConversation() {
    if (!window_) return;
    if (streaming_) stopStream();
    ai_.reset();
    messages_.clear();
    mode_ = Mode::Ask;
    addMessage(Role::User, T(Str::ChatDemoQuestion));
    addMessage(Role::Assistant, T(Str::ChatDemoAnswer));
    relayoutMessages();
    stickToBottom_ = true;
    scroll_ = 0;
    layout();
    scrollToBottom();
    InvalidateRect(window_, nullptr, TRUE);
}

std::wstring ChatPanel::diagnostics() const {
    int codeTop = 0;
    int codeLeft = 0;
    int codeBottom = 0;
    int codeRight = 0;
    if (hoverCodeMessage_ >= 0 && hoverCodeMessage_ < static_cast<int>(layouts_.size())) {
        const MessageLayout &layout = layouts_[hoverCodeMessage_];
        if (hoverCodeIndex_ >= 0 && hoverCodeIndex_ < static_cast<int>(layout.code.size())) {
            const RECT &rect = layout.code[hoverCodeIndex_].block;
            codeLeft = layout.content.left + rect.left;
            codeTop = layout.content.top + rect.top;
            codeRight = layout.content.left + rect.right;
            codeBottom = layout.content.top + rect.bottom;
        }
    }
    wchar_t buffer[1200]{};
    swprintf_s(buffer,
               L"messages=%zu layouts=%zu streaming=%d complete_last=%d mode=%d "
               L"scroll=%d/%d list=%d,%d,%d,%d composer=%d header=%d hwnd=%p "
               L"hoverComposer=%d hoverMessage=%d hoverFooter=%d hoverCode=%d/%d "
               L"code=%d,%d,%d,%d ai_ready=%d ai_busy=%d ai_history=%zu last_len=%zu "
               L"last_tools=%zu",
               messages_.size(), layouts_.size(), streaming_ ? 1 : 0,
               messages_.empty() ? 0 : (messages_.back().complete ? 1 : 0),
               static_cast<int>(mode_), scroll_, maxScroll(), list_.left, list_.top,
               list_.right, list_.bottom, composer_.bottom - composer_.top,
               header_.bottom - header_.top, static_cast<void *>(window_), hover_,
               hoverMessage_, hoverFooterAction_, hoverCodeMessage_, hoverCodeIndex_,
               codeLeft, codeTop, codeRight, codeBottom, ai_.config().valid() ? 1 : 0,
               ai_.busy() ? 1 : 0, ai_.messageCount(),
               messages_.empty() ? 0 : messages_.back().text.size(),
               messages_.empty() ? 0 : messages_.back().tools.size());
    // History state, so a persisted-session round trip is verifiable from
    // --diag / --demo-chat instead of a screenshot.
    std::wstring result = buffer;
    wchar_t history[512]{};
    swprintf_s(history, L" sessions=%zu sessionId=%ls dir=%ls", sessions_.entries().size(),
               sessionId_.c_str(), ChatSessionStore::directory().c_str());
    result += history;
    return result;
}

// ---------------------------------------------------------------- painting

void ChatPanel::paint(HDC dc) {
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    if (width <= 0 || height <= 0) return;

    HDC target = dc;
    if (!memDC_ || memWidth_ != width || memHeight_ != height) {
        if (memDC_) {
            if (memOld_) SelectObject(memDC_, memOld_);
            DeleteDC(memDC_);
            memDC_ = nullptr;
        }
        if (memBitmap_) {
            DeleteObject(memBitmap_);
            memBitmap_ = nullptr;
        }
        memDC_ = CreateCompatibleDC(dc);
        if (memDC_) {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = width;
            info.bmiHeader.biHeight = -height;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void *bits = nullptr;
            memBitmap_ = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (memBitmap_) {
                memOld_ = SelectObject(memDC_, memBitmap_);
                memWidth_ = width;
                memHeight_ = height;
                target = memDC_;
            }
        }
    } else {
        target = memDC_;
    }

    fillRounded(target, client, toColor(theme_.sideBarBackground), 0);
    paintHeader(target);

    SaveDC(target);
    IntersectClipRect(target, list_.left, list_.top, list_.right, list_.bottom);
    if (messages_.empty()) {
        paintWelcome(target, list_);
    } else {
        for (size_t index = 0; index < layouts_.size() && index < messages_.size(); ++index) {
            paintMessage(target, static_cast<int>(index), layouts_[index]);
        }
    }
    RestoreDC(target, -1);

    paintComposer(target);
    paintScrollbar(target);
    if (!messages_.empty() && !atBottom()) {
        const int size = S(theme_.chatScrollDownSize);
        scrollDownRect_ = {list_.right - S(12) - size, list_.bottom - S(7) - size,
                           list_.right - S(12), list_.bottom - S(7)};
        fillRounded(target, scrollDownRect_,
                    toColor(theme_.buttonSecondaryBackground), S(14));
        drawCodiconGlyph(target, assetDir_, 0xEAB4u /* chevron-down */, 16, dpi_,
                         theme_.buttonSecondaryForeground, scrollDownRect_);
    } else {
        scrollDownRect_ = RECT{};
    }

    if (target != dc) BitBlt(dc, 0, 0, width, height, target, 0, 0, SRCCOPY);
}

void ChatPanel::paintHeader(HDC dc) {
    RECT header = header_;
    HBRUSH brush = CreateSolidBrush(toColor(theme_.sideBarBackground));
    FillRect(dc, &header, brush);
    DeleteObject(brush);
    RECT line{0, header.bottom - 1, header.right, header.bottom};
    HBRUSH lineBrush = CreateSolidBrush(toColor(theme_.panelBorder));
    FillRect(dc, &line, lineBrush);
    DeleteObject(lineBrush);

    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(dc, titleFont_);
    SetTextColor(dc, toColor(theme_.sideBarTitleForeground));
    RECT title{S(12), 0, newChatRect_.left - S(4), header.bottom};
    std::wstring label = upperCase(T(Str::ChatTitle));
    DrawTextW(dc, label.c_str(), -1, &title,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

    auto action = [&](const RECT &rect, const char *icon, int id) {
        if (hover_ == id) {
            fillRounded(dc, rect, blend(theme_.toolbarHoverBackground, theme_.sideBarBackground),
                        S(4));
        }
        drawCodiconGlyph(dc, assetDir_, chatCodicon(icon), 16, dpi_,
                         hover_ == id ? theme_.foreground : theme_.iconForeground, rect);
    };
    action(newChatRect_, "plus", kHoverNewChat);
    action(historyRect_, "history", kHoverHistory);
    action(moreRect_, "more", kHoverMore);
    SelectObject(dc, oldFont);
}

void ChatPanel::paintWelcome(HDC dc, const RECT &area) {
    const wchar_t *title = T(Str::ChatWelcomeTitle);
    std::wstring message = T(Str::ChatDisclaimer);
    if (mode_ == Mode::Edit) {
        title = T(Str::ChatWelcomeEditTitle);
        message = std::wstring(T(Str::ChatWelcomeEditMessage)) + L"\n\n" + T(Str::ChatDisclaimer);
    } else if (mode_ == Mode::Agent) {
        title = T(Str::ChatWelcomeAgentTitle);
        message = std::wstring(T(Str::ChatWelcomeAgentMessage)) + L"\n\n" + T(Str::ChatDisclaimer);
    }

    const int maxMessage =
        std::min(S(theme_.chatWelcomeMessageWidth), static_cast<int>(area.right) - S(40));
    HGDIOBJ oldFont = SelectObject(dc, welcomeMessageFont_);
    RECT measure{0, 0, std::max<int>(1, maxMessage), 0};
    DrawTextW(dc, message.c_str(), -1, &measure, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    const int messageHeight = measure.bottom;

    SelectObject(dc, welcomeTitleFont_);
    RECT titleMeasure{0, 0, area.right, 0};
    DrawTextW(dc, title, -1, &titleMeasure,
              DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
    const int titleHeight = titleMeasure.bottom;

    const int iconSize = S(theme_.chatWelcomeIconSize);
    const int iconMargin = S(theme_.chatWelcomeIconMargin);
    const int titleGap = S(5);
    const int messageGap = S(8);
    const int total = iconSize + iconMargin + titleGap + titleHeight + messageGap + messageHeight;
    int top = area.top + (area.bottom - area.top - total) / 2;
    top = std::max<int>(top, area.top + S(theme_.spacingUnit * 4));

    RECT icon{area.left + (area.right - area.left - iconSize) / 2, top,
              area.left + (area.right - area.left - iconSize) / 2 + iconSize,
              top + iconSize};
    drawCodiconGlyph(dc, assetDir_, 0xEC4Fu /* chat-sparkle */, theme_.chatWelcomeIconSize, dpi_,
                     theme_.iconForeground, icon);

    SetTextColor(dc, toColor(theme_.foreground));
    SelectObject(dc, welcomeTitleFont_);
    RECT titleRect{area.left + S(8), icon.bottom + iconMargin + titleGap, area.right - S(8),
                   icon.bottom + iconMargin + titleGap + titleHeight};
    DrawTextW(dc, title, -1, &titleRect,
              DT_CENTER | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);

    SetTextColor(dc, toColor(theme_.descriptionForeground));
    SelectObject(dc, welcomeMessageFont_);
    RECT messageRect{area.left + (area.right - area.left - maxMessage) / 2,
                     titleRect.bottom + messageGap,
                     area.left + (area.right - area.left - maxMessage) / 2 + maxMessage,
                     titleRect.bottom + messageGap + messageHeight};
    DrawTextW(dc, message.c_str(), -1, &messageRect,
              DT_CENTER | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, oldFont);
}

void ChatPanel::paintComposer(HDC dc) {
    // Header-like background behind the input part.
    RECT part = composer_;
    HBRUSH background = CreateSolidBrush(toColor(theme_.sideBarBackground));
    FillRect(dc, &part, background);
    DeleteObject(background);

    const int radius = S(theme_.chatInputRadius);
    fillRounded(dc, inputContainer_, toColor(theme_.inputBackground), radius);
    const bool focused = GetFocus() == input_;
    frameRounded(dc, inputContainer_,
                 toColor(focused ? theme_.focusBorder : theme_.inputBorder), radius);

    SetBkMode(dc, TRANSPARENT);

    // Context chip: a real file icon, 11 px label and a close button. The chip
    // sits inside the input container, like chat.css .chat-attached-context.
    if (contextAttached_ && !editorContext_.empty() && chipRect_.right > chipRect_.left) {
        frameRounded(dc, chipRect_, blend(theme_.chatRequestBorder, theme_.inputBackground),
                     S(4));
        RECT icon{chipRect_.left + S(4), chipRect_.top + S(2), chipRect_.left + S(18),
                  chipRect_.bottom - S(2)};
        drawAssetIcon(dc, assetDir_, fileIconFor(editorContext_), "normal", icon, 14, dpi_);
        HGDIOBJ old = SelectObject(dc, smallFont_);
        SetTextColor(dc, toColor(theme_.descriptionForeground));
        RECT text{icon.right + S(4), chipRect_.top, chipClose_.left - S(2), chipRect_.bottom};
        DrawTextW(dc, editorContext_.c_str(), -1, &text,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS |
                      DT_PATH_ELLIPSIS);
        SelectObject(dc, old);
        if (hover_ == kHoverChipClose) {
            fillRounded(dc, chipClose_, blend(theme_.toolbarHoverBackground, theme_.inputBackground),
                        S(3));
        }
        drawCodiconGlyph(dc, assetDir_, 0xEA76u /* close */, 12, dpi_,
                         theme_.iconForeground, chipClose_);
    }

    auto buttonHover = [&](const RECT &rect, int id) {
        if (hover_ == id) {
            fillRounded(dc, rect, blend(theme_.toolbarHoverBackground, theme_.inputBackground),
                        S(4));
        }
    };

    buttonHover(attachRect_, kHoverAttach);
    drawCodiconGlyph(dc, assetDir_, 0xEC34u /* attach */, 16, dpi_,
                     hover_ == kHoverAttach ? theme_.foreground : theme_.iconForeground,
                     attachRect_);

    buttonHover(modeRect_, kHoverMode);
    HGDIOBJ oldFont = SelectObject(dc, smallFont_);
    SetTextColor(dc, toColor(theme_.inputForeground));
    RECT modeText{modeRect_.left + S(6), modeRect_.top, modeRect_.right - S(12),
                  modeRect_.bottom};
    DrawTextW(dc, modeLabel(static_cast<int>(mode_)), -1, &modeText,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    RECT modeChevron{modeRect_.right - S(14), modeRect_.top, modeRect_.right - S(2),
                     modeRect_.bottom};
    drawCodiconGlyph(dc, assetDir_, 0xEAB4u /* chevron-down */, 12, dpi_,
                     theme_.iconForeground, modeChevron);

    buttonHover(modelRect_, kHoverModel);
    SetTextColor(dc, toColor(theme_.inputForeground));
    RECT modelText{modelRect_.left + S(6), modelRect_.top, modelRect_.right - S(14),
                   modelRect_.bottom};
    DrawTextW(dc, modelLabel_.c_str(), static_cast<int>(modelLabel_.size()), &modelText,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    RECT modelChevron{modelRect_.right - S(14), modelRect_.top, modelRect_.right - S(2),
                      modelRect_.bottom};
    drawCodiconGlyph(dc, assetDir_, 0xEAB4u /* chevron-down */, 12, dpi_,
                     theme_.iconForeground, modelChevron);
    SelectObject(dc, oldFont);

    const bool enabled = streaming_ || hasInput();
    buttonHover(sendRect_, kHoverSend);
    if (streaming_) {
        fillRounded(dc, sendRect_, toColor(theme_.buttonBackground),
                    (sendRect_.right - sendRect_.left) / 2);
        drawCodiconGlyph(dc, assetDir_, 0xEBA5u /* stop-circle */, 14, dpi_,
                         theme_.buttonForeground, sendRect_);
    } else if (enabled) {
        fillRounded(dc, sendRect_, toColor(theme_.buttonBackground),
                    (sendRect_.right - sendRect_.left) / 2);
        drawCodiconGlyph(dc, assetDir_, 0xEAA1u /* arrow-up */, 14, dpi_,
                         theme_.buttonForeground, sendRect_);
    } else {
        Rgba dimIcon = theme_.iconForeground;
        dimIcon.a = 140;
        drawCodiconGlyph(dc, assetDir_, 0xEAA1u /* arrow-up */, 14, dpi_, dimIcon, sendRect_);
    }
}

void ChatPanel::paintMessage(HDC dc, int index, const MessageLayout &layout) {
    const Message &message = messages_[index];
    const int top = list_.top + layout.top - scroll_;
    // The message is entirely outside the list. Skipping here matters: this
    // function used to lay out every message's markdown on every paint, even
    // the ones scrolled far out of view.
    if (top + layout.height <= list_.top || top >= list_.bottom) return;
    if (message.role == Role::User) {
        RECT bubble = offsetRect(layout.bubble, 0, list_.top - scroll_);
        if (bubble.bottom < list_.top || bubble.top > list_.bottom) return;
        fillRounded(dc, bubble,
                    blend(theme_.chatRequestBubbleBackground, theme_.sideBarBackground),
                    S(theme_.chatBubbleRadius));
        RECT content = offsetRect(layout.content, 0, list_.top - scroll_);
        layoutChatMarkdownCached(dc, layout.textCache.get(), message.text,
                                 content.right - content.left, fonts(), markdownStyle(), dpi_,
                                 true, content.left, content.top, -1, list_.top - content.top,
                                 list_.bottom - content.top);
        return;
    }

    if (!message.complete) {
        HGDIOBJ old = SelectObject(dc, smallFont_);
        SetTextColor(dc, toColor(theme_.descriptionForeground));
        std::wstring label = activity_;
        if (label.empty()) {
            label = T(Str::ChatWorking);
            const int dots = static_cast<int>((GetTickCount64() / 250) % 4);
            label.append(static_cast<size_t>(dots), L'.');
        }
        RECT detail{S(theme_.chatMessagePaddingX), top + S(theme_.spacingUnit * 2),
                    list_.right - S(theme_.chatMessagePaddingX),
                    top + S(theme_.spacingUnit * 2) + S(theme_.chatSmallFontSize + 5)};
        DrawTextW(dc, label.c_str(), -1, &detail,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(dc, old);
    }

    // The collapsible reasoning part sits above the tool rows and the answer.
    paintReasoning(dc, index, layout);

    if (!message.tools.empty()) {
        // VS Code's default tool row is `.progress-container`: flex, 7 px gap,
        // margin `0 0 6px 4px`, padding-top 2 px, a 12 px codicon and a 12 px
        // markdown label (chat.css:1934-1977). States: loading~spin while running,
        // check in debugIcon.startForeground #89D185 when done, error when denied
        // (chatToolInvocationSubPart.ts:37-50). No rail, no expand chevron.
        HGDIOBJ old = SelectObject(dc, smallFont_);
        const int iconSize = S(12);
        const int lineHeight = S(theme_.chatSmallFontSize + kToolLineGap);
        const int left = S(theme_.chatMessagePaddingX) + S(4);  // 4 px margin-left
        int y = list_.top + layout.toolsTop - scroll_;
        for (const ToolNote &tool : message.tools) {
            if (y + lineHeight > list_.top && y < list_.bottom) {
                // The icon column, vertically centred in the line.
                RECT icon{left, y + (lineHeight - iconSize) / 2, left + iconSize,
                          y + (lineHeight - iconSize) / 2 + iconSize};
                // States from chatToolInvocationSubPart.ts:37-50: running spins,
                // done shows the check in #89D185 (the generator's "green"
                // variant), denied/skipped shows error/circle-slash.
                const char *stateIcon = tool.running ? "loading" : (tool.ok ? "check" : "error");
                const Rgba stateColour = tool.running
                                             ? theme_.iconForeground
                                             : (tool.ok ? theme_.chartGreen
                                                        : theme_.editorErrorForeground);
                drawCodiconGlyph(dc, assetDir_, chatCodicon(stateIcon), 12, dpi_, stateColour,
                                 icon);
                // The label: 12 px at descriptionForeground, 7 px after the icon,
                // one line like VS Code's `.rendered-markdown.progress-step > p`.
                std::wstring label = tool.detail.empty() ? tool.name : tool.detail;
                SetTextColor(dc, toColor(theme_.descriptionForeground));
                RECT row{icon.right + S(7), y, list_.right - S(theme_.chatMessagePaddingX) - S(2),
                         y + lineHeight};
                DrawTextW(dc, label.c_str(), -1, &row,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            }
            y += lineHeight;
        }
        SelectObject(dc, old);
    }

    RECT content = offsetRect(layout.content, 0, list_.top - scroll_);
    const int hoverCode = hoverCodeMessage_ == index ? hoverCodeIndex_ : -1;
    ChatMarkdownResult result = layoutChatMarkdownCached(
        dc, layout.textCache.get(), message.text, content.right - content.left, fonts(),
        markdownStyle(), dpi_, true, content.left, content.top, hoverCode, list_.top - content.top,
        list_.bottom - content.top);
    if (hoverCode >= 0 && hoverCode < static_cast<int>(result.codeBlocks.size())) {
        drawCodiconGlyph(dc, assetDir_, 0xEBCCu /* copy */, 16, dpi_, theme_.iconForeground,
                         result.codeBlocks[hoverCode].copy);
    }

    const bool last = index == static_cast<int>(messages_.size()) - 1;
    if (message.complete && (last || hoverMessage_ == index)) {
        paintFooter(dc, index, layout);
    }
}

void ChatPanel::paintReasoning(HDC dc, int index, const MessageLayout &layout) {
    const Message &message = messages_[index];
    if (message.reasoning.empty() || layout.reasoningHeight <= 0) return;
    const int dy = list_.top - scroll_;
    const RECT header = offsetRect(layout.reasoningHeader, 0, dy);
    if (header.bottom < list_.top || header.top > list_.bottom) return;

    // Header: `.chat-used-context-label .monaco-button` — inline flex, 4 px gap,
    // 2 px 6 px 2 px 2 px padding, radius 4, 12 px descriptionForeground
    // (chat.css:1886-1899, 1870-1879). The chevron is 12 px and sits LEFT of the
    // label, because ButtonWithIcon appends the icon element first (button.ts:632).
    const bool expanded = message.reasoningExpanded;
    const RECT button = offsetRect(layout.reasoningButton, 0, dy);
    const std::wstring label = message.reasoningDone ? T(Str::ChatReasoningDone)
                                                     : T(Str::ChatReasoningTitle);

    if (hoverReasoning_ == index) {
        fillRounded(dc, button, blend(theme_.listHoverBackground, theme_.sideBarBackground),
                    S(4));
    }
    RECT chevron{button.left + S(2), button.top, button.left + S(2) + S(12), button.bottom};
    drawCodiconGlyph(dc, assetDir_,
                     expanded ? 0xEAB4u /* chevron-down */ : 0xEAB6u /* chevron-right */, 12,
                     dpi_, theme_.iconForeground, chevron);
    HGDIOBJ old = SelectObject(dc, smallFont_);
    SetTextColor(dc, toColor(hoverReasoning_ == index ? theme_.foreground
                                                     : theme_.descriptionForeground));
    RECT text{button.left + S(2) + S(12) + S(4), header.top, button.right - S(6),
              header.bottom};
    DrawTextW(dc, label.c_str(), -1, &text,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old);

    if (!expanded || layout.reasoningBody.right <= layout.reasoningBody.left) return;
    // Body: `.chat-used-context-list` — 1 px chat.requestBorder box, radius 4,
    // padding 4px 3px, no header/body separator (chat.css:1818-1836).
    const RECT body = offsetRect(layout.reasoningBody, 0, dy);
    if (body.bottom < list_.top || body.top > list_.bottom) return;
    fillRounded(dc, body, toColor(theme_.sideBarBackground), S(4));
    frameRounded(dc, body, blend(theme_.chatRequestBorder, theme_.sideBarBackground), S(4));
    // Each run is `padding: 6px 12px` with the text at descriptionForeground
    // (chat.css:2660-2675).
    const RECT inner{body.left + S(3) + S(12), body.top + S(4) + S(6),
                     body.right - S(3) - S(12), body.bottom};
    ChatMarkdownStyle style = markdownStyle();
    style.text = toColor(theme_.descriptionForeground);
    layoutChatMarkdownCached(dc, layout.reasoningCache.get(), message.reasoning,
                             inner.right - inner.left, fonts(), style, dpi_, true, inner.left,
                             inner.top, -1, list_.top - inner.top, list_.bottom - inner.top);
}

void ChatPanel::toggleReasoning(int index) {
    if (index < 0 || index >= static_cast<int>(messages_.size())) return;
    Message &message = messages_[index];
    if (message.reasoning.empty()) return;
    message.reasoningExpanded = !message.reasoningExpanded;
    relayoutMessages();
    clampScroll();
    InvalidateRect(window_, nullptr, FALSE);
}

void ChatPanel::paintFooter(HDC dc, int index, const MessageLayout &layout) {
    const Message &message = messages_[index];
    if (layout.footer.right <= layout.footer.left) return;
    const int dy = list_.top - scroll_;
    const char *icons[4] = {"copy", "thumbsup", "thumbsdown", "refresh"};
    for (int action = 0; action < 4; ++action) {
        RECT rect = offsetRect(layout.actions[action], 0, dy);
        if (rect.bottom < list_.top || rect.top > list_.bottom) continue;
        const bool selected =
            (action == 1 && message.thumbs > 0) || (action == 2 && message.thumbs < 0);
        if (selected) {
            fillRounded(dc, rect, blend(theme_.inputOptionActiveBackground, theme_.sideBarBackground),
                        S(4));
            frameRounded(dc, rect, toColor(theme_.inputOptionActiveBorder), S(4));
        } else if (hoverMessage_ == index && hoverFooterAction_ == action) {
            fillRounded(dc, rect, blend(theme_.toolbarHoverBackground, theme_.sideBarBackground),
                        S(4));
        }
        const bool hoveredAction = hoverMessage_ == index && hoverFooterAction_ == action;
        const Rgba actionColour =
            selected ? theme_.foreground
                     : (hoveredAction ? theme_.foreground : theme_.iconForeground);
        drawCodiconGlyph(dc, assetDir_, chatCodicon(icons[action]), 16, dpi_, actionColour, rect);
    }
}

void ChatPanel::paintScrollbar(HDC dc) {
    const int content = contentHeight();
    const int view = list_.bottom - list_.top;
    if (content <= view || view <= 0) return;
    const RECT thumb = scrollThumb();
    if (thumb.bottom <= thumb.top) return;
    // VS Code slider states: .active while dragged, :hover on hover, else base
    // (scrollbars.css:62-72). Shared thumb helper (widgets.hpp).
    const nc::widget::ScrollbarState state =
        draggingThumb_ ? nc::widget::ScrollbarState::Active
                       : (hover_ == kHoverScrollbar ? nc::widget::ScrollbarState::Hover
                                                    : nc::widget::ScrollbarState::Normal);
    nc::widget::paintScrollbarThumb(dc, thumb, state, theme_.sideBarBackground, theme_, dpi_);
}

RECT ChatPanel::scrollTrack() const {
    const int width = S(theme_.chatScrollbarWidth);
    return RECT{list_.right - width - S(2), list_.top + S(2), list_.right - S(2),
                list_.bottom - S(2)};
}

RECT ChatPanel::scrollThumb() const {
    const RECT track = scrollTrack();
    const int progress = maxScroll();
    if (progress <= 0) return RECT{};
    const int trackHeight = track.bottom - track.top;
    const int view = list_.bottom - list_.top;
    const int content = contentHeight();
    int height = view > 0 ? trackHeight * view / std::max(1, content) : trackHeight;
    height = std::max<int>(S(theme_.scrollbarMinSliderSize), std::min(height, trackHeight));
    const int top = track.top + (trackHeight - height) * scroll_ / progress;
    return RECT{track.left, top, track.right, top + height};
}

// ---------------------------------------------------------------- input

void ChatPanel::showPlaceholder() {
    if (!input_ || GetWindowTextLengthW(input_) > 0) {
        placeholder_ = false;
        if (input_) InvalidateRect(input_, nullptr, TRUE);
        return;
    }
    placeholder_ = true;
    if (input_) InvalidateRect(input_, nullptr, TRUE);
}

void ChatPanel::clearPlaceholder() {
    if (!placeholder_) return;
    placeholder_ = false;
    if (input_) InvalidateRect(input_, nullptr, TRUE);
}

void ChatPanel::paintPlaceholder(HWND edit) {
    if (!placeholder_ || !edit || GetWindowTextLengthW(edit) > 0) return;
    HDC dc = GetDC(edit);
    if (!dc) return;
    RECT rc{};
    GetClientRect(edit, &rc);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, toColor(theme_.inputPlaceholderForeground));
    HGDIOBJ old = SelectObject(dc, uiFont_);
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    RECT text = rc;
    text.left += S(6);
    text.right -= S(6);
    text.top += std::max<int>(0, (S(theme_.chatInputLineHeight) - metrics.tmHeight) / 2);
    DrawTextW(dc, T(Str::AskCopilot), -1, &text,
              DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old);
    ReleaseDC(edit, dc);
}

bool ChatPanel::hasInput() const {
    return input_ && GetWindowTextLengthW(input_) > 0;
}

std::wstring ChatPanel::inputText() const {
    if (!input_) return L"";
    const int length = GetWindowTextLengthW(input_);
    if (length <= 0) return L"";
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(input_, text.data(), length + 1);
    text.resize(static_cast<size_t>(length));
    return text;
}

// ---------------------------------------------------------------- clipboard / menus

void ChatPanel::copyText(const std::wstring &text) const {
    if (!window_ || text.empty()) return;
    if (!OpenClipboard(window_)) return;
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (memory) {
        void *target = GlobalLock(memory);
        if (target) {
            memcpy(target, text.c_str(), bytes);
            GlobalUnlock(memory);
            SetClipboardData(CF_UNICODETEXT, memory);
        } else {
            GlobalFree(memory);
        }
    }
    CloseClipboard();
}

void ChatPanel::copyCode(int messageIndex, int codeIndex) {
    if (messageIndex < 0 || messageIndex >= static_cast<int>(layouts_.size())) return;
    const MessageLayout &layout = layouts_[messageIndex];
    if (codeIndex < 0 || codeIndex >= static_cast<int>(layout.code.size())) return;
    copyText(layout.code[codeIndex].code);
}

void ChatPanel::showModeMenu() {
    std::vector<MenuItem> items{
        {kMenuModeAsk, T(Str::ChatModeAsk), nullptr},
        {kMenuModeEdit, T(Str::ChatModeEdit), nullptr},
        {kMenuModeAgent, T(Str::ChatModeAgent), nullptr},
    };
    POINT point{modeRect_.left, modeRect_.bottom};
    ClientToScreen(window_, &point);
    const int command = showMenuPopup(window_, point.x, point.y, items.data(),
                                      static_cast<int>(items.size()), theme_);
    if (command == kMenuModeAsk) mode_ = Mode::Ask;
    if (command == kMenuModeEdit) mode_ = Mode::Edit;
    if (command == kMenuModeAgent) mode_ = Mode::Agent;
    layoutComposer();
    InvalidateRect(window_, nullptr, TRUE);
    if (input_) SetFocus(input_);
}

void ChatPanel::showModelMenu() {
    std::vector<MenuItem> items;
    std::vector<std::wstring> labels;
    labels.reserve(models_.size());
    for (const AiConfig &model : models_) {
        labels.push_back(widenUtf8(model.providerLabel + " · " + model.model));
    }
    for (size_t i = 0; i < labels.size(); ++i) {
        items.push_back(MenuItem{kMenuModelBase + static_cast<int>(i), labels[i].c_str(), nullptr});
    }
    std::wstring manage = T(Str::ManageModels);
    items.push_back(MenuItem{kMenuManageModels, manage.c_str(), nullptr});
    POINT point{modelRect_.left, modelRect_.bottom};
    ClientToScreen(window_, &point);
    const int command = showMenuPopup(window_, point.x, point.y, items.data(),
                                      static_cast<int>(items.size()), theme_);
    if (command == kMenuManageModels) {
        if (modelDialogHandler_) modelDialogHandler_();
    } else if (command >= kMenuModelBase &&
               command < kMenuModelBase + static_cast<int>(models_.size())) {
        modelIndex_ = command - kMenuModelBase;
        ai_.configure(models_[static_cast<size_t>(modelIndex_)]);
        AiProviderStore store = loadAiProviderStore();
        store.active = models_[static_cast<size_t>(modelIndex_)].providerId;
        saveAiProviderStore(store);
        updateModelLabel();
        layoutComposer();
    }
    InvalidateRect(window_, nullptr, FALSE);
    if (input_) SetFocus(input_);
}

void ChatPanel::showMoreMenu() {
    // "Compact Conversation" mirrors dsh-command-compact: the on-demand trigger
    // for the condensation backend. It runs only when the agent is idle.
    MenuItem items[3]{{kMenuHideChat, T(Str::ChatHide), nullptr},
                      {kMenuCompact, T(Str::ChatCompactAction), nullptr},
                      {kMenuUndoAiEdit, T(Str::AiUndoLastEdit), nullptr}};
    POINT point{moreRect_.left, moreRect_.bottom};
    ClientToScreen(window_, &point);
    const int command = showMenuPopup(window_, point.x, point.y, items, 3, theme_);
    if (command == kMenuHideChat) {
        hideAndNotify();
    } else if (command == kMenuUndoAiEdit) {
        std::wstring message;
        if (host_ && host_->undoLastAiCheckpoint(message)) {
            activity_ = message;
        } else {
            activity_ = message.empty() ? T(Str::AiUndoUnavailable) : message;
        }
        InvalidateRect(window_, nullptr, FALSE);
        if (input_) SetFocus(input_);
        return;
    } else if (command == kMenuCompact) {
        std::string error;
        if (!compactNow(&error)) {
            activity_ = widenUtf8(error);
            InvalidateRect(window_, nullptr, FALSE);
        }
        if (input_) SetFocus(input_);
        return;
    }
    if (input_) SetFocus(input_);
}

// Copilot-style history picker. VS Code's chat view lists previous sessions in
// the Chat Sessions quick pick, newest first, with the relative age as the
// description and an inline delete action per row. This is the same shape using
// the themed popup menu: each row is "<title>   <age>", and a second menu offers
// Open / Delete for the chosen row.
void ChatPanel::showHistoryPicker() {
    refreshSessionList();
    if (history_.empty()) {
        POINT empty{historyRect_.left, historyRect_.bottom};
        ClientToScreen(window_, &empty);
        const MenuItem none[] = {{kMenuNoHistory, T(Str::ChatNoHistory), nullptr}};
        showMenuPopup(window_, empty.x, empty.y, none, 1, theme_);
        if (input_) SetFocus(input_);
        return;
    }
    // "just now" / "12m" / "3h" / "5d", the way Copilot ages a chat.
    auto ageLabel = [](long long ticks) {
        if (ticks <= 0) return std::wstring();
        FILETIME fileTime{};
        ULARGE_INTEGER value{};
        value.QuadPart = static_cast<ULONGLONG>(ticks);
        fileTime.dwLowDateTime = value.LowPart;
        fileTime.dwHighDateTime = value.HighPart;
        FILETIME nowFile{};
        GetSystemTimeAsFileTime(&nowFile);
        ULARGE_INTEGER now{};
        now.LowPart = nowFile.dwLowDateTime;
        now.HighPart = nowFile.dwHighDateTime;
        if (now.QuadPart <= value.QuadPart) return std::wstring(T(Str::ChatAgeJustNow));
        const long long minutes =
            static_cast<long long>((now.QuadPart - value.QuadPart) / 600000000LL);
        wchar_t buffer[32]{};
        if (minutes < 1) return std::wstring(T(Str::ChatAgeJustNow));
        if (minutes < 60) {
            swprintf_s(buffer, L"%lldm", minutes);
        } else if (minutes < 60 * 24) {
            swprintf_s(buffer, L"%lldh", minutes / 60);
        } else {
            swprintf_s(buffer, L"%lldd", minutes / (60 * 24));
        }
        return std::wstring(buffer);
    };

    std::vector<std::wstring> labels;
    labels.reserve(history_.size());
    for (const Session &session : history_) {
        std::wstring label = session.title;
        const std::wstring age = ageLabel(session.updated);
        if (!age.empty()) label += L"    " + age;
        labels.push_back(std::move(label));
    }
    std::vector<MenuItem> items;
    items.reserve(labels.size());
    for (size_t i = 0; i < labels.size(); ++i) {
        items.push_back(MenuItem{kMenuHistoryBase + static_cast<int>(i), labels[i].c_str(),
                                 nullptr});
    }
    POINT point{historyRect_.left, historyRect_.bottom};
    ClientToScreen(window_, &point);
    const int command = showMenuPopup(window_, point.x, point.y, items.data(),
                                      static_cast<int>(items.size()), theme_);
    if (command < kMenuHistoryBase ||
        command >= kMenuHistoryBase + static_cast<int>(history_.size())) {
        if (input_) SetFocus(input_);
        return;
    }
    const size_t index = static_cast<size_t>(command - kMenuHistoryBase);
    const Session chosen = history_[index];

    // Second step: open it, or delete it (Copilot's per-row action).
    const MenuItem actions[] = {
        {kMenuSessionOpen, T(Str::ChatSessionOpen), nullptr},
        {kMenuSessionDelete, T(Str::ChatSessionDelete), nullptr},
    };
    POINT anchor{historyRect_.left, historyRect_.bottom};
    ClientToScreen(window_, &anchor);
    const int action = showMenuPopup(window_, anchor.x, anchor.y, actions,
                                     static_cast<int>(std::size(actions)), theme_);
    if (action == kMenuSessionOpen) {
        if (chosen.path.empty()) return;
        saveSession();
        loadSessionFile(chosen.path);
    } else if (action == kMenuSessionDelete) {
        deleteSession(chosen.id);
    }
    if (input_) SetFocus(input_);
}

// Deletes one stored session. Deleting the open one leaves an empty chat (like
// VS Code: the transcript goes away with the file).
void ChatPanel::deleteSession(const std::wstring &id) {
    if (id.empty()) return;
    if (!sessions_.remove(id)) return;
    if (id == sessionId_) {
        if (streaming_) stopStream();
        ai_.reset();
        messages_.clear();
        layouts_.clear();
        sessionId_.clear();
        scroll_ = 0;
        stickToBottom_ = true;
        relayoutMessages();
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
    refreshSessionList();
}

void ChatPanel::showHistoryMenu() { showHistoryPicker(); }

// ---------------------------------------------------------------- hit testing

void ChatPanel::hitTest(POINT point) {
    const int oldHover = hover_;
    const int oldMessage = hoverMessage_;
    const int oldAction = hoverFooterAction_;
    const int oldCodeMessage = hoverCodeMessage_;
    const int oldCodeIndex = hoverCodeIndex_;
    const int oldReasoning = hoverReasoning_;
    hover_ = 0;
    hoverMessage_ = -1;
    hoverFooterAction_ = -1;
    hoverCodeMessage_ = -1;
    hoverCodeIndex_ = -1;
    hoverReasoning_ = -1;

    auto hit = [&point](const RECT &rect) {
        return point.x >= rect.left && point.x < rect.right && point.y >= rect.top &&
               point.y < rect.bottom;
    };
    if (hit(newChatRect_)) hover_ = kHoverNewChat;
    else if (hit(historyRect_)) hover_ = kHoverHistory;
    else if (hit(moreRect_)) hover_ = kHoverMore;
    else if (hit(sendRect_)) hover_ = kHoverSend;
    else if (hit(attachRect_)) hover_ = kHoverAttach;
    else if (hit(modeRect_)) hover_ = kHoverMode;
    else if (hit(modelRect_)) hover_ = kHoverModel;
    else if (!chipClose_.right ? false : hit(chipClose_)) hover_ = kHoverChipClose;
    else if (scrollDownRect_.right && hit(scrollDownRect_)) hover_ = kHoverScrollDown;
    else if (contentHeight() > list_.bottom - list_.top &&
             point.x >= scrollTrack().left - S(4) && point.x < list_.right &&
             point.y >= list_.top && point.y < list_.bottom) {
        hover_ = kHoverScrollbar;
    } else if (point.y >= list_.top && point.y < list_.bottom) {
        for (int index = static_cast<int>(layouts_.size()) - 1; index >= 0; --index) {
            const MessageLayout &layout = layouts_[index];
            const int top = list_.top + layout.top - scroll_;
            const int bottom = top + layout.height;
            if (point.y < top || point.y >= bottom) continue;
            hoverMessage_ = index;
            if (messages_[index].role == Role::Assistant) {
                // The reasoning header is a button: hovering it highlights, and a
                // click toggles the part. The rect was measured with a real DC
                // during layout, so paint and hit-test agree.
                const MessageLayout &current = layouts_[index];
                if (!messages_[index].reasoning.empty() && current.reasoningHeight > 0) {
                    const RECT button =
                        offsetRect(current.reasoningButton, 0, list_.top - scroll_);
                    if (hit(button)) hoverReasoning_ = index;
                }
                for (int c = 0; c < static_cast<int>(layout.code.size()); ++c) {
                    const RECT &block = layout.code[c].block;
                    RECT check{list_.left + layout.content.left + block.left,
                               list_.top + layout.content.top - scroll_ + block.top,
                               list_.left + layout.content.left + block.right,
                               list_.top + layout.content.top - scroll_ + block.bottom};
                    if (point.x >= check.left && point.x < check.right && point.y >= check.top &&
                        point.y < check.bottom) {
                        hoverCodeMessage_ = index;
                        hoverCodeIndex_ = c;
                        break;
                    }
                }
                if (messages_[index].complete &&
                    (index == static_cast<int>(messages_.size()) - 1 ||
                     hoverMessage_ == index)) {
                    for (int action = 0; action < 4; ++action) {
                        if (hit(offsetRect(layout.actions[action], 0, list_.top - scroll_))) {
                            hoverFooterAction_ = action;
                            break;
                        }
                    }
                }
            }
            break;
        }
    }

    if (oldHover != hover_ || oldMessage != hoverMessage_ || oldAction != hoverFooterAction_ ||
        oldCodeMessage != hoverCodeMessage_ || oldCodeIndex != hoverCodeIndex_ ||
        oldReasoning != hoverReasoning_) {
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void ChatPanel::updateScrollThumb() {
    if (!draggingThumb_) return;
    POINT point{};
    GetCursorPos(&point);
    ScreenToClient(window_, &point);
    const RECT track = scrollTrack();
    const int thumbHeight = scrollThumb().bottom - scrollThumb().top;
    const int span = (track.bottom - track.top) - thumbHeight;
    if (span <= 0) return;
    const int top = std::clamp<int>(point.y - dragOffset_, track.top, track.top + span);
    scroll_ = (top - track.top) * maxScroll() / span;
    stickToBottom_ = false;
    InvalidateRect(window_, &list_, FALSE);
}

// ---------------------------------------------------------------- window proc

LRESULT CALLBACK ChatPanel::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto *self = reinterpret_cast<ChatPanel *>(
            reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->window_ = hwnd;
        return TRUE;
    }
    auto *self = reinterpret_cast<ChatPanel *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

LRESULT CALLBACK ChatPanel::editProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto *self = reinterpret_cast<ChatPanel *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    if (msg == WM_KEYDOWN) {
        if (self->mention_.visible()) {
            if (wParam == VK_UP) {
                self->mention_.moveSelection(-1);
                return 0;
            }
            if (wParam == VK_DOWN) {
                self->mention_.moveSelection(1);
                return 0;
            }
            if (wParam == VK_RETURN || wParam == VK_TAB) {
                self->mention_.acceptSelected();
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                self->mention_.hide();
                return 0;
            }
        }
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        if (wParam == VK_RETURN && !shift) {
            self->send();
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            self->hideAndNotify();
            return 0;
        }
    }
    if (msg == WM_MOUSEWHEEL) {
        SendMessageW(self->window_, WM_MOUSEWHEEL, wParam, lParam);
        return 0;
    }
    if (msg == WM_CHAR && self->placeholder_) {
        if (wParam == VK_BACK) {
            self->clearPlaceholder();
            return 0;
        }
        if (wParam >= 32) self->clearPlaceholder();
    }
    if (msg == WM_PASTE && self->placeholder_) self->clearPlaceholder();
    if (msg == WM_CUT && self->placeholder_) {
        self->clearPlaceholder();
        return 0;
    }
    if (msg == WM_KILLFOCUS && GetWindowTextLengthW(hwnd) == 0) {
        self->showPlaceholder();
    }
    WNDPROC original = self->oldEditProc_ ? self->oldEditProc_ : DefWindowProcW;
    LRESULT result = CallWindowProcW(original, hwnd, msg, wParam, lParam);
    if (msg == WM_PAINT) {
        self->paintPlaceholder(hwnd);
    }
    return result;
}

LRESULT ChatPanel::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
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
        case WM_SIZE:
            layout();
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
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
        case kAiEventMessage:
            drainAi();
            return 0;
        case WM_MOUSEMOVE: {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (draggingThumb_) {
                updateScrollThumb();
            } else {
                hitTest(point);
            }
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
            TrackMouseEvent(&track);
            return 0;
        }
        case WM_MOUSELEAVE: {
            if (hover_ != 0 || hoverMessage_ != -1 || hoverFooterAction_ != -1 ||
                hoverCodeMessage_ != -1 || hoverReasoning_ != -1) {
                hover_ = 0;
                hoverMessage_ = -1;
                hoverFooterAction_ = -1;
                hoverCodeMessage_ = -1;
                hoverCodeIndex_ = -1;
                hoverReasoning_ = -1;
                InvalidateRect(window_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            hitTest(point);
            auto hit = [&point](const RECT &rect) {
                return point.x >= rect.left && point.x < rect.right && point.y >= rect.top &&
                       point.y < rect.bottom;
            };
            if (hit(newChatRect_)) {
                clear();
                return 0;
            }
            if (hit(historyRect_)) {
                showHistoryMenu();
                return 0;
            }
            if (hit(moreRect_)) {
                showMoreMenu();
                return 0;
            }
            if (hit(sendRect_)) {
                if (streaming_) {
                    stopStream();
                } else {
                    send();
                }
                return 0;
            }
            if (hit(attachRect_)) {
                contextAttached_ = !editorContext_.empty();
                layoutComposer();
                InvalidateRect(window_, &composer_, FALSE);
                return 0;
            }
            if (hit(modeRect_)) {
                showModeMenu();
                return 0;
            }
            if (hit(modelRect_)) {
                showModelMenu();
                return 0;
            }
            if (chipClose_.right && hit(chipClose_)) {
                contextAttached_ = false;
                layoutComposer();
                InvalidateRect(window_, nullptr, FALSE);
                return 0;
            }
            if (scrollDownRect_.right && hit(scrollDownRect_)) {
                scrollToBottom();
                return 0;
            }
            const RECT thumb = scrollThumb();
            if (thumb.right > thumb.left && hit(thumb)) {
                draggingThumb_ = true;
                dragOffset_ = point.y - thumb.top;
                SetCapture(window_);
                return 0;
            }
            if (contentHeight() > list_.bottom - list_.top && hit(scrollTrack())) {
                const RECT track = scrollTrack();
                const int thumbHeight =
                    std::max<int>(S(theme_.scrollbarMinSliderSize), thumb.bottom - thumb.top);
                const int span = std::max<int>(1, (track.bottom - track.top) - thumbHeight);
                scroll_ = (point.y - track.top) * maxScroll() / span;
                clampScroll();
                stickToBottom_ = false;
                InvalidateRect(window_, &list_, FALSE);
                return 0;
            }
            if (hoverMessage_ >= 0 && hoverFooterAction_ >= 0) {
                int action = hoverFooterAction_;
                Message &message = messages_[hoverMessage_];
                if (action == 0) {
                    copyText(message.text);
                } else if (action == 1) {
                    message.thumbs = message.thumbs == 1 ? 0 : 1;
                } else if (action == 2) {
                    message.thumbs = message.thumbs == -1 ? 0 : -1;
                } else if (action == 3) {
                    // Regenerate: drop this response and ask the model again with the same
                    // request. The backend conversation is reset so the new answer is not
                    // biased by the discarded one.
                    int userIndex = hoverMessage_ - 1;
                    while (userIndex >= 0 && messages_[userIndex].role != Role::User) --userIndex;
                    if (userIndex >= 0) {
                        const std::wstring prompt = messages_[userIndex].text;
                        messages_.erase(messages_.begin() + userIndex + 1, messages_.end());
                        streaming_ = false;
                        ai_.reset();
                        if (host_) ai_.setWorkspace(host_->workspaceRoot());
                        addMessage(Role::Assistant, L"", false);
                        if (ai_.config().valid() && ai_.prompt(composePrompt(prompt))) {
                            streaming_ = true;
                            activity_ = T(Str::ChatThinking);
                        } else {
                            messages_.back().text = T(Str::ChatNoApiKey);
                            messages_.back().complete = true;
                        }
                        relayoutMessages();
                        stickToBottom_ = true;
                        scrollToBottom();
                    }
                }
                InvalidateRect(window_, nullptr, FALSE);
                return 0;
            }
            if (hoverReasoning_ >= 0) {
                toggleReasoning(hoverReasoning_);
                return 0;
            }
            if (hoverCodeMessage_ >= 0 && hoverCodeIndex_ >= 0) {
                const MessageLayout &layout = layouts_[hoverCodeMessage_];
                const ChatCodeBlockHit &code = layout.code[hoverCodeIndex_];
                RECT copy = offsetRect(code.copy, list_.left + layout.content.left,
                                       list_.top + layout.content.top - scroll_);
                if (hit(copy)) copyCode(hoverCodeMessage_, hoverCodeIndex_);
                return 0;
            }
            if (point.y >= list_.top && point.y < list_.bottom) {
                if (input_) SetFocus(input_);
                return 0;
            }
            if (point.y >= composer_.top) {
                if (input_) SetFocus(input_);
                return 0;
            }
            if (input_) SetFocus(input_);
            return 0;
        }
        case WM_LBUTTONUP:
            if (draggingThumb_) {
                draggingThumb_ = false;
                ReleaseCapture();
            }
            return 0;
        case WM_MOUSEWHEEL: {
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            scroll_ = std::max(0, scroll_ - (delta / WHEEL_DELTA) * S(48));
            scroll_ = std::min(scroll_, maxScroll());
            stickToBottom_ = atBottom();
            InvalidateRect(window_, &list_, FALSE);
            return 0;
        }
        case WM_RBUTTONUP:
            return 0;
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, toColor(placeholder_ ? theme_.inputPlaceholderForeground
                                                  : theme_.inputForeground));
            SetBkColor(dc, toColor(theme_.inputBackground));
            if (!inputBrush_) {
                inputBrush_ = CreateSolidBrush(toColor(theme_.inputBackground));
            }
            return reinterpret_cast<LRESULT>(inputBrush_);
        }
        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            if (id == kIdInput && HIWORD(wParam) == EN_CHANGE) {
                placeholder_ = GetWindowTextLengthW(input_) == 0;
                updateMention();
                InvalidateRect(input_, nullptr, TRUE);
                const int previous = composer_.top;
                layoutComposer();
                list_.bottom = composer_.top;
                if (composer_.top != previous) {
                    clampScroll();
                    if (stickToBottom_) scroll_ = maxScroll();
                    InvalidateRect(window_, nullptr, FALSE);
                } else {
                    InvalidateRect(window_, &composer_, FALSE);
                }
            }
            return 0;
        }
        case WM_SETFOCUS:
            if (input_) SetFocus(input_);
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                hideAndNotify();
                return 0;
            }
            break;
        case WM_DESTROY:
            touch_.detach();
            saveSession();
            ai_.setNotify(nullptr, 0);
            ai_.cancel();
            window_ = nullptr;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window_, msg, wParam, lParam);
}

}  // namespace nc
