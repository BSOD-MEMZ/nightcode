> **Version note.** The authoritative values now live in `themes/tokens.json`, measured from
> **VS Code 1.104.0** (`f220831`, released 2025-09-09). This document was first written against
> a newer snapshot and some numbers differ; where the two disagree, `tokens.json` wins.
# VS Code design tokens (measured from source)

Source tree: `D:\Dev\nightcode\refs\vscode` (sparse clone).
Snapshot: commit `adf84acb33e978b8c78cb4c9d2f7343766b1d315`, 2026-11-28 13:55:48 UTC
(`git log -1` in the clone). All line numbers below refer to that snapshot.

Method: every number was read out of the checked-out VS Code sources with `read`/`rg`;
none were guessed. CSS values are quoted verbatim. Where VS Code sets a value from
TypeScript instead of CSS (tab height, title-bar height, sidebar default), the TS
constant is quoted and the CSS variable that consumes it is cited.

> Important: these are the **registered default** dark colours (`dark:` field of
> `registerColor(...)`), i.e. the values a theme inherits when it does not override
> the id. They are not necessarily the values of the bundled "Dark+" theme. For
> example `editor.foreground` registers as `#BBBBBB`, while the Dark+ theme overrides
> it with `#D4D4D4` (see `themes/dark_plus.json`). The app should treat these as the
> fallback layer and let a theme JSON override them.

---

## 1. Layout metrics

