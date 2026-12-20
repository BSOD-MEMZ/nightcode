# VS Code 1.104.0 — Extensions view, extraction report

Every geometry value the Extensions view uses, with the `file:line` it came from.
The values live in `themes/tokens.json` as `extensions*`, `activityBarBadge*` and
`progressBarHeight` metrics; this page is the evidence behind them, in the same
shape as `ref-1.148-search.md` and `ref-1.148-scm.md`.

Tag: **1.104.0**. Paths are relative to `src/vs/workbench/`. The CSS and source
files are mirrored under `build/vscode-1.104-research/extensions-browser/` for
working sessions (build output, not checked in).

## Path corrections

Three paths that a guess would produce do not exist at this tag:

| Guessed | Real |
|---|---|
| `contrib/extensions/browser/media/extensions.css` | **`contrib/extensions/browser/media/extension.css`** (singular) |
| `browser/parts/views/media/paneview.css` | **`browser/parts/views/media/paneviewlet.css`** |
| `contrib/extensions/common/extensions.ts` for manifest schemas | that file is the *view* service; the manifest schema is in `services/themes/common/colorThemeSchema.ts` and `editor/common/languages/languageService.ts` |

## Structure, top to bottom

```
composite part title                        (35 px in NightCode's classic chrome)
  refresh title action                      ViewContainerTitle, navigation order 2
.extensions-viewlet
  .header                     41 px        extensionsViewlet.css:26
    padding                   5 12 6 20    extensionsViewlet.css:28
    .extensions-search-container
      <search input>          28 px        extensionsViewlet.css:37
      .extensions-search-actions-container  (absolute, right: 0)
        Clear Extensions Search Results    24 px, navigation order 1
        Filter Extensions...               24 px, navigation order 2
    .notification-container   hidden       extensionsViewlet.css:55
  .extensions                 calc(100% - 41px)   extensionsViewlet.css:94
    <one ViewPane per section>
      .pane-header            22 px        paneviewlet.css + NightCode's classic pane header
        twisty, uppercase title, CountBadge at the right edge
        extensionsViewlet.css:103-105 count-badge-wrapper margin-right: 12
      .extensions-list
        .monaco-list-row      72 px        extensionsList.ts:29,45
          .extension-list-item
            padding-left      16 px        extension.css:18
            .icon-container   42 + 14 gap  extensionsWidgets.css:6-17
            .details
              .header-container 19 px      extension.css:58
                .header > .name (bold)
              .description               color: descriptionForeground  extension.css:151-155
              .footer         24 px        extension.css:166-173
                .publisher-container publisher-name (90 %, 600)
                ActionBar: Install (not installed) or Manage gear (installed)
```

VS Code's real extension view is a container of several views (Installed,
Popular, Recommended, Enabled, Disabled, Marketplace search, Available Updates,
Workspace Recommendations, Builtin, ...). NightCode's data-only market can
truthfully populate two of them, so the body is:

1. **Installed** — local extensions, with the count badge and a gear menu for
   Enable / Disable / Uninstall.
2. **Marketplace** — entries from `index.json` that are not installed, with an
   Install button.

A query filters both panes. A local query (`@installed`, `@enabled`,
`@disabled`) shows one pane, mirroring VS Code's dedicated local views.

## Numbers

