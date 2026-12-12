# VS Code 1.104.0 — Settings Editor (`workbench.action.openSettings`) exact UI spec

Extracted from the local checkout `D:\Dev\nightcode\refs\vscode` at commit `f220831ea2d946c0dcb0f3eaa480eb435a2c1260`.

All citations are `path:line` relative to the VS Code repo root. Anything marked **inferred** was
derived arithmetically or from browser CSS semantics rather than read verbatim; everything else was read.

Shorthand used below:

| Short name | Full path (relative to repo root) |
|---|---|
| `settingsEditor2.css` | `src/vs/workbench/contrib/preferences/browser/media/settingsEditor2.css` |
| `settingsWidgets.css` | `src/vs/workbench/contrib/preferences/browser/media/settingsWidgets.css` |
| `settingsEditor2.ts` | `src/vs/workbench/contrib/preferences/browser/settingsEditor2.ts` |
| `settingsTree.ts` | `src/vs/workbench/contrib/preferences/browser/settingsTree.ts` |
| `settingsWidgets.ts` | `src/vs/workbench/contrib/preferences/browser/settingsWidgets.ts` |
| `settingsTreeModels.ts` | `src/vs/workbench/contrib/preferences/browser/settingsTreeModels.ts` |
| `settingsLayout.ts` | `src/vs/workbench/contrib/preferences/browser/settingsLayout.ts` |
| `tocTree.ts` | `src/vs/workbench/contrib/preferences/browser/tocTree.ts` |
| `settingsEditorColorRegistry.ts` | `src/vs/workbench/contrib/preferences/common/settingsEditorColorRegistry.ts` |
| `settingsIndicators.ts` | `src/vs/workbench/contrib/preferences/browser/settingsEditorSettingIndicators.ts` |
| `inputBox.css` | `src/vs/base/browser/ui/inputbox/inputBox.css` |
| `selectBox.css` | `src/vs/base/browser/ui/selectBox/selectBox.css` |
| `toggle.css` | `src/vs/base/browser/ui/toggle/toggle.css` |
| `actionbar.css` | `src/vs/base/browser/ui/actionbar/actionbar.css` |
| `tree.css` | `src/vs/base/browser/ui/tree/media/tree.css` |
| `list.css` | `src/vs/base/browser/ui/list/list.css` |
| `countBadge.css` | `src/vs/base/browser/ui/countBadge/countBadge.css` |
| `suggestEnabledInput.css` | `src/vs/workbench/contrib/codeEditor/browser/suggestEnabledInput/suggestEnabledInput.css` |
| `dark_vs.json` | `extensions/theme-defaults/themes/dark_vs.json` (the `colors` block Dark+ inherits via `dark_plus.json:4`) |

The default theme Dark+ includes `./dark_vs.json` (`extensions/theme-defaults/themes/dark_plus.json:4`),
so every Dark+ hex below is either from `dark_vs.json`'s `colors` block or from the `registerColor`
defaults in `src/vs/platform/theme/common/colors/*.ts` / the `settings.*` registrations in
`settingsEditorColorRegistry.ts`.

---

## 1. Overall layout

### 1.1 Root element and centring

The editor pane root is a `div.settings-editor` with `tabindex=-1`
(`settingsEditor2.ts:420`). Its CSS:

| Property | Value | Citation |
|---|---|---|
| `height` | `100%` | `settingsEditor2.css:11` |
| `overflow` | `hidden` | `settingsEditor2.css:12` |
| `max-width` | **`1200px`** | `settingsEditor2.css:13` |
| `margin` | `auto` (horizontal centring) | `settingsEditor2.css:14` |
| focus outline | `none !important` | `settingsEditor2.css:17-19` |

`#workbench\.editor\.settings2:focus` also removes the outline (`settingsEditor2.css:6-8`).

Inside, two children are created in order by `createEditor()` (`settingsEditor2.ts:418-441`):
`div.settings-header` (`createHeader`, `settingsEditor2.ts:676`) and `div.settings-body`
(`createBody`, `settingsEditor2.ts:910`).

### 1.2 Header block

`div.settings-header` (`settingsEditor2.css:22-31`):

| Property | Value | Citation |
|---|---|---|
| `box-sizing` | `border-box` | `settingsEditor2.css:23` |
| `margin` | `auto` | `settingsEditor2.css:24` |
| `overflow` | `hidden` | `settingsEditor2.css:25` |
| `margin-top` | **`11px`** | `settingsEditor2.css:26` |
| `padding-top` | `3px` | `settingsEditor2.css:27` |
| `padding-left` / `padding-right` | **`24px`** each | `settingsEditor2.css:28-29` |
| `max-width` | `1200px` | `settingsEditor2.css:30` |

The header contains, in DOM order:

1. `div.search-container` (`settingsEditor2.ts:677`, `position: relative` per `settingsEditor2.css:33-35`)
2. `div.search-container-widgets` — **inside** `.search-container`, absolutely positioned to the
   right (`settingsEditor2.ts:756`; `settingsEditor2.css:41-49`)
3. `div.settings-header-controls` (`settingsEditor2.ts:734`) — the User/Remote/Workspace/Folder
   switcher row, `display:flex; flex-wrap:wrap; border-bottom: solid 1px; margin-top: 10px`
   (`settingsEditor2.css:71-76`). Its border colour is set from `settings.headerBorder` in JS
   (`settingsEditor2.ts:735`).

**Header height constant.** The editor itself reserves **72 px** for the header when computing the
body height: `dimension.height - (72 + 11 + 14 /* header height + editor padding */)`
(`settingsEditor2.ts:2040`). So:

- header block = `72px` (`settingsEditor2.ts:2040`)
- plus `11px` (`settings-editor > .settings-header` `margin-top`, `settingsEditor2.css:26`)
- plus `14px` (`settings-body > .monaco-split-view2` `margin-top`, `settingsEditor2.css:171-173`)

`72` is a hard-coded approximation in VS Code, not `getBoundingClientRect()` — treat it as the
authoritative number to copy, but note it does not exactly equal the sum of the sub-parts
(**inferred**: 11 + 3 + 26 (search box) + 10 + ~32 (switcher row + 1 px border) ≈ 82).

### 1.3 Body: horizontal split view (TOC | tree)

`div.settings-body { position: relative }` (`settingsEditor2.css:157-159`). It contains:

1. `div.no-results-message` (`settingsEditor2.ts:912`), hidden unless `.settings-editor.no-results`
   (`settingsEditor2.css:161-169`, `205-207`), with `margin-top: 20px`, `padding-left/right: 24px`,
   `max-width: 1200px`, `margin: auto`, and text colour = `editor.foreground`
   (`settingsEditor2.ts:927`).
2. `div.monaco-split-view2` — a horizontal `SplitView` created over `bodyContainer`
   (`settingsEditor2.ts:935-938`), with `margin-top: 14px` (`settingsEditor2.css:171-173`).

The split view holds exactly two views (`settingsEditor2.ts:940-959`):

| View | Element | `minimumSize` | Initial size | Citation |
|---|---|---|---|---|
| 0 (TOC) | `.settings-toc-container` | **100 px** (`TOC_MIN_WIDTH`) | **200 px** (`TOC_RESET_WIDTH`), restored from storage key `settingsEditor2.splitViewWidth` | `settingsEditor2.ts:115-116`, `939-949` |
| 1 (settings tree) | `.settings-tree-container` | **500 px** (`EDITOR_MIN_WIDTH`) | `Sizing.Distribute` | `settingsEditor2.ts:117`, `950-959` |

`proportionalLayout: true` (`settingsEditor2.ts:937`). Sash double-click resets the TOC to
`TOC_RESET_WIDTH` = 200 px (`settingsEditor2.ts:960-964`). Dragging stores the width
(`settingsEditor2.ts:965-968`). The separator is drawn as a **1 px** line via
`.monaco-split-view2.separator-border ... .split-view-view:not(:first-child)::before { width: 1px }`
(`src/vs/base/browser/ui/splitview/splitview.css:56-72`, colour = `settings.sashBorder` applied in
`settingsEditor2.ts:969-970`); the draggable hit area is `workbench.sash.size`, default **4 px**
(`src/vs/workbench/contrib/sash/browser/sash.contribution.ts:24-26`).

**Narrow mode.** `NARROW_TOTAL_WIDTH = TOC_RESET_WIDTH + EDITOR_MIN_WIDTH = 700`
(`settingsEditor2.ts:118-119`). When `dimension.width < 700` the root gets class `narrow-width`
(`settingsEditor2.ts:567`), which:

- hides the TOC entirely: `.settings-toc-container { display: none }` (`settingsEditor2.css:294-296`)
- sets `.settings-tree-container { margin-left: 0 }` (`settingsEditor2.css:353-355`)
- increases the row content left padding from 24 px to **33 px** (`settingsEditor2.css:213-215`)

The split view also hides view 0 when `bodyContainer.clientWidth < 700`
(`settingsEditor2.ts:2054-2056`) and forces it back to 200 px when it reappears with room for
`500 + 200` px (`settingsEditor2.ts:2057-2061`).

### 1.4 Scroll behaviour

- The settings tree is a `WorkbenchObjectTree` with `supportDynamicHeights: true`,
  `horizontalScrolling: false`, `scrollToActiveElement: true`, `multipleSelectionSupport: false`,
  `renderIndentGuides: RenderIndentGuides.None`, `transformOptimization: false`
  (`settingsTree.ts:2564-2584`). It is a **non-collapsible** object tree
  (`NonCollapsibleObjectTreeModel`, `settingsTree.ts:2506-2514`, `2622-2624`).
- Tree element heights are **estimated** then **measured**: `estimateHeight` returns `42` for a
  group, `78` for a boolean setting, `104` otherwise (`settingsTree.ts:2497-2503`); the real height
  is read back from `container.clientHeight` and pushed into the list via
  `updateElementHeight` (`settingsTree.ts:1045-1048`, `1786-1797`; `settingsEditor2.ts:1066-1073`).
- `.monaco-list-rows { min-height: 100%; overflow: visible !important }`
  (`settingsEditor2.css:365-368`) and `.monaco-list-row { overflow: visible }`
  (`settingsEditor2.css:357-363`) exist so validation popups can escape the row.
- The scrollable element gets `padding-top: 0` for both the tree and the TOC
  (`settingsEditor2.css:336-341`).
- The TOC container is overlaid: `.settings-toc-container { width:100%; position:absolute;
  z-index:10; pointer-events:none }` with the inner `.monaco-list { pointer-events: initial }`
  (`settingsEditor2.css:283-292`). The settings tree scrollbar is forced **above** sticky-scroll
  (`.shadow.top { z-index: 11 }`, `settingsEditor2.css:247-249`); the split-view separator is
  `z-index: 16` so it sits above sticky scroll too (`settingsEditor2.css:175-177`).

---

## 2. Search box

### 2.1 Construction

The search box is **not** an `<input>`: it is a `SuggestEnabledInput` — a mini Monaco
`CodeEditorWidget` in a `div.suggest-input-container` wrapper
(`src/vs/workbench/contrib/codeEditor/browser/suggestEnabledInput/suggestEnabledInput.ts:152-178`).
Created at `settingsEditor2.ts:696-724` with `triggerCharacters: ['@', ':']`, placeholder
`"Search settings"` (`settingsEditor2.ts:99`, `717-718`) and `styleOverrides.inputBorder =
settings.textInputBorder` (`settingsEditor2.ts:720-722`).

Editor options (`suggestEnabledInput.ts:466-483`):

| Option | Value | Citation |
|---|---|---|
| `fontSize` | **13 px** | `suggestEnabledInput.ts:468` |
| `lineHeight` | **20 px** | `suggestEnabledInput.ts:469` |
| `wordWrap` | `off` | `suggestEnabledInput.ts:470` |
| `scrollbar.vertical` | `hidden` | `suggestEnabledInput.ts:471` |
| `cursorWidth` | 1 | `suggestEnabledInput.ts:476` |
| `fontFamily` | `DEFAULT_FONT_FAMILY` | `suggestEnabledInput.ts:477` |

The wrapper gets `border-width: 1px; border-style: solid; border-color: <inputBorder>`
(`suggestEnabledInput.ts:310-312`) and `padding: 2px 6px; border-radius: 2px`
(`suggestEnabledInput.css:6-9`).