| # | Metric | Value | Source rule (verbatim) | Source file:line |
|---|--------|-------|------------------------|------------------|
| 1 | Activity bar width | **48 px** | `.monaco-workbench .part.activitybar { width: var(--activity-bar-width, 48px); }` | `src/vs/workbench/browser/parts/activitybar/media/activitybarpart.css:7` |
| 2 | Activity bar width (TS constant) | **48 px** | `static readonly ACTIVITYBAR_WIDTH = 48;` | `src/vs/workbench/browser/parts/activitybar/activitybarPart.ts:51` |
| 3 | Activity bar compact width | **36 px** | `static readonly COMPACT_ACTIVITYBAR_WIDTH = 36;` | `src/vs/workbench/browser/parts/activitybar/activitybarPart.ts:52` |
| 4 | Activity bar action height | **48 px** | `static readonly ACTION_HEIGHT = 48;` | `src/vs/workbench/browser/parts/activitybar/activitybarPart.ts:48` |
| 5 | Activity bar icon size | **24 px** | `static readonly ICON_SIZE = 24;` | `src/vs/workbench/browser/parts/activitybar/activitybarPart.ts:71` |
| 6 | Status bar height | **22 px** | `.monaco-workbench .part.statusbar { ... height: 22px; font-size: 12px; }` | `src/vs/workbench/browser/parts/statusbar/media/statusbarpart.css:10` |
| 7 | Status bar font size | **12 px** | `font-size: 12px;` | `src/vs/workbench/browser/parts/statusbar/media/statusbarpart.css:11` |
| 8 | Status bar item line-height | **22 px** | `line-height: 22px;` | `src/vs/workbench/browser/parts/statusbar/media/statusbarpart.css:59` |
| 9 | Title bar height (custom title bar) | **35 px** | `export const DEFAULT_CUSTOM_TITLEBAR_HEIGHT = 35; // includes space for command center` | `src/vs/platform/window/common/window.ts:469` |
| 10 | Title bar height, command center hidden | **30 px** | `let value = this.isCommandCenterVisible ... ? DEFAULT_CUSTOM_TITLEBAR_HEIGHT : 30;` | `src/vs/workbench/browser/parts/titlebar/titlebarPart.ts:236` |
| 11 | Title bar text line-height | **22 px** | `.monaco-workbench.windows .part.titlebar > .titlebar-container { line-height: 22px; ... }` | `src/vs/workbench/browser/parts/titlebar/media/titlebarpart.css:42-45` |
| 12 | Part title height (sidebar/panel header row) | **35 px** | `.monaco-workbench .part > .title, .monaco-workbench .part > .header-or-footer { height: 35px; ... }` | `src/vs/workbench/browser/media/part.css:48-50` |
| 13 | Part title-label line-height | **35 px** | `.monaco-workbench .part > .title > .title-label { line-height: 35px; ... }` | `src/vs/workbench/browser/media/part.css:61-62` |
| 14 | Editor tab height, default | **35 px** | `normal: 35 as const,` (default part option is `tabHeight: 'default'`) | `src/vs/workbench/browser/parts/editor/editorTabsControl.ts:109`; default at `editor.ts:50` |
| 15 | Editor tab height, compact | **22 px** | `compact: 22 as const,` | `src/vs/workbench/browser/parts/editor/editorTabsControl.ts:110` |
| 16 | Editor tab height, Modern UI experiment | **32 / 28 px** | `modernUI: 32 as const,` / `modernUICompact: 28 as const,` (not the default mode) | `src/vs/workbench/browser/parts/editor/editorTabsControl.ts:114-115` |
| 17 | Tab CSS consumes the TS height | `var(--editor-group-tab-height)` | `.tab { ... height: var(--editor-group-tab-height); ... }` | `src/vs/workbench/browser/parts/editor/media/multieditortabscontrol.css:116` |
| 18 | Tab padding-left | **10 px** | `padding-left: 10px;` | `src/vs/workbench/browser/parts/editor/media/multieditortabscontrol.css:118` |
| 19 | Tab padding-right (tab actions off) | **10 px** | `.tab.close-action-off { padding-right: 10px; }` | `src/vs/workbench/browser/parts/editor/media/multieditortabscontrol.css:535` |
| 20 | Tab action area width | **28 px** | `.tab > .tab-actions { ... width: 28px; }` | `src/vs/workbench/browser/parts/editor/media/multieditortabscontrol.css:456` |
| 21 | Tab border-top width (active/selected indicator) | **1 px** | `.tab.active.tab-border-top:not(:focus) > .tab-border-top-container { ... height: 1px; ... }` | `src/vs/workbench/browser/parts/editor/media/multieditortabscontrol.css:352` |
| 22 | Dirty tab border-top width | **2 px** | `.tab.dirty-border-top:not(:focus) > .tab-border-top-container { ... height: 2px; ... }` | `src/vs/workbench/browser/parts/editor/media/multieditortabscontrol.css:366` |
| 23 | Tab border-bottom width (active) | **1 px** | `height: 1px;` | `src/vs/workbench/browser/parts/editor/media/multieditortabscontrol.css:359` |
| 24 | Tab width, `sizing-fit` | **120 px** | `.tab.sizing-fit { width: 120px; ... }` | `src/vs/workbench/browser/parts/editor/media/multieditortabscontrol.css:217` |
| 25 | Tab min width, `sizing-shrink` | **80 px** | `.tab.sizing-shrink { min-width: 80px; ... }` | `src/vs/workbench/browser/parts/editor/media/multieditortabscontrol.css:240` |
| 26 | Tab fixed sizing min/max | **50 / 160 px** | `min-width: var(..., 50px);` / `max-width: var(..., 160px);` | `src/vs/workbench/browser/parts/editor/media/multieditortabscontrol.css:223-224` |
| 27 | Sidebar default width | **300 px** (clamped to 25 % of window) | `SIDEBAR_SIZE: new InitializationStateKey<number>('sideBar.size', ..., 300)` and `LayoutStateKeys.SIDEBAR_SIZE.defaultValue = Math.min(300, mainContainerDimension.width / 4);` | `src/vs/workbench/browser/layout.ts:3978`; clamp at `layout.ts:4126` |
| 28 | Sidebar minimum width | **170 px** | `readonly minimumWidth: number = 170;` | `src/vs/workbench/browser/parts/sidebar/sidebarPart.ts:48` |
| 29 | Secondary side bar minimum width | **170 px** | `override readonly minimumWidth: number = 170;` | `src/vs/workbench/browser/parts/auxiliarybar/auxiliaryBarPart.ts:64` |
| 30 | Panel (bottom) minimum width | **300 px** | `readonly minimumWidth: number = 300;` | `src/vs/workbench/browser/parts/panel/panelPart.ts:40` |
| 31 | Panel minimum height | **77 px** | `readonly minimumHeight: number = 77;` | `src/vs/workbench/browser/parts/panel/panelPart.ts:42` |
| 32 | Panel default width | **300 px** | `PANEL_SIZE: new InitializationStateKey<number>('panel.size', ..., 300)` | `src/vs/workbench/browser/layout.ts:3980` |
| 33 | Base UI font size | **13 px** | `.monaco-workbench { font-size: 13px; line-height: 1.4em; ... }` | `src/vs/workbench/browser/media/style.css:58-60` |
| 34 | Base UI line-height | **1.4 em** (≈ 18.2 px at 13 px) | `line-height: 1.4em;` | `src/vs/workbench/browser/media/style.css:60` |
| 35 | Editor font size, Windows/Linux | **14 px** | `fontSize: (platform.isMacintosh ? 12 : 14)` | `src/vs/editor/common/config/fontInfo.ts:239-241` |
| 36 | Editor font size, macOS | **12 px** | same expression | `src/vs/editor/common/config/fontInfo.ts:240` |
| 37 | Editor line-height setting default | **0 = automatic** | `lineHeight: 0,` | `src/vs/editor/common/config/fontInfo.ts:242` |
| 38 | Editor auto line-height ratio, Windows/Linux | **1.35 × font size** | `export const GOLDEN_LINE_HEIGHT_RATIO = platform.isMacintosh ? 1.5 : 1.35;` | `src/vs/editor/common/config/fontInfo.ts:14` |
| 39 | Editor auto line-height ratio, macOS | **1.5 × font size** | same expression | `src/vs/editor/common/config/fontInfo.ts:14` |
| 40 | Editor computed line height at 14 px on Windows | **19 px** (`round(1.35 × 14) = round(18.9)`) | `lineHeight = GOLDEN_LINE_HEIGHT_RATIO * fontSize;` then `lineHeight = Math.round(lineHeight);` | `src/vs/editor/common/config/fontInfo.ts:35-36`, `:43` |
| 41 | Editor font family, Windows | **Consolas, 'Courier New', monospace** | `export const DEFAULT_WINDOWS_FONT_FAMILY = 'Consolas, \'Courier New\', monospace';` | `src/vs/editor/common/config/fontInfo.ts:222` |
| 42 | List / tree row height | **22 px** | `static readonly ITEM_HEIGHT = 22;` and `.explorer-item { height: 22px; line-height: 22px; }` | `src/vs/workbench/contrib/files/browser/views/explorerViewer.ts:77`; `src/vs/workbench/contrib/files/browser/media/explorerviewlet.css:17-21`; also `treeView.ts:1245`, `openEditorsView.ts:671` |
| 43 | Tree indent per level | **8 px** | `[treeIndentKey]: { type: 'number', default: 8, minimum: 4, maximum: 40, ... }` | `src/vs/platform/list/browser/listService.ts:1417-1423` |
| 44 | Tree twistie width | **16 px** | `.monaco-tl-twistie { font-size: 10px; ... width: 16px; }` | `src/vs/base/browser/ui/tree/media/tree.css:45-50` |
| 45 | Sidebar section header height | **22 px** | `.monaco-pane-view { --pane-header-size: 22px; }` / `.pane > .pane-header { height: var(--pane-header-size); line-height: var(--pane-header-size); ... }` | `src/vs/base/browser/ui/splitview/paneview.css:10`, `:25-27` |
| 46 | Sidebar section header font | **11 px, bold, uppercase** | `font-size: 11px; font-weight: bold;` + `.title { text-transform: uppercase; }` | `src/vs/base/browser/ui/splitview/paneview.css:28-29`, `:41-43` |
| 47 | Menu item height | **24 px** | `.monaco-menu .monaco-action-bar.vertical .action-menu-item { height: 24px; }` | `src/vs/base/browser/ui/menu/menu.ts:1551-1553` |
| 48 | Menu vertical padding | **4 px top/bottom** | `.monaco-menu .monaco-action-bar.vertical { padding: 4px 0; }` | `src/vs/base/browser/ui/menu/menu.ts:1547-1549` |
| 49 | Menu label horizontal padding | **2 em** | `padding: 0 2em;` | `src/vs/base/browser/ui/menu/menu.ts:1555-1559` |
| 50 | Menu container corner radius | **8 px** (`cornerRadius.large`) | `.monaco-menu-container { border-radius: var(--vscode-cornerRadius-large); }` | `src/vs/base/browser/ui/menu/menu.ts:1386-1388`; token value at `src/vs/platform/theme/common/sizes/baseSizes.ts:102-104` |
| 51 | Corner radius xSmall | **2 px** | `registerSize('cornerRadius.xSmall', sizeForAllThemes(2, 'px'), ...)` | `src/vs/platform/theme/common/sizes/baseSizes.ts:94-96` |
| 52 | Corner radius small | **4 px** | `sizeForAllThemes(4, 'px')` | `src/vs/platform/theme/common/sizes/baseSizes.ts:98-100` |
| 53 | Corner radius medium | **6 px** | `sizeForAllThemes(6, 'px')` | `src/vs/platform/theme/common/sizes/baseSizes.ts:90-92` |
| 54 | Corner radius large | **8 px** | `sizeForAllThemes(8, 'px')` | `src/vs/platform/theme/common/sizes/baseSizes.ts:102-104` |
| 55 | Corner radius xLarge | **12 px** | `sizeForAllThemes(12, 'px')` | `src/vs/platform/theme/common/sizes/baseSizes.ts:106-108` |
| 56 | Corner radius circle | **9999 px** | `sizeForAllThemes(9999, 'px')` | `src/vs/platform/theme/common/sizes/baseSizes.ts:110-112` |
| 57 | Control radius (button / input box) | **4 px** | `.monaco-button { ... border-radius: 4px; }` / `.monaco-inputbox { ... border-radius: 4px; }` | `src/vs/base/browser/ui/button/button.css:11`; `src/vs/base/browser/ui/inputbox/inputBox.css:11` |
| 58 | Spacing ramp | **2, 4, 6, 8, 10, 12, 16, 20, 24, 28, 32, 36, 40 px** (4 px base) | `spacingSize20 ... spacingSize400` registrations | `src/vs/platform/theme/common/sizes/baseSizes.ts:126-180` |
| 59 | Elevation shadow `sm` | **0 0 4px rgba(0,0,0,0.08)** | `--vscode-shadow-sm: 0 0 4px rgba(0, 0, 0, 0.08);` | `src/vs/workbench/browser/media/style.css:68` |
| 60 | Elevation shadow `md` | **0 0 6px rgba(0,0,0,0.08)** | `--vscode-shadow-md: 0 0 6px rgba(0, 0, 0, 0.08);` | `src/vs/workbench/browser/media/style.css:69` |
| 61 | Elevation shadow `lg` (menus) | **0 0 12px rgba(0,0,0,0.14)** | `--vscode-shadow-lg: 0 0 12px rgba(0, 0, 0, 0.14);` | `src/vs/workbench/browser/media/style.css:70` |
| 62 | Elevation shadow `xl` | **0 0 20px rgba(0,0,0,0.15)** | `--vscode-shadow-xl: 0 0 20px rgba(0, 0, 0, 0.15);` | `src/vs/workbench/browser/media/style.css:71` |
| 63 | Active-tab depth shadow | **0 8px 12px rgba(0,0,0,0.02)** | `--vscode-shadow-active-tab: 0 8px 12px rgba(0, 0, 0, 0.02);` | `src/vs/workbench/browser/media/style.css:72` |
| 64 | Editor vertical scrollbar width | **14 px** | `verticalScrollbarSize: 14,` / `verticalSliderSize: 14,` | `src/vs/editor/common/config/editorOptions.ts:4317-4318` |
| 65 | Editor horizontal scrollbar height | **12 px** | `horizontalScrollbarSize: 12,` / `horizontalSliderSize: 12,` | `src/vs/editor/common/config/editorOptions.ts:4315-4316` |
| 66 | Scrollbar arrow size | **11 px** | `arrowSize: 11,` (defaults); `arrowSize: (typeof opts.arrowSize !== 'undefined' ? opts.arrowSize : 11)` | `src/vs/editor/common/config/editorOptions.ts:4311`; `src/vs/base/browser/ui/scrollbar/scrollableElement.ts:788` |
| 67 | Workbench default scrollbar thickness | **10 px** | `export const DEFAULT_SCROLLBAR_SIZE = 10;` | `src/vs/base/browser/ui/scrollbar/scrollableElement.ts:38` |
| 68 | Scrollbar fade transition | **100 ms linear** (fade out 800 ms) | `.monaco-scrollable-element > .visible { ... transition: opacity 100ms linear; }` / `.invisible.fade { transition: opacity 800ms linear; }` | `src/vs/base/browser/ui/scrollbar/media/scrollbars.css:12-28` |
| 69 | Status bar background transition | **0.15 s ease-out** | `.monaco-workbench.monaco-enable-motion .part.statusbar { transition: background-color 0.15s ease-out; }` | `src/vs/workbench/browser/parts/statusbar/media/statusbarpart.css:16-18` |
| 70 | Pane expand/collapse transition | **0.15 s ease-out** | `.monaco-pane-view.animated .split-view-view { transition-duration: 0.15s; transition-timing-function: ease-out; }` | `src/vs/base/browser/ui/splitview/paneview.css:121-124` |
| 71 | Menu open animation | **250 ms, cubic-bezier(0.22, 1, 0.36, 1)** | `CONTEXT_VIEW_MENU_MOTION_OPEN_DURATION_MS = 250;` / `CONTEXT_VIEW_MENU_MOTION_EASING = 'cubic-bezier(0.22, 1, 0.36, 1)';` | `src/vs/base/browser/ui/contextview/contextview.ts:136-137` |
| 72 | Menu close animation | **150 ms** | `CONTEXT_VIEW_MENU_MOTION_CLOSE_ANIMATION_DURATION = 150;` | `src/vs/base/browser/ui/contextview/contextview.ts:127` |

