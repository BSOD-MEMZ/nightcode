# Wiring audit: code that shipped without a caller

Written 2026-12-12. Twelve commits audited the tree for the class of bug the user
reported ("代码写了没接上") — a model, token, string or painter that exists, loads and
does nothing. This file records what was fixed, and the small remainder that is
deliberately open, so the next session does not have to rediscover it.

The audit was driven by: `-Wall -Wextra` over every translation unit (unused
symbols), a byte-level comparison of `themes/tokens.json` against `Theme`'s compiled
defaults, a scan of `Str` enum entries that no `.cpp` references, and a scan of
`Theme` fields that no painter reads.

## 1. Fixed: features that were modelled but never shown

| What | Symptom | Fix |
|---|---|---|
| Status-bar context gauge | The fill arc was stroked with the **track's** brush, so the ring read as a flat grey circle and progress never appeared; the label showed token counts instead of DSH's percentage | second colour, round caps, `ContextState::gaugeLabel()` (`12%`) |
| Context breakdown card | `detailLabel()`, `contextBreakdown()` and the i18n row `"%d% of context used"` had **no consumer** | hovering the ring shows DSH's panel (percent, `~24.0k / 200k`, system prompt / tool definitions / messages). `contextBreakdown()` is now the single place the composition is computed, called by `publishContext()` |
| `themes/tokens.json` | `loadTokensFromFile()` had **no caller**: the 237 metrics lived only in C++ defaults, so the file's documentation was false | `loadTheme()` loads it. Three drifted values were pinned to the shipped numbers first so switching the loader on was provably neutral |
| Command palette geometry | width / top / header padding / input height / row cap were `constexpr` copies of `quickInput*` tokens | read through `Theme`; proved live by editing the copies |
| Panel menu label | `RestorePanel` ("还原面板大小") was unused: the entry always said "Maximize" | `menuEntryLabel()` picks the id from the panel state, for both the popup and the palette |
| SCM commit box + search EDITs | `scmApplyThemeToEdit()` existed with **no call site**; neither surface re-fonted on DPI/theme change | `reapplyChildEditFonts()` from `WM_DPICHANGED` and `applyThemeEverywhere()` |
| Editor hover | the "drop a stale answer" comment had no code: `g_hoverPending` was written 4× and never read | the caret-anchored request compares `SCI_GETCURRENTPOS` on the answer (the mouse dwell is exempt, it anchors on the pointer) |
| Welcome page | `WelcomeStart` unused; both headings were string literals, so a Chinese UI said "Start" / "Recent" | both go through `T()`; `WelcomeRecent` added |
| Minimap | `minimapCharWidth` (BASE_CHAR_WIDTH) was a literal `scale` | multiplied in, matching `MINIMAP_CHAR_WIDTH` |

## 2. Removed: superseded code and tokens that cannot be applied

**Functions (≈200 lines, all replaced by live implementations):** `populateTree` +
its never-read `g_treeEntries`, `drawIcon` (hand-drawn Direct2D glyphs; codicon/Seti
assets replaced it), `welcomeRowRects` (a stale copy — the live paint and hit test
both add the h2 line), `scmRowRect`, `scmBodyHeight`, `scmSelectedPaths`,
`tabIconName`, `ensureLsp`, `clearOccurrenceHighlight`, `showEditorContextMenuAtCursor`,
plus the unused helpers `samePath`, `shellQuote`, `kContextSoftLimit`,
`closeSection`, `toColor`, `jsonLongValue`, `widenUtf8`, `blendOver` ×2,
`kEditId`, `fromUtf8Wide`, `toUtf8`, `widenToUtf8`, `kMenuSplitTerminal` and the
unused constants in `main.cpp` / `settingseditor.cpp`.

**Globals nothing read:** `g_largeDocument`, `g_pendingDiskCheck`,
`g_searchTruncated`, `g_searchTreeTop`, `g_searchReplaceAllHiddenForHover`,
`g_scmCheck`, `g_hoverScmAction(Row)`, `g_linkedValid`, `g_fmtTitle` (also the one
unreleased DirectWrite format), `g_hoverPending`.

