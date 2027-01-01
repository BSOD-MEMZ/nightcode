# NightCode

A Windows-native code editor: **pure Win32 + Scintilla + Direct2D**. No Electron, no
Chromium, no Qt, no .NET. 7.1 MB single executable, **~26 MB private working set on the
welcome page** (54 MB total working set; Task Manager's "内存" column shows the former).
Opening any file costs ~25 MB more, because Scintilla's DirectWrite text path creates a
D3D11 device; `NIGHTCODE_GDI=1` opens the same file at 28 MB private.

The target is a VS Code-like editing experience at Notepad4-class memory, because the
primary development machine has 4 GB of RAM.

![NightCode](docs/img/nightcode-prototype.png)

## What works

| Area | Status |
|---|---|
| Native Win32 window, Direct2D chrome (activity bar, sidebar, tab strip, status bar) | ✅ |
| Scintilla 5.6.9 + Lexilla 5.5.5 text engine (125 lexers compiled in) | ✅ |
| Syntax highlighting driven by real VS Code theme JSON (`colors` + `tokenColors`) | ✅ |
| Autocomplete (`SCI_AUTOCSHOW`): semantic LSP results when a server is running, otherwise document words + Lexilla keywords + standard-library vocabulary (Java JDK, Python stdlib, JS globals, Go/Rust/PHP APIs) | ✅ |
| HTML/XML completion: element names, attribute names (global + per-element), enumerated attribute values (input type, rel, crossorigin…), `</` closing-tag suggestions | ✅ |
| HTML/XML editing: `>` auto-closes tags (`<div>` → `<div></div>`), quote pairing/wrapping in attributes, void/self-closing/XML rules | ✅ |
| Hex viewer for binary files (auto-detected by extension/NUL bytes): virtual scrolling, 16/8/4-byte adaptive columns, ASCII gutter, thin scrollbar, read-only | ✅ |
| Image viewer for PNG/JPEG/GIF/BMP/ICO/TIFF/WebP: WIC decode, checkerboard transparency, fit/actual size, Ctrl+wheel or `+`/`-` zoom, drag pan, dimensions + zoom in the status bar | ✅ |
| Multi-cursor: `Ctrl+D` add-next-occurrence, `Ctrl+Shift+L` select-all-occurrences, `Ctrl+Alt+Up/Down` add cursor per line, `Shift+Alt+I` cursor at every selected line end, built on Scintilla selections | ✅ |
| Auto-closing brackets and quotes: `print(` → `print()`, overtype of the inserted closer, selection wrapping, Backspace removes an empty pair (VS Code `autoClosingPairs` rules, per-language) | ✅ |
| Editor context menu on right-click / `Shift+F10`: Go to Definition, Declaration, Type Definition, Implementations, References, Peek, Rename Symbol, Change All Occurrences, Format Document/Selection, Cut/Copy/Paste, Command Palette | ✅ |
| Symbol navigation through the language server: definition, declaration, implementation, type definition, references; Rename Symbol (F2) applies the server's WorkspaceEdit | ✅ when the server supports it |
| Hover (Quick Info) on mouse dwell or `Ctrl+K Ctrl+I`: the server's `textDocument/hover` markdown rendered in a VS Code-styled tooltip | ✅ |
| Find / Replace / Go to line overlay (`Ctrl+F` / `Ctrl+H` / `Ctrl+G`) with case, whole-word, regex toggles, all-match highlighting, `1 of N` counts, replace one/all, wrap-around | ✅ |
| Find in files (`Ctrl+Shift+F`): workspace-scoped, 8-thread engine, mmap; results are a file → match tree with the matched span highlighted and the `N results in M files` summary | ✅ |
| Commit graph (Source Control activity item / `Ctrl+Shift+G`): parents, lanes coloured with VS Code's `charts.*`, refs, short hash and author, click opens the commit's multi-file diff, commit hover details + wheel/arrow navigation | ✅ read-only |
| File timeline (Explorer, under Outline): the active file's `git log --follow` history, commit icon, message + author, relative timestamps, staged copy, click opens a diff against the previous commit, refresh action | ✅ |
| Welcome page matching VS Code 1.104.0's getting-started index (1200 px grid, Start list, Recent, "Show welcome page on startup"); closing the last tab leaves the empty editor group with the NightCode logo watermark (assets/svg/logo.svg, same black-at-30% tone as the old letterpress image) | ✅ |
| Languages: 30 Lexilla modes + Plain Text (C/C++, C#, Java, JS/TS, Go, Python, JSON, Markdown, HTML/XML, CSS, YAML, Shell, PowerShell, SQL, Rust, PHP, Lua, Ruby, Perl, LaTeX, Dart, TOML, Ini, Diff, Makefile, CMake), status-bar mode, Ctrl+K M picker | ✅ |
| LSP client: per-language server discovery and start (clangd, pyright, typescript-language-server, gopls, rust-analyzer, jdtls, Lua, Ruby, PHP, CMake, TOML, HTML/CSS/JSON/YAML servers); diagnostics, Ctrl+Space semantic completion, F12 definition, `Shift+Alt+F` formatting | ✅ when the server is installed |
| Format Document (`Shift+Alt+F`) through the active language server's `textDocument/formatting`, one undo step | ✅ |
| New / Open / Save / Save As, dirty tracking, save points | ✅ |
| Undo / redo, cut/copy/paste, select-all (Scintilla native bindings) | ✅ |
| Open Folder + explorable file tree (chevrons, MDL2 icons, click to open) | ✅ |
| Menu bar: VS Code 1.104 order (File / Edit / Selection / View / Go / Terminal / Help), Chinese mnemonics `文件(F)`, 35 px title-bar row, command centre | ✅ |
| Welcome page and empty-editor-group layout follow VS Code 1.104.0 CSS (`gettingStarted.css`, `editorgroupview.css`); the empty-group art is the NightCode `assets/svg/logo.svg` watermark | ✅ |
| Large files (>20 MB): document created with `SC_DOCUMENTOPTION_STYLES_NONE`, no style array | ✅ |
| Chinese / English UI, follows the Windows display language, switchable | ✅ |
| Multiple tabs, one Scintilla window per tab (Notepad++ model), Ctrl+W / Ctrl+Tab | ✅ |
| Real VS Code icons: codicon.ttf for chrome, Seti font + official theme JSON for file types | ✅ |
| Design tokens pinned to VS Code 1.104.0 (Sept 2025) + 1.148.0 search/SCM/chat surfaces, read from themes/tokens.json | ✅ 273 metrics / 136 colours |
| Tokenised: activity bar (48/24/indicator), pane header (22/11), list rows (22), tree indent (8), twisty/icon/gap (16/16/4), tab (35/22, padding 10, min/max 50/160, close 16, border 1), status bar (22/12/5/7), scrollbar (14/12/10/20/2/r0), panel title (35, tabs 11px/pad 10/indicator inset 10, actions 22/16/gap 4), terminal tabs (120/22), terminal find (419, 20px buttons, 73px count) | ✅ |
| Hardcoded literals remain only inside NightCode's own screens (the welcome page's prose and the commit graph's row geometry), marked as such in the source | ✅ by design |
| Line height ratio 1.35 is in tokens but unapplied: Scintilla 5.6.9 ignores extra ascent/descent here | ⚠️ |
| Shell-drawn editor scrollbar (14 px, theme slider, no arrows) | ✅ |
| Touch input (`WM_TOUCH`): tap, 700 ms hold, drag-to-scroll with release inertia, pinch zoom; VS Code's own gesture thresholds | ✅ editor, explorer and chrome (`--touch-check`) |
| Command palette (Ctrl+Shift+P, fuzzy, matches EN and ZH labels) | ✅ |
| KanadeAI: sidebar + inline chat on a native multi-provider backend (DeepSeek V4, Claude, GPT-6, GLM-5, Kimi K3; Chat/Responses/Anthropic wires), streaming tool loop, view-only/workspace-edit/full-access modes, persisted sessions, `@` file attachments; ghost text still mock | ✅ |
| KanadeAI model dialog (provider templates, base URL, key, model, reasoning effort) | ✅ |
| Settings editor (`Ctrl+,`) with VS Code 1.104 layout, search and real controls | ✅ |
| Extensions view / market: data-only themes, languages and skills (no DLL/code plugins) | ✅ |
| Minimap, breadcrumbs, indent guides and notification toasts | ✅ |
| Draggable explorer↔editor and editor↔chat sashes (hover line, double-click reset) | ✅ |
| Markdown Preview / Markdown Editor (custom-editor style modes for `.md`, live split editor) | ✅ |
| NightCode-branded VS Code `resources/win32` `.ico` assets, embedded app icon, per-user file associations | ✅ code (registry write blocked in agent sandbox) |
| **Bottom panel with VS Code's five views** — 问题 / 输出 / 调试控制台 / 终端 / 端口, 35 px title bar, 11 px tabs, maximise/close, 4 px draggable sash | ✅ |
| **Problems view backed by clangd** (error/warning icons, message + `Ln, Col`, click jumps to the line) | ✅ |
| **Multi-session terminal** (ConPTY, UTF-8): session list (120 px, 22 px rows), `+` new session, kill, clear, Ctrl+PageUp/PageDown switching; 1000-line scrollback | ✅ |
| **Terminal mouse**: click-to-focus, drag selection, double-click word, wheel scrollback, right-click copy/paste, Ctrl+C/Ctrl+Shift+C | ✅ |
| **Terminal find** (Ctrl+F): 419 px widget, match count (`1 / 11`), prev/next, case/word/regex toggles, searches scrollback | ✅ |
| LSP client: clangd diagnostics, completion, F12 go-to-definition | ✅ |
| Split view: two editor groups, per-group tab strips — Ctrl+\ | ✅ |
| New tab creates its own document (never clears the open one) | ✅ |
| Editor session restore (tabs, active group/tab, caret, scroll, folds, mixed indentation, dirty/untitled buffers) | ✅ |
| Explorer file operations (New File/New Folder, Rename, Delete to Recycle Bin, Shift+Delete permanent) | ✅ |
| Preview tabs, tab drag/reorder, cross-group move (two groups) and file drop | ✅ |
| Outline view, Timeline, Signature Help, completion documentation (`completionItem/resolve`) and snippet expansion | ✅ |
| AI Workspace Edit review: per-hunk review dialog, compact diff preview, Undo Last AI Edit checkpoints | ✅ |

## Keyboard

| Keys | Action |
|---|---|
| `Ctrl+F` / `Ctrl+H` | Find / Replace |
| `Ctrl+G` | Go to line |
| `F3` / `Shift+F3` | Find next / previous |
| `Ctrl+Shift+F` | Find in files (word under caret or selection) |
| `Shift+Alt+F` | Format document (clangd) |
| `Ctrl+Shift+P` | Command palette |
| `Ctrl+K` `M` | Change language mode (VS Code chord) |
| `Ctrl+Alt+I` | KanadeAI chat sidebar |
| `Ctrl+I` | Inline KanadeAI chat (Accept applies the answer to the selection) |
| `Ctrl+Shift+V` | Markdown Preview |
| `Ctrl+Shift+P` → Text Editor / Markdown Preview / Markdown Editor | Reopen a Markdown tab |
| `Tab` / `Esc` | Accept / dismiss ghost suggestion |
| `` Ctrl+` `` | Toggle terminal panel |
| `Ctrl+Shift+`` ` `` | New terminal session |
| `Ctrl+PageDown` / `Ctrl+PageUp` | Next / previous terminal session (terminal focused) |
| `Ctrl+F` in the terminal | Terminal find widget |
| `Ctrl+\` | Split / unsplit the editor |
| `Alt+Z` | Toggle word wrap |
| `F12` | Go to definition |
| `Ctrl+F12` / `Shift+F12` | Go to implementations / references |
| `Alt+F12` | Peek definition (opens the definition until a peek widget exists) |
| `F2` | Rename symbol (asks the language server) |
| `Ctrl+F2` | Change all occurrences |
| `Ctrl+K` `I` | Show hover (Quick Info) |
| `Ctrl+/` / `Shift+Alt+A` | Toggle line / block comment |
| `Ctrl+Shift+K` | Delete line(s) |
| `Alt+Up/Down` | Move line(s) up / down |
| `Shift+Alt+Up/Down` | Copy line(s) up / down |
| `Ctrl+Enter` / `Ctrl+Shift+Enter` | Insert line below / above |
| `Ctrl+Alt+Up/Down` | Add cursor above / below |
| `Shift+Alt+I` | Cursor at the end of every selected line |
| `Ctrl+]` / `Ctrl+[` | Indent / outdent |
| `Ctrl+Shift+G` | Commit graph |
| `Ctrl+Shift+T` | Reopen the last closed tab |
| `F8` / `Shift+F8` | Next / previous problem |
| `Ctrl+E` | Back to the explorer |
| `Ctrl+D` | Select next occurrence |
| `Ctrl+Shift+L` | Select all occurrences |
| `Ctrl+Space` | Force completion list |
| `Ctrl+S` / `Ctrl+Shift+S` / `Ctrl+O` / `Ctrl+N` | Save / Save As / Open / New |
| `Ctrl+Z` / `Ctrl+Y` | Undo / redo |

Semantic features (completion, go-to-definition, hover, formatting, diagnostics) need a
language server installed for that language; NightCode does not bundle or download them.
Syntax highlighting always works. See **[docs/languages-setup.md](docs/languages-setup.md)**
for per-language install steps, where NightCode looks for the server, and how to verify it
is running.

## Touch

NightCode registers for `WM_TOUCH` on the main window and on every editor, and recognises the
same gestures as VS Code's own touch layer (`src/vs/base/browser/touch.ts`): 700 ms hold,
30 px tap slop, 400 ms double-tap window, and the −0.005 px/ms² release friction.

| Gesture | Result |
|---|---|
| Tap | Click: tabs, menu titles, activity bar, welcome rows, status-bar pickers; in the editor it places the caret |
| Double tap | Select the word under the finger |
| Drag | Scroll the editor (pixel-accurate, line-quantised) or the explorer / Source Control list |
| Flick | Keeps gliding after the finger lifts, then stops |
| Hold 700 ms | Select the word under the finger, then open the editor context menu |
| Two-finger tap | Same context-menu selection/gesture |
| Pinch | Zoom the editor font in Scintilla points |

`--touch-check` writes the state proof to `build\touch-check.txt` (including a two-finger tap
and the word it selects). The chat panel, terminal panel, Markdown preview and hex/image
viewers use the shared `src/touchwin.*` helper: drag scrolls or pans with inertia, taps
replay the normal click path. Selection handles / drag-to-extend selection, minimap touch
and touch-dragging the scrollbar slider are still not implemented.

## Build

```powershell
winget install MartinStorsjo.LLVM-MinGW.UCRT   # clang + UCRT, no MSVC needed
.\fetch-deps.ps1                               # Scintilla + Lexilla sources (~3.5 MB)
.\build-editor.ps1                             # editor static lib, ~1 min (cached)
.\build.ps1                                    # NightCode.exe, ~4 s
.\tests\run.ps1                                # unit tests
.\build\NightCode.exe samples\demo.cpp
```

Architecture builds (each keeps its own object/library cache under `build\obj\<arch>` and
`build\lib\<arch>`; the exe goes to `build\NightCode.exe` unless `-OutDir` is given):

```powershell
.\build.ps1 -Arch x86                          # 32-bit x86, Windows 7 SP1+
.\build.ps1 -Arch x64                          # x86-64, Windows 7 SP1+ (default)
.\build.ps1 -Arch arm64                        # Windows 10/11 ARM64 (no Windows 7 ARM64)
.\build.ps1 -Arch x86 -OutDir build\stage\x86  # keep the per-arch output
```

Release packaging and publishing:

```powershell
.\release.ps1                    # build x86+x64+arm64, zip into dist\, write SHA256SUMS.txt
.\release.ps1 -Version v1.0.0    # explicit version / tag name
.\release.ps1 -Arch x64,arm64    # subset
.\release.ps1 -Version v1.0.0 -Publish          # tag HEAD + push tag + gh release create
.\release.ps1 -Version v1.0.0 -Publish -Draft   # upload as a draft release
```

`release.ps1` refuses a dirty tracked tree, runs the Win7 import audit for each arch, checks
the PE machine type of every exe, and uploads `dist\NightCode-<version>-win-<arch>.zip` plus
`SHA256SUMS.txt` through the GitHub CLI (`gh auth login` first). Each zip's root folder
`NightCode-<version>-win-<arch>\` holds the exe, `themes\`, `prompts\`, `assets\`, `LICENSE`,
`README.md` and, for x64 only, the WinPTY pair. `-NoBuild` repackages/re-uploads from the last
stage.

The renderer is `nightcode.useDirectWrite` (Ctrl+, → Workbench > Appearance > DirectWrite
Mode): off is the pure GDI pipeline (the default, lower memory), on loads Direct2D/DirectWrite
for the shell and editor. Changes apply immediately. `NIGHTCODE_DIRECTWRITE=1` /
`--directwrite` force it on and `NIGHTCODE_GDI=1` forces GDI for probes. `--demo`,
`--demo-find`, `--demo-search`, `--demo-terminal`,
`--demo-terminal-find`, `--demo-palette`, `--demo-split`, `--demo-new`, `--demo-chat`,
`--demo-inline`, `--demo-ghost`, `--demo-language` set up deterministic
states for screenshots; `--language <id>` pins a language, `--tag-check` drives HTML
tag/attribute/quote completion, `--lsp-check` asks the active server for completion.
`--diag` dumps lexer, style, LSP, tab and terminal state to `build\nightcode-diag.txt`.
`--compat-check` writes `build\compat-check.txt` (OS/API capability + terminal backend), and
`--terminal-check` starts the real terminal backend and types an ASCII + CJK probe.

### Windows 7

The build targets Windows 7 SP1 (`_WIN32_WINNT=0x0601`); every Windows 8/10 API is resolved
through `src/wincompat.*` / `LoadLibrary` and is used only when the running OS exports it, so
Windows 10/11 keep the modern path. The terminal uses ConPTY on Windows 10 1809+ and WinPTY on
older Windows; for x64, `winpty.dll` + `winpty-agent.exe` are copied beside the exe from
`vendor\winpty\bin\x64` and are never loaded on Windows 10/11 (shell integration's OSC 633 is
likewise ConPTY-only, since Windows 7's console would print it literally). Only x64 WinPTY
binaries are vendored: the x86 package has no terminal fallback on Windows 7/8 (ConPTY works on
Windows 10+), and the arm64 build targets Windows 10/11 ARM64 only. Windows 7 SP1 also needs the
Universal C Runtime (KB2999226); Windows 8+ includes it. `tools\check-win7-imports.ps1` runs on
every build and fails if an API that is absent on Windows 7 becomes a static import.

Language servers are optional and not bundled; NightCode looks on `PATH` and in the npm
global folders. Examples:

```powershell
npm install -g pyright                                   # Python (installed on this machine)
npm install -g typescript typescript-language-server     # JS/TS
npm install -g vscode-langservers-extracted              # HTML/CSS/JSON
npm install -g yaml-language-server
npm install -g @vscjava/java-language-server             # Java (Eclipse JDT LS wrapper; installed here)
# clangd ships with LLVM; gopls/rust-analyzer/jdtls exist as normal packages
```

Without a server the tab keeps Lexilla highlighting and word/keyword completion; the status
bar says which server is missing.

KanadeAI checks (real API): `--ai-check` (streamed chat), `--ai-check-tools` (tool loop),
`--ai-chat` (sidebar), `--ai-inline` (inline chat), `--ai-edit` (model edits an open buffer),
`--models-dialog` / `--models-check` (provider store), `--sash-check` (splitter drags),
`--mention-check` / `--mention-insert-check` (`@` file attachment).
Credentials live in `%APPDATA%\NightCode\models.json` (DeepSeek can fall back to DSH's
`~/.dsh/.credentials.yaml`); see `docs/kanadeai.md`. The Kanade persona/system prompt is an
editable runtime file, `prompts/kanade.md` (see `docs/kanade-persona-prompt.md`).

## Measured

Win10 x64, same machine, same files (see `docs/prototype-report.md`):

| | NightCode (GDI) | NightCode (DirectWrite) | Notepad4 |
|---|---|---|---|
| idle | 50.3 MB / 32 ms | 71.5 MB / 45 ms | 50.4 MB / 45 ms |
| 5 MB file | 60.7 MB / 50 ms | 82.2 MB / 50 ms | 64.9 MB / 40 ms |
| 50 MB file | **115 MB** / ~230 ms | — | 114.2 MB / 46 ms |
| find in files, 3 hits | 1 ms | 1 ms | — |
| welcome page, idle | 65 MB | 85 MB | — |

Current build (measured with `Get-Counter` and `Get-Process`): welcome page **26 MB private /
54 MB total working set**; one file open with DirectWrite text **51 MB / 81 MB**; the same file
with `NIGHTCODE_GDI=1` **28 MB / 56 MB**. A 50 MB file opens at **135 MB working set**
(123 MB commit) since the styleless-document path was restored — before that it was 182 MB,
because Scintilla was storing the text twice (one style byte per character). The private
number is what Task Manager shows, and it is flat over time — the rest is pages shared with
system DLLs plus Scintilla/Lexilla/DirectWrite.

## Layout

```
src/main.cpp        Win32 shell, Direct2D chrome, Scintilla setup, commands
src/findbar.*       Find / Replace / Go-to-line overlay (owned popup)
src/quickpick.*     Command palette overlay (owned popup + EDIT)
src/ai.*            KanadeAI agent backend (providers, SSE, tool loop, sessions)
src/modeldialog.*   KanadeAI provider/model dialog
src/mentionpopup.*  @ workspace-file picker
src/chatpanel.*     KanadeAI chat sidebar (child window, real backend)
src/chatmarkdown.*  Markdown model + GDI renderer (chat and preview)
src/markdownpreview.* Markdown Preview window
src/fileassociation.* Per-user file associations and file-type icons
src/inlinechat.*    Ctrl+I inline chat popup (real backend, tools off)
src/ghosttext.*     Layered ghost-text preview at the caret
src/menupopup.*     Themed popup menu
src/icons.*         Runtime codicon/Seti vector icon rasteriser (no baked PNGs)
src/search.*        Multithreaded find-in-files engine
src/terminal.*      VT interpreter (scrollback, OSC titles) + ConPTY process
src/terminalpanel.* Bottom panel: title bar, sessions, terminal grid, find widget
src/theme.*         Theme model, VS Code theme loader, colour parsing
src/languages.*     Language registry: extension/filename -> Lexilla lexer, keywords,
                    properties, and that lexer's style id -> token role mapping
src/syntax.hpp      C/C++ style id -> token role mapping (used by the registry)
src/hexviewer.*     Read-only hex viewer (mmap, virtual rows, ASCII gutter)
src/imageviewer.*   Read-only image viewer (WIC decode, zoom/pan, checkerboard)
src/json.hpp        Minimal JSON parser
tests/              Standalone test programs + runner, plus ConPTY probes
themes/             dark_plus.json (VS Code theme), tokens.json (design tokens)
assets/fonts/       codicon.ttf, seti.ttf (converted from seti.woff), vs-seti-icon-theme.json
assets/icons/       no icon PNGs: chrome and file types come from fonts at runtime
assets/svg/         logo.svg (empty-editor watermark, rasterised at runtime)
docs/               Design notes, measurements, feature specs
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