**Total search-box height** = 2 (top pad) + 20 (`lineHeight`) + 2 (bottom pad) + 1 + 1 (borders) =
**26 px** (**inferred** from the three cited values; the layout only ever asks for a `20` px
content height at `settingsEditor2.ts:565`).

Placeholder text: `.suggest-input-placeholder { position:absolute; z-index:1; overflow:hidden;
white-space:nowrap; text-overflow:ellipsis; pointer-events:none; margin-top:1px }`
(`suggestEnabledInput.css:17-25`), colour = `input.placeholderForeground` = `#A6A6A6` for Dark+
(`dark_vs.json:15`), applied at `suggestEnabledInput.ts:309`.

On Windows/`vs` (light) only, `.monaco-workbench.vs .suggest-input-container` gets
`border: 1px solid #ddd` (`settingsEditor2.css:37-39`).

### 2.2 Right-hand widget strip (`div.search-container-widgets`)

Appended **inside** `.search-container` (`settingsEditor2.ts:756`).

| Property | Value | Citation |
|---|---|---|
| `display` | `flex` | `settingsEditor2.css:42` |
| `align-items` | `center` | `settingsEditor2.css:43` |
| `position` | `absolute; top:0; right:0` | `settingsEditor2.css:44-46` |
| `height` | `100%` | `settingsEditor2.css:47` |
| `margin-right` | **`1px`** | `settingsEditor2.css:48` |

Contents, in order (`settingsEditor2.ts:758-777`):

1. `span.settings-count-widget.monaco-count-badge.long` — the "N Settings Found" badge.
2. An `ActionBar` (`settingsEditor2.ts:763-774`) with, pushed in order,
   **clear** (`settingsEditor2.css`… see below) and **filter**:
   `const actionsToPush = [clearInputAction, filterAction]` with `{ label:false, icon:true }`
   (`settingsEditor2.ts:776-777`).

**Action button metrics.**

| Property | Value | Citation |
|---|---|---|
| `.action-label` padding | `3px` | `settingsEditor2.css:51-55` |
| `.action-label` `margin-left` | `0` | `settingsEditor2.css:53` |
| `.action-label` `box-sizing` | `content-box` | `settingsEditor2.css:54` |
| `.action-label.monaco-custom-toggle` padding | **`2.3px`** ("to offset the border width") | `settingsEditor2.css:57-60` |
| codicon box | `16 x 16` | `actionbar.css:41-46` |
| `.action-label` default `padding`/`border-radius` | `3px` / `5px` | `actionbar.css:48-53` |
| action icon opacity | `1` (always visible in this strip) | `settingsEditor2.css:260-266` |
| disabled toggle still clickable | `.monaco-custom-toggle.disabled { pointer-events: initial }` | `settingsEditor2.css:268-270` |

So each icon button is ≈ 16 + 2·3 + potential border ≈ **22 px** square (or 16 + 2·2.3 ≈ 21 px for
the toggle variant) — **inferred** from the box model above.

**Icons** (no invented glyphs — these are the registered codicons):

| Action | Icon registration | Codicon | Citation |
|---|---|---|---|
| Clear search | `preferencesClearInputIcon` | `Codicon.clearAll` | `src/vs/workbench/contrib/preferences/browser/preferencesIcons.ts:24` |
| Filter | `preferencesFilterIcon` | `Codicon.filter` | `preferencesIcons.ts:26` |
| AI results toggle | `preferencesAiResultsIcon` | `Codicon.sparkle` | `preferencesIcons.ts:25` |
| Row "more actions" | `settingsMoreActionIcon` | `Codicon.gear` | `preferencesIcons.ts:11` |

The filter button is a *dropdown* menu action view item
(`SettingsSearchFilterDropdownMenuActionViewItem`, returned from the `actionViewItemProvider`,
`settingsEditor2.ts:764-767`), defined in `src/vs/workbench/contrib/preferences/browser/settingsSearchMenu.ts:16`.
Its menu entries **in order** (`settingsSearchMenu.ts:101-148`): "Modified", "Extension ID…",
"Feature…", "Tag…", "Language…", "Online services", "Policy services", "Setting ID".
"Modified"/"Online services"/"Policy services" are *toggles* (`createToggleAction`,
`settingsSearchMenu.ts:72`) which insert/remove the token; the "…" entries are
`createAction(...)` inserting a prefix and then triggering suggest (`settingsSearchMenu.ts:56`).

**Clear behaviour**: `clearInputAction.enabled = !!searchValue` on every input change
(`settingsEditor2.ts:728-732`). Running it calls `clearSearchResults()`
(`settingsEditor2.ts:643-647`) which also disables the AI toggle, empties the query and refocuses
the search box.

**Filter behaviour**: there is no "sort by category" toggle in the Settings editor in 1.104.0.
The closest things are (a) the filter dropdown menu above, and (b) the *result ordering* rule —
when the query consists only of filters (`!viewState.query`), results are sorted by their index in
the TOC (`settingsTreeModels.ts:959-962`); otherwise by match type / key-match score / TOC order
(`settingsTreeModels.ts:964-988`). The only "sort" command in the whole preferences contribution is
`keybindings.editor.toggleSortByPrecedence` which belongs to the **Keyboard Shortcuts** editor, not
the Settings editor (`src/vs/workbench/contrib/preferences/common/preferences.ts:82`).

### 2.3 The "N Settings Found" badge

Element: `.settings-count-widget.monaco-count-badge.long` (`settingsEditor2.ts:758`), styled
(`settingsEditor2.css:62-69`):

| Property | Value | Citation |
|---|---|---|
| `margin-right` | `3px` | `settingsEditor2.css:63` |
| `padding-bottom` | `3px` | `settingsEditor2.css:64` |
| `:empty` | `visibility: hidden` | `settingsEditor2.css:67-69` |

Base badge geometry (`countBadge.css:6-24`): `.monaco-count-badge` `padding: 3px 6px;
border-radius: 11px; font-size: 11px; min-width/min-height: 18px; line-height: 11px;
font-weight: normal`, and `.long` overrides to `padding: 2px 3px; border-radius: 2px;
min-height: auto; line-height: normal`.

Colours are set imperatively (`settingsEditor2.ts:759-761`): background `badge.background`,
foreground `badge.foreground`, border `1px solid contrastBorder` falling back to `input.background`.

**Text** (`renderResultCountMessages`, `settingsEditor2.ts:1971-2022`):

- `0` → `"No Settings Found"`
- `1` → `"1 Setting Found"`
- `n` → `"{0} Settings Found"`
- AI variant appends `". AI Results Available"` (`settingsEditor2.ts:1996-2001`)

When the label is shown, `countElement.style.display = 'block'` and the editor re-runs `layout()`
because the available input width shrank (`settingsEditor2.ts:2015-2018`). When no search model
exists it is hidden and cleared (`settingsEditor2.ts:1980-1991`). With `count === 0` the root gets
`no-results`, the message row replaces the split view, and the split view is set to
`visibility: hidden` (`settingsEditor2.ts:2019-2020`; `settingsEditor2.css:200-207`). The count
label is also mirrored into the input's `aria-label` (`settingsEditor2.ts:659-670`).

**Search box width math** (`settingsEditor2.ts:562-565`):

```
innerWidth  = min(headerContainer.clientWidth, dimension.width) - 24*2   // 24px padding each side
monacoWidth = innerWidth - 10 - countElement.clientWidth - controlsElement.clientWidth - 12
searchWidget.layout(new Dimension(monacoWidth, 20))
```

The literal constants `10` and `12` are unexplained paddings in the source
(`settingsEditor2.ts:563-564`); copy them as-is.

### 2.4 Query language

`parseQuery()` (`settingsTreeModels.ts:1137-1180`) recognises a filter-token language. Tokens:

| Token | Meaning | Citation |
|---|---|---|
| `@modified` | only settings configured in the current scope | `settingsTreeModels.ts:1162-1165`; tag name `MODIFIED_SETTING_TAG='modified'` at `src/vs/workbench/contrib/preferences/common/preferences.ts:99` |
| `@tag:<tag>` (comma-separated, quotes allowed) | tag filter | `settingsTreeModels.ts:1131`, `1157-1160` |
| `@ext:<id>` | extension filter | `settingsTreeModels.ts:1132` |
| `@feature:<name>` | feature filter | `settingsTreeModels.ts:1133` |
| `@id:<setting.id>` | setting-id filter | `settingsTreeModels.ts:1134` |
| `@lang:<languageId>` | language override filter | `settingsTreeModels.ts:1135` |

Suggest trigger characters are `@` and `:` (`settingsEditor2.ts:697`); the suggestion list
(`SUGGESTIONS`) is `settingsEditor2.ts:121-149` and includes `@modified`, `@tag:sync`,
`@tag:preview`, `@tag:experimental`, `@id:`, `@ext:`, `@feature:…`, `@tag:hasPolicy` etc.
Selecting a suggestion from the filter menu **prepends** the token to the query
(`applyFilter`, `settingsEditor2.ts:1037-1043`).

Search is debounced by `SEARCH_DEBOUNCE = 200 ms` (`settingsEditor2.ts:111`, `276`).

---

## 3. TOC (table of contents)

### 3.1 Full category tree (default VS Code categories)

Source of truth: `tocData` in `settingsLayout.ts:41-303`. Two entries are **not** in `tocData` but
are added at runtime:

- **Commonly Used** is `unshift`ed to the front (`settingsEditor2.ts:1511-1513`), built by
  `getCommonlyUsedData()` (`settingsLayout.ts:33-39`) with the settings list
  `defaultCommonlyUsedSettings` (`settingsLayout.ts:19-31`): `editor.fontSize`,
  `editor.formatOnSave`, `files.autoSave`, `editor.defaultFormatter`, `editor.fontFamily`,
  `editor.wordWrap`, `files.exclude`, `workbench.colorTheme`, `editor.tabSize`,
  `editor.mouseWheelZoom`, `editor.formatOnPaste`.
- **Extensions** is `push`ed to the end (`settingsEditor2.ts:1509`; built in
  `settingsTree.ts:558-563` with label `"Extensions"`).
- **Workspace Trust** is `unshift`ed to the very front only when the workspace is untrusted and
  restricted settings are configured (`settingsEditor2.ts:1520-1529`).

Final top-level order:

```
[Workspace Trust]  (conditional)
Commonly Used
Text Editor
Workbench
Window
Features
Application
Security
Extensions
```

The full nesting, verbatim labels and order:

**Text Editor** (`settingsLayout.ts:46-48`, settings pattern `editor.*`)
- Cursor (`:51-54`, `editor.cursor*`)
- Find (`:55-59`, `editor.find.*`)
- Font (`:60-64`, `editor.font*`)
- Formatting (`:65-69`, `editor.format*`)
- Diff Editor (`:70-74`, `diffEditor.*`)
- Multi-File Diff Editor (`:75-79`, `multiDiffEditor.*`)
- Minimap (`:80-84`, `editor.minimap.*`)
- Suggestions (`:85-89`, `editor.*suggest*`)
- Files (`:90-94`, `files.*`)

**Workbench** (`settingsLayout.ts:97-100`, `workbench.*`)
- Appearance (`:102-106`)
- Breadcrumbs (`:107-111`, `breadcrumbs.*`)
- Editor Management (`:112-116`, `workbench.editor.*`)
- Settings Editor (`:117-121`, `workbench.settings.*`)
- Zen Mode (`:122-126`, `zenmode.*`)
- Screencast Mode (`:127-131`, `screencastMode.*`)

**Window** (`settingsLayout.ts:134-137`, `window.*`)
- New Window (`:139-143`, `window.*newwindow*`)

