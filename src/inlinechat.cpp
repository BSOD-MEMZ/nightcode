#include "inlinechat.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <cwctype>

#include "i18n.hpp"
#include "icons.hpp"
#include "widgets.hpp"
#include "wincompat.hpp"

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NC_InlineChat";
constexpr int kIdInput = 2101;

constexpr int kHoverClose = 0;
constexpr int kHoverSend = 1;
constexpr int kHoverAccept = 2;
constexpr int kHoverDiscard = 3;
constexpr int kHoverAttach = 4;
constexpr int kHoverModel = 5;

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

std::wstring trimCopy(const std::wstring &text) {
    size_t first = 0;
    while (first < text.size() && iswspace(text[first])) ++first;
    size_t last = text.size();
    while (last > first && iswspace(text[last - 1])) --last;
    return text.substr(first, last - first);
}

}  // namespace

bool InlineChat::create(HWND owner, HWND editor, const std::wstring &assetDir) {
    if (window_) return true;
    owner_ = owner;
    editor_ = editor;
    assetDir_ = assetDir;
    dpi_ = owner ? static_cast<int>(wincompat::dpiForWindow(owner)) : 96;
    if (dpi_ <= 0) dpi_ = 96;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS | CS_DROPSHADOW;
        wc.lpfnWndProc = &InlineChat::wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    window_ = CreateWindowExW(WS_EX_TOOLWINDOW, kClassName, L"", WS_POPUP,
                              0, 0, 0, 0, owner, nullptr, GetModuleHandleW(nullptr), this);
    if (!window_) return false;
    ensureFonts();

    input_ = CreateWindowExW(0, L"EDIT", L"",
                             WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_LEFT,
                             0, 0, 10, 10, window_,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdInput)),
                             GetModuleHandleW(nullptr), nullptr);
    if (input_) {
        SendMessageW(input_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
        SendMessageW(input_, EM_SETLIMITTEXT, 8192, 0);
        SendMessageW(input_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(S(6), S(6)));
        SetWindowLongPtrW(input_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        oldEditProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
            input_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&InlineChat::editProc)));
        showPlaceholder();
    }
    ShowWindow(window_, SW_HIDE);
    ai_.configure(loadAiConfig());
    ai_.setNotify(window_, kAiEventMessage);
    ai_.setToolsEnabled(false);
    return true;
}

void InlineChat::destroyFonts() {
    for (HFONT *font : {&uiFont_, &boldFont_, &italicFont_, &h1Font_, &h2Font_, &h3Font_,
                        &codeFont_, &smallFont_}) {
        if (*font) {
            DeleteObject(*font);
            *font = nullptr;
        }
    }
}

void InlineChat::ensureFonts() {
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
    h1Font_ = make(theme_.chatHeading1Size, FW_SEMIBOLD, false, nullptr);
    h2Font_ = make(theme_.chatHeading2Size, FW_SEMIBOLD, false, nullptr);
    h3Font_ = make(theme_.chatHeading3Size, FW_SEMIBOLD, false, nullptr);
    codeFont_ = make(theme_.chatCodeFontSize, FW_NORMAL, false, L"Consolas");
    smallFont_ = make(theme_.chatSmallFontSize, FW_NORMAL, false, nullptr);
}