Derived values are marked as such in the rule column. Metrics 40 is the only
arithmetic derivation (1.35 × 14 = 18.9 → `Math.round` → 19); everything else is
a literal in the source.

---

## 2. Colour tokens (registered dark defaults)

All ids are registered through `registerColor(id, { dark, light, hcDark, hcLight }, ...)`.
The "Default dark" column is the literal `dark:` value, or the computed result when
the value is an alias/transform. Computed alpha hex uses the same rounding as
`Color.toString()`: `_toTwoDigitHex(Math.round(a * 255))`
(`src/vs/base/common/color.ts:651`), with `transparent(factor)` multiplying alpha
(`src/vs/base/common/color.ts:461-464`).

| ID | Default dark | Registration | Source file:line |
|----|--------------|--------------|------------------|
| `editor.background` | **#1E1E1E** | `{ light: '#ffffff', dark: '#1E1E1E', ... }` | `src/vs/platform/theme/common/colors/editorColors.ts:19-21` (dark at :20) |
| `editor.foreground` | **#BBBBBB** | `{ light: '#333333', dark: '#BBBBBB', ... }` | `src/vs/platform/theme/common/colors/editorColors.ts:23-25` (dark at :24) |
| `editorWidget.background` | **#252526** | `{ dark: '#252526', light: '#F3F3F3', ... }` | `src/vs/platform/theme/common/colors/editorColors.ts:49-51` (dark at :50) |
| `editorWidget.border` | **#CCCCCC33** | `{ dark: transparent(editorWidgetForeground, 0.2), ... }` where `editorWidgetForeground = foreground = #CCCCCC` → alpha `round(0.2×255)=51=0x33` | `src/vs/platform/theme/common/colors/editorColors.ts:57-59` (dark at :58) |
| `widget.shadow` | **#0000005C** | `{ dark: transparent(Color.black, .36), ... }` → alpha `round(0.36×255)=92=0x5C` | `src/vs/platform/theme/common/colors/editorColors.ts:343-345` (dark at :344) |
| `widget.border` | *null* (no default) | `{ dark: null, light: null, hcDark: contrastBorder, hcLight: contrastBorder }` | `src/vs/platform/theme/common/colors/editorColors.ts:347-349` |
| `focusBorder` | **#007FD4** | `{ dark: '#007FD4', light: '#0090F1', ... }` | `src/vs/platform/theme/common/colors/baseColors.ts:37-39` (dark at :38) |
| `foreground` | **#CCCCCC** | `{ dark: '#CCCCCC', light: '#616161', ... }` | `src/vs/platform/theme/common/colors/baseColors.ts:13-15` (dark at :14) |
| `descriptionForeground` | **#CCCCCCB3** | `{ ..., dark: transparent(foreground, 0.7), ... }` → alpha `round(0.7×255)=179=0xB3` | `src/vs/platform/theme/common/colors/baseColors.ts:29-31` (dark at :30) |
| `sideBar.background` | **#252526** | `{ dark: '#252526', light: '#F3F3F3', ... }` | `src/vs/workbench/common/theme.ts:625-630` (dark at :626) |
| `sideBar.border` | *null* (no default) | `{ dark: null, light: null, ... }` | `src/vs/workbench/common/theme.ts:634-639` |
| `sideBarSectionHeader.background` | **#80808033** | `{ dark: Color.fromHex('#808080').transparent(0.2), ... }` → alpha `51=0x33` | `src/vs/workbench/common/theme.ts:654-659` (dark at :655) |
| `statusBar.background` | **#007ACC** | `{ dark: '#007ACC', light: '#007ACC', ... }` | `src/vs/workbench/common/theme.ts:303-308` (dark at :304) |
| `statusBar.foreground` | **#FFFFFF** | `{ dark: '#FFFFFF', light: '#FFFFFF', ... }` | `src/vs/workbench/common/theme.ts:294-299` (dark at :295) |
| `activityBar.background` | **#333333** | `{ dark: '#333333', light: '#2C2C2C', ... }` | `src/vs/workbench/common/theme.ts:407-412` (dark at :408) |
| `activityBar.foreground` | **#FFFFFF** | `{ dark: Color.white, light: Color.white, ... }` | `src/vs/workbench/common/theme.ts:414-419` (dark at :415) |
| `titleBar.activeBackground` | **#3C3C3C** | `{ dark: '#3C3C3C', light: '#DDDDDD', ... }` | `src/vs/workbench/common/theme.ts:813-818` (dark at :814) |
| `titleBar.activeForeground` | **#CCCCCC** | `{ dark: '#CCCCCC', light: '#333333', ... }` | `src/vs/workbench/common/theme.ts:799-804` (dark at :800) |
| `titleBar.border` | *null* (no default) | `{ dark: null, light: null, ... }` | `src/vs/workbench/common/theme.ts:844-849` |
| `tab.activeBackground` | **#1E1E1E** | alias of `editorBackground` (no literal dark value) | `src/vs/workbench/common/theme.ts:32`; alias target at `editorColors.ts:20` |
| `tab.inactiveBackground` | **#2D2D2D** | `{ dark: '#2D2D2D', light: '#ECECEC', ... }` | `src/vs/workbench/common/theme.ts:36-41` (dark at :37) |
| `tab.border` | **#252526** | `{ dark: '#252526', light: '#F3F3F3', ... }` | `src/vs/workbench/common/theme.ts:103-108` (dark at :104) |
| `tab.activeBorderTop` | *null* (no default) | `{ dark: null, light: null, hcDark: null, hcLight: '#B5200D' }`; width is still 1 px when a theme sets a colour | `src/vs/workbench/common/theme.ts:128-133` (dark at :129) |
| `editorGroup.border` | **#444444** | `{ dark: '#444444', light: '#E7E7E7', ... }` | `src/vs/workbench/common/theme.ts:241-246` (dark at :242) |
| `editorGroupHeader.tabsBackground` | **#252526** | `{ dark: '#252526', light: '#F3F3F3', ... }` | `src/vs/workbench/common/theme.ts:221-226` (dark at :222) |
| `panel.background` | **#1E1E1E** | alias of `editorBackground` | `src/vs/workbench/common/theme.ts:497` |
| `panel.border` | **#80808059** | `{ dark: Color.fromHex('#808080').transparent(0.35), ... }` → alpha `round(89.25)=89=0x59` | `src/vs/workbench/common/theme.ts:499-504` (dark at :500) |
| `list.hoverBackground` | **#2A2D2E** | `{ dark: '#2A2D2E', light: '#F0F0F0', ... }` | `src/vs/platform/theme/common/colors/listColors.ts:65-67` (dark at :66) |
| `list.activeSelectionBackground` | **#04395E** | `{ dark: '#04395E', light: '#0060C0', ... }` | `src/vs/platform/theme/common/colors/listColors.ts:33-35` (dark at :34) |
| `list.inactiveSelectionBackground` | **#37373D** | `{ dark: '#37373D', light: '#E4E6F1', ... }` | `src/vs/platform/theme/common/colors/listColors.ts:45-47` (dark at :46) |
| `list.focusOutline` | **#007FD4** | alias of `focusBorder` | `src/vs/platform/theme/common/colors/listColors.ts:25-27` (dark at :26) |
| `input.background` | **#3C3C3C** | `{ dark: '#3C3C3C', light: Color.white, ... }` | `src/vs/platform/theme/common/colors/inputColors.ts:20-22` (dark at :21) |
| `input.border` | *null* (no default) | `{ dark: null, light: null, ... }` | `src/vs/platform/theme/common/colors/inputColors.ts:28-30` |
| `dropdown.background` | **#3C3C3C** | `{ dark: '#3C3C3C', light: Color.white, ... }` | `src/vs/platform/theme/common/colors/inputColors.ts:94-96` (dark at :95) |
| `dropdown.foreground` | **#F0F0F0** | `{ dark: '#F0F0F0', light: foreground, ... }` | `src/vs/platform/theme/common/colors/inputColors.ts:102-104` (dark at :103) |
| `menu.background` | **#3C3C3C** | alias of `dropdown.background` | `src/vs/platform/theme/common/colors/menuColors.ts:25-27` (alias at :26) |
| `menu.foreground` | **#F0F0F0** | alias of `dropdown.foreground` | `src/vs/platform/theme/common/colors/menuColors.ts:21-23` (alias at :22) |
| `menu.selectionBackground` | **#04395E** | alias of `list.activeSelectionBackground` | `src/vs/platform/theme/common/colors/menuColors.ts:33-35` (alias at :34) |
| `menu.border` | *null* (no default) | `{ dark: null, light: null, ... }` | `src/vs/platform/theme/common/colors/menuColors.ts:17-19` |
| `menu.separatorBackground` | **#CCCCCC33** | `{ dark: transparent(foreground, 0.2), ... }` → alpha `51=0x33` | `src/vs/platform/theme/common/colors/menuColors.ts:41-43` (dark at :42) |
| `scrollbarSlider.background` | **#79797966** | `{ dark: Color.fromHex('#797979').transparent(0.4), ... }` → alpha `round(102)=102=0x66` | `src/vs/platform/theme/common/colors/miscColors.ts:56-58` (dark at :57) |
| `scrollbarSlider.hoverBackground` | **#646464B3** | `{ dark: Color.fromHex('#646464').transparent(0.7), ... }` → alpha `round(178.5)=179=0xB3` | `src/vs/platform/theme/common/colors/miscColors.ts:60-62` (dark at :61) |
| `scrollbarSlider.activeBackground` | **#BFBFBF66** | `{ dark: Color.fromHex('#BFBFBF').transparent(0.4), ... }` → alpha `102=0x66` | `src/vs/platform/theme/common/colors/miscColors.ts:64-66` (dark at :65) |
| `scrollbar.shadow` | **#000000** | `{ dark: '#000000', light: '#DDDDDD', ... }` | `src/vs/platform/theme/common/colors/miscColors.ts:52-54` (dark at :53) |
| `scrollbar.background` | *null* (no default) | `registerColor('scrollbar.background', null, ...)` | `src/vs/platform/theme/common/colors/miscColors.ts:68-70` |
| `statusBar.noFolderBackground` | **#68217A** | `{ dark: '#68217A', light: '#68217A', ... }` | `src/vs/workbench/common/theme.ts:317-322` (dark at :318) |
| `activityBar.inactiveForeground` | **#FFFFFF66** | `{ ..., dark: transparent(ACTIVITY_BAR_FOREGROUND, 0.4), ... }` → alpha `102=0x66` on `#FFFFFF` | `src/vs/workbench/common/theme.ts:421-426` (dark at :422) |
| `tab.unfocusedInactiveBackground` | **#2D2D2D** | alias of `tab.inactiveBackground` | `src/vs/workbench/common/theme.ts:43` |
| `editorGroupHeader.tabsBorder` | *null* (no default) | `registerColor('editorGroupHeader.tabsBorder', null, ...)` | `src/vs/workbench/common/theme.ts:230` |