**Features** (`settingsLayout.ts:146-149`) — no settings pattern of its own
- Accessibility Signals (`:150-154`, `accessibility.signal*`)
- Accessibility (`:155-159`, `accessibility.*`)
- Explorer (`:160-164`, `explorer.*`, `outline.*`)
- Search (`:165-169`, `search.*`)
- Debug (`:170-174`, `debug.*`, `launch`)
- Testing (`:175-179`, `testing.*`)
- Source Control (`:180-184`, `scm.*`)
- Extensions (`:185-189`, `extensions.*`)
- Terminal (`:190-194`, `terminal.*`)
- Task (`:195-199`, `task.*`)
- Problems (`:200-204`, `problems.*`)
- Output (`:205-209`, `output.*`)
- Comments (`:210-214`, `comments.*`)
- Remote (`:215-219`, `remote.*`)
- Timeline (`:220-224`, `timeline.*`)
- Notebook (`:225-229`, `notebook.*`, `interactiveWindow.*`)
- Merge Editor (`:230-234`, `mergeEditor.*`)
- Chat (`:235-239`, `chat.*`, `inlineChat.*`, `mcp`)
- Issue Reporter (`:240-245`, `issueReporter.*`) — `hide: !isWeb` (`:244`), so **not shown** in the
  desktop build

**Application** (`settingsLayout.ts:248-251`)
- Proxy (`:252-256`, `http.*`)
- Keyboard (`:257-261`, `keyboard.*`)
- Update (`:262-266`, `update.*`)
- Telemetry (`:267-271`, `telemetry.*`)
- Settings Sync (`:272-276`, `settingsSync.*`)
- Experimental (`:277-281`, `application.experimental.*`)
- Other (`:282-287`, `application.*`) — `hide: isWindows` (`:286`), so **not shown on Windows**

**Security** (`settingsLayout.ts:290-293`, `security.*`)
- Workspace (`:294-299`, `security.workspace.*`)

Empty groups are pruned: any child with no children and no settings is dropped
(`settingsTree.ts:572-576`), and `hide: true` entries are filtered out (`settingsTree.ts:570-571`).
Duplicates are de-duplicated by first-match-wins, which is why `createSettingsOrderByTocIndex`
skips already-indexed keys (`settingsEditor2.ts:1358-1377`). Settings that match no TOC entry are
only logged as a warning (`settingsEditor2.ts:1401-1410`).

### 3.2 TOC row metrics

| Metric | Value | Citation |
|---|---|---|
| Row height | **exactly `22 px`** | `tocTree.ts:153-155` (`getHeight() { return 22; }`) |
| Row wrapper | `.settings-toc-wrapper { height:100%; max-width:1200px; margin:auto; padding-left:24px }` | `settingsEditor2.css:343-351` |
| Row contents layout | `display: flex` | `settingsEditor2.css:303-305` |
| Entry line height | `22px`, `overflow:hidden`, `text-overflow:ellipsis` | `settingsEditor2.css:307-312` |
| Count line height | `22px`, `opacity: 0.8`, `margin-left: 3px` | `settingsEditor2.css:314-319` |
| Count visibility | `display:none` normally; `display:block` only in `.search-mode` | `settingsEditor2.css:314-315`, `321-323`, `733-735` |
| Indent per level | **`8 px`** | `src/vs/base/browser/ui/tree/abstractTree.ts:338` (`DefaultIndent = 8`), `:343`; overridable by `workbench.tree.indent` whose default is `8` (`src/vs/platform/list/browser/listService.ts:1404-1409`) |
| Indent application | `twistie.style.paddingLeft = indentSize px`, where `indentSize = 8 + (depth-1)*indent` | `abstractTree.ts:464`, `:375`/`:419` |
| Twistie box | `width:16px; font-size:10px; padding-right:6px; transform: translateX(3px)` | `tree.css:45-55` |
| Twistie glyph | `Codicon.treeItemExpanded`, plus `.collapsible` / `.collapsed` classes | `abstractTree.ts` (twistie rendering), `tree.css:62-68` |
| Twistie rotation when collapsed | `transform: rotate(-90deg)` on `::before` | `tree.css:66-68` |
| TOC tree options | `collapseByDefault: true`, `horizontalScrolling: false`, `hideTwistiesOfChildlessElements: true`, `renderIndentGuides: None`, `multipleSelectionSupport: false` | `tocTree.ts:220-234` |

Important: the TOC **keeps** its twisties; only the settings tree hides them
(`settingsEditor2.css:221-224`).

### 3.3 Selection highlight

The TOC is a list with `editorBackground` for *every* state — the selection is **not** a filled
bar. `TOCTree` styles (`tocTree.ts:248-265`):

| State | Background | Foreground | Citation |
|---|---|---|---|
| active selection | `editor.background` | `settings.headerForeground` | `tocTree.ts:251-252` |
| focus + selection | `editor.background` | `settings.headerForeground` | `tocTree.ts:253-254` |
| focused | `editor.background` | `settings.settingsHeaderHoverForeground` | `tocTree.ts:255-256` |
| hover | `editor.background` | `settings.settingsHeaderHoverForeground` | `tocTree.ts:257-258` |
| inactive selection | `editor.background` | `settings.headerForeground` | `tocTree.ts:259-260` |
| focus outline | `focusBorder` | — | `tocTree.ts:250` |

Plus CSS (`settingsEditor2.css:298-327`):

- non-selected rows: `color: var(--vscode-foreground); opacity: 0.9` (`:298-301`)
- selected row: `.settings-toc-entry { font-weight: bold }` (`:325-327`) ← this is the visible
  "selection" cue
- focused rows inherit the codicon colour (`settingsEditor2.css:744-747`)

### 3.4 TOC ↔ tree sync

- When the TOC selection changes and no search is active, the tree `reveal`s that group and focuses
  it (`settingsEditor2.ts:1018-1021`).
- When a search *is* active, the selected TOC group becomes `viewState.filterToCategory` and the
  tree re-renders filtered + scrolled to top (`settingsEditor2.ts:1010-1017`).
- Conversely, when the tree scrolls, `updateTreeScrollSync()` (`settingsEditor2.ts:1165-1215`) walks
  to the first visible element's parent group, expands its ancestors, collapses everything else,
  re-expands, `reveal`s it, and sets selection/focus with a synthetic `fromScroll` keyboard event so
  the focus handler does not fight the scroll.
- The scroll handler compares against the last known `scrollTop` and defers by `setTimeout(0)`
  because `setChildren` can itself fire `onDidScroll` (`settingsEditor2.ts:1096-1108`).
- Search-time TOC behaviour is controlled by `workbench.settings.settingsSearchTocBehavior`
  (`settingsEditor2.ts:100`), enum `['hide','filter']`, default **`'filter'`**
  (`src/vs/workbench/contrib/preferences/common/preferencesContribution.ts:118-127`).
  `'hide'` calls `splitView.setViewVisible(0, false)` and makes the separator transparent
  (`settingsEditor2.ts:1696-1707`).

---

## 4. Settings rows

### 4.1 Row heights

Row heights are dynamic; the *estimates* are the numbers a native port should hard-code
(`settingsTree.ts:2497-2503`):

| Element | Estimated height | Citation |
|---|---|---|
| Group header (`SettingsTreeGroupElement`) | **`42 px`** (fixed: `hasDynamicHeight()` returns `false` for groups) | `settingsTree.ts:2493-2495`, `2498-2500` |
| Boolean setting | **`78 px`** | `settingsTree.ts:2502` |
| Any other setting | **`104 px`** | `settingsTree.ts:2502` |

Real height is `container.clientHeight` fed back through `onDidChangeSettingHeight`
(`settingsTree.ts:1045-1048`; `settingsEditor2.ts:1066-1073`); for multiline text it is re-fired on
input-box height change (`settingsTree.ts:1786-1797`).

Worked-out real heights (**inferred** from the CSS, and they agree with the estimates):

- Normal setting row = 12 (top pad) + 20.2 (title line 13px×1.4 + 2px pad-bottom) + 17.2
  (description: 18.2 line − 1px margin-top) + 9 (`.setting-item-value` margin-top) + 26 (control) +
  18 (bottom pad) ≈ **102–104 px**
- Boolean row = 12 + 20.2 + 18.2 (description/checkbox line) + 26 (bottom pad, `:617-620`) ≈ **76–78 px**
- Group row = **42 px** exactly

### 4.2 Group header row

DOM: `div.monaco-tl-contents.group-title > div.settings-group-title-label.settings-row-inner-container.settings-group-level-{1,2,3}`
(`settingsTree.ts:1071-1090`; the `group-title` class is added to the row container at
`settingsTree.ts:1072`).

| Property | Value | Citation |
|---|---|---|
| `display` | `inline-block` | `settingsEditor2.css:711` |
| `margin` | `0` | `settingsEditor2.css:712` |
| `font-weight` | **`600`** | `settingsEditor2.css:713` |
| `height` | `100%` (fixed by the 42 px row) | `settingsEditor2.css:714` |
| `box-sizing` | `border-box` | `settingsEditor2.css:715` |
| `padding` | **`10px`**, `padding-left: 15px` | `settingsEditor2.css:716-717` |
| `width` | `100%` | `settingsEditor2.css:718` |
| `overflow` | `hidden`; `text-overflow: ellipsis` | `settingsEditor2.css:720-721` |
| `cursor` | `default` | `settingsEditor2.css:706-708` |
| Colour | `settings.headerForeground` | `settingsEditor2.css:184-187` |
| Level 1 font-size | **`26px`** | `settingsEditor2.css:723-725` |
| Level 2 font-size | **`22px`** | `settingsEditor2.css:726-728` |
| Level 3 font-size | **`18px`** | `settingsEditor2.css:729-731` |
| Row content box | `.monaco-tl-contents { max-width: min(100%,1200px); margin:auto; box-sizing:border-box; padding-left:24px; padding-right:24px; overflow:visible }` | `settingsEditor2.css:370-380` |
| Focus ring | `.settings-group-title-label { outline-offset: -1px }`; focused+`focus-within` → `outline: 1px solid settings.focusedRowBorder` | `settingsEditor2.css:382-385`, `238-241` |

Level mapping (`settingsTreeModels.ts:591-593`, `createSettingsTreeGroupElement`): the *root* is
depth 0, so the visible top-level categories (Text Editor, Workbench …) are **level 1** (26 px) and
their children are **level 2** (22 px). Level 3 exists for extension sub-categories. The
`settings-group-first` class is added to the first group only (`settingsTree.ts:1088-1090`) but has
**no CSS rule** in 1.104.0 (verified: no `settings-group-first` selector in
`src/vs/workbench/contrib/preferences/browser/media/`).

Note on `line-height`: `.monaco-list-row { line-height: 1.4em !important }`
(`settingsEditor2.css:357-358`) computes to a *length* on the 13 px row (≈18.2 px) and that length
is inherited by the 26 px label, so the big header text overflows its own line box but the row
itself stays 42 px tall and clips it (`overflow: hidden`, `settingsEditor2.css:720`).
**inferred** — CSS em-computed line-height inheritance.

### 4.3 Setting row anatomy

Every setting row is built by `renderCommonTemplate()` (`settingsTree.ts:861-911`) with this DOM
tree (order matters — it is also paint order):

```
.monaco-tl-contents                       (row contents, 24px side padding)
└── .setting-item-contents.settings-row-inner-container
    ├── .setting-item-title
    │   ├── .setting-item-cat-label-container       (float: left)
    │   │   ├── span.setting-item-category          ("Editor: ")
    │   │   └── span.setting-item-label > icon label
    │   └── .setting-indicators-container          (preview / overrides / …)
    ├── .setting-item-description
    ├── .setting-item-modified-indicator
    ├── .setting-item-value
    │   └── div.setting-item-control
    ├── .setting-item-deprecation-message
    └── .setting-toolbar-container
```

(For boolean rows the tree differs — see §4.3.1.)

Row-level classes on the outer `.monaco-list-row > .setting-item`: `setting-item`,
`setting-item-<type>` where type ∈ `text | number | enum | list | bool | complex | extension-toggle`
(`settingsTree.ts:862-863` and each renderer, e.g. `:1705`, `:1806`, `:1920`, `:1974-1975`).
`.is-configured` is toggled for modified rows (`settingsTree.ts:961`), `data-key`/`data-id`
attributes carry the setting key and element id (`settingsTree.ts:962-963`).

#### 4.3.1 Boolean rows (different DOM)

`SettingBoolRenderer.renderTemplate` (`settingsTree.ts:1973-2033`):