ChatFontSet InlineChat::fonts() const {
    ChatFontSet set;
    set.body = uiFont_;
    set.bold = boldFont_;
    set.italic = italicFont_;
    set.boldItalic = boldFont_;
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

ChatMarkdownStyle InlineChat::markdownStyle() const {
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

void InlineChat::setTheme(const Theme &theme) {
    theme_ = theme;
    ensureFonts();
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

void InlineChat::setDpi(int dpi) {
    if (dpi <= 0 || dpi == dpi_) return;
    dpi_ = dpi;
    ensureFonts();
    if (input_) SendMessageW(input_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
    if (window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

bool InlineChat::visible() const { return window_ && IsWindowVisible(window_); }

void InlineChat::showAt(int screenX, int screenY, int width) {
    if (!window_) return;
    ai_.reset();
    anchorX_ = screenX;
    anchorY_ = screenY;
    width_ = std::max<int>(S(280), width);
    request_.clear();
    response_.clear();
    thinking_ = false;
    placeholder_ = false;
    responseScroll_ = 0;
    responseMaxScroll_ = 0;
    if (input_) {
        SetWindowTextW(input_, L"");
        showPlaceholder();
    }
    resizeToContent();
    ShowWindow(window_, SW_SHOW);
    SetForegroundWindow(window_);
    SetFocus(input_);
    InvalidateRect(window_, nullptr, TRUE);
}

void InlineChat::showDemoConversation() {
    if (!window_) return;
    ai_.reset();
    request_ = T(Str::ChatDemoQuestion);
    response_ = T(Str::ChatDemoAnswer);
    thinking_ = false;
    placeholder_ = false;
    responseScroll_ = 0;
    if (input_) {
        SetWindowTextW(input_, L"");
        showPlaceholder();
    }
    resizeToContent();
    ShowWindow(window_, SW_SHOW);
    SetForegroundWindow(window_);
    SetFocus(input_);
    InvalidateRect(window_, nullptr, TRUE);
}

void InlineChat::ask(const std::wstring &prompt) {
    if (!window_ || !input_ || prompt.empty()) return;
    SetWindowTextW(input_, prompt.c_str());
    placeholder_ = false;
    send();
}

bool InlineChat::applyResponse() {
    if (response_.empty() || !host_) return false;
    const std::string text = extractEditText(narrowUtf8(response_));
    if (text.empty()) return false;
    return host_->applySelectionEdit(text);
}

std::wstring InlineChat::diagnostics() const {
    wchar_t buffer[256]{};
    swprintf_s(buffer, L"inline visible=%d thinking=%d request=%zu response=%zu ai_busy=%d hwnd=%p",
               visible() ? 1 : 0, thinking_ ? 1 : 0, request_.size(), response_.size(),
               ai_.busy() ? 1 : 0, static_cast<const void *>(window_));
    return buffer;
}

void InlineChat::hide() {
    if (!window_) return;
    ai_.cancel();
    ShowWindow(window_, SW_HIDE);
}

void InlineChat::close() {
    hide();
    if (owner_) SetForegroundWindow(owner_);
    if (editor_) SetFocus(editor_);
}

void InlineChat::showPlaceholder() {
    if (!input_ || GetWindowTextLengthW(input_) > 0) {
        placeholder_ = false;
        if (input_) InvalidateRect(input_, nullptr, TRUE);
        return;
    }
    placeholder_ = true;
    if (input_) InvalidateRect(input_, nullptr, TRUE);
}

void InlineChat::clearPlaceholder() {
    if (!placeholder_) return;
    placeholder_ = false;
    if (input_) InvalidateRect(input_, nullptr, TRUE);
}

void InlineChat::paintPlaceholder(HWND edit) {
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

bool InlineChat::hasInput() const {
    return input_ && GetWindowTextLengthW(input_) > 0;
}

std::wstring InlineChat::inputText() const {
    if (!input_) return L"";
    const int length = GetWindowTextLengthW(input_);
    if (length <= 0) return L"";
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(input_, text.data(), length + 1);
    text.resize(static_cast<size_t>(length));
    return text;
}

int InlineChat::inputLineCount(int textWidth) const {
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

int InlineChat::editorHeight() const {
    const int textWidth = std::max<int>(
        1, width_ - 2 * S(theme_.spacingUnit * 2) -
               2 * S(theme_.chatInputPadding + 1) - S(theme_.chatActionSize + 2) -
               2 * S(theme_.chatInputPadding));
    const int lines = inputLineCount(textWidth);
    return std::min<int>(S(120),
                         std::max<int>(S(36), lines * S(theme_.chatInputLineHeight) + S(16)));
}

int InlineChat::desiredHeight() const {
    const int inputHeight = editorHeight() + S(theme_.spacingUnit) +
                            S(theme_.chatActionSize) + S(theme_.chatInputPadding);
    int height = S(theme_.inlineChatTopPadding) + inputHeight + S(theme_.chatInputPadding);
    if (!request_.empty()) {
        HDC dc = GetDC(window_);
        HGDIOBJ old = SelectObject(dc, uiFont_);
        RECT rect{0, 0, std::max<int>(1, width_ - 2 * S(theme_.spacingUnit * 2)), 0};
        DrawTextW(dc, request_.c_str(), -1, &rect,
                  DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, old);
        ReleaseDC(window_, dc);
        height += S(theme_.spacingUnit * 2) + rect.bottom + S(theme_.chatInputPadding);
    }
    if (!response_.empty()) {
        HDC dc = GetDC(window_);
        ChatMarkdownResult result = layoutChatMarkdown(
            dc, response_, std::max<int>(1, width_ - 2 * S(theme_.spacingUnit * 2)), fonts(),
            markdownStyle(), dpi_, false, 0, 0);
        ReleaseDC(window_, dc);
        height += result.height + S(theme_.chatInputPadding);
    }
    if (thinking_ || !response_.empty()) height += S(theme_.inlineChatStatusHeight);
    height += S(theme_.chatInputPadding);
    return height;
}

void InlineChat::resizeToContent() {
    if (!window_ || resizing_) return;
    int height = desiredHeight();
    int maxHeight = S(theme_.inlineChatMaxHeight);
    if (editor_) {
        RECT editor{};
        GetWindowRect(editor_, &editor);
        maxHeight = std::max<int>(
            S(120), static_cast<int>((editor.bottom - editor.top) *
                                     theme_.inlineChatHeightPercent / 100));
        maxHeight = std::min(maxHeight, S(theme_.inlineChatMaxHeight));
    }
    height = std::clamp(height, S(86), maxHeight);
    int x = anchorX_;
    int y = anchorY_;
    if (editor_) {
        RECT editor{};
        GetWindowRect(editor_, &editor);
        if (y + height > editor.bottom - S(4)) {
            y = std::max<int>(static_cast<int>(editor.top) + S(4), anchorY_ - height + S(24));
        }
        if (x + width_ > editor.right - S(4)) x = editor.right - width_ - S(4);
        x = std::max<int>(static_cast<int>(editor.left) + S(4), x);
    }
    resizing_ = true;
    SetWindowPos(window_, HWND_TOP, x, y, width_, height, SWP_SHOWWINDOW);
    HRGN region = CreateRoundRectRgn(0, 0, width_ + 1, height + 1,
                                    S(theme_.chatInputRadius * 2),
                                    S(theme_.chatInputRadius * 2));
    if (region) SetWindowRgn(window_, region, TRUE);
    resizing_ = false;
    layout();
    InvalidateRect(window_, nullptr, TRUE);
}

void InlineChat::layout() {
    if (!window_) return;
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    const int margin = S(theme_.spacingUnit * 2);
    const int editorHeightValue = editorHeight();
    const int inputHeight = editorHeightValue + S(theme_.spacingUnit) +
                            S(theme_.chatActionSize) + S(theme_.chatInputPadding);
    inputContainer_ = {margin, S(theme_.inlineChatTopPadding), width - margin,
                       S(theme_.inlineChatTopPadding) + inputHeight};
    const int textHeight = editorHeightValue - 2 * S(theme_.chatInputEditorPadY);
    editRect_ = {inputContainer_.left + S(theme_.chatInputPadding + 1),
                 inputContainer_.top + S(theme_.chatInputEditorPadY),
                 inputContainer_.right - S(theme_.chatInputPadding + 1) -
                     S(theme_.chatActionSize + 2),
                 inputContainer_.top + S(theme_.chatInputEditorPadY) + textHeight};
    sendRect_ = {inputContainer_.right - S(theme_.chatInputPadding + 1) -
                     S(theme_.chatActionSize),
                 inputContainer_.bottom - S(theme_.chatInputPadding) -
                     S(theme_.chatActionSize),
                 inputContainer_.right - S(theme_.chatInputPadding + 1),
                 inputContainer_.bottom - S(theme_.chatInputPadding)};
    attachRect_ = {inputContainer_.left + S(theme_.chatInputPadding + 1), sendRect_.top,
                   inputContainer_.left + S(theme_.chatInputPadding + 1) +
                       S(theme_.chatActionSize),
                   sendRect_.bottom};
    HDC modelDc = GetDC(window_);
    HGDIOBJ modelFont = SelectObject(modelDc, smallFont_);
    SIZE modelSize{};
    const std::wstring autoLabel = T(Str::ChatAutoModel);
    GetTextExtentPoint32W(modelDc, autoLabel.c_str(), static_cast<int>(autoLabel.size()),
                          &modelSize);
    SelectObject(modelDc, modelFont);
    ReleaseDC(window_, modelDc);
    modelRect_ = {attachRect_.right + S(theme_.spacingUnit), sendRect_.top,
                  attachRect_.right + S(theme_.spacingUnit) + modelSize.cx +
                      S(theme_.chatActionSize),
                  sendRect_.bottom};
    closeRect_ = {inputContainer_.right - S(theme_.chatInputPadding + 1) -
                      S(theme_.chatActionSize - 2),
                  inputContainer_.top + S(theme_.spacingUnit),
                  inputContainer_.right - S(theme_.chatInputPadding + 1),
                  inputContainer_.top + S(theme_.chatActionSize)};

    int y = inputContainer_.bottom + S(theme_.spacingUnit * 2);
    if (!request_.empty()) {
        HDC dc = GetDC(window_);
        HGDIOBJ old = SelectObject(dc, uiFont_);
        RECT measure{0, 0, std::max<int>(1, width - 2 * margin), 0};
        DrawTextW(dc, request_.c_str(), -1, &measure,
                  DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, old);
        ReleaseDC(window_, dc);
        y += measure.bottom + S(theme_.chatInputPadding);
    }

    const bool status = thinking_ || !response_.empty();
    statusRect_ = status
                      ? RECT{margin, height - S(theme_.inlineChatStatusHeight), width - margin,
                             height - S(theme_.chatInputPadding)}
                      : RECT{};
    const int responseBottom =
        status ? statusRect_.top - S(theme_.chatInputPadding) : height - S(theme_.chatInputPadding);
    if (!response_.empty()) {
        HDC dc = GetDC(window_);
        ChatMarkdownResult result = layoutChatMarkdown(
            dc, response_, std::max<int>(1, width - 2 * margin), fonts(), markdownStyle(),
            dpi_, false, 0, 0);
        ReleaseDC(window_, dc);
        responseRect_ = {margin, y, width - margin,
                         std::min<int>(y + result.height, std::max<int>(y, responseBottom))};
        const int viewport = std::max<int>(0, responseBottom - y);
        responseMaxScroll_ = std::max<int>(0, result.height - viewport);
        responseScroll_ = std::clamp(responseScroll_, 0, responseMaxScroll_);
    } else {
        responseRect_ = RECT{margin, y, width - margin, responseBottom};
        responseMaxScroll_ = 0;
        responseScroll_ = 0;
    }

    if (status) {
        HDC dc = GetDC(window_);
        HGDIOBJ old = SelectObject(dc, smallFont_);
        SIZE acceptSize{};
        SIZE discardSize{};
        GetTextExtentPoint32W(dc, T(Str::ChatAccept),
                              static_cast<int>(wcslen(T(Str::ChatAccept))), &acceptSize);
        GetTextExtentPoint32W(dc, T(Str::ChatDiscard),
                              static_cast<int>(wcslen(T(Str::ChatDiscard))), &discardSize);
        SelectObject(dc, old);
        ReleaseDC(window_, dc);
        const int acceptWidth = acceptSize.cx + S(14);
        const int discardWidth = discardSize.cx + S(14);
        discardRect_ = {width - margin - discardWidth, statusRect_.top + S(theme_.spacingUnit),
                        width - margin, statusRect_.top + S(theme_.chatActionSize - 4)};
        acceptRect_ = {discardRect_.left - S(theme_.spacingUnit) - acceptWidth, discardRect_.top,
                       discardRect_.left - S(theme_.spacingUnit), discardRect_.bottom};
    } else {
        acceptRect_ = RECT{};
        discardRect_ = RECT{};
    }

    if (input_) {
        SetWindowPos(input_, nullptr, editRect_.left, editRect_.top,
                     std::max<int>(1, editRect_.right - editRect_.left),
                     std::max<int>(1, editRect_.bottom - editRect_.top),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void InlineChat::send() {
    if (!input_ || thinking_) return;
    const std::wstring text = trimCopy(inputText());
    if (text.empty()) return;
    request_ = text;
    response_.clear();
    thinking_ = true;
    placeholder_ = false;
    responseScroll_ = 0;
    SetWindowTextW(input_, L"");
    showPlaceholder();

    std::wstring prompt = L"<context>\nCurrent time: " + aiCurrentTimeLabel() + L"\n";
    std::string selection;
    if (host_) {
        selection = host_->activeSelection();
        const std::wstring file = host_->activeFile();
        if (!file.empty()) prompt += L"Active file: " + file + L"\n";
        ai_.setWorkspace(host_->workspaceRoot());
    }
    prompt += L"</context>\n\n";
    if (!selection.empty()) {
        std::wstring wide = widenUtf8(selection);
        if (wide.size() > 12000) wide = wide.substr(0, 12000) + L"\n...";
        prompt += L"<selection>\n" + wide + L"\n</selection>\n\n";
    }
    prompt += L"Instruction: " + text;

    if (!ai_.config().valid()) ai_.configure(loadAiConfig());
    if (!ai_.config().valid()) {
        response_ = T(Str::ChatNoApiKey);
        thinking_ = false;
    } else if (!ai_.prompt(narrowUtf8(prompt))) {
        response_ = T(Str::ChatError);
        thinking_ = false;
    }
    resizeToContent();
    InvalidateRect(window_, nullptr, FALSE);
    SetFocus(input_);
}

void InlineChat::drainAi() {
    if (!window_) return;
    AiEvent event;
    bool changed = false;
    while (ai_.poll(event)) {
        changed = true;
        switch (event.kind) {
            case AiEventKind::Text:
                response_ += widenUtf8(event.text);
                break;
            case AiEventKind::Done:
                thinking_ = false;
                if (doneHandler_) {
                    auto handler = doneHandler_;
                    handler();
                }
                break;
            case AiEventKind::Error: {
                thinking_ = false;
                const std::wstring detail = widenUtf8(event.text);
                if (response_.empty()) {
                    response_ = T(Str::ChatError);
                }
                if (!detail.empty()) {
                    if (!response_.empty()) response_ += L"\n\n";
                    response_ += detail;
                }
                break;
            }
            case AiEventKind::Reasoning:
            case AiEventKind::ToolStart:
            case AiEventKind::ToolEnd:
            case AiEventKind::Status:
            case AiEventKind::Todo:
            // Inline chat has no tool loop and no context gauge: a condensation
            // would silently rewrite the buffer mid-edit, so both events are
            // ignored here by design.
            case AiEventKind::ContextUsage:
            case AiEventKind::Compacted:
                break;
        }
    }
    if (!changed) return;
    resizeToContent();
    InvalidateRect(window_, nullptr, FALSE);
}

void InlineChat::paint(HDC dc) {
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

    HBRUSH background = CreateSolidBrush(toColor(theme_.editorBackground));
    FillRect(target, &client, background);
    DeleteObject(background);
    frameRounded(target, client, toColor(theme_.widgetBorder), S(theme_.chatInputRadius));

    SetBkMode(target, TRANSPARENT);
    const int radius = S(theme_.chatInputRadius);
    fillRounded(target, inputContainer_, toColor(theme_.inputBackground), radius);
    const bool focused = GetFocus() == input_;
    frameRounded(target, inputContainer_,
                 toColor(focused ? theme_.focusBorder : theme_.widgetBorder), radius);

    if (hover_ == kHoverClose) {
        fillRounded(target, closeRect_, blend(theme_.toolbarHoverBackground, theme_.inputBackground),
                    S(3));
    }
    drawAssetIcon(target, assetDir_, "close", "muted", closeRect_, 14, dpi_);

    if (hover_ == kHoverSend) {
        fillRounded(target, sendRect_, blend(theme_.toolbarHoverBackground, theme_.inputBackground),
                    S(4));
    }
    const bool sendEnabled = hasInput() && !thinking_;
    if (sendEnabled) {
        fillRounded(target, sendRect_, toColor(theme_.buttonBackground),
                    (sendRect_.right - sendRect_.left) / 2);
    }
    drawAssetIcon(target, assetDir_, "arrow-up", sendEnabled ? "active" : "normal", sendRect_,
                  14, dpi_);

    if (hover_ == kHoverAttach) {
        fillRounded(target, attachRect_,
                    blend(theme_.toolbarHoverBackground, theme_.inputBackground), S(4));
    }
    drawAssetIcon(target, assetDir_, "attach", "muted", attachRect_, 16, dpi_);
    if (hover_ == kHoverModel) {
        fillRounded(target, modelRect_,
                    blend(theme_.toolbarHoverBackground, theme_.inputBackground), S(4));
    }
    HGDIOBJ modelFont = SelectObject(target, smallFont_);
    SetTextColor(target, toColor(theme_.inputForeground));
    RECT modelText{modelRect_.left + S(6), modelRect_.top, modelRect_.right - S(14),
                   modelRect_.bottom};
    DrawTextW(target, T(Str::ChatAutoModel), -1, &modelText,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    RECT modelChevron{modelRect_.right - S(14), modelRect_.top, modelRect_.right - S(2),
                      modelRect_.bottom};
    drawAssetIcon(target, assetDir_, "chevron-down", "muted", modelChevron, 12, dpi_);
    SelectObject(target, modelFont);

    const int margin = S(theme_.spacingUnit * 2);
    int y = inputContainer_.bottom + S(theme_.spacingUnit * 2);
    if (!request_.empty()) {
        HGDIOBJ old = SelectObject(target, uiFont_);
        SetTextColor(target, toColor(theme_.descriptionForeground));
        RECT rect{margin, y, width - margin, y + S(120)};
        DrawTextW(target, request_.c_str(), -1, &rect,
                  DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS);
        RECT measure{0, 0, width - 2 * margin, 0};
        DrawTextW(target, request_.c_str(), -1, &measure,
                  DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        y += measure.bottom + S(theme_.chatInputPadding);
        SelectObject(target, old);
    }

    if (!response_.empty()) {
        SaveDC(target);
        const int responseTop = y;
        IntersectClipRect(target, 0, responseTop, width,
                          statusRect_.top > 0 ? statusRect_.top - S(theme_.spacingUnit / 2)
                                              : height);
        ChatMarkdownResult result = layoutChatMarkdown(
            target, response_, width - 2 * margin, fonts(), markdownStyle(), dpi_, true, margin,
            responseTop - responseScroll_, -1);
        (void)result;
        RestoreDC(target, -1);
        if (responseMaxScroll_ > 0 && statusRect_.top > 0) {
            const int trackRight = width - S(4);
            const int trackLeft = trackRight - S(6);
            const int trackTop = responseTop;
            const int trackBottom = statusRect_.top - S(4);
            const int trackHeight = std::max<int>(1, trackBottom - trackTop);
            const int viewport = std::max<int>(1, trackBottom - trackTop);
            const int content = viewport + responseMaxScroll_;
            int thumb = std::max<int>(S(20), trackHeight * viewport / content);
            thumb = std::min(thumb, trackHeight);
            const int thumbTop =
                trackTop + (trackHeight - thumb) * responseScroll_ / responseMaxScroll_;
            RECT thumbRect{trackLeft, thumbTop, trackRight, thumbTop + thumb};
            nc::widget::paintScrollbarThumb(target, thumbRect,
                                            nc::widget::ScrollbarState::Normal,
                                            theme_.editorBackground, theme_, dpi_);
        }
    }

    if (thinking_ || !response_.empty()) {
        HBRUSH statusBackground = CreateSolidBrush(toColor(theme_.editorBackground));
        FillRect(target, &statusRect_, statusBackground);
        DeleteObject(statusBackground);
        HGDIOBJ old = SelectObject(target, smallFont_);
        if (thinking_) {
            const int dots = static_cast<int>((GetTickCount64() / 250) % 4);
            std::wstring label = T(Str::ChatWorking);
            label.append(static_cast<size_t>(dots), L'.');
            SetTextColor(target, toColor(theme_.descriptionForeground));
            const int labelRight = acceptRect_.right
                                       ? acceptRect_.left - S(theme_.spacingUnit * 2)
                                       : statusRect_.right - S(theme_.spacingUnit * 2);
            RECT labelRect{margin + S(theme_.spacingUnit / 2),
                           statusRect_.top + S(theme_.spacingUnit * 2), labelRight,
                           statusRect_.bottom};
            DrawTextW(target, label.c_str(), -1, &labelRect,
                      DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
        }
        SelectObject(target, old);

        if (!response_.empty()) {
            auto button = [&](const RECT &rect, const wchar_t *text, int id) {
                fillRounded(target, rect,
                            toColor(hover_ == id ? theme_.buttonSecondaryHoverBackground
                                                 : theme_.buttonSecondaryBackground),
                            S(2));
                HGDIOBJ previous = SelectObject(target, smallFont_);
                SetTextColor(target, toColor(theme_.buttonSecondaryForeground));
                RECT label = rect;
                DrawTextW(target, text, -1, &label,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                SelectObject(target, previous);
            };
            button(acceptRect_, T(Str::ChatAccept), kHoverAccept);
            button(discardRect_, T(Str::ChatDiscard), kHoverDiscard);
        }
    }

    if (target != dc) BitBlt(dc, 0, 0, width, height, target, 0, 0, SRCCOPY);
}

LRESULT CALLBACK InlineChat::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto *self = reinterpret_cast<InlineChat *>(
            reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->window_ = hwnd;
        return TRUE;
    }
    auto *self = reinterpret_cast<InlineChat *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

LRESULT CALLBACK InlineChat::editProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto *self = reinterpret_cast<InlineChat *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    if (msg == WM_KEYDOWN) {
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        if (wParam == VK_RETURN && !shift) {
            self->send();
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            self->close();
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

LRESULT InlineChat::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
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
        case kAiEventMessage:
            drainAi();
            return 0;
        case WM_MOUSEWHEEL:
            if (responseMaxScroll_ > 0) {
                const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                responseScroll_ = std::clamp(responseScroll_ - (delta / WHEEL_DELTA) * S(48), 0,
                                             responseMaxScroll_);
                InvalidateRect(window_, nullptr, FALSE);
            }
            return 0;
        case WM_MOUSEMOVE: {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            int hover = -1;
            auto hit = [&point](const RECT &rect) {
                return point.x >= rect.left && point.x < rect.right && point.y >= rect.top &&
                       point.y < rect.bottom;
            };
            if (hit(closeRect_)) hover = kHoverClose;
            else if (hit(sendRect_)) hover = kHoverSend;
            else if (hit(attachRect_)) hover = kHoverAttach;
            else if (hit(modelRect_)) hover = kHoverModel;
            else if (acceptRect_.bottom > acceptRect_.top && hit(acceptRect_)) hover = kHoverAccept;
            else if (discardRect_.bottom > discardRect_.top && hit(discardRect_)) hover = kHoverDiscard;
            if (hover != hover_) {
                hover_ = hover;
                InvalidateRect(window_, nullptr, FALSE);
            }
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
            TrackMouseEvent(&track);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (hover_ != -1) {
                hover_ = -1;
                InvalidateRect(window_, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            auto hit = [&point](const RECT &rect) {
                return point.x >= rect.left && point.x < rect.right && point.y >= rect.top &&
                       point.y < rect.bottom;
            };
            if (hit(closeRect_)) {
                close();
            } else if (hit(sendRect_)) {
                send();
            } else if (acceptRect_.bottom > acceptRect_.top && hit(acceptRect_)) {
                applyResponse();
                close();
            } else if (discardRect_.bottom > discardRect_.top && hit(discardRect_)) {
                close();
            } else if (input_) {
                SetFocus(input_);
            }
            return 0;
        }
        case WM_ACTIVATE:
            // A background process cannot always take the foreground; closing on
            // deactivation made the popup appear for a single frame.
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
        case WM_COMMAND:
            if (LOWORD(wParam) == kIdInput && HIWORD(wParam) == EN_CHANGE) {
                placeholder_ = GetWindowTextLengthW(input_) == 0;
                InvalidateRect(input_, nullptr, TRUE);
                resizeToContent();
                InvalidateRect(window_, nullptr, FALSE);
            }
            return 0;
        case WM_SETFOCUS:
            if (input_) SetFocus(input_);
            return 0;
        case WM_DESTROY:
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