| What | Value | Source |
|---|---|---|
| Viewlet header height | 41 | `extensionsViewlet.css:26` |
| Header padding (T R B L) | 5 12 6 20 | `extensionsViewlet.css:28` |
| Search box height | 28 | `extensionsViewlet.css:37` |
| Search box padding | 4 | `extensionsViewlet.css:40` |
| Search box width reserve | 90 (`width - 34 - 8 - 24 * 2`) | `extensionsViewlet.ts:724` |
| Search actions | 2 × 24 px | `extensionsViewlet.css:47-52`, `extensionsViewlet.ts:724` |
| **Row height** | **72** | `extensionsList.ts:29` `EXTENSION_LIST_ELEMENT_HEIGHT = 72` |
| Row left padding | 16 | `extension.css:18` |
| Icon box | 42 × 42 | `extensionsWidgets.css:7-9` |
| Icon right gap | 14 | `extensionsWidgets.css:10` |
| Text column start | 16 + 42 + 14 = **72** | derived |
| `.header-container` height | 19 | `extension.css:58` |
| Header / description right padding | 11 | `extension.css:59,151` |
| Description line | 16 (inferred) | `extension.css:152` sets `line-height: normal` |
| `.footer` height | 24 | `extension.css:170` |
| `.footer` right padding | 7 | `extension.css:169` |
| Action gap before footer label | 6 | `extension.css:248-251` |
| Install height | 18 (inferred) | `extensionActions.css:28-32` line-height 14 + 2 px inset |
| Install horizontal padding | 5 | `extensionActions.css:13-16` |
| Install radius | 2 | `extension.css:271-273` |
| Count badge | 18 min, padding 5, radius 11 | `countBadge.css:7-12` |
| Count badge right margin | 12 | `extensionsViewlet.css:104` |
| Message height | 26 | `extensionsViewlet.css:128-140` (5 + 16 + 5) |
| Message left/right padding | 20 / 9 | `extensionsViewlet.css:128-140` |
| Message icon gap | 5 | `extensionsViewlet.css:134-136` |
| Narrow class | width ≤ 250 | `extensionsViewlet.ts:721` |
| Narrow icon / gap / top | 24 / 8 / 10 | `extensionsViewlet.css:161-174` |
| Mini class | width ≤ 200 | `extensionsViewlet.ts:722` |
| Optimal width | 400 | `extensionsViewlet.ts:733` |

## Fonts and colours

| Element | Rule | Source |
|---|---|---|
| Section title | 11 px semibold, uppercase; `sideBarTitle.foreground` | `paneviewlet.css` / NightCode pane header |
| Name | `font-weight: bold` (size inherited) | `extension.css:73-79` |
| Publisher | `font-size: 90%; font-weight: 600; color: descriptionForeground` | `extension.css:185-189` |
| Description | `color: descriptionForeground`, one line | `extension.css:151-155` |
| Selected row | selection foreground; description becomes `unset` | `extension.css:157-159` |
| Disabled row | all text `disabledForeground`; icon at 0.5 opacity | `extension.css:226-236`, `extensionsViewlet.css:187-192` |
| Install button | `extensionButton.*`, whose 1.104 defaults equal `button.background` / `foreground` / `hoverBackground` | `extensionActions.css:44-62`, `extensionsActions.ts:3173-3215` |
| Error text | `editorError.foreground` | theme registry |
| Warning note | `editorWarning.foreground` | theme registry |
| Message icons | error / warning / info codicons in their editor colours | `extensionsViewlet.css:194-204` |
| Manage gear | `Codicon.gear` (0xEAF8), action label padding | `extensionsIcons.ts:8`, `codiconsLibrary.ts` |

This view does **not** override `list.hoverBackground` or the selection colours —
it only overrides `listBackground` (= `sideBar.background`) and the sticky-scroll
colours (`viewPane.ts:837-842`). Hover/selection therefore come from the workbench
list defaults, which is what NightCode's existing `list.hoverBackground` /
`list.activeSelectionBackground` tokens already are.

## Generic icon, buttons and loading

| What | Value | Source |
|---|---|---|
| Generic row icon | `Codicon.extensionsLarge`, codepoint **0xEC48** | `extensionsIcons.ts:10` (`extension-default-icon`) |
| Icon box | 42 × 42, 14 px right gap | `extensionsWidgets.css:7-10` |
| Disabled icon | opacity 0.5 | `extensionsViewlet.css:187-192` |
| Installed-row action | Manage gear, 22 × 22 action box | `extensionsActions.ts:1336-1415`, `extension.css:239-251` |
| Manage menu | Enable or Disable, separator, Uninstall | `extensionsActions.ts:1359-1410` |
| Install label | `Install`; while its own install runs, `Installing...` | `extensionsActions.ts:428-496` |
| Loading bar container | 2 px tall, full width, `overflow: hidden` | `progressbar.css:6-14` |
| Loading bar bit | 2 % wide, 2 px, `#0E70C0` fallback | `progressbar.css:31-49`, `progressbar.ts:79` |
| Sweep | 4 s linear; 0 % `scaleX(1)` → 50 % `translateX(2500%) scaleX(3)` → 100 % `translateX(4900%) scaleX(1)` | `progressbar.css:31-49` |
| Activity progress badge | 13 × 13 at top 17 / right 0, 11 px progress glyph, after 300 ms | `progressService.ts:468-491`, `paneCompositePart.css:238-265` |

