# VS Code 1.148.0 — Search view (sidebar) exact layout/style facts

Source root: `build/vscode-ref/vscode-1.148.0`. All citations are repo-relative `path:line`.
All px are CSS px at window zoom 1.0 / DPR 1 (no text scaling). `em` values that need a font-size
to resolve are resolved against the stated basis and marked **[resolved]**.

Baseline typography (inherited by the whole surface):

| property | value | source |
|---|---|---|
| workbench font-size | 13 px | `src/vs/workbench/browser/media/style.css:49` |
| workbench line-height | 1.4em (= 18.2 px @13 px) **[resolved]** | `src/vs/workbench/browser/media/style.css:50` |
| workbench foreground | `var(--vscode-foreground)` → dark `#CCCCCC`, light `#616161`, hcDark `#FFFFFF`, hcLight `#292929` | `style.css:55`; `src/vs/platform/theme/common/colors/baseColors.ts:13-15` |
| Windows font family | `"Segoe WPC", "Segoe UI", sans-serif` | `style.css:18` |
| part content font-size | 13 px | `src/vs/workbench/browser/media/part.css:106` |
| `<body>` font-size (overridden by `.monaco-workbench`) | 11 px | `style.css:43` |
| codicon font-size (workbench) | 16 px | `style.css:215-217` |

---

## 1. Sidebar part title bar (35 px) — Search container

Layout is CSS (35 px) but the part also computes 35 px in JS:

| property | value | source |
|---|---|---|
| title height (CSS) | 35 px | `src/vs/workbench/browser/media/part.css:50` |
| title display | flex | `part.css:51` |
| title box-sizing | border-box | `part.css:52` |
| title overflow | hidden | `part.css:53` |
| title padding-left | 8 px | `part.css:57` |
| title padding-right | 8 px | `part.css:58` |
| title height (JS, drives layout) | `PartLayout.TITLE_HEIGHT = 35` px; `32` px when `layoutService.isFloatingPanelsEnabled()` (`AREA_HEIGHT_MODERN_UI`) | `src/vs/workbench/browser/part.ts:386`, `part.ts:389`, `part.ts:404` |
| title background | `var(--vscode-sideBarTitle-background)` | `src/vs/workbench/browser/parts/sidebar/media/sidebarpart.css:20` |
| `sideBarTitle.background` default | = `sideBar.background`: dark `#252526`, light `#F3F3F3`, hcDark `#000000`, hcLight `#FFFFFF` | `src/vs/workbench/common/theme.ts:641` → `theme.ts:625-630` |
| title label line-height | 35 px | `part.css:62` |
| title label white-space / overflow | nowrap / hidden + ellipsis | `part.css:63-65` |
| title label padding-left | 12 px | `part.css:69` |
| label element | `.title-label > h2` (text set from view container title) | `src/vs/workbench/browser/parts/compositePart.ts:443-444` |
| h2 font-size | 11 px | `part.css:73` |
| h2 font-weight | `normal` (= 400) | `part.css:75` |
| h2 margin | 0 | `part.css:76` |
| h2 text-transform | uppercase | `sidebarpart.css:24` |
| h2 white-space/overflow | nowrap, hidden, ellipsis | `part.css:77-79` |
| h2 colour | inline `style.color` from `titleForegroundColor` | `compositePart.ts:459` |
| `sideBarTitle.foreground` default | = `sideBar.foreground` (registered `null` → inherits `--vscode-foreground`) | `theme.ts:643`; `theme.ts:632` |
| title bottom border | inline `1px solid` `sideBarTitle.border`, else none | `compositePart.ts:461` |
| `sideBarTitle.border` default | `null` (dark/light), `sideBar.border` in hc (→ `contrastBorder`) | `theme.ts:645-650`; `theme.ts:634-639` |
| title container title string | `"Search"` | `src/vs/workbench/contrib/search/browser/search.contribution.ts:55` |
| view icon | `search-view-icon` → codicon `search-large` (0xec70) | `search.contribution.ts:58`; `src/vs/workbench/contrib/search/browser/searchIcons.ts:28`; `src/vs/base/common/codiconsLibrary.ts:638` |
| label is shown (not composite bar) by default | `shouldShowCompositeBar()` false when `activityBar.location` is `default`/`hidden` | `src/vs/workbench/browser/parts/sidebar/sidebarPart.ts:248-266`, `sidebarPart.ts:277-286` |
| `.title-label` hidden only with composite bar | `display:none` under `.title.has-composite-bar` | `src/vs/workbench/browser/parts/media/paneCompositePart.css:38-40` |

### 1.1 Title action buttons (per-action geometry)

| property | value | source |
|---|---|---|
| actions container justify-content | `flex-end` | `sidebarpart.css:11-13` |
| `.title-actions` height | 35 px | `part.css:89` |
| `.title-actions` flex | 1 | `part.css:90` |
| `.title-actions` padding-left | 5 px | `part.css:91` |
| action-item margin-right | 4 px | `sidebarpart.css:15-17`; also `paneCompositePart.css:16-20` |
| action-item max-width | 150 px | `sidebarpart.css:124-126` |
| action-label display | block | `part.css:95` |
| action-label background-size | 16 px | `part.css:96` |
| action-label background-position | `center center` | `part.css:97` |
| action-label text (`.label`) | `display: none` (icon only) | `part.css:101-103` |
| action-label padding | 3 px (all sides) | `src/vs/base/browser/ui/actionbar/actionbar.css:52` |
| action-label font-size | 11 px | `actionbar.css:51` |
| action-label border-radius | `var(--vscode-cornerRadius-medium)` = 6 px | `actionbar.css:53`; `src/vs/platform/theme/common/sizes/baseSizes.ts:90-92` |
| action-label outline-offset | −2 px | `paneCompositePart.css:22-24` |
| codicon box | 16 × 16 px, `display:flex; align-items:center` | `actionbar.css:41-46` |
| icon glyph size | font-size 16 px | `style.css:215-217` |
| hover background | `var(--vscode-toolbar-hoverBackground)` | `style.css:355-358` |
| `toolbar.hoverBackground` default | dark `#5a5d5e50`, light `#b8b8b850`, hc `null` | `src/vs/platform/theme/common/colors/editorColors.ts:350-352` |
| active/pressed background | `var(--vscode-toolbar-activeBackground)` (`lighten(hover,0.1)` dark) | `style.css:360-363`; `editorColors.ts:358-360` |
| hover outline | `1px dashed var(--vscode-toolbar-hoverOutline)` offset −1 px | `style.css:365-367`; `editorColors.ts:354-356` (`null` in dark/light) |
| sidebar composite-bar focus outline | `outline: 0 !important` (activity bar draws its own) | `sidebarpart.css:67-70` |

Effective button box: 16 px icon + 3 px padding each side + 4 px right margin ⇒ 22 px advance per action,
with 5 px left inset on the group and 8 px right inset on the 35 px bar. **[resolved from the rules above]**

### 1.2 Search view title actions, in order

All are `MenuId.ViewTitle`, `group: 'navigation'`, `when: view == workbench.view.search`.

