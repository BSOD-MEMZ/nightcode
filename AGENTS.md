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
6. **Visual fidelity to VS Code 1.104.0**, not to a remembered idea of VS Code. "以后你写的
   东西都必须完完全全 1:1 和 vscode 对齐，不能自己编" — no invented icons, no invented
   metrics, no invented layout. The user notices immediately.

## Architecture

```
src/main.cpp          Win32 shell: window, Direct2D chrome, Scintilla setup, commands,
                      tab/split model, explorer, status bar, scrollbars, welcome page
src/theme.*           Theme model; loads VS Code theme JSON (colors + tokenColors)
                      and themes/tokens.json (geometry + colours, see below)
src/syntax.hpp        Lexilla style id -> TokenRole mapping
src/i18n.*            String table (en/zh), follows the Windows UI language
src/json.hpp          Minimal JSON parser AND writer (parser + dump()/make* helpers)
src/search.*          Multithreaded "find in files" engine
src/findbar.*         Find / replace / goto overlay (owned popup window over the editor)
src/quickpick.*       Command palette overlay (owned popup + real EDIT field)
src/chatpanel.*       Copilot chat sidebar (child window, mock backend)
src/inlinechat.*      Ctrl+I inline chat popup (mock backend)
src/ghosttext.*       Layered ghost-text preview at the caret
src/menupopup.*       Themed popup menu (replaces TrackPopupMenu)
src/icons.*           Asset PNG alpha-blitting for GDI windows (shared icon cache)
src/palette.*         Command palette model: fuzzy scoring + filtering (unit tested)
src/terminal.*        VT interpreter (VtScreen: scrollback, OSC titles) + ConPTY process
src/terminalpanel.*   Bottom panel window: 35 px title bar (Problems / Output / Debug
                      Console / Terminal / Ports), session list, GDI terminal grid,
                      terminal find widget, mouse selection
src/lsp.*             LSP client: JSON-RPC framing, clangd process, diagnostics/completion/
                      definition/formatting
tests/                Standalone checks, built and run by tests/run.ps1
themes/               dark_plus.json and tokens.json (design tokens)
docs/                 Design notes; see "Where to look first"
tools/make-icons.py   Rasterises codicon.ttf and seti.ttf into assets/icons
```

Two seams matter more than anything else:

1. **VS Code themes speak TextMate scopes, Lexilla speaks numeric style ids.**
   `syntax.hpp` maps ids to a small `TokenRole` enum and `theme.cpp` maps scope prefixes to
   the same enum. Either side can change independently and any VS Code theme JSON works
   unchanged. Keep this seam intact.

2. **Every geometry value comes from `themes/tokens.json`.** 69 metrics + 55 colours, each
   with a `file:line` from VS Code **1.104.0** (`f220831`, 2025-09-09). Infered values are
   marked `inferred` in their `source` field — keep that honesty. Read them through `Theme`;
   never add a layout constant to C++. The only allowed literals are inside `paintWelcome`,
   which is NightCode's own screen, not a VS Code one. (`Theme` still carries the values as
   defaults: `loadTokens()` exists but nothing calls it, so editing `tokens.json` alone does
   not change the binary.)

## Build and test

```powershell
winget install MartinStorsjo.LLVM-MinGW.UCRT   # clang + UCRT, no MSVC required
.\fetch-deps.ps1                               # Scintilla + Lexilla sources
.\build-editor.ps1                             # static lib (~1 min, cached)
.\build.ps1                                    # NightCode.exe (~4 s)
.\tests\run.ps1                                # builds and runs every tests\*_test.cpp
```

`.\build.ps1 -Debug` for an unoptimised build, `-Clean` to drop app outputs.
`NIGHTCODE_GDI=1` switches editor text from DirectWrite to GDI (−21 MB).
`NIGHTCODE_FRAME_BENCH=1` measures one chrome paint (currently ~7 ms, see below).

Tests are plain `main()` programs returning non-zero on failure; the runner also links
`src/i18n.cpp` automatically because everything may call `T(Str)`.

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
- **`--demo-*` flags drive deterministic states**: `--demo`, `--demo-find`, `--demo-search`,
  `--demo-wrap`, `--demo-terminal`, `--demo-terminal-find`, `--demo-palette`, `--demo-split`,
  `--demo-new`, `--demo-chat`, `--demo-inline`, `--demo-ghost`. `--demo-terminal` opens the
  panel with two sessions (the tab list is hidden for a single one, like VS Code);
  `--demo-terminal-find` additionally opens the find widget with a query. Add a flag whenever
  you add a feature that is otherwise hard to reach without keyboard input (synthetic keys
  need a foreground window, which the test environment rarely has).

## Rules that have already caused bugs