Note on 8-digit hex: VS Code emits `#RRGGBBAA` (alpha last). Direct2D needs
`D2D1_COLOR_F { r, g, b, a }` with straight (non-premultiplied) floats.

---

## 3. Not found / inferred / corrections to the brief

These are the places where the requested token did **not** exist as a literal CSS
number, or where the usual assumption is wrong for this snapshot:

1. **Title bar height is not a CSS rule.** `titlebarpart.css` only sets
   `display: flex` and a shadow on `.part.titlebar` (lines 7-11); the height is
   computed in TypeScript: `DEFAULT_CUSTOM_TITLEBAR_HEIGHT = 35`
   (`platform/window/common/window.ts:469`) when the command center is visible,
   otherwise `30` (`titlebarPart.ts:236`). 35 is the default desktop value.
2. **Tab height is not literally `.tab { height: 35px }`.** The value lives in
   `EditorTabsControl.EDITOR_TAB_HEIGHT.normal = 35`
   (`editorTabsControl.ts:109`), is written to the CSS variable
   `--editor-group-tab-height` by `updateTabHeight()` (`editorTabsControl.ts:680`),
   and `.tab { height: var(--editor-group-tab-height); }` consumes it
   (`multieditortabscontrol.css:116`). `compact` and the Modern UI experiment have
   their own values (22 / 32 / 28).
