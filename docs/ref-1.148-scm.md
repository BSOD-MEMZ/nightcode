# VS Code 1.148.0 — SCM surfaces: exact layout/style facts

Source root: `D:\Dev\nightcode\build\vscode-ref\vscode-1.148.0`

## 0. Citation conventions and global facts

All paths are relative to that root.

* `src/…` — workbench/product source (`src/vs/…` shortened as shown in each citation, e.g. `workbench/browser/media/part.css:50` = `src/vs/workbench/browser/media/part.css:50`).
* `ext:…` — bundled extension source, relative to `extensions/` (e.g. `ext:git/src/repository.ts:1058`).
* `needs model` — value is not resolvable from source alone (percentages, `em`, `ch`, `flex: auto`, content-sized boxes). The governing rule is given.

### 0.1 CRITICAL: 1.148 ships "Modern UI" ON by default

| property | value | source |
|---|---|---|
| `workbench.experimental.modernUI` default | `true` | `workbench/browser/workbench.contribution.ts:857-862` |
| `workbench.experimental.modernUIUppercaseViewHeaders` default | `false` | `workbench/browser/workbench.contribution.ts:863-868` |
| effect | adds class `.modern-ui` (plus `.modern-ui-compact`, `.modern-ui-tabs`, `.modern-ui-notifications-dialogs`) to the workbench container | `contrib/modernUI/browser/modernUI.contribution.ts:62-66, 190-201` |
| visible consequence | **part title bar is 32 px, not 35 px**; **view pane header is 28 px, not 22 px**; header/case rules change | `contrib/modernUI/browser/media/padding.css:49-69`; `contrib/modernUI/browser/media/paneHeaders.css:90-96`; `contrib/modernUI/browser/modernUI.contribution.ts:26, 211-217` |

Both variants are tabulated below. Use the `modern-ui` rows for a 1.148-default pixel match.

### 0.2 Design-token resolution (needed by several rules below)

Registered in `platform/theme/common/sizes/baseSizes.ts`:

| token | px value | source |
|---|---|---|
| `--vscode-spacing-size20` | 2 | baseSizes.ts:130-132 |
| `--vscode-spacing-size40` | 4 | :134-136 |
| `--vscode-spacing-size60` | 6 | :138-140 |
| `--vscode-spacing-size80` | 8 | :142-144 |
| `--vscode-spacing-size100` | 10 | :146-148 |
| `--vscode-spacing-size120` | 12 | :150-152 |
| `--vscode-spacing-size160` | 16 | :154-156 |
| `--vscode-spacing-size200` | 20 | :158-160 |
| `--vscode-spacing-size240` | 24 | :162-164 |
| `--vscode-spacing-size280` | 28 | :166-168 |
| `--vscode-spacing-sizeNone` | 0 | :126-128 |
| `--vscode-fontSize-heading1/2/3` | 26 / 18 / 13 | :35-45 |
| `--vscode-fontSize-body1` | 13 | :47-49 |
| `--vscode-fontSize-body2` | 11 | :51-53 |
| `--vscode-fontSize-label1` | 12 | :55-57 |
| `--vscode-fontSize-label2` | 11 | :59-61 |
| `--vscode-fontSize-label3` | 10 | :63-65 |
| `--vscode-fontWeight-regular` | 400 | :72-74 |
| `--vscode-fontWeight-semiBold` | 600 | :76-78 |
| `--vscode-codiconFontSize` | 16 | :80-82 |
| `--vscode-codiconFontSize-compact` | 12 | :84-86 |
| `--vscode-cornerRadius-medium` | 6 | :90-92 |
| `--vscode-cornerRadius-small` | 4 | :98-100 |
| `--vscode-cornerRadius-large` | 8 | :102-104 |
| `--vscode-cornerRadius-circle` | 9999 | :110-112 |
| `--vscode-strokeThickness` | 1 | :116-118 |

Base list/tree metrics used by both SCM surfaces:

| property | value | source |
|---|---|---|
| tree indent per level (`workbench.tree.indent`) | default **8** px (min 4, max 40) | `platform/list/browser/listService.ts:1417-1422` |
| default indent fallback | 8 | `base/browser/ui/tree/abstractTree.ts:353, 358-359` |
| row indent formula | `indentSize = defaultIndent + (depth − 1) × indent` (depth is 1-based) | abstractTree.ts:451 |
| twistie inline padding-left | `indentSize` px | abstractTree.ts:499 |
| `.monaco-tl-indent` (guides) width | `indentSize + indent − 16` px, `position:absolute; left:16px` | abstractTree.ts:500; `base/browser/ui/tree/media/tree.css:16-22` |
| `.monaco-tl-twistie` | `width:16px; padding-right:6px; font-size:10px; text-align:right; transform:translateX(3px)` | tree.css:45-55 |
| `.monaco-tl-row` | `display:flex; height:100%; align-items:center` | tree.css:6-11 |
| `.monaco-list-row` | `position:absolute; box-sizing:border-box; width:100%; overflow:hidden` | `base/browser/ui/list/list.css:34-39` |
| codicon base glyph | `font: normal normal normal 16px/1 codicon` | `base/browser/ui/codicons/codicon/codicon.css:12-13` |
| action-bar icon box | `.action-item .codicon { width:16px; height:16px; display:flex; align-items:center }` | `base/browser/ui/actionbar/actionbar.css:41-46` |
| action-bar label default | `font-size:11px; padding:3px; border-radius:var(--vscode-cornerRadius-medium)` | actionbar.css:48-54 |

---

## 1. Left sidebar part title (bar above a sidebar view container)

### 1.1 Structure

`CompositePart.createTitleArea` builds `.composite.title` → `.title-label > h2` + `.title-actions` (toolbar) (`workbench/browser/parts/compositePart.ts:405-436, 442-446`).
`PaneCompositePart` additionally inserts `.global-actions` first (`workbench/browser/parts/paneCompositePart.ts:350-367`).

### 1.2 Bar geometry

| property | base (modernUI off) | modern-ui (1.148 default) | source |
|---|---|---|---|
| height | **35 px** | **32 px** | `workbench/browser/media/part.css:50`; `contrib/modernUI/browser/media/padding.css:51-53` |
| display | flex | flex | part.css:51 |
| box-sizing | border-box | border-box | part.css:52 |
| overflow | hidden | hidden | part.css:53 |
| padding-left (all parts) | 8 px | 2 px | part.css:57; padding.css:54 |
| padding-right (all parts) | 8 px | 8 px (unchanged) | part.css:58 |
| `.title` padding-left | 8 px | **4 px** | part.css:57; padding.css:57-58 |
| `.title` padding-right | 8 px | **4 px** | part.css:58; padding.css:59 |
| `.header-or-footer` padding-left/right | 8 / 8 px | 2 px left | part.css:57-58; padding.css:54 |
| progress bar top offset | 33 px ("bottom of the 35px height title container") | 33 px (rule not overridden) | part.css:109-114 |

### 1.3 Title label

| property | base | modern-ui | source |
|---|---|---|---|
| `.title-label` line-height | 35 px | **32 px** | part.css:62; padding.css:62-64 |
| `.title-label` padding-left | **12 px** | **8 px** | part.css:68-70; padding.css:97-98 |
| `.title-label` overflow / ellipsis | nowrap / hidden / ellipsis | same + `min-width:0` | part.css:63-65; padding.css:99-103 |
| `.title-label` flex | (unset → auto) | `1`, and `2` when the title has no start-debug action | padding.css:103, 111-113 |
| `h2` font-size | 11 px | **12 px** (`--vscode-fontSize-label1`) | part.css:73; `contrib/modernUI/browser/media/fontRamp.css:63-64` |
| `h2` font-weight | normal (400) | **600** (`--vscode-fontWeight-semiBold`) | part.css:75; fontRamp.css:65 |
| `h2` text-transform | **uppercase** (sidebar only) | **capitalize** | `workbench/browser/parts/sidebar/media/sidebarpart.css:23-25`; fontRamp.css:112-125 (part selector at :114) |
| `h2` margin | 0 | 0 | part.css:76 |
| `h2` overflow/ellipsis | nowrap / hidden / ellipsis | same | part.css:77-79 |
| `h2` colour | set inline from `sideBarTitle.foreground` | same | `workbench/browser/parts/compositePart.ts:459` |
| `.title-label` hidden when composite bar present | `display:none` | same | `workbench/browser/parts/media/paneCompositePart.css:38-40` |

