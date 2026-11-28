# Notepad4 feature specification (behavioural, for NightCode)

Behavioural description of Notepad4, derived by reading its source only. No Notepad4 code is
copied here — this is a specification, not an implementation.

**Baseline.** `refs/notepad4` at Scintilla 5.6.9 / Lexilla 5.5.5 / Boost regex 7.0.1
(`version.txt:5-23`). Notepad4 itself is Notepad2-Mod lineage (`version.txt:1-3`).

**Citation convention.** All paths are relative to `D:\Dev\nightcode\refs\notepad4\`.
`src/...` is Notepad4; `scintilla/...` is its patched Scintilla (used only to explain what
Notepad4 relies on; NightCode links upstream Scintilla, so anything marked
**Notepad4-only patch** must be replaced).

**Licensing note.** Notepad4 is BSD-3-Clause, bundled Scintilla/Lexilla are HPND
(`License.txt`). Behaviour may be reimplemented freely; files in this spec are read-only
references.

## 0. Key findings (read this first)

1. **Undo depth is unlimited** — there is no step limit, no ini key, no API call that bounds
   it; only memory. `SCI_SETUNDOSAVE` does not exist; the real message is `SCI_SETSAVEPOINT`
   (2014), plus `SCI_SETUNDOSAVEPOINT` (2791) which Notepad4 does not use. §1.1.
2. **Save point drives dirty state**, with a second, independent dirty cause: the current
   encoding differing from the load-time encoding. §1.5.
3. **Find/Replace is built on `SCI_FINDTEXTFULL` with explicit ranges**, not
   `SCI_SEARCHANCHOR`/`SCI_SEARCHNEXT`. Wrap is a modal confirmation, never silent. §2.2, §2.5.
4. **Regex engine is selectable at runtime**: Boost `wregex` (ECMAScript, icase unless match
   case) vs Scintilla's built-in POSIX-style engine. "Transform backslashes" is the extended
   mode and is mutually exclusive with regex/wildcard. §2.3.
5. **Find All has no results list** — hits become indicators (`INDIC_ROUNDBOX`), optionally
   bookmarks, optionally a multi-selection, and a count in the status bar, computed
   incrementally on an idle timer. §2.7.
6. **There is no Find in Files in Notepad4 at all.** The project points users at a separate
   ripgrep GUI (`.NET`) instead. §3 — this is the one area with nothing to mirror.
7. **Goto-line refuses out-of-range input** (no clamping), and an empty line box turns the
   column box into an absolute character offset. §4.1.
8. **Encoding detection is a 12-step heuristic ladder** with per-extension priors, SIMD UTF-8 /
   UTF-16 / line-ending scanners, and a two-signal binary test. §5.
9. **Line endings are decided by majority vote**, with a warning dialog for mixed files. §5.5.
10. **Settings are a UTF-16 INI** with per-resolution window-position sections and a
    style mini-language (`font:`, `size:`, `fore:`, `back:`, `bold`). §6.

---

## 1. Undo / redo

### 1.1 There is no step limit — and no limit setting

The task assumption "how many steps / where the limit is configured" does not hold for this
codebase:

- There is **no** `SCI_SETUNDOSAVE` message anywhere (that identifier does not exist in
  Scintilla either). The two real messages are `SCI_SETSAVEPOINT` (2014) and the newer
  `SCI_SETUNDOSAVEPOINT` (2791) — `scintilla/include/Scintilla.h:60`, `:352`.
- Notepad4 only ever calls `SCI_SETSAVEPOINT`, through one wrapper:
  `SciCall_SetSavePoint()` at `src/SciCall.h:82-84`. `SCI_SETUNDOSAVEPOINT` /
  `SCI_GETUNDOSAVEPOINT` are never called by `src/` (grep over all of `src/`).
- Undo depth is **not** limited in `Edit.cpp`, `Helpers.cpp`, or anywhere else. There is no
  `UndoLimit` / `MaxUndo` / `iUndo` setting in the ini (`src/Notepad4.cpp:5128-5356` is the
  complete settings load; no undo key). `SCI_SETUNDOCOLLECTION` is only used as on/off around
  document replacement, never to bound depth (`src/Edit.cpp:146`, `:185`, `:227`, `:244`,
  `:275`, `:293`).
- Therefore depth is bounded only by memory. Scintilla's undo history is an append-only
  growable array: `UndoHistory::AppendAction()` pushes when full and truncates the redo tail,
  with no cap (`scintilla/src/UndoHistory.cxx:397-408`), and removed text is kept in a scrap
  stack (`UndoHistory.cxx:407`). So one action ≈ one `SplitVector` entry plus the scrap bytes.

The only *practical* ceiling Notepad4 acknowledges is that Scintilla's undo action index is a
32-bit `int`: before calling `SCI_CONVERTEOLS` it refuses to proceed if
`lineCount + SCI_GETUNDOACTIONS >= MAX_SMALL_FILE_SIZE` (`2^31-16`), with the comment
"Scintilla undo stack is indexed with int" — `src/Edit.cpp:4394-4398`, `src/Edit.h:511`,
`src/SciCall.h:278-280`.

**Consequence for NightCode:** if you want a bounded undo history (VS Code-like), that is a
*new* decision, not a Notepad4 behaviour to match. No Notepad4 UI exposes it and no ini key
changes it.

### 1.2 Lifecycle: where the undo buffer is created and destroyed

Every document (re)load goes through `EditSetNewText()` (`src/Edit.cpp:137-192`):

1. `SCI_SETCHANGEHISTORY` disabled, `SCI_SETUNDOSELECTIONHISTORY` disabled,
   `SCI_SETUNDOCOLLECTION(false)`, `SCI_EMPTYUNDOBUFFER`, `SCI_CLEARALL`, clear markers,
   x-offset 0 — `src/Edit.cpp:144-150`.
2. Optional upgrade to a large-file document (`SC_DOCUMENTOPTION_TEXT_LARGE`) —
   `src/Edit.cpp:152-163`.
3. Bulk load with `SC_MOD_NONE` so the load is not undoable, then restore the event mask —
   `src/Edit.cpp:167-183`.
4. Re-enable collection, empty the buffer again, **set the save point**, restore change
   history and undo-selection-history — `src/Edit.cpp:185-189`.

So: loading a file always yields an empty undo stack and a clean save point, and even the
"append text" of the load itself is discarded. Same pattern, with small variations, in
`EditConvertText()` (`src/Edit.cpp:222-250`) and `EditConvertToLargeMode()`
(`src/Edit.cpp:270-298`).

`SciCall_EmptyUndoBuffer()` is `SCI_EMPTYUNDOBUFFER` (2175) — `src/SciCall.h:246-248`.

### 1.3 Undo/redo commands and enablement

- `IDT_EDIT_UNDO`/`IDM_EDIT_UNDO` → `SCI_UNDO`; `IDT_EDIT_REDO`/`IDM_EDIT_REDO` → `SCI_REDO`.
  No pre-checks, no grouping wrappers: `src/Notepad4.cpp:3072-3080`.
- Menu items are enabled from `SCI_CANUNDO` / `SCI_CANREDO` on every menu refresh:
  `src/Notepad4.cpp:2406-2407`; toolbar buttons likewise `src/Notepad4.cpp:6463-6464`.
- Accelerators: Undo = `Alt+Backspace`, `Ctrl+Z`, `Ctrl+Shift+Y`; Redo = `Ctrl+Y`,
  `Ctrl+Shift+Z` (`src/resource.h:540-541`). Notepad4 deliberately remapped
  `Ctrl+Shift+Z` from Undo to Redo (`doc/Notepad2.txt:314-315`).

### 1.4 Undo grouping (`SCI_BEGINUNDOACTION` / `SCI_ENDUNDOACTION`)

Two wrappers exist (`src/SciCall.h:262-276`):

| wrapper | sends (wParam, lParam) | effect |
|---|---|---|
| `SciCall_BeginUndoAction()` / `EndUndoAction()` | `(0, 0)` | plain undo group |
| `SciCall_BeginBatchUpdate(bNoUndoGroup=false)` / `EndBatchUpdate()` | `(bNoUndoGroup, 1)` | undo group **plus** a UI/notification batch |
| `SciCall_BeginBatchUpdate(true)` | `(1, 1)` | batch only, no undo group |

**This is a Notepad4 Scintilla patch, and the arguments do not mean what the upstream API
documents.** The patched handler interprets *both* parameters
(`scintilla/src/Editor.cxx:6810-6826`):

- `wParam != 0` → skip the document undo action (`wParam` is literally "no undo group");
  `wParam == 0` → call `Document::BeginUndoAction()`.
- `lParam != 0` → also call `Editor::BeginBatchUpdate()` / `EndBatchUpdate()`.

`BeginBatchUpdate` is depth-counted (`scintilla/win32/ScintillaWin.cxx:3034-3058`): at depth 1
it saves and clears the modification event mask, records the undo-action count and line count,
and sends `WM_SETREDRAW(FALSE)`. `EndBatchUpdate` restores the mask, re-enables redraw,
invalidates, and — only if the undo-action count changed — emits **one** synthetic
`SCN_MODIFIED` carrying the total `linesAdded`. Net effect: a bulk edit produces a single
undo step, one repaint, and one modification notification instead of thousands.

Upstream Scintilla ignores both arguments and just opens the undo action
(`third_party/scintilla/src/Editor.cxx:6754-6756`), so NightCode must not rely on the batch
semantics — it needs its own redraw suppression (e.g. `WM_SETREDRAW` around the loop) and its
own deferred `SCN_MODIFIED` accounting.

Grouped operations in Notepad4 (each is one undo step). `BeginUndoAction`/`EndUndoAction` sites
in `src/Edit.cpp`: `2924-2943` (modify-lines: prefix/append per line), `3039-3184`
(enclose-selection / insert-tag style bulk edit), `3240-3254`, `3334-3402` (case conversion /
full-width mapping), `3487-3514` (pad with spaces, skipped when the caller already opened a
batch — see `bNoUndoGroup`), `3570-3577` (delete line left), `3606-3616` (delete line right),
`3641-3659` (strip trailing blanks, non-regex fallback), `3685-3694` (strip leading blanks
fallback), `3793-3817`, `4115-4260` (sort lines / column sort), and `5818-5855` (Replace All).

**Replace All is exactly one undo step and one repaint**: `SciCall_BeginBatchUpdate()` is
emitted only when the first replacement happens (`src/Edit.cpp:5817-5819`) and the matching
`EndBatchUpdate` only if at least one replacement happened (`src/Edit.cpp:5854-5857`).
Replace-In-Selection groups only when the caller passes `EditReplaceAllFlag_UndoGroup`
(`src/Edit.cpp:5886-5888`, `:5922-5925`); the dialog's "In Selection" button passes
`EditReplaceAllFlag_Default`, which is `UndoGroup | ShowInfo` (enum order at
`src/Edit.h:250-254`). The trim commands that replace via regex also use the grouped path:
`src/Edit.cpp:3631-3635`, `:3674-3679`.

### 1.5 Save point and the "modified" flag

- Save point is set in two places only: at the end of a document load (`src/Edit.cpp:187`,
  `:246`, `:295`) and after a successful file write (`src/Edit.cpp:1288-1291`).
- **On save**: `EditSaveFile()` writes the file; if the write succeeded and this is not a
  "save copy", it calls `SCI_SETSAVEPOINT` — `src/Edit.cpp:1287-1292`. A failed write leaves
  the document dirty.
  - `FileSaveFlag_SaveCopy` deliberately does **not** move the save point
    (`src/Edit.cpp:1289`), so "Save Copy" keeps the document modified.
  - `FileSaveFlag_UpdateTimestamp` never writes data, so it does not set the save point
    (`src/Edit.cpp:1253` guards the write block).
- The UI does not poll `SCI_GETMODIFY` / `EM_GETMODIFY`; it reacts to Scintilla
  notifications:
  - `SCN_SAVEPOINTREACHED` → `bDocumentModified = false`, and **`iOriginalEncoding =
    iCurrentEncoding`**, then refresh title/toolbar — `src/Notepad4.cpp:4891-4895`.
  - `SCN_SAVEPOINTLEFT` → `bDocumentModified = true` — `src/Notepad4.cpp:4919-4922`.
- "Modified" is a Boolean OR of two independent facts:
  `bDocumentModified || iCurrentEncoding != iOriginalEncoding`
  (`src/Notepad4.cpp:404-406`). Changing the encoding (via the Encoding menu) therefore marks
  the document dirty *without any text edit* and without touching the undo stack; switching
  back to the original encoding un-dirties it immediately, because the test is a direct
  comparison against `iOriginalEncoding` (which `SCN_SAVEPOINTREACHED` refreshes).
- `SCN_MODIFIED` bumps a revision counter used by autosave (`dwCurrentDocReversion`,
  `src/Notepad4.cpp:4880-4885`) and refreshes the cached line/column status
  (`src/Notepad4.cpp:4883`).
- File menu "Save" / toolbar Save are enabled from the same predicate
  (`src/Notepad4.cpp:2381-2383`, `:6462`), and `FileSave()` early-outs when nothing is
  modified (`src/Notepad4.cpp:7085`).

### 1.6 What saving does to the document text

Save is not a pure write; it can perform two edit operations **and they land in the undo
history** (`src/Edit.cpp:1162-1172`), which is important because it means the user can undo a
save-time normalisation:

- `bFixLineEndings` (`FixLineEndings`, default false) → `EditEnsureConsistentLineEndings()`
  → `SCI_CONVERTEOLS(eolMode)` guarded by the int-index check
  (`src/Edit.cpp:4389-4416`, `:1164-1166`).
- `bAutoStripBlanks` (`FixTrailingBlanks`, default false) → `EditStripTrailingBlanks(true)`,
  itself one undo group (`src/Edit.cpp:1168-1171`, `:3641-3659`).
  Both are skipped for `FileSaveFlag_EndSession`/`UpdateTimestamp` and read-only mode
  (`src/Edit.cpp:1162`).
- Encoding is converted on the way out (UTF-8 → UTF-16/ANSI) and a BOM is written per the
  encoding flags (`src/Edit.cpp:1208-1275`). Lossy ANSI conversion asks the user first and can
  abort the save (`src/Edit.cpp:1221-1247`).

### 1.7 Change-history margin and undo-selection restore (visible "undo" affordances)

- `SCI_SETCHANGEHISTORY` (`2780`) is set to the saved option after every load
  (`src/Edit.cpp:188`). Default is **disabled** (`src/Notepad4.cpp:5256`, ini
  `ChangeHistoryMarker`, `src/Notepad4.cpp:5532`). The View menu toggle sets
  `SC_CHANGE_HISTORY_ENABLED | SC_CHANGE_HISTORY_MARKERS` (`src/Notepad4.cpp:3900-3905`;
  constants at `scintilla/include/Scintilla.h:516-519`). When enabled, the bookmark margin is
  given width so the change markers are visible (`src/Notepad4.cpp:1674-1680`).
- `SCI_SETUNDOSELECTIONHISTORY` (`2782`) decides whether undo/redo also restores the
  selection (and scroll). Notepad4 enables it **by default**: `SelectOption_Default = 15`
  includes `SelectOption_UndoRedoRememberSelection` (`src/Edit.h:721-728`), applied as
  `SC_UNDO_SELECTION_HISTORY_ENABLED | SC_UNDO_SELECTION_HISTORY_SCROLL` on every load
  (`src/Edit.cpp:189`, `:249`, `:297`) and toggled from *Settings → Remember Selection on
  Undo/Redo* (`src/Notepad4.cpp:3928-3940`).

### 1.8 Clever vs crude

- **Clever:** the `begin/end` "batch update" wrapper, which combines undo grouping with redraw
  and notification suppression and synthesises a single `SCN_MODIFIED` at the end
  (§1.4) — bulk commands stay one undo step *and* one repaint.
- **Clever:** the guard before `SCI_CONVERTEOLS`, which is a rare case of an app reasoning
  about Scintilla's internal `int` action index (`src/Edit.cpp:4394-4398`).
- **Clever:** "Save Copy" not moving the save point, so the main document correctly stays
  dirty (`src/Edit.cpp:1289`).
- **Clever:** encoding changes count as modifications without polluting undo
  (`src/Notepad4.cpp:404-406`).
- **Crude:** no depth bound at all. Pasting a very large block or doing a 10^6-hit regex
  replace grows the undo history without limit; the only protection is the size guard on
  `ConvertEOLs`.
- **Crude:** save-time fixups (`FixLineEndings`, `FixTrailingBlanks`) run inside the save
  path and *are* undoable, so "undo" can appear to undo the save rather than the edit.

### 1.9 Reimplementation checklist

1. Use Scintilla's save point, not a dirty flag of your own; listen to
   `SCN_SAVEPOINTREACHED`/`LEFT`.
2. Keep "encoding differs from load-time encoding" as a second dirty cause if you copy the
   recode feature.
3. Wrap every multi-caret/multi-line command in one begin/end pair, and pair it with your own
   redraw suppression plus a single deferred modification notification (upstream Scintilla will
   not do the batch part for you — §1.4).
4. Replace All must be exactly one undo step, emitted lazily (only if a hit occurred).
5. Do not promise an undo-depth setting; there is none. If you add one, it is an invention.

---

## 2. Find / Replace (in document)

### 2.1 UI shape

- The dialog is **modeless**. `EditFindReplaceDlg()` is `CreateThemedDialogParam` +
  `ShowWindow(SW_SHOW)` (`src/Edit.cpp:5197-5206`); there is a single global handle
  `hDlgFindReplace`. `Ctrl+F` / `Ctrl+H` either create it, bring it to front and push the
  current selection into the find box (`APPM_COPYDATA`), or destroy and recreate it when
  switching between Find and Replace mode (`src/Notepad4.cpp:3718-3736`).
- There is no separate "match count" widget and no "in selection" checkbox. Counts appear in
  the status bar and in a modal box after Replace All; "In Selection" is a *button*.
- Find dialog (`IDD_FIND`, `src/Notepad4.rc:1095-1127`), Replace dialog
  (`IDD_REPLACE`, `src/Notepad4.rc:1129-1166`). Controls shared by both:

| Control ID | Kind | Label / role |
|---|---|---|
| `IDC_FINDTEXT` | dropdown combo | search string; MRU-backed, `CBS_DROPDOWN | CBS_AUTOHSCROLL` (`rc:1101`) |
| `IDC_REPLACETEXT` | dropdown combo | replace string, replace dialog only (`rc:1137`) |
| `IDC_FINDCASE` | checkbox | "Match case" → `SCFIND_MATCHCASE` |
| `IDC_FINDWORD` | checkbox | "Match whole word only" → `SCFIND_WHOLEWORD` |
| `IDC_FINDSTART` | checkbox | "Match beginning of word only" → `SCFIND_WORDSTART` |
| `IDC_FINDREGEXP` | checkbox | "Regular expression search" → `SCFIND_REGEXP` |
| `IDC_FIND_DOTALL` | checkbox | "Regex dot (.) match newline" → `SCFIND_REGEX_DOT_ALL` |
| `IDC_FINDTRANSFORMBS` | checkbox | "Transform backslashes" (extended escapes) |
| `IDC_NOWRAP` | checkbox | "Don't wrap around" |
| `IDC_FINDCLOSE` | checkbox | "Close after find" / "Close after replace" |
| `IDC_WILDCARDSEARCH` | checkbox | "Wildcard search" (`*` `?`) |
| `IDC_TRANSPARENT` | checkbox | transparent window when focus lost |
| `IDC_FINDALLBOOKMARK` | checkbox | "Bookmark matched line" (Find All side effect) |
| `IDC_FIND_CXXREGEX` | checkbox | "Use Boost Regex" |
| `IDC_USEMONOSPACEDFONT` | checkbox | monospaced font in the two combos |
| `IDOK` / `IDC_FINDPREV` | buttons | Find Next / Find Previous |
| `IDC_FINDALL` | button | Find All (mark hits) |
| `IDC_REPLACEALL` | button | **"Replace All" in replace mode, "Select All" in find mode** (`rc:1114`, `rc:1151`) |
| `IDC_REPLACE` | button | single Replace (replace dialog only) |
| `IDC_REPLACEINSEL` | button | "In Selection" |
| `IDC_TOGGLEFINDREPLACE` | SysLink | switch Find ⇄ Replace, preserving position |
| `IDC_CLEAR_FIND`, `IDC_CLEAR_REPLACE` | SysLink | clear that combo's MRU history |
| `IDC_SAVEPOSITION`, `IDC_RESETPOSITION` | SysLink | persist / reset dialog position |
| `IDC_RESIZEGRIP2` | scrollbar | resize grip (dialog is `WS_THICKFRAME`) |

Everything is wired in `EditFindReplaceDlgProc` (`src/Edit.cpp:4761-5191`).

- Find-mode "Replace All" button is re-labelled "Select All" and calls
  `EditFindAll(efr, /*selectAll=*/true)` instead of replacing —
  `src/Edit.cpp:5059-5065`.
- Mutual exclusion is enforced in the UI: enabling Regex clears Transform-backslashes and
  Wildcard (`src/Edit.cpp:4920-4938`); the reverse is enforced on the other two.
- The dialog restores checkbox state from the live `efr.fuFlags` / `efr.option` on creation
  (`src/Edit.cpp:4811-4865`), and options that are application-wide (Boost regex, transparent,
  bookmark, monospaced, close-after) are read from the global `iFindReplaceOption`
  (`src/Edit.cpp:4852-4865`, persisted in `src/Notepad4.cpp:5171-5178` / `:5482-5488`).
- Selection → find box: on creation and on `APPM_COPYDATA`, the selected text (if ≤ 1 MiB,
  `NP2_FIND_REPLACE_LIMIT_SEL`, `src/Edit.h:26`) is copied into the find combo, but only if
  `SelectOption_CopySelectionAsFindText` is on (`src/Edit.cpp:4648-4696`).
  Focus goes to the replace box when a selection seeded the find text
  (`src/Edit.cpp:4808-4809`).

### 2.2 Scintilla messages actually used

| Message | ID | Where |
|---|---|---|
| `SCI_FINDTEXTFULL` | 2196 | all searching (`src/SciCall.h:188-190`) |
| `SCI_SETTARGETRANGE` | 2686 | before each replacement (`src/Edit.cpp:5432`, `:5821`, `:5890`) |
| `SCI_REPLACETARGET` | 2194 | plain replacement (`src/Edit.cpp:5278`) |
| `SCI_REPLACETARGETRE` | 2195 | regex replacement (`src/Edit.cpp:5292`) |
| `SCI_GETTARGETSTART` / `SCI_GETTARGETEND` | — | range bookkeeping after replace (`src/Edit.cpp:5435`, `:5926`) |
| `SCI_INDICATORFILLRANGE` | 2504 | Find All highlighting (`src/Edit.cpp:5562`) |
| `SCI_SETINDICATORCURRENT` | — | selects `INDIC_ROUNDBOX` indicator (`src/Edit.cpp:5523`, `:5623`) |
| `SCI_ADDSELECTION` | 2573 | "Select All" multi-selection (`src/Edit.cpp:5555-5558`) |
| `SCI_MARKERADD` | 2043 | bookmarking matched lines (`src/Edit.cpp:5574`, `:5583`) |

Messages the task asked about that Notepad4 **does not use**: `SCI_SEARCHINTARGET`,
`SCI_SEARCHANCHOR`, `SCI_SEARCHNEXT`, `SCI_SEARCHPREV`. `SciCall_SearchInTarget()` exists as a
wrapper (`src/SciCall.h:176-178`) but has no call sites in `src/`. Searching is always a
`SCI_FINDTEXTFULL` with an explicit `cpMin`/`cpMax` range, which is what makes wrap-around,
selection-scoped replace and incremental marking possible with one primitive.

`SCI_FINDTEXTFULL` takes `Sci_TextToFindFull { Sci_CharacterRangeFull chrg; const char *lpstrText; Sci_Position chrgText.cpMin/cpMax }`
and returns the match start (or negative), writing the match end into `chrgText`.

### 2.3 Three-and-a-half search modes

`EditFindReplace::Prepare()` (`src/Edit.cpp:5233-5305`) is the single place that turns the
dialog state into `(searchFlags, szFind, findTextLength, replaceMessage, szReplace)`:

1. **Plain text** — flags are only `SCFIND_MATCHCASE` / `SCFIND_WHOLEWORD` /
   `SCFIND_WORDSTART` (`src/Edit.cpp:4977-4997`).
2. **Regex** — `SCFIND_REGEXP` plus exactly one engine selector:
   - *Boost*: `SCFIND_REGEXP | SCFIND_CXX11REGEX`, optionally `| SCFIND_REGEX_DOT_ALL`
     (`src/Edit.cpp:4987-4992`).
   - *Built-in*: `SCFIND_REGEXP | SCFIND_POSIX` (`src/Edit.cpp:4993-4995`).
3. **Wildcard** — `FindReplaceOption_WildcardSearch`: the pattern is translated
   `*`→`.*`, `?`→`.`, and regex metacharacters `. ^ $ \ [ ] +` are backslash-escaped, then
   searched with `SCFIND_REGEXP` (built-in engine, **not** CXX11 even if Boost is checked) —
   `EscapeWildcards` at `src/Edit.cpp:5208-5231`, applied at `:5261-5263`.
4. **Extended ("Transform backslashes")** — `FindReplaceOption_TransformBackslash`: the
   pattern is macro-expanded *before* matching by `TransformBackslashes()`
   (`src/EditEncoding.cpp:2639-2736`). Supported escapes:
   `\\ \a \b \e \f \n \r \t \v \xHH \uHHHH` (plus surrogate-pair splicing for `\u`).
   Any other `\X` is left verbatim (`src/EditEncoding.cpp:2679-2732`). The expansion is
   DBCS-aware (`:2726-2730`). It applies to the replacement string too
   (`src/Edit.cpp:5298-5300`), and Scintilla's regex replacement formatter carries a copy of
   the same escape table so that both modes produce identical bytes
   (`scintilla/src/Document.cxx:3925-3960`).
   This mode is **mutually exclusive with regex and wildcard in the UI** — checking it clears
   both, and checking either clears it (`src/Edit.cpp:4920-4938`) — so it is "plain text with
   C escapes". Because the newline is expanded *before* the search, a `\n` in the find box
   produces a literal newline in the pattern and can therefore match across lines even without
   dot-all; `EditFindAll` explicitly accounts for that by marking the search multiline when the
   expanded pattern contains CR/LF (`src/Edit.cpp:5743-5745`).

**Engine mapping and flags (both engines).**

> **Trap for NightCode:** Notepad4's patched Scintilla *renumbers* the `SCFIND_*` flags.
> Patched values (`scintilla/include/Scintilla.h:505-513`) are
> `WHOLEWORD 0x2, MATCHCASE 0x4, MATCH_TO_WORD_END 0x8, WORDSTART 0x10, REGEXP 0x20,
> POSIX 0x40, CXX11REGEX 0x80, REGEX_DOT_ALL 0x100`, whereas upstream 5.6.9 uses
> `WORDSTART 0x00100000, REGEXP 0x00200000, POSIX 0x00400000, CXX11REGEX 0x00800000` and has
> no `MATCH_TO_WORD_END` or `REGEX_DOT_ALL` (`third_party/scintilla/include/Scintilla.h:521-527`).
> Everything below is expressed in *names*, which port unchanged; any hard-coded numeric flag,
> and Notepad4's ini packing (`PackFindFlagOption`, `flags | ((option & mask) << 10)`,
> `src/Edit.h:67-69`, used at `src/Notepad4.cpp:5176`/`:5486`), depends on the compact values
> and must not be copied to upstream Scintilla.

- Boost is *compiled in*: the build defines `BOOST_REGEX_STANDALONE` and `NO_CXX11_REGEX`
  (`build/VisualStudio/Notepad4.vcxproj:161`, `build/mingw/Makefile:9`), so the
  "CXX11 regex" code path is actually `boost::wregex` (`scintilla/src/Document.cxx:3449-3453`).
- Boost path: `boost::wregex::ECMAScript`; `+icase` unless `SCFIND_MATCHCASE`;
  `match_not_dot_newline` by default, cleared when `SCFIND_REGEX_DOT_ALL` is set;
  `match_prev_avail`/`match_not_eol`/`match_not_eow` are derived from the search range relative
  to line boundaries — `scintilla/src/Document.cxx:3604-3616`, `:3630-3632`, `:3663-3697`.
  Compiled regexes are cached and recompiled only when pattern bytes or flags change
  (`Document.cxx:3673-3681`); compile errors surface as `RegexError` (`Document.cxx:3690-3692`).
- Built-in path is a line-by-line matcher with POSIX syntax, with special handling so that `^`
  only matches at a real line start and `$` only at a real line end
  (`scintilla/src/Document.cxx:3838-3923`). Its per-line search window stops before the line
  terminator, so a *regex* cannot match across a newline; a multi-line regex requires the Boost
  engine, which runs one `regex_search` over the whole range
  (`scintilla/src/Document.cxx:3624-3633`).
- Wildcard always uses this built-in engine (`src/Edit.cpp:5262`).

### 2.4 Case handling (subtle, easy to get wrong)

When "Match case" is unchecked and the mode is plain text, Notepad4 sets `SCFIND_MATCHCASE`
anyway **if the pattern contains no cased letters at all**
(`src/Edit.cpp:5264-5268`):

```
if (!(searchFlags & (SCFIND_REGEXP | SCFIND_MATCHCASE))) {
    const BOOL sensitive = IsStringCaseSensitiveA(szFind);
    searchFlags |= ((sensitive - TRUE) & SCFIND_MATCHCASE);
}
```

`IsStringCaseSensitiveA()` returns true iff the string contains at least one alphabetic
character (ASCII fast path; non-ASCII triggers a UTF-8→wide conversion and the generated
Unicode tables) — `src/EditEncoding.cpp:2578-2634`, tables at `:2532-2560`. So a pattern like
`123` or `---` is searched case-sensitively (harmlessly) so Scintilla can take its
case-sensitive fast path. This is a performance trick, not a user-visible option, and the same
trick is applied to mark-occurrences (`src/Edit.cpp:5713-5721`).

### 2.5 Find Next / Find Previous, and wrap-around

Forward (`EditFindNext`, `src/Edit.cpp:5311-5348`):

1. Range = `[SCI_GETSELECTIONEND, SCI_GETLENGTH]`. Because the search starts at the end of the
   current selection, repeated Find Next advances through the document.
2. If no match, `cpMin > 0`, "Don't wrap around" is **not** set and this is not a
   shift-extend: show a modal `MB_OKCANCEL` box ("Reached the end of the document, restarting
   search at the beginning.", `rc:1841`) and only search `[0, len]` if the user presses OK —
   `src/Edit.cpp:5323-5330`.
3. On success: select the match (`EditSelectEx`), or extend the selection when reached via
   Shift (`src/Edit.cpp:5338-5342`). A zero-length match pops a transient notification
   "Zero-Length Match" (`src/Edit.cpp:5343-5346`, string `rc:1736`).
4. On failure: modal "not found" info box (`src/Edit.cpp:5332-5336`), suppressed if the user
   already cancelled the wrap prompt.

Backward (`EditFindPrev`, `src/Edit.cpp:5354-5392`) is symmetric with range
`[SCI_GETSELECTIONSTART, 0]`, and wraps from `cpMin < length` to `[length, 0]`
(`src/Edit.cpp:5367-5374`, string `rc:1842`).

Wrap is therefore **never silent** and never automatic: it is a per-search confirmation, and
"Don't wrap around" turns the prompt into a hard stop. Note also that shift-extend searches
never wrap (`src/Edit.cpp:5323`, `:5367`).

### 2.6 Replace, Replace All, Replace In Selection

**Replace (single)** — `src/Edit.cpp:5398-5459`:
1. Find from `SCI_GETSELECTIONSTART` forward (with the same wrap prompt,
   `src/Edit.cpp:5406-5417`).
2. If the found range is *not* exactly the current selection, just select it and stop — i.e.
   the first `Replace` press only moves the selection onto the match (classic modal behaviour),
   `src/Edit.cpp:5427-5430`.
3. Otherwise `SCI_SETTARGETRANGE` + `SCI_REPLACETARGET`/`REPLACETARGETRE`, then immediately
   search again from `SCI_GETTARGETEND` and select the next hit — `src/Edit.cpp:5432-5458`.
   No explicit undo group: one replace is one Scintilla action anyway.

**Replace All** — `src/Edit.cpp:5801-5862`:
- Wait cursor shown for the whole loop (`:5807`, `:5860`).
- Loop over the whole document, `SCI_FINDTEXTFULL` from `cpMin` to length; on each hit set the
  target, replace, then advance `cpMin = targetStart + replacedLength` and shift `cpMax` by the
  document length delta (`src/Edit.cpp:5821-5826`).
- Infinite-loop protection:
  - if the search range has become empty, stop (`:5828-5830`);
  - a zero-length match advances by one position (`:5832-5835`);
  - if the pattern starts with `^` (recorded as `FindReplaceStatus_RegexStartOfLine`,
    `src/Edit.cpp:5281-5285`), `cpMin` is pushed to the start of the *next* line to avoid
    looping on the same line start (`:5837-5847`).
- One undo group, emitted lazily (`:5817-5819`, `:5854-5857`).
- Result is reported as a modal info box: `"%s occurrences of the specified text have been
  replaced."` with the number formatted via `FormatNumber` (`src/Edit.cpp:5787-5795`, called at
  `:5861`; string `src/Notepad4.rc:1844`); zero hits → `"The specified text was not found."`
  (`:1843`).