| order | action id | title = tooltip | icon registry id | codicon id | codepoint | when (extra) | source |
|---|---|---|---|---|---|---|---|
| 0 | `search.action.cancel` (`CancelSearchAction`) | "Cancel Search" | `search-stop` | `search-stop` | 0xeb4e | `SearchStateKey == SlowSearch` | `searchActionsTopBar.ts:42-67`; `src/vs/workbench/contrib/search/common/constants.ts:34`; `searchIcons.ts:26`; `codiconsLibrary.ts:328` |
| 0 | `search.action.refreshSearchResults` (`RefreshAction`) | "Refresh" | `search-refresh` | `refresh` | 0xeb37 | `SlowSearch.negate()` | `searchActionsTopBar.ts:69-89`; `constants.ts:35`; `searchIcons.ts:20`; `codiconsLibrary.ts:305` |
| 1 | `search.action.clearSearchResults` (`ClearSearchResultsAction`) | "Clear Search Results" | `search-clear-results` | `clear-all` | 0xeabf | always (in view) | `searchActionsTopBar.ts:135-155`; `constants.ts:42`; `searchIcons.ts:25`; `codiconsLibrary.ts:184` |
| 2 | `search.action.viewAsTree` (`ViewAsTreeAction`) | "View as Tree" | `search-list` | `list-flat` | 0xeb84 | `InTreeView.negate()` | `searchActionsTopBar.ts:158-181`; `constants.ts:44`; `searchIcons.ts:24`; `codiconsLibrary.ts:383` |
| 2 | `search.action.viewAsList` (`ViewAsListAction`) | "View as List" | `search-tree` | `list-tree` | 0xeb86 | `InTreeView` | `searchActionsTopBar.ts:183-206`; `constants.ts:45`; `searchIcons.ts:23`; `codiconsLibrary.ts:386` |
| 4 | `search.action.collapseSearchResults` (`CollapseDeepestExpandedLevelAction`) | "Collapse All" | `search-collapse-results` | `collapse-all` | 0xeac5 | `HasSearchResults && ViewHasSomeCollapsibleKey` | `searchActionsTopBar.ts:91-111`; `constants.ts:39`; `searchIcons.ts:21`; `codiconsLibrary.ts:190` |
| 4 | `search.action.expandSearchResults` (`ExpandAllAction`) | "Expand All" | `search-expand-results` | `expand-all` | 0xeb95 | `HasSearchResults && !ViewHasSomeCollapsibleKey` | `searchActionsTopBar.ts:113-133`; `constants.ts:40`; `searchIcons.ts:22`; `codiconsLibrary.ts:405` |

Notes:
- Order 0 has two mutually exclusive actions (`SlowSearch` vs its negation); order 2 likewise (`ViewAsTree` vs `ViewAsList`); order 4 likewise (`ViewHasSomeCollapsibleKey`).
- The order-2 pair uses the *other* icon shape: "View as Tree" shows `list-flat`, "View as List" shows `list-tree` (`searchActionsTopBar.ts:164`, `:189`).
- No `f1`/keybinding changes geometry. Toolbar overflow button appears when the bar is too narrow: `toggleMenuTitle: "More Actions..."` (`src/vs/workbench/browser/parts/paneCompositePart.ts:361`), icon `toolbar-more` → `more` (`src/vs/base/common/codicons.ts:38`).

---

## 2. Search widget block

DOM (all created in code): `.search-view` → `.search-widgets-container` → `.search-widget` (position:relative) containing
`.toggle-replace-button`, `.search-container.input-box`, `.replace-container.disabled` (→ `.replace-input`, then the
action bar), and (sibling inside `.search-widgets-container`) `.query-details`.

| property | value | source |
|---|---|---|
| `.search-view` layout | `display:flex; flex-direction:column; height:100%` | `searchview.css:6-10` |
| `.search-view .results` | `flex-grow:1; min-height:0` | `searchview.css:12-16` |
| `.search-widgets-container` margin | 0 px top, 12 px right, 0 px bottom, 2 px left | `searchview.css:19` |
| `.search-widgets-container` padding-top | 6 px | `searchview.css:20` |
| `.search-widgets-container` padding-bottom | 6 px | `searchview.css:21` |
| `.search-widget` position | relative (set inline) | `searchWidget.ts:413` |
| `.search-widget .search-container` margin-left | 18 px | `searchview.css:50-53` |
| `.search-widget .replace-container` margin-left | 18 px | `searchview.css:50-53` |
| `.replace-container` margin-top | 6 px | `searchview.css:91` |
| `.replace-container` display | `inline-flex`, `position:relative` | `searchview.css:92-93` |
| `.replace-container.disabled` | `display:none` (collapsed state) | `searchview.css:109-111` |
| `.search-widget .replace-input` | `position:relative; display:flex; width:auto !important` | `searchview.css:96-101` |
| `.replace-input > .controls` | `position:absolute; top:3px; right:2px` | `searchview.css:103-107` |
| `.search-view .monaco-findInput` | `display:inline-block; vertical-align:middle; width:100%` | `searchview.css:84-88` |
| `.monaco-findInput` | `position:relative` | `src/vs/base/browser/ui/findinput/findInput.css:7-9` |
| `.monaco-findInput .monaco-inputbox` | font-size 13 px, width 100% | `findInput.css:11-14` |
| `.monaco-findInput > .controls` | `position:absolute; top:3px; right:2px` | `findInput.css:16-20` |

### 2.1 Toggle-replace button (chevron)

It is a `Button` widget (`monaco-button monaco-text-button` + `toggle-replace-button`), 16 px wide, full height:

| property | value | source |
|---|---|---|
| position | `absolute` | `searchview.css:25` |
| top | 0 | `searchview.css:26` |
| left | 0 | `searchview.css:27` |
| width | 16 px | `searchview.css:28` |
| height | 100 % of `.search-widget` (26 px input row) — needs model | `searchview.css:29` |
| box-sizing | border-box | `searchview.css:32` |
| border-radius | `var(--vscode-cornerRadius-small)` = 4 px | `searchview.css:30`; `baseSizes.ts:98-100` |
| background-color (rest) | `unset` | `searchview.css:39` |
| hover background | `var(--vscode-toolbar-hoverBackground)` | `searchview.css:42-44` |
| active background | `var(--vscode-toolbar-activeBackground)` | `searchview.css:46-48` |
| content centering | `display:flex; align-items:center; justify-content:center` | `searchview.css:36-38` |
| inherited button padding | 4 px vertical, 8 px horizontal | `src/vs/base/browser/ui/button/button.css:10` |
| inherited button border | `1px solid var(--vscode-button-border, transparent)` | `button.css:16` |
| inherited button line-height / font-size | 16 px / 12 px | `button.css:17-18` |
| codicon inside button | `margin: 0 0.2em` (= 2.4 px @12 px) **[resolved]** | `button.css:46-49` |
| widget tooltip / title | "Toggle Replace" | `searchWidget.ts:437` |
| icon when collapsed | `search-hide-replace` → codicon `chevron-right` 0xeab6 | `searchIcons.ts:14`; `searchWidget.ts:443`; `codiconsLibrary.ts:172` |
| icon when expanded | `search-show-replace` → codicon `chevron-down` 0xeab4 | `searchIcons.ts:15`; `searchWidget.ts:610`; `codiconsLibrary.ts:170` |
| aria-expanded | `"false"` rest / `"true"` expanded | `searchWidget.ts:441`, `:615` |

> Caveat (needs model): with `width:16px` + `box-sizing:border-box` + `padding: 4px 8px`, the content box is 0 px wide;
> the 16 px codicon is centred by flexbox and overflows symmetrically. Same rules ⇒ same visual centre, but the exact
> ink box must be reproduced with a browser rather than by these numbers alone.

### 2.2 Input box (query and replace use the same `.monaco-inputbox`)