```
.setting-item-contents
├── .setting-item-title  (span.setting-item-category, span.setting-item-label, indicators)
├── .setting-item-value-description
│   ├── .setting-item-bool-control  →  .monaco-custom-toggle.monaco-checkbox.setting-value-checkbox
│   └── .setting-item-description
├── .setting-item-modified-indicator
├── .setting-item-deprecation-message
└── .setting-toolbar-container
```

There is **no CSS rule at all** for `.setting-item-value-description` or `.setting-item-bool-control`
in 1.104.0 (verified by grep over `src/vs/workbench/contrib/preferences/browser/media/`). The
checkbox sits inside a plain inline context and the description is `display: flex; cursor: pointer`
(`settingsEditor2.css:622-629`) so a click on the description text toggles the setting
(`settingsTree.ts:2051-2060`). Clicking the description does **not** toggle when disabled by policy
(`settingsEditor2.css:627-629`; `settingsTree.ts:2042-2047`).

#### 4.3.2 Title / label / category

| Property | Value | Citation |
|---|---|---|
| `.setting-item-title` | `overflow:hidden; text-overflow:ellipsis; display:inline-block; padding-bottom:2px` | `settingsEditor2.css:393-398` |
| `.setting-item-cat-label-container` | `float: left` | `settingsEditor2.css:465-467` |
| `.setting-item-label` | `margin-right: 7px` | `settingsEditor2.css:461-463` |
| label + category | `font-weight: 600`, `user-select: text` | `settingsEditor2.css:469-474` |
| label + category colour | `settings.headerForeground` | `settingsEditor2.css:184-187` |
| category extra | `opacity: 0.9` | `settingsEditor2.css:476-478` |
| category text | `displayCategory + ': '` (`"Editor: "` style prefix) | `settingsTree.ts:966` |
| title codicon | `vertical-align: middle; padding-left: 1px` | `settingsEditor2.css:446-453` |

#### 4.3.3 Description

`.setting-item-description` (`settingsEditor2.css:497-503`):

| Property | Value |
|---|---|
| `margin-top` | **`-1px`** |
| `user-select` | `text` |
| colour | `var(--vscode-foreground)` |
| `opacity` | **`0.9`** |

Markdown descriptions are rendered into `.setting-item-markdown` with `margin: 0` and
`margin-bottom: 8px` between blocks (`settingsEditor2.css:544-549`); inline `code` gets
`font-size: 11px; line-height: 15px; padding: 1px 3px; border-radius: 4px` with
`textPreformat.foreground` / `textPreformat.background` (`settingsEditor2.css:597-606`).
Links use `textLink.foreground` + `text-decoration: var(--text-link-decoration)`
(=`underline`, `src/vs/workbench/browser/media/style.css:93`) at `settingsEditor2.css:563-572`.

#### 4.3.4 Whole-row states

| State | Rule | Citation |
|---|---|---|
| focused row background | `.monaco-list-row.focused .settings-row-inner-container { background: settings.focusedRowBackground }` | `settingsEditor2.css:226-228` |
| sticky-scroll focused row | background unset | `settingsEditor2.css:230-232` |
| hover (not focused) | `.monaco-list-row:not(.focused) .settings-row-inner-container:hover { background: settings.rowHoverBackground }` | `settingsEditor2.css:234-236` |
| keyboard focus ring | `.monaco-list:focus-within .monaco-list-row.focused .setting-item-contents` → `outline: 1px solid settings.focusedRowBorder` | `settingsEditor2.css:238-241` |
| row outline | `outline: none !important` | `settingsEditor2.css:217-219` |
| row cursor | `default` | `settingsEditor2.css:362` |
| twisties in tree | `display: none !important` | `settingsEditor2.css:221-224` |
| codicon colour inside a focused row | `color: inherit !important` | `settingsEditor2.css:744-747` |

Note the tree's own list styles are all `editor.background` (so selection is invisible) except
`listFocusOutline`/hover foreground (`settingsTree.ts:2593-2611`).

### 4.4 The "modified" indicator bar

`.setting-item-modified-indicator` (`settingsTree.ts:877`, `:1991`; CSS `settingsEditor2.css:400-420`):

| Property | Value | Citation |
|---|---|---|
| default | `display: none`; `border-color: settings.modifiedItemIndicator` | `settingsEditor2.css:400-403` |
| when `.is-configured` | `display: block; content: ' '; position: absolute` | `settingsEditor2.css:405-408` |
| width | **`6 px`** | `settingsEditor2.css:409` |
| rail | `border-left-width: 2px; border-left-style: solid` | `settingsEditor2.css:410-411` |
| position | `left: 5px; top: 15px; bottom: 18px` | `settingsEditor2.css:412-414` |
| bool + list rows | `bottom: 23px` instead of 18 | `settingsEditor2.css:417-420` |

So the rail is a **2 px** vertical line, painted 5 px from the row-content left edge, starting 15 px
from the top and ending 18 px (23 px for bool/list) from the bottom, coloured
`settings.modifiedItemIndicator` = **`#0C7D9D`** in Dark+ (rgba(12,125,157) at
`settingsEditorColorRegistry.ts:16`). Hovering it shows the tooltip
`"The setting has been configured in the current scope."` (`settingsTree.ts:878-880`).

The class is toggled live without a full re-render by `updateModifiedLabelForKey()`
(`settingsEditor2.ts:1664-1674`).

### 4.5 Scope/override indicators ("Also modified in …")

Rendered into `.setting-indicators-container` inside `.setting-item-title`
(`settingsIndicators.ts:88-99`). Font is italic (`settingsEditor2.css:422-424`).

Indicator types (`settingsIndicators.ts:91-98`):

| Indicator | Trigger | Text | Citation |
|---|---|---|---|
| preview | setting has `preview` tag | badge-styled italic chip | `settingsIndicators.ts:217-…`; CSS `settingsEditor2.css:437-444` |
| workspace trust | `setting.restricted` && untrusted | `$(shield) Requires workspace trust` | `settingsIndicators.ts:142-144` |
| policy | `hasPolicyValue` | `$(briefcase) Managed by organization` | `settingsIndicators.ts:374` |
| applies-to-all-profiles | setting applied for all profiles | `Applies to all profiles` | `settingsIndicators.ts:395` |
| sync-ignored | key in ignored list | `Not synced` | `settingsIndicators.ts:185` |
| default overridden | extension/language default override | `Default value changed` | `settingsIndicators.ts:208` |
| **scope override (inline)** | exactly one override scope, no language default overrides | `Also modified in <link>` (or `Modified in <link>` when not configured) | `settingsIndicators.ts:414-417` |
| **scope override (popup)** | ≥2 scopes, or language default overrides | `Also modified elsewhere` / `Modified elsewhere` + hover list | `settingsIndicators.ts:445-448` |

The inline variant renders `a.modified-scope` (`settingsIndicators.ts:420`) which is coloured
`textLink.foreground` with underline and `cursor: pointer` (`settingsEditor2.css:455-459`). The
`.setting-item-overrides` and `.setting-item-ignored` spans are `foreground` at `0.9` opacity
(`settingsEditor2.css:426-431`).

Clicking the link (`onDidClickOverrideElement`, `settingsEditor2.ts:1075-1089`):

1. removes the current language filter from the query (`removeLanguageFilters`, `:1045-1051`),
2. if the override is language-scoped, applies `@lang:<language>` (`:1077-1079`),
3. switches the settings target to `workspace` / `user` / `remote` accordingly (`:1081-1087`),
4. finally applies `@id:<settingKey>` (`:1088`).

### 4.6 Validation message

`.setting-item-validation-message` (`settingsTree.ts:1706`, `:1921`; CSS `settingsEditor2.css:505-531`):

| Property | Value | Citation |
|---|---|---|
| default | `display: none` | `settingsEditor2.css:506` |
| colours | `inputValidation.errorBackground` / `errorForeground`, border `1px solid inputValidation.errorBorder` | `settingsEditor2.css:507-509` |
| when `.invalid-input` | `display: block; position: absolute; padding: 5px; margin-top: -1px; z-index: 1` | `settingsEditor2.css:512-519` |
| list variant | `position: static; margin-top: 1rem` | `settingsEditor2.css:520-523` |
| text setting width | **`420px`** | `settingsEditor2.css:525-527` |
| number setting width | **`200px`** | `settingsEditor2.css:529-531` |

### 4.7 Deprecation message

`.setting-item-deprecation-message { margin-top: 3px; display: none; color: errorForeground }`,
shown as `display: flex` under `.is-deprecated` (`settingsEditor2.css:480-495`). A
`.codicon.codicon-error` is prepended and the message colour is inherited by it
(`settingsTree.ts:1001`; `settingsEditor2.css:492-495`). Deprecated settings that are *not*
configured are not rendered at all (`settingsTreeModels.ts:600-609`).

### 4.8 Row hover toolbar

`.setting-toolbar-container` (`settingsTree.ts:887-888`):

| Property | Value | Citation |
|---|---|---|
| `position` | `absolute` | `settingsEditor2.css:251-252` |
| `left` | **`-22px`** (sits in the 24 px gutter) | `settingsEditor2.css:253` |
| `top` | **`8px`** | `settingsEditor2.css:254` |
| `width` / `height` | **`22px`** each | `settingsEditor2.css:256-257` |
| icon opacity | `0` by default; `1` on row hover, row focus, toolbar hover or open menu | `settingsEditor2.css:272-277`, `260-266` |
| fade | `transition: opacity .3s` unless `.reduce-motion` | `settingsEditor2.css:279-281` |

The toolbar is a `ToolBar` with `moreIcon: settingsMoreActionIcon` (`Codicon.gear`) and
`renderDropdownAsChildElement` (`settingsTree.ts:931-944`).

---

## 5. Controls

### 5.1 Checkbox (boolean setting)

The control is a `Toggle` (`settingsTree.ts:1998-2005`) with
`icon: Codicon.check`, `actionClassName: 'setting-value-checkbox'`, `isChecked: true`.

| Property | Value | Citation |
|---|---|---|
| base class | `.monaco-custom-toggle` | `toggle.css:6`, `src/vs/base/browser/ui/toggle/toggle.ts` (`classes = ['monaco-custom-toggle']`) |
| base size | `20 x 20`, `border-radius: 3px`, `border: 1px solid transparent`, `padding: 1px`, `box-sizing: border-box`, `margin-left: 2px` | `toggle.css:6-19` |
| hover | `background: inputOption.hoverBackground` | `toggle.css:21-23` |
| **`.monaco-checkbox` size** | **`18 x 18`** | `toggle.css:40-50` (also duplicated in `settingsEditor2.css:631-639`) |
| border | **`1px solid transparent`** (colour overridden below) | `toggle.css:43`; `settingsEditor2.css:634` |
| `border-radius` | **`3px`** | `toggle.css:44`; `settingsEditor2.css:635` |
| `margin-right` | **`9px`** | `toggle.css:45`; `settingsEditor2.css:636` |
| `margin-left` | `0` | `toggle.css:46`; `settingsEditor2.css:637` |
| `padding` | `0` | `toggle.css:47`; `settingsEditor2.css:638` |
| `background-size` | `16px !important` | `toggle.css:49` |
| unchecked glyph | `.codicon:not(.checked)::before { opacity: 0 }` | `settingsEditor2.css:641-643` |
| colours (settings) | bg `settings.checkboxBackground`, fg `settings.checkboxForeground`, border `settings.checkboxBorder` — all `!important` | `settingsWidgets.css:26-30` |
| nested checkbox in object rows | `.setting-list-object-input-key-checkbox { margin-left: 4px; height: 24px }`, inner toggle `margin-top: 3px` | `settingsWidgets.css:31-37` |

Colour values in Dark+:
`settings.checkboxBackground` = `checkbox.background` = `dropdown.background` = **`#3C3C3C`**
(`settingsEditorColorRegistry.ts:30`, `src/vs/platform/theme/common/colors/inputColors.ts:176-178`,
`:93-95`); `settings.checkboxForeground` = `dropdown.foreground` = **`#F0F0F0`** (`:31`,
`inputColors.ts:184-186`, `:101-103`); `settings.checkboxBorder` = `checkbox.border`, which Dark+
explicitly overrides to **`#6B6B6B`** (`dark_vs.json:5`) via `inputColors.ts:188-190`.

### 5.2 Text input (`.setting-item-text`)