**Replace In Selection** — `src/Edit.cpp:5868-5946`:
- Rejects rectangular selections with a warning first (`:5869-5872`).
- Search range starts at `SCI_GETSELECTIONSTART` and ends at document end, but **every match
  whose end exceeds `SCI_GETSELECTIONEND` aborts the loop** (`:5884`, `:5917-5919`) — so
  replacements never leak past the selection and a match straddling the boundary is skipped
  entirely.
- After the loop the selection is grown to cover the last target end if needed (`:5926-5938`).
- Undo grouping and the count box are flag-driven (`:5886-5888`, `:5922-5925`, `:5943-5945`);
  the dialog passes `EditReplaceAllFlag_Default` = UndoGroup|ShowInfo (`src/Edit.h:250-254`).

### 2.7 Find All / mark all (the "results" model)

There is **no results list**. Find All paints hits into the document and reports a count:

- Entry point `EditFindAll(efr, selectAll)` (`src/Edit.cpp:5726-5747`) prepares the pattern,
  copies it, and sets extra internal flags:
  - `NP2_MarkAllBookmark` when the "Bookmark matched line" checkbox is on,
  - `NP2_MarkAllSelectAll` when invoked as "Select All",
  - `NP2_FromFindAll` always,
  - `NP2_MarkAllMultiline` when dot-all is on, or the pattern (after backslash expansion)
    contains CR/LF (`src/Edit.cpp:5731-5745`).
