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
src/findbar.*         Find / replace / goto overlay (top-level popup window)
src/menupopup.*       Themed popup menu (replaces TrackPopupMenu)
src/palette.*         Command palette model: fuzzy scoring + filtering (unit tested)
src/terminal.*        VT interpreter (VtScreen) + ConPTY process (Terminal)
src/terminalpanel.*   GDI child window that draws the VtScreen
src/lsp.*             LSP client: JSON-RPC framing, clangd process, diagnostics/completion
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

2. **Every geometry value comes from `themes/tokens.json`.** 51 metrics + 36 colours, each
   with a `file:line` from VS Code **1.104.0** (`f220831`, 2025-09-09). Infered values are
   marked `inferred` in their `source` field — keep that honesty. Read them through `Theme`;
   never add a layout constant to C++. The only allowed literals are inside `paintWelcome`,
   which is NightCode's own screen, not a VS Code one.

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
  `--demo-wrap`, `--demo-terminal`, `--demo-palette`, `--demo-split`, `--demo-new`.
  Add one whenever you add a feature that is otherwise hard to reach without keyboard input
  (synthetic keys need a foreground window, which the test environment rarely has).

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
  and the clip region subtracts the editor. Shell overlays drawn *inside* the editor rect
  (command palette) must be punched back out of that clip via `paletteBounds()`.
- **`InvalidateRect` must be narrow.** A full-window invalidate on every `SCN_UPDATEUI`
  repainted everything on every scroll line; status bar + scrollbar only now.
- **Resizing a Scintilla child does not always repaint it** — invalidate it after
  `SetWindowPos` in `layoutChildren()`, or the area comes back black.

**Tab and editor model**
- **One Scintilla window per tab.** Never re-point a document with `SCI_SETDOCPOINTER`
  (that crashed).
- **`syncEditorVisibility()` enumerates real child windows**, and in split mode keeps *both*
  groups' active editors. A bookkeeping list leaves orphaned editors on top.
- **`newDocument()` must create a tab, never clear the current editor.** It used to
  `SCI_CLEARALL` the open document and drop the undo collection: clicking "New" looked like
  destroying the user's file. Regression check: `--demo-new` → `tabs=2`, `tab[0]` unchanged.

**Terminal (ConPTY)**
- **ConPTY needs `STARTF_USESTDHANDLES` pointing at the pipe ends *and* the pseudo console
  attribute.** Without the handles the child writes to the parent console: `terminal_bytes=0`.
- **An unterminated OSC swallows the stream.** Abandon the `ESC ]` state on any ESC that is
  not ST, otherwise the panel stays blank forever.
- **The panel needs its own pump timer** (30 ms, timer id 7), armed when it is shown.

**LSP**
- **clangd from LLVM-MinGW rejects `--stdio`.** Launch it with no arguments (upstream speaks
  LSP over stdio by default).
- **Diagnostics arrive asynchronously**: pump on a 40 ms timer (id 9) and match the URI
  against the active file before drawing.

## State that is easy to get wrong when resuming

- Editor group state lives in `g_tabs[i].group`, `g_activeGroup`, `g_groupActive[2]`, with
  the invariant `g_groupActive[g_activeGroup] == g_activeTab` and
  `g_editor == g_tabs[g_activeTab].editor`. `layoutChildren()` positions *both* groups.
- Timers: 1 diag/demo, 2 find demo, 3 search demo, 5 wrap demo, 6 palette demo, 7 terminal
  pump, 8 terminal demo, 9 LSP pump, 11 late diag, 12/13 split demo, 14 frame bench,
  15 new-document demo.
- Everything is committed on `master`; the working tree is expected to be clean.

## Measured numbers (this machine, 4 GB RAM)

| What | Value |
|---|---|
| Idle working set | ~80 MB (85 MB with split + terminal + clangd) |
| Chrome repaint, whole surface | **7.0–7.1 ms** (GDI text 6.99, DirectWrite 7.12) |
| 60 fps budget | 16.67 ms — chrome alone is 42% |
| Large file (50 MB) | ~115 MB working set, ~230 ms open |
| `NIGHTCODE_GDI=1` | −21 MB |

## Known limitations (do not pretend these work)

- Split sash is drawn but **not draggable**; split ratio is fixed at 50%.
- Terminal banner shows GBK mojibake because `cmd.exe` prints it before `chcp 65001` lands.
- LSP completion is basic (`SCI_AUTOCSHOW` over labels, no filtering/snippets); diagnostics
  are tracked for the reported file, not per tab.
- Line height ratio (1.35) is in tokens but unapplied (see Scintilla rule above).
- No session restore, no quick-open (Ctrl+P), no terminal tabs, no scrollback.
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