### 1.4 Theme colours (names only + defaults)

| token | used for | default | source |
|---|---|---|---|
| `--vscode-sideBarTitle-background` | `.part.sidebar > .title` background | = `sideBar.background` → dark `#252526`, light `#F3F3F3`, hcDark `#000000`, hcLight `#FFFFFF` | sidebarpart.css:19-21; `workbench/common/theme.ts:625-630, 641` |
| `--vscode-sideBarTitle-foreground` | title label text colour (inline style) | = `sideBar.foreground` → `null` (inherits `foreground` = `#CCCCCC` dark / `#616161` light). Default dark/light themes set it explicitly: `#CCCCCC` / `#3B3B3B` | `workbench/browser/parts/sidebar/sidebarPart.ts:100`; compositePart.ts:459; theme.ts:632, 643; `platform/theme/common/colors/baseColors.ts:13-15`; `workbench/services/themes/common/workbenchThemeService.ts:167, 316` |
| `--vscode-sideBarTitle-border` | title bottom border colour | registered (`null` light/dark, `sideBar.border` in HC) | theme.ts:645-650 — **no CSS rule in `part.css` / `paneCompositePart.css` / `sidebarpart.css` applies it: UNKNOWN where painted (not found in these four files)** |
| `--vscode-sideBarActivityBarTop-border` | `.header` bottom / `.footer` top border of a pane composite part | — | paneCompositePart.css:52-58 |
| `--vscode-activityBarTop-background` | `.header-or-footer` background | — | paneCompositePart.css:49 |

### 1.5 `.title-actions` — action-button geometry

| property | value | source |
|---|---|---|
| container height | 35 px (base) / 32 px (modern-ui) | part.css:88-89; padding.css:66-67 |
| container `flex` | `1` (base); sidebar composite overrides to `inherit` | part.css:90; sidebarpart.css:120-122 |
| container padding-left | 5 px (base) / 4 px (modern-ui) | part.css:91; padding.css:68 |
| sidebar actions alignment | `.actions-container { justify-content: flex-end }` | sidebarpart.css:11-13 |
| per-item margin | `.action-item { margin-right: 4px }` | sidebarpart.css:15-17 |
| per-item margin in a `has-composite-bar` title | `margin-right: 4px` (same) | paneCompositePart.css:16-20 |
| per-item max-width (sidebar composite bar) | 150 px | sidebarpart.css:124-126 |
| `.action-label` inside title actions | `display:block; background-size:16px; background-position:center center; background-repeat:no-repeat` | part.css:94-99 |
| `.action-label > .label` | `display:none` (icon-only) | part.css:101-103 |
| `.action-label` outline offset (composite bar) | `-2px` | paneCompositePart.css:22-24 |
| icon glyph size | 16 px box (`--vscode-codiconFontSize` default 16) | actionbar.css:41-46; baseSizes.ts:80-82 |
| last item extra margin | removed: `margin-right:0` on the last `.actions-container > li` | padding.css:90-94 |
| overflow action (`...`) | `ThemeIcon` `toolbar-more` (`register('toolbar-more','more')`), title "More Actions..." / "Views and More Actions..." | `base/browser/ui/toolbar/toolbar.ts:147, 826-832`; `base/common/codicons.ts:38`; compositePart.ts:426 |

### 1.6 Single view vs multiple views — `mergeViewWithContainerWhenSingleView`

| fact | value | source |
|---|---|---|
| option is declared | `mergeViewWithContainerWhenSingleView: boolean` | `workbench/browser/parts/views/viewPaneContainer.ts:54` |
| SCM container sets it | `true` | `workbench/contrib/scm/browser/scmViewPaneContainer.ts:36` |
| merged predicate | `options.mergeViewWithContainerWhenSingleView && paneItems.length === 1` (plus extension-ready/cached-count checks) | viewPaneContainer.ts:1164-1176 |
| when merged | view's `headerVisible = false` → element gets class `merged-header`; view forced expanded; `collapsible = true` | viewPaneContainer.ts:1134-1143; `workbench/browser/parts/views/viewPane.ts:440-443` |
| when NOT merged, exactly 1 pane | `headerVisible = true`, `collapsible = false` (header shown, not collapsible) | viewPaneContainer.ts:1145-1150 |
| when NOT merged, ≥2 panes | every pane `headerVisible = true`, `collapsible = true` | viewPaneContainer.ts:1151-1159 |
| merged: part title text | view's `singleViewPaneContainerTitle`, else `paneTitle`, else `"container: view"` | viewPaneContainer.ts:548-566 |
| merged: view's primary actions are **hoisted into the 35/32 px part title bar** | `getActions()` appends `panes[0].menuActions.getPrimaryActions()` | `workbench/browser/panecomposite.ts:95-108` |
| merged: view's secondary actions are merged into the part title's overflow | `getSecondaryActions()` | panecomposite.ts:110-116 |
| merged: extra menus registered for the title toolbar | container menu id + view menu id | panecomposite.ts:84-93 |
| non-merged: part title bar shows only the **container's** title-menu actions | same code, `isViewMergedWithContainer()` false | panecomposite.ts:95-116 |
| non-merged: each view renders its own header actions | `renderHeader` → `.actions` toolbar | viewPane.ts:481-522 |

**Consequence for SCM in 1.148:** the Source Control container registers **three** views — `Repositories` (hidden by default), `Changes` (`VIEW_PANE_ID`), `Graph` (`HISTORY_VIEW_PANE_ID`) — so with a git repo open there are **2 visible panes** ⇒ *not merged* ⇒ the 35/32 px part title shows only container actions, and **both the "Changes" pane and the "Graph" pane render their own pane header** (`workbench/contrib/scm/browser/scm.contribution.ts:90-104, 106-128, 130-145`).

---

## 2. View pane header (22 px base / 28 px modern-ui)

### 2.1 Geometry

| property | base | modern-ui | source |
|---|---|---|---|
| `--pane-header-size` | **22 px** (`DEFAULT_PANE_HEADER_SIZE = 22`) | **28 px** (`MODERN_UI_PANE_HEADER_SIZE = 28`) | `base/browser/ui/splitview/paneview.css:9-11`; `base/browser/ui/splitview/paneview.ts:40-41`; paneHeaders.css:90-96 (kept in sync by CSS var `--vscode-spacing-size280`); `contrib/modernUI/browser/modernUI.contribution.ts:26, 211-217` |
| header height | `var(--pane-header-size)` | same var | paneview.css:25-26 |
| header line-height | `var(--pane-header-size)` | same | paneview.css:27 |
| header font-size | 11 px | 11 px (title overridden to 12 px) | paneview.css:28; fontRamp.css:57-59 |
| header font-weight | **bold** | bold (title overridden to 600) | paneview.css:29; fontRamp.css:59 |
| header display | flex, align-items center | same | paneview.css:31-34 |
| header cursor | pointer; `default` when `.not-collapsible` | same | paneview.css:32, 37-39 |
| `.title` text-transform | **uppercase** | **capitalize** | paneview.css:41-43; fontRamp.css:112-125 |
| `.title` font-size / weight | inherits 11 / bold | 12 px / 600 | fontRamp.css:57-60 |
| header border | `border-top: 1px solid <headerBorder>` inline, vertical orientation only | `border: none !important` | `paneview.ts:352`; paneHeaders.css:29-31 |
| header background | inline: `headerBackground` when collapsible, else `transparent` | `--vscode-sideBar-background !important` (sidebar/aux bar), `--vscode-panel-background !important` (panel) | paneview.ts:351; paneHeaders.css:82-88 |
| header colour | inline: `headerForeground` when collapsible, else `''` | same | paneview.ts:350 |
| header border-radius | none | 4 px (`--vscode-cornerRadius-small`) | paneHeaders.css:78-80 |
| header padding / margin | none | `padding-left:4px; padding-right:0; margin:0 4px` | padding.css:35-39 |
| header hover background | none | `--vscode-list-hoverBackground !important` | paneHeaders.css:99-101 |
| separator `::before` | none | `top:0; left:4px; right:4px; height:1px; background: --vscode-sideBarSectionHeader-border` (sidebar), `panelSectionHeader.border` (panel); hidden for the first `.split-view-view` and for `.pane.horizontal` | paneHeaders.css:37-63 |
| focus outline offset | global `-1px` | `calc(-1 * --vscode-spacing-size20)` = −2 px | paneHeaders.css:117-119 |
| hidden header | `display:none` | same | paneview.css:110-112 |
| CJK locale weight | `normal` for `:lang(zh-Hans/zh-Hant/ja/ko)` | same | paneview.css:102-108 |

