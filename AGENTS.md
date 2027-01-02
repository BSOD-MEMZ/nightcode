# AGENTS.md

Guidance for coding agents working in this repository. **Read this whole file before
changing anything.** It is written from failures, not from intentions.

## What this project is

NightCode is a **Windows-native code editor** written in C++20 against the raw Win32 API.
It targets a VS Code-like editing experience at Notepad4-class memory use, because the
primary development machine has 4 GB of RAM.

Hard constraints — do not violate these without asking:

1. **No Electron, no Chromium, no WebView2.** Not even for one panel.
2. **No Qt.** It has been explicitly rejected.
3. **No .NET in-process.** A helper process is acceptable if it is optional and off by default.
4. **Idle working set must stay in the 50–90 MB range.** Above 100 MB idle is a bug.
5. **No GPL code.** Notepad++ is GPL-3.0: read it for behaviour, never copy from it.
6. **Visual fidelity to VS Code 1.104.0** as the baseline, with explicitly sourced 1.148.0
   values for the chat/welcome/Markdown surfaces the user asked to modernise. "以后你写的
   东西都必须完完全全 1:1 和 vscode 对齐，不能自己编" — no invented icons, no invented
   metrics, no invented layout. The user notices immediately.
7. **Every performance change must be benchmarked before and after** on the same corpus
   and flags (build the pre-change file via `git show <rev>:src/<file>.cpp`, run both
   with the same `-O2` harness, keep the numbers in the commit message). A change that
   is not measurably faster, or that regresses another query, does not ship. The first
   "two memchr" case-insensitive literal scan was 4x slower on common first bytes
   ("style") than the old fold-table loop; only the SSE2 one-pass scan fixed it.
8. **Touch changes must be exercised with real injected touch input**
   (`InitializeTouchInjection` + `InjectTouchInput`), not only with synthetic
   `dispatchTouch()` probes. The probes passed while every panel still ignored touch
   scrolling because of the WM_TOUCHCANCEL collision below.

## Architecture

```
src/main.cpp          Win32 shell: window, Direct2D chrome, Scintilla setup, commands,
                      tab/split model, explorer, status bar, scrollbars, welcome page
src/theme.*           Theme model; loads VS Code theme JSON (colors + tokenColors)
                      and themes/tokens.json (geometry + colours, see below)
src/languages.*       Language registry: extension/filename -> Lexilla lexer, keyword sets,
                      lexer properties, and per-lexer style id -> TokenRole mapping
src/autotag.*         HTML/XML tag rules: closing tag for a typed '>', tag-name context,
                      document/HTML tag lists (no Win32; unit tested)
src/htmlpath.*        HTML attribute path-completion rules (vscode-html-languageservice
                      services/pathCompletion.ts + languageFacts/dataManager.ts): which
                      attributes take a URL, the directory/file split and the per-tag
                      extension priority (no Win32; unit tested)
src/emmet.*           Small Emmet for HTML (tag.class#id, >, +, *, {}, [], !) expanded
                      on Tab; parser + renderer are pure (unit tested)
src/snippet.*         Pure LSP snippet parser/expander (tabstops, defaults, choices,
                      mirrors, variables); no Win32, unit tested
src/editorstate.*     Workspace editor-session JSON model: tabs, view state, folds,
                      dirty/untitled content; workspace-keyed, unit tested
src/explorerops.*     Explorer file operations: name validation, create/rename/delete
                      (recycle-bin move stays in main.cpp); unit tested
src/suggestlist.*     VS Code suggest-widget renderer: subclasses the ListBoxX popup
                      Scintilla creates for SCI_AUTOCSHOW, paints the kind icon
                      (codicon or Seti), the label with a bold match highlight, the
                      dimmed detail column and the 1 px editorSuggestWidget.border,
                      and reports its state for --tag-check / --suggest-shot
src/links.*           Editor link scanner: VS Code's LinkComputer state machine for
                      http(s)/file URLs plus HTML attribute and Markdown document
                      links (no Win32; unit tested)
src/syntax.hpp        C/C++ style id -> TokenRole mapping (reused by languages.cpp)
src/i18n.*            String table (en/sc/tc/ja); locale.json preference or Windows UI
                      language, switchable live from Help > Configure Display Language
src/settings.*        VS Code settings model: editor.* / files.* / workbench.colorTheme,
                      [language] overrides, JSONC read/write, guessIndentation (tested)
src/json.hpp          Minimal JSON parser AND writer (parser + dump()/make* helpers)
src/search.*          Multithreaded "find in files" engine, plus the one matcher
                      (findMatchesInBuffer) and replaceInFiles (temp file + rename)
src/searchview.*      Search view model: include/exclude globs, results grouped by
                      file, "N results in M files", preview highlight spans (tested).
                      The widget rows, toggles and messages are painted by the shell
                      in main.cpp against the 1.148.0 searchview.css metrics.
src/searchdocument.*  Search Editor result document: VS Code's searchEditorSerialization
                      layout, context lines, match byte ranges, title and result-line
                      parser (no Win32 except i18n; unit tested).
src/autopair.*        Bracket/quote auto-closing rules (VS Code autoClosingPairs);
                      overtype, selection wrapping and pair deletion (tested)
src/autoindent.*      Enter indentation: VS Code's onEnterRules (HTML tag
                      indent/indentOutdent, `{`/`}` pairs, Python `:` blocks) and
                      indentationRules (increase/decrease patterns) restated as
                      structural checks (no regex engine in the key path); unit
                      tested, wired from SCN_CHARADDED
src/hoverpanel.*      Editor hover widget (VS Code's Quick Info); markdown content
                      laid out by chatmarkdown
src/gitgraph.*        Git model: `git log` parsing, lane assignment for the commit
                      graph, status and diff (lane assignment unit tested)
src/scm.*             Git write side: stage/unstage/discard/commit/push/pull/branches,
                      `git.exe` invoked directly with CommandLineToArgvW quoting
                      (never through cmd.exe); unit tested against a temp repository
src/scmview.*         Source Control view state: staged/unstaged groups, rows, commit
                      message (no Win32; unit tested)
src/diff.*            Line diff (LCS on line hashes, prefix/suffix stripped, coarse
                      fallback past a cell budget); unit tested
src/diffview.*        Side-by-side diff editor tab: two read-only Scintilla panes,
                      one display line per diff row, synced scroll, marker backgrounds
src/gitgraphview.*    Source Control Graph view state for the left sidebar (VS Code
                      scmGraph swimlanes; painted by the shell, no child window; the
                      row paint is main.cpp's paintGraphRow/paintGraphLanes)
src/welcomepage.*     Welcome page + empty-editor-group content and recent folders
                      (no Win32; unit tested)
src/findbar.*         Find / replace / goto overlay (owned popup window over the editor)
src/quickpick.*       Command palette overlay (owned popup + real EDIT field)
src/ai.*               KanadeAI native agent: provider store, WinHTTP SSE client (Chat /
                      Responses / Anthropic), tool loop, 23 model tools (workspace, session
                      state, background jobs, persistent terminals, web), host approvals
src/editreview.*      AI edit review model: base/proposed diff into accepted/rejected
                      hunks and exact-EOL reconstruction (no Win32; unit tested)
src/applypatch.*      apply_patch dialect: *** Begin Patch sections, validate-everything-first,
                      unique-hunk matching, CRLF preservation (no Win32; unit tested)
src/glob.*            glob tool matcher + walk: basename-at-any-depth vs anchored depth,
                      **, ?, [], {a,b}, newest-first (std::filesystem only; unit tested)
src/todolist.*        todo_write list model: statuses, single in_progress rule, Markdown
                      checklist render (no Win32; unit tested)
src/modeldialog.*     KanadeAI model/provider dialog (templates, base URL, key, effort)
src/mentionpopup.*    @ workspace-file picker for the chat composer
src/chatpanel.*       KanadeAI chat sidebar (child window, VS Code 1.104/1.148 layout, real
                      streaming backend via ai.hpp)
src/chatmarkdown.*    Chat markdown model + GDI layout/paint (headings, lists, task lists, pipe tables, images, inline math, inline code, fenced code)
src/chatsessions.*    KanadeAI chat history store: session directory probe, title from the
                      first request, recency ordering, delete (no Win32; unit tested)
src/markdownpreview.* Markdown Preview window (custom editor for .md)
src/hexviewer.*       Read-only hex viewer child window (mmap, virtual rows, ASCII gutter)
src/imageviewer.*     Read-only image viewer child window (WIC decode, zoom/pan, checkerboard)
src/inlinechat.*      Ctrl+I inline chat zone widget (real backend, tools disabled)
src/fileassociation.* Per-user file associations and file-type icon lookup
src/ghosttext.*       Layered ghost-text preview at the caret
src/menupopup.*       Themed popup menu (replaces TrackPopupMenu)
src/vcdialog.*        VS Code modal dialog widget (scrim + 48 px codicon + text buttons);
                      replaces MessageBoxW for every prompt
src/infobar.*         VS Code notification toast, bottom-right, auto-dismiss 10/12/15 s
src/minimap.*         Editor minimap: minimap.ts layout math + 1x2 px character atlas
src/icons.*           Runtime vector icon rasteriser: codicon.ttf and seti.ttf glyphs
                      are rendered at the requested pixel size (4x supersampled), tinted
                      and cached; no baked PNG icons. Also draws Scintilla RGBA markers
src/touch.*           Touch gesture model: VS Code's Gesture thresholds (tap / hold /
                      pan / pinch) plus release inertia and two-finger tap; no Win32
                      (unit tested)
src/touchwin.*        Win32 WM_TOUCH decoder and per-window TouchWindow for the child
                      panels (touch registration, inertia timer, synthetic dispatch)
src/palette.*         Command palette model: fuzzy scoring + filtering (unit tested)
src/terminal.*        VT interpreter (VtScreen: scrollback, OSC titles/shell integration)
                      + ConPTY process
src/terminalpanel.*   Bottom panel window: 35 px title bar (Problems / Output / Debug
                      Console / Terminal / Ports), session list, GDI terminal grid,
                      terminal find widget, mouse selection, Ctrl+Click links
src/shellintegration.* Generated PowerShell shell-integration script (OSC 633; data under
                      %LOCALAPPDATA%, no in-process helper)
src/lsp.*             LSP client: JSON-RPC framing, child process, diagnostics/completion/
                      definition/formatting (server command chosen by languages.cpp)
src/extensions.*      Extension registry: index.json + manifest parsing, install into
                      %APPDATA%\NightCode\extensions\<id>, the .disabled marker, and
                      the skill block appended to Kanade's prompt. Data only - no DLL.
                      Pure model, unit tested
src/extensionsview.*  Extensions view rows: two sections, query filter, collapse state
                      (no Win32; unit tested)
src/httpget.*         One blocking WinHTTP GET with redirects, for index.json
tests/                Standalone checks, built and run by tests/run.ps1
themes/               dark_plus.json / dark_vs.json / dark_modern.json, the two high
                      contrast themes (hc_black.json, hc_light.json, `type: "hc"`) and
                      tokens.json (design tokens)
prompts/              Runtime system prompts; kanade.md is the editable persona
docs/                 Design notes; see "Where to look first"
tools/make-icons.py   Writes src/iconglyphs.inc (codicon name -> codepoint table)
```

Two seams matter more than anything else:

1. **VS Code themes speak TextMate scopes, Lexilla speaks numeric style ids.**
   `syntax.hpp` maps ids to a small `TokenRole` enum and `theme.cpp` maps scope prefixes to
   the same enum. Either side can change independently and any VS Code theme JSON works
   unchanged. Keep this seam intact.

2. **Every geometry value comes from `themes/tokens.json`.** 249 metrics + 136 colours. The
   baseline is VS Code **1.104.0** (`f220831`, 2025-09-09); chat/inline-chat/welcome values
   were refreshed against **1.148.0**, and so were the search view, the Source Control view
   and the commit graph (`search*`, `countBadge*`, `inputOption*`, `scm*` metrics and the
   `gitDecoration.*` colours), while keeping the 1.104 colour palette where the newer theme
   tokens did not exist. Sources are `file:line`; inferred values are marked `inferred` —
   keep that honesty. Read them through `Theme`; never add a layout constant to
   C++. The only allowed literals are inside `paintWelcome`, which is NightCode's own screen,
   not a VS Code one. (`Theme` carries the same numbers as compiled defaults **and**
   `loadTheme()` now loads `themes/tokens.json` from beside the exe, so the file is the
   source it claims to be: every value it names matches a compiled default, which is why
   `--ui-check` reports identical geometry whether or not it loads. Proved live once by
   setting `statusBarHeight` to 30 in the copy under `build\themes`: the encoding/EOL hit
   boxes moved from y 626 to 618. Three values had drifted — `chatFirstItemPaddingTop`,
   `actionLabelRadius`, `listIconGap` — and were pinned to the shipped values instead of
   silently changing the UI when the loader switched on.) The chat
   modules read the `chat.*` metrics; a few remaining internals (code-fence padding, composer
   growth) are documented as inferred.

   **Which VS Code?** 1.148.0 ships `workbench.experimental.modernUI = true`, which makes the
   part title 32 px, view pane headers 28 px and header labels 12 px semibold `capitalize`
   (modernUI/padding.css:51-53, paneHeaders.css:90-96, fontRamp.css:57-60). NightCode keeps the
   classic metrics (35 px title, 22 px pane header, 11 px uppercase) because the rest of the
   chrome — tab strip, panel headers, menus — is built on them; mixing 32/28 into one sidebar
   would look worse than either. The two extraction reports (`docs/ref-1.148-search.md`,
   `docs/ref-1.148-scm.md`) list both variants; do not apply the modern values to one surface
   only.

## Build and test

```powershell
winget install MartinStorsjo.LLVM-MinGW.UCRT   # clang + UCRT, no MSVC required
.\fetch-deps.ps1                               # Scintilla + Lexilla sources
.\build-editor.ps1                             # static lib (~1 min, cached)
.\build.ps1                                    # NightCode.exe (~4 s)
.\tests\run.ps1                                # builds and runs every tests\*_test.cpp
```