3. **`lineHeight: 1.5` is macOS-only.** The auto ratio is
   `GOLDEN_LINE_HEIGHT_RATIO = 1.5` on macOS but **1.35 on Windows/Linux**
   (`fontInfo.ts:14`). With the default 14 px editor font on Windows the resulting
   line height is **19 px**, not 21 px. `tokens.json` therefore uses 1.35 and also
   records the computed 19 px.
4. **`uiFontSize` is 13 px, not 12 px.** 13 px is the workbench base
   (`style.css:59`); 12 px is only the status bar override
   (`statusbarpart.css:11`). Pane headers are 11 px (`paneview.css:28`).
5. **`scrollbarWidth: 14` is editor-only.** The editor's vertical scrollbar is
   14 px and its horizontal one 12 px (`editorOptions.ts:4315-4318`); generic
   workbench scrollables default to **10 px**
   (`scrollableElement.ts:38`). Both are recorded.
6. **`radius: 4` is not the token ramp.** The token ramp is 2 / 4 / 6 / 8 / 12
   (`baseSizes.ts:90-112`); menus use `cornerRadius.large` (8 px,
   `menu.ts:1387`), while buttons and input boxes happen to use a literal 4 px
   (`button.css:11`, `inputBox.css:11`). `tokens.json` uses 4 as the generic
   control radius and also records the ramp.
