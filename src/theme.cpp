// NightCode - theme model implementation.
#include "theme.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <utility>

#include "i18n.hpp"
#include "json.hpp"

namespace nc {
namespace {

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

struct ScopeRule {
    const char *prefix;
    TokenRole role;
};

// Ordered from most specific to least: matching is prefix based, so
// "comment.block.documentation" must be tested before "comment".
const ScopeRule kScopeRules[] = {
    {"comment.block.documentation", TokenRole::DocComment},
    {"comment.line.documentation", TokenRole::DocComment},
    {"comment", TokenRole::Comment},
    {"keyword.operator", TokenRole::Operator},
    {"keyword.control", TokenRole::KeywordControl},
    {"keyword.type", TokenRole::KeywordType},
    {"storage.type", TokenRole::KeywordType},
    {"storage.modifier", TokenRole::Keyword},
    {"keyword", TokenRole::Keyword},
    {"constant.numeric", TokenRole::Number},
    {"constant.character.escape", TokenRole::Escape},
    {"constant.language", TokenRole::Constant},
    {"constant", TokenRole::Constant},
    {"string.regexp", TokenRole::String},
    {"string", TokenRole::String},
    {"entity.name.function", TokenRole::Function},
    {"entity.name.type", TokenRole::Class},
    {"entity.name.class", TokenRole::Class},
    {"entity.name.tag", TokenRole::Class},
    {"support.function", TokenRole::Function},
    {"support.class", TokenRole::Class},
    {"support.type", TokenRole::KeywordType},
    {"variable.parameter", TokenRole::Parameter},
    {"variable.other", TokenRole::Variable},
    {"variable", TokenRole::Variable},
    {"punctuation", TokenRole::Operator},
    {"meta.preprocessor", TokenRole::Preprocessor},
    {"source", TokenRole::Default},
};

bool startsWith(const std::string &s, const char *prefix) {
    size_t n = std::char_traits<char>::length(prefix);
    if (s.size() < n) return false;
    for (size_t k = 0; k < n; ++k) {
        if (std::tolower(static_cast<unsigned char>(s[k])) !=
            std::tolower(static_cast<unsigned char>(prefix[k]))) {
            return false;
        }
    }
    return true;
}

bool applyColor(const Json &colors, const char *key, Rgba *target) {
    const Json *v = colors.find(key);
    if (!v || !v->isString()) return false;
    Rgba parsed;
    if (!parseColor(v->stringValue, &parsed)) return false;
    *target = parsed;
    return true;
}

}  // namespace

Theme::Theme() : tokens(static_cast<size_t>(TokenRole::Count)) {
    auto set = [this](TokenRole role, const char *hex, bool italic = false) {
        Rgba c;
        if (parseColor(hex, &c)) {
            tokens[static_cast<size_t>(role)].foreground = c;
            tokens[static_cast<size_t>(role)].italic = italic;
        }
    };
    // VS Code Dark+ baseline.
    set(TokenRole::Default, "#D4D4D4");
    set(TokenRole::Comment, "#6A9955");
    set(TokenRole::DocComment, "#6A9955");
    set(TokenRole::Keyword, "#569CD6");
    set(TokenRole::KeywordControl, "#C586C0");
    set(TokenRole::KeywordType, "#4EC9B0");
    set(TokenRole::String, "#CE9178");
    set(TokenRole::Number, "#B5CEA8");
    set(TokenRole::Operator, "#D4D4D4");
    set(TokenRole::Preprocessor, "#9B9B9B");
    set(TokenRole::Identifier, "#9CDCFE");
    set(TokenRole::Function, "#DCDCAA");
    set(TokenRole::Class, "#4EC9B0");
    set(TokenRole::Constant, "#4FC1FF");
    set(TokenRole::Variable, "#9CDCFE");
    set(TokenRole::Parameter, "#9CDCFE");
    set(TokenRole::Escape, "#D7BA7D");
    for (auto &t : tokens) t.background = editorBackground;
}

const TokenStyle &Theme::token(TokenRole role) const {
    size_t index = static_cast<size_t>(role);
    if (index >= tokens.size()) index = 0;
    return tokens[index];
}

bool parseColor(const std::string &text, Rgba *out) {
    if (text.empty() || text[0] != '#') return false;
    std::string h = text.substr(1);
    // Normalise #RGB and #RGBA to #RRGGBB / #RRGGBBAA.
    if (h.size() == 3 || h.size() == 4) {
        std::string wide;
        for (char c : h) {
            wide.push_back(c);
            wide.push_back(c);
        }
        h = wide;
    }
    if (h.size() != 6 && h.size() != 8) return false;
    // Accept #RRGGBB and #RRGGBBAA; the alpha component is optional.
    const size_t channels = (h.size() == 8) ? 4u : 3u;
    unsigned v[4] = {0, 0, 0, 255};
    for (size_t k = 0; k < channels; ++k) {
        int hi = hexDigit(h[k * 2]);
        int lo = hexDigit(h[k * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        v[k] = static_cast<unsigned>(hi * 16 + lo);
    }
    if (channels == 3) v[3] = 255;
    out->r = static_cast<uint8_t>(v[0]);
    out->g = static_cast<uint8_t>(v[1]);
    out->b = static_cast<uint8_t>(v[2]);
    out->a = static_cast<uint8_t>(v[3]);
    return true;
}

std::string toHex(Rgba c) {
    char buf[16];
    if (c.a == 255) {
        std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", c.r, c.g, c.b);
    } else {
        std::snprintf(buf, sizeof(buf), "#%02X%02X%02X%02X", c.r, c.g, c.b, c.a);
    }
    return buf;
}

TokenRole roleFromScope(const std::string &scope) {
    std::string s = scope;
    while (!s.empty() && s.back() == ' ') s.pop_back();
    size_t start = 0;
    while (start < s.size() && s[start] == ' ') ++start;
    s = s.substr(start);
    for (const auto &rule : kScopeRules) {
        if (startsWith(s, rule.prefix)) return rule.role;
    }
    return TokenRole::Default;
}

bool Theme::loadFromVsCodeTheme(const std::string &jsonText, std::string *error) {
    std::string parseError;
    Json root = Json::parse(jsonText, &parseError);
    if (!root.isObject()) {
        if (error) *error = parseError.empty() ? "root is not an object" : parseError;
        return false;
    }

    if (const Json *n = root.find("name"); n && n->isString()) name = n->stringValue;

    // High contrast themes declare themselves either through `type` (our own
    // files) or `uiTheme` (the key VS Code's theme extensions use: "hc-black" /
    // "hc-light"). Everything that doubles a border reads this flag.
    highContrast = false;
    light = false;
    for (const char *key : {"type", "uiTheme"}) {
        if (const Json *t = root.find(key); t && t->isString()) {
            if (t->stringValue == "hc" || t->stringValue == "hc-black" ||
                t->stringValue == "hc-light" || t->stringValue == "highContrast") {
                highContrast = true;
            }
            if (t->stringValue == "light" || t->stringValue == "vs" ||
                t->stringValue == "hc-light") {
                light = true;
            }
        }
    }

    // Peek view defaults from VS Code 1.104.0 peekView.ts registerColor(). The
    // colors block below overrides any explicitly themed value (dark_modern sets
    // peekViewEditor.background / peekViewResult.background).
    peekViewTitleBackground = light ? Rgba{243, 243, 243, 255} : Rgba{37, 37, 38, 255};
    peekViewTitleForeground = light ? Rgba{0, 0, 0, 255} : Rgba{255, 255, 255, 255};
    peekViewTitleInfoForeground = light ? Rgba{97, 97, 97, 255} : Rgba{204, 204, 204, 179};
    peekViewBorder = editorInfoForeground;
    peekViewResultsBackground = light ? Rgba{243, 243, 243, 255} : Rgba{37, 37, 38, 255};
    peekViewResultsLineForeground = light ? Rgba{100, 100, 101, 255} : Rgba{187, 187, 187, 255};
    peekViewResultsFileForeground = light ? Rgba{30, 30, 30, 255} : Rgba{255, 255, 255, 255};
    peekViewResultsSelectionBackground = Rgba{51, 153, 255, 51};
    peekViewResultsSelectionForeground = light ? Rgba{108, 108, 108, 255} : Rgba{255, 255, 255, 255};
    peekViewEditorBackground = light ? Rgba{242, 248, 252, 255} : Rgba{0, 31, 51, 255};
    peekViewEditorGutterBackground = peekViewEditorBackground;
    peekViewResultsMatchHighlight = Rgba{234, 92, 0, 77};
    peekViewEditorMatchHighlight = light ? Rgba{245, 216, 2, 222} : Rgba{255, 143, 0, 153};
    peekViewEditorMatchHighlightBorder = Rgba{0, 0, 0, 0};

    // Checkbox / inputOption defaults follow the theme kind (inputColors.ts:
    // checkbox.background = dropdown.background, checkbox.foreground =
    // dropdown.foreground, checkbox.border = dropdown.border; light
    // inputOption.hoverBackground is #b8b8b850). Dark keeps the tokens.json
    // baseline (Dark+ / dark_vs); light needs its own defaults before the theme
    // colours are applied so a light theme never paints a dark checkbox.
    if (light) {
        checkboxBackground = Rgba{255, 255, 255, 255};         // dropdown.background (light)
        checkboxForeground = Rgba{97, 97, 97, 255};            // replaced by foreground below
        checkboxBorder = Rgba{206, 206, 206, 255};             // dropdown.border (light #CECECE)
        inputOptionHoverBackground = Rgba{184, 184, 184, 80};  // #b8b8b850
    }
    bool checkboxForegroundSet = false;

    if (const Json *colors = root.find("colors"); colors && colors->isObject()) {
        applyColor(*colors, "descriptionForeground", &descriptionForeground);
        applyColor(*colors, "editorError.foreground", &editorErrorForeground);
        applyColor(*colors, "editorWarning.foreground", &editorWarningForeground);
        applyColor(*colors, "editorInfo.foreground", &editorInfoForeground);
        peekViewBorder = editorInfoForeground;
        applyColor(*colors, "peekView.border", &peekViewBorder);
        applyColor(*colors, "peekViewTitle.background", &peekViewTitleBackground);
        applyColor(*colors, "peekViewTitleLabel.foreground", &peekViewTitleForeground);
        applyColor(*colors, "peekViewTitleDescription.foreground", &peekViewTitleInfoForeground);
        applyColor(*colors, "peekViewResult.background", &peekViewResultsBackground);
        applyColor(*colors, "peekViewResult.lineForeground", &peekViewResultsLineForeground);
        applyColor(*colors, "peekViewResult.fileForeground", &peekViewResultsFileForeground);
        applyColor(*colors, "peekViewResult.selectionBackground",
                   &peekViewResultsSelectionBackground);
        applyColor(*colors, "peekViewResult.selectionForeground",
                   &peekViewResultsSelectionForeground);
        applyColor(*colors, "peekViewEditor.background", &peekViewEditorBackground);
        if (!applyColor(*colors, "peekViewEditorGutter.background",
                        &peekViewEditorGutterBackground)) {
            peekViewEditorGutterBackground = peekViewEditorBackground;
        }
        applyColor(*colors, "peekViewResult.matchHighlightBackground",
                   &peekViewResultsMatchHighlight);
        applyColor(*colors, "peekViewEditor.matchHighlightBackground",
                   &peekViewEditorMatchHighlight);
        applyColor(*colors, "peekViewEditor.matchHighlightBorder",
                   &peekViewEditorMatchHighlightBorder);
        // Diff editor line/text backgrounds (VS Code registers them with alpha, so
        // the theme file's 8-digit form is what carries the transparency).
        applyColor(*colors, "diffEditor.insertedLineBackground", &diffInsertedLineBackground);
        applyColor(*colors, "diffEditor.removedLineBackground", &diffRemovedLineBackground);
        applyColor(*colors, "diffEditor.insertedTextBackground", &diffInsertedTextBackground);
        applyColor(*colors, "diffEditor.removedTextBackground", &diffRemovedTextBackground);
        applyColor(*colors, "editor.background", &editorBackground);
        applyColor(*colors, "editor.foreground", &editorForeground);
        applyColor(*colors, "foreground", &foreground);
        applyColor(*colors, "sideBar.background", &sideBarBackground);
        applyColor(*colors, "activityBar.background", &activityBarBackground);
        const bool activityBarFgSet =
            applyColor(*colors, "activityBar.foreground", &activityBarForeground);
        if (!applyColor(*colors, "activityBar.inactiveForeground",
                        &activityBarInactiveForeground) &&
            activityBarFgSet) {
            activityBarInactiveForeground = Rgba{activityBarForeground.r, activityBarForeground.g,
                                                 activityBarForeground.b, 102};
        }
        if (!applyColor(*colors, "activityBar.activeBorder", &activityBarActiveBorder) &&
            activityBarFgSet) {
            activityBarActiveBorder = activityBarForeground;
        }
        applyColor(*colors, "activityBarBadge.background", &activityBarBadgeBackground);
        applyColor(*colors, "activityBarBadge.foreground", &activityBarBadgeForeground);
        applyColor(*colors, "statusBar.background", &statusBarBackground);
        applyColor(*colors, "statusBar.foreground", &statusBarForeground);
        applyColor(*colors, "statusBarItem.hoverBackground", &statusBarItemHoverBackground);
        applyColor(*colors, "tab.activeBackground", &tabActiveBackground);
        applyColor(*colors, "tab.inactiveBackground", &tabInactiveBackground);
        applyColor(*colors, "tab.activeForeground", &tabActiveForeground);
        applyColor(*colors, "tab.inactiveForeground", &tabInactiveForeground);
        applyColor(*colors, "tab.hoverBackground", &tabHoverBackground);
        applyColor(*colors, "tab.activeBorderTop", &tabActiveBorderTop);
        applyColor(*colors, "tab.border", &tabBorder);
        applyColor(*colors, "tab.dirtyBorderTop", &tabDirtyBorderTop);
        applyColor(*colors, "tab.dragAndDropBorder", &tabDragAndDropBorder);
        applyColor(*colors, "titleBar.activeBackground", &titleBarBackground);
        applyColor(*colors, "titleBar.activeForeground", &titleBarActiveForeground);
        applyColor(*colors, "titleBar.inactiveForeground", &titleBarInactiveForeground);
        applyColor(*colors, "titleBar.border", &titleBarBorder);
        if (!applyColor(*colors, "breadcrumb.background", &breadcrumbBackground)) {
            breadcrumbBackground = editorBackground;
        }
        if (!applyColor(*colors, "breadcrumb.foreground", &breadcrumbForeground)) {
            breadcrumbForeground = foreground;
        }
        if (!applyColor(*colors, "breadcrumb.focusForeground", &breadcrumbFocusForeground)) {
            breadcrumbFocusForeground = editorForeground;
        }
        applyColor(*colors, "search.resultsInfoForeground", &searchResultsInfoForeground);
        applyColor(*colors, "gitDecoration.addedResourceForeground", &gitAdded);
        applyColor(*colors, "gitDecoration.modifiedResourceForeground", &gitModified);
        applyColor(*colors, "gitDecoration.deletedResourceForeground", &gitDeleted);
        applyColor(*colors, "gitDecoration.renamedResourceForeground", &gitRenamed);
        applyColor(*colors, "gitDecoration.untrackedResourceForeground", &gitUntracked);
        applyColor(*colors, "gitDecoration.ignoredResourceForeground", &gitIgnored);
        applyColor(*colors, "gitDecoration.conflictingResourceForeground", &gitConflicting);
        applyColor(*colors, "gitDecoration.submoduleResourceForeground", &gitSubmodule);
        applyColor(*colors, "focusBorder", &focusBorder);
        applyColor(*colors, "panel.border", &border);
        applyColor(*colors, "editorGroup.border", &border);
        applyColor(*colors, "list.hoverBackground", &listHoverBackground);
        const bool listActiveSelectionSet =
            applyColor(*colors, "list.activeSelectionBackground", &listActiveSelectionBackground);
        applyColor(*colors, "list.inactiveSelectionBackground", &listInactiveSelectionBackground);
        const bool listActiveSelectionForegroundSet =
            applyColor(*colors, "list.activeSelectionForeground", &listActiveSelectionForeground);
        applyColor(*colors, "scmGraph.foreground1", &graphLane1);
        applyColor(*colors, "scmGraph.foreground2", &graphLane2);
        applyColor(*colors, "scmGraph.foreground3", &graphLane3);
        applyColor(*colors, "scmGraph.foreground4", &graphLane4);
        applyColor(*colors, "scmGraph.foreground5", &graphLane5);
        applyColor(*colors, "scmGraph.historyItemRefColor", &graphCurrentRef);
        applyColor(*colors, "scmGraph.historyItemRemoteRefColor", &graphRemoteRef);
        applyColor(*colors, "scmGraph.historyItemBaseRefColor", &graphBaseRef);
        applyColor(*colors, "editorLineNumber.foreground", &lineNumberForeground);
        applyColor(*colors, "editorLineNumber.activeForeground", &lineNumberActiveForeground);
        applyColor(*colors, "editor.selectionBackground", &selectionBackground);
        applyColor(*colors, "editor.selectionForeground", &selectionForeground);
        applyColor(*colors, "editor.findMatchHighlightBackground", &searchMatchHighlight);
        const bool searchEditorFindMatchSet =
            applyColor(*colors, "searchEditor.findMatchBackground", &searchEditorFindMatch);
        const bool searchEditorFindMatchBorderSet =
            applyColor(*colors, "searchEditor.findMatchBorder", &searchEditorFindMatchBorder);
        if (!searchEditorFindMatchSet) {
            // searchColors.ts: transparent(editorFindMatchHighlight, .66) in
            // light/dark; high contrast keeps the editor highlight at full alpha.
            searchEditorFindMatch = searchMatchHighlight;
            if (!highContrast) {
                searchEditorFindMatch.a =
                    static_cast<unsigned char>(searchEditorFindMatch.a * 0.66 + 0.5);
            }
        }
        applyColor(*colors, "editor.selectionHighlightBackground", &selectionHighlightBackground);
        // Folded-range highlight + bracket pair colourization
        // (editorColorRegistry.ts: editor.foldBackground,
        // editorBracketHighlight.foreground1..6). foldBackground left at 0 alpha
        // means "derive from editor.selectionBackground"; bracket 4..6 falling
        // back to 1..3 mirrors the transparent upstream defaults.
        applyColor(*colors, "editor.foldBackground", &foldBackground);
        if (applyColor(*colors, "editorBracketHighlight.foreground1", &bracketForeground1) ||
            applyColor(*colors, "editorBracketHighlight.foreground2", &bracketForeground2) ||
            applyColor(*colors, "editorBracketHighlight.foreground3", &bracketForeground3) ||
            applyColor(*colors, "editorBracketHighlight.foreground4", &bracketForeground4) ||
            applyColor(*colors, "editorBracketHighlight.foreground5", &bracketForeground5) ||
            applyColor(*colors, "editorBracketHighlight.foreground6", &bracketForeground6)) {
            bracketColorsFromTheme = true;
        }
        if (!bracketColorsFromTheme) {
            // Light defaults (editorColorRegistry.ts:76-78) until a theme file
            // carries the keys, detected the same way fadedDiagnosticColour
            // separates dark from light: by background luminance.
            const int luminance =
                (editorBackground.r * 299 + editorBackground.g * 587 + editorBackground.b * 114) /
                1000;
            if (luminance > 128) {
                bracketForeground1 = Rgba{4, 49, 250, 255};    // #0431FA
                bracketForeground2 = Rgba{49, 147, 49, 255};   // #319331
                bracketForeground3 = Rgba{123, 56, 20, 255};   // #7B3814
            }
        }
        applyColor(*colors, "editor.wordHighlightBackground", &wordHighlightBackground);
        applyColor(*colors, "editor.wordHighlightStrongBackground", &wordHighlightStrongBackground);
        applyColor(*colors, "editor.linkedEditingBackground", &linkedEditingBackground);
        applyColor(*colors, "editor.lineHighlightBackground", &currentLineBackground);
        applyColor(*colors, "editorIndentGuide.background1", &indentGuide);
        applyColor(*colors, "editorIndentGuide.background", &indentGuide);
        applyColor(*colors, "editorWidget.background", &widgetBackground);
        applyColor(*colors, "menu.background", &widgetBackground);
        applyColor(*colors, "widget.border", &widgetBorder);
        applyColor(*colors, "menu.border", &widgetBorder);
        // Editor links (LinkDetector's underline + Ctrl+hover colour).
        applyColor(*colors, "textLink.activeForeground", &textLinkActiveForeground);
        applyColor(*colors, "editorLink.activeForeground", &editorLinkActiveForeground);
        applyColor(*colors, "editor.selectionHighlightBackground", &selectionHighlightBackground);
        applyColor(*colors, "editor.wordHighlightBackground", &wordHighlightBackground);
        applyColor(*colors, "editor.wordHighlightStrongBackground", &wordHighlightStrongBackground);
        applyColor(*colors, "editor.linkedEditingBackground", &linkedEditingBackground);
        // Editor suggest widget. VS Code registers each key against another
        // registry entry, so an unset key follows its source in this order:
        // editorSuggestWidget.* -> quickInputList.* -> list.* -> dark default.
        const bool suggestBackgroundSet =
            applyColor(*colors, "editorSuggestWidget.background", &suggestBackground);
        const bool suggestBorderSet =
            applyColor(*colors, "editorSuggestWidget.border", &suggestBorder);
        const bool suggestForegroundSet =
            applyColor(*colors, "editorSuggestWidget.foreground", &suggestForeground);
        const bool suggestSelectedBackgroundSet =
            applyColor(*colors, "editorSuggestWidget.selectedBackground", &suggestSelectedBackground) ||
            applyColor(*colors, "quickInputList.focusBackground", &suggestSelectedBackground);
        const bool suggestSelectedForegroundSet =
            applyColor(*colors, "editorSuggestWidget.selectedForeground", &suggestSelectedForeground) ||
            applyColor(*colors, "quickInputList.focusForeground", &suggestSelectedForeground);
        const bool suggestSelectedIconSet =
            applyColor(*colors, "editorSuggestWidget.selectedIconForeground",
                       &suggestSelectedIconForeground) ||
            applyColor(*colors, "quickInputList.focusIconForeground",
                       &suggestSelectedIconForeground);
        const bool suggestHighlightSet =
            applyColor(*colors, "editorSuggestWidget.highlightForeground", &suggestHighlight) ||
            applyColor(*colors, "list.highlightForeground", &suggestHighlight);
        const bool suggestFocusHighlightSet =
            applyColor(*colors, "editorSuggestWidget.focusHighlightForeground",
                       &suggestFocusHighlight) ||
            applyColor(*colors, "list.focusHighlightForeground", &suggestFocusHighlight);
        applyColor(*colors, "list.focusOutline", &listFocusOutline);
        applyColor(*colors, "symbolIcon.methodForeground", &symbolMethodForeground);
        applyColor(*colors, "symbolIcon.fieldForeground", &symbolFieldForeground);
        applyColor(*colors, "symbolIcon.classForeground", &symbolClassForeground);
        applyColor(*colors, "contrastBorder", &contrastBorder);
        applyColor(*colors, "contrastActiveBorder", &contrastActiveBorder);
        if (!suggestBackgroundSet) suggestBackground = widgetBackground;
        if (!suggestBorderSet) suggestBorder = widgetBorder;
        if (!suggestForegroundSet) suggestForeground = editorForeground;
        if (!suggestSelectedBackgroundSet && listActiveSelectionSet)
            suggestSelectedBackground = listActiveSelectionBackground;
        if (!suggestSelectedForegroundSet && listActiveSelectionForegroundSet)
            suggestSelectedForeground = listActiveSelectionForeground;
        if (!suggestSelectedIconSet) suggestSelectedIconForeground = Rgba{0, 0, 0, 0};
        if (!suggestHighlightSet) suggestHighlight = Rgba{42, 170, 255, 255};
        if (!suggestFocusHighlightSet) suggestFocusHighlight = suggestHighlight;
        if (highContrast && contrastBorder.a != 0) {
            // HC themes draw the focused row as an outline instead of a fill
            // (list.activeSelectionBackground is null in the HC registry).
            if (!suggestSelectedBackgroundSet) suggestSelectedBackground = Rgba{0, 0, 0, 0};
            if (listFocusOutline.a == 0) listFocusOutline = contrastActiveBorder;
        }
        if (highContrast && !searchEditorFindMatchBorderSet &&
            searchEditorFindMatchBorder.a == 0) {
            searchEditorFindMatchBorder = contrastActiveBorder;
        }
        applyColor(*colors, "scrollbarSlider.background", &scrollbarSlider);
        applyColor(*colors, "scrollbarSlider.hoverBackground", &scrollbarSliderHover);
        applyColor(*colors, "scrollbarSlider.activeBackground", &scrollbarSliderActive);
        applyColor(*colors, "badge.background", &badgeBackground);
        applyColor(*colors, "badge.foreground", &badgeForeground);
        // Indeterminate progress bar (view-container loading), progressbar.ts:79.
        applyColor(*colors, "progressBar.background", &progressBarBackground);
        // Bottom panel + terminal (VS Code 1.104.0 colour registry defaults).
        applyColor(*colors, "panel.background", &panelBackground);
        applyColor(*colors, "panel.border", &panelBorder);
        applyColor(*colors, "panelTitle.activeForeground", &panelTitleActiveForeground);
        applyColor(*colors, "panelTitle.inactiveForeground", &panelTitleInactiveForeground);
        applyColor(*colors, "panelTitle.activeBorder", &panelTitleActiveBorder);
        applyColor(*colors, "terminal.foreground", &terminalForeground);
        applyColor(*colors, "terminal.selectionBackground", &terminalSelectionBackground);
        applyColor(*colors, "terminal.tab.activeBorder", &terminalTabActiveBorder);
        applyColor(*colors, "terminal.findMatchBackground", &findMatchBackground);
        applyColor(*colors, "terminal.findMatchHighlightBackground", &findMatchHighlight);
        applyColor(*colors, "input.background", &inputBackground);
        applyColor(*colors, "input.foreground", &inputForeground);
        applyColor(*colors, "input.placeholderForeground", &inputPlaceholderForeground);
        applyColor(*colors, "toolbar.hoverBackground", &toolbarHoverBackground);
        applyColor(*colors, "disabledForeground", &disabledForeground);
        applyColor(*colors, "menu.selectionBackground", &menuSelectionBackground);
        applyColor(*colors, "menu.selectionForeground", &menuSelectionForeground);
        applyColor(*colors, "menu.separatorBackground", &menuSeparatorBackground);
        // Chat (VS Code 1.104.0 chatColors.ts / theme defaults).
        applyColor(*colors, "chat.requestBorder", &chatRequestBorder);
        applyColor(*colors, "chat.requestBackground", &chatRequestBackground);
        applyColor(*colors, "chat.requestBubbleBackground", &chatRequestBubbleBackground);
        applyColor(*colors, "chat.requestBubbleHoverBackground", &chatRequestBubbleHover);
        applyColor(*colors, "chat.requestCodeBorder", &chatRequestCodeBorder);
        applyColor(*colors, "chat.avatarBackground", &chatAvatarBackground);
        applyColor(*colors, "chat.avatarForeground", &chatAvatarForeground);
        applyColor(*colors, "chat.slashCommandBackground", &chatSlashCommandBackground);
        applyColor(*colors, "chat.slashCommandForeground", &chatSlashCommandForeground);
        applyColor(*colors, "textLink.foreground", &textLinkForeground);
        applyColor(*colors, "textPreformat.foreground", &textPreformatForeground);
        applyColor(*colors, "textPreformat.background", &textPreformatBackground);
        applyColor(*colors, "input.border", &inputBorder);
        applyColor(*colors, "icon.foreground", &iconForeground);
        applyColor(*colors, "button.background", &buttonBackground);
        applyColor(*colors, "button.foreground", &buttonForeground);
        applyColor(*colors, "button.hoverBackground", &buttonHoverBackground);
        applyColor(*colors, "button.secondaryBackground", &buttonSecondaryBackground);
        applyColor(*colors, "button.secondaryForeground", &buttonSecondaryForeground);
        applyColor(*colors, "button.secondaryHoverBackground", &buttonSecondaryHoverBackground);
        applyColor(*colors, "widget.shadow", &widgetShadow);
        if (!applyColor(*colors, "dialog.background", &dialogBackground)) {
            dialogBackground = widgetBackground;
        }
        if (!applyColor(*colors, "dialog.foreground", &dialogForeground)) {
            applyColor(*colors, "editorWidget.foreground", &dialogForeground);
        }
        if (!applyColor(*colors, "dialog.border", &dialogBorder)) {
            dialogBorder = widgetBorder;
        }
        applyColor(*colors, "notifications.background", &notificationBackground);
        applyColor(*colors, "notifications.foreground", &notificationForeground);
        applyColor(*colors, "notifications.border", &notificationBorder);
        applyColor(*colors, "notificationToast.border", &notificationBorder);
        applyColor(*colors, "notificationLink.foreground", &notificationLink);
        applyColor(*colors, "notificationsErrorIcon.foreground", &notificationErrorIcon);
        applyColor(*colors, "notificationsWarningIcon.foreground", &notificationWarningIcon);
        applyColor(*colors, "notificationsInfoIcon.foreground", &notificationInfoIcon);
        applyColor(*colors, "minimap.background", &minimapBackground);
        applyColor(*colors, "minimap.selectionHighlight", &minimapSelection);
        applyColor(*colors, "minimap.findMatchHighlight", &minimapFindMatch);
        applyColor(*colors, "minimapSlider.background", &minimapSliderBackground);
        applyColor(*colors, "minimapSlider.hoverBackground", &minimapSliderHover);
        applyColor(*colors, "minimapSlider.activeBackground", &minimapSliderActive);
        applyColor(*colors, "scrollbar.shadow", &scrollbarShadow);
        applyColor(*colors, "sideBarTitle.foreground", &sideBarTitleForeground);
        applyColor(*colors, "inputOption.activeBackground", &inputOptionActiveBackground);
        applyColor(*colors, "inputOption.activeBorder", &inputOptionActiveBorder);
        applyColor(*colors, "inputOption.activeForeground", &inputOptionActiveForeground);
        applyColor(*colors, "inputOption.hoverBackground", &inputOptionHoverBackground);
        applyColor(*colors, "checkbox.background", &checkboxBackground);
        checkboxForegroundSet = applyColor(*colors, "checkbox.foreground", &checkboxForeground);
        applyColor(*colors, "checkbox.border", &checkboxBorder);
        if (!applyColor(*colors, "panelTitleBadge.background", &panelTitleBadgeBackground)) {
            panelTitleBadgeBackground = activityBarBadgeBackground;
        }
        if (!applyColor(*colors, "panelTitleBadge.foreground", &panelTitleBadgeForeground)) {
            panelTitleBadgeForeground = activityBarBadgeForeground;
        }
    }
    if (light && !checkboxForegroundSet) {
        // dropdown.foreground light default is the theme's foreground.
        checkboxForeground = foreground;
    }

    if (const Json *tokenColors = root.find("tokenColors");
        tokenColors && tokenColors->isArray()) {
        // Reset token styles before applying the overlay theme so a prior
        // theme (e.g. tokens.json Dark+ baseline) cannot leak dark backgrounds
        // or stale font styles into Light+ / HC themes.
        for (auto &t : tokens) {
            t.foreground = editorForeground;
            t.background = editorBackground;
            t.italic = false;
            t.bold = false;
            t.underline = false;
        }
        for (const Json &entry : tokenColors->arrayValue) {
            if (!entry.isObject()) continue;
            const Json *settings = entry.find("settings");
            if (!settings || !settings->isObject()) continue;

            // Collect the scopes of this entry, then update each matching role.
            std::vector<std::string> scopes;
            if (const Json *scope = entry.find("scope"); scope) {
                if (scope->isString()) {
                    scopes.push_back(scope->stringValue);
                } else if (scope->isArray()) {
                    for (const Json &s : scope->arrayValue)
                        if (s.isString()) scopes.push_back(s.stringValue);
                }
            } else {
                scopes.emplace_back("source");  // unscoped entry = base style
            }

            Rgba fg, bg;
            bool hasFg = false, hasBg = false, italic = false, bold = false, underline = false;
            if (const Json *f = settings->find("foreground");
                f && f->isString() && parseColor(f->stringValue, &fg)) {
                hasFg = true;
            }
            if (const Json *b = settings->find("background");
                b && b->isString() && parseColor(b->stringValue, &bg)) {
                hasBg = true;
            }
            if (const Json *fs = settings->find("fontStyle"); fs && fs->isString()) {
                const std::string &style = fs->stringValue;
                italic = style.find("italic") != std::string::npos;
                bold = style.find("bold") != std::string::npos;
                underline = style.find("underline") != std::string::npos;
            }

            for (const std::string &scopeText : scopes) {
                // A single entry may list several comma separated scopes.
                std::string list = scopeText;
                for (auto &part : [&] {
                         std::vector<std::string> v;
                         std::string cur;
                         for (char c : list) {
                             if (c == ',') {
                                 v.push_back(cur);
                                 cur.clear();
                             } else {
                                 cur.push_back(c);
                             }
                         }
                         v.push_back(cur);
                         return v;
                     }()) {
                    std::string trimmed = part;
                    while (!trimmed.empty() && trimmed.front() == ' ')
                        trimmed.erase(trimmed.begin());
                    while (!trimmed.empty() && trimmed.back() == ' ') trimmed.pop_back();
                    if (trimmed.empty()) continue;
                    TokenRole role = roleFromScope(trimmed);
                    // Ignore unmapped scopes (e.g. "invalid") instead of letting
                    // them overwrite TokenRole::Default with error red.
                    if (role == TokenRole::Default && !startsWith(trimmed, "source")) continue;
                    TokenStyle &t = tokens[static_cast<size_t>(role)];
                    if (hasFg) t.foreground = fg;
                    if (hasBg) {
                        t.background = bg;
                    } else if (role == TokenRole::Default) {
                        t.background = editorBackground;
                    }
                    if (italic) t.italic = true;
                    if (bold) t.bold = true;
                    if (underline) t.underline = true;
                }
            }
        }
    }

    // Comments in VS Code themes often describe a translucent background; keep
    // token backgrounds opaque relative to the editor so Scintilla antialiasing
    // does not produce seams.
    if (const Json *tokenColors = root.find("tokenColors");
        tokenColors && tokenColors->isArray()) {
        // Without the HTML attribute-name mapping, Identifier follows Variable
        // (matching Dark+ #9CDCFE / Light+ #001080) instead of HTML red #FF0000.
        tokens[static_cast<size_t>(TokenRole::Identifier)] =
            tokens[static_cast<size_t>(TokenRole::Variable)];
    }
    for (auto &t : tokens) {
        if (t.background.a == 0) t.background = editorBackground;
    }
    return true;
}

namespace {

bool readTextFile(const std::string &path, std::string *out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    *out = buffer.str();
    return true;
}

std::string directoryOf(const std::string &path) {
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}

// VS Code theme files may chain through `include`. The child's `colors` object
// overrides the parent's key by key, and `tokenColors` is the parent's array
// followed by the child's (colorThemeData.ts does exactly that when it resolves
// `include`). `depth` caps the chain so a cyclic include cannot recurse forever.
bool loadMergedTheme(const std::string &path, Json *merged, std::string *error, int depth) {
    if (depth > 8) {
        if (error) *error = "theme include chain is too deep";
        return false;
    }
    std::string text;
    if (!readTextFile(path, &text)) {
        if (error) *error = "cannot open " + path;
        return false;
    }
    std::string parseError;
    Json root = Json::parse(text, &parseError);
    if (!root.isObject()) {
        if (error) *error = parseError.empty() ? "theme root is not an object" : parseError;
        return false;
    }

    Json result = Json::makeObject();
    const Json *include = root.find("include");
    if (include && include->isString() && !include->stringValue.empty()) {
        // `include` is relative to the including file (VSCode resolves it against
        // the theme's own directory).
        Json parent = Json::makeObject();
        if (!loadMergedTheme(directoryOf(path) + include->stringValue, &parent, error, depth + 1)) {
            return false;
        }
        result = std::move(parent);
    }

    if (const Json *name = root.find("name"); name && name->isString()) {
        result.set("name", *name);
    }
    if (const Json *type = root.find("type"); type && type->isString()) {
        result.set("type", *type);
    }
    if (const Json *colors = root.find("colors"); colors && colors->isObject()) {
        Json mergedColors = Json::makeObject();
        if (const Json *parentColors = result.find("colors"); parentColors && parentColors->isObject()) {
            mergedColors = *parentColors;
        }
        for (const auto &entry : colors->objectValue) mergedColors.set(entry.first, entry.second);
        result.set("colors", mergedColors);
    }
    if (const Json *tokens = root.find("tokenColors"); tokens && tokens->isArray()) {
        Json mergedTokens = Json::makeArray();
        if (const Json *parentTokens = result.find("tokenColors");
            parentTokens && parentTokens->isArray()) {
            mergedTokens = *parentTokens;
        }
        for (const Json &token : tokens->arrayValue) mergedTokens.push(token);
        result.set("tokenColors", mergedTokens);
    }
    if (!result.find("colors") && root.find("colors")) {
        result.set("colors", *root.find("colors"));
    }
    *merged = std::move(result);
    return true;
}

}  // namespace

bool Theme::loadFromFile(const std::string &path, std::string *error) {
    Json merged = Json::makeObject();
    if (!loadMergedTheme(path, &merged, error, 0)) return false;
    return loadFromVsCodeTheme(merged.dump(), error);
}

bool Theme::loadTokens(const std::string &jsonText, std::string *error) {
    std::string parseError;
    const Json root = Json::parse(jsonText, &parseError);
    if (!root.isObject()) {
        if (error) *error = parseError.empty() ? "root is not an object" : parseError;
        return false;
    }

    const Json *metrics = root.find("metrics");
    if (!metrics || !metrics->isObject()) {
        if (error) *error = "missing metrics";
        return false;
    }

    // Every metric is {"value": n, "source": "file:line"}; read the value and
    // keep the citation in the JSON for anyone reading it later.
    auto metric = [&](const char *name, int *target) {
        const Json *entry = metrics->find(name);
        if (!entry || !entry->isObject()) return;
        const Json *value = entry->find("value");
        if (!value || value->type != Json::Type::Number) return;
        *target = static_cast<int>(value->numberValue + 0.5);
    };

    metric("activityBarWidth", &activityBarWidth);
    metric("statusBarHeight", &statusBarHeight);
    metric("statusBarFontSize", &statusBarFontSizePx);
    metric("titleBarHeight", &titleBarHeight);
    metric("tabHeight", &tabHeight);
    metric("tabPaddingLeft", &tabPaddingLeft);
    metric("partTitleFontSize", &sectionFontSizePx);
    metric("uiFontSize", &uiFontSizePx);
    metric("editorFontSize", &editorFontSizePx);
    metric("sideBarWidth", &sideBarWidth);
    metric("spacingUnit", &spacingUnit);
    metric("scrollbarWidth", &scrollbarWidth);
    metric("scrollbarHorizontal", &scrollbarHorizontalSize);
    metric("listScrollbarWidth", &listScrollbarWidth);
    metric("activityBarActionSize", &activityBarActionSize);
    metric("activityBarIconSize", &activityBarIconSize);
    metric("paneHeaderHeight", &paneHeaderHeight);
    metric("partTitlePaddingX", &partTitlePaddingX);
    metric("partTitleLabelPadX", &partTitleLabelPadX);
    metric("paneHeaderFontSize", &sectionFontSizePx);
    metric("listRowHeight", &listRowHeight);
    metric("touchHoldDelay", &touchHoldDelay);
    metric("touchTapSlop", &touchTapSlop);
    metric("touchTapCountWindow", &touchTapCountWindow);
    metric("touchPinchStepPercent", &touchPinchStepPercent);
    metric("treeIndent", &treeIndent);
    metric("outlineHeight", &outlineHeight);
    metric("timelineHeight", &timelineHeight);
    metric("multiDiffFileListWidth", &multiDiffFileListWidth);
    metric("multiDiffFileListMinWidth", &multiDiffFileListMinWidth);
    metric("multiDiffMinEditorWidth", &multiDiffMinEditorWidth);
    metric("multiDiffFileListPadding", &multiDiffFileListPadding);
    metric("timelineMessagePaddingTop", &timelineMessagePaddingTop);
    metric("timelineMessagePaddingX", &timelineMessagePaddingX);
    metric("listTwistySize", &listTwistySize);
    metric("listIconSize", &listIconSize);
    metric("listIconGap", &listIconGap);
    metric("suggestWidth", &suggestWidth);
    metric("suggestMaxRows", &suggestMaxRows);
    metric("suggestIconSize", &suggestIconSize);
    metric("suggestIconGap", &suggestIconGap);
    metric("suggestPaddingLeft", &suggestPaddingLeft);
    metric("suggestPaddingRight", &suggestPaddingRight);
    metric("suggestDetailGap", &suggestDetailGap);
    metric("suggestDetailFontPercent", &suggestDetailFontPercent);
    metric("suggestBorderWidth", &suggestBorderWidth);
    metric("suggestBorderWidthHighContrast", &suggestBorderWidthHighContrast);
    metric("graphSwimlaneWidth", &graphSwimlaneWidth);
    metric("graphNodeRadius", &graphNodeRadius);
    metric("graphNodeStrokeWidth", &graphNodeStrokeWidth);
    metric("graphCurveRadius", &graphCurveRadius);
    metric("graphBadgeRadius", &graphBadgeRadius);
    metric("graphBadgeHeight", &graphBadgeHeight);
    metric("graphBadgeIconSize", &graphBadgeIconSize);
    metric("graphBadgeIconPadding", &graphBadgeIconPadding);
    metric("graphBadgeDescriptionMaxWidth", &graphBadgeDescriptionMaxWidth);
    metric("graphBadgeGap", &graphBadgeGap);
    metric("graphBadgeMarginLeft", &graphBadgeMarginLeft);
    // Count badges, in-input toggles and panel badges: these used to sit in
    // tokens.json unread, with theme.hpp defaults happening to match. Wire them.
    metric("activityBarBadgeSize", &activityBarBadgeSize);
    metric("activityBarBadgeTop", &activityBarBadgeTop);
    metric("activityBarBadgeIconSize", &activityBarBadgeIconSize);
    metric("countBadgeRadius", &countBadgeRadius);
    metric("countBadgePaddingX", &countBadgePaddingX);
    metric("countBadgeMinSize", &countBadgeMinSize);
    metric("countBadgeLongRadius", &countBadgeLongRadius);
    metric("countBadgeLongPaddingX", &countBadgeLongPaddingX);
    metric("panelTitleBadgeRadius", &panelTitleBadgeRadius);
    metric("panelTitleBadgePaddingX", &panelTitleBadgePaddingX);
    metric("panelTitleBadgeHeight", &panelTitleBadgeHeight);
    metric("inputOptionSize", &inputOptionSize);
    metric("inputOptionGap", &inputOptionGap);
    metric("inputOptionInset", &inputOptionInset);
    metric("inputOptionRadius", &inputOptionRadius);
    metric("inputOptionTop", &inputOptionTop);
    metric("inputOptionRight", &inputOptionRight);
    metric("scmStatusBadgeSize", &scmStatusBadgeSize);
    metric("graphContentPaddingRight", &graphContentPaddingRight);
    metric("graphHeaderActionsMarginRight", &graphHeaderActionsMarginRight);
    metric("graphHeaderTitleInset", &graphHeaderTitleInset);
    metric("actionLabelRadius", &actionLabelRadius);
    metric("tabCloseIconSize", &tabCloseIconSize);
    metric("scrollbarSliderRadius", &scrollbarSliderRadius);
    metric("tabActiveBorderTopWidth", &tabActiveBorderTopWidth);
    metric("tabMinWidth", &tabMinWidth);
    metric("tabFitWidth", &tabFitWidth);
    metric("tabIconPaddingLeft", &tabIconPaddingLeft);
    metric("tabActionsWidth", &tabActionsWidth);
    metric("tabPinnedWidth", &tabPinnedWidth);
    metric("breadcrumbsHeight", &breadcrumbsHeight);
    metric("breadcrumbsPaddingX", &breadcrumbsPaddingX);
    metric("breadcrumbsIconSize", &breadcrumbsIconSize);
    metric("breadcrumbsSlasherWidth", &breadcrumbsSlasherWidth);
    metric("breadcrumbsEditorTypeIconSize", &breadcrumbsEditorTypeIconSize);
    metric("breadcrumbsEditorTypePaddingLeft", &breadcrumbsEditorTypePaddingLeft);
    metric("breadcrumbsEditorTypePaddingRight", &breadcrumbsEditorTypePaddingRight);
    metric("statusBarItemPadding", &statusBarItemPadding);
    metric("statusBarFirstItemPadding", &statusBarFirstItemPadding);
    metric("statusBarIconSize", &statusBarIconSize);
    metric("menuBarItemPadding", &menuBarItemPadding);
    metric("scrollbarMinSliderSize", &scrollbarMinSliderSize);
    metric("scrollbarTrackPadding", &scrollbarTrackPadding);
    metric("activityBarIndicatorWidth", &activityBarIndicatorWidth);
    metric("activityBarIndicatorInset", &activityBarIndicatorInset);
    metric("menuBarPadding", &menuBarPadding);
    metric("splitSashWidth", &splitSashWidth);
    // Extensions view: extensionsViewlet.css, extension.css and the
    // EXTENSION_LIST_ELEMENT_HEIGHT constant in extensionsList.ts:29.
    metric("extensionsHeaderHeight", &extensionsHeaderHeight);
    metric("extensionsHeaderPadLeft", &extensionsHeaderPadLeft);
    metric("extensionsHeaderPadRight", &extensionsHeaderPadRight);
    metric("extensionsSearchHeight", &extensionsSearchHeight);
    metric("extensionsSearchPadding", &extensionsSearchPadding);
    metric("extensionsSearchActionSize", &extensionsSearchActionSize);
    metric("extensionsRowHeight", &extensionsRowHeight);
    metric("extensionsRowPadLeft", &extensionsRowPadLeft);
    metric("extensionsIconSize", &extensionsIconSize);
    metric("extensionsIconGap", &extensionsIconGap);
    metric("extensionsHeaderRowHeight", &extensionsHeaderRowHeight);
    metric("extensionsTextPadRight", &extensionsTextPadRight);
    metric("extensionsFooterHeight", &extensionsFooterHeight);
    metric("extensionsFooterPadRight", &extensionsFooterPadRight);
    metric("extensionsDescriptionLineHeight", &extensionsDescriptionLineHeight);
    metric("extensionsBadgePadRight", &extensionsBadgePadRight);
    metric("extensionsNarrowWidth", &extensionsNarrowWidth);
    metric("extensionsMiniWidth", &extensionsMiniWidth);
    metric("panelHeight", &panelHeight);
    metric("quickInputWidth", &quickInputWidth);
    metric("quickInputTop", &quickInputTop);
    metric("quickInputInputHeight", &quickInputInputHeight);
    metric("quickInputMaxVisibleRows", &quickInputMaxVisibleRows);
    metric("quickInputPadding", &quickInputPadding);
    metric("chatWidth", &chatWidth);
    metric("chatHeaderHeight", &chatHeaderHeight);
    metric("chatMessagePaddingX", &chatMessagePaddingX);
    metric("chatMessagePaddingY", &chatMessagePaddingY);
    metric("chatFirstItemPaddingTop", &chatFirstItemPaddingTop);
    metric("chatBubbleRadius", &chatBubbleRadius);
    metric("chatBubblePaddingX", &chatBubblePaddingX);
    metric("chatBubblePaddingY", &chatBubblePaddingY);
    metric("chatBubbleMaxPercent", &chatBubbleMaxPercent);
    metric("chatBodyFontSize", &chatBodyFontSize);
    metric("chatBodyLineHeight", &chatBodyLineHeight);
    metric("chatSmallFontSize", &chatSmallFontSize);
    metric("chatCodeFontSize", &chatCodeFontSize);
    metric("chatHeading1Size", &chatHeading1Size);
    metric("chatHeading2Size", &chatHeading2Size);
    metric("chatHeading3Size", &chatHeading3Size);
    metric("chatInputMarginX", &chatInputMarginX);
    metric("chatInputPaddingTop", &chatInputPaddingTop);
    metric("chatInputPaddingBottom", &chatInputPaddingBottom);
    metric("chatInputRadius", &chatInputRadius);
    metric("chatInputPadding", &chatInputPadding);
    metric("chatInputEditorPadY", &chatInputEditorPadY);
    metric("chatInputLineHeight", &chatInputLineHeight);
    metric("chatAttachmentHeight", &chatAttachmentHeight);
    metric("chatActionSize", &chatActionSize);
    metric("chatFooterHeight", &chatFooterHeight);
    metric("chatFooterPaddingTop", &chatFooterPaddingTop);
    metric("chatCodeBlockRadius", &chatCodeBlockRadius);
    metric("chatCodeBlockPadding", &chatCodeBlockPadding);
    metric("chatCodeBlockToolbarHeight", &chatCodeBlockToolbarHeight);
    metric("chatCodeBlockToolbarTop", &chatCodeBlockToolbarTop);
    metric("chatScrollDownSize", &chatScrollDownSize);
    metric("chatScrollbarWidth", &chatScrollbarWidth);
    metric("chatWelcomeIconSize", &chatWelcomeIconSize);
    metric("chatWelcomeIconMargin", &chatWelcomeIconMargin);
    metric("chatWelcomeTitleSize", &chatWelcomeTitleSize);
    metric("chatWelcomeMessageSize", &chatWelcomeMessageSize);
    metric("chatWelcomeMessageWidth", &chatWelcomeMessageWidth);
    metric("chatInputMinHeight", &chatInputMinHeight);
    metric("chatInputMaxHeight", &chatInputMaxHeight);
    metric("chatBubbleMinWidth", &chatBubbleMinWidth);
    metric("chatCodeBubbleMinWidth", &chatCodeBubbleMinWidth);
    metric("inlineChatTopPadding", &inlineChatTopPadding);
    metric("inlineChatHeightPercent", &inlineChatHeightPercent);
    metric("inlineChatMaxHeight", &inlineChatMaxHeight);
    metric("inlineChatStatusHeight", &inlineChatStatusHeight);
    metric("markdownPreviewFontSize", &markdownPreviewFontSize);
    metric("markdownPreviewLineHeight", &markdownPreviewLineHeight);
    metric("markdownPreviewPaddingX", &markdownPreviewPaddingX);
    metric("markdownPreviewPaddingTop", &markdownPreviewPaddingTop);
    metric("dialogMinWidth", &dialogMinWidth);
    metric("dialogPadding", &dialogPadding);
    metric("dialogRadius", &dialogRadius);
    metric("dialogIconSize", &dialogIconSize);
    metric("dialogMessageFontSize", &dialogMessageFontSize);
    metric("dialogMessageMinHeight", &dialogMessageMinHeight);
    metric("dialogMessageGap", &dialogMessageGap);
    metric("dialogMessageRowPaddingX", &dialogMessageRowPaddingX);
    metric("dialogTextInset", &dialogTextInset);
    metric("dialogDetailFontSize", &dialogDetailFontSize);
    metric("dialogFooterMarginTop", &dialogFooterMarginTop);
    metric("dialogButtonRowTop", &dialogButtonRowTop);
    metric("dialogButtonRowX", &dialogButtonRowX);
    metric("dialogButtonRowBottom", &dialogButtonRowBottom);
    metric("dialogButtonFontSize", &dialogButtonFontSize);
    metric("dialogButtonPaddingX", &dialogButtonPaddingX);
    metric("dialogButtonPaddingY", &dialogButtonPaddingY);
    metric("dialogButtonMarginX", &dialogButtonMarginX);
    metric("dialogButtonMarginY", &dialogButtonMarginY);
    metric("toastMaxWidth", &toastMaxWidth);
    metric("toastRight", &toastRight);
    metric("toastBottom", &toastBottom);
    metric("toastMargin", &toastMargin);
    metric("toastRadius", &toastRadius);
    metric("toastPaddingX", &toastPaddingX);
    metric("toastPaddingY", &toastPaddingY);
    metric("toastIconSize", &toastIconSize);
    metric("toastIconMargin", &toastIconMargin);
    metric("toastIconFontSize", &toastIconFontSize);
    metric("toastMessageFontSize", &toastMessageFontSize);
    metric("toastMessageLineHeight", &toastMessageLineHeight);
    metric("minimapMaxColumn", &minimapMaxColumn);
    metric("minimapGutter", &minimapGutter);
    metric("minimapLineHeight", &minimapLineHeight);

    // fontStack.ui / fontStack.editor: the CSS font stacks VS Code applies to
    // the workbench and the editor. This model resolves the ui list by display
    // language (the browser walks the CSS list per glyph instead). The editor
    // stack is resolved to the first *installed* family by the shell, which
    // owns GDI; see firstInstalledFont() in main.cpp.
    if (const Json *fontStack = root.find("fontStack")) {
        if (const Json *ui = fontStack->find("ui"); ui && ui->isArray()) {
            std::vector<std::string> stack;
            for (const Json &item : ui->arrayValue) {
                if (item.type == Json::Type::String && !item.stringValue.empty()) {
                    stack.push_back(item.stringValue);
                }
            }
            if (!stack.empty()) uiFontStack = std::move(stack);
        }
        if (const Json *editor = fontStack->find("editor"); editor && editor->isArray()) {
            std::vector<std::string> stack;
            for (const Json &item : editor->arrayValue) {
                if (item.type == Json::Type::String && !item.stringValue.empty()) {
                    stack.push_back(item.stringValue);
                }
            }
            if (!stack.empty()) editorFontStack = std::move(stack);
        }
    }
    uiFont = uiFontFamilyFromStack(uiFontStack);

    // tokens.json scrollbar.overlayStyle (see Theme::scrollbarOverlayStyle).
    if (const Json *scrollbar = root.find("scrollbar")) {
        if (const Json *style = scrollbar->find("overlayStyle"); style && style->isString()) {
            scrollbarOverlayStyle = style->stringValue;
        }
    }

    const Json *colors = root.find("colors");
    if (colors && colors->isObject()) {
        applyColor(*colors, "descriptionForeground", &descriptionForeground);
        applyColor(*colors, "editorErrorForeground", &editorErrorForeground);
        applyColor(*colors, "editorWarningForeground", &editorWarningForeground);
        applyColor(*colors, "editorInfoForeground", &editorInfoForeground);
        applyColor(*colors, "editor.background", &editorBackground);
        applyColor(*colors, "editor.foreground", &editorForeground);
        applyColor(*colors, "foreground", &foreground);
        applyColor(*colors, "sideBar.background", &sideBarBackground);
        applyColor(*colors, "activityBar.background", &activityBarBackground);
        applyColor(*colors, "activityBar.foreground", &activityBarForeground);
        applyColor(*colors, "activityBar.inactiveForeground", &activityBarInactiveForeground);
        applyColor(*colors, "activityBar.activeBorder", &activityBarActiveBorder);
        applyColor(*colors, "activityBarBadge.background", &activityBarBadgeBackground);
        applyColor(*colors, "activityBarBadge.foreground", &activityBarBadgeForeground);
        applyColor(*colors, "statusBar.background", &statusBarBackground);
        applyColor(*colors, "statusBar.foreground", &statusBarForeground);
        applyColor(*colors, "statusBarItem.hoverBackground", &statusBarItemHoverBackground);
        applyColor(*colors, "titleBar.activeBackground", &titleBarBackground);
        applyColor(*colors, "titleBar.activeForeground", &titleBarActiveForeground);
        applyColor(*colors, "titleBar.inactiveForeground", &titleBarInactiveForeground);
        applyColor(*colors, "titleBar.border", &titleBarBorder);
        applyColor(*colors, "tab.activeBackground", &tabActiveBackground);
        applyColor(*colors, "tab.inactiveBackground", &tabInactiveBackground);
        applyColor(*colors, "tab.activeForeground", &tabActiveForeground);
        applyColor(*colors, "tab.inactiveForeground", &tabInactiveForeground);
        applyColor(*colors, "tab.hoverBackground", &tabHoverBackground);
        applyColor(*colors, "tab.activeBorderTop", &tabActiveBorderTop);
        applyColor(*colors, "tab.dirtyBorderTop", &tabDirtyBorderTop);
        applyColor(*colors, "tab.dragAndDropBorder", &tabDragAndDropBorder);
        applyColor(*colors, "tab.border", &tabBorder);
        applyColor(*colors, "editorGroup.border", &border);
        applyColor(*colors, "panel.border", &border);
        applyColor(*colors, "breadcrumb.background", &breadcrumbBackground);
        applyColor(*colors, "breadcrumb.foreground", &breadcrumbForeground);
        applyColor(*colors, "breadcrumb.focusForeground", &breadcrumbFocusForeground);
        applyColor(*colors, "search.resultsInfoForeground", &searchResultsInfoForeground);
        applyColor(*colors, "gitDecoration.addedResourceForeground", &gitAdded);
        applyColor(*colors, "gitDecoration.modifiedResourceForeground", &gitModified);
        applyColor(*colors, "gitDecoration.deletedResourceForeground", &gitDeleted);
        applyColor(*colors, "gitDecoration.renamedResourceForeground", &gitRenamed);
        applyColor(*colors, "gitDecoration.untrackedResourceForeground", &gitUntracked);
        applyColor(*colors, "gitDecoration.ignoredResourceForeground", &gitIgnored);
        applyColor(*colors, "gitDecoration.conflictingResourceForeground", &gitConflicting);
        applyColor(*colors, "gitDecoration.submoduleResourceForeground", &gitSubmodule);
        applyColor(*colors, "focusBorder", &focusBorder);
        applyColor(*colors, "list.hoverBackground", &listHoverBackground);
        applyColor(*colors, "list.activeSelectionBackground", &listActiveSelectionBackground);
        applyColor(*colors, "list.inactiveSelectionBackground", &listInactiveSelectionBackground);
        applyColor(*colors, "list.activeSelectionForeground", &listActiveSelectionForeground);
        applyColor(*colors, "scmGraph.foreground1", &graphLane1);
        applyColor(*colors, "scmGraph.foreground2", &graphLane2);
        applyColor(*colors, "scmGraph.foreground3", &graphLane3);
        applyColor(*colors, "scmGraph.foreground4", &graphLane4);
        applyColor(*colors, "scmGraph.foreground5", &graphLane5);
        applyColor(*colors, "scmGraph.historyItemRefColor", &graphCurrentRef);
        applyColor(*colors, "scmGraph.historyItemRemoteRefColor", &graphRemoteRef);
        applyColor(*colors, "scmGraph.historyItemBaseRefColor", &graphBaseRef);
        applyColor(*colors, "editorLineNumber.foreground", &lineNumberForeground);
        applyColor(*colors, "editorLineNumber.activeForeground", &lineNumberActiveForeground);
        applyColor(*colors, "editor.selectionBackground", &selectionBackground);
        applyColor(*colors, "editor.findMatchHighlightBackground", &searchMatchHighlight);
        const bool searchEditorFindMatchSet =
            applyColor(*colors, "searchEditor.findMatchBackground", &searchEditorFindMatch);
        applyColor(*colors, "searchEditor.findMatchBorder", &searchEditorFindMatchBorder);
        if (!searchEditorFindMatchSet) {
            searchEditorFindMatch = searchMatchHighlight;
            searchEditorFindMatch.a =
                static_cast<unsigned char>(searchEditorFindMatch.a * 0.66 + 0.5);
        }
        applyColor(*colors, "editor.lineHighlightBackground", &currentLineBackground);
        applyColor(*colors, "editorIndentGuide.background1", &indentGuide);
        applyColor(*colors, "editorWidget.background", &widgetBackground);
        applyColor(*colors, "widget.border", &widgetBorder);
        applyColor(*colors, "editorLink.activeForeground", &editorLinkActiveForeground);
        applyColor(*colors, "editorSuggestWidget.background", &suggestBackground);
        applyColor(*colors, "editorSuggestWidget.border", &suggestBorder);
        applyColor(*colors, "editorSuggestWidget.foreground", &suggestForeground);
        applyColor(*colors, "editorSuggestWidget.selectedBackground", &suggestSelectedBackground);
        applyColor(*colors, "editorSuggestWidget.selectedForeground", &suggestSelectedForeground);
        applyColor(*colors, "editorSuggestWidget.selectedIconForeground",
                   &suggestSelectedIconForeground);
        applyColor(*colors, "editorSuggestWidget.highlightForeground", &suggestHighlight);
        applyColor(*colors, "editorSuggestWidget.focusHighlightForeground", &suggestFocusHighlight);
        applyColor(*colors, "list.focusOutline", &listFocusOutline);
        applyColor(*colors, "symbolIcon.methodForeground", &symbolMethodForeground);
        applyColor(*colors, "symbolIcon.fieldForeground", &symbolFieldForeground);
        applyColor(*colors, "symbolIcon.classForeground", &symbolClassForeground);
        applyColor(*colors, "editor.selectionHighlightBackground", &selectionHighlightBackground);
        // Same folded-range/bracket keys as the VS Code theme path, so a
        // tokens.json may carry them too.
        applyColor(*colors, "editor.foldBackground", &foldBackground);
        if (applyColor(*colors, "editorBracketHighlight.foreground1", &bracketForeground1) ||
            applyColor(*colors, "editorBracketHighlight.foreground2", &bracketForeground2) ||
            applyColor(*colors, "editorBracketHighlight.foreground3", &bracketForeground3) ||
            applyColor(*colors, "editorBracketHighlight.foreground4", &bracketForeground4) ||
            applyColor(*colors, "editorBracketHighlight.foreground5", &bracketForeground5) ||
            applyColor(*colors, "editorBracketHighlight.foreground6", &bracketForeground6)) {
            bracketColorsFromTheme = true;
        }
        applyColor(*colors, "editor.wordHighlightBackground", &wordHighlightBackground);
        applyColor(*colors, "editor.wordHighlightStrongBackground", &wordHighlightStrongBackground);
        applyColor(*colors, "editor.linkedEditingBackground", &linkedEditingBackground);
        applyColor(*colors, "contrastBorder", &contrastBorder);
        applyColor(*colors, "contrastActiveBorder", &contrastActiveBorder);
        applyColor(*colors, "scrollbarSlider.background", &scrollbarSlider);
        applyColor(*colors, "scrollbarSlider.hoverBackground", &scrollbarSliderHover);
        applyColor(*colors, "scrollbarSlider.activeBackground", &scrollbarSliderActive);
        applyColor(*colors, "input.background", &inputBackground);
        applyColor(*colors, "input.foreground", &inputForeground);
        applyColor(*colors, "input.placeholderForeground", &inputPlaceholderForeground);
        applyColor(*colors, "input.border", &inputBorder);
        applyColor(*colors, "chat.requestBorder", &chatRequestBorder);
        applyColor(*colors, "chat.requestBackground", &chatRequestBackground);
        applyColor(*colors, "chat.requestBubbleBackground", &chatRequestBubbleBackground);
        applyColor(*colors, "chat.requestBubbleHoverBackground", &chatRequestBubbleHover);
        applyColor(*colors, "chat.requestCodeBorder", &chatRequestCodeBorder);
        applyColor(*colors, "chat.avatarBackground", &chatAvatarBackground);
        applyColor(*colors, "chat.avatarForeground", &chatAvatarForeground);
        applyColor(*colors, "textLink.foreground", &textLinkForeground);
        applyColor(*colors, "textPreformat.foreground", &textPreformatForeground);
        applyColor(*colors, "textPreformat.background", &textPreformatBackground);
        applyColor(*colors, "icon.foreground", &iconForeground);
        applyColor(*colors, "button.background", &buttonBackground);
        applyColor(*colors, "button.foreground", &buttonForeground);
        applyColor(*colors, "button.hoverBackground", &buttonHoverBackground);
        applyColor(*colors, "button.secondaryBackground", &buttonSecondaryBackground);
        applyColor(*colors, "button.secondaryForeground", &buttonSecondaryForeground);
        applyColor(*colors, "button.secondaryHoverBackground", &buttonSecondaryHoverBackground);
        applyColor(*colors, "widget.shadow", &widgetShadow);
        if (!applyColor(*colors, "dialog.background", &dialogBackground)) {
            dialogBackground = widgetBackground;
        }
        if (!applyColor(*colors, "dialog.foreground", &dialogForeground)) {
            applyColor(*colors, "editorWidget.foreground", &dialogForeground);
        }
        if (!applyColor(*colors, "dialog.border", &dialogBorder)) {
            dialogBorder = widgetBorder;
        }
        applyColor(*colors, "notifications.background", &notificationBackground);
        applyColor(*colors, "notifications.foreground", &notificationForeground);
        applyColor(*colors, "notifications.border", &notificationBorder);
        applyColor(*colors, "notificationToast.border", &notificationBorder);
        applyColor(*colors, "notificationLink.foreground", &notificationLink);
        applyColor(*colors, "notificationsErrorIcon.foreground", &notificationErrorIcon);
        applyColor(*colors, "notificationsWarningIcon.foreground", &notificationWarningIcon);
        applyColor(*colors, "notificationsInfoIcon.foreground", &notificationInfoIcon);
        applyColor(*colors, "minimap.background", &minimapBackground);
        applyColor(*colors, "minimap.selectionHighlight", &minimapSelection);
        applyColor(*colors, "minimap.findMatchHighlight", &minimapFindMatch);
        applyColor(*colors, "minimapSlider.background", &minimapSliderBackground);
        applyColor(*colors, "minimapSlider.hoverBackground", &minimapSliderHover);
        applyColor(*colors, "minimapSlider.activeBackground", &minimapSliderActive);
        applyColor(*colors, "scrollbar.shadow", &scrollbarShadow);
        applyColor(*colors, "sideBarTitle.foreground", &sideBarTitleForeground);
        applyColor(*colors, "inputOption.activeBackground", &inputOptionActiveBackground);
        applyColor(*colors, "inputOption.activeBorder", &inputOptionActiveBorder);
        applyColor(*colors, "inputOption.activeForeground", &inputOptionActiveForeground);
        applyColor(*colors, "inputOption.hoverBackground", &inputOptionHoverBackground);
        applyColor(*colors, "checkbox.background", &checkboxBackground);
        applyColor(*colors, "checkbox.foreground", &checkboxForeground);
        applyColor(*colors, "checkbox.border", &checkboxBorder);
        if (!applyColor(*colors, "panelTitleBadge.background", &panelTitleBadgeBackground)) {
            panelTitleBadgeBackground = activityBarBadgeBackground;
        }
        if (!applyColor(*colors, "panelTitleBadge.foreground", &panelTitleBadgeForeground)) {
            panelTitleBadgeForeground = activityBarBadgeForeground;
        }
    }
    return true;
}

bool Theme::loadTokensFromFile(const std::string &path, std::string *error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (error) *error = "cannot open " + path;
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return loadTokens(buffer.str(), error);
}

}  // namespace nc
