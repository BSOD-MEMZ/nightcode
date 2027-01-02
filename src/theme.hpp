// NightCode - theme model: loads a VS Code color theme (JSON) and maps its
// `colors` / `tokenColors` entries onto tokens NightCode understands.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nc {

struct Rgba {
    uint8_t r = 0, g = 0, b = 0, a = 255;

    // Scintilla wants COLORREF: 0x00BBGGRR
    uint32_t colorref() const {
        return (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(g) << 8) | r;
    }
};

// One syntax role. Kept independent of both VS Code scopes and Scintilla style
// ids so the mapping can be swapped without touching the rest of the app.
enum class TokenRole {
    Default,
    Comment,
    DocComment,
    Keyword,
    KeywordControl,
    KeywordType,
    String,
    Number,
    Operator,
    Preprocessor,
    Identifier,
    Function,
    Class,
    Constant,
    Variable,
    Parameter,
    Escape,
    Count
};

struct TokenStyle {
    Rgba foreground{};
    Rgba background{};
    bool italic = false;
    bool bold = false;
    bool underline = false;
};

struct Theme {
    std::string name = "Default";

    // UI surfaces
    Rgba editorBackground{30, 30, 30, 255};
    Rgba editorForeground{212, 212, 212, 255};
    Rgba foreground{204, 204, 204, 255};              // workbench `foreground`
    Rgba sideBarBackground{37, 37, 38, 255};
    Rgba activityBarBackground{51, 51, 51, 255};
    Rgba activityBarForeground{255, 255, 255, 255};         // activityBar.foreground
    Rgba activityBarInactiveForeground{255, 255, 255, 102}; // activityBar.inactiveForeground
    Rgba activityBarActiveBorder{255, 255, 255, 255};       // activityBar.activeBorder
    Rgba activityBarBadgeBackground{0, 122, 204, 255};  // activityBarBadge.background #007ACC
    Rgba activityBarBadgeForeground{255, 255, 255, 255}; // activityBarBadge.foreground
    Rgba statusBarBackground{0, 122, 204, 255};
    Rgba statusBarForeground{255, 255, 255, 255};
    Rgba tabActiveBackground{30, 30, 30, 255};
    Rgba tabInactiveBackground{45, 45, 45, 255};
    Rgba tabActiveForeground{255, 255, 255, 255};
    Rgba tabInactiveForeground{151, 151, 151, 255};
    Rgba tabHoverBackground{42, 45, 46, 255};
    Rgba tabActiveBorderTop{0, 122, 204, 255};   // tab.activeBorderTop #007ACC
    Rgba tabBorder{37, 37, 38, 255};             // tab.border
    Rgba tabDirtyBorderTop{0, 120, 212, 255};    // tab.dirtyBorderTop, falls back to #0078D4
    // tab.dragAndDropBorder = tab.activeForeground (workbench/common/theme.ts:159-164).
    Rgba tabDragAndDropBorder{255, 255, 255, 255};
    // Title bar (1.104.0 titlebarpart.css). The command centre is
    // commandCenter.background = white@5 % over the title bar, its border 20 %
    // of titleBar.activeForeground (workbench/common/theme.ts COMMAND_CENTER_*).
    Rgba titleBarActiveForeground{204, 204, 204, 255};
    Rgba titleBarInactiveForeground{157, 157, 157, 255};
    Rgba titleBarBorder{45, 45, 45, 255};        // titleBar.border
    // Breadcrumbs (breadcrumbs.ts / breadcrumbscontrol.css).
    Rgba breadcrumbBackground{30, 30, 30, 255};  // breadcrumb.background = editor.background
    Rgba breadcrumbForeground{204, 204, 204, 255};
    Rgba breadcrumbFocusForeground{227, 227, 227, 255};
    // Status bar item hover / remote colours (statusbarpart.css).
    Rgba statusBarItemHoverBackground{255, 255, 255, 31};  // 12 % white
    Rgba titleBarBackground{60, 60, 60, 255};
    Rgba border{45, 45, 45, 255};
    Rgba focusBorder{0, 127, 212, 255};
    Rgba listHoverBackground{42, 45, 46, 255};
    Rgba listActiveSelectionBackground{4, 57, 94, 255};
    Rgba listInactiveSelectionBackground{55, 55, 61, 255};  // list.inactiveSelectionBackground #37373D
    Rgba listActiveSelectionForeground{255, 255, 255, 255};
    Rgba lineNumberForeground{133, 133, 133, 255};
    Rgba lineNumberActiveForeground{198, 198, 198, 255};
    Rgba selectionBackground{38, 79, 120, 255};
    Rgba selectionForeground{212, 212, 212, 255};  // editor.selectionForeground (high contrast)
    // Occurrence highlighting (editorColors.ts: editorSelectionHighlight /
    // editorWordHighlight). Both are translucent; Scintilla's roundbox indicator
    // takes the alpha separately (SCI_INDICSETALPHA).
    Rgba selectionHighlightBackground{38, 79, 120, 64};  // editor.selectionHighlightBackground #264F7840
    Rgba wordHighlightBackground{87, 87, 87, 184};       // editor.wordHighlightBackground #575757B8
    Rgba wordHighlightStrongBackground{0, 73, 114, 184}; // editor.wordHighlightStrongBackground #004972B8
    // editor.linkedEditingBackground is not in the 1.104 registry file this repo
    // mirrors; selection background at 30 % is the visual the feature needs.
    Rgba linkedEditingBackground{38, 79, 120, 77};
    Rgba currentLineBackground{40, 40, 40, 255};
    Rgba indentGuide{64, 64, 64, 255};
    Rgba widgetBackground{37, 37, 38, 255};
    Rgba widgetBorder{69, 69, 69, 255};
    Rgba descriptionForeground{156, 156, 156, 255};  // VS Code: descriptionForeground
    Rgba editorErrorForeground{241, 76, 76, 255};      // VS Code: editorError.foreground
    Rgba editorWarningForeground{204, 167, 0, 255};    // VS Code: editorWarning.foreground
    // Peek view (VS Code 1.104.0 peekView.ts color defaults). Light themes get
    // the light set in Theme::loadFromVsCodeTheme.
    Rgba peekViewTitleBackground{37, 37, 38, 255};          // #252526
    Rgba peekViewTitleForeground{255, 255, 255, 255};
    Rgba peekViewTitleInfoForeground{204, 204, 204, 179};   // #CCCCCCB3
    Rgba peekViewBorder{55, 148, 255, 255};                 // editorInfo.foreground
    Rgba peekViewResultsBackground{37, 37, 38, 255};        // #252526
    Rgba peekViewResultsLineForeground{187, 187, 187, 255}; // #BBBBBB
    Rgba peekViewResultsFileForeground{255, 255, 255, 255};
    Rgba peekViewResultsSelectionBackground{51, 153, 255, 51}; // #3399FF33
    Rgba peekViewResultsSelectionForeground{255, 255, 255, 255};
    Rgba peekViewEditorBackground{0, 31, 51, 255};          // #001F33
    Rgba peekViewEditorGutterBackground{0, 31, 51, 255};
    Rgba peekViewResultsMatchHighlight{234, 92, 0, 77};     // #EA5C004D
    Rgba peekViewEditorMatchHighlight{255, 143, 0, 153};    // #FF8F0099
    Rgba peekViewEditorMatchHighlightBorder{0, 0, 0, 0};    // dark default: none
    bool light = false;                                      // theme type "light"
    // Diff editor. The line colours are the defaults from
    // src/vs/platform/theme/common/colors/editorColors.ts (defaultInsertColor
    // RGBA(155,185,85,.2) and defaultRemoveColor RGBA(255,0,0,.2)); the text
    // colours are the registered dark values #9ccc2c33 / #ff000033. All four are
    // translucent in VS Code, so anything that draws them must blend them over the
    // editor background first.
    Rgba diffInsertedLineBackground{155, 185, 85, 51};
    Rgba diffRemovedLineBackground{255, 0, 0, 51};
    Rgba diffInsertedTextBackground{156, 204, 44, 51};
    Rgba diffRemovedTextBackground{255, 0, 0, 51};
    Rgba editorInfoForeground{55, 148, 255, 255};      // VS Code: editorInfo.foreground
    Rgba scrollbarSlider{121, 121, 121, 102};
    Rgba scrollbarSliderHover{121, 121, 121, 170};
    // Held while the slider is being dragged (scrollbarSlider.activeBackground).
    Rgba scrollbarSliderActive{191, 191, 191, 102};
    Rgba badgeBackground{77, 77, 77, 255};          // badge.background #4D4D4D (miscColors.ts:25)
    Rgba badgeForeground{255, 255, 255, 255};
    // Indeterminate progress bar bit (view-container loading). progressbar.ts:79
    // falls back to #0E70C0 when no themed progressBarBackground is supplied.
    Rgba progressBarBackground{14, 112, 192, 255};   // progressbar.ts:79 #0E70C0