**Tokens, removed because the mechanism they describe does not exist here:**
`chatInputHeight`, `chatPadding` (legacy fallbacks for a composer that sizes itself);
`dialogMessageLineHeight`, `dialogDetailLineHeight` (CSS `line-height`; the dialog
measures `DrawTextW(DT_CALCRECT)` and has `dialogMessageMinHeight`);
`dialogButtonInset` (`margin-left` on a right-aligned row cannot move the buttons);
`minimapGutterDecoration` (the minimap draws no decorations); `menuBarTitleReserve`
(the product title is measured from its text); `radius` (every surface now names its
own `*Radius`); `lineHeightRatio` (see below).

## 3. Open: 26 tokens still have no reader

These fall into three groups. The count is what
`grep -o 'g_theme\.\(field\)' src/*.cpp` finds zero of.

### 3a. Font sizes for surfaces that borrow a shared format (14)

`breadcrumbsFontSize` 12, `breadcrumbsEditorTypeFontSize` 11, `countBadgeFontSize` 11,
`listDescriptionFontSize` 12, `listTwistyGlyphSize` 10, `graphBadgeFontSize` 12,
`chatInputFontSize` 13, `chatActionIconSize` 16, `chatAttachmentFontSize` 11,
`toastSourceFontSize` 12, `toastActionFontSize` 12, `terminalFindInputHeight` 25,
`searchInputPaddingY` 3, `searchActionBarPadLeft` 5, `countBadgePaddingY` 3.

Cause: those surfaces draw through the shared `g_fmtUiSmall` (12 px) / `g_fmtUiTiny`
(11 px) formats, whose sizes are computed as `uiFontSizePx - 1` and `- 2`, so the
tokens are decorative. **Wiring them needs a per-surface `IDWriteTextFormat`** (a new
`g_fmtBreadcrumb`, `g_fmtCountBadge`, …) rebuilt in `rebuildTextFormats()`, then a
`--sidebar-check` / `--ui-check` box comparison to prove nothing moved. This is
mechanical but touches every list painter, so it is left as one deliberate change
rather than a half-done one.

### 3b. Features that are not built (7)

- `toastMaxVisible` 3, `toastActionPaddingX/Y` 10/4 — VS Code stacks up to three
  notifications with action buttons; NightCode shows one action-less toast
  (`src/infobar.cpp`). Either implement the stack or delete the four tokens.
- `tabMaxWidth` 160, `tabHeightCompact` 22 — the `fixed` tab-sizing mode and the
  compact density. NightCode implements only `tabSizing: 'fit'` (AGENTS.md documents
  that choice); these describe modes that do not exist. Delete or implement.
- `graphHeaderActionSize` 20, `graphHeaderActionGap` 4, `graphFocusOutlineWidth` 1 —
  the SCM Graph's header action buttons and keyboard focus outline are not painted.

### 3c. Statistics artefacts (3)

`bold`, `italic`, `underline` are fields of `TokenStyle` (a struct inside
`Theme`), not theme metrics; the scan cannot see them being read as
`theme.tokens[i].bold`. Nothing to do.

## 4. Deliberately not wired

- **`lineHeightRatio` (removed).** `SCI_SETEXTRAASCENT/DESCENT` has no effect in this
  Scintilla build and can blank the view (AGENTS.md), so the ratio cannot be applied.
  The min/max would be a fake knob, so the field and its loader branch were deleted;
  `paintWelcome` still uses its own 1.35 literal for the heading line box.
- **Rounded corners via the shared `radius`.** Each surface has its own
  `*Radius` token (`dialogRadius`, `countBadgeRadius`, `chatBubbleRadius`, …); a
  single control radius was never the real rule.

## 5. How to verify anything in this file

```
.\build.ps1
.\tests\run.ps1                      # ALL TESTS PASSED
build\NightCode.exe --ui-check       # contextGauge / contextCard / panelLabel / quickInput
build\NightCode.exe --ui-check       # diff against build\ui-check-before.txt (baseline)
```

`build\ui-check-before.txt` was captured before the token work; a neutral change must
leave it byte-identical apart from the lines the change adds. Token edits are proved
live by editing the copy under `build\themes\` (the app reads the file beside the
exe) and re-running `--ui-check`.