- Work is done by `EditMarkAll` (`src/Edit.h:310-330`), **time-sliced and incremental**, not in
  one blocking pass: `Continue()` searches a chunk whose size is derived from measured
  throughput and re-arms itself on an idle timer (`src/Edit.cpp:5591-5684`;
  `WaitableTimer_Continue` at `:5625`, adaptive sizing at `:5660-5672`,
  `EditMarkAll_MinDuration`/`_DefaultDuration`/`_MeasuredSize` at `:5468-5474`).
  Chunks end on a line boundary to avoid re-scanning (`:5601-5607`), and multiline patterns
  rewind by `textLength-1` (`:5610-5613`).
- Hit accumulation batches 240 ranges, then applies them in one call
  (`src/Edit.cpp:5620`, `:5648-5651`). Adjacent ranges are merged
  (`:5641-5652`).
- Painting: `SCI_SETINDICATORCURRENT(IndicatorNumber_MarkOccurrence)` then
  `SCI_INDICATORFILLRANGE` per range (`src/Edit.cpp:5523`, `:5562`). The indicator is
  `INDIC_ROUNDBOX` with colour/alpha taken from the style (`src/Styles.cpp:1764-1774`);
  the number is `INDICATOR_CONTAINER + 0`, i.e. outside the lexer-reserved range
  (`src/Edit.h:286-293`).