### 2.2 Header interior

| element / property | value | source |
|---|---|---|
| twisty (`.codicon:first-of-type`) margin | `0 2px` | paneview.css:51-53 |
| twisty when expanded | `transform: translateY(1px)` | paneview.css:55-57 |
| `.actions` default | `display:none` | paneview.css:64-65 |
| `.actions` margin-left | `auto` | paneview.css:66 |
| `.actions` margin-right | 8 px (base) → **0** (modern-ui has `margin-right:0`) | paneview.css:67; padding.css:247-249 |
| `.actions .action-item` margin-right | 4 px | paneview.css:70-72 |
| `.actions .action-label` padding | **2 px** (all sides) | paneview.css:74-76 |
| actions visible when | `.pane:hover`, `.pane:focus-within`, `.pane-header.actions-always-visible.expanded`, `.pane-header.focused.expanded` — **and only while `.expanded`** | paneview.css:79-84 |
| `actions-always-visible` is set from | `workbench.view.alwaysShowHeaderActions` (default false) | viewPane.ts:724-730 |
| `show-expanded` class | `ViewPaneShowActions.WhenExpanded` (graph pane uses this) | viewPane.ts:490; `workbench/contrib/scm/browser/scmHistoryViewPane.ts:1671-1675` |
| select box inside header | `min-width:110px; min-height:18px; padding:2px 23px 2px 8px` (Windows/Linux: `0 23px 0 8px`) | paneview.css:90-100 |

### 2.3 Header DOM order (viewPane.ts)

| # | element | detail | source |
|---|---|---|---|
| 1 | `.twisty-container` + codicon | expanded icon `view-pane-container-expanded` = `chevron-down`; collapsed `view-pane-container-collapsed` = `chevron-right` | viewPane.ts:484, 85-86, 536-538 |
| 2 | `.icon` + codicon | view container icon (SCM: `source-control-view-icon` = codicon `source-control`) | viewPane.ts:562-583; `workbench/contrib/scm/browser/scm.contribution.ts:54, 103/116/144`; viewPane.ts:588-594 sets icon colour to `headerForeground` or `foreground` |
| 3 | `h3.title` | text = view title | viewPane.ts:586-587 |
| 4 | `span.description` | only when `titleDescription` set (inserted after `h3`) | viewPane.ts:633-642 |
| 5 | `.actions` | `WorkbenchToolBar` over the pane's `titleMenuId` | viewPane.ts:488-508 |

---

## 3. Source Control view (`scmViewPane.ts`)

### 3.1 Row model for a repository with staged + unstaged changes

Tree element order (each is one 22 px list row unless stated), `scmViewPane.ts:693-704`:

| # | element type | template id | height | source |
|---|---|---|---|---|
| 0 | `ISCMRepository` (only when >1 provider or `scm.alwaysShowRepositories`, default false) | `repository` | 22 | scmViewPane.ts:697-704; `scm.contribution.ts:318-322`; `scmRepositoryRenderer.ts:68-71` |
| 1 | `ISCMInput` (commit message) | `input` | `getContentHeight() + 10`; pre-measure 26 + 10 = 36 | scmViewPane.ts:281-283, 378-380, 698-699 |
| 2 | `ISCMActionButton` (Commit) | `actionButton` | 28 + 8 = **36** | scmViewPane.ts:164-165, 700-701 |
| 3 | `ISCMResourceGroup` "Merge Changes" (only with conflicts) | `resource group` | **22** | scmViewPane.ts:411-414, 703; `ext:git/src/repository.ts:1057` |
| 4 | `ISCMResourceGroup` "Staged Changes" | `resource group` | 22 | ext:git/src/repository.ts:1058 |
| 5 | `ISCMResource` rows (staged) | `resource` | 22 | scmViewPane.ts:509-512, 703 |
| 6 | `ISCMResourceGroup` "Changes" | `resource group` | 22 | ext:git/src/repository.ts:1059 |
| 7 | `ISCMResource` rows (unstaged) | `resource` | 22 | scmViewPane.ts:703 |
| 8 | `ISCMResourceGroup` "Untracked Changes" (when `git.untrackedChanges = separate`) | `resource group` | 22 | ext:git/src/repository.ts:1060 |

Order of groups/index vs working tree comes from the git extension's `getStatus`; group order in the UI is provider order (staged before unstaged), group labels above.

Global list metrics:

| property | value | source |
|---|---|---|
| `.scm-view` | `height:100%; position:relative` | `workbench/contrib/scm/browser/media/scm.css:6-9` |
| SCM row line-height | **22 px** | scm.css:132-134 |
| SCM `.monaco-icon-label-container` height | 22 px | scm.css:136-138 |
| SCM `.monaco-tl-contents > div` | `padding-right:12px; overflow:hidden` | scm.css:21-24 |
| list-row horizontal inset (modern-ui) | `left:4px; right:4px; width:auto` (compact: 2 px) | `contrib/modernUI/browser/media/padding.css:42-47, 71-75` |
| overflow widgets container | absolute, z-index 5000 | scm.css:11-19 |
| count on repositories header | `.scm-view .count { display:flex; margin-left:6px }` | scm.css:26-33 |

### 3.2 Commit-message input row

