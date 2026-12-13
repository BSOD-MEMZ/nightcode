# VS Code 1.104.0 — Extensions view, extraction report

Every geometry value the Extensions view uses, with the `file:line` it came from.
The values live in `themes/tokens.json` as `extensions*` metrics; this page is the
evidence behind them, in the same shape as `ref-1.148-search.md` and
`ref-1.148-scm.md`.

Tag: **1.104.0**. Paths are relative to `src/vs/workbench/`.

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
.extensions-viewlet
  .header                     41 px        extensionsViewlet.css:26
    .extensions-search-container
      <search input>          28 px        extensionsViewlet.css:37
      .extensions-search-actions-container (absolute, right:0, 2 x 24 px actions)
    .notification-container   hidden        extensionsViewlet.css:55
  .extensions                 calc(100% - 41px)   extensionsViewlet.css:94
    <one ViewPane per section: "Installed", then the market>
      .pane-header            22 px        paneviewlet.css (NightCode's paneHeaderHeight)
        twisty + .title + count badge + actions
      .extensions-list
        .monaco-list-row      72 px        extensionsList.ts:29,45
          .extension-list-item
            .icon-container  42x42 + 14 px gap   extensionsWidgets.css:6-17
            .details
              .header-container 19 px        extension.css:58
              .description      color: descriptionForeground  extension.css:151-155
              .footer           24 px        extension.css:166-173
                .publisher-name 90%, 600     extension.css:185-189
                ActionBar (Install / Update / Manage)
```

## Numbers

| What | Value | Source |
|---|---|---|
| Viewlet header height | 41 | `extensionsViewlet.css:26` |
| Header padding (T R B L) | 5 12 6 20 | `extensionsViewlet.css:28` |
| Search box height | 28 | `extensionsViewlet.css:37` |
| Search box padding | 4 | `extensionsViewlet.css:40` |
| Search box border | 1 px transparent | `extensionsViewlet.css:41` |
| Search actions reserved | 24 x 2 | `extensionsViewlet.ts:724` (`width - 34 - 8 - (24 * 2)`) |
| **Row height** | **72** | `extensionsList.ts:29` `EXTENSION_LIST_ELEMENT_HEIGHT = 72` |
| Row left padding | 16 | `extension.css:18` |
| Icon box | 42 x 42 | `extensionsWidgets.css:7-9` |
| Icon right gap | 14 | `extensionsWidgets.css:10` |
| → text column starts at | 16 + 42 + 14 = **72** | derived |
| `.header-container` height | 19 | `extension.css:58` |
| Header / description right padding | 11 | `extension.css:59`, `:151` |
| `.footer` height | 24 | `extension.css:170` |
| `.footer` right padding | 7 | `extension.css:169` |
| Count badge right margin | 12 | `extensionsViewlet.css:104` |
| Narrow class | width ≤ 250 | `extensionsViewlet.ts:721` |
| Mini class | width ≤ 200 | `extensionsViewlet.ts:722` |
| Narrow icon | 24 px, 8 px gap | `extensionsViewlet.css:166-174` |
| Optimal width | 400 | `extensionsViewlet.ts:733` |

`extensionsDescriptionLineHeight` (16 px) is the one **inferred** value: the CSS
sets only `line-height: normal` (`extension.css:152`), so 16 px is ~1.2 × the 13 px
UI font. Everything else above is quoted.

## Fonts and colours

| Element | Rule | Source |
|---|---|---|
| Name | `font-weight: bold` (size inherited) | `extension.css:73-79` |
| Publisher | `font-size: 90%; font-weight: 600; color: descriptionForeground` | `extension.css:185-189` |
| Description | `color: descriptionForeground`, `line-height: normal` | `extension.css:151-155` |
| Selected row | description colour becomes `unset` (the selection foreground) | `extension.css:157-159` |
| Disabled row | `.disabled` → `disabledForeground`; icon at `opacity: .5` | `extension.css:226-232`, `extensionsViewlet.css:187-192` |
| Install button | `extensionButton.prominentBackground` / `prominentForeground` | `extensionActions.css:44-62` |
| Message row | `.message-container { padding: 5px 9px 5px 20px }` | `extensionsViewlet.css:128-140` |

This view does **not** override `list.hoverBackground` or the selection colours —
it only overrides `listBackground` (= `sideBar.background`) and the sticky-scroll
colours (`viewPane.ts:837-842`). Hover/selection therefore come from the workbench
list defaults, which is what NightCode's existing `list.hoverBackground` /
`list.activeSelectionBackground` tokens already are.

## Generic icon and indeterminate loading bar

Two pieces of chrome the view needs that are not in `extension.css`:

| What | Value | Source |
|---|---|---|
| Generic row icon (extension without an image) | `Codicon.extensionsLarge`, codepoint **0xEC48** | `services/extensionManagement/common/extensionsIcons.ts:10` (`registerIcon('extension-default-icon', Codicon.extensionsLarge, …)`) |
| Icon box | 42 x 42, 14 px right gap | `extensionsWidgets.css:7-10` |
| Icon colour | inherits the row foreground (`currentColor`); disabled row at `opacity: .5` | `extensionsViewlet.css:187-192` |
| Loading bar container | 2 px tall, full width, `overflow: hidden` | `base/browser/ui/progressbar/progressbar.css:2-6` |
| Loading bar bit | 2 % wide, 2 px | `progressbar.css:8-13` |
| Bit colour | `#0E70C0` (the no-theme fallback) | `progressbar.ts:79` (`options?.progressBarBackground \|\| '#0E70C0'`) |
| Sweep | 4 s linear infinite; keyframes `0% {translateX(0) scaleX(1)}` → `50% {translateX(2500%) scaleX(3)}` → `100% {translateX(4900%) scaleX(1)}` | `progressbar.css:31-49` |

The `translateX` percentages are relative to the **bit's own width** (2 % of the
container) and `scaleX` scales about the bit's centre, so the bit's centre runs from
1 % to 99 % of the container and the bit never leaves it — which is why the keyframes
end at 4900 % rather than 5000 %. NightCode reproduces this in
`paintExtensionProgressBar`: the phase comes from `GetTickCount64()`, a 40 ms timer
only triggers repaints, and the bar sits in the 2 px reserved at the sidebar bottom
(`l.sidebar.bottom - 2`), drawn after the list clip so it is not cut off. It shows
while the market index is being fetched or an extension is being installed
(`setExtensionBusy`). VS Code shows the same bar for `ProgressLocation.Extensions`
via `withPaneCompositeProgress` (`progressService.ts`); it also puts a clock badge on
the activity-bar icon after a 300 ms delay, which NightCode does not (the bar is the
part the user asked for).

