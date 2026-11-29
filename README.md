# NightCode

A Windows-native code editor: **pure Win32 + Scintilla + Direct2D**. No Electron, no
Chromium, no Qt, no .NET. 4.4 MB single executable, ~50 MB idle with GDI text rendering.

The target is a VS Code-like editing experience at Notepad4-class memory, because the
primary development machine has 4 GB of RAM.

![NightCode](docs/img/nightcode-prototype.png)

## What works

| Area | Status |
|---|---|
| Native Win32 window, Direct2D chrome (activity bar, sidebar, tab strip, status bar) | ✅ |
| Scintilla 5.6.9 + Lexilla 5.5.5 text engine (125 lexers compiled in) | ✅ |
| Syntax highlighting driven by real VS Code theme JSON (`colors` + `tokenColors`) | ✅ |
| Autocomplete (`SCI_AUTOCSHOW`) with document words + keywords, themed popup | ✅ |
| Multi-cursor: `Ctrl+D` add-next-occurrence, built on Scintilla selections | ✅ |
| Find / Replace / Go to line overlay (`Ctrl+F` / `Ctrl+H` / `Ctrl+G`) with case, whole-word, regex toggles, match counts, wrap-around | ✅ |
| Find in files (`Ctrl+Shift+F`): 8-thread engine, mmap, 3 hits in 1 ms on the sample | ✅ |
| New / Open / Save / Save As, dirty tracking, save points | ✅ |
| Undo / redo, cut/copy/paste, select-all (Scintilla native bindings) | ✅ |
| Open Folder + explorable file tree (chevrons, MDL2 icons, click to open) | ✅ |
| Menu bar: File / Edit / Selection / View / Go / Help with working commands | ✅ |
| Welcome page with the "25時、Nightcodeで。" slogan | ✅ |
| Large files (>20 MB): document created with `SC_DOCUMENTOPTION_STYLES_NONE`, no style array | ✅ |
| Chinese / English UI, follows the Windows display language, switchable | ✅ |
| Multiple tabs, one Scintilla window per tab (Notepad++ model), Ctrl+W / Ctrl+Tab | ✅ |
| Real VS Code icons: codicon.ttf for chrome, Seti font + official theme JSON for file types | ✅ |
| Design tokens pinned to VS Code 1.104.0 (Sept 2025), loaded from themes/tokens.json | ✅ 51 metrics / 36 colours |
| Tokenised: activity bar (48/24/indicator), pane header (22/11), list rows (22), tree indent (8), twisty/icon/gap (16/16/4), tab (35/22, padding 10, min/max 50/160, close 16, border 1), status bar (22/12/5/7), scrollbar (14/12/10/20/2/r0) | ✅ |
| Still hardcoded: the welcome page only — it is NightCode's own screen, not VS Code CSS | ✅ by design |
| Line height ratio 1.35 is in tokens but unapplied: Scintilla 5.6.9 ignores extra ascent/descent here | ⚠️ |
| Shell-drawn editor scrollbar (14 px, theme slider, no arrows) | ✅ |
| Command palette (Ctrl+Shift+P, fuzzy, matches EN and ZH labels) | ✅ |
| Interactive terminal (ConPTY, VT subset) — Ctrl+` | ✅ |
| LSP client: clangd diagnostics, completion, F12 go-to-definition | ✅ |
| Split view: two editor groups, per-group tab strips — Ctrl+\ | ✅ |
| New tab creates its own document (never clears the open one) | ✅ |
| Session restore | ❌ next |

## Keyboard

| Keys | Action |
|---|---|
| `Ctrl+F` / `Ctrl+H` | Find / Replace |
| `Ctrl+G` | Go to line |
| `F3` / `Shift+F3` | Find next / previous |
| `Ctrl+Shift+F` | Find in files (word under caret or selection) |
| `Ctrl+Shift+P` | Command palette |
| `` Ctrl+` `` | Toggle terminal panel |
| `Ctrl+\` | Split / unsplit the editor |
| `Alt+Z` | Toggle word wrap |
| `F12` | Go to definition (clangd) |
| `Ctrl+E` | Back to the explorer |
| `Ctrl+D` | Select next occurrence |
| `Ctrl+Space` | Force completion list |
| `Ctrl+S` / `Ctrl+Shift+S` / `Ctrl+O` / `Ctrl+N` | Save / Save As / Open / New |
| `Ctrl+Z` / `Ctrl+Y` | Undo / redo |

## Build

```powershell
winget install MartinStorsjo.LLVM-MinGW.UCRT   # clang + UCRT, no MSVC needed
.\fetch-deps.ps1                               # Scintilla + Lexilla sources (~3.5 MB)
.\build-editor.ps1                             # editor static lib, ~1 min (cached)
.\build.ps1                                    # NightCode.exe, ~4 s
.\tests\run.ps1                                # unit tests
.\build\NightCode.exe samples\demo.cpp
```

`NIGHTCODE_GDI=1` switches text rendering from DirectWrite to GDI: **−21 MB** working set,
slightly softer glyphs. `--demo`, `--demo-find`, `--demo-search` set up deterministic states
for screenshots; `--diag` dumps lexer and style state to `build\nightcode-diag.txt`.

## Measured

Win10 x64, same machine, same files (see `docs/prototype-report.md`):

| | NightCode (GDI) | NightCode (DirectWrite) | Notepad4 |
|---|---|---|---|
| idle | 50.3 MB / 32 ms | 71.5 MB / 45 ms | 50.4 MB / 45 ms |
| 5 MB file | 60.7 MB / 50 ms | 82.2 MB / 50 ms | 64.9 MB / 40 ms |
| 50 MB file | **115 MB** / ~230 ms | — | 114.2 MB / 46 ms |
| find in files, 3 hits | 1 ms | 1 ms | — |
| welcome page, idle | 65 MB | 85 MB | — |

## Layout

```
src/main.cpp    Win32 shell, Direct2D chrome, Scintilla setup, commands
src/findbar.*   Find / Replace / Go-to-line overlay
src/search.*    Multithreaded find-in-files engine
src/theme.*     Theme model, VS Code theme loader, colour parsing
src/syntax.hpp  Lexilla style id -> token role mapping
src/json.hpp    Minimal JSON parser
tests/          Standalone test programs + runner
themes/         dark_plus.json (VS Code theme), tokens.json (design tokens)
assets/fonts/   codicon.ttf, seti.ttf (converted from seti.woff), vs-seti-icon-theme.json
assets/icons/   generated PNGs, 16 and 32 px
docs/           Design notes, measurements, feature specs
```

## Design decisions

1. **VS Code themes speak TextMate scopes, Lexilla speaks style ids.** `syntax.hpp` maps ids
   to a small `TokenRole` enum; `theme.cpp` maps scope prefixes to the same enum. Any VS Code
   colour theme JSON works unchanged.
2. **No CSS engine.** Layout metrics and colours are plain data (`themes/tokens.json`),
   measured from VS Code's own CSS and TypeScript with file:line citations in
   `docs/vscode-design-tokens.md`. Direct2D draws the chrome; Scintilla draws the text.
3. **The UI thread never blocks.** Search runs on 8 workers and results are marshalled back;
   file loading uses `MapViewOfFile` + one `SCI_APPENDTEXT`.

## Licences

Scintilla and Lexilla are HPND (permissive, commercial use allowed; keep the notices).
NightCode's own code is independent. Notepad++ is GPL-3.0 and was used **only** as a
behavioural reference — see `docs/notepad4-feature-spec.md`.