An `InputBox` with `flexibleHeight: false`, `flexibleWidth: false`
(`settingsTree.ts:1708-1714`), class `.monaco-inputbox`. The DOM is
`.setting-item-control > .monaco-inputbox > .ibwrapper > input.input`.

| Property | Value | Citation |
|---|---|---|
| container width | **`420px`** (`.setting-item.setting-item-text .setting-item-control`) | `settingsEditor2.css:654-656` |
| container `border-radius` | `2px` | `inputBox.css:11` |
| inner padding | **`4px 6px`** (both `.input` and `.mirror`) | `inputBox.css:17-22` |
| input font | `inherit`, `font-size: inherit`, `line-height: inherit` | `inputBox.css:29-40` |
| background | `settings.textInputBackground` | `settingsTree.ts:1695-1699` → `settingsEditor2.css` consumers via `getInputBoxStyle` |
| foreground | `settings.textInputForeground` | same |
| border | always `1px solid <border or transparent>` — set inline, so it is `1px` even when the token is null | `src/vs/base/browser/ui/inputbox/inputBox.ts:584`, `:571-585` |
| multiline max height | **`150 px`** (`MULTILINE_MAX_HEIGHT`) | `settingsTree.ts:1702`, `:1711` |
| multiline element | `textarea.input` (no scrollbar), auto-grows up to the max | `inputBox.ts:142`, `:153-154`, `:592-598` |
| up/down arrow keys | swallowed so the list can navigate | `settingsTree.ts:1761-1765` |

Effective single-line height (**inferred**): 4 + 4 padding + 1.4 × 13 ≈ 18.2 text + 1 + 1 border
≈ **27–28 px**. Dark+ colours: background `#3C3C3C` (`inputColors.ts:19-21`), foreground `#CCCCCC`
(`inputColors.ts:23-25` inheriting `foreground` = `#CCCCCC`, `src/vs/platform/theme/common/colors/baseColors.ts:13-15`),
border `null` → transparent (`inputColors.ts:27-29`).

### 5.3 Number input (`.setting-item-number`)

`InputBox` with `type: 'number'` (`settingsTree.ts:1923`), so the DOM is
`.setting-item-control > .monaco-inputbox > .ibwrapper > input[type=number].input`.

| Property | Value | Citation |
|---|---|---|
| min width of control | **`200px`** | `settingsEditor2.css:650-652` |
| validation message width | `200px` | `settingsEditor2.css:529-531` |
| native spin buttons | hidden (`-webkit-appearance: none`, `appearance: textfield`) | `settingsEditor2.css:533-542` |
| `step` | `'1'` for integer types, `'any'` otherwise | `settingsTree.ts:1958` |
| padding / border / radius | identical to §5.2 (`inputBox.css:11`, `:17-22`) | — |
| colours | `settings.numberInputBackground/Foreground/Border` | `settingsTree.ts:1910-1914`; registration `settingsEditorColorRegistry.ts:40-42` |

Dark+ values are the same as text input: `#3C3C3C` / `#CCCCCC` / transparent.

### 5.4 Dropdown / select (`.setting-item-enum`)

A `SelectBox` rendered into `.setting-item-control` (`settingsTree.ts:1805-1843`); the `<select>`
element also carries the focus-target class (`settingsTree.ts:1821-1825`) and the enum-specific
description element `.setting-item-enumDescription` is inserted right after the description
(`settingsTree.ts:1832`; CSS `settingsEditor2.css:613-615`: `display: block`).

| Property | Value | Citation |
|---|---|---|
| **height** | **`26px`** | `settingsEditor2.css:667-672` |
| `padding` | **`2px 6px`** | `settingsEditor2.css:670-671` |
| `font` | `inherit` | `settingsEditor2.css:669` |
| `width` | `initial` (natural), but the `<select>` inside is **`320px`** | `settingsEditor2.css:668`; `:663-665` |
| control min-width | `initial` (the 320 px is on the select) | `settingsEditor2.css:658-661` |
| base class | `.monaco-select-box { width:100%; cursor:pointer; border-radius:2px }` | `selectBox.css:6-10` |
| dropdown container font | `13px` normal, no text-transform | `selectBox.css:12-16` |
| in an action bar | `min-width:100px; min-height:18px; padding: 2px 23px 2px 8px` | `selectBox.css:24-29` |
| custom-drawn list padding | `--dropdown-padding-top: 1px`, `--dropdown-padding-bottom: 1px` (hc: 3/4) | `selectBoxCustom.css:6-16` |
| list container padding | `padding: 1px` on left/right + the two above | `selectBoxCustom.css:48-58` |
| option text | `padding-left: 3.5px`, ellipsis | `selectBoxCustom.css:73-79` |
| option detail | `padding-left: 3.5px`, `opacity: 0.7` | `selectBoxCustom.css:81-88` |
| right decorator | `padding-right: 10px` — used for the `"default"` marker | `selectBoxCustom.css:90-96`; text set at `settingsTree.ts:1884` |
| details pane | `padding: 5px` | `selectBoxCustom.css:60-62` |
| dropdown radius | bottom corners `3px` | `selectBoxCustom.css:44-45` |

Enum option building (`settingsTree.ts:1850-1907`): if the current value is not in the enum list, the
default value is **unshifted** as an extra option with an empty label; the option matching the
default carries `decoratorRight: "default"` (`settingsTree.ts:1884`). The control uses
`useCustomDrawn` when there is no native context menu (`settingsTree.ts:1816`).

Colours: `settings.dropdownBackground` = **`#3C3C3C`**, `settings.dropdownForeground` = **`#F0F0F0`**,
`settings.dropdownBorder` = `dropdown.border` = `dropdown.background` = **`#3C3C3C`**,
`settings.dropdownListBorder` = `editorWidget.border` = **`#454545`**
(`settingsEditorColorRegistry.ts:24-27`; `inputColors.ts:93-107`; `src/vs/platform/theme/common/colors/editorColors.ts:57-59`).

### 5.5 List / array editing (`.setting-item-list`)

Widgets: `ListSettingWidget` (`settingsWidgets.ts:452`), `ExcludeSettingWidget` /
`IncludeSettingWidget` (`:781`, `:817`). Container classes: `setting-list-widget` and
`setting-list-include-exclude-widget` (`settingsWidgets.ts:487`, `:783`, `:819`).

| Property | Value | Citation |
|---|---|---|
| `.setting-item-contents` bottom padding | **`26px`** | `settingsEditor2.css:617-620` |
| control width | `100%` | `settingsWidgets.css:6-8` |
| widget padding | `padding: 1px; margin-bottom: 1px` | `settingsWidgets.css:225-230` |
| row display | `display: flex`, `position: relative`, **`max-height: 24px`** | `settingsWidgets.css:112-114`, `:138-142` |
| row header | `font-weight: bold`, same 24 px max height | `settingsWidgets.css:144-146` |
| value / sibling / key / object-value | `display:inline-block; line-height:24px; min-height:24px` | `settingsWidgets.css:78-86` |
| `.setting-list-value` width | **`60%`**, `padding-right: 40px` (room for the pencil) | `settingsWidgets.css:52-54`, `:67-72` |
| `.setting-list-value.no-sibling` | `width: 100%` | `settingsWidgets.css:58-60` |
| `.setting-list-sibling` width | **`40%`**, `opacity: 0.7`, `margin-left: 0.5em`, `font-size: 0.9em`, `white-space: pre`, `padding-right: 50px` | `settingsWidgets.css:55-57`, `:94-103` |
| value/sibling inner margins | `margin-right: 3px; margin-left: 2px` | `settingsWidgets.css:10-14` |
| overflow | `white-space:nowrap; text-overflow:ellipsis; overflow:hidden` on value/sibling/key/object-value | `settingsWidgets.css:16-24` |
| row hover | `background: list.hoverBackground; color: list.hoverForeground` | `settingsWidgets.css:115-118` |
| row selected + focus | `list.activeSelectionBackground/Foreground` | `settingsWidgets.css:119-122` |
| row selected, not focused | `list.inactiveSelectionBackground/Foreground` | `settingsWidgets.css:123-126` |
| row drag target | `list.dropBackground` | `settingsWidgets.css:131-133` |
| row actions | hidden until hover/selected; `.action-label { width:16px; height:20px; padding:2px; margin-right:2px }` | `settingsWidgets.css:105-110`, `:160-178` |
| **inline edit inputs** | `.setting-list-valueInput, .setting-list-siblingInput, .setting-list-object-input { height: 24px; max-width: 320px; margin-right: 4px }` | `settingsWidgets.css:201-211` |
| no-sibling edit input | `max-width: unset; width: 100%` | `settingsWidgets.css:208-215` |
| OK / Cancel buttons | `.monaco-text-button` inside a list gets `padding: 4px 14px`; OK has `margin: 0 4px` | `settingsWidgets.css:180-184`, `:221-223` |
| Add button | `.setting-list-addButton { display:inline-block; margin-top:4px; margin-right:4px }`; hidden while a new-row edit is open | `settingsWidgets.css:186-194`; `settingsWidgets.ts:236-237` |
| include/exclude patterns | monospace font (`--monaco-monospace-font`, = `Consolas, "Courier New", monospace` on Windows per `src/vs/workbench/browser/media/style.css:32`) | `settingsWidgets.css:88-92` |

Behaviour (`settingsWidgets.ts`): `↑`/`↓` move the selected row (`:190-201`); a pointer-down selects
the clicked row (`:357-…`); a double-click starts editing (`:188`); the add button sets the model's
edit key to `'create'` (`:349-352`); row edits are committed by the OK button
(`:697-710`) — this is why `renderTree()` treats list rows specially and lets them refresh live
(`settingsEditor2.ts:1606-1608`).

Localised strings for a list widget (`settingsWidgets.ts:742-746`): `Remove Item`, `Edit Item`,
`Add Item`, `Item…`, `Sibling…`. For include/exclude (`:808-812`): `Remove Exclude Item`,
`Edit Exclude Item`, `Add Pattern`, `Exclude Pattern…`, `When Pattern Is Present…`; include variants
at `:844-848`. For objects (`:1297-1302`): `Remove Item`, `Reset Item`, `Edit Item`, `Add Item`,
header `Item` / `Value`.

### 5.6 Object / table editing (`.setting-item-list .setting-list-object-widget`)

`ObjectSettingDropdownWidget` (`settingsWidgets.ts:918-972`), container class
`setting-list-object-widget` (`settingsWidgets.ts:972`).

| Property | Value | Citation |
|---|---|---|
| key column width | **`40%`**, `margin-left: 4px` | `settingsWidgets.css:43-46` |
| value column width | **`60%`** (`100%` in the input variant) | `settingsWidgets.css:74-76`, `:62-65` |
| input key min width | `min-width: 40%`, `margin-left: 0` | `settingsWidgets.css:47-50` |
| row layout | `display:flex; padding-right: 4px` | `settingsWidgets.css:148-152` |
| **zebra striping** | odd, non-hovered, non-focused, non-selected rows and the header: `background-color: rgba(130,130,130,0.04)` | `settingsWidgets.css:154-158` |
| row max height | `24px` | `settingsWidgets.css:138-142` |
| per-row `<select>` | container `width: 320px`; select `width: inherit`; `height: 24px` | `settingsWidgets.css:238-243`, `:232-236` |
| value cell clickable | `cursor: pointer` | `settingsWidgets.css:38-41` |

DOM per row: `.setting-list-row.setting-list-object-row > .setting-list-object-key` +
`.setting-list-object-value` (`settingsWidgets.ts:1029-1033`); header row
`.setting-list-row-header > .setting-list-object-key` + `.setting-list-object-value`
(`settingsWidgets.ts:1017-1019`); edit row `.setting-list-edit-row.setting-list-object-row`
(`settingsWidgets.ts:1042`); input wrappers `.setting-list-object-input-key` /
`.setting-list-object-input-value` inside `.setting-list-object-value-container`
(`settingsWidgets.ts:1084-1089`, `:1163-1175`, `:1215-1217`).

`ObjectSettingCheckboxWidget` (`settingsWidgets.ts:1320-1397`) reuses the same table but each row is
`.setting-list-edit-row.setting-list-object-row.setting-item-bool` with a checkbox
(`settingsWidgets.ts:1386-1397`).