| property | value | source |
|---|---|---|
| row height (1 line) | `getContentHeight() + 10` → 24 + 10 = **34 px** | scmViewPane.ts:378-380, 682-695 |
| editor content height | `clamp(contentHeight, minLines*lineHeight+4, maxLines*lineHeight+4)`; min lines 1, max lines 10 | scmViewPane.ts:686-694; `scm.contribution.ts:304-317` |
| line height | `Math.round(fontSize * 1.5)` → round(13 × 1.5) = **20 px** | `scmInput.ts:343-345` |
| font size | `scm.inputFontSize` default **13** | `scm.contribution.ts:299-303` |
| font family | `scm.inputFontFamily` default `default` (workbench UI font); `editor` → `editor.fontFamily` | scm.contribution.ts:294-298; scmInput.ts:313-325 |
| editor padding | `top:2, bottom:2` | scmInput.ts:286 |
| `lineDecorationsWidth` | 6 | scmInput.ts:284 |
| wordWrap (scminput) | `on` (unless `[scminput]` override) | scmInput.ts:336-340 |
| word wrap strategy / indent | `advanced` / `none` | scmInput.ts:293-294 |
| row left padding | **11 px** (`padding-left:11px` on `.scm-input`, height 100 %, flex, align-items center) | scm.css:454-459 |
| editor box border | `1px solid var(--vscode-input-border, transparent)` → invisible in dark/light (defaults `null`), `contrastBorder` in HC | scm.css:491; `platform/theme/common/colors/inputColors.ts:28-30` |
| editor box background | `var(--vscode-input-background)` → dark `#3C3C3C`, light `#FFFFFF` | scm.css:492; inputColors.ts:20-22; scm.css:624-632 |
| editor box radius | **4 px** (`.scm-editor`, `.monaco-editor`, `.overflow-guard`) | scm.css:485-494, 477-483 |
| text colour | `--vscode-input-foreground` (`mtk1`) | scm.css:634-636 |
| placeholder colour | `--vscode-input-placeholderForeground` = foreground @ 0.5 | scm.css:638-640; inputColors.ts:48-50 |
| placeholder text | `Message ({0} to commit on "{1}")` → keybinding, branch; fallback `Message ({0} to commit)` | `ext:git/src/repository.ts:3518-3520`; formatted at scmInput.ts:484 |
| focus ring | `.synthetic-focus { outline:1px solid var(--vscode-focusBorder); outline-offset:-1px }` (`#007FD4` dark) | scm.css:544-548; baseColors.ts:37-39 |
| validation rings | info/warning/error: `outline:1px solid --vscode-inputValidation-{info,warning,error}Border`, offset −1 | scm.css:550-563 |
| actions overlay | `.scm-editor-toolbar`, appended after `.scm-editor-container` inside `.scm-editor` | scmInput.ts:580-582 |
| overlay padding | `1px 3px 1px 1px` | scm.css:461-463 |
| overlay hidden when | `!scm.showInputActionButton` (default **true**) or toolbar empty | scmInput.ts:711-712; scm.contribution.ts:360-364 |
| overlay scroll shadow | `box-shadow: var(--vscode-scrollbar-shadow) 0 6px 6px -6px inset` | scm.css:469-471 |
| reserved overlay width | 26 px (no dropdown) / 39 px (with dropdown) — editor width = `clientWidth − that` | scmInput.ts:813-822, 697-700 |
| overlay action label padding | `2px` | scm.css:450-452 |
| "Generate Commit Message" | action `workbench.scm.action.input.setup` (id from `SCMInputWidgetCommandId.SetupAction`), title "Generate Commit Message", icon `Codicon.sparkle` → codicon id **`sparkle`**, menu `MenuId.SCMInputBox`, `when`: chat setup not hidden / not completed and `scmProvider == git` ⇒ rendered inside the **input row's right overlay**, not the Commit row | scmInput.ts:840-874 |

### 3.3 Commit button row

| property | value | source |
|---|---|---|
| row height | **36 px** (28 + 8) | scmViewPane.ts:165, 700-701 |
| `.button-container` | `display:flex; height:100%; padding-left:11px; align-items:center` | scm.css:496-501 |
| container is full-width | `.monaco-button-dropdown { flex-grow:1; overflow:hidden }` | scm.css:514-517 |
| which widget | `ButtonWithDropdown` when `secondaryCommands.length > 0`, else `Button` | scmViewPane.ts:2537-2577 |
| primary button (`.monaco-text-button`) | `padding:4px 8px; border-radius:4px; border:1px solid var(--vscode-button-border, transparent); line-height:16px; font-size:12px; width:100%; justify-content:center; align-items:center` → box height 16 + 8 + 2 = **26 px**, radius **4 px** | `base/browser/ui/button/button.css:6-20` |
| primary button colours | `color: --vscode-button-foreground` (`#FFFFFF`); `background: --vscode-button-background` (dark `#0E639C`, light `#007ACC`); hover `--vscode-button-hoverBackground` (lighten 20 %) | button.css:158-167; inputColors.ts:113-127 |
| secondary button colours | `--vscode-button-secondaryForeground/Background`, hover `…secondaryHoverBackground` | button.css:169-178; inputColors.ts:133-147 |
| disabled | `opacity: 0.4 !important; cursor: default` (dropdown variant also applies 0.4 to its parts) | button.css:40-44; button.css:93-97 |
| primary radius in a dropdown | `4px 0 0 4px`, right border width 0 | button.css:126-128, 99-101 |
| dropdown arrow part | `.monaco-button.monaco-dropdown-button { border:1px solid var(--vscode-button-border,transparent); border-left-width:0 !important; border-radius:0 4px 4px 0; padding:0 4px; display:flex; align-items:center }` → width = 16 (glyph box) + 8 = **24 px** | button.css:113-120; scm.css:519-523 |
| dropdown arrow glyph | `Codicon.dropDownButton` = codicon **`drop-down-button`** (0xeab4) | `base/browser/ui/button/button.ts:465`; `base/common/codicons.ts:40` |
| separator between parts | `.monaco-button-dropdown-separator { padding:4px 0 }` + inner `div { height:100%; width:1px }`; background `--vscode-button-background`, 1 px top/bottom borders, inner line `--vscode-button-separator` | button.css:103-111, 180-194; button.ts:443-459 |
| label | `$(check) Commit` — primary command title `l10n.t('{0} Commit', icon ?? '$(check)')` ⇒ codicon **`check`**; amend variant `$(check) Commit (Amend)`; rebase/merge variants `$(check) Continue` | `ext:git/src/postCommitCommands.ts:206-207`; `ext:git/src/actionButton.ts:143-176` |
| dropdown menu content | post-commit commands (Commit & Push `$(arrow-up)`, Commit & Sync `$(sync)`) | postCommitCommands.ts:64-69; actionButton.ts:178-203 |
| codicons on the button | `cloud-upload` (Publish Branch), `sync` (Sync Changes), `arrow-up`/`arrow-down` (counts) | actionButton.ts:213, 240-247; scm.css:503-512 (margins `0 4px 0 0`, arrow-up/down `font-size: small`) |
| "Generate Commit Message" in this row? | **NO** — it lives in the input overlay (§3.2) | scmInput.ts:847-848 |

### 3.4 Group header row ("Changes" / "Staged Changes")

| property | value | source |
|---|---|---|
| height | **22 px** | scmViewPane.ts:703 |
| line-height | 22 px | scm.css:132-134 |
| DOM | `.resource-group` > `.name` + `.actions` + `.count` | scmViewPane.ts:428-437 |
| `.resource-group` box | `display:flex; height:100%; align-items:center` | scm.css:140-144 |
| indent | tree depth 1 ⇒ twistie `padding-left: 8px` (`indentSize = 8 + 0×8`), no extra indent guides | abstractTree.ts:451, 499; listService.ts:1419 |
| twisty geometry | `width:16px; padding-right:6px; font-size:10px; transform:translateX(3px)` → twistie box occupies 8 + 16 + 6 = 30 px before the label; `::before { border-radius:20px }`, collapsed rotates −90° | tree.css:45-55, 62-68 |
| twisty glyph | class `codicon codicon-tree-item-expanded`, registered as `tree-item-expanded` whose glyph is `chevron-down`; collapsed state is the same glyph rotated −90° | `base/common/codicons.ts:26`; abstractTree.ts:508; tree.css:66-68 |
| label `.name` | `flex:1; overflow:hidden; text-overflow:ellipsis`; **no font-size / weight / colour override** ⇒ inherits 13 px, weight 400, colour `foreground` (`#CCCCCC` dark) | scm.css:273-277; fontRamp.css:31-33; baseColors.ts:13-15 |
| label text | `group.label` from the provider: "Staged Changes", "Changes", "Merge Changes", "Untracked Changes" | scmViewPane.ts:445; `ext:git/src/repository.ts:1057-1060` |
| count value | `group.resources.length` | scmViewPane.ts:446 |
| count container | `.resource-group > .count { margin-right: 3px }`, `.count { display:flex; margin-left:6px }`, hidden when 0 via `scm.providerCountBadge` only for providers | scm.css:345-351, 26-33 |
| badge base (`.monaco-count-badge`) | `padding:3px 5px; border-radius:11px; font-size:11px; min-width:18px; min-height:18px; line-height:11px; font-weight:normal; text-align:center; display:inline-block; box-sizing:border-box` | `base/browser/ui/countBadge/countBadge.css:6-17` |
| badge SCM override | `position:relative; isolation:isolate; min-width:0; padding-inline: calc((var(--vscode-spacing-size160) − 1ch)/2) = (16px − 1ch)/2 — **needs model** (ch depends on the font); font-variant-numeric: tabular-nums` | scm.css:353-359 |
| badge `::before` (visible pill) | `position:absolute; z-index:-1; top:0; left:50%; translateX(-50%); height:100%; min-width:100%; aspect-ratio:1; border-radius:inherit; background: --vscode-badge-background; outline: 1px solid --vscode-contrastBorder; outline-offset:-1px` | scm.css:362-376 |
| badge colours | background `--vscode-badge-background` (dark `#4D4D4D`, light `#C4C4C4`); text `--vscode-badge-foreground` (dark `#FFFFFF`, light `#333`); border forced `undefined` by the renderer | `platform/theme/common/colors/miscColors.ts:25-31`; scmViewPane.ts:437; `platform/theme/browser/defaultStyles.ts:141-149, 25-32`; `countBadge.ts:76-81` |
| badge font-size under modern-ui | `.modern-ui .monaco-count-badge { font-size: var(--vscode-fontSize-label3) }` = **10 px** (overrides 11 px) | fontRamp.css:95-98 |
| group actions container | `display:none; max-width:fit-content` | scm.css:411-417 |
| group actions visible when | row `:hover` or `.focused`; also `.scm-view.show-actions` (all rows) — `scm.alwaysShowActions` default **false** | scm.css:419-422, 442-448; scm.contribution.ts:241-245; scmViewPane.ts:1658 |
| action label padding | `2px` | scm.css:450-452 |
| per-action box | codicon 16×16 + 2×2 padding = **20×20 px** | actionbar.css:41-46; scm.css:450-452 |