    // Bottom panel and integrated terminal (VS Code 1.104.0 defaults).
    Rgba panelBackground{30, 30, 30, 255};              // panel.background = editor.background
    Rgba panelBorder{45, 45, 45, 255};                  // panel.border
    Rgba panelTitleActiveForeground{231, 231, 231, 255};   // panelTitle.activeForeground
    Rgba panelTitleInactiveForeground{138, 138, 138, 255}; // transparent(activeForeground, .6)
    Rgba panelTitleActiveBorder{231, 231, 231, 255};    // panelTitle.activeBorder
    Rgba terminalForeground{204, 204, 204, 255};        // terminal.foreground (dark)
    Rgba terminalSelectionBackground{38, 79, 120, 255}; // terminal.selectionBackground
    Rgba terminalTabActiveBorder{0, 127, 212, 255};     // terminal.tab.activeBorder
    Rgba findMatchBackground{81, 92, 106, 255};         // terminal.findMatchBackground
    Rgba findMatchHighlight{234, 92, 0, 68};            // terminal.findMatchHighlightBackground
    Rgba inputBackground{60, 60, 60, 255};              // input.background
    Rgba inputForeground{204, 204, 204, 255};           // input.foreground
    Rgba inputPlaceholderForeground{204, 204, 204, 128};  // transparent(foreground, .5) (inputColors.ts:48)
    Rgba toolbarHoverBackground{90, 93, 94, 80};        // toolbar.hoverBackground
    Rgba disabledForeground{204, 204, 204, 128};
    Rgba menuSelectionBackground{0, 120, 212, 255};     // menu.selectionBackground
    Rgba menuSelectionForeground{255, 255, 255, 255};   // menu.selectionForeground
    Rgba menuSeparatorBackground{69, 69, 69, 255};      // menu.separatorBackground