`.\build.ps1 -Debug` for an unoptimised build, `-Clean` to drop app outputs.
`NIGHTCODE_GDI=1` switches editor text from DirectWrite to GDI (−23 MB of private working set
once a file is open).
`NIGHTCODE_FRAME_BENCH=1` measures one chrome paint (currently ~7 ms, see below).

Tests are plain `main()` programs returning non-zero on failure; the runner also links
`src/i18n.cpp` automatically because everything may call `T(Str)`. A test whose module
depends on another one declares it on a `// deps:` line (`// deps: gitgraph.cpp` in
`tests/scm_test.cpp`), which keeps the runner free of a per-test table.

## How to verify UI work (this has cost hours — read it)

**Do not trust screenshots alone.**

- **`PrintWindow(PW_RENDERFULLCONTENT)` renders the DirectWrite Scintilla child black** even
  when the app is perfect. It works for GDI windows (the terminal panel). Two separate
  "the editor is black" investigations were entirely this artefact.
- **Screen captures (`CopyFromScreen`) capture whatever is on top.** Other windows overlap
  ours constantly; a "doubled tab strip" was once another NightCode instance behind ours.
  If you must capture, bring the window to front first and check
  `GetForegroundWindow() == hwnd`, and expect failures.
- **Prefer state over pixels.** `--diag` writes `build\nightcode-diag.txt` with the lexer,
  per-style colours, tab list (group/len/title/path), LSP state, terminal byte count, and the
  first three terminal rows. Query Scintilla directly with `SendMessage` for anything else
  (e.g. `SCI_INDICATORALLONFOR` to prove an indicator is set).
- **`NIGHTCODE_TRACE=1` stamps a startup timeline into `build\trace.txt`**: every marker
  carries `process=<ms from process creation to the first statement of wWinMain>` (i.e. the
  loader + static CRT) and `t=<ms since then>`. Measured numbers and the reason a multi-DLL
  layout would not help are in `docs/status.md` ("Startup: where the milliseconds are").
- **`--demo-*` flags drive deterministic states**: `--demo`, `--demo-find`, `--demo-search`,
  `--demo-wrap`, `--demo-terminal`, `--demo-terminal-find`, `--demo-palette`, `--demo-split`,
  `--demo-new`, `--demo-chat`, `--demo-chat-welcome`, `--demo-inline`, `--demo-ghost`,
  `--demo-language` (opens the Ctrl+K M language picker). `--language <vscode-id>` pins the
  active tab's language at startup, which is how the per-lexer style path is verified
  without synthetic keystrokes. `--tag-check` types `<div>` through the real
  `WM_CHAR`/`SCN_CHARADDED` path in the opened HTML file and writes `build\tag-check.txt`
  (`html=<div></div> ok=1`, plus attribute/quote/closing-tag probes). It also proves
  `html.autoClosingQuotes` (`src_quotes=<img src="" caret_inside=1`) and the attribute path
  list (`path_suggestions=1 path_first=…`), and reports the suggest widget
  (`suggest attached=1 border=1 rows=29 draws=22 thickframe=0`): `thickframe=0` is the proof
  that Scintilla's 3D sizing edge (the light band along the top) is gone, `draws` that the
  VS Code renderer painted the rows, and `border` that high contrast doubles the frame.
  `--link-check` opens `samples\link-check.html`, underlines its two links and Ctrl+Clicks
  the relative one, writing `build\link-check.txt`
  (`links=2 underlined=1 ctrl_click_opened=1 file=samples\demo.cpp`); the real Ctrl key
  cannot be synthesised, so that probe forces link mode for its own run. `--suggest-shot`
  renders the open list into `build\suggest-shot.bmp` through the same `drawItem` path —
  PrintWindow cannot capture an owner-draw listbox, and this is how the icons, selection
  bar and detail column are checked without a desktop capture. `--edit-check` drives the
  small smart-editing behaviours through their real entry points and writes
  `build\edit-check.txt`: line copy (`copy_line=[beta\n] html=1 rtf=0`), the comment pair
  (`comment=[<!---->] caret_inside=1`), Markdown lists (`md_bullet`, `md_ordered`,
  `md_task`, `md_empty`), occurrence highlights (`occurrence word=1 selection=1`), the
  suggestion preview (`preview=1 active=1 label=[apple]`, needs
  `editor.suggest.preview`), Emmet (`emmet=[<div>\n    <p></p>\n</div>]`) and linked editing
  (`linked_tag=[<dxiv></dxiv>]`). `--lsp-check` waits
  for the active language server, requests completion, then writes `build\nightcode-diag.txt`
  with `lsp ... errors=N completion=N`; it parks the caret inside the last `<` first, because a
  structural server rightly answers nothing at byte 0. `--format-check` runs the real
  `formatDocument()` path and writes `build\format-check.txt` (`ready= answered= edits= applied=
  changed=`) — the only automated coverage of formatting; use a deliberately messy file.
  `--preview-md` / `--markdown-editor-md` open the first file in that Markdown editor mode.
  `--demo-terminal` opens the panel with two sessions (the tab list is hidden for a single
  one, like VS Code); `--demo-terminal-find` additionally opens the find widget with a query.
  `--demo-chat` seeds a markdown conversation; `--demo-chat-welcome` opens the empty state.
  `--ai-check` performs a real streamed API turn and writes `build\ai-check.txt`;
  `--ai-check-tools` additionally proves the tool loop (exit code 3 means no tool ran);
  `--ai-chat`, `--ai-inline` and `--ai-edit` drive the real UI paths and quit after Done,
  writing `build\nightcode-diag.txt` (and `build\ai-edit-result.txt` for `--ai-edit`);
  `--ai-inline-apply` also exercises Accept and writes `build\ai-inline-result.txt`.
  `--models-check` saves/reloads `models.json`; `--sash-check` simulates explorer/chat
  splitter drags; `--mention-check` / `--mention-insert-check` verify the @ file picker and
  attachment prompt. `--models-dialog` opens the provider dialog for screenshots.
  `--menu-check` writes `build\menu-check.txt` with the menu bar's per-title box and
  `hitMenuBar` answer, the popup's font (`font=17 truetype=1` — a substituted bitmap face
  reports `truetype=0`), its measured size, and the row hit test from inside the menu and
  past its left/right edge (`inside=0 leftOfMenu=-1 rightOfMenu=-1`, which is the proof that
  a row no longer highlights from its y coordinate alone), plus the finger-sized target
  height. The popup is a captured topmost window, so this is the only reliable signal: a
  desktop capture of it comes back blank or identical between runs.
  `--gear-check` writes `build\gear-check.txt`: `activityActionAt` for each of the six
  top activity-bar icons (the gear is `manage`, not a view, and is now pinned at the
  bottom of the bar like GlobalCompositeBar; the probe tests the bottom row separately
  and the gap between the groups), the gear anchor rect and the
  Manage menu's computed `layout2d` position, the managed rows (Command Palette,
  Settings, Extensions, Keyboard Shortcuts, Snippets, Tasks, Themes > Color Theme /
  File Icon Theme / Product Icon Theme) and `aboutInGear=0` — the proof the gear no
  longer runs About. The popup's submenu is not exercised by the probe; drive the real
  popup with posted WM_MOUSEMOVE / WM_LBUTTONDOWN to check hover opens the child and a
  child click executes the command.
  `--panes-check` writes `build\panes-check.txt` and drives the split-view interactions
  with real mouse messages: clicking the Outline pane header collapses and restores it,
  the Outline symbol twisty hides/shows the child, both Explorer sashes drag (tree |
  Outline and Outline | Timeline), clicking the active activity-bar icon hides the side
  bar while the bar stays, a second icon click shows it, the Source Control Changes
  header collapses and its Changes | Graph sash drags, and the gear hit test is the
  bottom action. Every result is a state assertion, not a pixel check.
  `--anim-check` writes `build\anim-check.txt`: average/median/max paint cost for the
  activity-bar strip the UI animation timer invalidates, for a full chrome repaint, and
  the real timer cadence (`anim_frames`, `anim_unique`, `anim_max_gap_ms`) for the
  140 ms indicator slide, with the backend name. This is the proof that Direct2D is
  actually used (strip 1.4 ms vs 0.1 ms GDI) and that the animation timer runs at 60 Hz
  (15 ms request, not the old 16 ms that the 15.625 ms tick rounded up to 32 Hz).
  `--pair-check` types `print(` through the real WM_CHAR path and writes
  `build\pair-check.txt` (five probes: pair, overtype, backspace, before-a-word, wrap).
  `--hover-check` waits for the language server, requests hover on the first identifier that
  occurs twice and writes `build\hover-check.txt` (`visible=1 chars=…`).
  `--ctx-check` dumps the editor context menu the current state builds to
  `build\ctx-check.txt` (the menu is modal, so it cannot be screenshotted reliably).
  `--git-check` opens the Source Control Graph view in the left sidebar and writes
  `build\git-check.txt` (commit count, current/selected row, and the first rows'
  swimlane lanes).
  `--demo-empty` closes every tab so the empty editor group can be captured.
  `--demo-dialog` shows the VS Code dialog widget twice — once with text buttons, then with
  `ask_user_question`'s choice list (three rows, `multi_select`, one pre-checked) — auto-closes,
  and writes `build\dialog-check.txt` (`w= h= ink=` plus `choices=N checked=M`); `--demo-infobar`
  shows the notification toast and writes `build\infobar-check.txt` (`visible= w= h= ink=`).
  Both prove the widgets painted without needing a screenshot. The `ink` number is pixels that
  differ from the widget background; it used to report exactly `w*h` because it compared a
  `COLORREF` (0x00BBGGRR) against a DIB pixel (0x00RRGGBB), i.e. it proved nothing. `--preview-check` wheel-scrolls the open Markdown preview 40
  steps and writes `build\preview-check.txt` (`preview= layouts= paints= ms=`), which is how
  the preview cache is measured (`NIGHTCODE_NO_MD_CACHE=1` restores the old per-paint
  re-layout, ≈63× slower in the 3 200-line test document). The cached paint's
  `clipTop`/`clipBottom` are document coordinates (`scroll_ - paddingTop`) and must be
  compared with `block.y`, not `y + block.y`; adding the paint translation skipped the
  visible blocks once scrolled past ~1.5 screens, which showed as a blank preview when
  flicking fast. `NIGHTCODE_NO_MINIMAP=1` disables
  the minimap so a layout regression can be bisected.
  `--settings-check` writes `build\settings-check.txt` (resolved settings, every tab's
  tabSize/insertSpaces and what Scintilla actually received); `--fold-check` folds everything
  and writes `build\fold-check.txt` (`headers=N contracted=M margin=<line height>`) plus a
  per-line fold-level dump; `--theme <label|file>` selects a bundled theme at startup so the
  picker's load path is verifiable (`--diag` then reports `theme name=… file=…`);
  `--tab-check` pins/unpins, closes others and copies a relative path, writing
  `build\tab-check.txt`; `--find-check` runs preserve-case replace and find-in-selection
  through the real `FindBar` and writes `build\find-check.txt`; `--codeaction-check` requests
  `textDocument/codeAction` on the first diagnostic and writes `build\codeaction-check.txt`
  (counts only — most clangd diagnostics have no fix without a compile database);
  `--scm-check` drives the Source Control view against the **opened folder** — it stages,
  commits and opens a diff, then writes `build\scm-check.txt`. Because it commits, only ever
  point it at a throwaway repository. `--search-check` fills the search view's inputs, runs
  the query, presses Replace All and writes `build\search-check.txt`; it **rewrites files**,
  so it belongs on a throwaway folder too.
  `--sidebar-check` forces one real paint of the search view and writes
  `build\sidebar-check.txt` with the computed boxes (`sidebar`, part title, title actions,
  query/replace/toggles, the details and message rows, `rowsTop`, `rowRight`) plus the first
  rows' kind/depth/label. It is how the sidebar geometry is checked against the 1.148.0
  rules without a screenshot. `--search-editor-check` builds a small fixture, opens the
  real Search Editor through the same `openSearchResultsInEditor` the "Open in editor"
  link calls, and writes `build\search-editor-check.txt`: title, summary/file/context
  lines, the `searchEditor.findMatchBackground` indicator (`indicator=1`), and a real
  `WM_LBUTTONDBLCLK` into a result line followed by `doubleclick_opened=1 caret_line=2`.
  `--ext-check` writes `build\ext-check.txt` for the Extensions view: the install root, every
  installed manifest and what it contributed, the reason each refused one was refused, the
  dynamic language ids the registry actually holds, the search/filter/clear boxes, and every
  row's height, `y`, kind, severity and action box. The list starts at
  `titleBarHeight + extensionsHeaderHeight` (35 + 41 = 111 with the menu bar), pane headers are
  22 px, message rows 26 px and extension rows 72 px — that is the proof the painter used VS
  Code's numbers. The market half is fetched **synchronously** for this flag, so `HTTP 404` in
  the dump is a real reply, not "not loaded yet".
  `--touch-check` replays synthetic finger sequences through `dispatchTouch()` — the same
  entry point WM_TOUCH uses — and writes `build\touch-check.txt` with the observable results
  (`pan=1 lines=5`, `tap=1 line=12`, `double_tap=1 word=beta`, `hold=1`, `pinch=1 zoom=2`,
  `inertia=1 frames=15`, `shell_tap=1`). There is no digitizer in the test environment, so
  this is the only proof that the gestures reach the editor and the shell hit tests; it also
  reports `two_finger_tap=1 word=beta` for the two-finger-tap selection path.
  `--session-check` saves/restores a two-tab split session through the real Scintilla view
  state (`tabs=2 split=1 activeGroup=0 caret=35 folded=1`); `--explorer-check` drives the
  Explorer inline editor through new file/folder, rename and permanent delete;
  `--tabs-check` proves preview replacement, preview pinning, cross-group drag/collapse and
  reorder. `--signature-check` waits for the active language server, parks the caret after
  the last `(` and writes `build\signature-check.txt` (`visible=1 signatures=1 label=…`).
  `--lsp-check`'s diagnostics also print the Outline symbol/row counts and whether the
  completion docs pane resolved an item.
  `--ui-check` drives the chrome through its real entry points and writes `build\ui-check.txt`
  (`contextGauge ring=… fill0=0 fill12=15 track12=181 ok=1` is the proof that the status-bar
  context ring paints a second, brighter arc at 12 % — the fill used to be drawn with the
  track's brush, i.e. an invisible grey circle):
  the four title-bar layout toggles (icon, active state, box), the command centre and nav-arrow
  boxes, the primary-sidebar toggle's effect on the editor width, the panel and secondary
  sidebar toggles, a back/forward walk (`backAfterSwitch=… afterBack=… afterForward=…`), the
  breadcrumbs band (`top/bottom/height`, the built label list, its toggle's effect on the
  editor height), the editor-mode button box and a Text -> Preview -> Text round trip, and the
  status-bar encoding/EOL/indent hit boxes **while a status message is set**. Use it instead of
  hand-clicking: nothing here needs real keyboard input.
  `--git-check` additionally reports the SCM action button
  (`button=publish|commit|sync enabled=… label=… branch=… upstream=… ahead=… behind=…`), which
  is how the "shows Commit when everything is committed" bug is verified.
  Add a flag whenever you add a feature that is otherwise hard to reach without keyboard
  input (synthetic keys need a foreground window, which the test environment rarely has).

## Rules that have already caused bugs

**Tooling**
- **Commit every change, immediately.** The user asked for this outright ("改了啥就commit").
  One logical change per commit, message in the log's style (`area: what changed`, lowercase
  prefix, imperative body when the reason is not obvious). Do not leave a finished fix or an
  audit finding sitting in the working tree waiting for permission; a dirty tree that spans
  several rounds is what makes the next "what did we change?" unanswerable.