**Tooling**
- **Never edit C++ or Markdown with PowerShell `.Replace()`.** It fails silently on CRLF
  mismatches and returns the original text. This burned four separate debugging sessions and
  once truncated `README.md` to 0 bytes (because the read returned empty and the write
  persisted it). Use the `edit` tool, which errors when the old text is absent. After any
  scripted write, check the file size.

**Colour and text**
- **`#RRGGBB` has three channels, not four.** Reading `h[6]`/`h[7]` off a 6-digit colour made
  every token black. Any hex parser needs a test with both 6- and 8-digit input.
- **The i18n table is positional.** `kStrings` is indexed by `Str`, so a row inserted in the
  wrong place shifts every later string (this shipped: "保存" rendered as "已替换 %d 处").
  `i18n.cpp` has a `static_assert` on the row count; keep enum and table in the same order.
- **Use `T(nc::Str::...)` for every user-visible string.** The palette matches both the
  localised and English label (`TEnglish`), so an ASCII query still finds 保存.
- **Never draw an icon by hand.** Chrome glyphs come from codicon.ttf, file types from Seti +
  `vs-seti-icon-theme.json`, rasterised by `tools/make-icons.py`.
- **Rasterise at 4x and downsample; never draw a codicon at 16 px directly.** FreeType
  hinting at 16 px shrank glyphs to 9–10 px (small close/plus/Aa) and clipped replace and
  replace-all, whose ink is wider than the em box. The generator now centres the 4x ink with
  a 1 px guard and clamps oversized glyphs. Seti ink is scaled to fill the row (`fit=True`).
- **Seti resolution is extension → language id → icon.** `cpp` is only listed under the
  theme's `languageIds`; reading just `fileExtensions` gave every `.cpp` the `_default`
  icon. Folders have no Seti definition in this theme; they use codicon `folder` /
  `folder-opened`.
- **`loadIconBitmap` must pick the asset by requested size, not DPI.** 24 px activity-bar
  icons were loading the 16 px PNG and stretching it (`pref` was DPI-only), which is why they
  looked soft and small. It now uses 32 px for `sizeDip >= 24` and caches by size.

**Scintilla**
- **`SCI_SETTEXT` requires NUL termination.** A `MapViewOfFile` view is not terminated: use
  `SCI_APPENDTEXT` with an explicit length when loading files.
- **Lexilla's `SciLexer.h` must precede Scintilla's on the include path.**
- **Scintilla must be built with RTTI** (`-fno-rtti` breaks `std::dynamic_pointer_cast`).
- **`SCI_SETREDRAW` does not exist in Scintilla 5.** Send `WM_SETREDRAW`.
- **Completion list colours come from `SCI_SETELEMENTCOLOUR` + `SC_ELEMENT_LIST*`.**
- **Diagnostics need one indicator per severity.** Scintilla stores one colour per indicator
  id, so errors use 8 and warnings 9; changing the colour mid-loop colours everything the same.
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
- **Ghost text must not be inserted into the document.** A preview inserted with
  `SCI_INSERTTEXT` pollutes undo, saves and LSP diagnostics. `GhostText` is a layered,
  click-through popup (`WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE`) positioned at
  `SCI_POINTXFROMPOSITION`; the text is rendered to a 32bpp DIB and converted to premultiplied
  alpha for `UpdateLayeredWindow`. Tab calls `SCI_INSERTTEXT` once, everything else hides it.
- **`ChatPanel` is a child to the right of the editor.** `computeLayout` subtracts
  `g_theme.chatWidth` into `contentRight`; every editor/tab/panel/scrollbar right edge uses it,
  and `paint()` excludes `l.chat` from the shell clip. The panel itself is GDI, like the
  terminal panel.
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

**Tab and editor model**
- **One Scintilla window per tab.** Never re-point a document with `SCI_SETDOCPOINTER`
  (that crashed).
- **`syncEditorVisibility()` enumerates real child windows**, and in split mode keeps *both*
  groups' active editors. A bookkeeping list leaves orphaned editors on top.
- **`newDocument()` must create a tab, never clear the current editor.** It used to
  `SCI_CLEARALL` the open document and drop the undo collection: clicking "New" looked like
  destroying the user's file. Regression check: `--demo-new` → `tabs=2`, `tab[0]` unchanged.

**Terminal (ConPTY)**
- **ConPTY output needs `STARTF_USESTDHANDLES`; input must NOT be redirected.** With no std
  handles the child writes to the parent console (`terminal_bytes=0`). With
  `hStdInput = inputRead` the child and ConPTY race for the same pipe and **every keystroke
  is lost** (`terminal_input` grew, nothing echoed: this is what made the terminal look
  "completely unusable"). The working combination is `hStdInput = nullptr` plus stdout/stderr
  piped.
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