- "Select All" instead builds a multi-selection with `SCI_ADDSELECTION`, making the last match
  the main selection (`src/Edit.cpp:5551-5559`).
- Bookmarks are added to the first line of each hit (or every line of a multiline hit), with a
  running `bookmarkLine` to avoid duplicates (`src/Edit.cpp:5550-5589`).
- Count reporting: `editMarkAll.matchCount` is rendered by the status bar as `Fnd N`, with
  `" ..."` appended while the search is still pending (`src/Notepad4.cpp:6577-6582`).
- Fast paths: a pattern that is exactly `^` or `$` skips the scan entirely and sets
  `matchCount = lineCount-1` / `lineCount` (`src/Edit.cpp:5517-5525`); a trailing unescaped
  `$` sets `NP2_SearchForLineEnd` to disable range merging (`:5526-5532`).
- Cancellation: `EditMarkAll::Stop()` clears the indicator range and counter
  (`src/Edit.cpp:5543-5548`), and any change of selection/pattern re-enters via
  `Reset()` (`:5477-5505`). The same engine is reused for "mark occurrences" of the current
  selection when that view option is on: `SCN_UPDATEUI` with `SC_UPDATE_SELECTION` calls
  `MarkAll()` for the selection (or `Clear()` when the selection becomes empty) —
  `src/Notepad4.cpp:4687-4698`; text changes re-run it (`:4699-4703`).

### 2.8 Replacement text semantics