- **Never edit C++ or Markdown with PowerShell `.Replace()`.** It fails silently on CRLF
  mismatches and returns the original text. This burned four separate debugging sessions and
  once truncated `README.md` to 0 bytes (because the read returned empty and the write
  persisted it). Use the `edit` tool, which errors when the old text is absent. After any
  scripted write, check the file size.
- **Icons are vector fonts, not baked PNGs.** `assets/icons/` holds only the KanadeAI
  avatar images; chrome and file icons are rasterised at runtime by `src/icons.cpp`
  from `assets/fonts/codicon.ttf` and `seti.ttf`. Adding a codicon means editing the
  `CODICONS` table in `tools/make-icons.py` and running `python tools/make-icons.py`,
  which regenerates `src/iconglyphs.inc` (name -> codepoint; checked in). There is no
  PNG regeneration step any more. A name missing from the table is a silent no-icon, not
  a build error, and a Seti name is valid only after `loadSetiGlyphs()` has parsed the
  theme JSON (`loadSetiTheme()` does this at startup). The empty-editor graphic is
  `assets/svg/logo.svg`, rasterised by the same module (it is not a font glyph).

**Git / Source Control**
- **The SCM action button is not "always Commit".** `scmButtonModel()` reproduces
  `extensions/git/src/actionButton.ts` `get button` (1.104.0): with changes -> Commit;
  nothing to commit but the branch has no upstream -> **Publish Branch** (`cloud-upload`);
  nothing to commit and the branch is ahead/behind its upstream -> **Sync Changes** with
  ` N$(arrow-up)` / ` N$(arrow-down)` counts (`sync`); otherwise Commit, disabled. The
  ahead/behind numbers come from `git rev-list --left-right --count @{upstream}...HEAD`
  in `readScmBranchState()`, refreshed by `scmReload()`. This is the "all my changes are
  committed, so VS Code shows Sync Changes and NightCode still showed Commit" bug.
- **The SCM pane must keep the commit box reachable.** `scmPaneHeight()` reserves the input
  row + button row first, then gives the change list at least two rows and the graph at least
  its 22 px header plus three rows; when the sidebar is too short the graph yields before the
  change list. The old `available - graphMin` cap could go to zero and collapsed the whole
  pane, which is the "layout collapse" the user reported.