### 5.7 Complex / "edit in settings.json" rows

`SettingComplexRenderer` (`settingsTree.ts:1138-1214`) renders
`a.edit-in-settings-button` inside `.setting-item-control`, text
`"Edit in settings.json"` (`settingsTree.ts:1139`, `:1172-1174`; for `[language]` blocks the text is
`"Edit settings for <lang>"`, `settingsTree.ts:1170`).

- colour `textLink.foreground`, underlined, `opacity: 0.9` (`settingsEditor2.css:551-553`, `:563-572`)
- hover/active → `textLink.activeForeground` + underline (`settingsEditor2.css:582-595`)
- focus → `outline: 1px solid focusBorder; outline-offset: -1px` (`settingsEditor2.css:574-580`)

`SettingComplexObjectRenderer` additionally renders an `ObjectSettingDropdownWidget` plus
`a.complex-object.edit-in-settings-button` inside
`.complex-object-edit-in-settings-button-container { margin-top: 9px }`
(`settingsTree.ts:1220-1240`; `settingsEditor2.css:555-561`).

### 5.8 Buttons used inside the editor

- `.monaco-text-button`: `box-sizing:border-box; display:flex; width:100%; padding:4px;
  border-radius:2px; justify-content:center; align-items:center; border:1px solid button.border;
  line-height:18px` (`src/vs/base/browser/ui/button/button.css:6-18`).
- disabled button: `opacity: 0.4 !important` (`button.css:28-32`).
- "Show matching extensions" (the new-extensions row): `.settings-new-extensions-button
  { margin: auto; margin-bottom: 15px; width: initial; padding: 4px 10px }`
  (`settingsEditor2.css:695-704`); label from `settingsTree.ts:1118`.
- Extension toggle row buttons: `.setting-item-extension-toggle-button`
  (`display:inline-block; width: fit-content`) and `.setting-item-extension-dismiss-button`
  (`+ margin-left: 8px`) (`settingsEditor2.css:189-198`; construction `settingsTree.ts:2082-2095`).

---

## 6. Interaction rules (from the TS source)

### 6.1 Change → write path

1. A control fires `onChange` with the new value; the renderer re-emits `onDidChangeSetting` with
   `{ key, value, type, manualReset: false, scope }` (`settingsTree.ts:987-993`, e.g. `:2001-2003`
   for the checkbox, `:1716-1719` for text).
2. `SettingsEditor2.onDidChangeSetting()` decides fast vs slow debounce
   (`settingsEditor2.ts:1150-1163`):
   - **fast = 200 ms** (`SETTING_UPDATE_FAST_DEBOUNCE`) for `Enum, Array, BooleanObject, Object,
     Complex, Boolean, Exclude, Include`
   - **slow = 1000 ms** (`SETTING_UPDATE_SLOW_DEBOUNCE`) for scalars such as text/number
   (`shouldSettingUpdateFast`, `settingsEditor2.ts:151-164`; constants `:112-113`).
   If a *different* key is pending, the pending one is flushed immediately (`:1153-1155`).
3. `updateChangedSetting()` (`settingsEditor2.ts:1231-1271`):
   - resolves the target: an URI target ⇒ `WORKSPACE_FOLDER`, otherwise the switcher's target,
     defaulting to `USER_LOCAL` (`:1234-1236`);
   - builds `overrides = { resource, overrideIdentifiers: languageFilter ? [languageFilter] : undefined }`
     (`:1237`);
   - **reset shortcut**: when the target is not workspace/folder and there is no language filter,
     if the new value equals the inspected default the value is replaced with `undefined`, i.e. a
     *reset* rather than a write (`:1241-1248`);
   - calls
     `configurationService.updateValue(key, value, overrides, configurationTarget, { handleDirtyFile: 'save' })`
     (`:1250`);
   - afterwards: if the query contains `@modified`, refresh the TOC (`:1252-1256`); re-render the
     row (`:1257`); clear the pending update (`:1258`); emit telemetry (`:1260-1269`).
4. `ConfigurationEditing.writeConfiguration` queues writes to avoid races
   (`src/vs/workbench/services/configuration/common/configurationEditing.ts:163-176`), validates,
   gets a text-model reference for the settings file, computes one edit
   (`:178-218`, `:244-256`), applies it into the buffer and **saves** the file
   (`:231-242`, `:220-229`). `handleDirtyFile: 'save'` means a dirty settings.json is saved first
   (`:195-200`).

### 6.2 The "modified" state

- `isConfigured` is computed by `inspectSelf()` → `inspectSetting(key, target, languageFilter, …)`
  (`settingsTreeModels.ts:276-280`, `:656-703`). A setting counts as configured when the scope value
  for the selected target exists; it is forced back to `false` if a language filter is active but the
  language-specific value is not the one being inspected (`settingsTreeModels.ts:676-697`).
- Policy values override everything: value shown = policy value, `isConfigured = false`
  (`settingsTreeModels.ts:346-351`).
- The visual indicator (§4.4) is `.is-configured` on `.setting-item-contents`
  (`settingsTree.ts:961`), toggled in place by `updateModifiedLabelForKey`
  (`settingsEditor2.ts:1664-1674`).
- `@modified` is *synthesised*: during inspection `MODIFIED_SETTING_TAG` is added to the element's
  tag set when configured (`settingsTreeModels.ts:376-378`), and `matchesAllTags()` requires the
  filter tags to be a **subset** of the setting's tags (`settingsTreeModels.ts:392-408`).

### 6.3 Per-language override affordance

Covered in §4.5. Two extra rules:

- The `@lang:` filter makes the whole editor show the language override scope, and the header's
  User/Remote/Workspace/Folder tab labels get a `" [<Language>]"` suffix
  (`preferencesWidgets.ts:327-339`).
- Settings whose scope is `LANGUAGE_OVERRIDABLE` are always shown under a `@lang:` filter
  (`settingsTreeModels.ts:495-502`).

### 6.4 Scroll-into-view on search

- `onDidFinishSearch(expandResults, …)` (`settingsEditor2.ts:1861-1872`): when `expandResults`, it
  clears the TOC focus and `filterToCategory`, **expands the whole TOC**, and sets
  `settingsTree.scrollTop = 0`.
- The debounced input handler always calls `onSearchInputChanged(true)` → `triggerSearch(query, true)`
  (`settingsEditor2.ts:728-732`, `:1676-1685`).
- Clicking a `#setting.id#` link inside a description (the `.setting-item-markdown` link handler,
  `settingsTree.ts:1028-1050`) calls `onDidClickSetting()` (`settingsEditor2.ts:820-878`), which
  `reveal()`s the target at the *source row's* relative top so the target lands where the source
  was. If the target is filtered out, it re-runs the search with an empty query and retries
  (`:869-877`), then focuses the target's control 50 ms later (`:851-866`).
- TOC row re-ordering during search keeps the tree and TOC in lock-step via
  `updateTreeScrollSync()` (§3.4).

### 6.5 Other behaviours worth copying

- Focus model is an enum `SettingsFocusContext { Search, TableOfContents, SettingTree, SettingControl }`
  (`settingsEditor2.ts:75-80`), remembered and restored by `focus()` (`:570-592`).
- Render is deferred while a setting control is focused: `renderTree()` schedules a refresh on blur
  instead of yanking the DOM under the caret (`settingsEditor2.ts:1598-1617`, `:1337-1356`).
- Search state (query + target) is persisted per editor group under `settingsEditorState`
  (`settingsEditor2.ts:105`, `:2068-2080`, `:493-513`).
- TOC split width is persisted under `settingsEditor2.splitViewWidth` (`settingsEditor2.ts:939`,
  `:965-968`).
- `Ctrl+,` opens the editor (`src/vs/workbench/contrib/preferences/browser/preferences.contribution.ts:229-234`).
  The TOC can be focused with `settings.action.focusTOC`, the list with
  `settings.action.focusSettingsList`, the control with `settings.action.focusSettingControl`
  (`preferences.contribution.ts:57-62`).

---

## 7. The JSON settings file connection

### 7.1 Which file

`Preferences: Open Settings (JSON)` = `workbench.action.openSettingsJson`
(`preferences.contribution.ts:272-283`) which calls
`preferencesService.openSettings({ jsonEditor: true, … })`. The title-bar button
`"Open Settings (JSON)"` is `settings.switchToJSON` (`preferences.contribution.ts:1340-1360`),
which calls `SettingsEditor2.switchToSettingsFile()` and preserves the typed query as the
`query` option (`settingsEditor2.ts:880-883`).

The target file depends on the selected scope (`settingsEditor2.ts:885-907`):

| Scope | File | Citation |
|---|---|---|
| `USER_LOCAL` (default) | `<userDataDir>/User/settings.json` | `src/vs/platform/environment/common/environmentService.ts:53-56` (`appSettingsHome = <userDataPath>/User`), `src/vs/platform/userDataProfile/common/userDataProfile.ts:286` (default profile location = `userRoamingDataHome`), `:159` (`settingsResource = joinPath(location, 'settings.json')`) |
| `USER_LOCAL`, non-default profile | `<userDataDir>/User/profiles/<id>/settings.json` | `userDataProfile.ts:229`, `:159` |
| `USER_REMOTE` | the remote's `settingsPath` | `src/vs/workbench/services/preferences/browser/preferencesService.ts:196-200` |
| `WORKSPACE` | `<workspace>.code-workspace`, key `settings` | `configurationEditing.ts:594`, `:610-618`, `:641` |
| folder | `<folder>/.vscode/settings.json` | `src/vs/workbench/services/preferences/common/preferences.ts:349`; `configurationEditing.ts:636-637` |

`<userDataPath>` is `%APPDATA%\Code` on Windows (**inferred** from `paths.userDataDir` at
`environmentService.ts:53`; the exact default is resolved in the native/main process, not in this
file). The settings editor also reads a virtual read-only document
`vscode://schemas/default-settings` … concretely `vscode://defaultsettings/defaultSettings.json`
(`preferencesService.ts:112`) for the defaults view.

### 7.2 The exact JSONC formatting VS Code writes

Writes go through `jsonEdit.setProperty()` + `jsonFormatter.format()`
(`configurationEditing.ts:244-256`; `src/vs/base/common/jsonEdit.ts:14-120`;
`src/vs/base/common/jsonFormatter.ts:56-98`). The formatting options come from the **settings file's
own text model** (`configurationEditing.ts:258-262`):

```
formattingOptions = { insertSpaces, tabSize, eol }  from model.getOptions() / model.getEOL()
```

Consequences to reproduce exactly:

1. **Indentation** is `' '.repeat(tabSize)` when `insertSpaces`, else `'\t'`
   (`jsonFormatter.ts:88-89`, `:98`). `tabSize`/`insertSpaces` are the values of the JSON document
   as the editor sees them, i.e. `editor.tabSize` (default **4**) and `editor.insertSpaces`
   (default **`true`** for JSON since JSON has no language-level override — the JSON language
   feature only contributes `editor.quickSuggestions` under `[json]`/`[jsonc]`, see
   `extensions/json-language-features/package.json` `configurationDefaults`). **inferred**: a fresh
   `settings.json` therefore gets 4-space indentation and the file's existing EOL.
2. **EOL** is preserved from the file (`jsonFormatter.ts:83`, `:244-256`; falls back to `\n` only
   when undetectable). On Windows a VS Code-created settings.json uses CRLF (**inferred** from the
   `eol` detection path).
3. **A new property is appended at the END of the top-level object**, because
   `getInsertionIndex` is not passed by the configuration writer — `setProperty` is called with
   four arguments at `configurationEditing.ts:246`, so `index = parent.children.length`
   (`jsonEdit.ts:73`). Keys are therefore **not sorted**; insertion order is preserved and new keys
   are appended.
4. **Only the touched line range is reformatted**, not the whole file
   (`jsonEdit.ts:122-151` — the edit is widened to whole lines and `format` is applied only to that
   range).