The bar sits in the 2 px reserved at the sidebar bottom (`paintExtensionProgressBar`);
the activity-bar badge is the second, view-independent signal added in the rewrite
(`paintActivityProgressBadge`). Both are driven by `setExtensionBusy()`; a 40 ms
timer only triggers repaints and the timer id is **56**, never the session-check id
50 (sharing 50 ran `sessionCheckProbe()` on the first Extensions click and closed
the window).

## Query and filter behaviour

The search field accepts text plus VS Code-shaped tokens:

| Token | Effect |
|---|---|
| `@installed` | Installed pane only, all installed extensions |
| `@enabled` | Installed pane only, enabled extensions |
| `@disabled` | Installed pane only, disabled extensions |
| `@category:themes` | Contribution has a theme |
| `@category:languages` | Contribution has a language |
| `@category:skills` | Contribution has a skill |
| `@id:publisher.name` | Exact extension identity |
| `@sort:name` | Sort each pane by display name |

The Filter Extensions... action opens the same tokens as menu entries
(Installed, Enabled, Disabled, Themes, Programming Languages, Skills). The
Clear Extensions Search Results action clears the field and returns to both
panes. Unlike the old flat list, the panes and their headers survive a query;
the Marketplace pane never repeats an installed extension.

## Deviations in NightCode

- **Two panes, not the full set.** There is no remote/web extension host, built-in
  extension list, recommendations service or update check in this client, so the
  Panes that VS Code synthesises from those services are absent. A query that
  matches no installed extension shows only the Marketplace pane; a local query
  shows one local pane.
- **Marketplace rows exclude installed identities.** VS Code's gallery list can
  show an installed extension with a Manage button. NightCode shows it once, in
  Installed, and never duplicates it under Marketplace.
- **No extension image or icon contributions.** v1 extensions are data (theme
  JSON, language row, skill Markdown), so every row draws VS Code's own generic
  `extensionsLarge` glyph. The 42 px box is still the real one from
  `extensionsWidgets.css`.
- **Single Install button, no split/version dropdown.** The index has exactly one
  version per entry; there is no "Install Another Version" or pre-release path.
- **No extension details editor, ratings, install counts, verified-publisher
  badge or hover card.** The row shows name, description (or refusal reason),
  publisher/note and its action. The Marketplace index has no statistics.
- **Publisher comes from `author`, then the identity prefix.** There is no
  publisher display-name or verification service. The footer still uses the real
  `.publisher-name` rule (90 %, 600, descriptionForeground).
- **Search prompt is painted by the shell while the field is empty and unfocused.**
  Drawing it over a live EDIT produced two copies two pixels apart; the field is
  shown and focused on click and hidden again when empty and blurred.
- **A disabled/uninstalled extension asks for a reload via an info toast.** The
  row does not grow VS Code's separate "Reload Required" action label.
- **System pre-release/update status is not modelled.** Only installed,
  enabled/disabled and a manifest error/note are row state.
- **No built-in search synonyms beyond the tokens in the table.** Unknown
  `@...` text stays in the free-text query instead of silently disappearing.

## Verification

`NightCode.exe --ext-check` writes `build\ext-check.txt`:

- what is installed, what each manifest contributed, what was refused and why;
- the language registry contents and the skill prompt size;
- the latest painted layout: search box, filter/clear boxes, list top, every
  row's kind/height/y/severity and every action box;
- `progressTimer=56 alive=1`, proving a real `WM_TIMER` round does not close the
  window.

`tests/extensions_test.cpp` pins the pure model: query parsing, local panes,
category filters, duplicate suppression, marketplace error/loading rows, disabled
rows, UTF-8 names, installation/disable/removal on disk.