| property | value | source |
|---|---|---|
| `.monaco-inputbox` padding | 0 | `src/vs/base/browser/ui/inputbox/inputBox.css:9` |
| `.monaco-inputbox` box-sizing | border-box | `inputBox.css:10` |
| `.monaco-inputbox` border-radius | 4 px | `inputBox.css:11` |
| `.monaco-inputbox` font-size | `inherit` (13 px in this view) | `inputBox.css:14`; `findInput.css:12` |
| text padding (global default) | 4 px top, 6 px right, 4 px bottom, 6 px left | `inputBox.css:21` |
| text padding (search view override) | 3 px top, 0 right, 3 px bottom, 6 px left | `searchview.css:59-62` |
| initial height (CSS, before measure) | 26 px | `searchview.css:65-69` |
| height constant (JS, must match CSS) | `SingleLineInputHeight = 26` | `searchWidget.ts:50` |
| max auto-grow height | `INPUT_MAX_HEIGHT = 134` px | `searchWidget.ts:116` |
| element used | `textarea` because `flexibleHeight: true` | `inputBox.ts:145`; `searchWidget.ts:458` |
| border | `1px solid var(--vscode-input-border, transparent)` (inline style) | `inputBox.ts:639`; `src/vs/base/browser/cssValue.ts:15-27` |
| `input.border` default | `null` ⇒ falls back to `transparent`; `contrastBorder` in hc | `src/vs/platform/theme/common/colors/inputColors.ts:28-30`; `baseColors.ts:41-43` |
| background | `var(--vscode-input-background)` | `inputBox.ts:629,633`; `inputColors.ts:20-22` (dark `#3C3C3C`, light `#FFF`) |
| foreground | `var(--vscode-input-foreground)` | `inputBox.ts:630,634`; `inputColors.ts:24-26` (dark `#CCCCCC`) |
| focus outline | `outline-width:1px; outline-style:solid; outline-offset:-1px; outline-color: var(--vscode-focusBorder)` | `style.css:269-285`; focus class added on focus at `inputBox.ts:153-154` |
| `focusBorder` default | dark `#007FD4`, light `#0090F1`, hcDark `#F38518`, hcLight `#006BBD` | `baseColors.ts:37-39` |
| placeholder colour | `var(--vscode-input-placeholderForeground)` | `style.css:178-184` |
| `input.placeholderForeground` default | dark/light `transparent(foreground, 0.5)` = `#CCCCCC80` dark **[resolved]**; hc `transparent(foreground, 0.7)` | `inputColors.ts:48-50` |
| textarea scrollbars | hidden (`scrollbar-width:none`, `::-webkit-scrollbar{display:none}`) | `inputBox.css:46-54`; `searchview.css:75-82` |
| light theme extra border | `.vs .search-panel .search-view .monaco-inputbox { border: 1px solid transparent }` | `searchview.css:412-414` |

### 2.3 The three in-input option toggles (Aa / ab / .*)

Created by `FindInput` with `showCommonFindToggles: true`; DOM order inside `.controls` is
**caseSensitive → wholeWords → regex**:

| property | value | source |
|---|---|---|
| box width | 20 px | `src/vs/base/browser/ui/toggle/toggle.css:11` |
| box height | 20 px | `toggle.css:12` |
| margin-left | 2 px | `toggle.css:7` |
| float | left | `toggle.css:8` |
| border | `var(--vscode-strokeThickness, 1px) solid var(--monaco-custom-toggle-border-color, transparent)` | `toggle.css:14` |
| border-radius | 3 px | `toggle.css:13` |
| padding | 1 px | `toggle.css:15` |
| box-sizing | border-box | `toggle.css:16` |
| computed icon area | 20 − 2·1 (border) − 2·1 (padding) = 16 px | `toggle.css:11-16` **[resolved]** |
| declared width() used for input padding | 22 px (= 2 margin + 2 border + 2 padding + 16 icon) | `src/vs/base/browser/ui/toggle/toggle.ts:230-232` |
| hover background | `var(--vscode-inputOption-hoverBackground)` | `toggle.css:21-23`; `inputColors.ts:36-38` (dark `#5a5d5e80`, light `#b8b8b850`) |
| keyboard focus ring | `border: var(--vscode-strokeThickness,1px) dashed var(--vscode-focusBorder)` | `toggle.css:29-31` |
| disabled | `opacity 0.4; pointer-events:none` | `toggle.css:33-37` |
| checked background | `--vscode-inputOption-activeBackground` | `toggle.ts:242`; `inputColors.ts:40-42` (dark `transparent(focusBorder,0.4)` = `#007FD466` **[resolved]**, light `transparent(focusBorder,0.2)`, hc `transparent`) |
| checked border colour | `--vscode-inputOption-activeBorder` | `toggle.ts:236-238`; `inputColors.ts:32-34` (dark/light `#007ACC`, hc `contrastBorder`) |
| checked foreground | `--vscode-inputOption-activeForeground` | `toggle.ts:241`; `inputColors.ts:44-46` (dark `#FFFFFF`, light `#000000`) |
| unchecked border / background | `--monaco-custom-toggle-border-color` removed; `background-color:''` | `toggle.ts:238-242` |
| `--vscode-strokeThickness` default | 1 px | `baseSizes.ts:116-118` |
| codicon: match case | `case-sensitive` 0xeab1 | `findInputToggles.ts:65`; `codiconsLibrary.ts:167` |
| codicon: whole word | `whole-word` 0xeb7e | `findInputToggles.ts:79`; `codiconsLibrary.ts:377` |
| codicon: regex | `regex` 0xeb38 | `findInputToggles.ts:93`; `codiconsLibrary.ts:306` |
| tooltip: case | "Match Case" (+ keybinding suffix) | `findInputToggles.ts:58`, `:66` |
| tooltip: whole word | "Match Whole Word" (+ suffix) | `findInputToggles.ts:59`, `:80` |
| tooltip: regex | "Use Regular Expression" (+ suffix) | `findInputToggles.ts:60`, `:94` |
| aria role | `role="checkbox"`, `aria-checked` mirrored | `toggle.ts:165-166`, `:214` |

### 2.4 Replace input's preserve-case toggle

| property | value | source |
|---|---|---|
| widget | `PreserveCaseToggle extends Toggle` | `src/vs/base/browser/ui/findinput/replaceInput.ts:41-54` |
| codicon | `preserve-case` 0xeb2e | `replaceInput.ts:45`; `codiconsLibrary.ts:296` |
| tooltip | "Preserve Case" (+ keybinding suffix) | `replaceInput.ts:39`, `:46` |
| box / border / radius / padding | same `.monaco-custom-toggle` geometry as §2.3 (20×20, 1 px border, 3 px radius, 1 px padding, margin-left 2 px) | `toggle.css:6-19` |
| position inside replace input | `.controls` at `top:3px; right:2px` | `searchview.css:103-107`, `findInput.css:16-20` |
| width reserved in input padding | `preserveCase.width()` = 22 px, stored as `cachedOptionsWidth` | `replaceInput.ts:136-140`, `:254-257` |
| show/hide | `.controls` display `block`/`none` from `_showOptionButtons` | `replaceInput.ts:149-152` |

### 2.5 Replace All action (icon-only)