    // Chat / Copilot (VS Code 1.104.0 chatColors.ts and the default dark theme).
    Rgba chatRequestBorder{255, 255, 255, 26};           // chat.requestBorder (10%)
    Rgba chatRequestBackground{30, 30, 30, 158};         // chat.requestBackground = editor.background @ .62
    Rgba chatRequestBubbleBackground{38, 79, 120, 77};   // chat.requestBubbleBackground = selection @ .3
    Rgba chatRequestBubbleHover{38, 79, 120, 255};       // chat.requestBubbleHoverBackground
    Rgba chatRequestCodeBorder{0, 73, 114, 184};         // chat.requestCodeBorder #004972B8
    Rgba chatAvatarBackground{31, 31, 31, 255};          // chat.avatarBackground
    Rgba chatAvatarForeground{204, 204, 204, 255};       // chat.avatarForeground = foreground
    Rgba chatSlashCommandBackground{38, 71, 120, 102};   // chat.slashCommandBackground #26477866
    Rgba chatSlashCommandForeground{133, 182, 255, 255}; // chat.slashCommandForeground #85B6FF
    Rgba textLinkForeground{55, 148, 255, 255};          // textLink.foreground #3794FF (baseColors.ts:56)
    Rgba textLinkActiveForeground{55, 148, 255, 255};    // textLink.activeForeground
    Rgba editorLinkActiveForeground{78, 148, 206, 255};  // editorLink.activeForeground #4E94CE (editorColors.ts:130)
    // Editor suggest widget (suggestWidget.ts registerColor block + the registry
    // defaults it points at). background/border alias editorWidget.*.
    Rgba suggestBackground{37, 37, 38, 255};             // editorSuggestWidget.background
    Rgba suggestBorder{69, 69, 69, 255};                 // editorSuggestWidget.border
    Rgba suggestForeground{212, 212, 212, 255};          // editorSuggestWidget.foreground
    Rgba suggestSelectedBackground{4, 57, 94, 255};      // quickInputList.focusBackground = list.activeSelectionBackground
    Rgba suggestSelectedForeground{255, 255, 255, 255};  // quickInputList.focusForeground
    Rgba suggestSelectedIconForeground{0, 0, 0, 0};      // quickInputList.focusIconForeground (unset -> keep kind colour)
    Rgba suggestHighlight{42, 170, 255, 255};            // list.highlightForeground #2AAAFF
    Rgba suggestFocusHighlight{42, 170, 255, 255};       // list.focusHighlightForeground
    Rgba listFocusOutline{0, 0, 0, 0};                   // list.focusOutline (high contrast draws the focused row as an outline)
    // symbolIcon.*: the kind colours the suggest widget uses (symbolIcons.ts).
    Rgba symbolMethodForeground{177, 128, 215, 255};     // #B180D7 method/function/constructor
    Rgba symbolFieldForeground{117, 190, 255, 255};      // #75BEFF field/variable/interface/enumMember
    Rgba symbolClassForeground{238, 157, 40, 255};       // #EE9D28 class/enum/event
    // High contrast (`type: "hc"`): contrastBorder is the extra 1 px outline every
    // widget gains, and the suggest border doubles to 2 px (suggest.css:33-38).
    Rgba contrastBorder{0, 0, 0, 0};                     // contrastBorder (hcDark #6FC3DF)
    Rgba contrastActiveBorder{0, 0, 0, 0};               // contrastActiveBorder (hcDark = focusBorder)
    bool highContrast = false;
    Rgba textPreformatForeground{215, 186, 125, 255};    // textPreformat.foreground #D7BA7D
    Rgba textPreformatBackground{0, 0, 0, 0};            // textPreformat.background (transparent)
    Rgba inputBorder{60, 60, 60, 0};                     // input.border (none until focused)
    Rgba iconForeground{204, 204, 204, 255};             // icon.foreground
    Rgba buttonBackground{14, 99, 156, 255};             // button.background #0E639C (inputColors.ts:113)
    Rgba buttonForeground{255, 255, 255, 255};           // button.foreground
    Rgba buttonHoverBackground{2, 102, 177, 255};        // button.hoverBackground
    Rgba buttonSecondaryBackground{58, 61, 65, 255};     // button.secondaryBackground
    Rgba buttonSecondaryForeground{204, 204, 204, 255};  // button.secondaryForeground
    Rgba buttonSecondaryHoverBackground{69, 73, 78, 255};
    Rgba widgetShadow{0, 0, 0, 92};                      // widget.shadow dark default
    // Modal dialog + notification toast (VS Code 1.104.0 default dark theme:
    // dialog.* falls back to editorWidget.*, notificationToast.border to widget.border).
    Rgba dialogBackground{37, 37, 38, 255};              // editorWidget.background #252526
    Rgba dialogForeground{204, 204, 204, 255};           // editorWidget.foreground #CCCCCC
    Rgba dialogBorder{69, 69, 69, 255};                  // widget.border #454545
    Rgba notificationBackground{37, 37, 38, 255};        // notifications.background #252526
    Rgba notificationForeground{204, 204, 204, 255};     // notifications.foreground #CCCCCC
    Rgba notificationBorder{69, 69, 69, 255};            // notificationToast.border #454545
    Rgba notificationLink{77, 170, 252, 255};            // notificationLink.foreground #3794FF
    Rgba notificationErrorIcon{241, 76, 76, 255};        // notificationsErrorIcon.foreground #F14C4C
    Rgba notificationWarningIcon{204, 167, 0, 255};      // notificationsWarningIcon.foreground #CCA700
    Rgba notificationInfoIcon{55, 148, 255, 255};        // notificationsInfoIcon.foreground #3794FF
    // Editor minimap (minimapColors.ts + scrollbarSlider.background @ 0.5).
    Rgba minimapBackground{30, 30, 30, 255};             // minimap.background -> editor.background
    Rgba minimapSelection{38, 79, 120, 255};             // minimap.selectionHighlight #264F78
    Rgba minimapFindMatch{209, 134, 22, 255};            // minimap.findMatchHighlight #D18616
    Rgba minimapSliderBackground{121, 121, 121, 51};     // transparent(scrollbarSlider.background, .5)
    Rgba minimapSliderHover{121, 121, 121, 85};          // transparent(scrollbarSlider.hoverBackground, .5)
    Rgba minimapSliderActive{191, 191, 191, 51};         // transparent(scrollbarSlider.activeBackground, .5)
    Rgba scrollbarShadow{0, 0, 0, 255};                  // scrollbar.shadow (dark default #000000)
    Rgba sideBarTitleForeground{187, 187, 187, 255};     // sideBarTitle.foreground
    Rgba inputOptionActiveBackground{0, 127, 212, 102};  // transparent(focusBorder, .4) = #007FD466 (inputColors.ts:40)
    // Search result rows (1.148.0 searchview.css:165, :369, :380).
    Rgba searchResultsInfoForeground{204, 204, 204, 166};  // transparent(foreground, .65) (searchColors.ts:16)
    Rgba searchMatchHighlight{234, 92, 0, 85};             // editor.findMatchHighlightBackground #EA5C0055
    // Search Editor decorations (searchColors.ts). The dark/light defaults are
    // transparent(editor.findMatchHighlightBackground, .66); high contrast
    // uses the editor match highlight directly plus its active border.
    Rgba searchEditorFindMatch{234, 92, 0, 56};            // #EA5C0038
    Rgba searchEditorFindMatchBorder{0, 0, 0, 0};          // editor.findMatchHighlightBorder (dark default: none)
    Rgba searchReplaceMatch{156, 204, 44, 51};             // diffEditor.insertedTextBackground #9CCC2C33
    Rgba inputOptionActiveBorder{0, 122, 204, 255};      // inputOption.activeBorder #007ACC (inputColors.ts:32)
    Rgba inputOptionActiveForeground{255, 255, 255, 255};// inputOption.activeForeground
    Rgba inputOptionHoverBackground{90, 93, 94, 128};    // inputOption.hoverBackground #5A5D5E80 (inputColors.ts:47)
    // Panel title badge (1.104 paneCompositePart.css:194-206) falls back to the
    // activity bar badge colours; checkbox follows selectBackground/Foreground/Border
    // (inputColors.ts:83-91, Dark+ #3C3C3C / #F0F0F0 / #6B6B6B).
    Rgba panelTitleBadgeBackground{0, 122, 204, 255};    // panelTitleBadge.background
    Rgba panelTitleBadgeForeground{255, 255, 255, 255};  // panelTitleBadge.foreground
    Rgba checkboxBackground{60, 60, 60, 255};            // checkbox.background #3C3C3C
    Rgba checkboxForeground{240, 240, 240, 255};         // checkbox.foreground #F0F0F0
    Rgba checkboxBorder{107, 107, 107, 255};             // checkbox.border #6B6B6B
    // Git graph lanes (charts.* in VS Code: src/vs/platform/theme/common/colors/
    // chartsColors.ts). red/blue/yellow alias editorError/Info/Warning.foreground,
    // orange is minimap.findMatch, green and purple are their own dark values.
    Rgba chartRed{241, 76, 76, 255};      // charts.red = editorError.foreground #F14C4C
    Rgba chartBlue{55, 148, 255, 255};    // charts.blue = editorInfo.foreground #3794FF
    Rgba chartYellow{204, 167, 0, 255};   // charts.yellow = editorWarning.foreground #CCA700
    Rgba chartOrange{209, 134, 22, 255};  // charts.orange = minimap.findMatch #D18616
    Rgba chartGreen{137, 209, 133, 255};  // charts.green #89D185
    Rgba chartPurple{177, 128, 215, 255}; // charts.purple #B180D7
    Rgba chartsLines{204, 204, 204, 128}; // charts.lines = foreground @ 0.5