**LSP**
- **clangd from LLVM-MinGW rejects `--stdio`.** Launch it with no arguments (upstream speaks
  LSP over stdio by default).
- **Diagnostics arrive asynchronously**: pump on a 40 ms timer (id 9) and match the URI
  against the active file before drawing.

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
  19 ghost idle/demo, 20 inline chat demo, 21 ghost demo.
- Everything is committed on `master`; the working tree is expected to be clean.

## Measured numbers (this machine, 4 GB RAM)

| What | Value |
|---|---|
| Idle, Task Manager "Memory" (private working set) | **~31 MB** |
| Idle, total working set (includes shared DLL pages) | ~52–57 MB |
| Panel open with two `cmd` sessions + clangd | 57 MB private / 82 MB total WS |
| Chrome repaint, whole surface | **7.0–7.1 ms** (GDI text 6.99, DirectWrite 7.12) |
| 60 fps budget | 16.67 ms — chrome alone is 42% |
| Large file (50 MB) | ~115 MB working set, ~230 ms open |
| `NIGHTCODE_GDI=1` | −21 MB |

The 30-something MB the user sees in Task Manager is the *private* working set, not the
total: `Get-Counter '\Process(NightCode)\Working Set - Private'` reports 30.1 MB while
`WorkingSet64` is 51.9 MB. It is flat over time (no leak); the rest is Scintilla + Lexilla +
Direct2D/DirectWrite plus pages shared with system DLLs.

## Known limitations (do not pretend these work)

- Split sash is drawn but **not draggable**; split ratio is fixed at 50%.
- Terminal: **no split panes** (`Split Terminal` is not implemented; `+` creates a new
  session instead), **no shell integration** (title is always `cmd`), **no sixel/alt-screen
  mouse reporting**, and **no session restore**. Scrollback is 1000 lines per session and is
  not reflowed when the panel narrows (history is truncated to the new column count).
- Panel: **Output / Debug Console / Ports are empty placeholders** (Problems is real, backed by
  clangd diagnostics). The find widget searches with `std::wregex` ECMAScript; there is no
  preserve-case, no search history and no "search selection".
- Right-click follows VS Code's Windows default `copyPaste`; Shift+right-click does not open a
  context menu yet.
- LSP completion is basic (`SCI_AUTOCSHOW` over labels, no filtering/snippets); diagnostics
  are tracked for the reported file, not per tab.
- Line height ratio (1.35) is in tokens but unapplied (see Scintilla rule above).
- No session restore, no quick-open (Ctrl+P).
- Menus: the **Run menu is omitted** (there is no debugger/task runner to back it), so the
  title bar shows 文件/编辑/选择/视图/转到/终端/帮助 rather than VS Code's eight menus. The
  command centre is a static search box plus the current file name, not the full command
  centre.
- Find: `Ctrl+F` / `Ctrl+H` are real overlays with all-match highlighting, `1 of N`, replace
  one/all and Scintilla-backed search. `Ctrl+F` always opens/focuses (it does not close the
  widget); Escape or the close button hide it. Regex uses Scintilla's C++11 engine, so
  replacement backreferences are Scintilla's `\1` syntax.
- Formatting: **Format Document only** (`Shift+Alt+F`), through clangd, C/C++ only. There is
  no Format Selection / range formatting and no formatter for other languages.
- Languages: **C/C++ is the only lexer** (`.c/.cc/.cpp/.cxx/.h/.hpp/.hxx/.hh`). Every other
  extension opens as plain text; Seti icons may still show a type icon, but there is no
  syntax highlighting or language server for it.
- AI/Copilot: **parked frontend shell only** — right chat sidebar (`ChatPanel`), inline chat
  (`InlineChat`) and ghost text (`GhostText`) all render, but replies are mock strings. Do not
  extend it or wire a backend unless asked. No network client, auth, streaming or model picker
  is wired. The MIT Copilot Chat extension is TypeScript for the VS Code host and does not
  provide reusable native assets.
- Animation is not implemented. The renderer is immediate-mode D2D into a window DC: no
  back buffer, no vsync, no dirty-rect tracking. Any animation work should start with a frame
  clock + offscreen chrome bitmap + dirty rects, not with per-frame full repaints (see
  `docs/status.md`).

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
- `docs/prototype-report.md` — measured numbers and early gotchas.
- `docs/vscode-design-tokens.md` — the token extraction, superseded by `themes/tokens.json`.
- `docs/notepad4-feature-spec.md` — behaviour to match for find/replace/undo.
- `docs/highlight-autocomplete-and-vscode-look.md` — why the theme pipeline looks like this.
