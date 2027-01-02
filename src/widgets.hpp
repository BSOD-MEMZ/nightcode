// NightCode - shared geometry and painting for the widgets VS Code defines once.
//
// These controls had drifted into several near-identical copies: the count
// badge (search results, Extensions, Source Control, Settings, Peek View,
// Problems tab), the in-input option toggle (Aa / ab / .* / preserve case) and
// the checkbox (Settings, Welcome page). Each copy picked its own radius,
// height, padding and hover colour. This header is the single definition; the
// renderer path (main.cpp) reads the geometry and paints with ShellRenderer,
// the GDI modules paint through the helpers below.
//
// Sources:
//   countBadge.css:6-24             .monaco-count-badge / .monaco-count-badge.long
//   scm.css:345-376                 .scm-view .count (inherits the base badge)
//   paneCompositePart.css:194-206   1.104 .badge .badge-content (panel title)
//   toggle.css:6-19                 .monaco-custom-toggle
//   inputColors.ts:32-47, 83-91     inputOption.* / checkbox.*
#pragma once

#include <windows.h>

#include <algorithm>

#include "gdih.hpp"
#include "theme.hpp"
#include "touch.hpp"

namespace nc {
namespace widget {

inline int scalePx(int value, int dpi) { return MulDiv(value, dpi, 96); }

// ---------------------------------------------------------------- touch config

// TouchConfig is the pure model in touch.hpp; building one from the theme
// needs MulDiv (Win32), so the factory lives here with the other shared
// widget helpers. Seven GDI panels carried this exact copy.
inline TouchConfig touchConfigFor(const Theme &theme, int dpi) {
    TouchConfig config;
    config.holdDelayMs = theme.touchHoldDelay;
    config.tapSlop = MulDiv(theme.touchTapSlop, dpi > 0 ? dpi : 96, 96);
    config.tapCountWindowMs = theme.touchTapCountWindow;
    config.pinchStepPercent = theme.touchPinchStepPercent;
    return config;
}

// ---------------------------------------------------------------- count badge

enum class BadgeKind {
    Count,       // .monaco-count-badge: 18 min / radius 11 / padding 3px 5px
    Long,        // .monaco-count-badge.long: radius 2 / padding 2px 3px
    PanelTitle,  // 1.104 panel tab: 16 high / radius 10 / padding 3px 5px
};

struct BadgeMetrics {
    int width = 0;  // device px
    int height = 0;
    int radius = 0;
    int padX = 0;
};

inline BadgeMetrics badgeMetrics(const Theme &theme, BadgeKind kind, int textWidthPx,
                                 int dpi) {
    BadgeMetrics m;
    switch (kind) {
        case BadgeKind::Count:
            m.padX = scalePx(theme.countBadgePaddingX, dpi);
            m.height = scalePx(theme.countBadgeMinSize, dpi);
            m.radius = scalePx(theme.countBadgeRadius, dpi);
            break;
        case BadgeKind::Long:
            // .long overrides padding and radius only; min-width:18px stays
            // inherited from the base rule.
            m.padX = scalePx(theme.countBadgeLongPaddingX, dpi);
            m.height = scalePx(theme.countBadgeMinSize, dpi);
            m.radius = scalePx(theme.countBadgeLongRadius, dpi);
            break;
        case BadgeKind::PanelTitle:
            m.padX = scalePx(theme.panelTitleBadgePaddingX, dpi);
            m.height = scalePx(theme.panelTitleBadgeHeight, dpi);
            m.radius = scalePx(theme.panelTitleBadgeRadius, dpi);
            break;
    }
    const int minWidth = scalePx(
        kind == BadgeKind::PanelTitle ? theme.panelTitleBadgeHeight : theme.countBadgeMinSize,
        dpi);
    m.width = std::max(minWidth, textWidthPx + 2 * m.padX);
    return m;
}

struct BadgeColors {
    Rgba background;
    Rgba foreground;
};

inline BadgeColors badgeColors(const Theme &theme, BadgeKind kind) {
    if (kind == BadgeKind::PanelTitle) {
        return BadgeColors{theme.panelTitleBadgeBackground, theme.panelTitleBadgeForeground};
    }
    return BadgeColors{theme.badgeBackground, theme.badgeForeground};
}

// Renders a pill into `anchor`, vertically centred, right-aligned unless
// alignRight is false. Text is always centred; the 1 px contrastBorder outline
// appears only when the active theme defines one (countBadge.css / HC themes).
inline RECT paintBadge(HDC dc, const RECT &anchor, const wchar_t *text, int textWidthPx,
                       HFONT font, BadgeKind kind, const Theme &theme, int dpi,
                       bool alignRight = true) {
    const BadgeMetrics m = badgeMetrics(theme, kind, textWidthPx, dpi);
    const int height = anchor.bottom - anchor.top;
    const int left = alignRight ? anchor.right - m.width : anchor.left;
    const int top = anchor.top + (height - m.height) / 2;
    RECT pill{left, top, left + m.width, top + m.height};
    const BadgeColors c = badgeColors(theme, kind);
    gdi::fillRounded(dc, pill, gdi::toColor(c.background), m.radius);
    if (theme.contrastBorder.a > 0) {
        gdi::frameRounded(dc, pill, gdi::toColor(theme.contrastBorder), m.radius);
    }
    HGDIOBJ oldFont = font ? SelectObject(dc, font) : nullptr;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, gdi::toColor(c.foreground));
    RECT textRect = pill;
    DrawTextW(dc, text, -1, &textRect,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (oldFont) SelectObject(dc, oldFont);
    return pill;
}

// ---------------------------------------------------------------- input option

// .monaco-custom-toggle (toggle.css:6-19, toggle.ts:236-242): 20x20 box,
// radius 3. Checked = inputOption.activeBackground (over the input surface) +
// activeBorder outline. Hover = inputOption.hoverBackground. The foreground
// flips to editor.foreground when the blended active fill is light, matching
// VS Code's luminance rule in findInputContribution.
inline Rgba inputOptionForeground(const Theme &theme, const Rgba &surface) {
    const Rgba active = gdi::blendRgba(theme.inputOptionActiveBackground, surface);
    const int luminance = (active.r * 299 + active.g * 587 + active.b * 114) / 1000;
    return luminance > 140 ? theme.editorForeground : theme.inputOptionActiveForeground;
}

struct OptionPaint {
    // Rgba defaults alpha to 255, so "absent" must be spelled out as alpha 0.
    Rgba background{0, 0, 0, 0};  // alpha 0 when transparent
    Rgba border{0, 0, 0, 0};      // alpha 0 when no outline
    Rgba foreground{0, 0, 0, 255};
    int radius = 0;
};

inline OptionPaint inputOptionPaint(const Theme &theme, int dpi, const Rgba &surface,
                                    bool checked, bool hovered) {
    OptionPaint paint;
    paint.radius = scalePx(theme.inputOptionRadius, dpi);
    paint.foreground = theme.iconForeground;
    if (checked) {
        paint.background = gdi::blendRgba(theme.inputOptionActiveBackground, surface);
        paint.border = theme.inputOptionActiveBorder;
        paint.foreground = inputOptionForeground(theme, surface);
    } else if (hovered) {
        paint.background = gdi::blendRgba(theme.inputOptionHoverBackground, surface);
    }
    return paint;
}

// ---------------------------------------------------------------- scrollbar

// VS Code's ScrollableElement draws every slider the same way: scrollbars.css:62-72
// gives it no border-radius (the square slider, scrollbarSliderRadius 0) and three
// colours (scrollbarSlider.background / :hover / .active). Track widths differ per
// surface and stay with each caller.
enum class ScrollbarState { Normal, Hover, Active };

inline Rgba scrollbarThumbColour(const Theme &theme, ScrollbarState state) {
    switch (state) {
        case ScrollbarState::Hover:
            return theme.scrollbarSliderHover;
        case ScrollbarState::Active:
            return theme.scrollbarSliderActive;
        default:
            return theme.scrollbarSlider;
    }
}

inline void paintScrollbarThumb(HDC dc, const RECT &thumb, ScrollbarState state,
                                const Rgba &surface, const Theme &theme, int dpi) {
    if (thumb.right <= thumb.left || thumb.bottom <= thumb.top) return;
    const Rgba colour = gdi::blendRgba(scrollbarThumbColour(theme, state), surface);
    const int radius = scalePx(theme.scrollbarSliderRadius, dpi);
    if (radius > 0) {
        gdi::fillRounded(dc, thumb, gdi::toColor(colour), radius);
    } else {
        gdi::fillSolid(dc, thumb, gdi::toColor(colour));
    }
}

// ---------------------------------------------------------------- checkbox

// .monaco-checkbox: 18x18 box, radius 3, checkbox.* colours (Dark+ #3C3C3C
// background / #F0F0F0 foreground / #6B6B6B border).
struct CheckboxPaint {
    Rgba background;
    Rgba border;
    Rgba foreground;
    int size = 0;
    int radius = 0;
};

inline CheckboxPaint checkboxPaint(const Theme &theme, int dpi) {
    CheckboxPaint p;
    p.size = scalePx(18, dpi);
    p.radius = scalePx(3, dpi);
    p.background = theme.checkboxBackground;
    p.border = theme.checkboxBorder;
    p.foreground = theme.checkboxForeground;
    return p;
}

}  // namespace widget
}  // namespace nc