- Plain mode: the replacement is literal bytes, length-delimited (`replaceMessage =
  SCI_REPLACETARGET`, `src/Edit.cpp:5278`). No `$`/`\` processing at all unless Transform
  backslashes is on.
- Regex mode: `SCI_REPLACETARGETRE` (`src/Edit.cpp:5291-5292`), so `\1`…`\9` expand to capture
  groups; Scintilla's built-in formatter also accepts `\n`, `\t`, `\xHH`, `\uHHHH` with the
  same table Notepad4 uses (`scintilla/src/Document.cxx:3932-3960`).
- Transform-backslashes mode pre-expands the replacement string in Notepad4 itself
  (`src/Edit.cpp:5298-5300`) — this applies to plain replacements, and to regex replacements
  too (unknown escapes such as `\1` survive, because digits are not in the table).
- Magic value: a replacement of exactly `^c` (Notepad4's caret notation) pastes the current
  clipboard contents, read at Prepare time (`src/Edit.cpp:5287-5289`,
  `FindReplaceStatus_ReplaceClipboard`). The clipboard text is re-read only when the flag
  changes.
- Replacement may contain multibyte characters; both directions go through the document code
  page (`src/Edit.cpp:5294-5297`).

### 2.9 Other observable behaviours

- `FindReplaceOption_CloseFind` / `_CloseReplace` give separate "close after find/replace"
  behaviour per mode, and the Find/Replace switch preserves the *other* mode's flag
  (`src/Edit.cpp:5020-5026`).
- "Transparent on losing focus" applies a window opacity when the dialog is deactivated
  (`src/Edit.cpp:5185-5187`, opacity from settings `src/Notepad4.cpp:6301`).
- MRU: up to 32 find strings and 32 replace strings, only persisted when
  `SaveFindReplace` is true; sections `[Recent Find]` / `[Recent Replace]`, values quoted
  (`src/Edit.cpp:4799-4802`, `src/Notepad4.h:171-176`, `src/Helpers.cpp:2523-2538`).
  Empty last replacement is itself remembered (`FindReplaceOption_LastReplaceEmpty`,
  `src/Edit.cpp:5016-5018`).
- All error/wrap notices are Notepad4's custom `InfoBox` dialog, not `MessageBox`, and each has
  a stable suppression key (`L"MsgNotFound"`, `L"MsgFindWrap1"`, `L"MsgFindWrap2"`, …) written
  to `[Suppressed Messages]` when the user ticks "don't show again"
  (`src/Dialogs.cpp:2338-2396`, `:2405-2411`).
- Regex/wildcard/backslash help is available from `(?)` SysLinks that open the corresponding
  resource strings (`src/Edit.cpp:5139-5152`).
- Find text can be set from the selection without opening the dialog: `Ctrl+F3`
  (`CMD_FINDNEXTSEL`) / `Ctrl+Shift+F3` search for the selection immediately
  (`src/Edit.cpp:4591-4629`, accelerators `rc:986-990`).

### 2.10 Clever vs crude

- **Clever:** the whole search stack is built on one primitive (`SCI_FINDTEXTFULL` with an
  explicit range), so wrap, scoped replace and incremental marking are cheap to express.
- **Clever:** Replace All emits its undo group lazily and protects against zero-length and
  `^`-anchored infinite loops (`src/Edit.cpp:5817-5847`).
- **Clever:** mark-all is time-sliced with adaptive chunk sizing so the UI stays responsive on
  large documents, and it short-circuits `^`/`$` (`src/Edit.cpp:5517-5525`, `:5660-5672`).
- **Clever:** the case-insensitive→`SCFIND_MATCHCASE` trick for letter-free patterns.
- **Crude:** wrap-around is a modal question every time; there is no "wrap" indicator or
  automatic behaviour, which makes F3-heavy workflows modal.
- **Crude:** Find All has no result list, so "go to hit #7" is impossible; hits are only
  indicators/bookmarks, and the only way to review them is F2/Shift+F2 through bookmarks
  (which must have been requested before the search).
- **Crude:** "Select All" and "Replace All" share one button ID and are distinguished by which
  dialog is open (`rc:1114` vs `rc:1151`), which is why the find dialog's button says
  "Select All".
- **Crude:** the Boost/built-in engine choice is a global, persisted *checkbox*, not a
  per-search property; different syntaxes (`\d` works, POSIX classes differ) hang off it, and
  the label "Use Boost Regex" leaks the implementation.

---

## 3. Find in Files — **not implemented in Notepad4**

This is the one requested area with no counterpart in the source. Evidence:

| Check | Result |
|---|---|
| Find-in-Files dialog ID | None. The complete dialog list is `src/resource.h:49-356` (`IDD_FIND`, `IDD_REPLACE`, run/open-with/encoding/tab/wrap/favourites/…); no IDD for searching a directory |
| Menu command | None. `src/resource.h:393-735` lists every `IDM_FILE_*` / `IDM_EDIT_*`; no `*FINDINFILES*`, no `*SEARCH*` |
| Directory walk | No `FindFirstFile` / `FindNextFile` / `FindFirstFileEx` call anywhere in `src/` (the only hit is the literal string `"FileFindFirstFile("` inside the AutoIt keyword table, `src/EditLexers/stlAutoIt3.cpp:26`) |
| Worker thread for search | None. The only `CreateThread` calls load shell icons (`src/Dialogs.cpp:1000`, `src/Dlapi.cpp:117`) |
| Results control | None. There is no list-view/`IDC_` result control for search besides the encodings dialog and File-MRU dialog |
| Project's own statement | `doc/release.md:34` points users at a **separate** application: "FindInFiles … is a simple GUI for ripgrep", shipped as a .NET tool (`doc/release.md:35-39`) |

So there is **no** filter syntax, no recursive walk, no hidden-file policy, no binary-file
detection during a directory scan, no result list, and no double-click → `SCI_GOTOLINE`
navigation to mirror. Anything claiming otherwise would be invention.

### 3.1 The nearest in-app behaviours worth borrowing

1. **Binary sniffing.** `MaybeBinaryFile()` is a good, cheap heuristic and is reusable for a
   per-file skip decision. It scans at most the first **1024 bytes**; a byte is a "C0 control"
   if `ch < 32` excluding `\t \n \v \f \r` (`src/EditEncoding.cpp:1009-1016`). The file is
   judged binary when **≥ 8 C0 controls** are found, or **two adjacent** C0 controls together
   with **≥ 2 distinct** C0 control values (`src/EditEncoding.cpp:1018-1048`). The rationale in
   the comment is that binary headers contain runs of zeros/small values while text does not.
   On the load path this sets `EncodingFlag_Binary` (`src/Edit.h:516-520`), which forces
   read-only mode (`src/Notepad4.cpp:6988-6991`) and a notification
   (`src/Notepad4.cpp:7034-7036`).
2. **Presenting hits without a result pane.** Indicators (`INDIC_ROUNDBOX` via
   `SCI_INDICATORFILLRANGE`) plus optional bookmarks, with the count in the status bar —
   §2.7. If NightCode keeps a results list (it has `src/search.*`), this presentation is the
   alternative to compare against.
3. **Hit → line navigation.** The only "jump to a found line" mechanism is bookmark
   navigation: `F2` / `Shift+F2` (`BME_EDIT_BOOKMARKNEXT` / `PREV`,
   `src/resource.h:507`, `:509`) resolve the next/previous bookmarked line with
   `SCI_MARKERNEXT` / `SCI_MARKERPREVIOUS`, wrap at the ends, and then call **`SCI_GOTOLINE`**
   (`src/Notepad4.cpp:3676-3703`, `:3698`) with caret-centering via
   `CARET_SLOP|CARET_STRICT|CARET_EVEN` and `SCI_SCROLLCARET`. This is the pattern to reuse for
   "double-click a result": resolve to a line, `SCI_GOTOLINE`, ensure visible, centre.
4. **Multi-file container.** Notepad4 does not do it; its companion `matepath`
   (`matepath/src/matepath.cpp`) is a file *browser* with filters and quickview, not a content
   search. Nothing there is a search-loop reference either.

### 3.2 Guidance for NightCode

NightCode's `src/search.*` multithreaded engine has no Notepad4 antecedent, so it must be
specified on its own terms. What can honestly be inherited:

- binary-skip heuristic from §3.1(1), including the 1 KiB cap and the two-signal rule;
- result navigation via line number + `SCI_GOTOLINE` + centering, as in §3.1(3);
- the status-bar/asynchronous-progress idiom of §2.7 (count with a pending indicator), which
  is the closest Notepad4 gets to a progress report.

Explicitly **not** available from Notepad4: filter/glob syntax, recursion policy, hidden-file
policy, encoding handling per hit, result grouping, and the search loop itself.

---

## 4. Go to line / other navigation

### 4.1 Goto dialog

- Resource `IDD_LINENUM`, caption "Goto", two edit boxes and two range labels
  (`src/Notepad4.rc:1262-1273`). Both boxes are limited to 20 characters (`EM_LIMITTEXT`,
  `src/Edit.cpp:5961-5962`).
- On open, the line box is pre-filled with the current 1-based line; the line label is
  formatted with the document's line count; the **column label is formatted with the document
  length in characters**, not the line length (`src/Edit.cpp:5956-5979`). That is deliberate:
  see next bullet.
- On OK (`src/Edit.cpp:5985-6043`):
  - Parse both boxes as (64-bit on x64) integers, tolerating trailing junk such as `5410:`
    (`:5994-5996`).
  - Both boxes empty/non-numeric → keep focus, no navigation (`:6019-6022`).
  - **Line empty, column numeric** → the column is treated as an absolute **character offset**
    into the document (`1..length`), converted with `SCI_POSITIONBEFORE` and selected
    (`:6027-6035`). This is why the column label shows the document length.
  - **Line numeric** must satisfy `1 <= line <= lineCount`; otherwise focus jumps back and
    nothing happens (`:6036-6041`). There is **no clamping** — the dialog refuses out-of-range
    input instead of snapping to the last line.
  - Column defaults to 1 when empty (`:6014-6017`).
- Navigation itself is `EditJumpTo(line, column)` (`src/Edit.cpp:6037`) → converts 1-based
  line/column to a position with `SCI_FINDCOLUMNEX` (type `SC_COLUMN_DEFAULT`, i.e. tab-expanded
  visual column) and then `EditSelectEx` + `SCI_CHOOSECARETX`
  (`src/Edit.cpp:4304-4322`; `SCI_FINDCOLUMNEX` = 2759, `src/SciCall.h:424-426`).
  `EditJumpTo` special cases: line `< 0` or `> lineCount` → position = document length (jump to
  end), and a negative column means "character-based, do not expand tabs"
  (`src/Edit.cpp:4306-4315`).
- Same primitive is used by the command line: `/g line[,column[,char]]` — upper-case `G` = tab
  column, lower-case `g` = character/byte offset (`src/Notepad4.cpp:5750-5773`), applied after
  load at `src/Notepad4.cpp:903-905`, `:948-950`.

### 4.2 Status bar line / column / selection readout

Layout is a single `SB_SETPARTS` status bar whose pane texts are produced by one `wsprintf`
using the format string resource `IDS_STATUSITEM_FORMAT`
(`src/Notepad4.rc:1735`):

```
"Ln %s / %s \nCol %s / %s \nCh %s / %s \nSel %s / %s \nSelLn %s \nFnd %s "
```

i.e. panes: **Ln** current/total lines, **Col** current/line column, **Ch** current/line
character index, **Sel** selected characters/bytes, **SelLn** number of selected lines,
**Fnd** match count, then lexer name, encoding label, EOL label, INS/OVR, zoom, document size
(`src/Notepad4.h:104-117`, filling loop `src/Notepad4.cpp:6583-6614`).

How each value is computed (`UpdateStatusbar()`, `src/Notepad4.cpp:6483-6669`):

| Pane | Computation |
|---|---|
| Ln | `SCI_GETCURRENTPOS` → `SCI_LINEFROMPOSITION` + 1, and `SCI_GETLINECOUNT` (`:6488-6490`, `:6526-6527`) |
| Col | `SCI_COUNTCHARACTERSANDCOLUMNS` over `[lineStart, caret)`: counts characters and advances a *tab-expanded* column (tab width from the document) (`:6496-6499`) |
| Ch | same call, character count + 1 (`:6498`) |
| Sel (chars) | `SCI_COUNTCHARACTERS(selStart, selEnd)` (`:6554`) |
| Sel (bytes) | `SCI_GETSELTEXT` with length 0 → byte length (`:6553`; helper `src/SciCall.h:368-370`) |
| SelLn | `lineFromPosition(selEnd) - lineFromPosition(selStart)`, plus 1 when the selection end is not at a line start (`:6566-6574`) |
| Fnd | `editMarkAll.matchCount`, `" ..."` while pending (`:6577-6582`) |
| DocSize | `SCI_GETLENGTH` → `StrFormatByteSize` (`:6584-6587`) |
| Encoding / EOL / Lexer / OVR / Zoom | cached labels refreshed through `UpdateStatusBarCache()` (`src/Notepad4.cpp:2178-2203`) |

- `SCI_COUNTCHARACTERSANDCOLUMNS` (2522) is a **Notepad4-only Scintilla patch**; upstream has
  only `SCI_COUNTCHARACTERS` (2633) and `SCI_GETCOLUMN` (2129)
  (`third_party/scintilla/include/Scintilla.h:488-489`). The patched implementation walks the
  range once, treating `\t` as `NextTab(column, tabInChars)` and every other character (ASCII or
  not) as one column (`scintilla/src/Document.cxx:1777-1800`). Upstream equivalent for
  NightCode: `SCI_COUNTCHARACTERS` for the character index and `SCI_GETCOLUMN` (or your own
  tab-aware walk from `SCI_GETLINEINDENTPOSITION`) for the column; cache per line.
- The per-line Ch/Col totals (denominators) are only recomputed when the caret moves to a new
  line: `cachedStatusItem.iLine` compares (`:6505-6518`), which avoids an O(document) recount
  per keystroke.
- Pane widths are measured with `GetTextExtentExPoint`, rounded up to 8 px, and accumulated
  into `SB_SETPARTS` (`:6616-6658`); panes whose content did not change keep their cached width
  (the `updateMask` mechanism, `:2178-2179`, `:6623-6639`).
- **Interactive panes** (this is easy to miss and is a real feature):

| Gesture | Pane | Effect |
|---|---|---|
| double-click | `StatusItem_Line` | open the Goto dialog (`src/Notepad4.cpp:5055-5057`) |
| double-click | `StatusItem_Find` | open Find (`:5059-5061`) |
| double-click | `StatusItem_Encoding` | open encoding selection (`:5063-5065`) |
| double-click | `StatusItem_EolMode` | cycle CRLF → LF → CR (`:5067-5072`) |
| single click | `StatusItem_EolMode` | normalise all line endings (`:5039-5041`) |
| double-click | `StatusItem_Lexer` | open scheme/lexer chooser (CSV → CSV options) (`:5074-5076`) |
| double-click | `StatusItem_OvrMode` | toggle insert/overtype (`:5078-5079`) |
| click | `StatusItem_Zoom` | zoom dialog (`:5043-5045`) |

---

## 5. Encoding detection and line endings

### 5.1 Where detection happens

`EditLoadFile()` reads the whole file, then calls `EditDetermineEncoding(fileName, data, size,
&encodingFlag)` which returns an index into the global `NP2ENCODING mEncoding[]` table
(`src/EditEncoding.cpp:2332-2524`; table `:61-230`; struct `src/Edit.h:523`). The result becomes
`status.iEncoding`, and the buffer is converted to UTF-8 for Scintilla unless the encoding is
8-bit/ANSI (`src/Edit.cpp:1068-1132`).

### 5.2 Heuristic order (exact)

`EditDetermineEncoding` evaluates in this order; the first hit wins:

1. **Extension hints** (stronger than any sniffing):
   - `.nfo` / `.diz` and `LoadNFOasOEM` → OEM code page (437/…), `:2336-2337`;
   - `.bat` / `.cmd` → system ANSI, `:2338-2339`;
   - `.sh` or a file starting with `#!/` → UTF-8, `:2340-2342`;
   - `.vhd` / `.vhdl` → 1252, `:2343-2346`.