| property | value | source |
|---|---|---|
| action id | `search.action.replaceAll` | `searchWidget.ts:77` |
| rendered icon-only | `replaceActionBar.push([action], { icon: true, label: false })` | `searchWidget.ts:592` |
| codicon | `search-replace-all` → `replace-all` 0xeb3c | `searchIcons.ts:16`; `codiconsLibrary.ts:310` |
| action bar height | 25 px | `searchview.css:113-116` |
| action bar margin-left | 4 px | `searchview.css:115` |
| action bar container | `.replace-container` (`inline-flex`), so it sits right of `.replace-input` | `searchview.css:92-93` |
| action-label padding | 3 px | `actionbar.css:52` |
| action-label font-size / radius | 11 px / `var(--vscode-cornerRadius-medium)` = 6 px | `actionbar.css:51-53` |
| codicon box | 16 × 16 px | `actionbar.css:41-46` |
| labels | enabled "Replace All" (+keybinding); disabled "Replace All (Submit Search to Enable)" | `searchWidget.ts:118-121` |
| keybinding | `Ctrl+Alt+Enter` / `Alt+Cmd+Enter` (alt+ctrl+enter) | `searchWidget.ts:861-875` |

### 2.6 Query-details block

| property | value | source |
|---|---|---|
| `.query-details` min-height | `1em` (= 13 px @ inherited 13 px) **[resolved]** | `searchview.css:119` |
| `.query-details` margin | 0 top, 0 right, 0 bottom, 18 px left | `searchview.css:121` |
| `.query-details` position | relative | `searchview.css:120` |
| `.more` (ellipsis) size | width 25 px, height 16 px | `searchview.css:128-129` |
| `.more` position | `absolute; right: -2px` | `searchview.css:125-126` |
| `.more` z-index | 2 (above the results message which has negative top margin) | `searchview.css:132` |
| `.more` codicon | `search-details` → `ellipsis` 0xea7c | `searchIcons.ts:10`; `codiconsLibrary.ts:83`; `searchView.ts:508-509` |
| `.more` tooltip | "Toggle Search Details" + keybinding | `searchView.ts:507`, `:510` |
| `.more` tabindex / role | `tabindex=0`, `role=button`, `aria-label` = the tooltip | `searchView.ts:509` |
| `.file-types` default | `display:none` | `searchview.css:135-137` |
| `.query-details.more .file-types` | `display:inherit` | `searchview.css:144-146` |
| `.file-types:last-child` padding-bottom | 4 px | `searchview.css:148-150` |
| `.file-types > .monaco-inputbox` width | 100 % | `searchview.css:140` |
| `.file-types > .monaco-inputbox` height | 25 px | `searchview.css:141` |
| `h4` font-size | 11 px | `searchview.css:158` |
| `h4` font-weight | `normal` (400) | `searchview.css:159` |
| `h4` padding | 4 px top, 0 right, 0 bottom, 0 left | `searchview.css:156` |
| `h4` margin | 0 | `searchview.css:157` |
| `h4` overflow | hidden / ellipsis / nowrap | `searchview.css:153-155` |
| includes input placeholder | `"e.g. *.ts, src/**/include"` | `searchView.ts:544` |
| excludes input placeholder | `"e.g. *.ts, src/**/exclude"` | `searchView.ts:568` |
| includes/excludes labels (`h4`) | `"files to include"` / `"files to exclude"` | `searchView.ts:539-540`, `:564-565` |
| placeholders show only on focus | `showPlaceholderOnFocus: true` | `searchView.ts:545`, `:569` |
| input width math | `inputBox.width = width - subcontrolsWidth - 2` (2 = border) | `patternInputWidget.ts:104` |

### 2.7 "Use Exclude Settings and Ignore Files" control

It is **not** a checkbox in 1.148 — it is a `Toggle` with a single static codicon and a checked *colour* state:

| property | value | source |
|---|---|---|
| widget | `Toggle` (`monaco-custom-toggle codicon codicon-exclude useExcludesAndIgnoreFiles`) | `patternInputWidget.ts:315-321`; `toggle.ts:144-161` |
| codicon (only one, both states) | `exclude` 0xeae5 | `patternInputWidget.ts:316`; `codiconsLibrary.ts:220` |
| box size | 20 × 20 px | `toggle.css:11-12` |
| margins | `margin-left: 2px`; no right margin → 0 | `toggle.css:7` |
| border / radius / padding | 1 px (token) / 3 px / 1 px | `toggle.css:14-15`, `:13` |
| checked state | background `--vscode-inputOption-activeBackground`, border `--vscode-inputOption-activeBorder`, colour `--vscode-inputOption-activeForeground` | `toggle.ts:236-242`; `inputColors.ts:32-46` |
| default state | checked (`isChecked: true`) | `patternInputWidget.ts:319` |
| tooltip / aria-label | "Use Exclude Settings and Ignore Files" | `patternInputWidget.ts:318` |
| visible label text | none (icon only; no `<span>` label is created) | `toggle.ts:156-168` |
| label font-size | N/A (no label element) — UNKNOWN by design | `patternInputWidget.ts:314-331` |
| where it lives | `.file-types.excludes` `.controls` div (`right:2px; top:3px`) | `patternInputWidget.ts:161-166`; `findInput.css:16-20` |

Reference only — the `.monaco-checkbox` variant (NOT used by the Search view) is 18 × 18 px, `margin-right: 9px`,
`background-size: 16px`, and swaps the codicon: `Codicon.check` (0xeab2) when checked, no icon when unchecked.
Sources: `toggle.css:54-64`; `toggle.ts:335-363`; `codiconsLibrary.ts:168`.

Other toggles added by the same widgets (for completeness):
- Search-in-open-editors toggle: codicon `book` 0xeaa4, tooltip "Search only in Open Editors" (`patternInputWidget.ts:259-264`; `codiconsLibrary.ts:151`).
- Search-in-changed-files toggle: codicon `edit-code` 0xec68, tooltip "Search only in Changed Files (Source Control)" (`patternInputWidget.ts:242-247`; `codiconsLibrary.ts:628`).
- Search-editor context-lines toggle: codicon `list-selection` 0xeb85, tooltip "Toggle Context Lines" (`searchWidget.ts:516-522`; `searchIcons.ts:13`).

---

## 3. Result list

| property | value | source |
|---|---|---|
| row height (virtual delegate) | 22 px (`SearchDelegate.ITEM_HEIGHT`) | `src/vs/workbench/contrib/search/browser/searchResultsView.ts:81-85` |
| row height used as list paddingBottom | 22 px | `searchView.ts:997` |
| row container | `.monaco-list-row` `position:absolute; box-sizing:border-box; overflow:hidden; width:100%` (height set inline by the list) | `src/vs/base/browser/ui/list/list.css:34-39` |
| tree row inner | `.monaco-tl-row { display:flex; height:100%; align-items:center; position:relative }` | `src/vs/base/browser/ui/tree/media/tree.css:6-11` |
| `.foldermatch` / `.filematch` | `display:flex; position:relative; line-height:22px; padding:0; height:100%` | `searchview.css:214-221` |
| `.linematch` | `position:relative; line-height:22px; display:flex; overflow:hidden` | `searchview.css:265-270` |
| `.textsearchresult` | `display:flex; line-height:22px; height:100%; font-weight: var(--vscode-fontWeight-semiBold)` (= 600) | `searchview.css:223-230`; `baseSizes.ts:76-78` |
| hc row line-height | 20 px | `searchview.css:403-410` |

### 3.1 Indentation and twistie

