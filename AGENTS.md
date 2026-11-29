# AGENTS.md

Guidance for coding agents working in this repository.

## What this project is

NightCode is a **Windows-native code editor** written in C++20 against the raw Win32 API.
It targets a VS Code-like editing experience at Notepad4-class memory use, because the
primary development machine has 4 GB of RAM.

Hard constraints — do not violate these without asking:

1. **No Electron, no Chromium, no WebView2.** Not even for one panel.
2. **No Qt.** It has been explicitly rejected.
3. **No .NET in-process.** A helper process is acceptable if it is optional and off by default.
4. **Idle working set must stay in the 50–80 MB range.** Anything above 100 MB idle is a bug.
5. **No GPL code.** Notepad++ is GPL-3.0: read it for behaviour, never copy from it.

## Architecture

```
src/main.cpp    Win32 shell: window, Direct2D chrome, Scintilla setup, commands
src/theme.*     Theme model; loads VS Code theme JSON (colors + tokenColors)
src/syntax.hpp  Lexilla style id -> TokenRole mapping
src/i18n.*     String table (en/zh), follows the Windows UI language
src/json.hpp    Minimal JSON parser (no dependencies)
src/search.*    Multithreaded "find in files" engine
tests/          Standalone checks, built and run by tests/run.ps1
themes/         *.json colour themes, including tokens.json (design tokens)
docs/           Design and implementation notes; read docs/ before big changes
```

The single most important design decision: **VS Code themes speak TextMate scopes,
Lexilla speaks numeric style ids.** `syntax.hpp` maps ids to a small `TokenRole` enum and
`theme.cpp` maps scope prefixes to the same enum. Either side can change independently, and
any VS Code colour theme JSON works unchanged. Keep this seam intact.

## Build

```powershell
winget install MartinStorsjo.LLVM-MinGW.UCRT   # clang + UCRT, no MSVC required
.\fetch-deps.ps1                               # Scintilla + Lexilla sources
.\build-editor.ps1                             # static lib (~1 min, cached)
.\build.ps1                                    # NightCode.exe (~4 s)
```

Run `.\build.ps1 -Debug` for an unoptimised build, `.\build.ps1 -Clean` to drop app outputs.
`NIGHTCODE_GDI=1` switches text rendering from DirectWrite to GDI (−21 MB working set).

## Testing

```powershell
.\tests\run.ps1        # builds and runs every tests\*_test.cpp
```

There is no framework: tests are plain `main()` programs that return non-zero on failure.
Every non-trivial pure function (colour parsing, scope mapping, search matching, layout
maths) should have one. UI behaviour is checked manually with `--demo` and `--diag`.

`--diag` writes `build\nightcode-diag.txt` containing the attached lexer, every style's
fore/back colour, and the style ids assigned to the first lines. Use it whenever colours
look wrong — it answers "is this a theme bug or a lexer bug" immediately.

## Rules that have already caused bugs

- **`#RRGGBB` has three channels, not four.** Reading `h[6]`/`h[7]` off a 6-digit colour
  silently made every token black. Any hex parser needs a test with both 6- and 8-digit input.
- **`SCI_SETTEXT` requires NUL termination.** A `MapViewOfFile` view is not terminated, so
  file loading must use `SCI_APPENDTEXT` with an explicit length.
- **Lexilla's `SciLexer.h` must precede Scintilla's on the include path.** Both packages ship
  one; the wrong order yields stale style ids.
- **Scintilla must be built with RTTI.** `-fno-rtti` breaks `std::dynamic_pointer_cast` in
  `EditModel.cxx`.
- **`SCI_SETREDRAW` does not exist in Scintilla 5.** Send `WM_SETREDRAW` instead.
- **Completion list colours come from `SCI_SETELEMENTCOLOUR` + `SC_ELEMENT_LIST*`**, not from
  the autocomplete style.
- Notepad4's prebuilt `libscintilla.a` is **not** linkable: it references Notepad4-internal
  symbols. Always build from the upstream sources in `third_party/`.
- **Chrome must be drawn through a DC render target, not an HWND render target.** An HWND
  target presents a whole-surface swap chain, which paints over the Scintilla child and makes
  its scrollbar flicker. ID2D1DCRenderTarget::BindDC respects WS_CLIPCHILDREN.
- **Use T(nc::Str::...) for every user-visible string**, never a bare literal.
- **Never draw an icon by hand.** Chrome glyphs come from codicon.ttf and file types from
  Seti + `vs-seti-icon-theme.json`; `tools/make-icons.py` rasterises them. If an icon is
  missing, add the mapping, do not invent a shape.
- **One Scintilla window per tab.** Switching must only swap `g_editor` + `ShowWindow`;
  never re-point a document with `SCI_SETDOCPOINTER` (that is what crashed the first attempt).
- **`syncEditorVisibility()` enumerates real child windows** rather than a bookkeeping list,
  because an orphaned editor silently sits on top of the active document.
- **Geometry comes from `themes/tokens.json`**, which is measured from VS Code **1.104.0**
  (`f220831`, 2025-09-09) and carries a `file:line` for every value. Do not add layout
  constants to C++: add the metric to tokens.json and read it through `Theme`.
- **Do not copy Notepad4's SCFIND_* values.** Its patched Scintilla renumbers the flags
  (`WORDSTART/REGEXP/POSIX/CXX11REGEX` = `0x10/0x20/0x40/0x80`) while upstream uses
  `0x00100000+`. NightCode must always use the upstream values from `third_party/`.

## Conventions

- C++20, `-fno-exceptions` is **not** used; do not add exceptions to hot paths either.
- Prefer `std::string`/`std::wstring` over raw buffers; convert at the API boundary with
  `widen`/`narrow` and UTF-8.
- Win32 calls return codes are checked only where failure is actionable; do not add
  `assert`-style noise to message handlers.
- All user-visible strings are English in code, Chinese in docs. Keep docs in `docs/`.
- Logical pixels go through `S()` (dpi scale) and `D()` (logical → DIP for Direct2D).
  Never hardcode device pixels.
- Spacing comes from `Theme::spacingUnit` (4 px grid). A 7 px or 13 px gap is a bug.
- Commit messages: `area: imperative summary` (e.g. `search: add threaded find-in-files`).

## Where to look first

- `docs/prototype-report.md` — measured numbers and the gotchas that cost real time.
- `docs/vscode-design-tokens.md` — every metric and colour, with the VS Code source location.
- `docs/notepad4-feature-spec.md` — behaviour to match for find/replace/undo.
- `docs/highlight-autocomplete-and-vscode-look.md` — why the theme pipeline looks like this.