2. **Empty file** (`cbData == 0`): explicit source encoding, weak source encoding, extension
   hint, else UTF-8 if `LoadASCIIasUTF8`, else the configured default (`:2349-2365`), and
   `encodingFlag = EncodingFlag_UTF7`.
3. **UTF-16 with BOM**: only if size is even and the first two bytes are `FF FE` / `FE FF`, or
   the user forced a UTF-16 reload (`:2367-2387`). The returned index encodes BOM-ness and
   byte order through the enum's ordering (`static_assert`s at `:2381-2385`).
4. **UTF-8 BOM** (`EF BB BF`): `:2389-2397`.
5. **Huge file** (`>= MAX_NON_UTF8_SIZE`, `(1<<30)-16`, `src/Edit.h:509`): no transcoding is
   attempted. The result stays ANSI unless the carried-over source encoding is not plain ANSI
   and the bytes carry a UTF-8 BOM or validate as UTF-8 (`:2399-2405`).
6. **UTF-16 without BOM, Latin-Extended heuristic**: requires even size and that the first
   UTF-16 unit looks like a C0 control in one of the two byte lanes
   (`(bom & 0xF800) == 0 || (bom & 0x00F8) == 0`) and that the file has no encoding
   declaration (`fvCurFile.mask == 0`, i.e. no XML/`charset=`/`-*- coding -*-` marker).
   Then `DetectUTF16LatinExt()` scans for a consistent high-byte pattern (SIMD paths for
   AVX512/AVX2/SSE) and can return UTF-16LE or UTF-16BE (`:2406-2424`, implementation
   `:1266-1430`). The plain Latin-1 variant exists but is `#if 0`-disabled (`:2412-2418`).
7. **7-bit check**: `CheckUTF7()` finds the first byte with the high bit set (SIMD
   `movemask`); `nullptr` means the file is pure ASCII (`:2429`; implementation
   `:2086-2224`). Pure ASCII then resolves through: forced source encoding → weak source
   encoding (if not UTF-16) → extension hint → **sniffed declaration** (`fvCurFile.GetEncoding()`,
   with code-page aliasing) → `LoadASCIIasUTF8` → default encoding if not UTF-16
   (`:2429-2452`). ASCII files map `UTF-8 BOM` back to plain UTF-8 (`:2451`).
8. **Forced 8-bit reload** wins over sniffing if the user re-opened with an 8-bit code page
   (`:2454-2457`).
9. **UTF-8 validation of the non-ASCII tail** → UTF-8 (`:2465-2469`; `IsUTF8` at
   `:1432-2084`, multi-version SIMD with a scalar fallback).
10. **Brute force over four candidates**, in order: weak source encoding, extension hint,
    sniffed declaration, default encoding — each accepted if `MultiByteToWideChar` with
    `MB_ERR_INVALID_CHARS` accepts the tail (`:2473-2496`; validity test `:1050-1052`).
    For the sniffed-declaration candidate (third), ISO-8859-1/9 are remapped to the
    corresponding Windows code page when that also validates (`:2486-2493`, alias table
    `:50-58`).
11. **System ANSI code page test**, and if it fails: mark `EncodingFlag_Invalid`, run the
    binary test, and only then try UTF-16-without-BOM via `DetectUnicode()` (which is
    `IsTextUnicode` + a strict `WC_ERR_INVALID_CHARS` round-trip, `:1060-1101`), returning
    `EncodingFlag_Reversed` for BE (`:2498-2520`).
