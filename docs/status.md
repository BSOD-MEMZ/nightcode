# NightCode — status and handoff

Snapshot for a fresh session. Read `AGENTS.md` first for the rules; this file is the state.

Last updated after the bottom-panel rewrite: VS Code-style panel title bar, multi-session
terminal, terminal find, scrollback, mouse selection, and the ConPTY fixes that made the
terminal actually usable.

## What works

| Area | State | How it is verified |
|---|---|---|
| Win32 shell, D2D chrome, DirectWrite UI text | ✅ | runs, `--diag` |
| Scintilla editor, Lexilla C/C++ highlighting (other files plain text) | ✅ | `--diag` style dump, `lexer=null` for README.md |
| VS Code theme JSON loading (colours + tokenColors) | ✅ | `tests/theme_test.cpp` |
| Design tokens from VS Code 1.104.0 (`themes/tokens.json`) | ✅ 69 metrics / 55 colours | `python -c json.load` |
| Explorer with Seti icons, 22 px rows, hover, wheel, scrollbar | ✅ | screenshot + child probe |
| Multi-tab (one Scintilla window per tab) | ✅ | `--diag` tab list |
| New tab (Ctrl+N / menu / palette) | ✅ | `--demo-new` → `tabs=2`, `tab[0]` unchanged |
| Split view, two groups, per-group tab strips (Ctrl+\\) | ✅ | two children visible; collapse verified |
| Find / replace / goto overlay (all-match highlight, `1 of N`, replace one/all, Ctrl+F/H/G) | ✅ | `--demo-find`, end-to-end replace → `gamma beta gamma` |
| Find in files (8-worker mmap) | ✅ | `tests/search_test.cpp`, `--demo-search` |
| Format Document (Shift+Alt+F via clangd, one undo step) | ✅ | `int main(){...}` → clangd-formatted, clipboard proof |
| Command palette (Ctrl+Shift+P, EN+ZH, owned popup + real EDIT) | ✅ | `tests/palette_test.cpp`, `--demo-palette`, command-centre click |
| Copilot frontend shell: right chat sidebar, Ctrl+I inline chat, caret ghost text | ✅ mock | `--demo-chat`, `--demo-inline`, `--demo-ghost` |
| Menu bar (VS Code 1.104 order + 35 px row + `文件(F)` mnemonics + command centre) | ✅ | screenshot, `NC_MenuPopup` PrintWindow |
| **Bottom panel: 问题 / 输出 / 调试控制台 / 终端 / 端口** | ✅ | screenshot, `--demo-terminal` |
| **Panel title bar metrics** (35 px, 11 px uppercase tabs, 10 px padding, 1 px inset active border, 22 px action icons, 1 px panel border) | ✅ | `themes/tokens.json` sources |
| **Problems view** (clangd errors/warnings, icon colours, `Ln, Col`, click to jump) | ✅ | screenshot, 1 real error in `main.cpp` |
| **Terminal sessions** (120 px tab list, 22 px rows, active left bar, kill/clear/new, Ctrl+PageUp/PageDown) | ✅ | `--demo-terminal`, diag `terminal_sessions` |
| **Terminal scrollback** (1000 lines/session, wheel, scrollbar, stays put while output arrives) | ✅ | `for /l %i in (1,1,40) do @echo line-%i` + wheel |
| **Terminal mouse** (click focus, drag select, double-click word, right-click copyPaste) | ✅ | selection screenshot + clipboard read |
| **Terminal find** (Ctrl+F, 419 px widget, count `1 / 11`, prev/next, Aa/ab/.*, whole scrollback) | ✅ | `--demo-terminal-find`, screenshot |
| **Panel maximise/restore and draggable 4 px sash** | ✅ | panel rect h 220 ↔ 474, drag to 300 |
| UTF-8 terminal output and banner (nested cmd + `chcp 65001`) | ✅ | Chinese banner renders correctly |
| LSP via clangd: diagnostics, completion, F12 definition | ✅ | `tests/lsp_test.cpp` |
| i18n (en / zh, follows Windows UI language) | ✅ | static_assert on table size |