- **Invoke `git.exe` directly, never through `cmd.exe`.** A path containing `&`, `%`,
  `^` or a quote is reinterpreted by `cmd`, which turned a file name into a shell
  command in an early version. `src/scm.cpp` resolves the executable (PATH, then Git
  for Windows' install locations), quotes each argument with the `CommandLineToArgvW`
  rules and passes paths after `--`.
- **Capture stderr as well as stdout.** Git reports every failure on stderr, so a
  stdout-only pipe turns "Author identity unknown" into a bare exit code. `scm.cpp`
  points both handles at one pipe and reads it on a separate thread, so a full pipe
  cannot deadlock the timeout.
- **Never handle GitHub credentials.** Push/pull go through the user's credential
  helper (GCM). Do not add a token field to `settings.json`, and never copy VS Code's
  OAuth `client_id`.
- **A child window's `GWLP_USERDATA` is null during `WM_CREATE`.** `DiffViewer::create`
  stores `this` *after* `CreateWindowExW` returns, so `windowProc` must fall through to
  `DefWindowProcW` when the pointer is null — dereferencing it crashed the whole app on
  startup with `0xC000041D` (an exception inside a user callback). The same pattern
  applies to every child window this codebase creates.
- **Never `SetWindowPos` / `WM_SETFONT` / `EM_SETMARGINS` a live EDIT from inside the paint
  path.** Each of those sends `WM_WINDOWPOSCHANGED` / an invalidate, so the control repaints
  while the shell is painting: the sidebar search box and the SCM commit message flickered
  on every frame because `paintSearchInputs` and `paintScmBody` re-positioned them each time.
  `placeChild()` compares the target rect with the real rect (`GetWindowRect` +
  `MapWindowPoints`) and only moves the child when it changed, with `SWP_NOZORDER`; the
  margins and the font are applied once at creation (and on a theme/DPI change).
- **The shell clip must subtract every visible child, not a hand-written list.**
  `shellClipRegion()` (main.cpp) is the single place that builds the clip: it subtracts the
  manual `layout.editor` / chat / viewer rects (where the computed layout is authoritative)
  **and** runs `excludeChildFromClip()` over `EnumChildWindows` for every real child. Without
  this, any repaint erased the overlay children — the second half of the flicker bug.
  This was broken for a long time in a way that is easy to repeat: `excludeChildFromClip()`
  existed but **nothing called it**, so the sidebar EDITs (search box, SCM commit message)
  were painted over by every shell frame and then repainted themselves — the visible
  "画面撕裂". `paint()` now goes through `shellClipRegion()`, and `--tear-check` proves it:
  with the enumeration in place it reports `leaked=0`, and removing the one
  `EnumChildWindows` line makes it report `leaked=2`. The probe must call the *same*
  function the painter uses; an earlier version rebuilt its own region and reported
  `leaked=0` even with the fix removed, i.e. it was measuring itself.
- **A keybinding chord's second key must not require the modifier.** VS Code binds
  `ctrl+k m` as a chord: press Ctrl+K, release everything, press M. `handleShortcut()`
  used to test `!alt && !shift && key == 'M'` *and* was reached only while Ctrl was down,
  so this app forced Ctrl to stay held for the whole chord. The second key is now matched
  with no Ctrl requirement (`--chord-check` reports `ctrl_released_m_consumed=1 picker=1`),
  and an unbound second key consumes the chord without leaking into the next shortcut
  (`still_pending=0`).
- **Scintilla markers take an opaque `COLORREF`.** The `diffEditor.*LineBackground`
  colours are translucent in VS Code, so `diffview.cpp` blends them over the editor
  background before handing them to `SCI_MARKERSETBACK`.

**Command dispatch**
- **Test the generated command-id ranges from the highest base down, and bound each
  test.** `executeCommand()` used to begin with `if (command >= kCodeActionCommandBase)`
  (40000) and the layout (41000) and choice (42000) ranges sat *above* it, so every entry of
  every closure-based quick pick — encoding, EOL, indentation, the editor-type picker,
  Customize Layout — was dispatched to the code-action branch and silently did nothing. A
  bare `>=` chain only works if the bases are tested in descending order.

**Extensions (the market)**
- **Extensions are data.** A colour theme is a VS Code theme JSON, a language is a row in
  the registry plus an LSP command, a skill is Markdown. There is no DLL, no helper process,
  no `.NET`; that is what keeps "an extension cannot crash the editor" true and the idle
  budget intact. The four hard constraints apply to extensions too.
- **The index carries pointers, not payloads.** `index.json` names `rawRoot` + `path` +
  `file`; the client downloads each contributed file from there. No build step, no server.
- **A refused extension must say why, in the UI.** `parseExtension` returns a reason for a
  missing `apiVersion`, an unsupported one, an unknown contribution key and a path that
  escapes the folder, and `buildExtensionRows` keeps a market entry that failed as a visible
  row. The market's own failure (a fetch error or a malformed `index.json`) is a red message
  row, never a silently empty list. ClassIsland's index dropped `apiVersion`-less plugins
  with **no error at all**; do not repeat that.
- **The lexer and the role map are the hard boundary of a language extension.** Lexilla is
  static, so `lexer` must name one the binary already links, and `role` must name a built-in
  style-id map (`roleForName`, languages.cpp) because that map is a function pointer. A new
  lexer is a C++ change. Say that in the market docs instead of letting people submit
  languages that cannot work.
- **Built-in languages win every collision.** A contributed `vscodeId` or file extension that
  already exists is refused with the reason, so an extension can never silently take over
  `.py`. Extension ids start at `LanguageId::Count` and the owned strings live in deques so
  registering one cannot move the storage the `LanguageDef` points into.
- **Install writes under `<id>.tmp` and renames.** An interrupted download must not leave a
  half extension behind; disable is the `.disabled` marker (ClassIsland's trick) so a toggle
  never rewrites a running folder. Both are asserted in `tests/extensions_test.cpp`.
- **Windows 7 tops out at Node 13.14.** A language contributing `node: "18"` gets a warning
  on its row when the OS is Win7, instead of a bare "language server not found" at launch.
- **Manifest text is UTF-8, decode it as UTF-8.** `displayName` / `description` / theme
  labels carry real CJK ("示例插件"). `buildExtensionRows` must run them through
  `widenUtf8` (MultiByteToWideChar), never a per-byte `wchar_t` cast — the cast turns one
  CJK character into three mojibake codepoints. `tests/extensions_test.cpp::testUtf8Names`
  pins it. The `--ext-check` dump widens too (`%ls`, not `%hs`, which double-encodes under
  the C locale).
- **The generic row icon is VS Code's, not an invention.** An extension without an image
  gets `Codicon.extensionsLarge` (0xEC48, `extensionsIcons.ts:10`) at 42 px
  (`extensionsWidgets.css:7-10`); a disabled row draws it at 0.5 opacity. `extensions-large`
  is in the codicon table; the 42 px size comes from `g_theme.extensionsIconSize`.
- **The market shows VS Code's indeterminate bar and activity badge while it loads.** Fetching
  `index.json` or installing sets `setExtensionBusy(true)`; `paintExtensionProgressBar`
  reproduces `progressbar.css` (2 px container, 2 % bit, `#0E70C0` from `progressbar.ts:79`,
  4 s sweep with `scaleX` 1→3→1) in the 2 px reserved at the sidebar bottom, and
  `paintActivityProgressBadge` draws the activity-bar progress badge (`paneCompositePart.css:
  238-265`, after the 300 ms delay from `progressService.ts:468-491`). The timer id is **56**;
  50 belongs to `--session-check`, whose `WM_TIMER` branch runs `sessionCheckProbe()`
  unconditionally — sharing it closed the window on the first Extensions click.

**Search / replace**
- **One matcher, used by both directions.** `findMatchesInBuffer()` is what
  `findInFiles()` scans with and what `replaceInFiles()` rewrites with. Two copies of
  the matching rules is how "replace" starts touching bytes the result tree never
  showed.
- **Compile the regex once, not once per file.** `buildRegex()` runs per worker (and in
  `searchBuffer` / `replaceInFiles` once per call) and `searchBufferCompiled()` takes the
  compiled `std::regex*`. Rebuilding it inside `scanMatches` for every file made regex
  searches over a tree spend most of their time in `std::regex` construction.
- **Small files are read, not mapped.** `FileReader` uses one buffered `ReadFile` into a
  per-worker buffer for files <= 128 KB and only maps larger files; mapping every 4 KB
  source file paid a `CreateFileMapping` + `MapViewOfFile` pair per file.
- **Literal search skips with one vectorised pass.** Case-insensitive search pre-folds
  the needle once and scans the first byte's lower/upper pair together (SSE2 in
  `findFirstEither`, scalar tail otherwise); never fold the haystack byte by byte in the
  skip loop, and never run two memchr calls — the rarer case re-scans the rest of the
  buffer on every hit of the common case. Workers claim files in batches of 16; small
  files are read into a per-worker buffer, large ones mapped. Measured on this repo
  (283 files, 3.9 MB): `style` ci 31.7→25.6 ms, `SetText` ci 31.7→23.4 ms, `SCI_` cs
  27.6→23.0 ms, regex ~10% faster with per-worker compile + `std::regex::optimize`.
- **`WM_COMMAND` carries two different things.** A menu command has
  `LOWORD(wParam) != 0` and `HIWORD(wParam) <= 1`; an `EN_CHANGE` from a child `EDIT`
  has `LOWORD == 0` and `HIWORD == EN_CHANGE`. Dispatching on `LOWORD` first ran
  `executeCommand(0)` for every keystroke in the search box.
- **Replace All must not interleave the status line with the refresh.** Re-running the
  query resets `g_statusMessage` to the search summary, so the "Replaced N in M
  files" report is set *after* the refresh, not before it.
- **An invalid regex is rejected before any file is touched**, otherwise a typo in the
  pattern would leave a half-rewritten tree.

**Settings and JSON**
- **VS Code's own JSON is JSONC.** Its theme files contain `//` comments *and* trailing
  commas; `json.hpp` accepts both (a strict parser silently failed on every bundled theme
  until the trailing-comma case was added). Its error strings now carry a byte offset —
  `expected string at offset 7922` was what located the real bug.
- **`Json::find()` is const-only.** Build nested objects with a mutable lookup
  (`mutableFind`/`ensureObject` in `settings.cpp`); assigning `Json *p = obj.find(k)` does not
  compile, and working around it by re-parsing broke the `[python]` section once.
- **Never re-indent JSON by scanning characters.** `"[python]"` contains brackets: a naive
  pretty-printer split the key across three lines and the settings file stopped loading.
  `prettyPrintJson()` tracks string state.

**Colour and text**
- **`#RRGGBB` has three channels, not four.** Reading `h[6]`/`h[7]` off a 6-digit colour made
  every token black. Any hex parser needs a test with both 6- and 8-digit input.
- **The i18n table is positional.** `kStrings` is indexed by `Str`, so a row inserted in the
  wrong place shifts every later string (this shipped: "保存" rendered as "已替换 %d 处").
  `i18n.cpp` has a `static_assert` on the row count; keep enum and table in the same order.
  Every row has English, Simplified Chinese, Traditional Chinese and Japanese columns.
  The Settings editor's labels/descriptions and the Welcome page entries use the table too,
  and the display language is persisted in `%APPDATA%\NightCode\locale.json` (`"locale"`).
  Use VS Code's own label/description wording and language-pack translations when the
  corresponding upstream message exists; `tests/i18n_test.cpp` checks every id resolves in
  all four languages.
- **Use `T(nc::Str::...)` for every user-visible string.** The palette matches both the
  localised and English label (`TEnglish`), so an ASCII query still finds 保存.
- **Never draw an icon by hand.** Chrome glyphs come from codicon.ttf, file types from Seti +
  `vs-seti-icon-theme.json`. `src/icons.cpp` resolves names (`close`, `layout-panel`, or
  `seti-_cpp`), renders the glyph at the exact requested pixel size, and caches it.
- **Rasterise at 4x and downsample; never draw a codicon at 16 px directly.** Direct 16 px
  hinting shrank glyphs to 9–10 px and clipped replace and replace-all, whose ink is wider
  than the em box. `renderGlyphMask()` draws at 4x into a grayscale DIB, crops the ink,
  clamps it to `(size - 2) * 4`, centres it, and box-filters to the output size. Seti ink is
  scaled to fill the row (`fit=true`); codicon keeps its designed size unless it would be
  clipped. Do not replace this with `TextOutW` at the target size.
- **The GDI glyph canvas must be 3× the work size, not 2×.** `TextOutW`'s cell is
  `tmHeight` ≈ 1.05–1.1 em, and codicon glyphs reach the em bottom (`files`, `scm`). With
  the text origin at `(work, work)` a 2× canvas cut the bottom rows off those icons (the
  "图标底边被裁切" report). `tests/icons_test.cpp` asserts a bottom margin for all five
  activity-bar glyphs at 24 and 32 px.
- **The D2D shell rasterises each icon at exactly `sizeDip`, not at a 16/32 bucket.** Fixed
  buckets resampled 20 px welcome icons (16→20) and 24 px activity icons (32→24), which is
  why the welcome Start rows stayed blurry after the first vector pass. `rasterSize =
  sizeDip` and a 96 DPI bitmap mean `drawIconVariant`'s `D()` scaling maps the buffer 1:1
  onto device pixels.
- **Codicon names come from `src/iconglyphs.inc`, generated from `tools/make-icons.py`; Seti
  glyphs and colours are loaded from the theme JSON at startup** (`loadSetiGlyphs`,
  `fontCharacter` + `fontColor`). A `seti-<definition>` name is valid only after that load,
  which `loadSetiTheme()` does. Unknown names return null; never guess a glyph.
- **The D2D shell gets premultiplied BGRA from `loadIconPremultiplied()`** (or
  `loadMonochromeSvgPremultiplied()` for the logo) and creates its bitmap at 96 DPI, sized
  exactly `sizeDip`. Bitmaps belong to the render target: `discardRenderTarget()` releases
  `g_iconCache`. No icons are loaded from PNGs; the only image assets in `assets/icons/`
  are the KanadeAI avatars.
- **`assets/svg/logo.svg` is the empty-editor graphic, recoloured at raster time.** The SVG
  has one even-odd path of only M/L/Z segments with its own `#884499` fill; `src/icons.cpp`
  (`ensureSvgLogo`) scanline-fills the path at 4x, then tints it black at 30% opacity
  (alpha 77), the same watermark tone the old `letterpress-dark-normal-260.png` had. The
  caller is `loadIconBitmap("logo", false, 260)` in `paintEmptyEditorGroup`. Keep the SVG
  as the source; do not bake a PNG back.
- **Seti resolution is extension → language id → icon.** `cpp` is only listed under the
  theme's `languageIds`; reading just `fileExtensions` gave every `.cpp` the `_default`
  icon. Folders have no Seti definition in this theme; they use codicon `folder` /
  `folder-opened`.
- **`loadIconBitmap` uses the requested size directly.** The old 16/32 PNG buckets were
  removed: a 24 px activity icon, 20 px welcome icon or 42 px extensions icon is rasterised
  at exactly that many pixels and scaled 1:1 by `D()`. The cache key is name-variant-size;
  do not reintroduce `pref` bucketing for vector icons.
- **CJK text breaks between characters, not at spaces.** `wrapRuns` (chatmarkdown.cpp) used to
  treat a whitespace-delimited run as one word, so a Chinese sentence was a single token: the
  line ended early at the previous Latin word ("现在是 23") and the sentence could only be
  broken character by character after a forced wrap, which also made one line 242 px wide in a
  240 px panel. Every wide character is now its own break unit (`isWideChar`), Latin runs stay
  whole, closing punctuation hangs on the line it closes and opening punctuation is glued to
  what it opens. A word's gap is the source's whitespace and is advanced **before** the word
  (`Word::gap`), so `line.width` is exactly the right edge. `tests/chatmarkdown_test.cpp`
  asserts every non-final line fills the width, no line starts with ，。、, and a Latin word is
  never split.

**Scintilla**
- **`SCI_SETTEXT` requires NUL termination.** A `MapViewOfFile` view is not terminated: use
  `SCI_APPENDTEXT` with an explicit length when loading files.
- **Lexilla's `SciLexer.h` must precede Scintilla's on the include path.**
- **Scintilla must be built with RTTI** (`-fno-rtti` breaks `std::dynamic_pointer_cast`).
- **`SCI_SETREDRAW` does not exist in Scintilla 5.** Send `WM_SETREDRAW`.
- **The completion popup is a Scintilla `ListBoxX` window the shell re-draws.**
  Scintilla creates it `WS_POPUP|WS_THICKFRAME`, and DefWindowProc paints that sizing frame
  with the system 3D colours — the light band along the top on a dark theme. `SCI_AUTOCSETOPTIONS
  (SC_AUTOCOMPLETE_FIXED_SIZE)` in `configureEditor()` switches it to `WS_BORDER`;
  `src/suggestlist.cpp` then subclasses the HWND (owner = the editor, class `ListBoxX`, found
  with `EnumThreadWindows`), paints the 1 px `editorSuggestWidget.border`, the kind icon
  (codicon glyph, or the Seti glyph for path entries), the label with the prefix in
  `editorSuggestWidget.highlightForeground`, the dimmed `detail` column and the
  `list.activeSelectionBackground` bar. Row height is Scintilla's line height, which is also
  VS Code's suggest itemHeight. High contrast doubles the frame to 2 px and draws the focused
  row as a `list.focusOutline` outline (its selection background is transparent).
- **The frame pass may never paint inside the popup's client rectangle.** `WM_NCPAINT` gets a
  `GetWindowDC`, which reaches the whole window, not just the frame. Filling `{0,0,w,h}` there
  covered the owner-draw list child — and because `WM_NCPAINT` is *queued*, the fill landed
  after the rows were drawn and erased them: the completion list came up completely blank with
  only the native scrollbar strip left, which is exactly what the user reported as "补全列表
  总是为空白". The frame is now painted as four bands clipped to the client box, each routed
  through `fillFrameRect()`, which records `clientCovered` and refuses any rectangle that
  intersects the client. `--tag-check` prints `suggest_frame … client_covered=0` and
  `--suggest-shot` writes `build\suggest-shot.txt`, so this is checked as state, not pixels
  (desktop captures of the popup are unreliable here — they came back identical for every run).
- **`WM_DRAWITEM`'s `wParam` is the control id, not an HDC — take `DRAWITEMSTRUCT::hDC`.**
  The popup renderer was called as `drawItem(reinterpret_cast<HDC>(wParam), …)`, so every row
  built a compatible DC from a bogus handle, `CreateCompatibleDC` returned null and the row
  bailed before painting. `draws` still counted (the counter sat before the failure) and
  `--suggest-shot` still looked right (it renders through its own real DC,
  `renderSuggestToDc`), which is why the user saw "补全列表完全就是不可用的状态" on a black
  widget with only the native scrollbar while every probe passed. `suggestPopupStats()` now
  reports `drawMessages`/`drawSkipped`/`drawFailed`, and `draws` only increments after the
  `BitBlt` succeeded, so `--tag-check`'s `suggest_drawmsg … failed=0` and a non-zero `draws`
  are the honest signals.
- **The completion popup's scrollbar is drawn by the shell, not by Win32.** Scintilla's list
  child owns a native `WS_VSCROLL`, which paints a light `COLOR_BTNFACE` track with arrow
  buttons on a dark theme. `styleSuggestPopup()` clears `WS_VSCROLL` from the child, sets
  `WS_CLIPCHILDREN` on the popup and shrinks the child by `listScrollbarWidth` so the popup
  owns the strip; `paintScrollbar()` then draws monaco's slider
  (`scrollbarSlider.background`, 10 px, blended over the widget background, minimum 20 px,
  offset by the visible fraction of `LB_GETTOPINDEX`). Dragging the slider maps back through
  `LB_SETTOPINDEX`; the wheel over the strip is forwarded to the list. Any list paint asks the
  popup to repaint the strip (`listProc`), because a child cannot paint its parent's pixels.
- **Do not force the popup to repaint synchronously after every keystroke — composite it.**
  Scintilla re-sets the list and resizes the popup on each character, and repainting the frame
  and the child separately after each one flashed the whole widget on every keystroke.
  `WS_EX_COMPOSITED` renders the popup and its child into one off-screen buffer, and the
  restyle invalidates with `RDW_NOERASE` (the rows paint their own background) instead of
  `InvalidateRect(..., TRUE)`. `--tag-check` reports `suggest_chrome composited=1
  clipchildren=1 scrollbar=10`.
- **Backspace arrives as `WM_KEYDOWN`, and Scintilla's `WM_CHAR` ignores 0x08.** Sending
  `WM_CHAR VK_BACK` in a probe deletes nothing (it looked like the suggestion fix worked when
  it had not). The real key is handled by Scintilla's key handler, so the re-trigger hooks
  `WM_KEYDOWN`/`VK_BACK`/`VK_DELETE` at the end of `editorSubclass` — after `DefSubclassProc`
  so the character is already gone — and then rebuilds the list. VS Code re-filters after a
  deletion; Scintilla cancels and never re-shows, which is why one typo plus a Backspace used
  to leave the completion list gone for good. `--suggest-check` drives typing, Backspace,
  Escape and the word list and writes `build\suggest-check.txt`.
- **`SCI_AUTOCACTIVE` is not "the popup is on screen".** After a deletion it can still report
  an active list whose window has already been hidden; bailing on it (`if active) return`)
  kept the list invisible until two fresh characters were typed. Rebuild unconditionally
  instead — `SCI_AUTOCSHOW` re-filters and re-shows.
- **Do not encode completion detail through `SCI_AUTOCSETTYPESEPARATOR`.** The type field is
  parsed as a *numeric* image id (`ListBox.cxx AppendListItem`), so a signature or type string
  there only corrupted the icon lookup and never rendered. `SuggestItem` carries
  label/detail/kind/iconName to the renderer instead.
- **Smart-edit features share indicators 11/12/13 and must not edit inside SCN_MODIFIED.**
  11 = `editor.selectionHighlightBackground`, 12 = `editor.wordHighlightBackground` (word
  under the caret), 13 = `editor.linkedEditingBackground` (both names of a tag pair); all are
  `INDIC_ROUNDBOX` with the fill alpha from `SCI_INDICSETALPHA`. Occurrences use
  `SCI_SEARCHINTARGET` over the whole document (skipped above 5 MB, capped at 500 hits).
  `editor.suggest.preview` reuses `GhostText`; `g_suggestPreviewActive` keeps the editor's
  Tab/Escape handler from accepting the preview as the AI ghost. A linked tag rename is
  POSTED (`kTagSyncMessage` + `PostMessage`) because editing the document from inside
  SCN_MODIFIED silently does nothing. Rich copy builds the "HTML Format" flavour itself
  (Scintilla 5 writes only CF_UNICODETEXT) from `SCI_GETSTYLEDTEXT`, with the 10-digit
  StartHTML/EndHTML header offsets the format requires.
- **Diagnostics need one indicator per severity.** Scintilla stores one colour per indicator
  id, so errors use 8 and warnings 9; changing the colour mid-loop colours everything the same.
- **Tag completion/auto-close runs on `SCN_CHARADDED` in `WM_NOTIFY`, not in the WM_CHAR
  subclass.** Typing `<`/`d`/`i`/`v` re-shows the element list with the new prefix, and `>`
  inserts the closing tag after the character has been inserted (caret is moved back with
  `SCI_GOTOPOS`). The generic WM_CHAR autocomplete must hand off to `showHtmlAutocomplete()`
  while inside a tag, otherwise it overwrites the element/attribute list with document words.
  Quotes are paired in the WM_CHAR path (`handleHtmlQuoteChar`), which is also where a
  selection is wrapped and where typing over the auto-inserted quote steps past it.
- **Binary files must never be loaded into Scintilla as text.** `openFile()` maps the file,
  checks `isBinaryExtension()` + `looksBinary()` (first 8 KB NUL scan) and opens a HexViewer
  tab instead; images go straight to ImageViewer via WIC. Viewer tabs keep an empty Scintilla
  document, so `saveTab()` refuses to save them (otherwise Ctrl+S would truncate the file).
- **Every failed write must report why.** `writeDocumentFor()` returned a bare `false`, so a
  Save blocked by Windows permissions looked like a Save that did nothing — the user saw the
  shell's own "你没有权限在此位置中保存文件" and nothing in NightCode. It now calls
  `reportSaveFailure(path, GetLastError())`, which raises the error toast and the status line
  with VS Code's wording ("Failed to save 'x': <reason>"). Keep it that way: a silent `false`
  on the write path is indistinguishable from success that did not happen.
- **A Low-integrity-labelled exe cannot save anywhere, and the label is easy to inherit.**
  Windows runs an image at the integrity level written on the file object, not at the
  caller's level; a `Mandatory Label\Low Mandatory Level:(NW)` on `NightCode.exe` made every
  Save As fail with `ERROR_ACCESS_DENIED` even in `%USERPROFILE%`, while the same bytes
  copied to a Medium directory (`%TEMP%`) saved fine. `icacls <exe>` shows the label and
  `GetTokenInformation(TokenIntegrityLevel)` on the running process is the check — high
  contrast with `explorer.exe` at `S-1-16-8192` proves it is the image, not the user. If it
  ever reappears, the fix is to rebuild the exe in a directory that is not itself
  Low-labelled; `icacls /setintegritylevel` cannot lower a label that a deny ACE on the
  parent protects. Symptom to recognise: the shell's Save dialog refuses a path the user
  can clearly write to, and a copied exe elsewhere works.
- **A Low label also breaks the test suite and the release artifacts it writes.** The four
  tests that write files (`replace_test`, `settings_test`, and any `%TEMP%` writer) failed
  with "the file was rewritten" style assertions purely because their exes inherited the
  label. Rebuilding `build\` restored `ALL TESTS PASSED`. Do not "fix" those tests before
  checking `icacls` on the test exe and the process integrity level.
- **HexViewer/ImageViewer are child windows over the editor area**, created once in
  `wWinMain` like MarkdownPreview. `layoutChildren()` hides Scintilla and positions the
  active viewer; `paint()`'s clip subtracts `g_hexViewerRect` / `g_imageViewerRect`.
  Hex columns adapt to width (16/8/4 bytes) because 16 bytes + offsets + ASCII does not fit
  in a 944 px window at 13 px Consolas.
- **`SCI_SETEXTRAASCENT/DESCENT` does nothing here and can blank the view.** Target line
  height stays `fontSize * 1.35` unapplied; `lineHeightRatio` sits in tokens.json documented.
- **Do not copy Notepad4's `SCFIND_*` values.** Its patched Scintilla renumbers the flags
  (`0x10/0x20/0x40/0x80`); upstream uses `0x00100000+`.
- Notepad4's prebuilt `libscintilla.a` is **not** linkable. Build from `third_party/`.

**Windows / rendering**
- **Chrome must be drawn through a `ID2D1DCRenderTarget` bound to the paint DC**, not an
  HWND render target (that presents a swap chain over the Scintilla child and flickers).
- **`BindDC` resets the DC clip**, so a full-client `fillRect` still paints over the editor.
  Therefore `paint()` has **no full-client fill**: each chrome region fills only its own rect,
  and the clip region subtracts the editor.
- **`InvalidateRect` must be narrow.** A full-window invalidate on every `SCN_UPDATEUI`
  repainted everything on every scroll line; status bar + scrollbar only now.
- **Resizing a Scintilla child does not always repaint it** — invalidate it after
  `SetWindowPos` in `layoutChildren()`, or the area comes back black.
- **Overlays over the editor must be owned popup windows, not children painted by the
  shell.** The palette used to be drawn by `paint()` inside the editor rect; the Scintilla
  child sits above the parent's surface and the D2D DC target resets the GDI clip, so the
  widget was invisible even after punching a hole in the exclusion region. `FindBar` and
  `CommandPalette` are `WS_POPUP` windows owned by the main window: they take the foreground
  (so their EDIT fields receive keys), and `hide()` re-activates the owner. A child overlay
  (the terminal panel) only works because it is a sibling of Scintilla in a region the shell
  never paints.
- **The command palette is laid out by VS Code's quickInputController rules, not by the
  editor rect.** `quickInputController.updateLayout()` gives it
  `width = min(container width * 0.62, 600)` and centres it on the *workbench*; and because
  `window.commandCenter` is on, `layout.ts computeContainerOffset()` sets
  `quickPickTop = 6` — the widget's top edge is 6 px from the top of the window, so it
  covers the title bar and reads as the command centre search box growing into the palette.
  Anchoring it below the menu bar (`layout.menuBar.bottom + 8`) puts it in the editor instead
  and makes it look like a second, unrelated box, which is the "命令面板弹出位置有问题"
  report. The header is `.quick-input-header` padding `6px 6px 2px` + a 24 px input box, the
  rows are 22 px with a 3 px selection radius inset 6 px, the list is capped at `20 * 22px`
  and at 40 % of the container height, and the widget radius is 6 px. `reposition()` takes
  the *workbench client rectangle*; the two call sites (`showPalette`, `layoutChildren`) pass
  `GetClientRect(g_main)`.
- **Ghost text must not be inserted into the document.** A preview inserted with
  `SCI_INSERTTEXT` pollutes undo, saves and LSP diagnostics. `GhostText` is a layered,
  click-through popup (`WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE`) positioned at
  `SCI_POINTXFROMPOSITION`; the text is rendered to a 32bpp DIB and converted to premultiplied
  alpha for `UpdateLayeredWindow`. Tab calls `SCI_INSERTTEXT` once, everything else hides it.
- **`ChatPanel` is a child to the right of the editor.** `computeLayout` subtracts
  `g_theme.chatWidth` into `contentRight`; every editor/tab/panel/scrollbar right edge uses it,
  and `paint()` excludes `l.chat` from the shell clip. The panel itself is GDI, like the
  terminal panel.
- **The title bar is custom.** The window uses `WS_OVERLAPPEDWINDOW & ~WS_CAPTION`; the 35 px
  menu row is the title bar, with command centre and three window-control buttons. Empty
  title-bar space returns `HTCAPTION` from `WM_NCHITTEST` for dragging/snap; menu titles,
  command centre and buttons must return `HTCLIENT` or they stop receiving clicks.
  The bar now also carries VS Code's **layout control** (primary side bar / panel / secondary
  side bar toggles plus "Configure Layout", `kTitleBarActions` in main.cpp) and the
  **back/forward** arrows. `workbench.layoutControl.type` defaults to `both`
  (workbench.contribution.ts), so the toggles are drawn, not just the menu; each one swaps to
  its `-off` codicon when the part is hidden (`layoutActions.ts`, `panelActions.ts`,
  `auxiliaryBarActions.ts` appendMenuItems on `MenuId.LayoutControlMenu`). The toggles live in
  the strip between the command centre and the window buttons; `commandCenterBounds` subtracts
  `titleBarTogglesWidth()` and `navActionsWidth()` so the centre never overlaps them.
  Click order in `WM_LBUTTONDOWN` matters: window controls, then nav arrows, then the layout
  toggles, and only then the command centre — the strip is one rectangle for all of them.
- **Hiding the primary side bar must change the layout, not just the painting.** VS Code's
  `workbench.action.toggleSidebarVisibility` gives the space back to the editor;
  `computeLayout` therefore sets `activityBar`/`sidebar` widths to 0 when `g_sidebarVisible` is
  false (and clears `sidebarSash`), `paintActivityBar`/`paintSidebar`/`paintSidebarScrollbar`
  return early, and the sidebar's child EDITs (`searchHideEdits`, `g_scmMessageEdit`) are
  hidden — otherwise they float over the editor. `--ui-check` asserts the editor width grows.
- **`WM_NCACTIVATE` and `WM_NCPAINT` are swallowed (`return TRUE` / `0`).** The window has no
  system caption, so `DefWindowProc` must never paint one. It does: every owned popup that
  takes activation - the menu bar's `MenuPopup` calls `SetForegroundWindow`, and so do the
  find bar and palette - deactivates the main window, and the default handling repaints the
  classic inactive caption into the top of the surface. The next paint covered it again,
  which read as a Win9x-style title-bar flash. Do not restore the default handling to "fix"
  the frame: there is no non-client area to draw.
- **Shortcuts are handled in `runMessageLoop` via `handleShortcut`, not by an accelerator
  table.** `TranslateAccelerator` sets the `WM_COMMAND` high word to 1; the earlier
  `HIWORD == 0` check silently dropped every accelerator. Handling `WM_KEYDOWN`/`WM_SYSKEYDOWN`
  in the loop also makes shortcuts work while the chat/preview has focus.
- **Scintilla save-point notifications arrive as `WM_NOTIFY` on the main window.** Use
  `nm->hwndFrom` to find the tab; using the main `hwnd` gives `tab=-1` and no dirty dot.
- **DPI changes must re-create child fonts.** `WM_DPICHANGED` updates `g_dpi`, rebuilds D2D
  text formats, then calls `setDpi()` on `ChatPanel`, `InlineChat`, `MarkdownPreview` and
  `GhostText`; otherwise only the shell scales.
- **Windows file-type `.ico` frames are not one format.** Frames 16–128 are bottom-up
  32 bpp DIBs; the 256 px frame is a PNG. `tools/replace-vscode-logo.py` handles both and
  writes the DIBs back bottom-up. Reading the DIB rows top-down moves the VS Code/NightCode
  badge from the bottom-right to the top-right and looks like a mirror.
- **Menu dropdowns anchor to the menu title's left edge, not the click point.** Opening at
  `pt.x` made 编辑(E) drop down 20–30 px to the right. Labels are also inset by
  `menuBarItemPadding` inside the padded hover box; drawing text at the box edge made the
  hover look shifted.
- **Hover state needs `TrackMouseEvent(TME_LEAVE)` + `WM_MOUSELEAVE`.** Without it the menu /
  tab / activity / scrollbar highlight sticks after the cursor enters a child or leaves the
  window. The shell clears every hover id in one place.
- **GDI `RoundRect` takes the corner ellipse diameter, not the radius.** Helpers multiply the
  radius by 2; a square frame clipped by a rounded window region leaves chamfered corners
  that read as an octagon, so popup/find/inline borders are stroked with `RoundRect` too.
- **The modal dialog and notification toast are owned popup windows, not children.** The
  scrim is a layered `WS_POPUP` with `LWA_ALPHA` 77 (VS Code's `rgba(0,0,0,.3)`), the box is
  another `WS_POPUP` clipped with `SetWindowRgn(RoundRect)`. `showModal()` runs its own
  `GetMessage` loop (the owner is disabled meanwhile), so nothing may be added that expects
  the shell's loop to keep ticking. Escape returns `cancelId`, Enter `defaultId`.
- **The minimap is painted with GDI after `EndDraw()`.** Its 1x2 px character blits cannot go
  through Direct2D, and the D2D DC target resets the GDI clip; painting it into the minimap
  rect (which never overlaps the Scintilla child) is safe, painting it before `EndDraw` is not.
  Scrolling invalidates only `l.minimap`; edits call `g_minimap.invalidate()` because the
  rendered strip is cached and keyed on first-visible-line + line count.

**Tab and editor model**
- **One Scintilla window per tab.** Never re-point a *live* document with
  `SCI_SETDOCPOINTER` (that crashed — it was the "New wiped my file" class of bug, and the
  editor's reference counting is easy to get wrong). The one allowed use is
  `createTabEditor(styleless)`: it replaces the document of a **brand-new, empty** window
  before any text exists, because Scintilla offers no other way to choose document options
  (`SC_DOCUMENTOPTION_STYLES_NONE`). Reference counting there: `SCI_SETDOCPOINTER` takes its
  own reference and drops the editor's reference to the old document, so release only the
  creation reference (`SCI_RELEASEDOCUMENT`), never the previous pointer too — that double
  free is what crashed. `--diag` now prints `document styles=none|allocated large=0|1` so the
  path is checkable. A styleless document cannot be styled at all, so a language change on a
  >20 MB tab (`Ctrl+K M`) is a no-op by design — do not "fix" that by giving the document its
  own style array or the memory goes straight back.
- **`syncEditorVisibility()` enumerates real child windows**, and in split mode keeps *both*
  groups' active editors. A bookkeeping list leaves orphaned editors on top.
- **`newDocument()` must create a tab, never clear the current editor.** It used to
  `SCI_CLEARALL` the open document and drop the undo collection: clicking "New" looked like
  destroying the user's file. Regression check: `--demo-new` → `tabs=2`, `tab[0]` unchanged.
- **Tabs use VS Code's default `tabSizing: 'fit'`** (editor.ts:39), not a fixed 160 px width.
  `paintTabStripGroup` computes each tab as `max(tabMinWidth, label + icon + iconGap +
  iconPaddingLeft + tabActionsWidth)` capped at `tabFitWidth` (120), and `tabPinnedWidth` (38)
  for pinned tabs. Every tab draws its Seti file icon at the left (.monaco-icon-label::before:
  16 px + 6 px), the active tab draws `tab.activeBorderTop`, and a dirty tab draws a 2 px
  `tab.dirtyBorderTop` rail. The close button is 28 px wide and **reserved whether or not it is
  drawn** (`.tab > .tab-actions { width: 28px }`), so the label never reflows when it appears;
  it is only painted for the active tab, a hovered tab or a dirty tab
  (`.tab-actions .action-label { opacity: 0 }` + the hover/dirty rules), and a dirty tab shows a
  filled dot instead until hovered. Do not go back to "close button always visible and the tab
  is 160 px": that was the state the user reported as "tab style and function are wrong".
- **Tab click handling must claim the strip before the editor.** The strip is tabs only —
  the editor-type dropdown moved out of it (see the breadcrumbs note below) — so the tab loop
  owns the whole `tabStrip` width and `WM_LBUTTONDOWN` tests the breadcrumbs dropdown before
  the tab rects.
- **The editor-type dropdown lives in the breadcrumbs bar.** Current VS Code renders
  `.breadcrumbs-editor-type` as the right-aligned child of `.breadcrumbs-control.with-editor-type`
  (`breadcrumbscontrol.ts` + `breadcrumbscontrol.css`, gated on `breadcrumbs.showEditorType`,
  default true) and only when a *more specialised* editor can open the file. NightCode draws
  it at the right edge of the breadcrumbs band with an 11 px label and a 13 px chevron, and
  keeps the breadcrumbs band visible for the Markdown preview so the way back stays reachable.
  1.104 put the equivalent actions in the tab strip's `.editor-actions` toolbar; do not move it
  back there thinking it is the 1.104 layout.
- **Navigation history is recorded in `activateTab`, and on the open paths that create a tab
  directly** (`openFile`, `openDiffTab`): a new tab is appended without going through
  `activateTab`, so recording only there left the back/forward stacks empty and the arrows
  looked dead. `g_navJumping` suppresses the push while `applyNavLocation` runs so a jump
  cannot record itself. The location is `path + title + caret`, and matching prefers the
  active tab first (`tabForNavLocation`) because a diff tab and its editor share the path.

**Terminal (ConPTY)**
- **The pseudo console supplies the child's standard handles; do not hand it ours.** Set
  `STARTF_USESTDHANDLES` with all three handles `INVALID_HANDLE_VALUE` and create the child
  with `bInheritHandles = FALSE`. The old "working" combination (`hStdInput = nullptr`,
  stdout/stderr = the pipe's ConPTY end) made the shell bypass ConPTY: stdout lost every SGR
  sequence (no colour), and PowerShell saw `[Console]::IsOutputRedirected = True`, which
  disables PSReadLine prediction/menu completion. It also masked the missing VT handling
  behind the cooked-erase workaround. `tests/terminal_test.cpp` proves the child reports
  `IsOutputRedirected = False`; do not switch back to piping the child's stdout.
- **`chcp 65001` must be on the start command line, not sent as input.** Sending it after the
  banner makes ConPTY re-render the console buffer on the code page change; on Windows 10 that
  re-render is emitted with an empty buffer and the cursor at home, so a fresh terminal came up
  blank / misaligned. `Terminal::start` runs `cmd /k "chcp 65001>nul & cmd"`; the inner cmd is
  the interactive shell, inherits code page 65001, and its output is UTF-8 (the banner is no
  longer mojibake).
- **A ConPTY resize re-renders the buffer with the cursor left at home** on Windows 10.
  `Terminal::resize` opens a suppression window that discards the re-render (extended while
  bytes keep arriving) so the grid and cursor stay where the shell's console cursor really is.
  For the same reason `newSession()` inserts the session and recomputes the layout *before*
  starting it, so a fresh shell never gets resized right after `CreateProcess`.
- **Each session owns a kill-on-close job object.** The interactive shell is a grandchild
  (`cmd -> cmd`), so `TerminateProcess` on the root leaked it; `TerminateJobObject` takes the
  whole tree down (`cmds` drops by two per killed session).
- **A custom child window does not take keyboard focus on click.** `WM_LBUTTONDOWN` must call
  `SetFocus(hwnd)`. The panel also passes focus to its `EDIT` find field and back.
- **An unterminated OSC swallows the stream.** Abandon the `ESC ]` state on any ESC that is
  not ST, otherwise the panel stays blank forever.
- **The panel needs its own pump timer** (30 ms, timer id 7), armed when it is shown.
- **`ConPTY` is resized only when the cell count changes**, never on every paint: each resize
  costs a shell redraw (and is suppressed, see above).
- **Terminal cells have widths.** A wide CJK/fullwidth/emoji glyph is two cells: the lead has
  `width = 2`, the trailing cell has `width = 0` and the same attributes. `VtScreen::lineText`
  skips trailing cells, encodes astral code points as surrogate pairs, and (with its optional
  out-params) maps every UTF-16 unit back to cell columns for find; selection iterates cells,
  not string indices. Always erase through `clearCell()` and re-`sanitizeRow()` after a row
  cut/move so no half glyph survives. Incoming UTF-8 is decoded once to a 32-bit code point;
  `charWidth` is a range table plus `GetStringTypeW` for combining marks.
- **ConPTY's cooked line editor uses ECH (`CSI n X`) to blank the rest of the prompt row.**
  Ignoring `X` leaves the old tail of a command visible after Backspace; `CSI P`/`@` are the
  related delete/insert-cell operations and are implemented too.
- **The working directory is a parameter of `Terminal::start`.** The panel gets the opened
  workspace folder from the shell; new sessions start there, and an untouched session is
  respawned when the folder changes. A session the user has already typed into keeps its
  cwd (use New Terminal), so opening a folder never kills a running build.
- **A terminal is a byte input device, not a shortcut surface.** Every unclaimed Ctrl+letter
  must be forwarded as its ASCII control byte (Ctrl+R history, Ctrl+U/K/W/A/E readline
  editing, Ctrl+[ as Escape); Ctrl+Space is NUL. PSReadLine's completion and history bindings
  are on that side. `Tab`/`Shift+Tab` are `\t` and `CSI Z`.
- **Cursor movement is a repaint.** `moveCursor`, `newline`, `carriageReturn`, `backspace` and
  `tab` set `dirty_`. Without that a shell's Left/Right echo changed the shell cursor while the
  panel kept painting the old block until a mouse click invalidated the window (the "arrows do
  nothing until I click the terminal" report). `tests/terminal_test.cpp` checks `dirty()` after
  CSI D, C0 backspace and tab.
- **Default profile and shell integration are real settings.** `terminal.integrated.defaultProfile.windows`
  empty = automatic (PowerShell 7, Windows PowerShell, Command Prompt, Git Bash); an explicit
  key wins if installed. `terminal.integrated.shellIntegration.enabled` (default true)
  injects a PowerShell script for both PowerShell profiles: it is written to
  `%LOCALAPPDATA%\NightCode\shell\NightCodeShellIntegration.ps1`, and the profile command
  uses `-ExecutionPolicy Bypass -NoExit -Command . $env:NIGHTCODE_SHELL_INTEGRATION`.
  `VtScreen` parses OSC 633/133/7/1337 for cwd, command running, command line and exit code.
  Do not poll the filesystem for cwd; these sequences are the only source. cmd and Git Bash do
  not receive an injected script yet (upstream VS Code does not support cmd either).
- **Terminal links are Ctrl+Click.** `linkAtCell` converts a row to one byte per column
  (non-ASCII cells become spaces), so the existing LinkComputer byte offsets are cell columns;
  absolute and cwd-relative Windows paths are resolved against `screen.currentDirectory()` and
  existence-checked. Hover shows an underline plus a hand cursor, and the click callback goes
  through `openTerminalLink` (URLs to the shell, existing files to an editor tab, directories
  to Explorer). Do not use wstring offsets as terminal columns.

**Touch (WM_TOUCH)**
- **`RegisterTouchWindow` switches mouse promotion off for that window.** Windows stops
  synthesising WM_LBUTTONDOWN for touch, so the shell and every Scintilla child must replay
  taps themselves (`shellTouchTap` / `editorTouchTap`). Without the replay a touchscreen
  could scroll but not click anything.
- **A gesture that scrolled must never also click.** VS Code decides Tap / Contextmenu from
  the *final* displacement (`< 30 px` in touch.ts:194), so a drag that returns near its
  origin dispatches both Change and Tap. That is a bug for a native editor: the recogniser
  latches `moved_` on the first move past the slop and drops the tap.
- **Scintilla has no `WM_LBUTTONDBLCLK` handler.** It counts consecutive `WM_LBUTTONDOWN`s
  itself with `GetDoubleClickTime()`; sending DBLCLK falls through to `DefWindowProc` and
  selects nothing (the first `--touch-check` run reported `double_tap=0 word=`). A double
  tap is just a second DOWN at the same point.
- **`TOUCHINPUT` coordinates are screen pixels × 100.** Use `TOUCH_COORD_TO_PIXEL` and then
  `ScreenToClient`; using them raw puts the finger thousands of pixels away.
- **Every Scintilla child registers, not just the first.** Tabs are separate windows
  (`createTabEditor`), so `enableTouchInput` must be called there as well as in `WM_CREATE`;
  otherwise only the first tab scrolls.
- **Touch input arrives per window:** the shell gets its own WM_TOUCH for the chrome, the
  editor child for the text, and popups (find bar, palette) are never registered — they keep
  promoted mouse input, which is why their EDIT fields still work.
- **One recogniser per touch target, and it must be forgotten.** `g_shellTouch` /
  `g_editorTouch` hold the gesture and the inertia; `forgetTouchTarget()` runs from
  `closeTab()` so a gliding flick cannot post `SCI_LINESCROLL` to a destroyed (or reused)
  HWND.
- **A modal menu takes the rest of the touch stream.** The menu popup is an owned
  window, so a finger's Move/Up become mouse messages there and the recogniser keeps a
  phantom finger; the next tap is then read as a two-finger pinch and silently does
  nothing. Two guards: the ContextMenu branch cancels the gesture after opening the menu,
  and `TouchGesture::down` drops fingers that have been silent for `holdDelayMs`.
  `MenuPopup` calls `RegisterTouchWindow(hwnd, TWF_WANTPALM)` and handles `WM_TOUCH`
  itself (tap down highlights, tap up commits the row the finger landed on). The other
  popups (find bar, palette) stay unregistered so their EDIT fields keep promoted input.
- **There is no `WM_TOUCHCANCEL`; 0x0245 is `WM_POINTERUPDATE`.** `touchwin.hpp` used to
  invent a `WM_TOUCHCANCEL 0x0245` fallback, so every panel's `case WM_TOUCHCANCEL:
  touch_.cancel()` swallowed each touch move as pointer input — Windows then stopped
  sending WM_TOUCH moves, and Markdown preview / image / hex / chat / terminal panels
  appeared to ignore touch entirely. `TouchWindow` now handles `WM_POINTERDOWN/UPDATE/UP/
  CAPTURECHANGED` explicitly (`GetPointerInfo`, `pointerSeen_` suppresses duplicate
  WM_TOUCH) and keeps WM_TOUCH as the fallback for systems without pointer messages.
  DiffViewer panes and SettingsEditor attach the same `TouchWindow`.
- **Promoted touch mouse messages must be dropped.** Even registered windows receive
  promoted `WM_LBUTTONDOWN/MOUSEMOVE/UP` (extra info `0xFF515700`, bit `0x80` = touch).
  The editor subclass let them reach Scintilla, so dragging selected text while the
  touch path scrolled. `isTouchPromotedMouseInput()` (false inside `TouchReplayGuard`,
  used around every synthetic click replay) guards the shell proc, editor subclass and
  every panel; real mouse and pen still pass.
- **Touch text selection handles** (`NC_TouchSelectionHandle`, two tiny child windows of
  the shell above the Scintilla child): double tap or long press on a word in the editor
  selects it and shows a round knob on each endpoint; dragging a knob moves that end
  (screen point is offset back by the knob's stem/anchor offset before
  `SCI_POSITIONFROMPOINTCLOSE`). Knobs are centred **exactly** on `POINTXFROMPOSITION` of
  start/end — never shifted horizontally. When both would sit on the same display line
  closer than one knob apart (a short word), the **left/start handle flips above the line**
  (knob above, stem down) and the **right/end handle stays below**, like Android; the
  above/below orientation is locked for the duration of a drag so a handle never swaps
  sides mid-drag and jumps the endpoint. Knobs are only shown by touch paths — mouse
  clicks hide them (`mainProc` / `editorSubclass`), and `kTouchSelectionTimer` (60 ms,
  id 64) repositions them while scrolling.
- **Touch floating selection toolbar** (`NC_TouchSelectionToolbar`, child window of the
  shell): Android-textfield-style pill with Select All / Copy / Cut / Delete (Cut/Delete
  omitted when `SCI_GETREADONLY`) and a `…` overflow button that opens the full editor
  context menu. Shown after a touch selection appears and whenever a handle is released
  (hidden while a handle is dragged); positioned above the first selected line (below
  handles) or below the last, and stays hidden rather than cover selected text when
  neither side fits. Copy/Cut/Delete are immediate; `…` posts `kTouchContextMenuMessage`
  out of the touch handler and re-shows the bar on close. Its menu anchor must lie
  **inside** the selection: `showEditorContextMenu` calls `SCI_GOTOPOS` on its anchor
  when that point is outside `[selStart, selEnd]`, which collapses the selection. Labels
  come from `nc::T` (`nc::Str::Delete` was appended before `Str::Count`).
- **Never open a modal menu inside a `WM_TOUCH` handler.** Windows stops delivering
  further touches to the new popup until the owner's `WM_TOUCH` handler returns, so the
  menu opened by a tap could not be tapped at all. `shellTouchTap` posts
  `kTouchTapMessage` and the context-menu branches post `kTouchContextMenuMessage`; the
  replayed click/menu then runs on the normal message loop. Two follow-ons: the popup
  ignores touch-promoted mouse messages (`GetMessageExtraInfo` signature 0xFF515700, bit
  0x80 = touch) for 300 ms after opening so the opening tap's promoted click does not
  dismiss it, and while a popup is visible the shell's `WM_TOUCH` dismisses it instead of
  clicking through.
- **The menu popup paints into an offscreen backbuffer** (`State::backDc`) and presents
  one `BitBlt` per frame; direct painting plus the 16 ms layered fade timer is what tore
  the menu even with the Direct2D shell renderer. `WM_ERASEBKGND` returns 1 and
  `SetWindowRgn` uses `bRedraw = FALSE` so no half-composed frame reaches the screen.
- **A GDI popup must select its font before drawing text.** `menupopup.cpp` created the
  menu font and used it for measuring, but never called `SelectObject` in `paint()`, so
  every `DrawTextW` fell through to the DC's default bitmap System face — the whole menu
  rendered in the Win3.x look while the DirectWrite title bar next to it did not. The
  font is now selected once for the whole paint (and restored at the end), and created
  from `theme.uiFontSizePx` rather than a literal 13. `--menu-check` reports
  `font=<n> truetype=1`; a substituted bitmap face reports `truetype=0`.
- **A captured popup's `WM_MOUSEMOVE` keeps coming after the cursor left it.** Hit
  testing on y alone (which is what the menu did) highlights a row for a cursor that was
  never horizontally over it — the "鼠标没 hover 上去也会高亮" report. `hitTest()` now
  rejects points outside the client box on **both** axes, and `WM_MOUSELEAVE` clears the
  row. `--menu-check`'s `inside=0 leftOfMenu=-1 rightOfMenu=-1` is the regression check.
- **Release inertia needs its own timer** (id 45, 16 ms, `kTouchInertiaTimer`), armed from the
  End event and killed when the flick stops. It must not be a per-message loop: WM_TOUCH stops
  arriving the moment the finger lifts.
- **Panning is line-quantised on purpose.** Scintilla has no sub-line scroll offset that
  survives a re-layout, so `editorTouchScroll` carries the sub-line remainder in
  `panCarryY` instead of rounding every move to zero.
- **Pinch zooms through `SCI_SETZOOM` in points**, the same unit Ctrl+= uses, and it re-runs
  `layoutChildren()` because the minimap width and horizontal scrollbar depend on the glyph
  advance. Pinch sensitivity is the one inferred value here (`touchPinchStepPercent`).

**KanadeAI backend**
- **The agent thread never touches Scintilla.** `AiSession` runs on a worker; document reads,
  writes, diagnostics and approvals go through `SendMessageW(g_main, kAiReadDocMessage /
  kAiWriteDocMessage / kAiDiagMessage / kAiConfirmMessage)`. Calling `SCI_*` from the worker
  would race the UI thread.
- **Cancel must abort the socket, not just set a flag.** `AiSession::cancel()` closes the
  WinHTTP request handle; `run_command` waits in 200 ms slices and calls `TerminateJobObject`
  when the flag flips. A plain `WaitForSingleObject(timeout)` made Stop look dead for minutes.
- **`EditorAiHost` is deliberately leaked in `wWinMain`.** It must outlive `ChatPanel`,
  `InlineChat` and their worker threads during static destruction; making it a global object
  destroyed before them is a use-after-free waiting to happen.
- **ChatPanel/InlineChat are event-driven, not tick-driven.** `kAiEventMessage` drains the
  queue and repaints; there is no 24 ms mock timer any more. Do not reintroduce one for
  "smoothness" — the backend already streams.
- **Tool results are untrusted and big.** Truncate to 60 KB, keep tool calls serial, and keep
  every path inside `weakly_canonical(workspace)`; `..` must be rejected before any file I/O.
  Two newer tools have their own trap: `glob`'s pattern carries a *literal prefix*
  (`src/app/**`) that becomes the walk's start, so `../*` escapes unless that prefix goes
  through `resolveWorkspacePath` (it does; `ai_test` checks it), and `apply_patch` resolves
  every path up front because a patch touching one legal and one illegal file is worse than
  no patch. `read_image` sniffs magic bytes, not extensions.
- **`apply_patch` validates the whole patch before writing.** That promise is why the model can
  retry safely, so it lives in the pure `src/applypatch.cpp` and is tested there against an
  in-memory file system. An Update body may open its hunk without a `@@` (Codex allows it); a
  `@@` after body lines starts the next hunk; `@@ anchor` must match exactly once.
- **`todo_write` state is process-global** (`g_latestTodoMarkdown`, mutex-guarded, read by the
  chat panel through `aiLatestTodoMarkdown`). There is no tool event log to rebuild it from;
  do not pretend there is one when adding session restore.
- **Background jobs poll, they do not block.** The reader thread fills `pending` under the
  job's mutex and `job_output` swaps it out in 50 ms slices, because the agent thread must stay
  cancellable; `job_kill` uses `TerminateJobObject` so a build's compiler dies with it.
- **The persistent terminals are the panel's own `Terminal`.** `terminal_send` waits for output
  silence, reads return only what is new (`readOffset` — a persistent shell would otherwise
  replay its scrollback every call), `terminal_signal` is Ctrl+C only (a Windows console has no
  signal channel), `terminal_close` uses `Terminal::stop()`'s kill-on-close job.
- **`read_image`'s pixels never enter the transcript.** They ride as `AiImage` on the tool
  message and serialise as each wire format's image block (Chat `image_url`, Responses
  `input_image`, Anthropic `image`/`base64`). Base64 in the text result would be priced as
  text and bury the answer; `ContentBlock` deliberately has no image arm.
- **The web tools are the only ones talking to a third party.** `web_search` is DeepSeek's
  Anthropic-compatible endpoint with the native `web_search_20250305` server tool; `web_fetch`
  is a WinHTTP GET that converts HTML to text. Both are declared untrusted to the model, and
  nothing in `ai.cpp` executes their output.
- **The agent sandbox denies writes outside the workspace.** `models.json` and
  `sessions\` therefore probe AppData first and fall back to `<exe>\models.json` /
  `<exe>\sessions`. Do not "fix" persistence by hardcoding `%APPDATA%`; the fallback is what
  keeps it working under the tests.
- **Current time belongs in the user `<context>`, not the system prompt.** Every chat/inline
  turn prepends `<context>Current time: ...`; putting it in the system prompt would change the
  prefix every minute and kill provider prompt caching.
- **The persona prompt is an editable file.** `prompts/kanade.md` also holds the NightCode
  environment notes and the "不要有 AI 味" rules; `buildSystemPrompt()` only appends dynamic
  workspace/tool/language rules. Do not move the persona back into C++.
- **`--ai-check*` needs a real key but no window focus.** Use it to verify the network/tool
  path; `--ai-edit` is the only flag that proves the Scintilla write path.

**LSP**
- **The server command lives in `LanguageDef::lspCommand`, not in main.cpp.** `ensureLspFor()`
  resolves the executable on `PATH` and in npm/pnpm/Node directories; `.cmd`/`.bat` shims
  (pyright/typescript-language-server) are launched through `cmd.exe /c` with a quoted
  command line. `LspClient::start()` takes the finished command line, not an exe name.
- **`LspClient` is reused across servers: `start()` resets every per-server field, and the
  initialize reply is matched by `pendingInitialize_`, never a literal id.** Matching
  `responseId == 1` only ever worked for the first server; after any restart nothing became
  ready and completion/hover/formatting/rename/symbols silently did nothing while diagnostics
  kept working, which hid it. `g_lspCommand`, not `LanguageId`, decides restarts (C and C++
  share clangd). See `docs/lsp-client.md`.
- **Only one server process is kept.** `syncLspToActiveTab()` stops the old server when the
  active tab's language changes and re-sends `didOpen`. `g_lspLanguage` is the authority for
  `didChange`; do not compare with `isCppPath` any more.
- **clangd from LLVM-MinGW rejects `--stdio`.** Launch it with no arguments (upstream speaks
  LSP over stdio by default); the other servers do need `--stdio`.
- **Diagnostics arrive asynchronously**: pump on a 40 ms timer (id 9) and match the URI
  against the active file before drawing. Switching servers clears indicators 8/9 and the
  problem counts, otherwise the old language's squiggles stay visible.
- **Completion is requested, not pushed**: typing two identifier characters or Ctrl+Space
  calls `requestLspCompletion()`; the result arrives through `lspPump()` and replaces the
  word list. `SCI_AUTOCSETSEPARATOR` is `\n`, so the label list must be newline-separated.
- **Code actions need the caret line's diagnostics in the request context.** `Ctrl+.` sends
  `textDocument/codeAction` with `context.triggerKind = 1` and the diagnostics
  `applyDiagnostics()` last stored for that line (`g_lspDiagnostics`); without them servers
  answer `[]`. The response parser is the pure `LspClient::parseCodeActions()` (unit tested)
  because a server only offers fixes when it has a compile database —
  `--codeaction-check` against clangd without one returns an empty array, which proves the
  plumbing but not the parsing.

## State that is easy to get wrong when resuming

- Editor group state lives in `g_tabs[i].group`, `g_activeGroup`, `g_groupActive[2]`, with
  the invariant `g_groupActive[g_activeGroup] == g_activeTab` and
  `g_editor == g_tabs[g_activeTab].editor`. `layoutChildren()` positions *both* groups.
- Bottom-panel state lives in `src/terminalpanel.cpp`: `view_` (Problems..Ports),
  `sessions_` + `activeSession_`, per-session `viewOffset`/selection, and `findOpen_` +
  `matches_`. The shell owns `g_terminalVisible`, `g_terminalMaximized`, `g_terminalHeight`
  (device pixels, 0 = themed default) and `g_problems`.
- Timers: 1 diag/demo, 2 find demo, 3 search demo, 5 wrap demo, 6 palette demo, 7 terminal
  pump, 8 terminal demo, 9 LSP pump, 11 late diag, 12/13 split demo, 14 frame bench,
  15 new-document demo, 16 terminal second session, 17 terminal find demo, 18 chat demo,
  19 ghost idle/demo, 20 inline chat demo, 21 ghost demo, 22 Markdown preview refresh,
  23 `--ai-hold` exit timer, 24 Ctrl+K chord timeout, 25 `--demo-language` picker,
  26 `--lsp-check` completion request, 27 `--lsp-check` diagnostic dump,
  28/29 `--hover-check` request and dump, 30 `--demo-empty`, 31 `--git-check`,
  32 transient status-message timeout, 33 auto-save + disk-change watch (500 ms),
  34 `--fold-check`, 35 `--settings-check`, 36 `--tab-check`, 37 `--codeaction-check`,
  38 `--find-check`, 39 `--scm-check`, 40 search-view debounce, 41 `--search-check`,
  42 `--demo-dialog`, 43 `--preview-check`, 44 `--demo-infobar`, 45 touch release inertia,
  46/47 `--format-check` request/dump, 48 `--settings-ui-check`, 49 editor-session save,
  50 `--session-check`, 51 `--explorer-check`, 52 `--tabs-check`, 53 Outline refresh,
  54/55 `--signature-check` request/dump, 56 Extensions progress timer.
- Everything is committed on `master`; the working tree is expected to be clean.

## Measured numbers (this machine, 4 GB RAM)

| What | Value |
|---|---|
| Idle, welcome page, no file (private working set) | **26 MB** |
| Idle, welcome page (total working set) | 54 MB |
| Any file open, DirectWrite text (private WS) | **51 MB / 81 MB total** |
| Any file open, `NIGHTCODE_GDI=1` (private WS) | 28 MB / 56 MB total |
| Panel open with two `cmd` sessions + clangd | 57 MB private / 82 MB total WS |
| Chrome repaint, whole surface | **7.0–7.1 ms** (GDI text 6.99, DirectWrite 7.12) |
| 60 fps budget | 16.67 ms — chrome alone is 42% |
| Large file (50 MB, many lines), styleless document | **135 MB WS / 123 MB commit**, ~230 ms open |
| Large file (50 MB, *one* line) | ~430 MB — see the layout rule below |
| Markdown preview scroll, 40 wheel steps on a 3 200-line file | **344 ms cached** (`layouts=0 paints=40`) vs 21 906 ms with `NIGHTCODE_NO_MD_CACHE=1` |
| `NIGHTCODE_GDI=1` | −23 MB private WS when a file is open |

The private working set Task Manager shows is 26 MB on the welcome page, not the total: the
file's pages are shared with system DLLs. It is flat over time (no leak).

**The big single cost is turning on DirectWrite text**: opening *any* file — even 300 bytes —
adds ~25 MB private working set, because Scintilla creates a D3D11 device + DXGI swap chain
for its `SC_TECHNOLOGY_DIRECTWRITE` surface. `SC_TECHNOLOGY_DIRECTWRITEDC` (DirectWrite text
into a GDI DC, no swap chain) measured 45 MB instead of 51 MB; `NIGHTCODE_GDI=1` measures
28 MB. The DirectWrite default is a deliberate quality choice (crisper glyphs, ligatures),
so the cheap path stays an opt-in env var rather than a silent flip.

## Known limitations (do not pretend these work)

- Split sash **is** draggable now (`g_splitRatio`, 120 px minimum per group, double-click
  resets to 50 %); there are still only two groups.
- Terminal: **no split panes** (`Split Terminal` is not implemented; `+` creates a new
  session instead). PowerShell 5.1/7 get the injected shell integration (cwd + command
  markers parsed), but there are **no command decorations, command navigation or sticky
  scroll**, and cmd/Git Bash receive no injected script. **No sixel/alt-screen mouse
  reporting**, **no session restore**. Scrollback is 1000 lines per session and is not
  reflowed when the panel narrows (history is truncated to the new column count). A session
  that has already received input keeps its cwd when the workspace folder changes; new
  terminals use the new folder. The default profile is automatic (PowerShell 7 first); the
  setting can pin another detected profile.
- Panel: **Output / Debug Console / Ports are empty placeholders** (Problems is real, backed by
  the active language server's diagnostics). The *terminal* find widget searches with
  `std::wregex` ECMAScript and has no preserve-case/history; the *editor* find widget
  (`src/findbar.*`) does have preserve case (Alt+P), query history (Alt+Up/Down) and
  find-in-selection (Alt+L).
- Right-click opens VS Code's editor context menu (Go to Definition / Declaration /
  Type Definition / Implementations / References / Peek, Rename Symbol, Change All
  Occurrences, Format Document / Selection, Cut/Copy/Paste, Command Palette). Items whose
  language server capability is missing are absent, not greyed. `Select All` is deliberately
  not in that menu (1.104 keeps it on the simple-widget menu).
- LSP completion is rendered by the VS Code suggest widget (`src/suggestlist.cpp`): kind
  icon, label with the matched prefix highlighted, and the server's `detail` in the right
  column. The scrollbar is painted by the shell in monaco's style (see the Scintilla rules).
  `completionItem/resolve` feeds a HoverPanel docs pane, and snippets expand through
  `src/snippet.*` with Tab/Shift+Tab tabstops (no `${var/regex/format}` transformations).
  Signature Help is requested on server trigger characters and Ctrl+Shift+Space; Up/Down
  selects overloads. Diagnostics are tracked for the reported file, not per tab. Servers are
  not bundled, and only one runs at a time (tab switches restart it). Ctrl+Shift+O uses
  `textDocument/documentSymbol`; the Outline view below the Explorer tree and the breadcrumbs
  bar use the same symbols. The Go to Symbol quick-input list itself is still a flat list with
  no kind icons/nesting.
- Hover: markdown is rendered by the chat markdown pass, so remote images and full KaTeX do
  not appear; a hover taller than 340 DIP scrolls rather than growing.
- Smart editing added in the 2025-12 pass: `editor.emptySelectionClipboard` and
  `editor.copyWithSyntaxHighlighting` (HTML clipboard flavour only, no RTF), `<!--` →
  `<!--|-->` comment pairs, Markdown list/quote continuation (an empty item ends the list),
  occurrence/selection highlighting (target search, 5 MB / 500-hit caps), the
  `editor.suggest.preview` ghost preview (off by default, as in VS Code), an Emmet subset on
  Tab (no CSS abbreviations, grouping, `^^`, `$` numbering or implied inline tags), and
  linked editing for HTML/XML tag names (counterpart search bounded to a 512 KB window, no
  multi-caret). Not implemented from the same family: smart select, inlay hints, code lens,
  colour decorators, sticky scroll, bracket-pair colourisation, organize-imports on save.
- Git: the Source Control view (**Ctrl+Shift+G**) is a 35 px "SOURCE CONTROL" part title, a
  22 px "CHANGES" pane header, a commit box (real multiline `EDIT`, placeholder
  "Message (Ctrl+Enter to commit)"), a single action button that switches between **Commit**,
  **Publish Branch** and **Sync Changes 1↑/2↓** exactly like `actionButton.ts` (see the rule in
  "Git / Source Control"), its dropdown (Commit / Commit (Amend) / Commit & Push / Commit &
  Sync), "Staged Changes" / "Changes" groups with counts and hover actions (view changes,
  discard all, stage/unstage all), and 22 px file rows with icon, name, dimmed folder and the
  git status letter in its `gitDecoration.*` colour. Below it the read-only **GRAPH** view
  (scmHistoryViewPane swimlanes: 11 px lanes, 22 px rows, HEAD ring, merge rings, ref badges
  as pills) shows at most 300 commits. Clicking a commit opens the git extension's multi-file
  diff page (260 px file list plus the selected file's diff); the full commit message and
  shortstat come from `git show --numstat`. A file **Timeline** view under Outline follows
  the active file's `git log --follow` history. Missing: ref filtering
  (`scm.graph.badges = filter` only formalised as "current + upstream"), the graph's
  tree/list toggle and expandable commit file tree, "Outdated" badge, structural-change
  rows, the Stash view, conflict resolution, incoming/outgoing counts, workspace timeline
  pinning/filtering, and a `diff editor` "ignore whitespace" toggle. Intra-line
  (word level) highlighting uses `diffEditor.*TextBackground` indicators and Myers line
  alignment; the diff editor's approximate fallback remains for diffs whose edit distance
  exceeds the Myers budget.
- **GitHub sign-in is deliberately not implemented.** `git push`/`git pull` run through
  the user's credential helper (Git Credential Manager on Windows), which opens the
  browser and keeps the token in Windows Credential Manager. NightCode must never store
  a token, and must never ship or reuse an OAuth `client_id` — VS Code's belongs to
  Microsoft and reusing it is impersonation.
- Encoding / line endings: the status bar shows the real per-tab encoding and EOL, and both
  are clickable (Reopen with Encoding / Save with Encoding, LF/CRLF/CR). Supported encodings:
  UTF-8, UTF-8 with BOM, UTF-16 LE/BE, GBK, GB18030, Big5, Shift-JIS, EUC-KR, Windows-1252 and
  the system ANSI code page. **No auto-guess setting, no UTF-32, no per-language default
  encoding, and characters the target code page cannot represent are written as `?` without a
  warning.** A UTF-16 BOM is required to open a UTF-16 file as text (no-BOM UTF-16 is still
  guessed as binary).
- Search view: a 35 px "SEARCH" part title with refresh / clear / view-as-tree/list /
  collapse-all, the query field with Aa·ab·.* toggles inside it, a replace row with the
  preserve-case toggle and the Replace All icon action, "files to include"/"files to exclude"
  behind the ellipsis button (with the exclude-settings toggle), the
  "N results in M files - Open in editor" message, and 22 px result rows (twisty, file icon,
  name, dimmed folder, count badge; matches with the highlighted span). Hover actions per row:
  Dismiss everywhere, Replace All for a file. `Ctrl+Shift+F` opens the view with the caret's
  word prefilled; typing debounces for 350 ms; Enter searches immediately. Still missing:
  replace *preview* inside the rows (the strikethrough variant), per-match replace, search
  history (Alt+Up/Down), search-in-open-editors / search-in-changed-files, the "Search again"
  links of the no-results states, and folding of the result tree by folder beyond the flat
  list + tree toggle.
- Line height ratio (1.35) is in tokens but unapplied (see Scintilla rule above).
- Editor session restore is implemented (`src/editorstate.*`): tabs per group, active
  group/tab, split ratio, caret/anchor, scroll, folded ranges, mode/language/encoding/EOL/
  indentation, pinned/preview and dirty/untitled text are written to workspace state and
  restored on startup. Diff and Settings tabs are not saved, and only two groups exist.
  Quick Open (Ctrl+P) still scans the workspace on each open (5 000-file cap, heavy
  directories skipped); there is no file watcher or persistent index, and open files outside
  the folder are appended to the list.
- Menus: the **Run menu is omitted** (there is no debugger/task runner to back it), so the
  title bar shows 文件/编辑/选择/视图/转到/终端/帮助 rather than VS Code's eight menus. The
  command centre is a static search box plus the current file name, not the full command
  centre.
- Find: `Ctrl+F` / `Ctrl+H` are real overlays with all-match highlighting, `1 of N`, replace
  one/all and Scintilla-backed search. `Ctrl+F` always opens/focuses (it does not close the
  widget); Escape or the close button hide it. Regex uses Scintilla's C++11 engine, so
  replacement backreferences are Scintilla's `\1` syntax.
- Formatting: **Format Document only** (`Shift+Alt+F`), through the active language server.
  The request path is generic, but the server must implement `textDocument/formatting`; there
  is no Format Selection / range formatting.
- Languages: **30 Lexilla modes plus Plain Text** through `src/languages.cpp` (C/C++, C#,
  Java, JavaScript, TypeScript, Go, Python, JSON, Markdown, HTML, XML, CSS, YAML, Shell,
  PowerShell, Batch, SQL, Rust, PHP, Lua, Ruby, Perl, LaTeX, Dart, TOML, Ini, Diff,
  Makefile, CMake). C#, Java, JS, TS and Go reuse Lexilla's `cpp` lexer with their own keyword sets
  (LexCPP is documented as "C++, C, Java, and JavaScript"); JS regex/template-literal
  handling is LexCPP's, not a TextMate grammar. `Ctrl+K M` (or the command palette's
  "Change Language Mode") pins a language per tab; Save As keeps a pinned mode. Language
  servers are **optional and not bundled**: `LanguageDef::lspCommand` names the command
  (clangd, pyright-langserver, typescript-language-server, gopls, rust-analyzer, jdtls,
  lua-language-server, solargraph, intelephense, cmake-language-server, taplo, dart,
  vscode-html/css/json-language-server, yaml-language-server, bash-language-server).
  When the executable is missing, the tab falls back to word + Lexilla-keyword +
  standard-library vocabulary completion (`languageExtraCompletionWords()`), and the status
  bar names the missing server. Python has pyright installed on this machine; Java has
  `jdtls` installed via the npm wrapper plus a user-level `JAVA_HOME`/`PATH` pointing at
  `D:\Tools\jdk-21.0.12.1+1`. Only one server process is
  kept, so switching a .py tab to a .cpp tab restarts it. HTML/XML completion covers
  elements, attributes, enumerated attribute values and `</`; quotes are paired inside
  attributes, typing the `=` of an attribute inserts `""` with the caret inside
  (`html.autoClosingQuotes`, autotag.cpp `quoteAfterEquals`), path attributes
  (`src`/`href`/...) list the real filesystem with directories ending in `/` (accepting one
  re-opens the list inside it, `src/htmlpath.*` + `showPathCompletion`), and `>` auto-closes
  non-void/non-self-closing tags.
- AI/KanadeAI: **native backend, real model, persisted sessions.** `src/ai.cpp` streams
  DeepSeek / Claude / OpenAI / GLM / Kimi over Chat Completions, Responses or Anthropic
  Messages on a worker thread and runs a DSH-style tool loop (`read_file`, `list_dir`,
  `grep`, `edit_file`, `write_file`, `run_command`, `get_diagnostics`). Modes are **View
  Only / Workspace Edit (confirm each change) / Full Access (no confirm)**. Sessions are
  written to `%APPDATA%\NightCode\sessions` (falling back to `<exe>\sessions` when AppData is
  not writable), the newest is restored on launch, and the history button lists every session
  newest-first as `<title>  <age>` with Open / Delete per row (`src/chatsessions.*`, the
  Copilot-style store: title from the first request line, 60-char cap with an ellipsis,
  recency ordering, delete). The composer supports `@` workspace file attachments. The
  persona/system prompt lives in `prompts/kanade.md` and is loaded at
  runtime (AppData override, exe-dir copy, then cwd); do not hardcode it in C++. `GhostText`
  is still a deterministic mock. Workspace Edit stages file tools into a modal per-hunk
  review (`src/editreview.*`) with a compact text diff and keeps up to 20 file checkpoints
  for the chat overflow menu's Undo Last AI Edit; there is still no side-by-side diff view or
  chat-turn rollback. There is **no ACP/DSH subprocess, no parallel tool calls, no image
  input and no retry**; the current DeepSeek ids are `deepseek-v4-pro` / `deepseek-flash` (old `deepseek-chat` /
  `deepseek-reasoner` are retired and mapped on load). Provider keys live in
  `%APPDATA%\NightCode\models.json` (or the exe-dir fallback). See `docs/kanadeai.md`.
  The MIT Copilot Chat extension is TypeScript for the VS Code host and does not provide
  reusable native assets.
- Markdown custom editors: **Markdown Preview** is a GDI preview (headings, paragraphs, lists,
  task checkboxes, pipe tables with alignment, local images, code, blockquotes, h1/h2 rules,
  a small HTML subset, basic inline/display math and clickable links); it has no full KaTeX,
  remote images, task-list interaction, or HTML tables/scripts. **Markdown Editor** is a native
  split source + live preview with proportional scroll sync, not the 1.148 contenteditable
  WYSIWYG editor, and the split is fixed at 50%.
- Viewers: **Hex Viewer** is read-only (no selection/search/edit/save), shows 16/8/4 bytes per
  row by width, and is available for any file through View → Hex Viewer. **Image Viewer**
  decodes the first frame via WIC (no animated GIF playback), supports fit/actual size,
  Ctrl+wheel and +/- zoom, drag pan; no image metadata/EXIF panel.
- File associations: `File → Register File Associations...` / `--register-associations`
  writes per-user ProgIDs and `OpenWithProgids`; it does not silently take over an existing
  default handler. Per-user registry writes are denied inside the agent sandbox, so this path
  was not executed end-to-end there.
- Animation is not implemented. The renderer is immediate-mode D2D into a window DC: no
  back buffer, no vsync, no dirty-rect tracking. Any animation work should start with a frame
  clock + offscreen chrome bitmap + dirty rects, not with per-frame full repaints (see
  `docs/status.md`).
- Minimap: proportional width only (`minimap.size: 'proportional'`, no `fill`/`fit`), no
  section headers, no search/diagnostic/accent decorations on the strip, and it is hidden in
  split view because the model here has one minimap per window rather than per editor group.
  The viewport slider is draggable (and clicking the strip centres it under the pointer); its
  band is composited as a translucent overlay so the characters stay visible underneath.
- Touch: the editor, explorer list/graph, chrome, chat, terminal, Markdown preview, hex/image
  viewers and title menus respond to a finger: tap, 700 ms hold (word selected, then the
  context menu), two-finger tap (context menu), drag-to-scroll with release inertia,
  pinch-to-zoom, double-tap word selection with endpoint handles and the floating selection
  toolbar. The panels share `src/touchwin.*`. Still missing:
  minimap touch, touch-dragging the scrollbar
  slider, and pinch on the chat/terminal/preview (no zoom state there).
- Dialogs: the widget covers message + detail, an optional choice list (checkbox for
  `multi_select`, radio behaviour for single select, with a dimmed per-option description) and
  up to N text buttons. There is still no free-text input field, no "do not ask again" and no
  dropdown button (VS Code's dialog.ts has all three). Toast buttons/hover actions are not
  implemented; the toast shows the message and a close affordance only.

## Conventions

- C++20; exceptions are not banned but stay out of hot paths.
- Prefer `std::string`/`std::wstring`; convert at API boundaries with `widen`/`narrow` (UTF-8).
- Win32 return codes are checked only where failure is actionable.
- All user-visible strings are English in code, Chinese in docs.
- Logical pixels go through `S()` (dpi scale) and `D()` (logical → DIP). Never hardcode
  device pixels; spacing comes from `Theme::spacingUnit` (4 px grid).
- Commit messages: `area: imperative summary`.

## Where to look first

- `docs/status.md` — current feature matrix, known bugs, next steps (start here).
- `docs/ref-1.148-search.md`, `docs/ref-1.148-scm.md` — the 1.148.0 extraction the search
  and Source Control/Graph layouts are built from: every metric with `file:line`, the DOM/box
  model per row, the codicon ids and the wording. Read these before changing either surface.
- `docs/vscode-feature-gaps.md` — what VS Code 1.104 has that NightCode still lacks,
  grouped by area, with the implemented basics and a suggested order.
- `docs/wiring-audit.md` — the "code shipped without a caller" audit: what was wired
  (the context gauge's fill arc and breakdown card, `tokens.json` actually loading, the
  palette geometry, the panel menu label, the SCM/search EDIT fonts, the stale hover
  answer), what was deleted, and the 13 tokens still unwired with the two ways to
  finish them. Read it before adding a metric — a token nothing reads is the bug.
- `docs/languages.md` — how to add a language (registry row, style-role switch, keywords, Ctrl+K M).
- `docs/lsp-client.md` — the three silent LSP bugs, the probes, and per-language servers.
- `docs/kanadeai.md` — KanadeAI backend: providers, tools, approvals, threading, sessions, @ files, verification, limits.
- `docs/kanade-persona-prompt.md` — persona prompt rationale, relationships and load order; the editable text is `prompts/kanade.md`.
- `docs/plugin-architecture.md` — plugin DLL / out-of-process AI helper plan (not implemented).
- `docs/dsh-backend-assessment.md` — reusing DeepSeek Harness as the KanadeAI backend (ACP vs native helper).
- `docs/prototype-report.md` — measured numbers and early gotchas.
- `docs/vscode-design-tokens.md` — superseded by `themes/tokens.json`.
- `docs/notepad4-feature-spec.md` — behaviour to match for find/replace/undo.
- `docs/highlight-autocomplete-and-vscode-look.md` — why the theme pipeline looks like this.