7. **No global "list padding".** The list widget CSS
   (`src/vs/base/browser/ui/list/list.css`) sets no horizontal padding on rows;
   Explorer rows are 22 px tall and indentation comes from the tree render level
   (8 px per level, `listService.ts:1419`) plus a 16 px twistie
   (`tree.css:50`). There is no single measured "list padding" value to quote.
8. **Tab border-top default colour is null.** The 1 px height is unconditional
   when the indicator is enabled, but `tab.activeBorderTop` defaults to `null`
   (`theme.ts:128-133`), so a theme (or the app) must supply the colour; the dirty
   variant is 2 px (`multieditortabscontrol.css:366`).
9. **`widget.shadow` has no geometry in the registry.** Only the colour
   `#0000005C` is registered (`editorColors.ts:343-345`). The elevation
   geometries live as CSS variables (`--vscode-shadow-sm/md/lg/xl`,
   `style.css:68-71`); widgets choose their own spread/blur.
10. **The default editor font is not Cascadia Code.** The Windows default family
    string is `Consolas, 'Courier New', monospace` (`fontInfo.ts:222`); Cascadia
    Code is not part of this default chain.
11. **Sidebar default width is dynamic.** The stored default is 300 px
    (`layout.ts:3978`), but on first run / small windows it is replaced by
    `Math.min(300, windowWidth / 4)` (`layout.ts:4126`, repeated at `:4223`).
    For a normal desktop window the effective value is 300 px.