12. Otherwise the result stays `CPI_DEFAULT` = ANSI (`:2523`).

### 5.3 ANSI / "unknown" handling and the LoadANSIasUTF8 path

- In `EditLoadFile`, when the chosen flags are ANSI (`NCP_DEFAULT`, no 8-bit/UTF-8/UTF-16) and
  the file is neither binary nor invalid, and either `LoadANSIasUTF8` is enabled or the system
  ACP is already UTF-8, Notepad4 recodes the buffer **ACP → UTF-8** with
  `MB_ERR_INVALID_CHARS` and records the *declared* encoding as ANSI
  (`src/Edit.cpp:1106-1121`; conversion `RecodeAsUTF8`, `src/EditEncoding.cpp:2315-2330`).
  Note the interplay with save: because the declared encoding's flags are `NCP_DEFAULT`, the
  save path performs "no encoding conversion" (`src/Edit.cpp:1208-1209`), so the bytes written
  are the UTF-8 buffer. In other words this option effectively *upgrades* ANSI files to UTF-8
  on the next save while the status bar still reports ANSI. This is a behavioural wart worth
  documenting rather than copying verbatim.
- Explicit 8-bit encodings and UTF-16 are converted to UTF-8 for the buffer via
  `RecodeAsUTF8` (`src/Edit.cpp:1099-1105`) and converted back on save
  (`src/Edit.cpp:1210-1248`), with loss detection (`WC_NO_BEST_FIT_CHARS` +
  `bCancelDataLoss`) and an OK/Cancel prompt (`:1234-1247`).
- Scintilla's code page is set to `SC_CP_UTF8` unless the document really is ANSI
  (`SCI_SETCODEPAGE` = 2037, wrapper `src/SciCall.h:872-874`; call sites
  `src/Edit.cpp:1061`, `:1132`, `src/Notepad4.cpp:6844`, `:6915`).

### 5.4 Encoding presentation

- Pane `StatusItem_Encoding` shows `Encoding_GetLabel(iCurrentEncoding)`
  (`src/Notepad4.cpp:2185-2187`). `Encoding_GetLabel` takes the text after the first `;` in the
  resource string, caching one label per encoding index (`src/EditEncoding.cpp:586-604`).
  Therefore the visible strings are e.g. `ANSI`, `OEM`, `UTF-8`, `UTF-8 BOM`,
  `UTF-16LE BOM`, `UTF-16BE BOM`, `UTF-16LE`, `UTF-16BE`, `UTF-7`, `Shift-JIS`, `GBK`, `Big5`,
  `Latin-1 (Windows-1252)` — full list `src/Notepad4.rc:1928-2019`.
- The *menu* (and encoding dialogs) additionally append the numeric code page for ANSI/OEM,
  e.g. `" (1252)"`, computed at startup into `wchANSI[]`
  (`src/EditEncoding.cpp:508-545`); the status bar does not.
- The encoding radio group in the menu is derived from `iCurrentEncoding` with a bit-mask
  trick (`src/Notepad4.cpp:2392-2401`).
- The document is considered modified if the encoding differs from the load-time one
  (`src/Notepad4.cpp:404-406`), and a recode is refused without confirmation when the document
  is dirty (`src/Notepad4.cpp:3045-3047`).

### 5.5 Line-ending detection

`EditDetectEOLMode()` (`src/Edit.cpp:429-811`):

- Counts `CRLF`, lone `CR`, lone `LF` with SIMD chunking (AVX512/AVX2/SSE2/scalar). CR/LF are
  never reused as trail bytes in any supported encoding, so raw byte scanning is safe — stated
  in the comment at `:430-431`.
- **Majority wins**: the EOL mode with the highest count is chosen; only ties fall back to the
  currently configured default (`:793-808`). It does not simply take the first line ending.
- `bInconsistent` is set when more than one kind occurs (`:809`), `totalLineCount` is the sum
  plus one (`:810`).
- Result is applied with `SCI_SETEOLMODE` (`src/Notepad4.cpp:6941`,
  `src/SciCall.h:606-612`), and a mixed-endings file triggers the "inconsistent line endings"
  dialog (`src/Notepad4.cpp:7038-7050`) unless `WarnLineEndings` is off
  (`src/Notepad4.cpp:5274`). Accepting it calls `ConvertLineEndings()`, which sets the EOL mode
  and then runs one `SCI_CONVERTEOLS` via `EditEnsureConsistentLineEndings()`
  (`src/Notepad4.cpp:2658-2665`, `src/Edit.cpp:4389-4416`). Default button is "No" for
  diff/patch and for unknown-lexer+unknown-encoding files (`src/Notepad4.cpp:7041-7044`).
- `FixLineEndings` (default off) normalises at save time instead (§1.6).
- The EOL pane label is literally `CR+LF`, `LF`, `CR` (`src/Notepad4.cpp:2189-2191`).

### 5.6 Clever vs crude

- **Clever:** majority-vote line endings instead of first-match — robust for files whose first
  line is an outlier.
- **Clever:** extension-specific priors (`.sh`/shebang → UTF-8, VHDL → 1252, `.nfo` → OEM)
  encode real-world knowledge cheaply.
- **Clever:** the two-signal binary test is much better than "contains a NUL".
- **Clever:** decoding only the non-ASCII tail for UTF-8 validation, and SIMD validation, keeps
  big-file open fast.
- **Crude:** the detection order means a UTF-16LE file without BOM but with an XML declaration
  is *not* tried as UTF-16 (`fvCurFile.mask == 0` gate, `:2411`), while the same file without
  a declaration is.
- **Crude:** `LoadANSIasUTF8` labels the buffer ANSI while writing UTF-8 bytes (§5.3).
- **Crude:** `DetectUTF16LatinExt` is a 160-line hand-optimised SIMD heuristic with an
  otherwise undocumented acceptance rule; effectively unmaintainable, and it fires on
  plausible-looking byte patterns.

---

## 6. Settings / persistence

### 6.1 File location and format

- INI, UTF-16LE with BOM, created empty as `\xFEFF[Notepad4]\r\n`
  (`src/Notepad4.cpp:6398`). Portable by default: `Notepad4.ini` next to the executable; if the
  executable path starts with `C:\Program Files` or contains `WinGet`/`Chocolatey`, the file
  moves to `%LOCALAPPDATA%\Notepad4\Notepad4.ini` (`src/Notepad4.cpp:6338-6364`). Missing files
  are seeded from `Notepad4.ini-default` / `Notepad4 DarkTheme.ini-default`
  (`src/Notepad4.cpp:6371-6382`).
- Reading/writing uses the Win32 profile API through wrappers
  (`LoadIniSection` = `GetPrivateProfileSection`, `SaveIniSection` = `WritePrivateProfileSection`,
  `src/Helpers.h:859-862`), with per-section size caps: Settings 8 KiB, Settings2 4 KiB,
  Toolbar Labels 2 KiB (`src/Notepad4.h:178-180`).

### 6.2 Section names and key names

Sections (`src/Notepad4.h:164-176`):

| Section | Purpose |
|---|---|
| `[Notepad4]` | marker section written at file creation (`src/Notepad4.cpp:6398`) |
| `[Settings]` | all main options (`INI_SECTION_NAME_SETTINGS`, `src/Notepad4.h:165`) |
| `[Settings2]` | flags parsed later (file watching, opacity, URL threshold, language) (`src/Notepad4.h:166`, loaded `src/Notepad4.cpp:6262`) |
| `[Window Position <W>x<H>]` | **per screen resolution**: `WindowPosX/Y`, `WindowSizeX/Y`, `WindowMaximized`, plus every dialog size (`src/Notepad4.cpp:5120`, `:5358-5402`) |
| `[Toolbar Labels]` | custom toolbar captions (`src/Notepad4.h:168`, `src/Notepad4.cpp:1972`) |
| `[Suppressed Messages]` | one bool per dismissed InfoBox key (§2.9) (`src/Notepad4.h:169`, `src/Dialogs.cpp:2386-2389`) |
| `[Styles]` | global/theme style keys (`src/Styles.cpp:792-849`, saved `:907-920`) |
| `[File Extensions]` | lexer → extension list mapping (`src/Styles.cpp:825-836`, `:922-932`) |
| `[Custom Colors]` | 16 numbered `#RRGGBB` values (`MAX_CUSTOM_COLOR_COUNT` = 16, `src/Styles.cpp:350`, loaded `:864-885`, saved `:964`) |
| `<Lexer name>` | per-scheme overrides, e.g. `[C++]`, `[Python]` (`src/Styles.cpp:688-714`) |
| `[Recent Files]` / `[Recent Find]` / `[Recent Replace]` | MRU lists (`src/Notepad4.h:171-176`) |

Main `[Settings]` keys, with defaults, exactly as read (`src/Notepad4.cpp:5128-5356`) and
written (`src/Notepad4.cpp:5467-5653`):