Group inline actions per group (menu `scm/resourceGroup/context`, `group: "inline"`, `ext:git/package.json:2268-2363`):

| group | inline@1 | inline@2 | codicons |
|---|---|---|---|
| "Staged Changes" (`scmResourceGroup == index`) | `git.viewStagedChanges` | `git.unstageAll` | view: `diff-multiple`; unstage-all: **`remove`** |
| "Changes" (`scmResourceGroup == workingTree`, `git.untrackedChanges == mixed` default) | `git.viewChanges` | `git.cleanAll`, `git.stageAll` (both `inline@2`; tie order in file listing: cleanAll then stageAll) | view: `diff-multiple`; discard-all: **`discard`**; stage-all: **`add`** |
| "Changes" (`untrackedChanges != mixed`) | `git.viewChanges` | `git.cleanAllTracked`, `git.stageAllTracked` | `discard`, `add` |
| "Merge Changes" (`merge`) | — | `git.stageAllMerge` | `add` |
| "Untracked Changes" (`untracked`) | `git.viewUntrackedChanges` | `git.cleanAllUntracked`, `git.stageAllUntracked` | `discard`, `add` |

Command → icon mapping: `git.viewChanges`/`viewStagedChanges`/`viewUntrackedChanges` `$(diff-multiple)` (package.json:969-987); `git.stageAll` `$(add)` (:188-193); `git.unstageAll` `$(remove)` (:268-273); `git.cleanAll` `$(discard)` (:302-307); `git.stageAllTracked` `$(add)` (:195-200); `git.cleanAllTracked` `$(discard)` (:309-314); `git.stageAllUntracked` `$(add)` (:202-207); `git.cleanAllUntracked` `$(discard)` (:316-321); `git.stageAllMerge` `$(add)` (:209-214).

Same-group tie-break: `getActionBarActions` sorts by group then `order`, ties are resolved by menu registration order — treat `inline@2` ordering above as **needs model** if exact left-to-right order matters.

### 3.5 File row

| property | value | source |
|---|---|---|
| height | **22 px** | scmViewPane.ts:703 |
| line-height | 22 px | scm.css:132-134 |
| DOM | `.resource` > `.name` (ResourceLabel: `.monaco-icon-label` [icon `::before`, `.monaco-icon-label-container` > `.monaco-icon-name-container` + `.monaco-icon-description-container`, decoration `::after`, `.actions`]) > `.decoration-icon` | scmViewPane.ts:535-550 |
| `.resource` box | `display:flex; height:100%` | scm.css:279-282 |
| `.resource.faded` | `opacity:0.7` (git never sets `faded` — always false) | scm.css:284-286; `ext:git/src/repository.ts:265-271` |
| `.resource > .name` | `flex:1; overflow:hidden` | scm.css:288-291 |
| row trailing padding | `.monaco-tl-contents > div { padding-right:12px }` | scm.css:21-24 |
| indent per level | +8 px; depth 2 (file under group) ⇒ twistie `padding-left:16px` (`8 + 1×8`) | abstractTree.ts:451, 499; listService.ts:1419 |
| twisty | 16 px wide, padding-right 6, glyph 10 px, `translateX(3px)` | tree.css:45-55 |
| file icon (`.monaco-icon-label::before`) | `background-size:16px; background-position:left center; padding-right:6px; width:16px; height:22px; flex-shrink:0` | `base/browser/ui/iconLabel/iconlabel.css:14-32` |
| file icon (image variant) | `.monaco-icon-label-iconpath { width:16px; height:22px; margin-right:6px }` | iconlabel.css:39-44 |
| name (`.label-name`) | `color:inherit; white-space:pre`; font-size inherits 13 px; weight 400 | iconlabel.css:68-71; fontRamp.css:31-33 |
| strikethrough (deleted) | `.monaco-icon-label.strikethrough …` → `text-decoration: line-through` (git sets `strikeThrough` for `D`/`INDEX_DELETED`) | iconlabel.css:115-119; `ext:git/src/repository.ts:252-263, 273-280` |
| dimmed directory description (`.label-description`) | `opacity:.7; margin-left:0.5em; font-size:0.9em; white-space:pre` → at 13 px base: **11.7 px font, 6.5 px margin** (em → needs model; light `vs` theme uses `opacity:.95`) | iconlabel.css:83-88, 90-96 |
| description opacity when focused/selected | `1` | iconlabel.css:153-156 |
| hide path | tree mode passes `hidePath: true`, list mode shows the directory description | scmViewPane.ts:558, 588 |
| status letter badge | decoration `::after`, content = letter, colour = `gitDecoration.*` | `workbench/services/decorations/browser/decorationsService.ts:79-89, 193-215`; marker class `monaco-decoration-text-badge` (`services/decorations/common/decorations.ts:34`) |
| badge box (SCM override) | `display:inline-flex; align-items:center; justify-content:center; box-sizing:border-box; flex-shrink:0; min-width:16px; height:16px; margin-block:auto; white-space:nowrap; font-size:11px; font-weight:600` (16 = `--vscode-spacing-size160`, 11 = `--vscode-fontSize-label2`) | scm.css:378-392 |
| badge inherited from iconlabel | `opacity:0.75; text-align:center; margin: auto 16px 0 5px` | iconlabel.css:121-128 |
| badge margin-right (SCM override) | **3 px** (overrides the 16 px) | scm.css:345-351 |
| badge "align last character" | `.monaco-decoration-badge-content > .monaco-decoration-badge-last-character { flex-shrink:0; width:16px }` (enabled by `alignBadgeLastCharacter: true`) | iconlabel.css:137-140; scmViewPane.ts:612, 661 |
| badge letter per status | `M` (index/worktree modified), `A` (index added / intent-to-add), `D` (deleted), `R` (renamed), `T` (type changed), `U` (untracked), `I` (ignored), `C` (copied), `!` (any conflict) | `ext:git/src/repository.ts:62-95` |
| badge colour per status | index modified → `gitDecoration.stageModifiedResourceForeground`; modified/type-changed → `modifiedResourceForeground`; index deleted → `stageDeletedResourceForeground`; deleted → `deletedResourceForeground`; index added/intent-to-add → `addedResourceForeground`; copied/renamed/intent-to-rename → `renamedResourceForeground`; untracked → `untrackedResourceForeground`; ignored → `ignoredResourceForeground`; conflicts → `conflictingResourceForeground` | `ext:git/src/repository.ts:122-155` |
| badge colour defaults (dark / light) | added `#81b88b`/`#587c0c`; modified `#E2C08D`/`#895503`; deleted `#c74e39`/`#ad0707`; renamed `#73C991`/`#007100`; untracked `#73C991`/`#007100`; ignored `#8C8C8C`/`#8E8E90`; stageModified `#E2C08D`/`#895503`; stageDeleted `#c74e39`/`#ad0707`; conflicting `#e4676b`/`#ad0707`; submodule `#8db9e2`/`#1258a7` | `ext:git/package.json:4161-4258` |
| status letter when list focused+selected | `color: inherit` | scm.css:337-339; iconlabel.css:142-151 |
| extra `.decoration-icon` | `width:16px; height:100%; background-repeat:no-repeat; background-position:50% 50%; margin-left:5px`; codicon variant `margin-right:0; margin-top:3px`; only when the provider supplies `decorations.icon`/`iconDark` (otherwise `display:none`) | scm.css:394-405; scmViewPane.ts:655-686 |
| hover actions placement | appended **inside** `.monaco-icon-label`, sibling of the label containers | scmViewPane.ts:539-543 |
| hover actions hidden | `display:none; max-width:fit-content` | scm.css:411-417 |
| hover actions shown | row `:hover`, row `.focused`, `.resource:hover` when list is not multi-select, or `.scm-view.show-actions` | scm.css:419-429, 442-448 |
| hover action label | `padding:2px` → 20×20 px per action | scm.css:450-452; actionbar.css:41-46 |
| hover action order/ids | `inline@1`: opener (`git.openFile2` = `go-to-file` when `git.openDiffOnClick` default true, else `git.openChange` = `compare-changes`), guarded by `git.showInlineOpenFileAction` default **true**; `inline@2`: `git.stage` (`add`) + `git.clean` (`discard`) for workingTree, `git.unstage` (`remove`) for index | `ext:git/package.json:2533-2542, 2568-2577, 2499-2507`; defaults :3680-3684, :3893-3897 |
| "+N/−M" line counters | **NOT SHOWN**. No counter element exists in the row template (`scmViewPane.ts:535-550`), no counter CSS in `scm.css`, and the git resource decoration contract exposes no additions/deletions (`ext:git/src/repository.ts:273-280`). Additions/deletions colours exist only for the **graph hover** (`scmHistory.ts:40-41`) | as cited |
| row tooltip | `data-tooltip` attribute with the status text ("Modified", "Index Added", …) | scmViewPane.ts:596; `ext:git/src/repository.ts:97-120` |