    // Folding / bracket-pair colourization (editorColorRegistry.ts).
    // foldBackground default is transparent(editor.selectionBackground, 0.3) in
    // VS Code for both modes, so 0 alpha here means "derive from the theme's
    // selection background" (see foldedHeaderBackground in main.cpp).
    Rgba foldBackground{0, 0, 0, 0};      // editor.foldBackground
    // editorBracketHighlight.foreground1..6 dark defaults. 4..6 default to
    // transparent in VS Code (editorColorRegistry.ts:79-81) and the colourizer
    // falls back to 1..3, so 0 alpha means "fall back" here too. Light themes
    // get the light defaults (#0431FA/#319331/#7B3814) until the theme file
    // defines the keys (bracketColorsFromTheme).
    Rgba bracketForeground1{255, 215, 0, 255};   // #FFD700
    Rgba bracketForeground2{218, 112, 214, 255}; // #DA70D6
    Rgba bracketForeground3{23, 159, 255, 255};  // #179FFF
    Rgba bracketForeground4{0, 0, 0, 0};
    Rgba bracketForeground5{0, 0, 0, 0};
    Rgba bracketForeground6{0, 0, 0, 0};
    bool bracketColorsFromTheme = false;

    // Source Control Graph (src/vs/workbench/contrib/scm/browser/scmHistory.ts).
    // The lane palette is scmGraph.foreground1..5, NOT charts.*; the reference
    // colours come from the Git extension's current/remote/base refs.
    Rgba graphLane1{255, 176, 0, 255};      // scmGraph.foreground1 #FFB000
    Rgba graphLane2{220, 38, 127, 255};     // scmGraph.foreground2 #DC267F
    Rgba graphLane3{153, 79, 0, 255};       // scmGraph.foreground3 #994F00
    Rgba graphLane4{64, 176, 166, 255};     // scmGraph.foreground4 #40B0A6
    Rgba graphLane5{182, 109, 255, 255};    // scmGraph.foreground5 #B66DFF
    Rgba graphCurrentRef{55, 148, 255, 255};  // scmGraph.historyItemRefColor = charts.blue
    Rgba graphRemoteRef{177, 128, 215, 255};  // scmGraph.historyItemRemoteRefColor = charts.purple
    Rgba graphBaseRef{234, 92, 0, 255};       // scmGraph.historyItemBaseRefColor #EA5C00
    // gitDecoration.* (the SCM status letters), dark defaults from
    // extensions/git/package.json:4161-4258.
    Rgba gitAdded{129, 184, 139, 255};        // #81b88b
    Rgba gitModified{226, 192, 141, 255};     // #E2C08D
    Rgba gitDeleted{199, 78, 57, 255};        // #c74e39
    Rgba gitRenamed{115, 201, 145, 255};      // #73C991
    Rgba gitUntracked{115, 201, 145, 255};    // #73C991
    Rgba gitIgnored{140, 140, 140, 255};      // #8C8C8C
    Rgba gitConflicting{228, 103, 107, 255};  // #e4676b
    Rgba gitSubmodule{141, 185, 226, 255};    // #8db9e2

    // Typography
    // fontStack.* from tokens.json: VS Code applies these arrays as CSS
    // font-family lists and lets the browser walk them. GDI picks one face, so
    // loadTokensFromFile() resolves the list to the face named in `uiFont` /
    // `editorFont` (locale index for ui, first installed family for editor).
    std::vector<std::string> uiFontStack = {"Segoe UI", "Microsoft YaHei UI"};
    std::vector<std::string> editorFontStack = {"Consolas", "Courier New", "monospace"};
    std::string uiFont = "Segoe UI";
    std::string editorFont = "Consolas";
    int editorFontSizePx = 14;
    int uiFontSizePx = 13;
    int statusBarFontSizePx = 12;