| property | value | source |
|---|---|---|
| indent per depth (default) | 8 px (`TreeRenderer.DefaultIndent = 8`) | `src/vs/base/browser/ui/tree/abstractTree.ts:353`, `:358` |
| indent per depth can be overridden | `clamp(options.indent, 0, 40)`; Search view passes no `indent`, so 8 px | `abstractTree.ts:392-393`; `searchView.ts:962-1010` |
| per-row indent size formula | `indentSize = defaultIndent + (depth − 1) * indent` | `abstractTree.ts:451` (also `:400`) |
| twistie padding-left | `= indentSize` px | `abstractTree.ts:499` |
| indent guide container width | `indentSize + indent − 16` px | `abstractTree.ts:500` |
| indent guide element | width `= indent` px (8 px), `border-left:1px solid transparent` | `abstractTree.ts:557`; `tree.css:28-34` |
| `.monaco-tl-indent` position | `absolute; top:0; left:16px` | `tree.css:16-22` |
| `.monaco-tl-indent` left with `.hide-arrows` | 12 px | `tree.css:24-26` |
| `.hide-arrows` set when | tree layout + file icon theme `hidesExplorerArrows` | `searchView.ts:622-624` |
| twistie box width | 16 px | `tree.css:50` |
| twistie font-size | 10 px | `tree.css:46` |
| twistie padding-right | 6 px | `tree.css:48` |
| twistie transform | `translateX(3px)` | `tree.css:54` |
| twistie text-align / display | `right` / `display:flex !important; align-items:center; justify-content:center` | `tree.css:47`, `:51-53` |
| twistie glyph | `Codicon.treeItemExpanded` → `chevron-down` 0xeab4 (collapsed = same glyph rotated) | `src/vs/base/common/codicons.ts:26`; `abstractTree.ts:508`, `:518`; `codiconsLibrary.ts:170` |
| collapsed rotation | `rotate(-90deg)` | `tree.css:66-68` |
| twistie radius | 20 px | `tree.css:62-64` |
| file-row twistie forced | `force-twistie` class added to the row's `.monaco-tl-twistie` | `searchResultsView.ts:370-374` |
| row contents | `.monaco-tl-contents { flex:1; overflow:hidden }` | `tree.css:57-60` |

### 3.2 File row: icon + name + dimmed path + badge

| property | value | source |
|---|---|---|
| label root | `.monaco-icon-label { display:flex; overflow:hidden; text-overflow:ellipsis }` | `src/vs/base/browser/ui/iconLabel/iconlabel.css:8-12` |
| icon (`::before`) box | width 16 px, height 22 px | `iconlabel.css:21-22` |
| icon padding-right | 6 px | `iconlabel.css:20` |
| icon background-size | 16 px, position `left center` | `iconlabel.css:17-18` |
| icon flex-shrink | 0 | `iconlabel.css:31` |
| icon-path variant margin-right | 6 px | `iconlabel.css:42` |
| name/suffix/description container | `flex:1; min-width:0; overflow:hidden; ellipsis` | `iconlabel.css:61-66` |
| name white-space | `pre` | `iconlabel.css:70` |
| description (dimmed path) margin-left | `0.5em` of its own 0.9em font ⇒ 5.85 px **[resolved]** | `iconlabel.css:85` |
| description font-size | `0.9em` ⇒ 11.7 px **[resolved]** | `iconlabel.css:86` |
| description opacity | `0.7` | `iconlabel.css:84` |
| description opacity in light theme | `0.95` | `iconlabel.css:94-96` |
| description opacity when row focused/selected | `1` | `iconlabel.css:153-156` |
| description white-space | `pre` (nowrap variant under `.nowrap`) | `iconlabel.css:87`, `:90-92` |
| path hidden on file rows | `hidePath: isTreeLayoutViewVisible && ...` | `searchResultsView.ts:357` |
| file row hover/focus label flex | `.pane-body:not(.wide) ... .monaco-icon-label { flex:1 }` | `searchview.css:248-258` |
| decoration badge (`.monaco-icon-label::after`) | `opacity .75; font-size 90%` (= 11.7 px) `; font-weight 600; margin: auto 16px 0 5px` | `iconlabel.css:121-128` |

### 3.3 Count badge

| property | value | source |
|---|---|---|
| class | `.monaco-count-badge` inside `.badge` span | `searchResultsView.ts:216`, `:320` |
| padding | 3 px top/bottom, 5 px left/right | `src/vs/base/browser/ui/countBadge/countBadge.css:7` |
| border-radius | 11 px | `countBadge.css:8` |
| font-size | 11 px | `countBadge.css:9` |
| min-width | 18 px | `countBadge.css:10` |
| min-height | 18 px | `countBadge.css:11` |
| line-height | 11 px | `countBadge.css:12` |
| font-weight | `normal` (400) | `countBadge.css:13` |
| text-align / display / box-sizing | center / inline-block / border-box | `countBadge.css:14-16` |
| right margin (search view) | 12 px | `searchview.css:338-340` |
| badge left margin in wide layout | 10 px (`.pane-body.wide ... .badge`) | `searchview.css:260-263` |
| background token | `--vscode-badge-background` (via `defaultCountBadgeStyles`) | `src/vs/platform/theme/browser/defaultStyles.ts:141-145`; applied `countBadge.ts:76` |
| `badge.background` default | dark `#4D4D4D`, light `#C4C4C4`, hcDark `#000000`, hcLight `#0F4A85` | `src/vs/platform/theme/common/colors/miscColors.ts:25-27` |
| foreground token | `--vscode-badge-foreground` | `defaultStyles.ts:143`; `countBadge.ts:77` |
| `badge.foreground` default | dark `#FFFFFF`, light `#333`, hc `#FFFFFF` | `miscColors.ts:29-31` |
| border | `1px solid var(--vscode-contrastBorder)` only if `contrastBorder` set | `countBadge.ts:79-81`; `baseColors.ts:41-43` |
| hidden while hovering/focused (narrow layout) | `display:none` | `searchview.css:342-349` |
| badge tooltip (file row) | `"{0} matches found"` / `"{0} match found"` | `searchResultsView.ts:360` |
| badge tooltip (folder row) | `"{0} files found"` / `"{0} file found"` | `searchResultsView.ts:287` |

`wide` layout = view width > 640 px (`src/vs/workbench/browser/parts/views/viewPane.ts:135-136`), so all
`.pane-body.wide` / `:not(.wide)` rules above resolve at runtime.

### 3.4 Match row

DOM order: `span.matchLineNum`, `a.plain.match` containing `span` (before) → `span.findInFileMatch` (match) →
`span.replaceMatch` (replacement) → `span` (after), then `span.actionBarContainer`.