12. **No "spacing unit" constant exists.** VS Code registers an explicit spacing
    ramp (2..40 px, `baseSizes.ts:126-180`); the 4 px grid is a project
    convention (NightCode `Theme::spacingUnit`), not a VS Code token. `tokens.json`
    keeps `spacingUnit: 4` plus the measured ramp.
13. This snapshot contains the "Modern UI / floating panels" experiment
    (`activitybarPart.ts:54-57`, `editorTabsControl.ts:111-117`). The classic
    values (48 px activity bar, 35 px tabs, non-floating panels) were used above;
    the experiment's compact/floating values are noted but not used as defaults.

---

## 4. How to port this to Win32 / Direct2D

### Units: CSS px → DIP

A CSS pixel is a logical pixel: at 100 % scaling 1 px = 1 DIP. Direct2D works in
DIPs when the render target DPI is set, so keep every token value as a `float`
DIP and let D2D scale it:

- Call `SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)`
  at startup.
- Create the `ID2D1HwndRenderTarget` with pixel size = `GetClientRect` size and
  DPI = `96.0 * dpiScale` (`GetDpiForWindow(hwnd) / 96.0`), or call
  `renderTarget->SetDpi(96.0f * scale, 96.0f * scale)`. Then all geometry can be
  written directly in the token values above.
- NightCode already funnels logical pixels through `S()`/`D()`; a token value is
  a logical/DIP value and should **not** be pre-multiplied by DPI a second time.
- The 4 px spacing ramp is a plain multiple: `x = n * Theme::spacingUnit`.

### Border radius → `D2D1 RoundedRect`

CSS `border-radius: r` maps to a quarter-ellipse of radius `r` in each corner:

```cpp
D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, r, r);
rt->FillRoundedRectangle(rr, brush);   // background
rt->DrawRoundedRectangle(rr, brush, 1.0f); // 1 px border, centred on the path
```

- Controls/buttons/inputs: `r = 4` (`button.css:11`, `inputBox.css:11`).
- Menus/popups: `r = 8` (`cornerRadius.large`, `menu.ts:1387`).
- Small badges/labels: `r = 2`.
- Pills/toggles: `r = rect.height / 2` (`cornerRadius.circle` 9999 px is CSS's
  "fully rounded" sentinel).
- CSS borders are drawn **inside** the box (`box-sizing: border-box`). For a crisp
  1 px border, inset the geometry by 0.5 DIP before stroking, or stroke the
  rounded rect at exactly `r - 0.5` with width 1.0.

### Box shadow → D2D blur approximation

CSS `box-shadow: 0 0 Npx rgba(0,0,0,A)` has no Direct2D primitive. Options, in
order of quality:

1. **Gaussian blur effect** (best): draw the rounded-rect silhouette into an
   `ID2D1Bitmap`, run `CLSID_D2D1GaussianBlur` on an `ID2D1DeviceContext` with
   `stdDeviation ≈ N / 2` (4 px blur → 2.0, 6 px → 3.0, 12 px → 6.0), draw the
   blurred bitmap behind the panel. Offsets are zero for all four elevation
   shadows, so no translation is needed.
2. **Layered alpha falloff** (cheap, no effects): draw 3-4 concentric rounded
   rects, each expanded by 1-2 DIP and with alpha scaled by
   `A * (0.5, 0.3, 0.15, 0.05)`; this reads convincingly at 96-144 DPI and costs
   only a handful of fills.

Use the measured values: `sm 0 0 4px rgba(0,0,0,.08)`, `md 0 0 6px rgba(0,0,0,.08)`,
`lg 0 0 12px rgba(0,0,0,.14)` for menus, `xl 0 0 20px rgba(0,0,0,.15)`
(`style.css:68-71`). The `widget.shadow` colour `#0000005C` can be the brush for
editor widgets, but it carries no geometry; pick blur ≈ 8 px for find/replace
style widgets.

Caching: render the shadow into a cached bitmap/effect per DPI and per size; do
not re-blur every frame. Invalidate only on resize/theme change.

### CSS transitions → timer interpolation

VS Code's own measured timings are short: status-bar background `0.15s ease-out`
(`statusbarpart.css:17`), pane expand/collapse `0.15s ease-out`
(`paneview.css:121-124`), scrollbar fade `100ms`/`800ms` linear
(`scrollbars.css:18,27`), menu open `250ms cubic-bezier(0.22,1,0.36,1)` and close
`150ms` (`contextview.ts:127,136-137`).