    // Layout metrics (logical px at 96 dpi)
    int activityBarWidth = 48;
    int statusBarHeight = 22;
    int tabHeight = 35;
    int titleBarHeight = 35;
    int sideBarWidth = 300;
    int outlineHeight = 200;         // initial Outline view height (inferred SplitView share)
    int timelineHeight = 200;        // initial Timeline view height (inferred SplitView share)
    // Multi-diff editor file list (multiDiffEditorWithFileListWidget.ts:34-36).
    int multiDiffFileListWidth = 260;
    int multiDiffFileListMinWidth = 160;
    int multiDiffMinEditorWidth = 400;
    int multiDiffFileListPadding = 8;  // multiDiffEditorWithFileList.css:20 spacing-size80
    // Timeline empty-message position (timelinePane.css:12).
    int timelineMessagePaddingTop = 10;
    int timelineMessagePaddingX = 22;
    int spacingUnit = 4;
    int chatWidth = 300;             // secondary sidebar default
    int chatHeaderHeight = 35;       // part.css .part > .title
    // Chat metrics, all read from VS Code 1.104.0's chat CSS / TS.
    int chatMessagePaddingX = 16;    // chat.css:4497
    int chatMessagePaddingY = 6;     // chat.css:4497 (spacing.size60)
    int chatFirstItemPaddingTop = 19;  // chat.css:2368-2370 (kept from 1.104)
    int chatBubbleRadius = 6;        // 1.148 cornerRadius.medium
    int chatBubblePaddingX = 12;     // chat.css:4529
    int chatBubblePaddingY = 8;      // chat.css:4529
    int chatBubbleMaxPercent = 90;   // chat.css:2194
    int chatBodyFontSize = 13;       // chatLayoutService.ts _fontSizeDefault
    int chatBodyLineHeight = 20;     // chat.css:425 line-height 1.5em
    int chatSmallFontSize = 11;      // body-xs = 11
    int chatCodeFontSize = 12;       // body-s = 12 (inline code)
    int chatHeading1Size = 20;       // body-xxl
    int chatHeading2Size = 16;       // body-xl
    int chatHeading3Size = 14;       // body-l
    int chatInputMarginX = 24;       // 1.148 chatInputPart.ts:6265
    int chatInputPaddingTop = 4;     // chat.css:1342
    int chatInputPaddingBottom = 12; // chat.css:1342
    int chatInputRadius = 8;         // 1.148 cornerRadius.large
    int chatInputPadding = 6;        // chat.css:733
    int chatInputEditorPadY = 12;    // 1.148 chatInputPart.ts:215
    int chatInputLineHeight = 20;    // chatInputPart.ts:1126
    int chatAttachmentHeight = 18;   // chat.css:1362
    int chatActionSize = 22;         // actionbar.css:48-53
    int chatFooterHeight = 22;       // chat.css:208
    int chatFooterPaddingTop = 6;    // chat.css:207
    int chatCodeBlockRadius = 6;     // 1.148 codeBlockPart.css:81
    int chatCodeBlockPadding = 8;    // inferred: Monaco content padding
    int chatCodeBlockToolbarHeight = 26;  // codeBlockPart.css:20
    int chatCodeBlockToolbarTop = 15;     // codeBlockPart.css:19 (top: -15px)
    int chatScrollDownSize = 27;     // chat.css:2114
    int chatScrollbarWidth = 10;     // workbench list scrollbar
    int chatWelcomeIconSize = 40;    // chatViewWelcome.css:92
    int chatWelcomeIconMargin = 24;  // 1.148 chatViewWelcome.css:98
    int chatWelcomeTitleSize = 13;   // 1.148 chatViewWelcome.css:108
    int chatWelcomeMessageSize = 12; // 1.148 chatViewWelcome.css:119
    int chatWelcomeMessageWidth = 280;  // 1.148 chatViewWelcome.css:116
    int chatInputMinHeight = 80;     // inferred: one-line editor + toolbar
    int chatInputMaxHeight = 220;    // inferred: composer growth cap
    int chatBubbleMinWidth = 40;     // inferred: minimum fit-content request bubble
    int chatCodeBubbleMinWidth = 180;  // inferred: room for a code block inside a request
    // Inline chat (inlineChat.css / inlineChatZoneWidget.ts).
    int inlineChatTopPadding = 3;    // inlineChat.css:13
    int inlineChatHeightPercent = 42;  // inlineChatZoneWidget.ts:173 (editorHeight * 0.42)
    int inlineChatMaxHeight = 420;   // inferred: practical cap on a tall editor
    int inlineChatStatusHeight = 26; // inferred: 18 px label + 8 px padding
    // Markdown preview (extensions/markdown-language-features/media/markdown.css)
    int markdownPreviewFontSize = 14;   // markdown.css:8
    int markdownPreviewLineHeight = 22; // markdown.css:10
    int markdownPreviewPaddingX = 26;   // markdown.css:9
    int markdownPreviewPaddingTop = 14; // markdown.css:15 (body padding-top: 1em)
    int tabPaddingLeft = 10;   // VS Code: .tab { padding-left: 10px }
    int sectionFontSizePx = 11; // VS Code: .title-label h2 { font-size: 11px }
    int scrollbarWidth = 14;    // VS Code: verticalScrollbarSize
    int scrollbarHorizontalSize = 12;  // VS Code: horizontalScrollbarSize
    int listScrollbarWidth = 10;       // VS Code: workbench list scrollbar
    int activityBarActionSize = 48;  // VS Code: .action-label { width/height: 48px }
    int activityBarIconSize = 24;    // VS Code: .action-label.codicon { font-size: 24px }
    int paneHeaderHeight = 22;       // VS Code: .pane-header { height: 22px }
    int partTitlePaddingX = 8;       // VS Code: .part > .title { padding: 0 8px }
    int partTitleLabelPadX = 12;     // VS Code: .title-label { padding-left: 12px }
    int listRowHeight = 22;          // VS Code: explorer row height
    // Touch input. VS Code's own gesture recogniser (src/vs/base/browser/touch.ts)
    // is the only source for the two thresholds; the pinch step is inferred.
    int touchHoldDelay = 700;        // touch.ts:73 HOLD_DELAY
    int touchTapSlop = 30;           // touch.ts:194-203 (< 30 px on both axes)
    int touchTapCountWindow = 400;   // touch.ts:84 CLEAR_TAP_COUNT_TIME
    int touchPinchStepPercent = 20;  // inferred: pinch spread per zoom step
    int treeIndent = 8;              // abstractTree.ts:353 TreeRenderer.DefaultIndent
    int listTwistySize = 16;         // tree.css:50 .monaco-tl-twistie width
    int listTwistyPadRight = 6;      // tree.css:48 .monaco-tl-twistie padding-right
    int listTwistyInset = 3;         // tree.css:54 transform: translateX(3px)
    int listIconSize = 16;           // iconlabel.css:21-22 ::before 16x16
    int listIconGap = 6;             // iconlabel.css:20 ::before padding-right: 6px
    // Suggest widget (suggest.css + suggestWidget.ts getLayoutInfo). The row
    // height is the editor line height (itemHeight = suggestLineHeight ||
    // fontInfo.lineHeight), so it is not a token of its own.
    int suggestWidth = 430;          // suggestWidget.ts:748 defaultSize width
    int suggestMaxRows = 12;         // suggestWidget.ts:748 defaultSize height / itemHeight
    int suggestIconSize = 16;        // suggest.css:298-305 .icon height/width
    int suggestIconGap = 4;          // suggest.css:321-325 .suggest-icon margin-right
    int suggestPaddingLeft = 2;      // suggest.css:205-210 .contents padding-left
    int suggestPaddingRight = 10;    // suggest.css:172 .monaco-list-row padding-right
    int suggestDetailGap = 15;       // suggest.css:390-394 .details-label margin-left: 1.1em
    int suggestDetailFontPercent = 85;  // suggest.css:390-394 font-size: 85%
    int suggestBorderWidth = 1;      // suggest.css:24-28 border-width: 1px
    int suggestBorderWidthHighContrast = 2;  // suggest.css:33-38
    int listDescriptionGap = 6;      // iconlabel.css:85 margin-left: .5em (5.85 px)
    // Extensions view (extensionsViewlet.css + extension.css + extensionsList.ts).
    // The row height is a TypeScript constant, not CSS: extensionsList.ts:29
    // `EXTENSION_LIST_ELEMENT_HEIGHT = 72`.
    int extensionsHeaderHeight = 41;      // extensionsViewlet.css:26 height: 41px
    int extensionsHeaderPadLeft = 20;     // extensionsViewlet.css:28 padding: 5px 12px 6px 20px
    int extensionsHeaderPadRight = 12;
    int extensionsHeaderPadTop = 5;
    int extensionsHeaderPadBottom = 6;
    int extensionsSearchHeight = 28;      // extensionsViewlet.css:37 height: 28px
    int extensionsSearchPadding = 4;      // extensionsViewlet.css:40 padding: 4px
    int extensionsSearchActionSize = 24;  // extensionsViewlet.css:47-52 (two 24 px actions)
    int extensionsSearchReserve = 90;     // extensionsViewlet.ts:724 (width - 34 - 8 - 24 * 2)
    int extensionsMessageHeight = 26;     // extensionsViewlet.css:128-140 message padding + line
    int extensionsMessagePadRight = 9;    // extensionsViewlet.css:128-140 padding-right: 9px
    int extensionsMessageIconGap = 5;     // extensionsViewlet.css:134-136 .message padding-left: 5px
    int extensionsRowHeight = 72;         // extensionsList.ts:29 EXTENSION_LIST_ELEMENT_HEIGHT
    int extensionsRowPadLeft = 16;        // extension.css:18 padding: 0 0 0 16px
    int extensionsIconSize = 42;          // extensionsWidgets.css:7-9 .extension-icon .icon 42x42
    int extensionsIconGap = 14;           // extensionsWidgets.css:10 padding-right: 14px
    int extensionsHeaderRowHeight = 19;   // extension.css:58 .header-container height: 19px
    int extensionsTextPadRight = 11;      // extension.css:59,151 padding-right: 11px
    int extensionsFooterHeight = 24;      // extension.css:170 .footer height: 24px
    int extensionsFooterPadRight = 7;     // extension.css:169 padding-right: 7px
    int extensionsDescriptionLineHeight = 16;  // inferred: line-height: normal at 13 px
    int extensionsBadgePadRight = 12;     // extensionsViewlet.css:104 count badge margin-right
    // extensionsViewlet.ts:721-722: the viewlet gains .narrow / .mini classes.
    int extensionsNarrowWidth = 250;
    int extensionsMiniWidth = 200;
    int extensionsNarrowIconSize = 24;    // extensionsViewlet.css:166-169 .narrow icon 24px
    int extensionsNarrowIconGap = 8;      // extensionsViewlet.css:169-173 .narrow gap 8px
    int extensionsNarrowIconTop = 10;     // extensionsViewlet.css:161-165 .narrow padding-top 10px
    int extensionsActionHeight = 18;      // inferred: line-height 14 + 2 px vertical inset
    int extensionsActionPadX = 5;         // extensionActions.css:13-16 padding: 0 5px
    int extensionsActionRadius = 2;       // extension.css:271-273 border-radius: 2px
    int extensionsActionGap = 6;          // extension.css:248-251 margin-left: 6px
    int activityBarBadgeSize = 13;        // paneCompositePart.css:238-250 badge.compact
    int activityBarBadgeTop = 17;         // paneCompositePart.css:240-241 top: 17px
    int activityBarBadgeIconSize = 11;    // paneCompositePart.css:259-265 mask-size: 11px
    int progressBarHeight = 2;            // progressbar.css:6-14
    // Count badges (search results): countBadge.css:7-12.
    int countBadgeRadius = 11;       // countBadge.css:8 border-radius: 11px
    int countBadgePaddingX = 5;      // countBadge.css:7 padding: 3px 5px
    int countBadgeMinSize = 18;      // countBadge.css:10-11 min-width/min-height
    int countBadgeLongRadius = 2;    // countBadge.css:20 .long border-radius: 2px
    int countBadgeLongPaddingX = 3;  // countBadge.css:19 .long padding: 2px 3px
    // Panel title badge (1.104 paneCompositePart.css:194-206 .badge-content).
    int panelTitleBadgeRadius = 10;  // :197 border-radius: 10px
    int panelTitleBadgePaddingX = 5; // :196 padding: 3px 5px
    int panelTitleBadgeHeight = 16;  // :200 height: 16px
    // Search view (1.148.0 src/vs/workbench/contrib/search/browser/media/
    // searchview.css:19-170, searchWidget.ts:50).
    int searchWidgetMarginLeft = 2;  // searchview.css:19 margin: 0 12px 0 2px
    int searchWidgetMarginRight = 12;
    int searchWidgetPaddingY = 6;    // searchview.css:20-21 padding 6px 0
    int searchToggleReplaceWidth = 16;  // searchview.css:28 width: 16px
    int searchInputHeight = 26;      // searchview.css:67 + searchWidget.ts:50
    int searchInputPaddingX = 6;     // searchview.css:59 padding: 3px 0 3px 6px
    int searchReplaceMarginTop = 6;  // searchview.css:91 .replace-container
    int searchTextIndent = 18;       // searchview.css:50-53 margin-left: 18px
    int searchDetailsMoreWidth = 25;// searchview.css:126-129 .more
    int searchDetailsMoreHeight = 16;
    int searchDetailsTitleSize = 11;// searchview.css:158 h4 font-size
    int searchDetailsTitlePadTop = 4;   // searchview.css:156 padding: 4px 0 0
    int searchDetailsInputHeight = 25;  // searchview.css:141
    int searchDetailsPadBottom = 4;     // searchview.css:148 .file-types:last-child
    int searchMessagePadX = 22;      // searchview.css:169 .message padding
    int searchMessagePadBottom = 8;
    int searchMessagesOffsetY = 5;   // searchview.css:163 margin-top: -5px (negative)
    int searchBadgeMarginRight = 12; // searchview.css:333 .monaco-count-badge
    int searchActionBarPadRight = 10;// searchview.css:311 padding-right: .8em (10.4)
    int rowActionPadding = 2;        // searchview.css:328 .action-label padding: 2px
    // In-input option toggles (Aa / ab / .* / preserve case / exclude):
    // toggle.css:7-19 + findInput.css:16-20.
    int inputOptionSize = 20;        // toggle.css:11-12 width/height: 20px
    int inputOptionGap = 2;          // toggle.css:7 margin-left: 2px
    int inputOptionInset = 1;        // toggle.css:15 padding: 1px
    int inputOptionRadius = 3;       // toggle.css:13 border-radius: 3px
    int inputOptionTop = 3;          // findInput.css:18 .controls top: 3px
    int inputOptionRight = 2;        // findInput.css:19 .controls right: 2px
    int inputRadius = 4;             // inputBox.css:11 border-radius: 4px
    // Source Control view (1.148.0 scmViewPane.ts, scmInput.ts, scm.css, button.css).
    int scmInputLineHeight = 20;     // scmInput.ts:343-345 round(13 * 1.5)
    int scmInputPaddingY = 2;        // scmInput.ts:286 editor padding top/bottom
    int scmInputLeftPadding = 11;    // scm.css:454-459 .scm-input padding-left
    int scmButtonHeight = 26;        // button.css:6-20 (16 line + 8 padding + 2 border)
    int scmButtonRadius = 4;         // button.css:6-20 border-radius: 4px
    int scmButtonRowHeight = 36;     // scmViewPane.ts:164-165 (28 + 8)
    int scmDropdownWidth = 24;       // button.css:113-120 (16 glyph + 2 * 4 padding)
    int scmStatusBadgeSize = 16;     // scm.css:378-392 min-width/height: 16px
    // Source Control Graph. Sources are scmHistory.ts / scmHistoryViewPane.ts /
    // media/scm.css; the graph uses the same 22 px list row as the explorer.
    int graphSwimlaneWidth = 11;     // scmHistory.ts:15 SWIMLANE_WIDTH
    int graphNodeRadius = 4;         // scmHistory.ts:17 CIRCLE_RADIUS
    int graphNodeStrokeWidth = 2;    // scmHistory.ts:18 CIRCLE_STROKE_WIDTH
    int graphCurveRadius = 5;        // scmHistory.ts:16 SWIMLANE_CURVE_RADIUS
    int graphBadgeRadius = 10;       // scm.css:173 border-radius: 10px
    int graphBadgeHeight = 18;       // scm.css:174 line-height: 18px
    int graphBadgeIconSize = 14;     // scm.css:184 .codicon font-size: 14px
    int graphBadgeIconPadding = 2;   // scm.css:186 padding: 2px
    int graphBadgeDescriptionMaxWidth = 100;  // scm.css:199 max-width: 100px
    int graphBadgeGap = 4;           // scm.css:167 gap: 4px
    int graphBadgeMarginLeft = 4;    // scm.css:166 margin-left: 4px
    int graphContentPaddingRight = 12;       // scm.css:22 padding-right: 12px
    int graphHeaderActionsMarginRight = 8;   // paneview.css:60 margin-right: 8px
    int graphHeaderTitleInset = 20;  // paneview.css:48-50 (16 px twisty + 2 px margins)
    int actionLabelRadius = 6;       // actionbar.css:53 cornerRadius-medium
    // Part-title / pane-header action buttons: 16 px glyph inside 3 px padding
    // (actionbar.css:41-53), 4 px between items (sidebarpart.css:15-17).
    int partTitleActionSize = 22;
    int partTitleActionPadding = 3;
    int tabCloseIconSize = 16;       // VS Code: tab action codicon size
    int scrollbarSliderRadius = 0;   // VS Code: editor slider is a rectangle
    int tabActiveBorderTopWidth = 1; // VS Code: active tab border-top
    int tabMinWidth = 50;            // VS Code: tabSizingFixedMinWidth
    // Default tab sizing is 'fit' (editor.ts:39): a tab is 120 px wide but shrinks
    // to fit its content (.tab.sizing-fit, multieditortabscontrol.css:159).
    int tabFitWidth = 120;           // multieditortabscontrol.css:159
    int tabIconPaddingLeft = 5;      // multieditortabscontrol.css:165 (.has-icon)
    int tabActionsWidth = 28;        // multieditortabscontrol.css:389 .tab > .tab-actions
    int tabPinnedWidth = 38;         // multieditortabscontrol.css:216 (.sticky-compact)
    // Breadcrumbs (1.104.0 breadcrumbscontrol.css).
    int breadcrumbsHeight = 22;      // breadcrumbscontrol.css:20 .breadcrumbs-control
    int breadcrumbsPaddingX = 12;    // breadcrumbscontrol.css:28 padding
    int breadcrumbsIconSize = 16;
    int breadcrumbsSlasherWidth = 16;  // breadcrumbscontrol.css:99 .codicon-split-horizontal
    // Breadcrumbs editor-type dropdown (.breadcrumbs-editor-type). VS Code's
    // breadcrumbs bar carries a right-aligned "Text Editor v / Markdown Preview v"
    // control that switches between the editors that can open the file
    // (breadcrumbs.ts BreadcrumbsConfig.ShowEditorType, default true).
    int breadcrumbsEditorTypeIconSize = 13;    // breadcrumbscontrol.css .codicon
    int breadcrumbsEditorTypePaddingLeft = 8;  // breadcrumbscontrol.css padding: 0 4px 0 8px
    int breadcrumbsEditorTypePaddingRight = 4;
    int statusBarItemPadding = 5;    // VS Code: .statusbar-item a { padding: 0 5px }
    int statusBarFirstItemPadding = 7;
    int statusBarIconSize = 14;      // statusbarpart.css:160 span.codicon { font-size: 14px }
    int menuBarItemPadding = 8;      // menubar item horizontal padding
    int scrollbarMinSliderSize = 20; // VS Code: MINIMUM_SLIDER_SIZE
    int scrollbarTrackPadding = 2;   // thumb inset inside the track
    // tokens.json scrollbar.overlayStyle: "always" is VS Code's overlay thumb
    // (fades out when the pointer leaves and scrolling stops — the current
    // wakeEditorScrollbar behaviour); "visible" keeps the thumb painted at
    // full opacity, like editor.scrollbar.vertical = "visible".
    std::string scrollbarOverlayStyle = "always";
    int activityBarIndicatorWidth = 2;
    int activityBarIndicatorInset = 10;
    int splitSashWidth = 4;
    int panelHeight = 220;
    int panelTitleHeight = 35;        // part.css:32 (.part > .title)
    int panelTabFontSize = 11;        // paneCompositePart.css:80
    int panelTabPaddingX = 10;        // paneCompositePart.css:78-79
    int panelTabIndicatorInset = 10;  // paneCompositePart.css:280-283
    int panelActionSize = 22;         // actionbar.css:48-53 (16px icon + 3px padding)
    int panelActionIconSize = 16;
    int panelActionGap = 4;           // paneCompositePart.css:20-23
    // Width of the chevron segment in the terminal "+" split button. VS Code's
    // dropdown label is a 12 px codicon with -3 px margin; inferred.
    int panelActionDropdownWidth = 12;
    int panelTitlePaddingX = 8;       // part.css:38-41
    int terminalTabListWidth = 120;   // terminalTabsList.ts:62-69 DefaultWidth
    int terminalTabHeight = 22;       // terminalTabsList.ts:62 TabHeight
    int terminalLeftPadding = 20;     // terminal.css ".xterm { padding-left: 20px }"
    int terminalFindWidth = 419;      // terminalFindWidget.ts:26
    int terminalFindButtonSize = 20;  // simpleFindWidget.css:71-102
    int terminalFindCountWidth = 73;  // simpleFindWidget.ts:53
    int quickInputWidth = 600;
    int quickInputTop = 6;              // layout.ts: quickPickTop with the command centre visible
    int quickInputInputHeight = 24;
    int quickInputMaxVisibleRows = 20;  // quickInput.css: 20 * 22px, then 40 % of the container
    int quickInputPadding = 6;
    int menuBarPadding = 4;