| property | value | source |
|---|---|---|
| row template classes | container gets `linematch` | `searchResultsView.ts:406` |
| `.matchLineNum` margin-left | 7 px | `searchview.css:279` |
| `.matchLineNum` margin-right | 4 px | `searchview.css:280` |
| `.matchLineNum` opacity | `0.7` | `searchview.css:281` |
| `.matchLineNum` font-size | `0.9em` ⇒ 11.7 px **[resolved]** | `searchview.css:282` |
| `.matchLineNum` display | `none`, `block` when `.show` | `searchview.css:283`, `:286-288` |
| line-number text | `"<line>:"` when `search.showLineNumbers`, plus `"+N"` when the match spans extra lines | `searchResultsView.ts:471-478` |
| `.match` (the `a.plain.match` wrapper) | `overflow:hidden; text-overflow:ellipsis; white-space:pre` | `searchview.css:272-276` |
| `.findInFileMatch` / `.replaceMatch` | `white-space: pre` | `searchview.css:363-366` |
| `.findInFileMatch` background | `var(--vscode-editor-findMatchHighlightBackground)` | `searchview.css:369` |
| `editor.findMatchHighlightBackground` default | light/dark `#EA5C0055`; hc `null` | `editorColors.ts:156-158` |
| `.findInFileMatch` border | `1px solid var(--vscode-editor-findMatchHighlightBorder)` | `searchview.css:370` |
| `editor.findMatchHighlightBorder` default | `null` for dark/light (token unset ⇒ declaration invalid at computed-value time ⇒ no visible border); hc = `activeContrastBorder` | `editorColors.ts:172-174`; `baseColors.ts:45-47` |
| hc find-match border | `1px dashed` | `searchview.css:374-377` |
| `.replaceMatch` background | `var(--vscode-diffEditor-insertedTextBackground)` | `searchview.css:380` |
| `diffEditor.insertedTextBackground` default | dark `#9ccc2c33`, light `#9ccc2c40`, hc `null` | `editorColors.ts:270-272` |
| `.replaceMatch:not(:empty)` border | `1px solid var(--vscode-diffEditor-insertedLineBackground)` | `searchview.css:392-394` |
| `diffEditor.insertedLineBackground` default | `rgba(155,185,85,.2)` light+dark; hc `null` | `editorColors.ts:267`, `:279-281` |
| replaced original text (`.replace.findInFileMatch`) | `text-decoration: line-through`, background+border `var(--vscode-diffEditor-removedTextBackground)` | `searchview.css:351-355` |
| `diffEditor.removedTextBackground` default | light/dark `#ff000033`; hc `null` | `editorColors.ts:274-276` |
| replace preview visibility | shown only when `isReplaceActive() && replaceString && !match.isReadonly` | `searchResultsView.ts:456-463` |
| hc: backgrounds removed | `background:none !important; box-sizing:border-box` | `searchview.css:384-390` |

### 3.5 Hover action bar per row type

Rendered by `MenuWorkbenchToolBar` on `MenuId.SearchActionMenu` with `primaryGroup: g => /^inline/.test(g)` and
`hiddenItemStrategy: Ignore`, so only `group: 'inline'` actions appear, in ascending `order`:

| row type | actions in order | source |
|---|---|---|
| Folder row | 1) Replace All — icon `search-replace` → `replace` 0xeb3d, title "Replace All", shown when `ReplaceActive && FolderFocusKey && IsEditableItemKey`; 2) Dismiss — `search-remove` → `close` 0xea76, title "Dismiss", shown when `FileFocusKey \|\| MatchFocusKey \|\| FolderFocusKey` | `src/vs/workbench/contrib/search/browser/searchActionsRemoveReplace.ts:222-248`; `:54-81`; `searchIcons.ts:17-18`; `searchResultsView.ts:230-238` |
| File row | 1) Replace All (`replace` 0xeb3d) when `ReplaceActive && FileFocusKey && IsEditableItemKey`; 2) Dismiss | `searchActionsRemoveReplace.ts:185-211`; `:54-81` |
| Match row | 1) Replace (`replace` 0xeb3d) when `ReplaceActive && MatchFocusKey && IsEditableItemKey`; 2) Dismiss | `searchActionsRemoveReplace.ts:150-175` |
| "Text Results"/"AI-assisted results" heading | none (all three focus keys are set to false) | `searchResultsView.ts:139-166`, `:230-238` |

Bar geometry:

| property | value | source |
|---|---|---|
| bar default display | `none` | `searchview.css:308-310` |
| bar padding | 0 top, `0.8em` right (= 10.4 px), 0 bottom, `0.4em` left (= 5.2 px) — em basis 13 px **[resolved]** | `searchview.css:311` |
| bar line-height | `1em` | `searchview.css:309` |
| action-item margin | `margin: 0` then overridden to `margin-right: 0.2em` (= 2.6 px @13 px) **[resolved]** | `searchview.css:314-316`, `:324-326` |
| action-label padding | 2 px | `searchview.css:328-330` |
| action-label font-size | 11 px | `actionbar.css:51` |
| action-label radius | 6 px (`--vscode-cornerRadius-medium`) | `actionbar.css:53`; `baseSizes.ts:90-92` |
| codicon box | 16 × 16 px | `actionbar.css:41-46` |
| hc extra top margin | 2 px | `searchview.css:333-336` |
| **visibility rule** | `.search-view .monaco-list .monaco-list-row:hover:not(.highlighted) .monaco-action-bar, …row.selected .monaco-action-bar, …row.focused .monaco-action-bar { display: inline-block }` | `searchview.css:318-322` |
| container flex (wide) | `.actionBarContainer { flex: 1 0 auto }` | `searchview.css:290-294` |
| container flex (narrow) | `flex: 0 0 auto` | `searchview.css:296-299` |
| container text-align (right-aligned variant) | `.search-view.actions-right … { text-align: right }` | `searchview.css:301-306` |
| text-results container | `flex:1 0 auto; text-align:right` | `searchview.css:237-240` |

### 3.6 List row hover / selection / focus tokens

These are generated as a stylesheet by `DefaultStyleController` (not hand-written CSS). Selector for hover uses
`:is(:hover, .hovered)`:

| state | rule | token | default | source |
|---|---|---|---|---|
| hover bg (row not selected/focused) | `.monaco-list:not(.drop-target):not(.dragging) .monaco-list-row:hover:not(.selected):not(.focused)` | `list.hoverBackground` | dark `#2A2D2E`, light `#F0F0F0`, hcDark `#FFFFFF1A`, hcLight `#0F4A851A` | `src/vs/base/browser/ui/list/listWidget.ts:988-990`; `listColors.ts:65-67` |
| hover fg | same selector | `list.hoverForeground` | `null` | `listWidget.ts:992-994`; `listColors.ts:69-71` |
| hover outline (hc only) | `.monaco-list-row:hover { outline: 1px dashed … }` offset −1 px | `list.hoverOutline` = `contrastActiveBorder` | `null` dark/light | `listWidget.ts:1025-1027`; `defaultStyles.ts:185` |
| active selection bg | `.monaco-list:focus .monaco-list-row.selected` | `list.activeSelectionBackground` | dark `#04395E`, light `#0060C0` | `listWidget.ts:938-941`; `listColors.ts:33-35` |
| active selection fg | same | `list.activeSelectionForeground` | `#FFFFFF` | `listWidget.ts:943-945`; `listColors.ts:37-39` |
| active selection icon fg | `.selected .codicon` | `list.activeSelectionIconForeground` | `null` | `listWidget.ts:947-949`; `listColors.ts:41-43` |
| inactive selection bg | `.monaco-list .monaco-list-row.selected` (list not focused) | `list.inactiveSelectionBackground` | dark `#37373D`, light `#E4E6F1` | `listWidget.ts:979-982`; `listColors.ts:45-47` |
| focus bg | `.monaco-list:focus .monaco-list-row.focused` | `list.focusBackground` | `null` | `listWidget.ts:929-932`; `listColors.ts:17-19` |
| focus outline | `.monaco-list:focus .monaco-list-row.focused { outline: 1px solid …; outline-offset:-1px }` | `list.focusOutline` | dark/light `#007FD4`, hc `contrastActiveBorder` | `listWidget.ts:1004-1010`; `listColors.ts:25-27` |
| focused+selected outline | `.monaco-list:focus .monaco-list-row.focused.selected` | `list.focusAndSelectionOutline` → falls back to `listSelectionOutline` → `listFocusOutline` | → `contrastActiveBorder` (`null`) → `#007FD4` | `listWidget.ts:999-1002`; `defaultStyles.ts:172-174` |
| search-specific focus ring | `.search-view > .results > .monaco-list:focus-visible .monaco-list-row.focused { outline: var(--vscode-strokeThickness) solid var(--vscode-list-focusOutline); outline-offset: calc(var(--vscode-strokeThickness) * -1) }` = 1 px solid `#007FD4`, offset −1 px **[resolved]** | `searchview.css:232-235` |
| action-label focus colour on focused+selected row | `var(--vscode-list-activeSelectionForeground)` | `searchview.css:427-429` |
| match highlight fg (list find) | `list.highlightForeground` / `list.focusHighlightForeground` | dark `#2AAAFF` | `style.css:325-332`; `listColors.ts:81-87` |