**Fonts / theme / styles** (these live in `[Styles]`, not `[Settings]`):
`StyleTheme` (`AppDefault`/`Light`/`Dark`/`System`…), `DefaultScheme` (lexer id offset from the
plain-text lexer), `AutoSelect`, `FavoriteSchemes` — `src/Styles.cpp:804-822`, `:912-918`.
Per-style values are INI keys *named after the style* (e.g. `Default Text`, `Line Number`,
`Default Code`) whose value is a comma-separated mini-language:
`font:<name>, size:<pt>, fore:#RRGGBB, back:#RRGGBB, bold, italic, underline, eolfilled` —
parser entry points `Style_StrGetFontEx` `src/Styles.cpp:3317-3350`, `Style_StrGetFontSize`
`:3372-3389`, `Style_StrGetSize` `:3390-3403`, fore/back `:3469-3499`, bold/italic/underline
attributes `:1335-1340`. A key that is present sets that attribute on the style
(`src/Styles.cpp:3728-3784`); a key that is absent leaves Scintilla's current value alone
(after `SCI_STYLECLEARALL`). The document base font size comes from the default code/text
style, falling back to a built-in default when that style has no `size:` — `src/Styles.cpp:1570-1577`.
`UseDefaultCodeStyle` decides whether a scheme follows the default-code font
(`src/Styles.cpp:704`). Default code/text fonts are the system's (found at
`src/Styles.cpp:845-846`).

**Editor / tabs / wrap**: `WordWrap` (true), `WordWrapMode` (`SC_WRAP_AUTO`), `WordWrapIndent`,
`WordWrapSymbols`, `ShowWordWrapSymbols`, `WordWrapSelectSubLine`, `TabWidth` (4), `IndentWidth`
(4), `TabsAsSpaces` (false), `TabIndents` (true), `BackspaceUnindents` (2), `DetectIndentation`
(true), `ShowLineNumbers` (true), `ShowCodeFolding` (true), `ShowBookmarkMargin` (false),
`MarkLongLines` (false), `LongLinesLimit` (80), `LongLineMode` (`EDGE_LINE`), `ViewWhiteSpace`,
`ViewEOLs`, `ZoomLevel` (100), `HighlightCurrentLine` (encoded as mode + 10×sublines),
`ShowIndentGuides`, `MatchBraces`, `ChangeHistoryMarker` (disabled) — all at
`src/Notepad4.cpp:5180-5257`.

**Find/replace**: `SaveFindReplace` (false), `FindReplaceOption` (low nibble = app options,
upper bits = per-dialog close/wrap options), `FindReplaceFlag` (only when
`SaveFindReplace`; packed `SCFIND_*` flags + search-mode bits via
`PackFindFlagOption`) — `src/Notepad4.cpp:5170-5178`, `:5482-5488`; packing helper
`src/Edit.h:67-69`.

**Recent files**: `SaveRecentFiles` = `(maxCount << 1) | enabledBit`, default
`MRU_MAXITEMS << 1` (32 files, enabled) — `src/Notepad4.cpp:5167-5169`, `:5480-5481`;
`MRU_MAXITEMS` is 32 (`src/Helpers.h:1227`, also `src/Notepad4.h:174`). List stored as numbered
keys `01`…`NN` in `[Recent Files]`, with relative-path and quoted-value options
(`src/Helpers.cpp:2523-2538`), file paths resolved relative to the app when
`MRUFlags_RelativePath` is set (`src/Helpers.cpp:2500-2503`).
`UseSystemMRU` additionally feeds the Windows recent-docs list (`src/Notepad4.cpp:6968-6970`).

**Encoding / line endings**: `DefaultEncoding` (mapped through `Encoding_MapIniSetting`),
`SkipUnicodeDetection` (true), `LoadANSIasUTF8` (true), `LoadASCIIasUTF8` (true),
`LoadNFOasOEM` (true), `NoEncodingTags` (false), `DefaultEOLMode` (0 = CRLF),
`WarnLineEndings` (true), `FixLineEndings` (false), `FixTrailingBlanks` (false) —
`src/Notepad4.cpp:5263-5276`, `:5538-5551`.

**Other persisted state** (for completeness): `OpenWithDir`, `Favorites`, `PathNameFormat`,
`WindowPosX/Y`, `SaveSettings`, `SaveBeforeRunningTools`, `FileWatchingMode`,
`AutoSaveOption`/`AutoSavePeriod`, `AlwaysOnTop`, `MinimizeToTray`, `TransparentMode`,
`RenderingTechnology`, `FontQuality`, `CaretStyle`, `CaretBlinkPeriod`, `EndAtLastLine`,
`Print*` keys, and per-dialog sizes in the window-position section
(`src/Notepad4.cpp:5138-5356`, `:5467-5653`, `:5368-5402`).

### 6.3 Clever vs crude

- **Clever:** per-screen-resolution window-position sections (`[Window Position 1920x1080]`),
  so a laptop dock and the internal panel each get their own geometry
  (`src/Notepad4.cpp:5120`, `:5358-5362`).
- **Clever:** defaults are expressed by "write only if different" (`SetIntEx`/`SetBoolEx` with
  the default argument), which keeps the INI small and lets future defaults apply
  (`src/Notepad4.cpp:5467-5653`).
- **Clever:** the whole `[Styles]` scheme is data, so a VS-Code-like theme story could be built
  on it (Notepad4 ships `doc/Notepad4 DarkTheme.ini`, 21 KB).
- **Crude:** raw Win32 profile API with fixed section buffers — 8 KiB / 4 KiB / 2 KiB
  (`src/Notepad4.h:178-180`); long values or many extensions can silently truncate.
- **Crude:** options packed into bitfields inside single integers
  (`SaveRecentFiles`, `HighlightCurrentLine`, `CaretStyle`, `AutoCompleteScope`,
  `FindReplaceOption`) — compact, but unreadable in the INI and hostile to hand-editing.
- **Crude:** dialog size/position keys are a flat, hand-maintained list of ~20 `*DlgSize*` keys
  (`src/Notepad4.cpp:5376-5402`).

---

## 7. Appendix — Scintilla API surface, split by patch vs upstream

NightCode vendors **upstream** Scintilla (`third_party/scintilla`, 5.6.9). Each item used in
this spec was checked against that copy.

### 7.1 Present in upstream — usable as-is

| API | ID | Notes |
|---|---|---|
| `SCI_SETSAVEPOINT` | 2014 | the only save-point message Notepad4 uses (`src/SciCall.h:82-84`) |
| `SCI_SETUNDOSAVEPOINT` / `SCI_GETUNDOSAVEPOINT` | 2791/2792 | unused by Notepad4; available if a save-point *index* is wanted |
| `SCI_GETUNDOACTIONS` | 2790 | `third_party/scintilla/include/Scintilla.h:358` |
| `SCI_SETCHANGEHISTORY` | 2780 | `:536` |
| `SCI_SETUNDOSELECTIONHISTORY` / `SCI_GETUNDOSELECTIONHISTORY` | 2782/2783 | `:541-542` |
| `SCI_COUNTCHARACTERS` | 2633 | `:489` |
| `SCI_FINDCOLUMN` | 2456 | `:970` |
| `SCI_FINDTEXTFULL`, `SCI_SETTARGETRANGE`, `SCI_REPLACETARGET`, `SCI_REPLACETARGETRE` | 2196/2686/2194/2195 | unchanged |
| `SCI_INDICATORFILLRANGE`, `SCI_ADDSELECTION`, `SCI_MARKERADD` | 2504/2573/2043 | unchanged |
| `SCFIND_MATCHCASE/WHOLEWORD` | 0x4/0x2 | same numeric values as patched |

Undo history is unbounded upstream as well (`third_party/scintilla/src/UndoHistory.cxx`,
same design as the patched copy), so §1.1 holds for NightCode unchanged.

### 7.2 Notepad4 Scintilla patches — must be replaced or avoided

| Patch | Why it exists | What to do in NightCode |
|---|---|---|
| `SCI_COUNTCHARACTERSANDCOLUMNS` (2522) | one-pass character+tab-column count for the status bar (`scintilla/src/Document.cxx:1777-1800`; absent from `third_party/scintilla/include/Scintilla.h`) | use `SCI_COUNTCHARACTERS` (2633) + `SCI_GETCOLUMN` (2129), or your own tab-aware walk, and cache per line |
| `SCI_FINDCOLUMNEX` (2759) | goto-line with selectable column type (`scintilla/src/Editor.cxx:7427`; upstream has only `SCI_FINDCOLUMN`) | convert line+column to a position yourself (`SCI_POSITIONFROMLINE` + tab expansion) |
| `SCI_GETCHARACTERANDWIDTH` (2067) | decode one character + byte width (`src/SciCall.h:142-148`) | not needed for the areas in this spec; upstream offers `SCI_GETCHARACTERPOINTER` + manual UTF-8 decode |
| `SCFIND_REGEX_DOT_ALL` (0x100) | "regex dot matches newline" (`scintilla/src/Document.cxx:3630-3632`) | upstream Boost path already supports it internally; expose via your own flag and translate to `match_not_dot_newline` control, or compile `(?s)` into the pattern |
| `SCFIND_MATCH_TO_WORD_END` (0x8) | autocomplete word-prefix match (`src/EditAutoC.cpp:822`) | irrelevant to the areas in this spec |
| **`SCI_BEGINUNDOACTION`/`SCI_ENDUNDOACTION` argument reinterpretation + `Editor::BeginBatchUpdate`** | lets one message open an undo group *and* freeze redraw/notifications (`scintilla/src/Editor.cxx:6810-6826`, `scintilla/win32/ScintillaWin.cxx:3034-3058`) | upstream ignores the arguments (`third_party/scintilla/src/Editor.cxx:6754-6756`); implement redraw/notification batching yourself (§1.4) |
| **`SCFIND_*` renumbering** | compacted `WORDSTART/REGEXP/POSIX/CXX11REGEX` from `0x0010_0000…` down to `0x10/0x20/0x40/0x80` so the ini can pack flags+options into one int | do not copy Notepad4's numeric flag values or its `PackFindFlagOption` shift-by-10 scheme (`src/Edit.h:67-69`) |

Verified absent from both trees: `SCI_SETUNDOSAVE`; any undo-depth setting; any directory-walk
or find-in-files machinery.