### 3.6 Row hover / selection colours and the 22 px rule

Injected as a dynamic stylesheet by the list widget (`base/browser/ui/list/listWidget.ts`; `suffix` is empty here):

| state | rule / colour | source |
|---|---|---|
| hover (not selected, not focused) | `background-color: --vscode-list-hoverBackground` → dark `#2A2D2E`, light `#F0F0F0` | listWidget.ts:988-990; `platform/theme/common/colors/listColors.ts:65-67` |
| hover foreground | `--vscode-list-hoverForeground` (default `null`) | listWidget.ts:992-994; listColors.ts:69-71 |
| focused + selected, list focused | `--vscode-list-activeSelectionBackground` → dark `#04395E`, light `#0060C0`; foreground `--vscode-list-activeSelectionForeground` → `#FFFFFF` | listWidget.ts:938-945; listColors.ts:33-39 |
| focused + selected, list not focused | `--vscode-list-inactiveSelectionBackground` → dark `#37373D`, light `#E4E6F1` | listWidget.ts:979-982; listColors.ts:45-47 |
| selected (focused list) outline | `outline: 1px solid --vscode-list-focusOutline` (=`focusBorder` `#007FD4` dark / `#0090F1` light), `outline-offset:-1px` | listWidget.ts:1004-1010; listColors.ts:25-27; baseColors.ts:37-39 |
| focused+selected outline | `1px solid` `list.focusAndSelectionOutline` (defaults to `listFocusOutline`) | listWidget.ts:999-1002 |
| focused (inactive list) outline | `1px dotted` `list.inactiveFocusOutline` (default `null`) | listWidget.ts:1021-1023 |
| input- and button-rows opt out of hover | `.monaco-list-row.force-no-hover { background: transparent !important }` | scm.css:431-436; scmViewPane.ts:180, 301 |
| 22 px line-height rule | `.scm-view .monaco-list-row { line-height: 22px }` | scm.css:132-134 |

### 3.7 Codicon id summary (SCM view)

| role | codicon id | source |
|---|---|---|
| group stage-all | `add` | `ext:git/package.json:188-193` |
| group unstage-all | `remove` | :268-273 |
| group discard-all | `discard` | :302-307 |
| group "view changes" | `diff-multiple` | :969-987 |
| row stage | `add` | :181-186 |
| row unstage | `remove` | :261-266 |
| row discard | `discard` | :295-300 |
| row open file (diff-on-click) | `go-to-file` | :164-174 |
| row open file (no diff-on-click) | `compare-changes` | :153-157 |
| refresh | `refresh` | :141-146 |
| commit button | `check` (`$(check) Commit`) | `ext:git/src/postCommitCommands.ts:206`; actionButton.ts:168 |
| publish / sync | `cloud-upload` / `sync` (+ `arrow-up`, `arrow-down`) | actionButton.ts:213, 240-247 |
| dropdown arrow on Commit | `drop-down-button` | button.ts:465; codicons.ts:40 |
| overflow ("more actions") | `toolbar-more` (registration id; glyph = `more`) | codicons.ts:38; toolbar.ts:147 |
| commit-message AI action | `sparkle` | scmInput.ts:845 |
| view container icon | `source-control` (`source-control-view-icon`) | scm.contribution.ts:54 |
| pane heading twisties | `chevron-down` / `chevron-right` | viewPane.ts:85-86 |
| SCM pane header actions | `list-tree` (view as list), `list-flat` (view as tree), `collapse-all`, `expand-all` | scmViewPane.ts:1148, 1183, 1392, 1414 |
| repository row icon | `repo` / `repo-selected` | scmRepositoryRenderer.ts:114-123 |

SCM view container hint: `getOptimalWidth()` returns 400 (`scmViewPaneContainer.ts:44-46`).

---

## 4. Source Control Graph view

### 4.1 Graph SVG constants

| constant | value | source |
|---|---|---|
| `SWIMLANE_HEIGHT` | **22** | `workbench/contrib/scm/browser/scmHistory.ts:21` |
| `SWIMLANE_WIDTH` | **11** | scmHistory.ts:22 |
| `SWIMLANE_CURVE_RADIUS` | **5** | scmHistory.ts:23 |
| `CIRCLE_RADIUS` | **4** | scmHistory.ts:24 |
| `CIRCLE_STROKE_WIDTH` | **2** | scmHistory.ts:25 |
| svg height | `22px` | scmHistory.ts:272 |
| svg width | `11 × (max(inputSwimlanes, outputSwimlanes, 1) + 1)` px | scmHistory.ts:273 |
| placeholder svg | height 22, width `11 × (columns + 1)` | scmHistory.ts:278-281 |
| placeholder lane stroke | 1 px, or **3 px** for the highlighted column | scmHistory.ts:284-288 |
| expanded row emphasis | `.monaco-tl-twistie:not(.collapsed) + .monaco-tl-contents > .history-item > .graph-container > svg > path:last-of-type { stroke-width: 3px }` | scm.css:156-158 |

Path/circle construction:

| element | rule | source |
|---|---|---|
| path defaults | `fill:none; stroke-width:1px; stroke-linecap:round; stroke: asCssVariable(color)` | scmHistory.ts:71-79 |
| circle centre | `cx = 11 × (index + 1)`, `cy = 11` | scmHistory.ts:81-85, 96-99 |
| circle `stroke-width` | set inline; **`stroke` colour is not set by TS — it comes from CSS** | scmHistory.ts:87; scm.css:178-180 |
| vertical lane | `M x 0 V 22` (1 px) | scmHistory.ts:108-113, 172 |
| lane shift (vertical → horizontal) | `M x 0 V 6 A 5 5 0 0 1 (x−5) 11 H (targetX+5) A 5 5 0 0 0 targetX 16 V 22` | scmHistory.ts:178-192 |
| base-commit join | `M x 0 A 11 11 0 0 1 (x−11) 11 H (circleX)` | scmHistory.ts:154-160 |
| extra parent (merge) | `M pX 11 A 11 11 0 0 1 (pX+11) 22` + `M pX 11 H (circleX)` | scmHistory.ts:214-220 |
| stub above/below the node | above: `M circleX 0 V 11` (input lane colour); below: `M circleX 11 V 22` (circle colour) | scmHistory.ts:227-236 |
| **HEAD / current-commit ring** | outer `r = 7` (`CIRCLE_RADIUS+3`), stroke 2, **filled** with lane colour; inner `r = 2`, **stroke 4**, no fill | scmHistory.ts:239-245 |
| **incoming/outgoing changes** | outer `r = 7`, stroke 2, filled; middle `r = 5`, stroke 3, no fill; dashed `r = 5`, stroke 1, `stroke-dasharray: 4,2`, stroke = lane colour | scmHistory.ts:246-255, 95-106 |
| **merge node (multi-parent)** | outer `r = 6` (`CIRCLE_RADIUS+2`), stroke 2, filled; inner `r = 3`, stroke 2, filled | scmHistory.ts:257-263 |
| normal node | single `r = 5` (`CIRCLE_RADIUS+1`), stroke 2, filled | scmHistory.ts:264-268 |

Circle stroke colour per state (all from `scm.css`; `--vscode-sideBar-background`, `--vscode-list-hoverBackground`, `--vscode-list-activeSelectionBackground`, `--vscode-list-inactiveSelectionBackground`):

| state | selector | stroke | source |
|---|---|---|---|
| normal row | `.graph > circle` | `--vscode-sideBar-background` | scm.css:178-180 |
| normal row, `.current`/`.incoming-changes`/`.outgoing-changes` last circle **fill** | `.graph-container.current > .graph > circle:last-child` | fill = `--vscode-sideBar-background` | scm.css:166-170 |
| hover row | `:hover .graph > circle:first-of-type` | **transparent** | scm.css:182-184 |
| hover row | `:hover .graph > circle:nth-of-type(2)` | `--vscode-list-hoverBackground` | scm.css:186-188 |
| hover row, current/incoming/outgoing last circle | `:hover … > circle:last-child` | fill = `--vscode-list-hoverBackground` | scm.css:172-176 |
| focused+selected row | `.focused.selected .graph > circle:first-of-type` | transparent `!important` | scm.css:190-192 |
| focused+selected row, list **focused** | `.monaco-list:focus .selected … > circle:nth-of-type(2)` | `--vscode-list-activeSelectionBackground` | scm.css:194-196 |
| focused+selected, incoming/outgoing last circle | same context | fill = `--vscode-list-activeSelectionBackground` | scm.css:198-201 |
| focused row (list unfocused) | `.focused … > circle:nth-of-type(2)` | `--vscode-list-inactiveSelectionBackground` | scm.css:203-205 |
| focused, incoming/outgoing last circle | same context | fill = `--vscode-list-inactiveSelectionBackground` | scm.css:207-210 |

Lane colours:

| token | default | source |
|---|---|---|
| `scmGraph.foreground1` | `#FFB000` | scmHistory.ts:47 |
| `scmGraph.foreground2` | `#DC267F` | :48 |
| `scmGraph.foreground3` | `#994F00` | :49 |
| `scmGraph.foreground4` | `#40B0A6` | :50 |
| `scmGraph.foreground5` | `#B66DFF` | :51 |
| colour rotation | `colorIndex = rot(colorIndex + 1, 5)` when no ref-derived colour | scmHistory.ts:348-351 |
| first-parent colour | ref colour if the commit carries a mapped ref, else inherited lane colour | scmHistory.ts:317-333 |
| ref colours | `scmGraph.historyItemRefColor` = `chartsBlue` (→ `editorInfo.foreground`: dark `#59a4f9`, light `#0063d3`); `scmGraph.historyItemRemoteRefColor` = `chartsPurple` (dark `#B180D7`, light `#652D90`); `scmGraph.historyItemBaseRefColor` = `#EA5C00` | scmHistory.ts:30-32; `platform/theme/common/colors/chartsColors.ts:25-27, 41-43`; `platform/theme/common/colors/editorColors.ts:96-98` |
| incoming / outgoing synthetic ids | `SCMIncomingHistoryItemId` → `historyItemRemoteRefColor`; `SCMOutgoingHistoryItemId` → `historyItemRefColor` | scmHistory.ts:54-69 |
| reference sort | `compareHistoryItemRefs(ref1, ref2, current, remote, base)` | scmHistory.ts:379-380 |

### 4.2 Graph row DOM and spacing

DOM order (`scmHistoryViewPane.ts:461-473`):

1. `.history-item` (flex, align-items center) — scm.css:151-154
2. `.graph-container` → `svg.graph` — `display:flex; flex-shrink:0; height:22px` — scm.css:160-164
3. `IconLabel` → `.monaco-icon-label` (`.icon-container` avatar, `.monaco-icon-label-container` > `.label-name`, `.monaco-icon-description-container` > `.label-description`) — `flex-grow:1; align-items:center` — scm.css:146-149
4. `.label-container` (reference badges) — scm.css:212-217
5. `.actions` (hover toolbar) — scm.css:269-271

| property | value | source |
|---|---|---|
| row height | **22 px** (delegate returns 22 for every element) | scmHistoryViewPane.ts:410-414 |
| graph → label gap | none explicitly; the icon-label follows immediately | scmHistoryViewPane.ts:463-466 |
| icon container | `display:flex; padding-right:4px` | scm.css:250-253 |
| avatar | `14×14 px, border-radius:14px` | scm.css:255-259 |
| label-container → gap between badges | `gap: 4px`; `margin-left: 4px` from the icon label | scm.css:212-217 |
| label-container → actions gap | `.history-item > .actions { margin-left: 4px }` | scm.css:269-271 |
| subject font-size (all rows) | inherits **13 px** (`--vscode-fontSize-body1` under modern-ui), weight 400 | fontRamp.css:31-33; scm.css:261-267 imposes weight only |
| subject weight, current row | `.monaco-icon-label.history-item-current .label-name { font-weight: 600 }`; class added when `historyItemRef.revision === historyItem.id` | scm.css:261-263; scmHistoryViewPane.ts:493-496 |
| description weight, current row | `--vscode-fontWeight-semiBold` (600) | scm.css:265-267 |
| author description (normal) | `.label-description { opacity:.7; margin-left:0.5em; font-size:0.9em }` → 11.7 px / 6.5 px at 13 px base (em → needs model); focused/selected → opacity 1 | iconlabel.css:83-88, 153-156 |
| row trailing padding | `.scm-view .monaco-tl-contents > div { padding-right:12px }` | scm.css:21-24 |
| twistie | `.scm-history-view .monaco-list-row > .monaco-tl-row > .monaco-tl-twistie.force-no-twistie { display:none !important }` — history rows show **no twisty** unless the row expands changes | scm.css:823-825 |

### 4.3 Reference badges (`.label-container > .label`)