### 3.7 Messages / "no results" row

| property | value | source |
|---|---|---|
| `.messages` margin-top | −5 px | `searchview.css:163` |
| `.messages` cursor | default | `searchview.css:164` |
| `.messages` colour | `var(--vscode-search-resultsInfoForeground)` | `searchview.css:165` |
| `search.resultsInfoForeground` default | dark `transparent(foreground, 0.65)`, light `foreground`, hc `foreground` | `src/vs/platform/theme/common/colors/searchColors.ts:16-18` |
| `.message` padding | 0 top, 22 px right, 8 px bottom, 22 px left | `searchview.css:169` |
| `.message` overflow-wrap | break-word | `searchview.css:170` |
| `.message p:first-child` | margin 0 / 0, padding-bottom 4 px, `user-select:text` | `searchview.css:185-191` |
| message text block created as | `div.message` appended to `.messages` | `searchView.ts:942` |
| `.messages` element classes | `messages text-search-provider-messages` | `searchView.ts:592` |
| provider message block | `.text-search-provider-messages .providerMessage { padding-top: 4px }` | `searchview.css:417-419` |
| link colour ("Open in editor", "enable", "disable", "Search again"…) | `var(--vscode-textLink-foreground)` | `searchview.css:193-195` |
| link hover/active colour | `var(--vscode-textLink-activeForeground)` | `searchview.css:197-200` |
| `textLink.foreground` default | dark `#3794FF`, light `#006AB1` | `baseColors.ts:56-58` |
| link element | `a.pointer[tabindex=0]` (click + Space/Enter) | `searchView.ts:2501-2527` |
| `.pointer` | `cursor: pointer` | `style.css:186-188` |
| "Open in editor" tooltip | "Copy current search results to an editor" (+keybinding) | `searchView.ts:2087-2093` |
| message row hidden when no files and previously visible | `dom.hide(this.messagesElement)` | `searchView.ts:2102-2104` |
| messages hidden during empty stage / search-on-type | `dom.hide(this.messagesElement)` | `searchView.ts:2213-2221` |
| keyword suggestion variant | `.message.ai-keywords` margin `0 22px 8px`, padding 0, 2-line clamp | `searchview.css:173-183` |
| keyword refresh icon | `vertical-align: sub; margin-right: 4px` | `searchview.css:202-211` |

---

## 4. Text metrics (100 % zoom)

Base: 13 px (`style.css:49`). Every deviation:

| element | declared | resolved px | weight | source |
|---|---|---|---|---|
| workbench / search view body | 13 px | 13 | 400 | `style.css:49`; `part.css:106` |
| part title `h2` ("SEARCH") | 11 px | 11 | `normal` = 400 | `part.css:73`, `:75` |
| title `a` (unused for search) | 13 px | 13 | 400 | `part.css:84` |
| title action labels | 11 px | 11 | 400 (inherit) | `actionbar.css:51` |
| input text / placeholder | `inherit` from `.monaco-findInput .monaco-inputbox` 13 px | 13 | 400 | `findInput.css:12`; `inputBox.css:14`, `:37` |
| input validation message (not on this surface) | 12 px | 12 | 400 | `inputBox.css:85` |
| toggle-replace button label/icon context | 12 px | 12 | 400 | `button.css:18` |
| toggle codicon | inherits workbench codicon 16 px | 16 | — | `style.css:216` |
| `h4` ("files to include/exclude") | 11 px | 11 | `normal` = 400 | `searchview.css:158-159` |
| message text | 13 px | 13 | 400 | inherited (`searchview.css:169`) |
| count badge | 11 px | 11 | `normal` = 400 | `countBadge.css:9`, `:13` |
| `matchLineNum` | `0.9em` | 11.7 | 400 | `searchview.css:282` |
| icon-label description (dimmed path) | `0.9em` | 11.7 | 400 | `iconlabel.css:86` |
| icon-label description margin-left | `0.5em` (of its own 11.7 px) | 5.85 | — | `iconlabel.css:85` |
| icon-label decoration badge (`::after`) | `90%` | 11.7 | 600 | `iconlabel.css:124-125` |
| `.textsearchresult` row ("Text Results", "AI-assisted results") | 13 px | 13 | `var(--vscode-fontWeight-semiBold)` = 600 | `searchview.css:229`; `baseSizes.ts:76-78` |
| tree twistie glyph | 10 px | 10 | 400 | `tree.css:46` |
| list action-bar label | 11 px | 11 | 400 | `actionbar.css:51` |
| fullscreen/panel composite badge (not search) | 10 px / 9 px / 8 px, weights `normal` / 600 | 10 / 9 / 8 | — | `paneCompositePart.css:219`, `:252-253`, `:264` |
| `<body>` (overridden) | 11 px | — | — | `style.css:43` |

Font weight 500: **not applied anywhere on this surface** (no `font-weight:500` and no medium token in the listed
files). The only weights in use are 400 (`normal`), 600 (`var(--vscode-fontWeight-semiBold)` and the icon-label
decoration badge), plus `bold` for the unused `.monaco-icon-label.bold` variant (`iconlabel.css:101`).

Row geometry derived from text: 22 px row height (`searchResultsView.ts:81`) with `line-height: 22px`
(`searchview.css:218`, `:226`, `:267`) — the 13 px text is vertically centred by the flex row
(`tree.css:6-11`), not by leading.

---

## 5. Wording (English, en)