    // Modal dialog (base/browser/ui/dialog/dialog.css, VS Code 1.104.0).
    int dialogMinWidth = 500;          // .monaco-dialog-box { min-width: 500px }
    int dialogPadding = 10;            // .monaco-dialog-box { padding: 10px }
    int dialogRadius = 3;              // .monaco-dialog-box { border-radius: 3px }
    int dialogIconSize = 48;           // .dialog-icon { fontSize: 48px }
    int dialogMessageFontSize = 18;    // .dialog-message { font-size: 18px }
        int dialogMessageMinHeight = 48;   // .dialog-message { min-height: 48px }
    int dialogMessageGap = 8;          // .dialog-message { margin-bottom: 8px }
    int dialogMessageRowPaddingX = 10; // .dialog-message-row { padding: 0 10px }
    int dialogTextInset = 24;          // .dialog-message-container { padding-left: 24px }
    int dialogDetailFontSize = 13;     // dialog-message-detail inherits the UI font
        int dialogFooterMarginTop = 20;    // .dialog-footer-row { margin-top: 20px }
    int dialogButtonRowTop = 20;       // .dialog-buttons-row { padding: 20px 10px 10px }
    int dialogButtonRowX = 10;
    int dialogButtonRowBottom = 10;
    int dialogButtonFontSize = 13;
    int dialogButtonPaddingX = 10;     // .monaco-button { padding: 4px 10px }
    int dialogButtonPaddingY = 4;
    int dialogButtonMarginX = 5;
    int dialogButtonMarginY = 4;
    
