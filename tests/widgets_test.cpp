// Standalone check for the shared widget geometry/colour helpers in
// src/widgets.hpp: the single definition every count badge, inputOption toggle
// and checkbox now goes through (countBadge.css, scm.css, paneCompositePart.css,
// toggle.css, inputColors.ts).
#include <cstdio>
#include <string>

#include "widgets.hpp"

// deps: theme.cpp

int main() {
    int failures = 0;
    auto check = [&](bool ok, const char *what) {
        if (!ok) {
            std::printf("FAIL %s\n", what);
            ++failures;
        } else {
            std::printf("ok   %s\n", what);
        }
    };

    nc::Theme theme;

    // .monaco-count-badge: padding 3px 5px, radius 11, min-width/min-height 18.
    const auto count = nc::widget::badgeMetrics(theme, nc::widget::BadgeKind::Count, 7, 96);
    check(count.height == 18 && count.radius == 11 && count.padX == 5,
          "count badge: 18 px high, radius 11, padding 5");
    check(count.width == 18, "count badge: min-width 18");
    const auto wide = nc::widget::badgeMetrics(theme, nc::widget::BadgeKind::Count, 30, 96);
    check(wide.width == 40, "count badge: grows by 2 * paddingX");

    // .monaco-count-badge.long: radius 2, padding 2px 3px, min-width still 18.
    const auto longBadge = nc::widget::badgeMetrics(theme, nc::widget::BadgeKind::Long, 7, 96);
    check(longBadge.radius == 2 && longBadge.padX == 3, "long badge: radius 2, padding 3");
    check(longBadge.width == 18 && longBadge.height == 18,
          "long badge: keeps the 18 px minimum");

    // Panel title badge (1.104 paneCompositePart.css): 16 high, radius 10.
    const auto panel = nc::widget::badgeMetrics(theme, nc::widget::BadgeKind::PanelTitle, 12, 96);
    check(panel.height == 16 && panel.radius == 10 && panel.padX == 5,
          "panel badge: 16 px high, radius 10, padding 5");
    check(panel.width == 22, "panel badge: grows by 2 * paddingX");

    // High-DPI scaling applies to every metric.
    const auto scaled = nc::widget::badgeMetrics(theme, nc::widget::BadgeKind::Count, 14, 192);
    check(scaled.height == 36 && scaled.radius == 22 && scaled.width == 36,
          "count badge: geometry scales with DPI");

    // inputOption toggle: hover = inputOption.hoverBackground, checked =
    // activeBackground over surface + activeBorder, radius 3.
    const auto hover =
        nc::widget::inputOptionPaint(theme, 96, theme.inputBackground, false, true);
    check(hover.background.a == 255 && hover.border.a == 0 && hover.radius == 3,
          "toggle hover: opaque hoverBackground, radius 3, no outline");
    const auto idle =
        nc::widget::inputOptionPaint(theme, 96, theme.inputBackground, false, false);
    check(idle.background.a == 0 && idle.border.a == 0, "toggle idle: transparent");
    const auto active =
        nc::widget::inputOptionPaint(theme, 96, theme.inputBackground, true, false);
    check(active.background.a == 255 && active.border.a == 255 && active.radius == 3,
          "toggle checked: activeBackground + activeBorder");

    // checkbox: 18x18, radius 3, checkbox.* tokens.
    const auto box = nc::widget::checkboxPaint(theme, 96);
    check(box.size == 18 && box.radius == 3, "checkbox: 18x18, radius 3");
    check(box.background.r == 60 && box.foreground.r == 240 && box.border.r == 107,
          "checkbox: Dark+ checkbox.* colours");

    // scrollbar: one slider style, square corners (scrollbarSliderRadius 0) and
    // the three scrollbarSlider.* states.
    check(theme.scrollbarSliderRadius == 0, "scrollbar: square slider (radius 0)");
    check(nc::widget::scrollbarThumbColour(theme, nc::widget::ScrollbarState::Normal).g ==
                  theme.scrollbarSlider.g &&
              nc::widget::scrollbarThumbColour(theme, nc::widget::ScrollbarState::Hover).g ==
                  theme.scrollbarSliderHover.g &&
              nc::widget::scrollbarThumbColour(theme, nc::widget::ScrollbarState::Active).g ==
                  theme.scrollbarSliderActive.g,
          "scrollbar: normal/hover/active use scrollbarSlider.*");

    // tokens.json metrics and colours actually reach Theme.
    nc::Theme tokens;
    std::string error;
    if (tokens.loadTokensFromFile("themes/tokens.json", &error)) {
        check(tokens.countBadgeRadius == 11 && tokens.countBadgeLongRadius == 2 &&
                  tokens.panelTitleBadgeHeight == 16 && tokens.inputOptionRadius == 3 &&
                  tokens.scmStatusBadgeSize == 16,
              "tokens.json: badge/toggle metrics wired into Theme");
        check(tokens.inputOptionHoverBackground.a == 128 && tokens.checkboxBorder.r == 107 &&
                  tokens.checkboxBackground.r == 60,
              "tokens.json: hover/checkbox colours wired into Theme");
    } else {
        std::printf("skip tokens.json check (%s)\n", error.c_str());
    }

    // Light themes must not inherit the dark checkbox defaults: dropdown.*
    // light defaults are #FFFFFF / foreground / #CECECE, hover is #b8b8b850.
    nc::Theme lightTheme;
    if (lightTheme.loadFromFile("themes/light_plus.json", &error)) {
        const auto lightBox = nc::widget::checkboxPaint(lightTheme, 96);
        check(lightBox.background.r == 255 && lightBox.border.r == 206,
              "checkbox: Light+ uses light checkbox defaults");
        check(lightTheme.inputOptionHoverBackground.a == 80 &&
                  lightTheme.inputOptionHoverBackground.r == 184,
              "toggle: Light+ hoverBackground is #b8b8b850");
    } else {
        std::printf("skip light theme check (%s)\n", error.c_str());
    }

    if (failures == 0) std::printf("all widget checks passed\n");
    return failures == 0 ? 0 : 1;
}