| property | value | source |
|---|---|---|
| pill box | `display:flex; align-items:center; border-radius:10px; line-height:18px` (no padding) ⇒ height = max(18 px, content) = **18 px** for a 16 px glyph + 1 px padding | scm.css:219-224 |
| badge gap | 4 px (`gap`) | scm.css:216 |
| icon | `.codicon { color: inherit !important; padding: 1px }` → 16 + 2 = 18 px | scm.css:232-235 |
| `git-branch` icon variant | `font-size:12px; padding:3px` → 12 + 6 = 18 px | scm.css:237-240 |
| count digit (only when the group holds >1 ref) | `.count { font-size:12px; margin-left:0; padding-left:4px }`; DOM order count → icon → description; `textContent = refs.length` and `display:none` when 1 | scm.css:226-230; scmHistoryViewPane.ts:569-573, 582 |
| description | `font-size:12px; padding-right:4px; overflow:hidden; text-overflow:ellipsis; max-width:100px` | scm.css:242-248 |
| description shown only for the first coloured ref | `_renderBadge([refs[0]], true, …)` then remaining refs grouped, `showDescription=false` | scmHistoryViewPane.ts:521-553, 575-584 |
| badge foreground | ref has colour → `--vscode-scmGraph-historyItemHoverLabelForeground` (= `panel.background`); no colour → `--vscode-foreground` | scmHistoryViewPane.ts:563-567; scmHistory.ts:39, 37 |
| badge background | ref colour (`scmGraph.historyItemRefColor` / `…RemoteRefColor` / `…BaseRefColor` / lane `scmGraph.foregroundN`) or `--vscode-scmGraph-historyItemHoverDefaultLabelBackground` (= `badge.background`) when uncoloured | scmHistoryViewPane.ts:566; scmHistory.ts:30-32, 38, 46-52 |

Badge colour by reference type:

| reference type | colour token | default | source |
|---|---|---|---|
| current / local branch | `scmGraph.historyItemRefColor` (`chartsBlue`) | dark `#59a4f9`, light `#0063d3` (via `editorInfo.foreground`) | scmHistory.ts:30; chartsColors.ts:25-27; editorColors.ts:96-98 |
| remote branch / incoming | `scmGraph.historyItemRemoteRefColor` (`chartsPurple`) | dark `#B180D7`, light `#652D90` | scmHistory.ts:31, 55-57; chartsColors.ts:41-43 |
| base / merge-base | `scmGraph.historyItemBaseRefColor` | `#EA5C00` | scmHistory.ts:32 |
| other refs / lane colours | `scmGraph.foreground1…5` | `#FFB000, #DC267F, #994F00, #40B0A6, #B66DFF` | scmHistory.ts:46-52 |
| outgoing | `scmGraph.historyItemRefColor` | as above | scmHistory.ts:57-58 |

### 4.4 Hover action bar on a graph row

| property | value | source |
|---|---|---|
| container | `.history-item > .actions` (`margin-left:4px`) | scm.css:269-271; scmHistoryViewPane.ts:470-471 |
| hidden by default | `display:none; max-width:fit-content` | scm.css:411-417 |
| shown when | row `:hover` or row `.focused` | scm.css:424-425 |
| action label padding | `2px` → 20×20 px targets | scm.css:450-452 |
| actions (inline group) | `workbench.scm.action.graph.viewChanges` — "Open Changes", icon **`diff-multiple`**, `group:'inline'`, `order:1` | scmHistoryViewPane.ts:288-307, 500-505 |
| change-row actions | `workbench.scm.action.graph.openFile` — "Open File", icon **`go-to-file`**, `group:'inline'`, `order:1` on `SCMHistoryItemChangeContext` | scmHistoryViewPane.ts:367-387 |
| no other inline actions | `SCMHistoryItemContext` inline contributors are only the above; chat actions are in group `z_chat` (context menu) | scmHistoryChatContext.ts:254-305 |

### 4.5 Graph view pane-header actions

Menu id `MenuId.SCMHistoryTitle` (`scmHistoryViewPane.ts:1671-1675`); primary = group `navigation` only (`workbench/browser/parts/views/viewMenuActions.ts:49-59`); everything else folds into the overflow (`...` = `toolbar-more`, `base/browser/ui/toolbar/toolbar.ts:147, 324-327`).

| action | group/order | codicon | label / truncation | source |
|---|---|---|---|---|
| Repository picker | `navigation@0`, only when `scm.providerCount > 1` && `scm.repositories.selectionMode == multiple` | repository icon (`repo`) | `.icon` + `.name` (= provider name), `.name { max-width:100px; overflow:hidden; text-overflow:ellipsis; padding-right:2px }` | scmHistoryViewPane.ts:163-185, 84-110; scm.css:815-821 |
| History-item-ref picker | `navigation@1` | **`git-branch`** | text `All` / **`Auto`** / single ref name / `{0} Items`; same 100 px truncation | scmHistoryViewPane.ts:187-207, 112-142; scm.css:815-821 |
| Go to current history item | `navigation@2` | **`target`** | icon-only | scmHistoryViewPane.ts:209-231 |
| Refresh | `navigation@1000` | **`refresh`** | icon-only | scmHistoryViewPane.ts:233-252 |
| View as List / View as Tree | group `9_viewmode`, order 1 / 2 → **overflow menu** | no icon (toggled) | — | scmHistoryViewPane.ts:254-286 |
| picker label styling | `display:flex; color: var(--vscode-icon-foreground); align-items:center; font-weight:normal; line-height:16px`; disabled → `--vscode-disabledForeground`; `.codicon { color: inherit }` | — | — | scm.css:797-813 |
| title-bar label visibility | `.monaco-workbench .part.sidebar > .title > .title-actions .action-label.scm-graph-repository-picker/-history-item-picker { display:flex }` | — | — | scm.css:788-795 |
| optional "Outdated" badge | `.scm-graph-view-badge-container > .scm-graph-view-badge.monaco-count-badge.long { background: --vscode-badge-background; color: --vscode-badge-foreground; border:1px solid --vscode-contrastBorder; margin:0 6px; padding:2px 4px }` (.long base: radius 2 px, line-height normal, min-height auto) | — | — | scm.css:774-786; countBadge.css:19-24 |

### 4.6 Which refs get badges (`scm.graph.badges`)

| fact | value | source |
|---|---|---|
| setting id | `scm.graph.badges`, enum `['all','filter']` | `scm.contribution.ts:403-412` |
| **default** | **`'filter'`** | scm.contribution.ts:411 |
| renderer's observable default | `'filter'` | scmHistoryViewPane.ts:458 |
| filter semantics | refs are grouped by **colour** first; any group whose key is `''` (i.e. ref with **no** colour) is skipped unless the setting is `'all'`; then each colour group is grouped by **icon id** and groups with an empty icon id are always skipped | scmHistoryViewPane.ts:512-556 |
| first ref special case | if `references[0].color` exists, it is rendered alone *with its description* before grouping, then removed from the list | scmHistoryViewPane.ts:521-529 |
| count digit | shown inside the badge only when that colour+icon group contains more than one ref | scmHistoryViewPane.ts:569-573, 582 |

---

## 5. Items marked UNKNOWN

| item | why |
|---|---|
| Where `--vscode-sideBarTitle-border` is painted | token registered (`workbench/common/theme.ts:645-650`) but no rule in `part.css`, `paneCompositePart.css`, `sidebarpart.css` or `compositePart.ts` applies it; not found in the requested file set |
| Exact left-to-right order of `inline@2` group actions (discard vs stage) | both carry the same group+order; resolved by menu registration order at runtime — needs model |
| `padding-inline: calc((16px − 1ch)/2)` on the group count badge | depends on the resolved `1ch` width of the 11 px font — needs model |
| `.label-description` size/margin in px | declared in `em` — needs model against the inherited 13 px |
| Directory description content/width when `hidePath` is false | label text is provider-supplied; `getUriLabel` output — not a fixed metric |