For hover/press/selection fades in the native app, use the conventional
**120-180 ms with `cubic-bezier(0.4, 0.0, 0.2, 1)`** (Material standard easing):
this is a port recommendation, not a literal VS Code constant. Implementation:

- Store `{ startTick, durationMs, from, to, bezier }` per animated property.
- On each `WM_TIMER` (16 ms `SetTimer`, or a `std::chrono::steady_clock` driven
  `InvalidateRect` loop) compute `t = clamp(elapsed / duration, 0, 1)`, then
  `e = CubicBezier(0.4, 0.0, 0.2, 1.0, t)` (Newton-Raphson on x, 4-8 iterations,
  or a 64-entry precomputed LUT). `value = from + (to - from) * e`.
- Lerp colour channels independently in sRGB (straight alpha); do not lerp hex
  strings.
- Honour the OS reduced-motion setting:
  `SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, ...)`; if disabled, set the
  end value immediately.
- Menus should use the measured 250 ms open / 150 ms close with
  `cubic-bezier(0.22, 1, 0.36, 1)` if matching VS Code exactly matters.

### Font stack → DirectWrite family fallback

Measured families:

- UI (Windows): `"Segoe WPC", "Segoe UI", sans-serif`
  (`src/vs/workbench/browser/media/style.css:28`).
- UI (Simplified Chinese): `"Segoe WPC", "Segoe UI", "vscode-digit-full-stop",
  "Microsoft YaHei", sans-serif` (`style.css:29`). The `vscode-digit-full-stop`
  face is a local SimSun alias limited to U+2488-U+2490 (`style.css:22-26`).
- Editor: `Consolas, 'Courier New', monospace` (`fontInfo.ts:222`).

DirectWrite does not accept a CSS generic list, so resolve the chain yourself:

```cpp
// For each family in the token list, ask the system collection.
IDWriteFontCollection* coll = nullptr;
factory->GetSystemFontCollection(&coll);
UINT32 index; BOOL exists;
if (SUCCEEDED(coll->FindFamilyName(L"Segoe UI", &index, &exists)) && exists) {
    factory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        13.0f, L"en-us", &format);
}
```

Use the first family that exists, then the next. For CJK, prepend
`Microsoft YaHei` when the text contains CJK; `Segoe UI` falls back through
DirectWrite's own font fallback for missing glyphs, but an explicit chain gives
predictable metrics.

Font sizes are in DIPs: 13 px UI (`style.css:59`), 12 px status bar
(`statusbarpart.css:11`), 11 px pane headers (`paneview.css:28`), 14 px editor
(`fontInfo.ts:239-241`). For the editor, create the format with
`fontSize = 14.0f` and set line spacing explicitly:

```cpp
format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM,
                       19.0f,   // computed line height: round(1.35 * 14)
                       15.2f);  // baseline: ~0.8 * line height
```

Monospace grid: all editor glyph advances must be integral at the chosen size for
the caret/selection to line up; DirectWrite gives fractional advances, so either
round each glyph advance or use `IDWriteTextLayout` with
`DWRITE_TEXT_ALIGNMENT_LEADING` and a fixed tab width of `n * spaceAdvance`.
The default `Consolas` at 14 px yields ~8 px cell width; measure it once with
`IDWriteTextLayout::GetMetrics` and cache it.

### Colour conversion

`#RRGGBB` → `D2D1::ColorF(r/255.0f, g/255.0f, b/255.0f, 1.0f)`.
`#RRGGBBAA` → same with `a = AA/255.0f` (straight alpha; D2D brushes take
straight alpha and premultiply internally). Do not feed CSS hex to
`D2D1::ColorF(uint32)` directly: that helper expects `0xRRGGBB`, dropping alpha
semantics.

### Putting it together (panel recipe)

Activity bar 48 DIP wide, `activityBar.background #333333`, 48 DIP action rows
with 24 DIP icons; sidebar 300 DIP (min 170) of `sideBar.background #252526`,
35 DIP part title, 22 DIP section headers in 11 px bold uppercase, 22 DIP list
rows with 8 DIP indent; status bar 22 DIP of `#007ACC` with 12 px white text;
editor tabs 35 DIP tall, 10 DIP left padding, 28 DIP action area, 1 DIP top
indicator (colour from theme), active tab `#1E1E1E`, inactive `#2D2D2D`; menus
24 DIP items, 4 DIP vertical padding, 8 DIP radius, `#3C3C3C` background,
`#04395E` selection, shadow `0 0 12px rgba(0,0,0,.14)`.

---

## 5. Verification

- Snapshot: `git -C D:\Dev\nightcode\refs\vscode rev-parse HEAD` →
  `adf84acb33e978b8c78cb4c9d2f7343766b1d315`.
- Sparse paths: `src/vs/base/browser`, `src/vs/base/common`,
  `src/vs/editor/common/config`, `src/vs/platform/list`,
  `src/vs/platform/theme`, `src/vs/platform/window`, `src/vs/workbench/browser`,
  `src/vs/workbench/common`, `src/vs/workbench/contrib/files/browser`,
  `src/vs/workbench/services/layout`.
- Every metric/colour above was read with `read` or located with `rg` in this
  tree; line numbers are from the files as checked out at the snapshot above.
- The only arithmetic not literally present in source is the computed line height
  (19 px) and the computed 8-digit alpha hex for `transparent(...)` tokens; both
  formulas are cited inline.