    // Notification toast (workbench/browser/parts/notifications).
    int toastMaxWidth = 450;           // notificationsToasts.ts MAX_WIDTH
    int toastRight = 3;                // notificationsToasts.css right: 3px
    int toastBottom = 25;              // notificationsToasts.css bottom: 25px (22 status bar + 3)
    int toastMargin = 4;               // .notification-toast { margin: 4px }
    int toastRadius = 4;               // .notification-toast { border-radius: 4px }
    int toastPaddingX = 5;             // .notification-list-item { padding: 10px 5px }
    int toastPaddingY = 10;
    int toastIconSize = 16;            // .notification-list-item-icon { flex: 0 0 16px }
    int toastIconMargin = 4;           // .notification-list-item-icon { margin: 0 4px }
    int toastIconFontSize = 18;        // .notification-list-item-icon { font-size: 18px }
    int toastMessageFontSize = 13;
    int toastMessageLineHeight = 22;   // .notification-list-item-message { line-height: 22px }

    // Editor minimap (editorOptions.ts / minimap.ts, scale 1, renderCharacters true).
    int minimapMaxColumn = 120;        // editor.minimap.maxColumn default
    int minimapGutter = 8;             // MINIMAP_GUTTER_WIDTH
    int minimapLineHeight = 2;         // BASE_CHAR_HEIGHT (text) = 2 CSS px
    int minimapCharWidth = 1;          // BASE_CHAR_WIDTH

    std::vector<TokenStyle> tokens;

    Theme();

    // Replaces UI colors and token styles from a VS Code theme JSON document.
    // Returns false and leaves the theme untouched when parsing fails.
    bool loadFromVsCodeTheme(const std::string &jsonText, std::string *error = nullptr);
    bool loadFromFile(const std::string &path, std::string *error = nullptr);

    // Reads themes/tokens.json: metrics and colours measured from the VS Code
    // tree named in the file's "source" block. Overrides the built-in defaults.
    bool loadTokens(const std::string &jsonText, std::string *error = nullptr);
    bool loadTokensFromFile(const std::string &path, std::string *error = nullptr);

    const TokenStyle &token(TokenRole role) const;
};

// Parses "#RGB", "#RRGGBB" or "#RRGGBBAA" into Rgba. Returns false when invalid.
bool parseColor(const std::string &text, Rgba *out);

// Maps a TextMate scope (e.g. "keyword.control.cpp") to the closest role.
TokenRole roleFromScope(const std::string &scope);

// Parses a leading "#RGB"/"#RRGGBB[AA]" color out of a text line, handling the
// values used by Chinese/English desktop icons and status strings.
std::string toHex(Rgba c);

}  // namespace nc