5. **Values are serialised with `JSON.stringify`** (compact, single line):
   - new property text is `` `${JSON.stringify(key)}: ${JSON.stringify(value)}` `` (`jsonEdit.ts:72`)
   - existing property is replaced by `JSON.stringify(value)` (`jsonEdit.ts:66`)
   - then `withFormatting` re-runs `format` over the affected lines.
   So a multi-line object/array value **is** re-indented into multiple lines by the formatter
   (`jsonFormatter.ts:211-213` handles the stringify + EOL replacement path), but scalar values stay
   on one line.
6. **Deleting** a property removes its own text plus the preceding comma (or the following comma
   when it is the first child) (`jsonEdit.ts:44-63`).
7. Language-scoped writes go into an override key: `jsonPath = ["[<lang>]", key]` where the override
   key is `'[' + id + ']'` (`configurationEditing.ts:610`;
   `src/vs/platform/configuration/common/configurationRegistry.ts:898-900`).
8. Writing to a `.code-workspace` file nests everything under `"settings"` (`configurationEditing.ts:616-618`).
9. The whole-file replacement path (`jsonPath.length === 0`) uses
   `JSON.stringify(value, null, indent)` with the same indent choice (`configurationEditing.ts:249-255`).
10. The settings.json is edited **through the text model and then saved** with
    auto-save-after-short-delay enabled so no dirty dot flashes
    (`configurationEditing.ts:205-217`, `:220-229`).
11. There is **no comment stripping**: JSONC comments and trailing commas in the file are preserved
    because only offsets computed from the JSON AST are edited (`jsonEdit.ts` works on
    `parseTree` offsets; unparsable content aborts the write with
    `ERROR_INVALID_CONFIGURATION`, `configurationEditing.ts:191-193`, `:499-509`).

---

## 8. Colour tokens used by the Settings editor

Every `settings.*` token registered in 1.104.0 lives in
`src/vs/workbench/contrib/preferences/common/settingsEditorColorRegistry.ts`. There is **no other
file** registering `settings.*` colours (verified with a repo-wide grep for
`registerColor('settings.`). There are **21** of them.

> **Correction to the task brief:** `settings.groupHeaderForeground` does **not** exist in 1.104.0,
> and neither does `settings.listBackground`. A repo-wide grep for `groupHeaderForeground` returns
> zero hits. Group headers and setting labels both use `settings.headerForeground`.

`transparent(c, f)` = same RGB with alpha multiplied by `f`
(`src/vs/base/common/colorUtils.ts:315-317`; `src/vs/base/common/color.ts` `transparent(factor)`).

