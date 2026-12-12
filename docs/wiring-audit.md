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

## 3. Closed: the 13 decorative font/geometry tokens are gone

The last class of unread token was a set of **sizes for surfaces that borrow a shared
DirectWrite format**, so the token was decorative while the geometry came from
`g_fmtUiSmall` (`uiFontSizePx - 1` = 12) or `g_fmtUiTiny` (`- 2` = 11). They were
deleted with option 1 from the previous revision of this file: the numbers already
matched, so removing the token changes nothing on screen (`--ui-check` diff: 0) and
the code stops implying a knob.

| Removed token | Was | What actually draws that surface |
|---|---|---|
| `breadcrumbsFontSize` | 12 | `g_fmtUiSmall` (12) |
| `breadcrumbsEditorTypeFontSize` | 11 | `g_fmtUiTiny` (11) |
| `countBadgeFontSize` | 11 | `g_fmtUiTiny` (11) |
| `countBadgePaddingY` | 3 | the badge is `countBadgeMinSize` tall |
| `listDescriptionFontSize` | 12 | `g_fmtUiDescription` (13 × 0.9 = 11.7) |
| `listTwistyGlyphSize` | 10 | codicon drawn at `listTwistySize` |
| `graphBadgeFontSize` | 12 | `g_fmtUiSmall` (12) |
| `chatInputFontSize` | 13 | the chat panel's own `uiFont_` (13) |
| `chatAttachmentFontSize` | 11 | `smallFont_` |
| `chatActionIconSize` | 16 | literal 16 in the composer |
| `terminalFindInputHeight` | 25 | the panel's find `EDIT` height |
| `searchInputPaddingY` | 3 | the view's input rows |
| `searchActionBarPadLeft` | 5 | the row action bar's left inset |

**If one of these ever needs to differ from the shared format**, the correct change is
option 2: give that surface its own `IDWriteTextFormat` in `rebuildTextFormats()` and
prove neutrality with `--sidebar-check` / `--ui-check` before and after. Do not
re-introduce the token without a reader — that is exactly what this audit removed.

After this, the only "unread" matches left are `bold`, `italic`, `underline`, which are
fields of `TokenStyle` (read through `theme.tokens[i]`, so the scan cannot see them).


### 3b. Statistics artefacts (3)

`bold`, `italic`, `underline` are fields of `TokenStyle` (a struct inside
`Theme`), not theme metrics; the scan cannot see them being read as
`theme.tokens[i].bold`. Nothing to do.

### 3b. Features that are not built — tokens deleted

These described VS Code mechanisms NightCode does not implement. Rather than leave
them loading forever, the field, the loader line and the JSON row were removed; the
values are recorded here so a future feature can restore them from this list.

| Token | Value | What it belongs to |
|---|---|---|
| `toastMaxVisible` | 3 | `notificationsToasts.ts MAX_NOTIFICATIONS` — a stack of up to 3 toasts. NightCode shows one action-less toast (`src/infobar.cpp`) |
| `toastActionFontSize` / `toastActionPaddingX` / `toastActionPaddingY` | 12 / 10 / 4 | notification action buttons; the toast has none |
| `toastSourceFontSize` | 12 | `.notification-list-item-source`; the toast has no source line |
| `tabMaxWidth` | 160 | `tabSizing: 'fixed'`; NightCode implements only `'fit'` (`tabFitWidth` 120) |
| `tabHeightCompact` | 22 | `EDITOR_TAB_HEIGHT.compact`; no compact density |
| `graphHeaderActionSize` / `graphHeaderActionGap` | 20 / 4 | SCM Graph header action buttons; the graph header paints no buttons |
| `graphFocusOutlineWidth` | 1 | list focus outline; the graph rows take no keyboard focus |

Anything in this table is a feature request, not a wiring bug: the UI that would read
it does not exist yet.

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