| string | text | source |
|---|---|---|
| query placeholder | `"Search"` | `searchWidget.ts:452` |
| replace placeholder | `"Replace"` | `searchWidget.ts:565` |
| include placeholder | `"e.g. *.ts, src/**/include"` | `searchView.ts:544` |
| exclude placeholder | `"e.g. *.ts, src/**/exclude"` | `searchView.ts:568` |
| include label (`h4`) | `"files to include"` | `searchView.ts:539` |
| exclude label (`h4`) | `"files to exclude"` | `searchView.ts:564` |
| query input aria-label | `"Search: Type Search Term and press Enter to search"` | `searchWidget.ts:292`, `:450` |
| replace input aria-label | `"Replace: Type replace term and press Enter to preview"` | `searchWidget.ts:564` |
| results message (1 result, 1 file) | `"{0} result in {1} file"` | `searchView.ts:2189` |
| results message (1 result, N files) | `"{0} result in {1} files"` | `searchView.ts:2191` |
| results message (N results, 1 file) | `"{0} results in {1} file"` | `searchView.ts:2193` |
| results message (N results, N files) | `"{0} results in {1} files"` | `searchView.ts:2195` |
| aria status after search | `"Search returned {0} results in {1} files"` | `searchView.ts:1893` |
| "Open in editor" link | `"Open in editor"` | `searchView.ts:2091` |
| "Open in editor" tooltip | `"Copy current search results to an editor"` | `searchView.ts:2088` |
| excludes-disabled suffix | `" - exclude settings and ignore files are disabled "` + link `"enable"` (tooltip `"Use Exclude Settings and Ignore Files"`) | `searchView.ts:2074-2076` |
| open-editors suffix | `" - searching only in open files "` + link `"disable"` (tooltip `"Search in entire workspace"`) | `searchView.ts:2080-2082` |
| cancelled | `"Search was canceled before any results could be found - "` | `searchView.ts:126` |
| no results (plain) | `"No results found. Review your configured exclusions and check your gitignore files - "` | `searchView.ts:1857` |
| no results (includes) | `"No results found in '{0}' - "` | `searchView.ts:1853` |
| no results (excludes) | `"No results found excluding '{0}' - "` | `searchView.ts:1855` |
| no results (includes+excludes) | `"No results found in '{0}' excluding '{1}' - "` | `searchView.ts:1851` |
| no results (open editors, plain) | `"No results found in open editors. Review your configured exclusions and check your gitignore files - "` | `searchView.ts:1847` |
| no results (open editors + includes) | `"No results found in open editors matching '{0}' - "` | `searchView.ts:1843` |
| no results (open editors + excludes) | `"No results found in open editors excluding '{0}' - "` | `searchView.ts:1845` |
| no results (open editors + both) | `"No results found in open editors matching '{0}' excluding '{1}' - "` | `searchView.ts:1841` |
| retry link (cancelled) | `"Search again"` | `searchView.ts:1874` |
| retry link (with patterns) | `"Search again in all files"` | `searchView.ts:1878` |
| retry link (no patterns) | `"Open Settings"` | `searchView.ts:1881` |
| max-results warning | `"The result set only contains a subset of all matches. Be more specific in your search to narrow down the results."` | `searchView.ts:1898` |
| no folder opened | `"You have not opened or specified a folder. Only open files are currently searched - "` + link `"Open Folder"` | `searchView.ts:2203-2206` |
| no folder / empty search aria | `"Empty Search"` | `searchView.ts:1423` |
| text results heading | `"Text Results"` | `searchResultsView.ts:141` |
| AI results heading | `"AI-assisted results"` | `searchResultsView.ts:156` |
| folder row fallback | `"Other files"` | `searchResultsView.ts:204`, `:260` |
| keyword suggestion prefix | `"Search instead for: "` | `searchView.ts:2146` |
| list aria label | `"Search"` | `searchResultsView.ts:514` |
| Replace All enabled label | `"Replace All"` (+ keybinding) | `searchWidget.ts:120` |
| Replace All disabled label | `"Replace All (Submit Search to Enable)"` | `searchWidget.ts:118` |
| title action: cancel | `"Cancel Search"` | `searchActionsTopBar.ts:46` |
| title action: refresh | `"Refresh"` | `searchActionsTopBar.ts:73` |
| title action: collapse | `"Collapse All"` | `searchActionsTopBar.ts:95` |
| title action: expand | `"Expand All"` | `searchActionsTopBar.ts:117` |
| title action: clear | `"Clear Search Results"` | `searchActionsTopBar.ts:139` |
| title action: view as tree | `"View as Tree"` | `searchActionsTopBar.ts:162` |
| title action: view as list | `"View as List"` | `searchActionsTopBar.ts:187` |
| toggle tooltip: case | `"Match Case"` | `findInputToggles.ts:58` |
| toggle tooltip: whole word | `"Match Whole Word"` | `findInputToggles.ts:59` |
| toggle tooltip: regex | `"Use Regular Expression"` | `findInputToggles.ts:60` |
| toggle tooltip: preserve case | `"Preserve Case"` | `replaceInput.ts:39` |
| toggle-replace tooltip | `"Toggle Replace"` | `searchWidget.ts:437` |
| query-details tooltip | `"Toggle Search Details"` | `searchView.ts:507` |
| exclude-settings tooltip | `"Use Exclude Settings and Ignore Files"` | `patternInputWidget.ts:318` |
| open-editors toggle tooltip | `"Search only in Open Editors"` | `patternInputWidget.ts:261` |
| changed-files toggle tooltip | `"Search only in Changed Files (Source Control)"` | `patternInputWidget.ts:244` |
| context-lines toggle tooltip | `"Toggle Context Lines"` | `searchWidget.ts:518` |
| row action: dismiss | `"Dismiss"` | `searchActionsRemoveReplace.ts:60` |
| row action: replace | `"Replace"` | `searchActionsRemoveReplace.ts:155` |
| row action: replace all (file) | `"Replace All"` | `searchActionsRemoveReplace.ts:191` |
| row action: replace all (folder) | `"Replace All"` | `searchActionsRemoveReplace.ts:227` |
| toolbar overflow | `"More Actions..."` | `paneCompositePart.ts:361` |

---

## 6. Needs model / UNKNOWN

| item | why | rule to model |
|---|---|---|
| toggle-replace button height | `height:100%` of a flex child whose height comes from the 26 px textarea row | `searchview.css:29`, `:65-69` |
| toggle-replace icon placement | 16 px border-box width with 8 px horizontal padding ⇒ 0 px content box; glyph overflows, centred by flex | `searchview.css:28`, `:36-38`; `button.css:10`, `:46-49` |
| row action bar padding / item margin | em-based, basis = row font-size 13 px | 0.8em = 10.4 px, 0.4em = 5.2 px, 0.2em = 2.6 px (`searchview.css:311`, `:325`) |
| `.query-details` min-height | `1em` uses the inherited 13 px | `searchview.css:119` |
| description margin-left | em against its own 0.9em font-size | 5.85 px (`iconlabel.css:85-86`) |
| `.pane-body.wide` vs `:not(.wide)` badge/action-bar layout | runtime class | `wide` ⇔ view width > 640 px (`viewPane.ts:135-136`) |
| `.search-view.actions-right` | runtime class from the `search.actionsPosition` setting (`enum: ['auto','right']`, default `'right'`) | `searchview.css:301-306`; `search.contribution.ts:165-174` |
| match line numbers shown/hidden | `search.showLineNumbers` default `false` ⇒ `.matchLineNum` stays `display:none` unless the match spans >1 line | `search.contribution.ts:160-163`; `searchResultsView.ts:474-476`; `searchview.css:278-288` |
| input height when the query wraps | textarea auto-grows from mirror height, capped at 134 px | `inputBox.ts:642-658`; `searchWidget.ts:116` |
| find-match border in dark/light | token `null` ⇒ `1px solid var(--vscode-editor-findMatchHighlightBorder)` is invalid at computed-value time ⇒ no border painted | `searchview.css:370`; `editorColors.ts:172-174` |
| row hover vs. selection precedence | generated stylesheet order: focus → selection → inactive → hover last | `listWidget.ts:929-994` |
| partition title height under modern UI | JS uses 32 px (`AREA_HEIGHT_MODERN_UI`) while CSS keeps 35 px | `part.ts:389`, `part.ts:404` vs `part.css:50` |
| exact bar height of the Replace All action bar vs its label | bar is 25 px, label 16 px codicon + 2·3 px padding = 22 px | `searchview.css:114`; `actionbar.css:41-52` |
| codicon glyph advance/positioning | font metrics of `codicon.ttf`, not in the source tree | UNKNOWN (font-dependent) |
| localization-expanded strings | all strings above are the en source; other locales change width | UNKNOWN by definition |
| `.monaco-list-row` height | set as an inline style by the list from the delegate, no CSS height | `searchResultsView.ts:81-85`; `list.css:34-39` |
