# NightCode — status and handoff

Snapshot for a fresh session. Read `AGENTS.md` first for the rules; this file is the state.

## 2027-01-01 — multi-repository SCM tree, on-demand loading, index-refresh feedback fix

- **Multi-repository tree matches `scmViewPane.ts`**: every repository is a tree node that starts expanded (`isSCMTreeElementCollapsedByDefault` returns false for `ISCMRepository`). A node row is the `RepositoryRenderer` template: twisty, `repo-selected` (visible repository) / `repo`, bold name, then the right-aligned toolbar — `CheckoutStatusBar.command` (`$(git-branch|git-branch-changes|git-branch-staged-changes|git-commit) <branch>`), `SyncStatusBar.command` (`$(sync)` with `behind↓ ahead↑`, or `$(cloud-upload)` when there is no upstream; absent without remotes), the `git.commit` / `git.refresh` navigation entries of `scm/title`, and the overflow `…` for the rest of that menu — then the count badge. Expanded repositories show their own input row, action button (`scmButtonModelFor(slot)`, same Commit→Publish→Sync precedence) and resource groups; per `SCMTreeDataSource.getChildren` groups are rendered only when the repository has changes while multiple repositories are visible. Clicking a repository row selects and toggles it, the twisty toggles it alone, `SCMTitle`'s `Collapse All Repositories` / `Expand All Repositories` are the "CHANGES" pane header action, and the whole tree scrolls inside the Changes pane while the Graph pane keeps its split (31 repositories in `D:\Dev` no longer push the input, button or Graph out of the sidebar). Row actions and twisties are hit-tested from the same per-paint `ScmNode` list as before.
- **On-demand (visible-first) loading**: opening `D:\Dev` finds 31 repositories, but `scmReloadAsync` no longer runs `git status` + branch queries for all of them. Each repository has a lazy summary (branch, remotes, change count) and detail (change list with diff stats) load: `paintScmBody` calls `scmStartSlotLoad(slot, expanded)` only for repository rows that are actually on screen; collapsed rows request only the summary, expanded rows the detail. Completing a load invalidates that region; visible slots are capped at 16 loaded detail lists, and off-screen non-active repositories release their change list (`scmEvictSlotDetail`). The active repository always loads immediately (and the Graph only ever loads for the active repository). `--git-check` now reports `slots=… detail_loaded=… summary_loaded=… expanded=… tree_nodes=…`; on `D:\Dev` it is `slots=31 detail_loaded=1 … tree_nodes=93` before the probe's own forced active load.
- **Unbounded growth root cause**: `git status` ran without `GIT_OPTIONAL_LOCKS=0` (VS Code's `extensions/git/src/git.ts getStatus` sets it). It refreshed and rewrote each repository's `.git/index`; the workspace watcher reported `.git\index`, `pollWorkspaceChanges` reloaded every repository, `git status` rewrote the index again — a feedback loop that launched 31 git processes per round and grew the working set and CPU for the whole session. `runGit` in `src/gitgraph.cpp` now passes a `GIT_OPTIONAL_LOCKS=0` environment block to every read-only git call. Measured with `--git-check D:\Dev` on the same machine and build flags: before, 3,500 ms CPU over 15 s and working set 96.7 → 101.4 MB over 26 s (still climbing); after, 0–109 ms CPU over 10–20 s and working set flat (~97.5–102 MB, the baseline being the Explorer's workspace tree for `D:\Dev`). No further growth over the sampled window.
- **Commit input**: placeholder is `Message ({0} to commit on "{1}")` → `消息(Ctrl+Enter 在“main”提交)` (i18n `CommitMessageOnBranch`, branch-specific); the shell now paints the rounded box + placeholder/message itself for every repository and overlays the real EDIT only while it is focused or holds text (positioned from `layoutChildren`, matching the Extensions search field pattern). Disabled action buttons use `button.css`'s 0.4 opacity (background and label blended with the sidebar) instead of the old `blendColor` no-op.
- **Naming**: the Explorer EmptyView learn-more text and every other user-visible string now say NightCode instead of "VS Code" (the docs link points at https://github.com/BSOD-MEMZ/nightcode).
- **Verification:** `build.ps1` builds (8,711 KB), `tests/run.ps1` → ALL TESTS PASSED; `--git-check D:\Dev\nightcode` → 209 commits, `tree_nodes=12`, `edit_visible=0`; `--git-check D:\Dev` → 31 slots / 93 nodes, graph actions include `pickRepository`, `overflow=pushRef,refresh`; `--scm-check` on a throwaway repo passes (4 rows, 2 changes, stage → commit → 0); screenshots of single and multi-repository SCM views checked visually against the VS Code 1.151.1 install's layout.

## 2026-12-31 — Explorer EmptyView, async SCM operations, multi-repository SCM, Graph toolbar

- **Explorer welcome view when no folder is open** (`src/emptyview.*`, `tests/emptyview_test.cpp`): VS Code's EmptyView (`explorerViewlet.ts:79-103,125-134,287-350`, `ViewWelcomeController.render()` in `viewPane.ts:205-280`) with the `.welcome-view-content` metrics from `views.css` (20 px side padding, centred items, 1 em rhythm, 300 px buttons, 26 px button height from `.monaco-text-button`). Content is `explorerEmptyWelcome(editorsOpen, hasRepository)` — title "无打开的文件夹", "打开文件夹" button (warns that current editors will close) / "添加文件夹" when editors are open, "克隆仓库" button, learn-more link, and the optional ".NET 项目 / 创建 .NET 项目" block only when `dotnet` is on PATH (`EmptyViewDotnetMissing` otherwise). Linked text uses VS Code's `[label](command:…)` markup and `expandPlaceholders`; links and buttons hit-test through `g_emptyViewHits`. `--demo-empty` closes all tabs and dumps diagnostics.
- **SCM operations are asynchronous with VS Code's button state** (`extensions/git/src/actionButton.ts` + `codicon-modifiers.css`): per-repository `ScmOp` (`Commit/Push/Pull/Sync/Publish/Fetch/Checkout/Stage/Unstage/Discard/Other`), `scmRunAsync`/`scmPerform` run git on a worker thread and report back through `postToUiThread` with a per-slot generation counter. `isCheckoutInProgress`, `isCommitInProgress` (`Commit|PostCommitCommand|RebaseContinue`), `isSyncInProgress` (`Sync|Push|Pull`, plus Publish here) and `scmButtonModel()` reproduce the Commit → Publish Branch (`cloud-upload`) → Sync Changes (`sync`) → disabled Commit precedence, `enabled: !isCheckoutInProgress && !isSyncInProgress`, and the in-progress tooltips/status text (Committing/Synchronizing/Publishing). While a sync-type operation runs the icon swaps to `sync~spin`: 30 discrete 12° steps per 1.5 s (`1.5s steps(30) infinite`), driven by `kScmSpinTimer` (50 ms) and drawn by `ShellRenderer::drawIconTintedRotated` (D2D opacity mask with a hand-built rotation matrix; GDI inverse-sample blend).
- **Multi-repository workspaces** (`extensions/git/src/model.ts`, `git_package.json`): `gitScanRepositories(root, maxDepth=1, ignored={"node_modules"})` does the `traverseWorkspaceFolder` BFS over the workspace folder (the folder itself is opened as a repository first; subfolders with `.git` become repositories of their own; `.git` and ignored folders are not descended). `g_scmSlots` holds one `ScmRepoSlot` per repository (view model, branch state, graph rows, op, refs/filter, change count); `scmSyncRepoList` keeps existing slots across rescans. The SCM view shows the repository rows (`SCMTreeDataSource.getChildren`: only when more than one repository) using the `RepositoryRenderer` template — chevron, `repo-selected` for the expanded active repository / `repo` for the others, bold name and the count badge (`.scm-view .count { margin-left: 6px }`) — and clicking a row calls `scmActivateRepo`. Graph and status bar follow the active repository.
- **Source Control Graph title toolbar** (`MenuId.SCMHistoryTitle`, `scmHistoryViewPane.ts`, `git/package.json`): repository picker (only with >1 repository, `repo` icon + repository name), history-item refs picker (`git-branch` icon + label: "所有"/"自动"/ref name/"{0} Items"; tooltip All history item references / joined ref names; disabled never), go to current history item (`target`, only when items exist and the current ref is in the filter), `git.fetchAll` (`git-fetch`), `git.pullRef` (`repo-pull`), `git.pushRef` (`repo-push`) or `git.publish` (`cloud-upload`) when there is no upstream, refresh (`refresh`) and the overflow `…` (`more`). Enablement follows the package.json expressions (`!operationInProgress`, `scmCurrentHistoryItemRefInFilter`, `scmCurrentHistoryItemRefHasRemote`).
  - Refs picker is the real `HistoryItemRefPicker`: multi-select quick pick (`PaletteModel` separators and right-aligned detail text), All / Auto rows, an explicit filter moves its checked refs under All/Auto behind a separator, then `branches` / `remote branches` / `tags` groups from `gitListRefs`; selecting All/Auto is mutually exclusive with refs. Accepting sets `GraphFilterKind` (`Auto`/`All`/`Refs`) and reloads the graph with the filtered `revs` (`git log … revs`), falling back to Auto if the explicit refs disappear.
  - Commands: Fetch = `git fetch --all --prune` (warning when no remotes), Pull = `git pull <remote> <branch>` from `currentHistoryItemRemoteRef`, Push = `git push` (warning when no remotes), Publish = `git push --set-upstream <remote> <branch>` with remote choice only when several remotes exist (warning when none); all run through `scmRunAsync` so the spinner state applies. Refresh and Reveal current wire to the view model; the overflow menu toggles View as List / View as Tree (`g_graphViewModeTree`, default tree).
- **Toolbar overflow**: matches `ToolBar.updateActions` with `overflowFrom: 'end'` — trailing primary actions move into the `…` menu (in original order, above the view-mode items) until the row fits between the "GRAPH" title and the right edge. Without this the new repository picker was the action dropped on a 300 px sidebar.
- **Verification:** `build.ps1` builds (8,692 KB); `tests/run.ps1` → ALL TESTS PASSED (incl. new `emptyview_test`, `palette_test` separator cases, `gitgraph_test` scan case). `--git-check D:\Dev\nightcode` → 208 commits, `graph_actions=7 pickHistoryItemRefs revealCurrentHistoryItem fetchAll pullRef pushRef refresh more repos=1 filter=auto refs=2 revs=2 label=自動 has_remote=1`; `--git-check` on a temp workspace with `alpha`/`beta` repositories → `repo=…\alpha`, `scm_input_top` shifted by two 22 px repository rows, `graph_actions=7 pickRepository pickHistoryItemRefs revealCurrentHistoryItem fetchAll pullRef(disabled) publish more overflow=refresh repos=2 active=0`.

## 2026-12-25 — P0/P1 handoff (`c576939` + fixes)

- **Build & CI:** `build-editor.ps1`, `build.ps1` and `tests/run.ps1` now work in Windows PowerShell 5.1 (no `pwsh` dependency; runspace-pool 12-worker parallel builds; incremental `.o` cache for `build.ps1`; shared cached `i18n.o` for `tests/run.ps1`), fall back to `clang++` on `PATH`, drop the hardcoded `D:\Program Files\Git\bin` path, and accept `-Arch` (default `x86-64`). `fetch-deps.ps1` verifies SHA256 hashes for `scintilla569.zip` and `lexilla555.zip`. Added MIT `LICENSE` and `.github/workflows/ci.yml`.
- **P1 additions:** added `themes/light_plus.json` (`Default Light+`) and registered it in `workbench.colorTheme`; implemented a real `Output` panel view (timestamped channels, 2000-line ring, scroll wheel + scrollbar, clear action) wired to workspace open, Git, LSP and save errors; added workspace-scoped `.vscode/settings.json` overlay loading (`Settings::applyOverlayFrom`, preserving User `rawRoot`); added in-editor merge conflict line background decorations (Scintilla markers 16–19); cached LSP diagnostics per file (`g_lspDiagnosticsByFile`) so squiggles persist across tab switches; added commit graph pagination (`gitLog(..., skip)` + `GitGraphView::loadMore()` / `appendPage()` + `Load More Commits` command); moved read-only Git queries (`scmReloadAsync`, `refreshTimelineAsync`, commit hover stats, `showLineBlame`, `LoadMoreCommits`) off the UI thread via `postToUiThread` with generation counters (and removed the duplicate `scmReload()` call in `showSourceControlView`); fixed startup probe paths (`trace.txt`, `frame-bench.txt`) to resolve next to the exe and switched startup/tab-switch Git refreshes to async (~2.6× faster file launch); fixed `DiffViewer` read-only write bug and `gitBlobText` index slash bug, made Git Diff async + lazy per-file + tab-cached, and aligned `DiffViewer` visually with VS Code 1.104 (DirectWrite + fractional font size, Lexilla syntax highlighting, real original/modified line numbers, gutter bars, filler row tint, 14 px overview ruler/scrollbar, single-file header removed, read-only selection enabled).
- **Recent commits (`c62a145..c576939`):** status bar now shows current Git branch & sync state (`27d4156`) and clickable marker counts with codicons (`7b7c0fc`); Search view persists per-workspace input history (`e8d695d`); Explorer auto-reveals the active file (`a0c7585`); tab menu adds Close Saved and Close All (`8b87acb`) and restores closed files (`c576939`); Quick Open shows recent editors before a query (`ab5caae`).
- **Git & Merge Conflict commands:** wired `gitBlame` / `gitBlameAt` (`Show Line Blame`) and `mergeconflict` (`Accept Current/Incoming/Both`, `Accept All Current/Incoming/Both`, `Next/Previous Conflict`) into `src/scmcommands.inc` (command palette and SCM menu), and removed unused `ChatMockReply` / `InlineChatMockReply` i18n entries.
- **Search:** Replace All confirms the result set. File and match actions use the same stored ranges, regex captures and Preserve Case setting. Open editors get one undo group each. Existing dirty buffers are not saved by Replace All; normal auto-save still applies. Closed files are checked against the search snapshot; stale or non-UTF-8 files can be refused. This is not a workspace-wide atomic undo.
- **Files:** the status bar can reopen/save UTF-32 and BOM-less UTF-16/32. Lossy manual saves require confirmation; unattended writes refuse loss. `files.encoding` and `files.autoGuessEncoding` support language overrides. Guessing is heuristic. Workspace notifications drive Explorer and the Ctrl+P index; user settings reload on external edits. Keeping a conflicting buffer does not authorize overwriting disk.
- **Editor:** Ctrl+R lists recent files and folders. Ctrl+Tab / Ctrl+Shift+Tab cycle the active group's MRU until Ctrl is released. Alt+click adds/removes carets; Shift+Alt extends a rectangle. Selection → Column Selection Mode also supports Shift+arrow keys.
- **LSP:** code actions can resolve, apply version-checked edits and execute server commands. Server-initiated edits require approval. `editor.formatOnType` is opt-in. `editor.foldingStrategy` supports `auto` (provider with lexer fallback) and `indentation`. Only one server runs at a time.
- **Git:** clone, remote management, stash, line blame and merge-conflict palette commands are wired. Save and Stash waits for disk writes.

**Verification:** see the latest build/test run in this session. Rebuild and rerun `tests/run.ps1` and the Git UI checks on a disposable repository before release.

**Note on old worktrees:** the earlier `build/git-ui-work` and `build/snippet-work` paths are gitignored local worktrees from the previous author's machine and are not present in a fresh clone. See [remaining gaps](vscode-feature-gaps.md). This section supersedes conflicting earlier notes below.

## Earlier snapshot

After the "sidebar search + git" round: the search view and the Source Control
container were rebuilt against the VS Code **1.148.0** source tree (a local checkout under
`build/vscode-ref/`, the same version as the installed build), because the user asked for a
1:1 copy of both surfaces and the earlier versions were approximations. Concretely: the
sidebar now spends 35 px on a part title (11 px uppercase label + 22 px icon actions) the way
`part.css`/`sidebarpart.css` describe, the search widget follows `searchview.css`
(16 px replace twisty, 26 px inputs with the Aa/ab/.* toggles inside, the ellipsis button, the
"files to include/exclude" fields with the exclude-settings toggle), and result rows are
22 px with the count badge, the dimmed folder, the highlighted match span and hover actions.
The Source Control container is a 35 px title over two 22 px pane headers ("CHANGES" and
"GRAPH"), the change list no longer pushes the graph off-screen (it caps and scrolls, like the
split-view panes), file rows show the git status letter in its `gitDecoration.*` colour and
hover actions, and the graph draws VS Code's node radii/rings with 18 px pill badges. All new
numbers live in `themes/tokens.json` with `1.148.0` sources; `--sidebar-check` dumps the
computed boxes so the layout can be verified without a screenshot. Later rounds added the
Settings editor (`Ctrl+,`, `src/settingseditor.*`), the data-only extensions market and
Extensions view (`src/extensions.*`, `src/extensionsview.*`), runtime-rasterised codicon/Seti
icons, and the `en/sc/tc/ja` string table; those surfaces were extracted from the same 1.104.0
source tree. The previous round was the
"touch input" one: the shell and every Scintilla child register for
`WM_TOUCH`, and `src/touch.cpp` recognises VS Code's gestures (tap, 700 ms hold, pan, pinch)
with the same thresholds and release inertia as `src/vs/base/browser/touch.ts`. Taps are
replayed as real clicks so every existing hit test keeps working, drags scroll the editor and
the explorer, and a flick keeps gliding on timer 45. Verified by `--touch-check` and
`tests/touch_test.cpp`; there is no digitizer in this environment, so the platform half
(`GetTouchInputInfo`) is the one part that could not be exercised here. The previous round was
the "VS Code surface" one: the Open Folder dialog now uses
`IFileOpenDialog` + `FOS_PICKFOLDERS` instead of the XP-era `SHBrowseForFolder`; modal
prompts use a reusable VS Code dialog widget (`src/vcdialog.cpp`) and failures surface in a
reusable bottom-right notification toast (`src/infobar.cpp`); the editor grew a minimap
(`src/minimap.cpp`, VS Code `minimap.ts` metrics); the Markdown preview caches its laid-out
document and clips offscreen blocks (measured ≈63× faster scrolling, see the table); and the
`// TODO:` ghost completion was removed. Icon/DPI options are written up in
`docs/icons-hidpi.md`. See `docs/vscode-feature-gaps.md` for the remaining VS Code gaps.

## What works

| Area | State | How it is verified |
|---|---|---|
| Win32 shell, D2D chrome, DirectWrite UI text | ✅ | runs, `--diag` |
| Frameless window: client covers the whole window, maximised client == work area, 16 px caption glyphs | ✅ | measured: normal client 944×648 == window rect; maximised client 1024×728 == work area |
| Welcome page (VS Code 1.104/1.148 getting-started index): 1200 px 15-unit grid, header aligned to the left column (no extra offset), Start column left (5 fixed rows, tooltip suffix keybindings incl. Open Folder Ctrl+K Ctrl+O) and Recent column right (limit 10, folder name + ellipsized parent path, hover delete button, More... / empty-list link), footer checkbox; width/height-constrained reflow | ✅ | `tests/welcomepage_test.cpp`, live DOM measurements from VS Code 1.151 (`build/vscode_measure.mjs`), hover tooltip screenshot |
| Empty editor group when the last tab closes: NightCode `assets/svg/logo.svg` watermark (black at 30% opacity) + command/keybinding table | ✅ | `--demo-empty` (tabs=0, watermark rows); screenshot |
| Scintilla editor, Lexilla highlighting for 30 languages + Plain Text (C/C++, C#, Java, JS/TS, Go, Python, JSON, Markdown, HTML/XML, CSS, YAML, Shell, PowerShell, SQL, Rust, PHP, Lua, Ruby, Perl, LaTeX, Dart, TOML, Ini, Diff, Makefile, CMake) | ✅ | `--diag` style dump; `--language python` proves the per-tab lexer switch; `tests/languages_test.cpp` |
| VS Code theme JSON loading (colours + tokenColors) | ✅ | `tests/theme_test.cpp` |
| Design tokens from VS Code 1.104.0 + 1.148.0 search/SCM/chat/welcome overrides (`themes/tokens.json`) | ✅ 249 metrics / 136 colours | `python -c json.load` |
| Explorer with Seti icons, 22 px rows, hover, wheel, scrollbar | ✅ | screenshot + child probe |
| Multi-tab (one Scintilla window per tab) | ✅ | `--diag` tab list |
| New tab (Ctrl+N / menu / palette) | ✅ | `--demo-new` → `tabs=2`, `tab[0]` unchanged |
| Split view, two groups, per-group tab strips (Ctrl+\\) | ✅ | two children visible; collapse verified |
| Find / replace / goto overlay (all-match highlight, `1 of N`, replace one/all, Ctrl+F/H/G) | ✅ | `--demo-find`, end-to-end replace → `gamma beta gamma` |
| Find in files (8-worker mmap) | ✅ | `tests/search_test.cpp`, `--demo-search` |
| Search view: workspace-scoped results tree (file → matches), match highlight, `N results in M files`, include/exclude globs edited in the view | ✅ | `tests/searchview_test.cpp`, `--search-check` (4 results in 2 files, then Replace All) |
| Bracket/quote auto-closing (VS Code autoClosingPairs): pair, overtype, selection wrap, empty-pair Backspace | ✅ | `tests/autopair_test.cpp`, `--pair-check` (5/5) |
| Hover / Quick Info over the mouse or Ctrl+K Ctrl+I | ✅ | `--hover-check` with pyright → `visible=1`, `class Greeter()` |
| Editor context menu (Definition / Declaration / Type Definition / Implementations / References / Peek, Rename, Change All, Format, clipboard, palette) | ✅ | `--ctx-check` with pyright on a symbol, all six navigation items present |
| Symbol navigation: definition, declaration, implementation, type definition, references (LSP `Location`/`LocationLink`) | ✅ | `--ctx-check`, `tests/lsp_test.cpp` |
| Rename symbol (F2, `textDocument/rename`, WorkspaceEdit applied per file, one undo step) | ✅ | LSP request path; cross-file writes applied on disk |
| Multi-cursor and line commands (Ctrl+D/Ctrl+Shift+L, Ctrl+Alt+Up/Down, Shift+Alt+I, Ctrl+Shift+K, Alt+Up/Down, Shift+Alt+Up/Down, Ctrl+/, Ctrl+K Ctrl+X) | ✅ | `Ctrl+D` and the modifiers are wired through `editorSubclass` |
| Source Control Graph in the left sidebar (Source Control activity item / Ctrl+Shift+G): a 22 px "GRAPH" pane header with the `SCMHistoryTitle` toolbar (repository picker when >1 repository, refs picker with multi-select All/Auto/branches/remote branches/tags and label, go to current, fetch all, pull/push ref or publish, refresh, overflow `…` with View as List/Tree), VS Code `scmGraph` 11 px swimlanes / 22 px rows / `scmGraph.*` colours, node radii from scmHistory.ts (HEAD ring, merge rings), current+remote ref badges as 18 px pills with the author at 0.9em/70 %, the git extension's delayed history-item hover (author, relative/absolute date, full message, shortstat, refs, hash), wheel scrolling and its own scrollbar | ✅ | `--git-check` (also dumps `graph_actions=… filter=… refs=… revs=…`, the hover markdown and widget bounds; multi-repo temp workspace shows `pickRepository`); branched test repo renders 82 commits; screenshot |
| Text encoding: detect UTF-8/UTF-8 BOM/UTF-16 LE/BE/ANSI; Reopen with Encoding / Save with Encoding (UTF-8, UTF-8 BOM, UTF-16 LE/BE, GBK, GB18030, Big5, Shift-JIS, EUC-KR, Windows-1252, System ANSI); status-bar picker | ✅ | GBK/UTF-16 test files open correctly and round-trip through Save with Encoding |
| Line endings: detect LF/CRLF/CR; status-bar LF/CRLF/CR picker (`SCI_CONVERTEOLS`, marks dirty) | ✅ | CRLF test file shows CRLF and converts without changing the text |
| Save All (Ctrl+K S) / Revert File | ✅ | File menu, command palette, Ctrl+K S |
| Quick Open (Ctrl+P): workspace-relative file list in the quick input, fuzzy filtered, opens the chosen file; Go menu entry "Go to File..." | ✅ | typed query filters to `src\main.cpp` and opens it; 5 000-file scan cap |
| Go to Symbol (Ctrl+Shift+O): `textDocument/documentSymbol` flattened into the quick input, jumps to the selection start; Go menu entry | ✅ | pyright on a Python class/def file → Greeter/__init__/greet/main, choosing `main` lands on `def main()` |
| Format Document (Shift+Alt+F via the active language server, one undo step) | ✅ | clangd formatting proven; request path is generic |
| Command palette (Ctrl+Shift+P, EN+ZH, owned popup + real EDIT) | ✅ | `tests/palette_test.cpp`, `--demo-palette`, command-centre click |
| Autocomplete: semantic LSP labels when a server runs; otherwise document words + Lexilla keywords + standard-library vocabulary (Java JDK, Python stdlib, JS/Go/Rust/PHP APIs); HTML/XML element suggestions; `>` auto-closes tags | ✅ | Python popup with pyright (`active=1`); Java popup without jdtls via JDK vocabulary (`active=1`); `tests/autotag_test.cpp`; `--tag-check` |
| Hex viewer: binary auto-detection, mmap, virtual rows, 16/8/4-byte adaptive columns, ASCII gutter, thin scrollbar, read-only | ✅ | opened `NightCode.exe` → `NC_HexViewer visible=True`; status shows byte count |
| Image viewer: WIC decode (PNG/JPEG/GIF/BMP/ICO/TIFF/WebP), checkerboard, fit/actual, Ctrl+wheel and +/- zoom, drag pan | ✅ | opened `icon.png` → `NC_ImageViewer visible=True`, `256 × 256 100%`, status `Image` |
| KanadeAI chat sidebar: view title, welcome, bubbles, markdown + code blocks, hover actions, live streaming + tool rows | ✅ real backend | `--ai-chat`, `--demo-chat`, diag `chat ... ai_history/last_len/last_tools` |
| KanadeAI inline chat (`Ctrl+I`) zone: composer, attach/model, scrollable response, Accept applies edit | ✅ real backend | `--ai-inline`, diag `inline ... response=` |
| KanadeAI ghost text at the caret | ✅ mock | `--demo-ghost` |
| Minimap: `minimap.ts` metrics (proportional width from `MINIMAP_GUTTER_WIDTH`/`maxColumn`, 1×2 px character atlas, `minimapSlider.*` slider, `mouseover` slider, click-to-scroll, left `scrollbar.shadow` edge) | ✅ | diag `minimap width=96 char=1x2 ink=20606`; `NIGHTCODE_NO_MINIMAP=1` disables |
| KanadeAI providers/models: DeepSeek V4 Pro/Flash, Claude Opus/Sonnet/Fable, GPT-6.2/6 Sol, GLM-5, Kimi K3, custom; per-model effort | ✅ | `--models-dialog`, `--models-check` |
| KanadeAI sessions: JSON per turn, newest restored on launch, history menu | ✅ | `--ai-chat` → restart → `--diag` |
| KanadeAI `@` workspace file picker + attachments | ✅ | `--mention-check`, `--mention-insert-check` |
| Explorer↔editor and editor↔chat sashes (drag, hover line, double-click reset) | ✅ | `--sash-check` |
| KanadeAI agent loop + 23 tools (SSE, approvals, jobs, terminals, web) | ✅ | `--ai-check`, `--ai-check-tools`, `--ai-edit`, `tests/ai_test.cpp` |
| Chat markdown parser/layout | ✅ unit tested | `tests/chatmarkdown_test.cpp` |
| Markdown Preview / Markdown Editor (custom-editor modes, live split) | ✅ native | `--preview-md`, `--markdown-editor-md`, screenshots |
| Markdown preview scroll cost: measured document cache + offscreen-block clipping (40 wheel steps over a 3 200-line document) | ✅ | `--preview-check` → cached `layouts=0 paints=40 ms=344`; `NIGHTCODE_NO_MD_CACHE=1` → `layouts=40 paints=40 ms=21906` (≈63×) |
| Open Folder uses the Vista+ shell picker (`IFileOpenDialog` + `FOS_PICKFOLDERS`), not `SHBrowseForFolder` | ✅ | File menu / welcome page → dialog is the modern Explorer-style one |
| VS Code modal dialog widget (scrim 30%, 500 px min box, 48 px codicon, 18/22 message, 13/22 detail, right-aligned text buttons, Esc/Enter) | ✅ reusable | `--demo-dialog` → `build\dialog-check.txt` `w=586 h=176 ink=103136` |
| VS Code notification toast (bottom-right, 450 px max, 4 px radius, severity codicon, auto-dismiss 10/12/15 s) | ✅ reusable | `--demo-infobar` → `build\infobar-check.txt` `visible=1 w=450 h=42 ink=18900` |
| Embedded `icon.ico`, NightCode-branded VS Code file-type `.ico`, window icon follows active file | ✅ | `assets/fileicons/nightcode`, WM_GETICON |
| Per-user file associations (`OpenWithProgids` + ProgIDs, 47 extensions) | ✅ code | File menu / `--register-associations` (sandbox denies registry writes) |
| Custom titlebar: menu bar + command centre + window controls, native caption removed | ✅ | screenshot, hit-test / drag / min / max |
| Dirty tab dot (hover → X), save prompt on close and on window close | ✅ | typed edit → dot, close → `Unsaved Changes` dialog |
| Keyboard shortcuts from menu hints (global, not only when editor has focus) | ✅ | Ctrl+Shift+P / Ctrl+N posted-key tests |
| High-DPI: per-monitor manifest, `WM_DPICHANGED`, chat/preview/ghost font re-creation | ✅ | synthetic 144 DPI `WM_DPICHANGED` |
| Menu bar (VS Code 1.104 order + 35 px row + `文件(F)` mnemonics + command centre) | ✅ | screenshot, `NC_MenuPopup` PrintWindow |
| **Bottom panel: 问题 / 输出 / 调试控制台 / 终端 / 端口** | ✅ | screenshot, `--demo-terminal` |
| **Panel title bar metrics** (35 px, 11 px uppercase tabs, 10 px padding, 1 px inset active border, 22 px action icons, 1 px panel border) | ✅ | `themes/tokens.json` sources |
| **Problems view** (language-server errors/warnings, icon colours, `Ln, Col`, click to jump) | ✅ | pyright: 2 errors on a bad Python file; clangd 1 error in `main.cpp` |
| **Terminal sessions** (120 px tab list, 22 px rows, active left bar, kill/clear/new, Ctrl+PageUp/PageDown) | ✅ | `--demo-terminal`, diag `terminal_sessions` |
| **Terminal scrollback** (1000 lines/session, wheel, scrollbar, stays put while output arrives) | ✅ | `for /l %i in (1,1,40) do @echo line-%i` + wheel |
| **Terminal mouse** (click focus, drag select, double-click word, right-click copyPaste) | ✅ | selection screenshot + clipboard read |
| **Terminal find** (Ctrl+F, 419 px widget, count `1 / 11`, prev/next, Aa/ab/.*, whole scrollback) | ✅ | `--demo-terminal-find`, screenshot |
| **Panel maximise/restore and draggable 4 px sash** | ✅ | panel rect h 220 ↔ 474, drag to 300 |
| UTF-8 terminal output and banner (nested cmd + `chcp 65001`) | ✅ | Chinese banner renders correctly |
| Terminal colour, PSReadLine prediction/menu, CJK width and astral glyphs | ✅ | `tests/terminal_test.cpp` (ConPTY child sees no redirected stdout; wide/astral cell layout); manual colour/PSReadLine probe |
| Terminal default profile, PowerShell shell integration (cwd/command state), Ctrl+Click links | ✅ | `tests/terminal_test.cpp` (OSC 633/7 parsing), `tests/settings_test.cpp`, live `cd` updates diagnostics to `cwd=C:\Windows`, Ctrl+Click README opens a tab |
| LSP client: per-language server discovery/start (clangd, pyright, typescript-language-server, gopls, rust-analyzer, jdtls, Lua/Ruby/PHP/CMake/TOML/HTML/CSS/JSON/YAML servers), diagnostics, Ctrl+Space completion, F12 definition, formatting; one server process at a time | ✅ servers optional | `tests/lsp_test.cpp`; `--lsp-check` with pyright → `language=python errors=2 completion=200` |
| i18n (en / sc / tc / ja, follows Windows UI language, switchable live) | ✅ | static_assert on table size, `tests/i18n_test.cpp` |
| Settings model (`%APPDATA%\NightCode\settings.json`): `editor.*` + `files.*` + `workbench.colorTheme`, `[language]` overrides, JSONC (comments, trailing commas) | ✅ | `tests/settings_test.cpp`, `--settings-check` |
| Settings editor (`Ctrl+,`): VS Code 1.104 Settings Editor layout, searchable category tree, User scope, real controls for each setting | ✅ | `--settings-ui-check`, screenshot |
| Extensions view / market: data-only themes, languages and skills from `index.json`; install, disable, loading bar, per-row reasons | ✅ data-only | `--ext-check`, `tests/extensions_test.cpp` |
| Breadcrumbs bar with file path and editor-type dropdown; toggleable, editor shrinks/grows with it | ✅ | `--ui-check` |
| Indent guides (`editor.guides.indentation`) | ✅ | `SCI_SETINDENTATIONGUIDES` |
| Indentation: per-editor `tabSize`/`insertSpaces`, `editor.detectIndentation` (content sniffing), status-bar picker (Indent Using Spaces/Tabs, Change Tab Display Size, Detect from Content, Convert to Spaces/Tabs, Trim Trailing Whitespace) | ✅ | `--diag` `options tabSize=2 useTabs=0` on a 2-space file; `--settings-check` |
| Save participants: trim trailing whitespace, insert final newline, trim final newlines; `editor.formatOnSave` (LSP formatting before the write) | ✅ | `tests/settings_test.cpp`, `--settings-check` |
| Auto save (`files.autoSave` off/afterDelay/onFocusChange/onWindowChange + delay) and external-change detection (clean → silent reload, dirty → prompt) | ✅ | timer 33; `--diag` `settings autoSave=` |
| Folding: Lexilla fold properties, 4 px glyph margin at the line height, codicon chevrons, `Ctrl+K Ctrl+L` / `Ctrl+K Ctrl+0` / `Ctrl+K Ctrl+J` | ✅ | `--fold-check` → `headers=6 contracted=2` |
| Editor split sash is draggable (`g_splitRatio`, 120 px minimum per group, double-click resets to 50 %) | ✅ | `--sash-check` → `before=0.500 dragged=0.800 reset=0.500` |
| Editor tab context menu (Close / Close Others / Close to the Right / Pin-Unpin / Copy Path / Copy Relative Path / Reveal in Explorer); pinned tabs sort first and show the pin glyph | ✅ | `--tab-check` → `active_after=0 pinned=1`, `close_others before=2 after=1` |
| Colour theme picker (View → Colour Theme) over the bundled 1.104 themes (`dark_plus`, `dark_modern`, `dark_vs`), `include` chains resolved, choice stored in `workbench.colorTheme` | ✅ | `--theme dark_vs` / `--theme "Default Dark Modern"` → diag `theme name=… file=…` |
| Code actions (`Ctrl+.`): `textDocument/codeAction` with the caret line's diagnostics as context, results in the command palette, `WorkspaceEdit.changes` / `documentChanges` applied through the rename path | ✅ parse+apply | `tests/lsp_test.cpp` (shapes), `--codeaction-check` |
| Find: preserve case (`Alt+P` + the replace-row toggle), query history (`Alt+Up/Down`), find in selection (`Alt+L`) | ✅ | `--find-check` → `FOO Foo foo` → `BAZ Baz baz`, `whole=8 scoped=1` |
| Source Control view: 35 px "SOURCE CONTROL" part title (refresh), 22 px "CHANGES" pane header (Collapse/Expand All Repositories with multiple repositories), a scrolling tree whose repositories are expanded nodes with the `RepositoryRenderer` row (twisty, repo/repo-selected, bold name, branch/checkout status, sync/publish status, commit, refresh, `…` overflow, count badge) and their own commit box (placeholder `消息(Ctrl+Enter 在“main”提交)`) + Commit button with dropdown + "Staged Changes"/"Changes" groups with count badges and hover actions, 22 px file rows with icon, name, dimmed folder, git status letter in its `gitDecoration.*` colour, per-row hover actions; write operations run asynchronously with VS Code's in-progress button (disabled at 0.4 opacity, `sync~spin` icon, Committing/Synchronizing/Publishing label/tooltip); repositories from the workspace BFS scan load lazily when their rows are painted (summary for collapsed, full change list for expanded, 16-entry cap with off-screen eviction; the graph loads only for the active repository) | ✅ | `--scm-check` (throwaway repo: 4 rows, diff, stage → commit → 0), `--git-check` (`slots=… detail_loaded=… tree_nodes=…`, `D:\Dev` 31 repos / 93 nodes), `tests/scmview_test.cpp`, `tests/scm_test.cpp` |
| Side-by-side diff editor tab (HEAD↔index, index↔worktree, or two commits), line backgrounds from `diffEditor.*LineBackground`, word-level spans from `diffEditor.*TextBackground`, 1:1 synchronised scrolling; clicking a Source Control Graph commit opens the git extension's multi-file diff page (260 px file list with A/D/M/R letters + the selected file's diff) | ✅ | `--scm-check` → `diff file=a.txt rows=5 added=2 removed=1`; `--timeline-check` → `timeline_diff=1 … commit_diff=1 files=… multi=1`; `tests/diff_test.cpp` |
| Git remote/branch actions: Push (with `--set-upstream` when the branch has none), Pull, branch picker | ✅ code | committed to no CI; `git push`/`pull` go through the user's credential helper |
| Search view with real inputs: query box (Aa / ab / .* toggles inside the field), replace box with the preserve-case toggle and the Replace All icon action, "files to include" / "files to exclude" behind the ellipsis (with the exclude-settings toggle), debounced live search, "N results in M files - Open in editor", 22 px rows with count badge and hover actions (Dismiss / Replace All in file) | ✅ | `--search-check` → `4 results in 2 files`, then `Replaced 4 in 2 files`; `--sidebar-check` dumps the boxes; `tests/replace_test.cpp` |
| Replace in files: literal / whole-word / regex with `$1` capture expansion, preserve case, binary and size skips, temp-file + rename write | ✅ | `tests/replace_test.cpp` |
| Editor session restore: tabs per group, active group/tab, split ratio, caret/anchor, scroll, folded ranges, mode/language/encoding/EOL/indentation, pinned/preview state and dirty/untitled content; JSON under `workspaceState`, saved over 2 s and on close | ✅ | `--session-check`, `tests/editorstate_test.cpp` |
| Explorer file operations: inline New File/New Folder/Rename, Move to Recycle Bin (Shift+Delete permanent), title actions, context menu and F2/Delete; open tabs follow renames | ✅ | `--explorer-check`, `tests/explorerops_test.cpp` |
| Preview tabs and tab drag/file drop: single-click preview in italic, replacement in place, double-click pins; drag reorder and cross-group move (two groups); dropped files open in the target group | ✅ | `--tabs-check` |
| Outline view under the Explorer tree: `textDocument/documentSymbol` tree, 22 px rows, SymbolKind icons, collapse/expand and collapse/expand all actions, click opens the selection start; refreshed after edits | ✅ | `--lsp-check` diagnostic `outline symbols=4 rows=4` |
| Timeline view under Outline: the active file's git history (`git log --follow --name-status`, renames followed), 22 px rows, git-commit icon, message + author + short relative timestamp, staged copy first, click opens a diff against the previous commit, refresh action; follows the active editor and refreshes after SCM operations | ✅ | `--timeline-check` → `rows=50 … timeline_diff=1 tab_title=main.cpp (c22ce7cc) ↔ main.cpp (67d31bec)` |
| Signature Help: server trigger characters, Ctrl+Shift+Space, overload Up/Down, active-parameter and signature documentation | ✅ | `--signature-check` (`visible=1 signatures=1`) |
| Completion documentation and snippets: `completionItem/resolve` docs panel, `insertTextFormat: 2` snippets with tabstops/choices/mirrors/variables, Tab/Shift+Tab navigation | ✅ | `--lsp-check` diagnostic `suggest lsp_items=9 docs_visible=1`, `tests/snippet_test.cpp` |
| AI Workspace Edit review: every file tool is staged and diffed before any write; the modal review has one checkbox per hunk (or per file for new/deleted/binary/large sets) and a compact diff preview; Keep applies only checked hunks | ✅ model+UI | `tests/editreview_test.cpp`, `tests/ai_test.cpp` |
| AI file checkpoints: the chat overflow menu has Undo Last AI Edit, restoring the pre-edit content (or deleting a newly created file) from a stack of 20 snapshots | ✅ | code path in `EditorAiHost` |

## Touch input (2026-12-03)

Windows sends touch as `WM_TOUCH` only to windows that called `RegisterTouchWindow`;
without it the finger is promoted to a mouse, so a drag in Scintilla selected text and a
swipe did nothing. Both the shell and every Scintilla child now register, and
`src/touch.cpp` turns the finger sequence into the gestures VS Code's own recogniser
(`src/vs/base/browser/touch.ts`) defines:

| Gesture | Behaviour |
|---|---|
| Tap | Replayed as `WM_LBUTTONDOWN`/`UP` at the release point: the shell opens tabs, menu titles, welcome rows, status-bar pickers; the editor places the caret through Scintilla's own hit test |
| Double tap (second tap within 400 ms, `touch.ts:84`) | Scintilla counts the repeated DOWN itself with `GetDoubleClickTime()`, so the word under the finger is selected |
| Drag | Scrolls: `SCI_LINESCROLL` for the editor (sub-line remainder carried in `panCarryY`), pixel offsets for the explorer list and the Source Control graph. A drag never also clicks |
| Release | Inertia from the last four samples with VS Code's `SCROLL_FRICTION` −0.005 px/ms² (`touch.ts:71,298-330`), on timer 45 at 16 ms |
| Hold 700 ms (`touch.ts:73`) | Editor context menu at the finger (`showEditorContextMenu`); chrome right-click replay |
| Two-finger pinch | Editor zoom in Scintilla points via `SCI_SETZOOM`, accumulated in 20 % steps (inferred; VS Code's gesture layer has no pinch) |

Thresholds live in `themes/tokens.json` (`touchHoldDelay` 700, `touchTapSlop` 30,
`touchTapCountWindow` 400) so a DPI change rescales the slop; the friction is a physics
constant and stays in `src/touch.cpp`.

Verification: `.\build\NightCode.exe --touch-check` writes `build\touch-check.txt`:

```
editor=1 pan=1 lines=5
tap=1 line=12
double_tap=1 word=beta
hold=1
pinch=1 zoom=2
inertia=1 frames=15
shell_tap=1 activity=1
```

The same sequences are unit tested in `tests/touch_test.cpp` (tap / double-tap window /
hold / pan / pinch / inertia / two-finger tap). The chat panel, terminal panel, Markdown
preview, hex/image viewers use the shared `src/touchwin.*` helper: one-finger drag scrolls
or pans with inertia, taps replay the existing click path, the terminal adds double-tap word
selection, and the image viewer pinches to zoom. A long press or two-finger tap selects the
word under the finger in the editor and opens the context menu. Still missing: selection
handles / drag-to-extend a selection, minimap touch, and touch-dragging the scrollbar slider
(the shell's scrollbar is still mouse-only).

## Search view inputs and replace in files (2026-12-02)

The last item of §3 in `docs/vscode-feature-gaps.md`: the query box used to be the
word under the caret rather than an input, and there was no replace at all.

- **`src/search.*`** grew `findMatchesInBuffer()` — the one matcher — and
  `replaceInFiles()`. `findInFiles()` now calls the same function per file, so a hit
  in the result tree is exactly what Replace All would rewrite; a future change to
  the matching rules cannot make the two disagree.
- **`replaceInFiles()`** rewrites each file through a sibling `.ncreplace` temp file
  and `MoveFileEx`, so an interrupted run cannot leave a half-written source file.
  It skips binary files and files past `maxFileSize` the way the scanner does, and
  an invalid regex is reported **before** any file is touched.
- **Regex replacement** expands `$0`..`$9` and `$$` like JavaScript's
  `String.replace`; a zero-length match copies one byte and advances instead of
  looping.
- **The view** (`paintSearchInputs` in main.cpp) is four child `EDIT`s, like the SCM
  commit box: the query with codicon `case-sensitive` / `whole-word` / `regex`
  toggles inside its right edge, the replace box behind a chevron, and the include /
  exclude pair behind a "more" button. Typing debounces for 350 ms (timer 40) so a
  keystroke does not start a directory walk; Enter searches immediately; Replace All
  re-runs the query afterwards and keeps its own status report.
- **`Ctrl+Shift+F` changed behaviour**: it now opens the view with the caret's word
  prefilled and the focus in the query box (VS Code's behaviour) instead of running
  a search the user cannot see or edit.
- **`src/textcase.hpp`** holds the preserveCase rule so the find widget and
  Replace All apply the same one; `FindBar::applyPreserveCase` delegates to it.

## Source Control: staging, commit box and diff editor (2026-12-02)

`docs/vscode-feature-gaps.md` §6 asked for a staging list, a commit box and a diff
editor. All three are in, plus push/pull and a branch picker.

- **`src/scm.*`** is the write side of the git front end (`src/gitgraph.*` is the read
  side). It runs `git.exe` **directly** — resolved from `PATH` with Git for Windows'
  install locations as a fallback — rather than through `cmd.exe`, so a path with
  `&`, `%` or a quote cannot be reinterpreted by the shell. Arguments are quoted
  with the `CommandLineToArgvW` rules and every path is passed after `--`.
  stdout and stderr share one pipe (git reports failures on stderr), and a reader
  thread keeps a full pipe from blocking while the timeout is enforced.
- **Credentials are never handled here.** `git push` / `git pull` run with the
  user's configured credential helper, which on Windows is Git Credential Manager:
  it opens the browser for the GitHub sign-in and stores the token in Windows
  Credential Manager. NightCode does not see, store or forward a token, and it does
  **not** ship an OAuth client id (VS Code's belongs to Microsoft, and reusing it
  would be impersonation).
- **`src/scmview.*`** is the view state: the staged/unstaged split, the collapsible
  groups, the flattened row list and the commit-message state (`canCommit()` needs
  both a non-blank message and at least one staged file). It has no Win32
  dependency and is unit tested.
- **`src/diff.*`** is the line diff: a longest-common-subsequence over line hashes
  after the common prefix and suffix are stripped, then removals and additions are
  paired into "changed" rows. A diff whose middle would need more than 4 M table
  cells falls back to "all removed, then all added" and says so.
- **`src/diffview.*`** is the diff tab: two read-only Scintilla panes, each fed a
  display text built from the diff rows (one line per row on both sides, so the
  panes are 1:1 and the scroll offset can simply be copied). Line backgrounds use
  `diffEditor.insertedLineBackground` / `removedLineBackground`, blended over the
  editor background because Scintilla markers take an opaque `COLORREF`.
- **Side pairs** follow the git extension: an unstaged change compares the index
  against the working tree, a staged one compares HEAD against the index, and an
  untracked file has an empty left side.
- **GitHub sign-in**: no UI. Push/Pull delegate to git; if GCM has never seen the
  host, its own window/browser flow appears. A token in `settings.json` is not a
  supported feature (and not needed).

## Settings, folding, themes and code actions (2026-12-01)

This round closed the P1 items in `docs/vscode-feature-gaps.md` that do not need a
new subsystem. Values and behaviour come from the 1.104 sources, not from
invention; the few that could not be read locally are marked.

- **`src/settings.*`** is the new VS Code settings model. `Settings` holds an
  `EditorSettings` (tabSize 4, insertSpaces true, detectIndentation true,
  trimAutoWhitespace true, trimTrailingWhitespace false, insertFinalNewline false,
  trimFinalNewlines false, formatOnSave false, folding true, foldingHighlight true,
  guides.indentation true, bracketPairColorization true,
  showFoldingControls "mouseover", renderWhitespace "selection"), the `files.*`
  trio (autoSave off on desktop with 1000 ms delay, saveConflictResolution
  "askUser") and `workbench.colorTheme`. Defaults are the 1.104 values from
  `src/vs/editor/common/config/editorOptions.ts` and
  `contrib/files/browser/files.contribution.ts`. The file lives at
  `%APPDATA%\NightCode\settings.json` with the same `<exe>` / cwd fallback chain as
  `models.json`, and `[python]`-style language sections override the base.
- **JSONC**: `json.hpp` now accepts trailing commas (it already accepted `//` and
  `/* */`). VS Code's own theme files use both, so this was required to load them.
  The parser's error strings now carry a byte offset.
- **Indentation** is per tab, seeded from the language's settings and replaced by
  `nc::guessIndentation()` when `editor.detectIndentation` is on. That function is
  the documented subset of VS Code's `guessIndentation`: first 1000 lines, leading
  whitespace runs, tabs-vs-spaces by line count, tab size from the GCD of the space
  runs. `src/vs/editor/common/model/indentation.ts` is not in the local reference
  tree and the network was unavailable, so this is **not** a byte-for-byte port —
  it is marked as such here and in the code.
- **Save participants** run in `saveTab`, not in the writer: trailing whitespace,
  final newline, and `editor.formatOnSave` (which defers the write to the
  formatting reply through `g_saveAfterFormat`).
- **Folding** uses the Lexilla `fold` / `fold.html` lexer properties and Scintilla's
  `SC_MARKNUM_*` slots with codicon chevrons decoded as RGBA images
  (`nc::loadAssetRgba` + `SCI_MARKERDEFINERGBAIMAGE`). The glyph margin (margin 2)
  is sized to `SCI_TEXTHEIGHT`, which is what VS Code computes for its glyph margin.
- **Themes**: `Theme::loadFromFile` resolves `include` the way
  `colorThemeData.ts` does (child `colors` override key by key, `tokenColors`
  concatenate parent-then-child). `themes/dark_vs.json` and
  `themes/dark_modern.json` are the unmodified 1.104 files; `dark_modern` therefore
  pulls in our `dark_plus.json`.
- **Code actions** go through the command palette (`PaletteCodeActions`, ids from
  `kCodeActionCommandBase` = 40000) because that overlay is already a real list with
  a filter box. Actions carrying only a server `command` are listed but report that
  they cannot run: there is no client command registry to execute them.
- **Find** gained `preserveCaseFor()` (all-caps → caps, Capitalised → capitalised,
  else lower case), Alt+P / Alt+L toggles and Alt+Up/Down history.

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

## KanadeAI frontend, rebuilt against VS Code 1.104.0/1.148.0 (2026-11-29)

The MIT `microsoft/vscode-copilot-chat` repository cannot supply a reusable frontend: it is
a TypeScript extension for the VS Code host, and the chat view itself lives in VS Code core's
DOM. NightCode bans WebView2, so the shell is native GDI. This round replaces the original
placeholder with a component-by-component port of the 1.104 chat view.

**Sources used** (downloaded to `build/vscode-ref/`, not committed): 1.104.0 `chat.css`,
`chatViewWelcome.css`, `codeBlockPart.css`, `chatInputPart.ts`, `chatLayoutService.ts`,
`chatWidget.ts`, `chatListRenderer.ts`, `chatColors.ts`, `inlineChat.css`,
`inlineChatWidget.ts`, `inlineChatZoneWidget.ts`, `codiconsLibrary.ts`; 1.148.0
`widget/media/chat.css`, `widget/media/chatViewWelcome.css`, `widget/chatContentParts/media/codeBlockPart.css`,
`widget/input/chatInputPart.ts` and `baseSizes.ts`.

**`ChatPanel`** (`src/chatpanel.cpp`)

- 35 px view title ("CHAT" uppercase, 11 px, `sideBarTitle.foreground`), 22 px actions
  (new chat, history, more). History is in-memory; "more" hides the panel.
- Empty state follows 1.148.0 `chatViewWelcome.css`: 40 px icon, 24 px icon margin,
  13 px semibold title, 12 px `descriptionForeground` message at max 280 px.
- Requests use the latest right-aligned bubble: `chat.requestBubbleBackground`
  (selection @ 30%), 6 px radius, 8×12 padding, max 90%, fit-content width; rows use
  6 px vertical padding (first request 20 px).
- Responses have no avatar/name (1.104 hides the default "GitHub Copilot" identity), start
  8 px below the row top, and use `chatmarkdown.cpp`: headings (20/16/14), paragraphs
  (13 px, 20 px line height, 16 px gap), bullets/numbers (24/28 px indent), inline code,
  links, blockquotes and fenced code blocks with C-like syntax colours and a floating
  language/copy toolbar at `top:-15px` that appears on hover.
- Hover footer (also visible on the newest response): copy, thumbs up, thumbs down,
  regenerate; selected votes use the `inputOption.active*` colours. Actions operate on the
  message/clipboard; regenerate re-streams the preceding request.
- Composer follows 1.148.0 `chatInputPart.ts`: 24 px side margins, 4 px top/12 px bottom
  part padding, 8 px input radius, 6 px container padding, 12 px editor padding, context chip
  (18 px, 11 px label, Seti icon, close), attach + mode ("Ask/Edit/Agent") + model
  ("deepseek-chat" / "deepseek-reasoner") pickers, and a circular primary send button
  (`arrow-up`, `stop-circle` while streaming). Enter sends, Shift+Enter inserts a newline,
  Esc hides the panel. The composer grows with the text and caps at 220 px.
- List scrolling: wheel, 10 px overlay scrollbar with draggable thumb, and the 27 px
  "scroll down" button when not at the bottom. New output sticks to the bottom unless the
  user scrolled up.
- Replies stream from `AiSession` (`src/ai.cpp`) through `kAiEventMessage`; tool calls appear
  as compact `read_file · path` rows above the Markdown answer, with a `Working...`/tool status
  line until the turn finishes. Stop cancels the HTTP request and marks the partial answer.

**`InlineChat`** (`src/inlinechat.cpp`)

- A `WS_POPUP` zone below the caret, spanning the editor text area (line-number margins
  excluded), max 42% of the editor height, 8 px radius, 1 px `chat.requestBorder` and a
  drop shadow. This replaces the old fixed 460×190 popup.
- Composer on top (input container, attach, model, send, close); request line in muted
  13 px; Markdown response below with its own scrollbar when it overflows; status row with
  `Working...` and `Accept`/`Discard` text buttons (18 px, secondary button colours).
- `--demo-inline` seeds a request + response; the widget is created lazily and re-bound to
  the active editor in `layoutChildren()`.

**`GhostText`** is unchanged: a click-through layered popup at the caret, mock completion,
Tab inserts, any other key dismisses.

## KanadeAI backend, native C++ (2026-11-29)

`docs/kanadeai.md` is the full reference; this is the state summary.

- **Real model**: `AiSession` (`src/ai.cpp`) streams over WinHTTP and parses SSE itself
  (`SseParser`, byte-split safe, unit tested). Three wires: OpenAI Chat Completions,
  OpenAI Responses, Anthropic Messages. Current DeepSeek ids are `deepseek-v4-pro` /
  `deepseek-flash`; the old `deepseek-chat` / `deepseek-reasoner` are retired and mapped on
  load.
- **Providers**: `models.json` plus the model dialog — DeepSeek, Claude, OpenAI, GLM, Kimi
  and a custom OpenAI-compatible entry. Each stores base URL, key, model and reasoning effort;
  the dialog writes the file and reloads the picker. `deepseek-v4-pro` and
  `deepseek-flash` were live-tested; the Responses/Anthropic transports were live-tested
  through DeepSeek's compatibility endpoints.
- **Agent loop**: model → `tool_calls` → execute → append `role: tool` results → next model
  step, up to `maxSteps` (24). This is a C++ rewrite of the DSH loop shape, not a port of its
  Cordis packages.
- **Tools**: 23 model-facing tools in five families. Workspace: `read_file`, `list_dir`,
  `grep`, `glob`, `read_image`, `edit_file`, `write_file`, `apply_patch`, `get_diagnostics`.
  Session state: `todo_write` (rendered as a task list) and `ask_user_question` (its options
  become dialog buttons). Background work: `run_command` with `run_in_background`, plus
  `job_output` / `job_list` / `job_kill`. Persistent shells: `terminal_open` / `terminal_send` /
  `terminal_read` / `terminal_signal` / `terminal_close` / `terminal_list` over the panel's own
  ConPTY. Network: `web_search` (DeepSeek's Anthropic-compatible `web_search_20250305`) and
  `web_fetch`. Paths are constrained to `weakly_canonical(workspace)` — including `glob`'s
  pattern prefix; `edit_file` requires a unique match and tolerates CRLF-vs-LF; `apply_patch`
  validates the whole patch before writing anything; `run_command` uses a job object with
  timeout/cancel kill; all text output is truncated to 60 KB, and `read_image` travels as an
  image block instead of base64 text.
- **Editor integration**: reads prefer the open Scintilla buffer; edits write the file and
  replace the open buffer through `kAiWriteDocMessage` (undo preserved, caret/scroll restored,
  save point cleared). The agent thread never calls `SCI_*`.
- **Permissions**: View Only refuses edits/commands; Workspace Edit calls `AiHost::confirm`
  (modal `MessageBox`) per action; Full Access skips it.
- **Sessions**: every finished/stopped turn writes a JSON under
  `%APPDATA%\NightCode\sessions\` (fallback `<exe>\sessions`); launch restores the newest;
  the history menu loads files. The model history is replayed, tool rows are restored too.
- **@ files**: typing `@` in the composer opens a non-activating workspace picker; Enter/Tab
  inserts `@path` (quoted when needed); sending attaches the file text as `<attachments>`.
- **Persona / environment / anti-AI**: `prompts/kanade.md` is loaded at runtime and also
  carries the NightCode environment notes and “不要有 AI 味” rules; every chat/inline turn
  prepends `<context>Current time: ...` (plus active file/selection), so time injection does
  not churn the system prefix.
- **UI events**: `kAiEventMessage` drains a queue; the panel appends streamed text and one
  tool row per call. Stop aborts the request.
- **Verification**: `--ai-check`, `--ai-check-tools`, `--ai-chat`, `--ai-inline`,
  `--ai-inline-apply`, `--ai-edit`, `--models-check`, `--sash-check`, `--mention-check`,
  `--mention-insert-check`. `tests/ai_test.cpp` covers SSE, edit semantics, path escape, the
  five tool families and the read_image path; `tests/applypatch_test.cpp`,
  `tests/glob_test.cpp` and `tests/chatmarkdown_test.cpp` cover the patch dialect, the glob
  rules and table cells.
- **Not implemented**: ACP or any `dsh` subprocess, parallel tool calls, diff
  preview/checkpoints, request retry, UTF-8 → ACP conversion for legacy source files, any web
  search provider other than DeepSeek, `ask_user_question`'s DSH `timed` mode (a question that
  stays answerable after a timeout — the tool loop is synchronous and there is no session event
  replay), and POSIX terminal signals (a Windows console only has Ctrl+C).
  `ask_user_question`'s `multi_select` and per-option `description` *are* implemented: the
  options render as checkable rows, and `tests/ai_test.cpp` drives them through a scripted host.


**Markdown Preview / Markdown Editor**

VS Code 1.148.0 ships two custom editors for Markdown (`vscode.markdown.preview.editor` and
`vscode.markdown.editor`). NightCode exposes the same three choices from **View → Text
Editor / Markdown Preview / Markdown Editor** and the command palette (`Ctrl+Shift+V` opens
preview):

- **Text Editor** is the existing Scintilla document.
- **Markdown Preview** (`src/markdownpreview.cpp`) is a read-only GDI window over the editor
  area, using the same Markdown model with preview typography: 14 px/22 px body, 26 px side
  padding, 1em top padding, 28/21/18 px headings, h1/h2 rules, syntax-coloured code blocks,
  nested lists, task checkboxes, pipe tables (with column alignment), local images (WIC),
  blockquotes, clickable links, a small HTML subset, basic inline math and a scrollbar.
- **Markdown Editor** is a native approximation: source Scintilla on the left and the live
  preview on the right. Edits schedule a 120 ms preview refresh. It is **not** the 1.148.0
  contenteditable WYSIWYG editor (that implementation is a webview package and cannot be
  reused under the no-WebView2 rule).

The file mode is per tab and survives tab switches. `--preview-md` and `--markdown-editor-md`
open a file directly in either mode for testing.

**File icons and associations**

- `icon.ico` is embedded as resource 1 and used for the window class/taskbar.
- The shipped Windows file-type icons are generated into `assets/fileicons/nightcode/`
  from the exact VS Code `resources/win32/*.ico` set (`assets/fileicons/vscode/`, retained as
  the source). `tools/replace-vscode-logo.py` keeps frames below 64 px untouched, replaces the
  blue VS Code badge at 64/96/128/256 with the supplied `16.png`/`32.png`/`48.png` logo, and
  rewrites the ICO with correct bottom-up DIB frames plus a PNG 256 px frame. The window icon
  and `DefaultIcon` use the branded set.
- **File → Register File Associations...** (or `NightCode.exe --register-associations`)
  writes per-user `HKCU\Software\Classes` entries: `OpenWithProgids`, `Applications\NightCode.exe`
  and a `NightCode.<ext>` ProgID with `DefaultIcon` + `shell\open\command`, for the extension
  list in `src/fileassociation.cpp`. It does **not** silently replace an existing default
  handler; use Windows' "Open with" to make NightCode the default if desired.
- The registry writer is denied in the agent sandbox (all C++ `RegCreateKeyEx` calls return
  ERROR_ACCESS_DENIED there), so the registration path could not be exercised end-to-end from
  this session. The generated registry layout was verified with `reg.exe` separately.

**Tokens added** to `themes/tokens.json` and `Theme` (all with a `file:line` or an explicit
`inferred` source): chat/inline-chat/welcome metrics refreshed against 1.148.0, four Markdown
preview metrics, and the chat/button/link colours kept from the 1.104 palette. `chatWidth`
stays 300 px (secondary sidebar default). `loadTokens()` now reads every chat metric even
though the binary still uses the `Theme` defaults.

*(Historical note removed: the native KanadeAI backend, model picker, streaming tool loop and inline chat edit apply are now implemented; see the KanadeAI section above.)*

## Why the terminal used to be unusable (fixed)

Three independent bugs, each enough on its own:

1. **Mouse**: the panel is a custom child window; `DefWindowProc` does not move focus on
   click, so typing kept going to the editor. `WM_LBUTTONDOWN` now calls `SetFocus`.
2. **The child bypassed ConPTY**: the first fix pointed the child's stdin at the same pipe
   that `CreatePseudoConsole` reads (the child and ConPTY raced, so every keystroke was lost),
   then switched to `hStdInput = nullptr` with stdout/stderr still piped. That made input
   arrive, but it also made stdout bypass ConPTY: no SGR colour, and PowerShell saw redirected
   output, so PSReadLine prediction/menu completion stayed off. The working form hands all
   three standard handles to the pseudo console (`STARTF_USESTDHANDLES` with
   `INVALID_HANDLE_VALUE` ×3, `bInheritHandles = FALSE`), which is now pinned by
   `tests/terminal_test.cpp`.
3. **The shell was not UTF-8 and its first paint could be wiped**: `chcp 65001` sent as input
   made ConPTY re-render the buffer on the code page change, with the cursor at home. The
   shell now starts as `cmd /k "chcp 65001>nul & cmd"`; the inner cmd inherits code page
   65001, so both the banner and all output are UTF-8.

Every session also owns a kill-on-close job object, because the interactive shell is now a
grandchild (`cmd -> cmd`): killing a session drops two `cmd.exe` processes, not one.

## Startup: where the milliseconds are

Measured 2026-12-13 (warm cache, `NIGHTCODE_TRACE=1` → `build\trace.txt`, which now stamps
every marker with `process=` ms from process creation to the first statement of `wWinMain`
and `t=` ms since then):

```
windows-visible (5 runs)     welcome 66 ms median   one file 84 ms median   notepad.exe 27 ms
process -> the loader + static CRT finished      8 ms
our init before ShowWindow                      42 ms   (12 eagerly created child windows ~20,
                                                        fonts/theme/settings/D2D ~5, file+LSP ~22)
first paint after ShowWindow                    71 ms   (of which Scintilla's D3D11 device ~23)
```

So the loader is ~6 % of startup; the cost is our own initialisation and the first paint. That
is why splitting the single exe into several DLLs cannot make it faster: Windows demand-pages
one image (untouched pages are never read), while every extra module adds a `LoadLibrary`, a
relocation pass, `DllMain` and its own import fixups — and this build links the UCRT/libc++
statically, so a multi-module layout would either duplicate that code or add a runtime DLL.
`NIGHTCODE_GDI=1` removes the 23 ms D3D device (see the memory section for what it costs in
rendering quality).

## Memory: what the 26 MB means

Task Manager's "Memory" column is the **private working set**. Measured 2026-12-13 with
`Get-Counter "\Process(NightCode)\Working Set - Private"` and `Get-Process`:

```
welcome page, no file:        26 MB private / 54 MB total working set
one small file, DirectWrite:  51 MB private / 81 MB total working set
one small file, GDI text:     28 MB private / 56 MB total working set
50 MB file (many lines):     135 MB total working set / 123 MB commit
50 MB file (one line):       ~430 MB working set — see below
```

The private number is flat over time (no leak). The project target is 50–90 MB idle, so the
build sits inside it — but **opening any file costs ~25 MB**, even a 300-byte one: that is
Scintilla's `SC_TECHNOLOGY_DIRECTWRITE` surface creating a D3D11 device + DXGI swap chain.
`SC_TECHNOLOGY_DIRECTWRITEDC` (DirectWrite text into a GDI DC, no swap chain) measured 45 MB;
`NIGHTCODE_GDI=1` measures 28 MB. DirectWrite stays the default because it renders crisper
glyphs with ligatures; the cheap path is the documented opt-in.

The 50 MB file used to cost 182 MB because Scintilla keeps one style byte per character and
the large-file path that installs a `SC_DOCUMENTOPTION_STYLES_NONE` document was lost in the
one-window-per-tab rewrite while this file kept claiming it worked. Restored in
`createTabEditor(styleless)`: 182 → 135 MB, and `--diag` prints
`document styles=none|allocated large=0|1` so the path is checkable.

**One pathological case remains**: a 50 MB file that is a *single line* costs ~430 MB, because
Scintilla's `LineLayout` allocates a text buffer, a style buffer and a position array per
character of the line being laid out. Nothing in NightCode can bound that (there is no
max-line-length message), and the file is still editable; splitting such a file or opening it
in the hex viewer avoids it. VS Code has the same shape of problem for minified files.

## Known bugs / limitations

| Item | Detail |
|---|---|
| Settings editor | `Ctrl+,` opens the Settings editor (search, category tree, User scope, real controls for each row). It writes `settings.json`; a change made outside NightCode still needs a restart because the file is not watched, and there is no Workspace scope tab yet. |
| `renderWhitespace` | Scintilla can only show all white space or the white space after indentation, so "trailing" and "selection" both map to `SCWS_VISIBLEAFTERINDENT`. |
| Indentation guessing | Not a port of VS Code's `guessIndentation` (source not available locally); the GCD-of-space-runs heuristic is documented in `settings.hpp`. |
| Folding strategy | `editor.foldingStrategy` is ignored: fold ranges come from Lexilla ("auto" would need LSP folding ranges). `editor.foldingHighlight` has no equivalent (Scintilla colours the margin, not the collapsed lines). |
| Code actions | Only actions with a `WorkspaceEdit` are applied. Actions that are just a server `command` (e.g. some organize-imports) are listed and refused. No lightbulb, no `only` filters, no automatic (on-cursor-move) triggering, no resolve round-trip. |
| Theme picker | Lists whatever `themes\*.json` exists: the three dark 1.104 themes (`dark_plus`, `dark_modern`, `dark_vs`) plus `hc_black` and `hc_light`; the label is the theme file's `name`. No Default Light+ theme and no thumbnail previews. The shell chrome is repainted in place, but child windows that cached a palette (terminal, chat, hover) refresh on their next paint. |
| Tab drag / drop | Tabs can be dragged within/across the two groups and files can be dropped on a group/tab strip. Dropping on an editor edge does not create another group, and the model is still capped at two groups. Ctrl+drag copy is not implemented. |
| Auto save | `files.autoSave` cannot save untitled buffers (VS Code asks for a name first); `onWindowChange` behaves like `onFocusChange` because there is one window. |
| External change | Detected with a 2 s `GetFileAttributesEx` poll (timestamp + size), not `ReadDirectoryChangesW`, so a change with an identical size and timestamp within the same 2 s window can be missed. |
| No terminal split panes | `+` creates a new session (new tab), not a side-by-side split; VS Code's Ctrl+Shift+5 is not implemented |
| Shell integration is PowerShell-only | PowerShell 5.1/7 get an injected OSC 633 script (cwd, command line, running state, exit code) and the parser also accepts OSC 7/133/1337; cmd and Git Bash do not get an injected script yet. Command decorations, command navigation and sticky scroll are not drawn. New terminals start in the opened workspace folder (a session started before the folder and not yet typed into is respawned there; one already in use keeps its cwd). The default profile is automatic: PowerShell 7, then Windows PowerShell, then Command Prompt, then Git Bash; `terminal.integrated.defaultProfile.windows` pins another. |
| Output / Debug Console / Ports | Empty placeholder bodies; only Problems and Terminal have content |
| Scrollback reflow | 1000 lines per session; resizing truncates history to the new column count instead of reflowing |
| Terminal context menu | Right-click is copyPaste (VS Code's Windows default); Shift+right-click does not open a menu |
| Find | Editor find has case / whole-word / regex, preserve case, query history and find-in-selection. Regex uses Scintilla's C++11 engine, so replacement backreferences are `\1`; the terminal find widget uses `std::wregex` and has no preserve-case/history. |
| Right pane in the 1.147 UI | This build follows 1.104's 35 px flat panel title, not 1.147's rounded redesign |
| Editor split | The sash is draggable (120 px minimum per group, double-click resets to 50 %), but there are still only two groups. |
| LSP completion | VS Code suggest-widget renderer plus a docs panel driven by `completionItem/resolve`; `insertTextFormat: 2` snippets support tabstops, defaults, choices, mirrors and variables, with Tab/Shift+Tab navigation. Snippet transformations (`${var/regex/format}`) are not supported; the docs panel is shown whenever the focused item has docs (VS Code leaves it behind Show More by default). Only one server process runs at a time. |
| Diagnostics | Kept for the reported URI; Problems lists all reported files but the squiggles only apply to the active file |
| Line height | 1.35 ratio is in tokens; `SCI_SETEXTRAASCENT/DESCENT` is ignored by this Scintilla build |
| Session restore | Restores clean/dirty tabs per group, active group/tab, split ratio, caret/anchor, first visible line, x-offset, folded ranges, language/encoding/EOL/indentation, pinned/preview and unsaved text. Diff and Settings tabs are not saved, and the two-group limit applies to the saved layout. |
| Files over 20 MB | Opened with the null lexer and a `SC_DOCUMENTOPTION_STYLES_NONE` document (no per-character style array, so no colours). Changing the language with Ctrl+K M cannot colour such a tab — the styles are a no-op in that document — and the same trade VS Code makes for large files. |
| Quick Open | Workspace file scan (max 5 000 files, skips `.git`, `node_modules`, `build`, `out`, `third_party`, `refs`, …); no file watcher/index, so a huge tree costs a scan on each Ctrl+P. |
| Encoding | Per-tab detection and Reopen/Save with Encoding are implemented. No auto-guess setting, no UTF-32, no per-language default; characters the target code page cannot represent become `?` without a warning. UTF-16 without a BOM is still classified as binary. |
| Source Control Graph | History in the left sidebar with the full `SCMHistoryTitle` toolbar (repository picker for multi-repo workspaces, multi-select refs picker with All/Auto/branch/remote/tag groups, go-to-current, fetch all, pull/push ref, publish, refresh, overflow `…` holding trailing actions and the List/Tree mode toggle). The graph is loaded only for the active repository; the repository tree loads status lazily for rows on screen. Still missing: the view-mode toggle is state-only (rows always render in tree layout), no base ref in the Auto filter (no merge-base computation), no expandable commit detail/file tree (clicking a commit opens the multi-file diff page instead), no hover actions on rows beyond the detail hover, max 300 commits per load with "Load More Commits". |
| Source Control polish | The commit input is a plain `EDIT` (no reference completion, no preview). File rows carry the status letter and `+N −M` and per-row hover actions. No folder tree. Write operations run on a worker thread with the Commit→Publish→Sync button state; `--scm-check` **commits** to the folder it is given, so only point it at a throwaway repository. |
| Timeline limits | File timeline only (no workspace timeline, pinning, source filtering, compare-selected or load more); the first 50 commits are loaded and the view is initially expanded at 200 DIP like Outline. |
| Search view polish | The query and replace fields are real inputs, with per-file Replace All. Still missing: replace preview, per-match replace, search history, search-in-open-editors/changed-files and the "Search again" links of the no-results state. Include/exclude are plain glob lists. Replace All rewrites whole files, so an already-open tab is reloaded instead of keeping its undo history. |
| Comment toggling | Fixed: `lineCommentToken()` / `blockCommentOpen()` return `nullptr` for languages without that comment form; the old code built `std::string(nullptr)` and crashed in ucrtbase. |
| KanadeAI backend | Real streaming + tool loop over Chat Completions / Responses / Anthropic. Workspace Edit stages file tools and shows a per-hunk review with a text diff preview; Full Access auto-applies; Undo Last AI Edit restores file snapshots (no chat rollback). **No ACP/DSH subprocess, no parallel tool calls, no retry, no image input, no side-by-side diff view.** |
| KanadeAI approvals | **View Only** refuses writes; **Workspace Edit** stages edits into the review dialog (per-hunk checkboxes) and still asks before commands; **Full Access** does not ask. No "always allow in this workspace", no command allow-list. |
| KanadeAI model picker | Provider list from `models.json`; the dialog presets DeepSeek/Claude/OpenAI/GLM/Kimi/custom, base URL, key, model and reasoning effort. Non-DeepSeek providers are implemented from their docs but were only live-tested through DeepSeek's Responses/Anthropic compatibility endpoints. |
| KanadeAI mode picker | 仅查看 / 工作区修改 / 完全权限; the last one skips confirmations. |
| KanadeAI history | Persisted as `%APPDATA%\NightCode\sessions\*.json` (or `<exe>\sessions` fallback); newest is restored on launch, history menu loads files. No cross-device sync, no DSH log replay. |
| KanadeAI rendering | Markdown subset: headings, paragraphs, lists, tables, blockquotes, bold/italic, links, inline code, fenced code, plus one tool row per call. Table cells now run the inline parser (bold/italic/code/links), so `**bold**` no longer shows asterisks. No images, collapsible tool cards, checkpoints. Links are coloured but not clickable. |
| KanadeAI code blocks | Long lines clip at the block edge (no horizontal scroll); syntax colours come from a small C-like lexer, not Lexilla. |
| KanadeAI selection | Messages are painted text, so there is no drag-selection in the transcript; the footer Copy action copies the whole response and code blocks have their own copy button. |
| KanadeAI input | Native multiline `EDIT`, so its internal line spacing is tighter than VS Code's 20 px editor; the composer height itself targets the 20 px grid. The hint is painted by the EDIT and is not text. |
| KanadeAI inline actions | Accept applies the first fenced block (or the whole answer) to the current selection via `SCI_REPLACESEL`; Discard and close do not edit. No diff view, no per-hunk apply. |
| KanadeAI inline placement | The zone is an owned overlay below the caret; it covers the following editor lines instead of pushing them down as VS Code's real zone widget does. |
| KanadeAI inline composer | Attach and model controls are drawn but not wired; inline chat always runs the default model with tools disabled. |
| Markdown preview | Renders headings/paragraphs/lists/task lists/tables/images/blockquotes/inline code/code/links/h1-h2 rules, a small HTML subset and basic inline math. No full KaTeX (fractions/environments), remote images, or HTML tables/scripts. |
| Markdown Editor | Native split source + live preview, not the 1.148.0 contenteditable WYSIWYG custom editor. The split is fixed at 50%; source and preview scroll positions are synchronised proportionally. |
| File associations | Per-user `OpenWithProgids`/ProgID only; it does not silently take over the default handler. Registration could not be run end-to-end in the agent sandbox (registry writes are denied there). |
| Ghost suggestions | Deterministic mock (`std::`, `ret`, `for`, `if`); not model output. The old `// TODO:` suggestion on an empty line was removed — it was noise, not a completion |
| Extensions | Data-only: a theme is a VS Code theme JSON, a language is a registry row plus an LSP command, a skill is Markdown. No DLL, helper process or code plugin; the plugin architecture in `docs/plugin-architecture.md` is still a proposal. A contributed language must name a Lexilla lexer the binary already links and a built-in style-id role map. |
| Animation | Not implemented; renderer is immediate-mode D2D into a window DC |

## Terminal internals worth knowing

- `VtScreen` (`src/terminal.cpp`) holds the visible grid plus a bounded `deque` of history
  lines and the OSC 0/2 title. `lineCell()`/`lineText()` address history then the visible
  grid; `scrolledLines()` lets a scrolled-up view stay on the same text while output arrives.
  A cell has a width: CJK/fullwidth/emoji glyphs use a lead (`width=2`) and a trailing
  (`width=0`) cell; `lineText()` skips the trailing cell and turns astral code points into
  UTF-16 surrogate pairs. The optional column maps it returns are what terminal find uses to
  highlight the right columns after a wide glyph.
- `Terminal` owns the ConPTY, reader thread, and a 300–400 ms "suppress the post-resize
  re-render" window. `resize()` calls `ResizePseudoConsole` only when the cell count changes.
  Its child gets **no inherited standard handles**: `STARTF_USESTDHANDLES` with all three
  `INVALID_HANDLE_VALUE` and `bInheritHandles = FALSE`. Passing NightCode's pipe ends made
  the child bypass ConPTY, which removed all SGR colour and made PowerShell treat stdout as
  redirected (PSReadLine prediction/menu completion disabled). The start directory is passed
  to `CreateProcessW` from `TerminalPanel`'s workspace folder.
- The GDI renderer draws ASCII in runs with Consolas, and CJK/astral/combining cells one at a
  time with fallback faces (Microsoft YaHei UI, SimSun, Segoe UI Symbol/Emoji). Windows'
  conhost uses ECH (`CSI n X`) while rewriting a cooked prompt line; `VtScreen` implements
  `X`, `P` and `@`, so Backspace no longer leaves the old command tail visible.
- Cursor-only repaints are real: `moveCursor`, newline, carriage return, backspace and tab set
  `dirty_`, so the shell's Left/Right echo repaints the block cursor without a mouse click.
- Shell integration: `src/shellintegration.cpp` writes
  `%LOCALAPPDATA%\NightCode\shell\NightCodeShellIntegration.ps1`; the PowerShell profiles
  launch it with `-ExecutionPolicy Bypass -NoExit -Command . $env:NIGHTCODE_SHELL_INTEGRATION`.
  The script emits OSC 633 `A/B/C/D/E/P;Cwd` (and the `HasRichCommandDetection`/
  `IsWindows` properties). `VtScreen::finishOsc` parses OSC 633, FinalTerm OSC 133,
  OSC 7 and iTerm2 OSC 1337; cwd, command running, last command and exit code are exposed on
  the screen. There is no polling and no per-frame cost. `cmd`/Git Bash are not injected.
- Ctrl+Click links: `TerminalPanel::linkAtCell` builds a one-byte-per-column row (non-ASCII
  cells become spaces), runs the existing LinkComputer for `http(s)/file` URLs, and resolves
  absolute or cwd-relative Windows paths that exist on disk. Hover under Ctrl underlines the
  link and switches to the hand cursor; the callback opens URLs via the shell, files as editor
  tabs, and directories in Explorer.
- `TerminalPanel` is one GDI window: offscreen `BitBlt`, header, session list, terminal grid,
  scrollbar, find widget. It owns all mouse/keyboard handling, so the shell only docks it.
- The find widget is a real `EDIT` child (IME/caret for free) with codicon toggles and count
  painted around it; EN_CHANGE re-runs the search over the whole scrollback (limit 20000).
- The session list is hidden with one session (VS Code `tabs.hideCondition: singleTerminal`);
  the title bar then shows the single session as a pill.

## Where the code is

| Concern | File |
|---|---|
| Shell, layout, tabs/split, explorer, status bar, scrollbars, encoding pickers | `src/main.cpp` |
| Git model (`git log`, lanes, status/diff) | `src/gitgraph.cpp` |
| Source Control Graph view state + sidebar rows | `src/gitgraphview.cpp`, `src/main.cpp` (`paintSourceControlSidebar`) |
| Panel window, title bar, sessions, find, selection, Ctrl+Click links | `src/terminalpanel.cpp` |
| Generated PowerShell shell-integration script | `src/shellintegration.cpp` |
| VT parser + scrollback + title + ConPTY | `src/terminal.cpp` |
| Command palette model | `src/palette.cpp` |
| LSP client | `src/lsp.cpp` |
| KanadeAI agent backend (providers, SSE, tools, sessions) | `src/ai.cpp` |
| KanadeAI provider/model dialog | `src/modeldialog.cpp` |
| KanadeAI @ file picker | `src/mentionpopup.cpp` |
| KanadeAI chat sidebar + composer | `src/chatpanel.cpp` |
| Chat markdown layout/paint | `src/chatmarkdown.cpp` |
| Inline chat zone | `src/inlinechat.cpp` |
| Plugin/DLL plan | `docs/plugin-architecture.md` |
| DSH backend assessment | `docs/dsh-backend-assessment.md` |
| KanadeAI backend reference | `docs/kanadeai.md` |
| Theme + token loading | `src/theme.cpp`, `themes/tokens.json` |
| Touch gestures (tap / hold / pan / pinch / inertia) | `src/touch.cpp`, wired in `src/main.cpp` (`dispatchTouch`, `editorTouchScroll`, `shellTouchTap`) |
| Strings | `src/i18n.cpp` (positional table, static_assert) |
| Icon rasteriser | `src/icons.cpp` (codicon.ttf + seti.ttf at runtime, 4x supersampled, cached); `tools/make-icons.py` only regenerates `src/iconglyphs.inc` |

## Design notes from this round

- **Panel title metrics** are VS Code 1.104: 35 px, 1 px `panel.border` on top, 11 px
  uppercase labels, 2 px×10 px padding, 1 px active indicator inset 10 px and 6 px above the
  bottom edge, 22 px action buttons (16 px icon), 1 px × 16 px separator before
  maximise/close. Terminal session list: 120 px wide, 22 px rows, 1 px
  `terminal.tab.activeBorder` on the active row's left edge.
- **Terminal find metrics**: 419 px wide, 4 px padding, 20×20 buttons with 3 px gaps, 73 px
  result column, 13 px input font, placeholder "Find". Enter = previous, Shift+Enter = next
  (VS Code's inverted binding for the terminal).
- **Icons are vector fonts now, not baked PNGs.** `src/icons.cpp` renders `codicon.ttf`
  and `seti.ttf` at the requested pixel size (4x supersampled, tinted, cached); Seti colours
  come from `vs-seti-icon-theme.json`. The 1 976 icon PNGs (1.82 MB) were deleted and
  `assets/icons/` has no icon PNGs left. The empty-editor watermark is `assets/svg/logo.svg`
  rasterised at runtime and recoloured black at 30% opacity (the old letterpress tone).
  Measured by `tests/icons_test.cpp`; exact `sizeDip` rasterisation fixed the blurry 20 px
  welcome icons and the 3x glyph canvas removed the bottom-edge clipping on activity icons.

## Suggested next steps

The latest audit lives in `docs/vscode-feature-gaps.md`. The remaining high-value gaps are:

1. More than two editor groups (the VS Code grid), edge-drop splits and Ctrl+drag copy of tabs.
2. A real side-by-side diff view inside the AI review (the review dialog currently shows a
   compact text diff and per-hunk checkboxes), plus chat-turn rollback and Redo for checkpoints.
3. SCM: history-item base ref in the Auto filter (merge base), a workspace timeline, list-layout
   rows for the Graph view mode toggle, and "ignore whitespace"/per-file controls in the
   multi-file diff page.
4. Settings: Workspace scope and watching `settings.json` for external changes.
5. Language features beyond Signature Help: semantic tokens, inlay hints, call/type hierarchy,
   real Peek References and completion-item documentation toggled behind Show More. (Peek
   Definition now uses a real inline peek widget: header, preview highlight and result tree.)
6. Terminal split panes and shell-integration decorations/navigation (cwd + command detection are in; Git Bash/cmd injection is not); Sticky Scroll; snippet transformations
   (`${var/regex/format}`); full KaTeX and remote images in the Markdown preview.

Debugger/DAP, arbitrary-code plugins and remote development stay out of scope for the current
native, low-memory design. See the gap doc for the complete list and priorities.