| Token | Registration (default) | Dark+ effective hex | Where used |
|---|---|---|---|
| `settings.headerForeground` | `#444444` / dark **`#e7e7e7`** / hcDark `#ffffff` / hcLight `#292929` — `settingsEditorColorRegistry.ts:12` | **`#E7E7E7`** | `settingsEditor2.css:119` (checked scope tab), `:122` (its bottom border), `:184-187` (group title + setting label + setting category); as list foreground in `tocTree.ts:252`, `:254`, `:260` |
| `settings.settingsHeaderHoverForeground` | `transparent(settingsHeaderForeground, 0.7)` — `settingsEditorColorRegistry.ts:13` | **`#E7E7E7` @ 70 % α** (= `#E7E7E7B3` **inferred**) | `tocTree.ts:256-257` (TOC focused/hover foreground). No CSS file:line — applied via `getListStyles` |
| `settings.modifiedItemIndicator` | light `rgba(102,175,224)`, dark **`rgba(12,125,157)`** = `#0C7D9D`, hcDark `rgba(0,73,122)`, hcLight `rgba(102,175,224)` — `settingsEditorColorRegistry.ts:14-19` | **`#0C7D9D`** | `settingsEditor2.css:402` (the 2 px modified rail's `border-color`) |
| `settings.headerBorder` | `PANEL_BORDER` — `settingsEditorColorRegistry.ts:20`; `PANEL_BORDER` = `#808080` @ 0.35 α (`src/vs/workbench/common/theme.ts:482-487`) | **`#808080` @ 35 % α** (`#80808059` **inferred**) | `settingsEditor2.css:74` (`border-bottom: solid 1px` — colour set in JS at `settingsEditor2.ts:735`) |
| `settings.sashBorder` | `PANEL_BORDER` — `settingsEditorColorRegistry.ts:21` | `#808080` @ 35 % α | applied at `settingsEditor2.ts:969-970`, `:2062-2064` (split-view separator) |
| `settings.dropdownBackground` | `dropdown.background` — `settingsEditorColorRegistry.ts:24`; dark `#3C3C3C` at `src/vs/platform/theme/common/colors/inputColors.ts:93-95` | **`#3C3C3C`** | `settingsTree.ts:1809` (select-box styles). No CSS rule |
| `settings.dropdownForeground` | `dropdown.foreground` — `:25`; dark `#F0F0F0` at `inputColors.ts:101-103` | **`#F0F0F0`** | `settingsTree.ts:1810` |
| `settings.dropdownBorder` | `dropdown.border` — `:26`; dark = `dropdown.background` = `#3C3C3C` (`inputColors.ts:105-107`) | **`#3C3C3C`** | `settingsTree.ts:1811` |
| `settings.dropdownListBorder` | `editorWidget.border` — `:27`; dark `#454545` (`editorColors.ts:57-59`) | **`#454545`** | `settingsTree.ts:1812` |
| `settings.checkboxBackground` | `checkbox.background` — `:30`; → `dropdown.background` `#3C3C3C` (`inputColors.ts:176-178`) | **`#3C3C3C`** | `settingsWidgets.css:27` |
| `settings.checkboxForeground` | `checkbox.foreground` — `:31`; → `dropdown.foreground` `#F0F0F0` (`inputColors.ts:184-186`) | **`#F0F0F0`** | `settingsWidgets.css:28` |
| `settings.checkboxBorder` | `checkbox.border` — `:32`; → `dropdown.border` `#3C3C3C`, but **Dark+ overrides `checkbox.border` to `#6B6B6B`** (`dark_vs.json:5`) | **`#6B6B6B`** | `settingsWidgets.css:29` |
| `settings.textInputBackground` | `input.background` — `:35`; dark `#3C3C3C` (`inputColors.ts:19-21`) | **`#3C3C3C`** | `settingsTree.ts:1696` → inline `background-color` on `.monaco-inputbox` (`inputBox.ts:571-585`) |
| `settings.textInputForeground` | `input.foreground` — `:36`; = `foreground` `#CCCCCC` (`inputColors.ts:23-25`, `baseColors.ts:13-15`) | **`#CCCCCC`** | `settingsTree.ts:1697` → inline `color` |
| `settings.textInputBorder` | `input.border` — `:37`; dark `null` (`inputColors.ts:27-29`) | **transparent** (1 px box still drawn) | `settingsTree.ts:1698`; also the search box border override at `settingsEditor2.ts:720-722` |
| `settings.numberInputBackground` | `input.background` — `:40` | **`#3C3C3C`** | `settingsTree.ts:1911` |
| `settings.numberInputForeground` | `input.foreground` — `:41` | **`#CCCCCC`** | `settingsTree.ts:1912` |
| `settings.numberInputBorder` | `input.border` — `:42` | **transparent** | `settingsTree.ts:1913` |
| `settings.focusedRowBackground` | `transparent(list.hoverBackground, 0.6)`, dark+light; `hcDark`/`hcLight` = `null` — `:44-49`; `list.hoverBackground` dark `#2A2D2E` (`listColors.ts:65-66`) | **`#2A2D2E` @ 60 % α** (`#2A2D2E99` **inferred**) | `settingsEditor2.css:227` |
| `settings.rowHoverBackground` | `transparent(list.hoverBackground, 0.3)`; hc = `null` — `:51-56` | **`#2A2D2E` @ 30 % α** (`#2A2D2E4D` **inferred**) | `settingsEditor2.css:235` |
| `settings.focusedRowBorder` | `focusBorder` — `:58`; dark `#007FD4` (`baseColors.ts:33-35`) | **`#007FD4`** | `settingsEditor2.css:240` (1 px outline around the focused row) |

### 8.1 Non-`settings.*` tokens the editor consumes

| Token | Dark+ value (registration) | Used at |
|---|---|---|
| `foreground` | `#CCCCCC` (`baseColors.ts:13-15`) | `settingsEditor2.css:101`, `:299`, `:429`, `:501` |
| `editor.background` | `#1E1E1E` (`editorColors.ts:19-21`; `dark_vs.json:6`) | `settingsTree.ts:2594-2608` (whole tree), `tocTree.ts:249-261` (whole TOC) |
| `editor.foreground` | `#BBBBBB` (`editorColors.ts:23-25`; Dark+ `#D4D4D4` via `dark_vs.json:7`) | `settingsEditor2.ts:927` (no-results text) |
| `focusBorder` | `#007FD4` (`baseColors.ts:33-35`) | `settingsEditor2.css:579`; `tocTree.ts:250` |
| `badge.background` | `#4D4D4D` (`src/vs/platform/theme/common/colors/miscColors.ts:25-27`) | `settingsEditor2.css:87`, `:439`; `settingsEditor2.ts:759` |
| `badge.foreground` | `#FFFFFF` (`miscColors.ts:29-31`) | `settingsEditor2.css:86`, `:438`; `settingsEditor2.ts:760` |
| `textLink.foreground` | `#3794FF` (`baseColors.ts:52-54`) | `settingsEditor2.css:456`, `:566`, `:685` |
| `textLink.activeForeground` | `#3794FF` (`baseColors.ts:56-58`) | `settingsEditor2.css:588`, `:692` |
| `textPreformat.foreground` | `#D7BA7D` (`baseColors.ts:67-69`) | `settingsEditor2.css:602`, `:677` |
| `textPreformat.background` | `#FFFFFF1A` (`baseColors.ts:71-73`) | `settingsEditor2.css:603`, `:678` |
| `errorForeground` | `#F48771` (`baseColors.ts:21-23`) | `settingsEditor2.css:485` |
| `inputValidation.errorBackground` | `#5A1D1D` (`inputColors.ts:78-80`) | `settingsEditor2.css:507` |
| `inputValidation.errorForeground` | `null` → inherits (`inputColors.ts:82-84`) | `settingsEditor2.css:508` |
| `inputValidation.errorBorder` | `#BE1100` (`inputColors.ts:86-88`) | `settingsEditor2.css:509` |
| `input.placeholderForeground` | `#A6A6A6` (`dark_vs.json:15`; registration `inputColors.ts:47-49`) | `suggestEnabledInput.ts:309` |
| `inputOption.hoverBackground` | `#5a5d5e80` (`inputColors.ts:35-37`) | `toggle.css:22` |
| `list.hoverBackground` | `#2A2D2E` (`listColors.ts:65-66`) | `settingsWidgets.css:116` |
| `list.hoverForeground` | `foreground` (`listColors.ts:69-71`) | `settingsWidgets.css:117` |
| `list.activeSelectionBackground` / `Foreground` | `#04395E` / `#FFFFFF` (`listColors.ts:33-39`) | `settingsWidgets.css:120-121` |
| `list.inactiveSelectionBackground` / `Foreground` | `#37373D` / `foreground` (`listColors.ts:45-51`) | `settingsWidgets.css:124-125` |
| `list.dropBackground` | `#383B3D` (`dark_vs.json:12`; registration `listColors.ts:73-75`) | `settingsWidgets.css:132` |
| `panelTitle.inactiveForeground` | `transparent(#E7E7E7, 0.6)` (`src/vs/workbench/common/theme.ts:503-508`) | `settingsWidgets.css:303` |
| `panelTitle.activeForeground` | `#E7E7E7` (`theme.ts:496-501`) | `settingsWidgets.css:308` |
| `panelTitle.activeBorder` | `#E7E7E7` (`theme.ts:510-515`) | `settingsWidgets.css:309` |
| `button.border` | `contrastBorder` = `null` → transparent (`inputColors.ts:128-130`) | `button.css:16` |
| `toolbar.hoverBackground` | `#5a5d5e50` (`editorColors.ts:350-352`) | `toggle.css:60` |
| `disabledForeground` | `#CCCCCC80` (`baseColors.ts:17-19`) | `actionbar.css:58`, `:65` (disabled action opacity path), `:80` |
| `widget.border` | `#303031` (`dark_vs.json:31`) | `tree.css:84` (tree type-filter only, not used here) |
| `--vscode-contrastActiveBorder` (fallback `transparent`) | dark `null` (`baseColors.ts:41-43`) | `settingsWidgets.css:310` |
| `--monaco-monospace-font` | `Consolas, "Courier New", monospace` on Windows (`src/vs/workbench/browser/media/style.css:32`) | `settingsEditor2.css:600`, `:609`, `:675`; `settingsWidgets.css:91` |
| `--text-link-decoration` | `underline` (`style.css:93`) | `settingsEditor2.css:457`, `:571` |

Only one colour writes a **hard-coded hex** in the settings CSS —
`.monaco-workbench:not(.hc) .settings-editor…` none; the one literal is
`rgba(130, 130, 130, 0.04)` for the object-table zebra rows (`settingsWidgets.css:157`) and
`#ddd` for the light-theme search border (`settingsEditor2.css:38`,
`settingsWidgets.css:353`). The two hard-coded values to carry over verbatim are those.

---

## 9. Implementation notes for a native Win32 port

Fonts: base UI font is 13 px (`.monaco-workbench { font-size: 13px; line-height: 1.4em }`,
`src/vs/workbench/browser/media/style.css:48-50`), family on Windows
`"Segoe WPC", "Segoe UI", sans-serif` (`style.css:18`). Row line-height therefore ≈ 18.2 px.

| Item | Value | Citation |
|---|---|---|
| Editor pane max width | **1200 px**, centred (`margin:auto`) | `settingsEditor2.css:13-14` |
| Header margin-top / padding-top | 11 px / 3 px | `settingsEditor2.css:26-27` |
| Header side padding | 24 px left + 24 px right | `settingsEditor2.css:28-29` |
| Header reserved height | 72 px | `settingsEditor2.ts:2040` |
| Body split-view margin-top | 14 px | `settingsEditor2.css:171-173` |
| TOC width default / min | 200 px / 100 px | `settingsEditor2.ts:116`, `:115` |
| Editor view min width | 500 px | `settingsEditor2.ts:117` |
| Narrow-mode threshold | < 700 px total | `settingsEditor2.ts:118-119` |
| Split separator line | 1 px, `#80808059` | `splitview.css:56-72`; `theme.ts:482-487` |
| Sash grab size | 4 px | `sash.contribution.ts:24-26` |
| Search box height | 26 px (20 content + 2+2 pad + 1+1 border) | `settingsEditor2.ts:565`; `suggestEnabledInput.ts:310-312`; `suggestEnabledInput.css:6-9` |
| Search box metrics | padding 2 px 6 px, radius 2 px, border 1 px | `suggestEnabledInput.css:6-9`; `suggestEnabledInput.ts:310-312` |
| Search font / line height | 13 px / 20 px | `suggestEnabledInput.ts:468-469` |
| Search right strip | `margin-right: 1px`, `height:100%`, flex centre | `settingsEditor2.css:41-49` |
| Action icon button | 16 px glyph, 3 px padding (2.3 px for toggles) ≈ 22 px box | `actionbar.css:41-53`; `settingsEditor2.css:51-60` |
| Count badge | padding 2 px 3 px, radius 2 px, font 11 px, `margin-right 3px` | `countBadge.css:19-24`; `settingsEditor2.css:62-65` |
| Header controls bottom border | 1 px `#80808059`, `margin-top: 10px` | `settingsEditor2.css:74-75`; `settingsEditor2.ts:735` |
| Scope tab label | font 13 px; padding 7 px top / 6.5 px bottom / 8 px sides; bottom border 1 px | `settingsEditor2.css:139-155` |
| **TOC row height** | **22 px** | `tocTree.ts:153-155` |
| TOC entry / count line-height | 22 px | `settingsEditor2.css:307-312`, `:314-319` |
| TOC indent per level | **8 px** | `abstractTree.ts:338`; `listService.ts:1404-1409` |
| TOC twistie | 16 px box, 10 px glyph, 6 px right padding, translateX 3 px | `tree.css:45-55` |
| TOC selection cue | bold + `#E7E7E7`, background stays `#1E1E1E` | `settingsEditor2.css:325-327`; `tocTree.ts:251-254` |
| TOC non-selected | `#CCCCCC` @ 90 % opacity | `settingsEditor2.css:298-301` |
| **Group header row height** | **42 px (fixed)** | `settingsTree.ts:2493-2500` |
| Group header padding | 10 px all, 15 px left | `settingsEditor2.css:716-717` |
| Group header font | 26 px (level 1) / 22 px (level 2) / 18 px (level 3), weight 600 | `settingsEditor2.css:723-731`, `:713` |
| Row content padding | 24 px left + 24 px right (33 px left in narrow mode) | `settingsEditor2.css:374-375`, `:213-215` |
| **Setting row inferred height** | **104 px** (bool **78 px**) | `settingsTree.ts:2502` |
| Setting contents padding | **12 px top, 14 px sides, 18 px bottom** | `settingsEditor2.css:389` |
| Bool / list contents bottom padding | **26 px** | `settingsEditor2.css:617-620` |
| Label / category weight | 600 | `settingsEditor2.css:471` |
| Label right margin | 7 px | `settingsEditor2.css:462` |
| Title bottom padding | 2 px | `settingsEditor2.css:397` |
| Description | `margin-top: -1px`, `#CCCCCC` @ 90 % | `settingsEditor2.css:497-503` |
| Value row margin-top | **9 px** | `settingsEditor2.css:646` |
| **Modified rail** | 2 px wide line, 6 px box, left 5 px, top 15 px, bottom 18 px (23 px for bool/list), `#0C7D9D` | `settingsEditor2.css:405-420`; `settingsEditorColorRegistry.ts:14-19` |
| Row hover toolbar | 22×22 px at `left:-22px; top:8px` | `settingsEditor2.css:251-258` |
| Focused-row background | `#2A2D2E` @ 60 % | `settingsEditor2.css:227`; `settingsEditorColorRegistry.ts:44-49` |
| Hover-row background | `#2A2D2E` @ 30 % | `settingsEditor2.css:235`; `settingsEditorColorRegistry.ts:51-56` |
| Focused-row outline | 1 px `#007FD4` | `settingsEditor2.css:240` |
| **Checkbox** | **18×18 px**, radius 3 px, border 1 px, margin-right 9 px, glyph `codicon check` | `toggle.css:40-50`; `settingsEditor2.css:631-639` |
| Checkbox colours | bg `#3C3C3C`, fg `#F0F0F0`, border `#6B6B6B` (Dark+) | `settingsWidgets.css:26-30`; `dark_vs.json:5` |
| **Text input** | width **420 px**, padding 4 px 6 px, radius 2 px, border 1 px, height ≈ 28 px | `settingsEditor2.css:654-656`; `inputBox.css:11-22`; `inputBox.ts:584` |
| Text input colours | bg `#3C3C3C`, fg `#CCCCCC`, border transparent | `inputColors.ts:19-29` |
| Multiline textarea max height | 150 px | `settingsTree.ts:1702` |
| **Number input** | min width **200 px**, same box as text | `settingsEditor2.css:650-652` |
| **Dropdown** | **height 26 px**, padding 2 px 6 px, width **320 px**, radius 2 px | `settingsEditor2.css:663-672`; `selectBox.css:6-10` |
| Dropdown colours | bg/border `#3C3C3C`, fg `#F0F0F0`, list border `#454545` | `settingsEditorColorRegistry.ts:24-27`; `inputColors.ts:93-107` |
| Dropdown list | option padding-left 3.5 px, detail opacity 0.7, right decorator 10 px, list padding 1 px (+1 px vertical), radius 3 px bottom | `selectBoxCustom.css:6-16`, `:50-102` |
| **List row** | **24 px** height (`line-height`/`min-height`/`max-height` all 24) | `settingsWidgets.css:78-86`, `:138-142` |
| List value / sibling columns | 60 % / 40 %, sibling opacity 0.7 at 0.9 em, padding-right 40 px / 50 px | `settingsWidgets.css:52-57`, `:67-72`, `:94-103` |
| List inline edit inputs | height 24 px, max-width 320 px, margin-right 4 px | `settingsWidgets.css:201-211` |
| List widget padding | 1 px, `margin-bottom: 1px` | `settingsWidgets.css:225-230` |
| List add button | text button `padding: 4px 14px`, `margin-top: 4px` | `settingsWidgets.css:180-194` |
| **Object table** | key column 40 % + 4 px left, value column 60 %, rows 24 px, `padding-right: 4px`, zebra `rgba(130,130,130,0.04)` | `settingsWidgets.css:43-50`, `:74-76`, `:138-158` |
| Object row select | width 320 px, height 24 px | `settingsWidgets.css:232-243` |
| Validation popup | absolute, `padding: 5px`, `margin-top: -1px`, z-index 1; 420 px (text) / 200 px (number) wide | `settingsEditor2.css:512-531` |
| Validation colours | bg `#5A1D1D`, border `#BE1100`, fg inherits | `inputColors.ts:78-88` |
| Text button | padding 4 px, radius 2 px, `line-height: 18px`; disabled opacity 0.4 | `button.css:6-18`, `:28-32` |
| Inline `code` in descriptions | 11 px, `padding: 1px 3px`, radius 4 px, `#D7BA7D` on `#FFFFFF1A` | `settingsEditor2.css:597-606` |
| Search debounce | 200 ms | `settingsEditor2.ts:111` |
| Setting-write debounce | 200 ms (bool/enum/list/object) / 1000 ms (text & number) | `settingsEditor2.ts:112-113`, `:151-164` |
| `settings.json` indent (fresh file) | 4 spaces, CRLF on Windows — **inferred** | `jsonFormatter.ts:88-89`; `configurationEditing.ts:258-262` |
| `settings.json` key order | append at end, never sorted | `jsonEdit.ts:73`; `configurationEditing.ts:246` |

Icons to rasterise: codicon `clear-all` (16 px), `filter` (16 px), `sparkle` (16 px), `gear` (16 px
for the row toolbar), `check` (18 px checkbox glyph), `chevron-down`/`tree-item-expanded` (10 px TOC
twistie, rotated −90° when collapsed), `error` (deprecation), `shield` (workspace-trust indicator),
`briefcase` (policy indicator), `bracket` (language block label). Sources:
`preferencesIcons.ts:9-14`; `tocTree.ts` twistie via `abstractTree.ts`;
`settingsEditor2.css:641-643` (checkbox glyph); `settingsTree.ts:1001`; `settingsIndicators.ts:144`,
`:374`; `settingsTreeModels.ts:724`.

---

## 10. Uncertainties / things I could not confirm

1. `72` px in `settingsEditor2.ts:2040` is a hard-coded header height that does not equal the sum of
   the header's own sub-metrics. I report both; do not "fix" it to match the sum without checking a
   real VS Code window.
2. The exact rendered height of the group-title rows cannot be derived from the CSS alone because
   groups are pinned to the 42 px estimate (`settingsTree.ts:2493-2500`) while the label declares
   `height: 100%` + `padding: 10px` + a 26 px font. The label overflows and is clipped
   (`settingsEditor2.css:720`); the visually-available text band is ≈22 px (**inferred**).
3. `settings.settingsHeaderHoverForeground`, `settings.headerBorder` and `settings.sashBorder` are
   colour *transforms* / aliases rather than literals; the alpha-composited hexes in §8 marked
   **inferred** were computed as `alpha × factor` per `src/vs/base/common/color.ts`
   (`transparent(factor)`).
4. Dark+ values for the `settings.*` tokens are the registrations' `dark` entries plus the
   `dark_vs.json` overrides; `dark_plus.json` itself only sets `settings.*` for **Dark Modern**
   (`extensions/theme-defaults/themes/dark_modern.json:78-81`), which is a different theme.
5. `getElementsByClassName`-style "sort by category" does not exist in the Settings editor; see
   §2.2. If the implementer was told there is a sort toggle, it is the Keybindings editor's
   "Sort by Precedence" (`preferences.contribution.ts:1105-1113`).
6. `%APPDATA%\Code\User\settings.json` is the conventional Windows path; the checkout only proves
   `<userDataPath>/User/settings.json` and does not itself contain the `userDataDir` default
   (`environmentService.ts:53`).