## Deviations in NightCode

- **Generic row icon, not a placeholder.** v1 extensions (themes / languages /
  skills) carry no image, so each row draws VS Code's own fallback for an icon-less
  extension — `Codicon.extensionsLarge` (0xEC48) — rasterised at 42 px. This is the
  same glyph VS Code shows, not an invented one. An extension that ships an icon
  would replace it; the 42 px box and 14 px gap are VS Code's either way.
- **The count badge sits in the pane header**, next to the title, rather than in
  VS Code's separate `.extension-view-header` element inside the body. The CSS
  rule it follows (`margin-right: 12px`, `extensionsViewlet.css:104`) is the same.
- **Two sections instead of VS Code's five**: "Installed" and the market. The
  search-result views (`@installed`, `@enabled`, `@disabled`, …) are not
  implemented, and a query collapses the sections into one flat list.
- **The search prompt is painted by the shell, not by the EDIT.** The Search view
  draws its placeholder over a subclassed `EDIT` (`paintEditCue`). Doing that on
  this field rendered the string twice, two pixels apart, so the Extensions field
  hides its `EDIT` while it is empty and unfocused and the shell draws the prompt
  with Direct2D in `inputPlaceholderForeground`. Clicking the box shows and
  focuses the real control; `EN_KILLFOCUS` hides it again when it is empty.
  The geometry (`padding: 4px`, 28 px tall, 1 px border) is unchanged.
- **No split Install button.** VS Code's split button (install + "install another
  version") is a plain `Install` label here; the radii and paddings in
  `extension.css:253-281` are still the ones the painter uses for the single form.
- **The footer shows the version**, not the publisher name: with no publisher
  profile there is nothing to show, and the version is what the row can prove.
