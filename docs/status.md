# NightCode — status and handoff

Snapshot for a fresh session. Read `AGENTS.md` first for the rules; this file is the state.

Last updated after the "New clears the open file" fix (`--demo-new` regression hook).

## What works

| Area | State | How it is verified |
|---|---|---|
| Win32 shell, D2D chrome, DirectWrite UI text | ✅ | runs, `--diag` |
| Scintilla editor, Lexilla C/C++ highlighting | ✅ | `--diag` style dump |
| VS Code theme JSON loading (colours + tokenColors) | ✅ | `tests/theme_test.cpp` |
| Design tokens from VS Code 1.104.0 (`themes/tokens.json`) | ✅ 51 metrics / 36 colours | `python -c json.load` |
| Explorer with Seti icons, 22 px rows, hover, wheel, scrollbar | ✅ | screenshot + child probe |
| Multi-tab (one Scintilla window per tab) | ✅ | `--diag` tab list |
| **New tab (Ctrl+N / menu / palette)** | ✅ fixed | `--demo-new` → `tabs=2`, `tab[0]` unchanged |
| Split view, two groups, per-group tab strips (Ctrl+\) | ✅ | two 399x462 children visible; collapse verified |
| Find / replace / goto overlay | ✅ | `--demo-find` |
| Find in files (8-worker mmap) | ✅ | `tests/search_test.cpp`, `--demo-search` |
| Shell-drawn vertical + horizontal scrollbars, explorer scrollbar | ✅ | screenshot |
| Word wrap (Alt+Z, refused above 8 MB / 200k lines) | ✅ | `--demo-wrap` → `wrap=1` |
| Command palette (Ctrl+Shift+P, fuzzy, EN+ZH matching) | ✅ | `tests/palette_test.cpp`, `--demo-palette` |
| Terminal (ConPTY, VT subset, Ctrl+`) | ✅ | `tests/terminal_test.cpp`, live capture |
| LSP via clangd: diagnostics, completion, F12 definition | ✅ | `tests/lsp_test.cpp`; indicator probe on exact range |
| i18n (en / zh, follows Windows UI language) | ✅ | static_assert on table size |

## Just fixed

**Clicking "New" wiped the open document.** `newDocument()` reused `g_editor` and sent
`SCI_CLEARALL` (undo collection off/on), so the file's buffer was replaced and the undo
history discarded — indistinguishable from data loss. It now creates a separate tab via
`createTabEditor()`, titles it `未命名` / `Untitled` (numbered when several are open), assigns
it to the focused group, and leaves the previous tab untouched.

Regression hook: `--demo-new` opens a file, waits 600 ms, calls `newDocument()`, writes diag.

```
tab[0] group=0 len=149381 title=main.cpp path=D:\Dev\nightcode\src\main.cpp
tab[1] group=0 len=0      title=未命名   path=
tabs=2
```

## Known bugs / limitations

| Item | Detail |
|---|---|
| Split sash not draggable | Layout fixed at 50%; `splitSashWidth` token exists, ratio does not |
| Terminal banner mojibake | `cmd.exe` prints the banner before `chcp 65001` applies (GBK read as UTF-8) |
| LSP completion | `SCI_AUTOCSHOW` over raw labels; no filtering, snippets, or detail column |
| LSP diagnostics | Kept for the reported URI, only drawn when it matches the active file |
| Line height | VS Code's 1.35 ratio is in tokens; `SCI_SETEXTRAASCENT/DESCENT` is ignored by this Scintilla build |
| No session restore / quick open / terminal tabs / scrollback | not implemented |
| Explorer tooltip, breadcrumbs, minimap | not implemented |
| Palette shows commands only | no file quick-open (`Ctrl+P`) yet |

## Rendering and animation (open design question)

Three renderers coexist:

- **Chrome**: Direct2D `ID2D1DCRenderTarget::BindDC` + DirectWrite, immediate into the paint
  DC. No back buffer, no `Present`, no vsync.
- **Editor**: Scintilla with `SC_TECHNOLOGY_DIRECTWRITE` (GDI via `NIGHTCODE_GDI=1`).
- **Terminal panel**: pure GDI (`FillRect` + `TextOutW`).

Measured with `NIGHTCODE_FRAME_BENCH=1` (300 forced synchronous frames):

```
two tabs + one editor : 7.123 ms/frame
split view            : 7.050 ms/frame
GDI text instead of DW: 6.990 ms/frame
```

A whole-chrome repaint costs ~7 ms of the 16.67 ms 60 fps budget, so per-frame full repaints
are not a viable animation strategy. Recommended path, in order:

1. **Offscreen chrome bitmap + dirty-rect tracking + QPC frame clock** (medium, no
   architecture change; ~2.8 MB for a 1100x640 surface). Enables sidebar/panel slides and
   opacity fades by repainting only the animated band.
2. **Chrome-only child window with `ID2D1HwndRenderTarget`** (larger change) for vsync and a
   real back buffer. It must not cover the editor area, or the original child-overdraw
   flicker returns.
3. **DirectComposition** (best quality, most work and GPU memory).

`WM_TIMER` is too coarse (15.6 ms granularity, low priority) to drive animation on its own.

## Where the code is

| Concern | File |
|---|---|
| Shell, layout, tabs/split, explorer, status bar, scrollbars | `src/main.cpp` |
| Command palette model | `src/palette.cpp` |
| Terminal VT parser + ConPTY | `src/terminal.cpp` |
| Terminal GDI window | `src/terminalpanel.cpp` |
| LSP client | `src/lsp.cpp` |
| Theme + token loading | `src/theme.cpp`, `themes/tokens.json` |
| Strings | `src/i18n.cpp` (positional table, static_assert) |

## Suggested next steps

1. Drag the split sash (ratio state in `Layout`, clamp 20–80%).
2. Animation groundwork: frame clock + offscreen chrome surface + dirty rects, then a pilot
   animation (sidebar `Ctrl+B` slide) with a measured per-frame cost.
3. `Ctrl+P` quick open over the workspace file list (the palette model already does the
   scoring; it needs a file provider).
4. Session restore: tabs, split state, cursor positions, explorer expansion.
