// NightCode - composer plumbing shared by ChatPanel and InlineChat.
//
// The two chat surfaces grew byte-identical copies of these helpers
// (1064-byte markdownStyle, the EDIT accessors, the placeholder painter).
// They take everything that was member state as parameters, so both panels
// keep their own fields and delegate. chatmarkdown itself stays independent
// of the theme model - the style factory lives here, on the caller side.
#pragma once

#include <windows.h>

#include <algorithm>
#include <string>

#include "chatmarkdown.hpp"
#include "gdih.hpp"
#include "theme.hpp"

namespace nc {
namespace composer {

// The markdown style both chat surfaces render with.
inline ChatMarkdownStyle chatMarkdownStyleFrom(const Theme &theme, int dpi) {
    ChatMarkdownStyle style;
    style.text = gdi::toColor(theme.foreground);
    style.muted = gdi::toColor(theme.descriptionForeground);
    style.link = gdi::toColor(theme.textLinkForeground);
    style.codeText = gdi::toColor(theme.textPreformatForeground);
    style.codeBackground = gdi::toColor(theme.editorBackground);
    style.codeBorder = gdi::blend(theme.chatRequestBorder, theme.editorBackground);
    style.blockBorder = gdi::toColor(theme.widgetBorder);
    style.quoteBackground = gdi::toColor(theme.widgetBackground);
    style.quoteBorder = gdi::toColor(theme.widgetBorder);
    style.toolbarBackground = gdi::toColor(theme.editorBackground);
    style.toolbarForeground = gdi::toColor(theme.iconForeground);
    style.toolbarBorder = gdi::blend(theme.chatRequestBorder, theme.editorBackground);
    for (int role = 0; role < static_cast<int>(TokenRole::Count); ++role) {
        style.token[role] = gdi::toColor(theme.token(static_cast<TokenRole>(role)).foreground);
    }
    style.codeBlockRadius = MulDiv(theme.chatCodeBlockRadius, dpi, 96);
    style.codeBlockPadding = MulDiv(theme.chatCodeBlockPadding, dpi, 96);
    style.codeBlockToolbarHeight = MulDiv(theme.chatCodeBlockToolbarHeight, dpi, 96);
    style.codeBlockToolbarTop = MulDiv(theme.chatCodeBlockToolbarTop, dpi, 96);
    return style;
}

// The composer EDIT's text.
inline std::wstring editText(HWND edit) {
    if (!edit) return L"";
    const int length = GetWindowTextLengthW(edit);
    if (length <= 0) return L"";
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(edit, text.data(), length + 1);
    text.resize(static_cast<size_t>(length));
    return text;
}

// Wrapped line count for the auto-growing input.
inline int editLineCount(HWND edit, HFONT font, int textWidth) {
    if (!edit) return 1;
    const int length = GetWindowTextLengthW(edit);
    if (length <= 0) return 1;
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(edit, text.data(), length + 1);
    text.resize(static_cast<size_t>(length));
    HDC dc = GetDC(edit);
    HGDIOBJ old = SelectObject(dc, font);
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    RECT rect{0, 0, std::max<int>(1, textWidth), 0};
    DrawTextW(dc, text.c_str(), -1, &rect, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old);
    ReleaseDC(edit, dc);
    return std::max<int>(1,
                         (rect.bottom + metrics.tmHeight - 1) / std::max<int>(1, metrics.tmHeight));
}

// Placeholder painting: only when the flag is set and the EDIT is empty.
inline void paintPlaceholder(HWND edit, bool placeholderShown, HFONT font, COLORREF colour,
                             int lineHeightPx, int dpi, const wchar_t *text) {
    if (!placeholderShown || !edit || GetWindowTextLengthW(edit) > 0) return;
    HDC dc = GetDC(edit);
    if (!dc) return;
    RECT rc{};
    GetClientRect(edit, &rc);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, colour);
    HGDIOBJ old = SelectObject(dc, font);
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    RECT box = rc;
    const int pad = MulDiv(6, dpi, 96);
    box.left += pad;
    box.right -= pad;
    box.top += std::max<int>(0, (lineHeightPx - metrics.tmHeight) / 2);
    DrawTextW(dc, text, -1, &box,
              DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old);
    ReleaseDC(edit, dc);
}

// showPlaceholder: recompute the flag from the EDIT contents and repaint,
// exactly like the originals (which invalidated unconditionally).
inline bool refreshPlaceholder(HWND edit) {
    const bool show = edit && GetWindowTextLengthW(edit) == 0;
    if (edit) InvalidateRect(edit, nullptr, TRUE);
    return show;
}

}  // namespace composer
}  // namespace nc