## Editor find, command palette and menus (2026-11-29)

- **Ctrl+F / Ctrl+H** open `src/findbar.cpp`: a 419 px VS Code-shaped widget anchored to the
  editor's top-right, with a real `EDIT` (IME/caret), codicon toggles, `1 of N`, prev/next,
  replace/replace-all and a close button. Search uses Scintilla's **target search**
  (`SCI_SETTARGETRANGE` + `SCI_SEARCHINTARGET`) directly on the document buffer — no copy, no
  extra thread, O(n) per keystroke and debounced 60 ms. All matches are highlighted with
  indicator 10 (`INDIC_ROUNDBOX`), capped at 20 000; the selection is the current match.
  Replace-all runs in one undo group in reverse order so earlier offsets stay valid.
- **Why the widget was invisible before**: it is an owned `WS_POPUP` window, not a child. Any
  child overlaying the Scintilla editor is covered by the editor or erased by the D2D DC
  target; the shell's manual clip cannot fix it. The palette (`src/quickpick.cpp`) uses the
  same pattern. `--demo-palette` and the title-bar command centre both open it.
- **Menus** now follow VS Code 1.104: 35 px title-bar row, 13 px labels, 26 px rows, 2em
  padding, 4 px row inset + radius, `#252526` background, `#454545` separators,
  `#0078D4` selection, grey right-aligned keybindings. Chinese titles carry mnemonics
  (`文件(F)`); the command centre is a 22 px rounded search box with the current file name and
  opens the palette. The Terminal menu is real (toggle/new/next/previous/kill/clear/maximise).
  The Run menu is intentionally absent (no debugger/task runner).
- **Alignment pass**: dropdowns now open at the menu title's left edge (not the click x),
  menu labels are inset inside their padded hit boxes, and the quick input is centred on the
  workbench window instead of the editor area. Hover is tracked for menu titles, tabs and
  their close buttons, activity-bar icons, the command centre and all three scrollbars;
  `TrackMouseEvent(TME_LEAVE)` clears it when the cursor leaves. GDI corners use the ellipse
  diameter (`radius * 2`) and popup borders are stroked with `RoundRect`, so the mixed
  square-border/rounded-region look is gone.

## Formatting and icons (2026-11-29)

- **Shift+Alt+F / Edit → Format Document** sends `textDocument/formatting` to the
  already-running clangd (no second formatter binary, no formatter process on startup), then
  applies the returned `TextEdit[]` in one `SCI_BEGINUNDOACTION`/`SCI_ENDUNDOACTION` group,
  sorted by descending start so offsets stay valid. `didChange` is pushed first so clangd
  formats the current unsaved text, and again afterwards to refresh diagnostics. C/C++ only;
  other file types report "no formatter available".
- **Icons** are re-rasterised at 4x and LANCZOS-downsampled. Rendering the codicon font
  directly at 16 px was hinting glyphs down to 9–10 px (the "small icons" complaint) and
  clipped replace/replace-all, whose ink is wider than the em box. Ink is now centred with
  a 1 px guard and clamped instead of clipped. Seti glyphs are scaled to fill the 16 px row
  (`fit=True`), and the Seti theme's `languageIds` are loaded so `.cpp` gets the blue C++
  icon instead of `_default`: extension → language id → icon, exactly VS Code's resolution
  order. Folders use the codicon folder / folder-opened glyphs because this Seti theme has
  no folder definition.

## Copilot frontend shell (parked, 2026-11-29)

> **Parked by request.** The shell is intentionally left in the tree as a half-finished
> feature; do not extend it or wire a backend unless asked. Its mock replies are not a
> model.

The MIT `microsoft/vscode-copilot-chat` repository cannot supply a reusable frontend: it is
a TypeScript extension (`"main": "./dist/extension"`, `engines.vscode ^1.115`) and the chat
view itself lives in VS Code core's DOM. There are no chat HTML/CSS assets in the repo (the
only webview is the old completions suggestions panel), and NightCode bans WebView2. So the
shell is native:

- **`ChatPanel`** — 300 px right sidebar docked under the menu bar, header (Copilot icon,
  new chat, close), message list with user bubbles and assistant rows, context chip for the
  current file, multiline composer with placeholder and send button. Enter sends; Shift+Enter
  newlines. Replies are `ChatMockReply` after a 450 ms timer.
- **`InlineChat`** — owned 460×190 popup at the caret (Ctrl+I), input on top and response
  below, Close/Esc restores the editor. Reply is `InlineChatMockReply`.
- **`GhostText`** — a click-through layered popup at the caret draws dim text without touching
  the document or undo. Tab inserts, any other key/Esc/scroll dismisses. Mock suggestions:
  `std::` → `vector<int>`, `ret` → `urn 0;`, `for`/`if` → statement openings.
- Tokens: `chatWidth=300`, `chatHeaderHeight=35`, `chatInputHeight=110`, `chatPadding=12`
  (all marked inferred; VS Code's chat CSS is not in the sparse checkout).

The backend hook is deliberately absent: no HTTP, auth, streaming or model picker. The UI is
ready for an OpenAI-compatible `POST /v1/chat/completions` implementation; that is a separate
change with its own key handling.

## Why the terminal used to be unusable (fixed)

Three independent bugs, each enough on its own:

1. **Mouse**: the panel is a custom child window; `DefWindowProc` does not move focus on
   click, so typing kept going to the editor. `WM_LBUTTONDOWN` now calls `SetFocus`.
2. **Input was swallowed by ConPTY**: `STARTF_USESTDHANDLES` pointed the child's stdin at the
   same pipe that `CreatePseudoConsole` reads. The child and ConPTY raced for every byte and
   the shell lost. Fix: `hStdInput = nullptr`, stdout/stderr still piped. Diagnostic:
   `terminal_input` grew while `terminal_bytes` stayed frozen.
3. **The shell was not UTF-8 and its first paint could be wiped**: `chcp 65001` sent as input
   made ConPTY re-render the buffer on the code page change, with the cursor at home. The
   shell now starts as `cmd /k "chcp 65001>nul & cmd"`; the inner cmd inherits code page
   65001, so both the banner and all output are UTF-8.

Every session also owns a kill-on-close job object, because the interactive shell is now a
grandchild (`cmd -> cmd`): killing a session drops two `cmd.exe` processes, not one.

## Memory: what the 30-something MB means

Task Manager's "Memory" column is the **private working set**. Measured with
`Get-Counter "\Process(NightCode)\Working Set - Private"`:

```
idle, no panel:                 31.5 MB private / 56.5 MB total working set
panel + 2 sessions + clangd:    56.9 MB private / 82.3 MB total working set
```

The private number is flat over time (measured at 1 s and 10 s: no leak). The extra ~25 MB in
the total is pages shared with system DLLs, plus Scintilla/Lexilla code pages; it is not
duplicated heap. The project target is 50–90 MB idle, so the current build is at the low end.
The remaining floor is Scintilla + Lexilla + Direct2D/DirectWrite; `NIGHTCODE_GDI=1` trims
roughly another 20 MB by dropping DirectWrite from the editor.

## Known bugs / limitations

| Item | Detail |
|---|---|
| No terminal split panes | `+` creates a new session (new tab), not a side-by-side split; VS Code's Ctrl+Shift+5 is not implemented |
| No shell integration | Tab title is always `cmd`; no cwd/command decorations, no task detection |
| Output / Debug Console / Ports | Empty placeholder bodies; only Problems and Terminal have content |
| Scrollback reflow | 1000 lines per session; resizing truncates history to the new column count instead of reflowing |
| Terminal context menu | Right-click is copyPaste (VS Code's Windows default); Shift+right-click does not open a menu |
| Find | `std::wregex` ECMAScript; no preserve-case, no history, no "search selection" |
| Right pane in the 1.147 UI | This build follows 1.104's 35 px flat panel title, not 1.147's rounded redesign |
| Split sash (editor) | Still drawn but not draggable; split ratio fixed at 50% |
| LSP completion | `SCI_AUTOCSHOW` over raw labels; no filtering, snippets, or detail column |
| Diagnostics | Kept for the reported URI; Problems lists all reported files but the squiggles only apply to the active file |
| Line height | 1.35 ratio is in tokens; `SCI_SETEXTRAASCENT/DESCENT` is ignored by this Scintilla build |
| Session restore / quick open | Not implemented |
| Copilot backend | Shell only: mock replies, no network/auth/streaming/model picker |
| Copilot rendering | Plain-text messages; no markdown, code-block highlighting or tool cards |
| Ghost suggestions | Deterministic mock (`std::`, `ret`, `for`, `if`); not model output |
| Animation | Not implemented; renderer is immediate-mode D2D into a window DC |

## Terminal internals worth knowing

- `VtScreen` (`src/terminal.cpp`) holds the visible grid plus a bounded `deque` of history
  lines and the OSC 0/2 title. `lineCell()`/`lineText()` address history then the visible
  grid; `scrolledLines()` lets a scrolled-up view stay on the same text while output arrives.
- `Terminal` owns the ConPTY, reader thread, and a 300–400 ms "suppress the post-resize
  re-render" window. `resize()` calls `ResizePseudoConsole` only when the cell count changes.
- `TerminalPanel` is one GDI window: offscreen `BitBlt`, header, session list, terminal grid,
  scrollbar, find widget. It owns all mouse/keyboard handling, so the shell only docks it.
- The find widget is a real `EDIT` child (IME/caret for free) with codicon toggles and count
  painted around it; EN_CHANGE re-runs the search over the whole scrollback (limit 20000).
- The session list is hidden with one session (VS Code `tabs.hideCondition: singleTerminal`);
  the title bar then shows the single session as a pill.

## Where the code is

| Concern | File |
|---|---|
| Shell, layout, tabs/split, explorer, status bar, scrollbars | `src/main.cpp` |
| Panel window, title bar, sessions, find, selection | `src/terminalpanel.cpp` |
| VT parser + scrollback + title + ConPTY | `src/terminal.cpp` |
| Command palette model | `src/palette.cpp` |
| LSP client | `src/lsp.cpp` |
| Theme + token loading | `src/theme.cpp`, `themes/tokens.json` |
| Strings | `src/i18n.cpp` (positional table, static_assert) |
| Icon rasteriser | `tools/make-icons.py` (codicon + seti, 6 colour variants) |

## Design notes from this round

- **Panel title metrics** are VS Code 1.104: 35 px, 1 px `panel.border` on top, 11 px
  uppercase labels, 2 px×10 px padding, 1 px active indicator inset 10 px and 6 px above the
  bottom edge, 22 px action buttons (16 px icon), 1 px × 16 px separator before
  maximise/close. Terminal session list: 120 px wide, 22 px rows, 1 px
  `terminal.tab.activeBorder` on the active row's left edge.
- **Terminal find metrics**: 419 px wide, 4 px padding, 20×20 buttons with 3 px gaps, 73 px
  result column, 13 px input font, placeholder "Find". Enter = previous, Shift+Enter = next
  (VS Code's inverted binding for the terminal).
- **Icons** are still baked PNGs because DirectWrite cannot see `AddFontMemResourceEx`
  fonts. `make-icons.py` now emits `normal`, `muted`, `active`, `red`, `yellow`, `blue`
  variants so the Problems list can use the real severity colours without hand-drawing.

## Suggested next steps

1. Terminal split panes (two grids side by side, resize both ConPTYs, split annotation in
   the tab list).
2. Right-click context menu for the terminal (Copy / Paste / Select All / Clear / Kill).
3. Session rename (F2 on the tab list) and per-session colour/icon, like VS Code.
4. Output channel + Debug Console wiring, so those panel tabs stop being placeholders.
5. Drag the editor split sash (ratio state in `Layout`, clamp 20–80%).
6. `Ctrl+P` quick open over the workspace file list (palette model already scores).
