# Adding a language

NightCode does not implement its own tokenizer. Highlighting is **Lexilla**
(the lexer library that ships with Scintilla), the same code SciTE uses. What
NightCode owns is the join between VS Code's world and Lexilla's:

```
file name/extension
        │  languages.cpp: languageIdForPath()
        ▼
LanguageDef { Lexilla lexer name, keyword sets, lexer properties }
        │  setEditorLanguage() -> CreateLexer(), SCI_SETKEYWORDS, SCI_SETPROPERTY
        ▼
numeric style ids  ── roleForStyle() ──▶ TokenRole ──▶ VS Code theme tokenColours
```

That mapping is necessary because a theme speaks TextMate scopes
(`keyword.control`, `entity.name.function`), while Lexilla speaks per-lexer
numbers (`SCE_C_WORD`, `SCE_P_DEFNAME`, …). Style ids are **not** global: id 5 is
a keyword in `cpp` and a def name in `python`.

## The three edits

1. **Add a row** to `kLanguages` in `src/languages.cpp` (and the matching value
   in `enum class LanguageId` in `src/languages.hpp`, keeping table order equal
   to enum order — there is a `static_assert` for this):

   ```cpp
   {LanguageId::Kotlin, "kotlin", L"Kotlin", "cpp", NC_EXT(kExtKotlin), nullptr, 0,
    {kKotlinKeywords, kKotlinTypes}, {}, roleForCpp, "kotlin-language-server"},
   ```

   `extensions` are lower case without the dot; `NC_NAMES(...)` matches exact
   file names such as `CMakeLists.txt`. `nullptr` lexer means Plain Text. The last
   field is the optional LSP command line; omit it when there is no server.

2. **Write a role function** for the lexer's style ids (or reuse `roleForCpp`
   when the language is C-like). Copy the style names from
   `third_party/lexilla/include/SciLexer.h`; unlisted ids fall back to the
   editor foreground instead of taking an unrelated colour:

   ```cpp
   TokenRole roleForKotlin(int style) {
       switch (style) {
           case SCE_C_COMMENT: return TokenRole::Comment;
           case SCE_C_WORD:    return TokenRole::Keyword;
           ...
           default: return TokenRole::Default;
       }
   }
   ```

3. **Keywords and lexer properties.** A Lexilla lexer only colours keywords in
   the sets it declares (`DescribeWordListSets`); pass them as
   `SCI_SETKEYWORDS`-style strings in the row (up to 9 sets). Lexer-specific
   switches go in `properties`, e.g. `lexer.cpp.backquoted.strings = 2` for
   JavaScript template literals or `1` for Go raw strings.

Nothing else needs touching: the status bar, find-in-files extension filter,
Ctrl+K M picker, and `languageIdFromName()` all read this table.

## Which lexer should a language reuse?

Lexilla 5.5 has dedicated lexers for most of the registry. Some languages have
no standalone lexer and are handled the way SciTE handles them: **reuse
`cpp`**, whose own documentation says "Lexer for C++, C, Java, and JavaScript".
C#, Java, JavaScript, TypeScript and Go all use `cpp` with their own keyword
sets and properties. This is real Lexilla tokenisation, not a hand-written
regex approximation; the limitation is that JS regex/template detection is the
LexCPP variant, not TextMate's grammar.

For HTML-family files use `hypertext` (HTML with embedded JS/PHP/CSS) or `xml`;
both share `roleForHtml`, including the embedded JS (`SCE_HJ_*`) and PHP
(`SCE_HPHP_*`) styles.

## Completion and tag auto-close

- With a language server running, typing two identifier characters (or
  `Ctrl+Space`) asks it for `textDocument/completion`; the labels replace the
  local list when the response arrives.
- Without a server, the list combines words already in the document, the active
  language's Lexilla keyword sets (up to 9 `SCI_SETKEYWORDS` sets), and a small
  standard-library vocabulary from `languageExtraCompletionWords()` (Java JDK
  classes/methods, Python stdlib modules, JS globals, Go/Rust/PHP APIs). This is
  vocabulary completion, not semantic type information; install the server for
  member-accurate results.
- Java has `jdtls` configured in the table and installed on this machine via
  `npm install -g @vscjava/java-language-server`; `JAVA_HOME` points at the
  local JDK 21 and its `bin` is on the user `PATH`. Without that runtime Java
  still gets keywords, JDK vocabulary and document identifiers.
- **HTML**: inside a tag name (`<`, `<di`) the list shows the HTML5 element set
  plus every tag the file already uses. Typing the `>` that ends an opening tag
  inserts the matching `</name>` and leaves the caret between them. Void
  elements (`<br>`, `<img>`, `<input>`, ...), self-closing tags (`<x />`),
  comments, doctypes and processing instructions are skipped.
- **Attributes**: after `<div ` the list shows global + element-specific
  attributes; inside a quoted value it shows enumerated values (`type`, `rel`,
  `crossorigin`, `referrerpolicy`, ...). Typing a quote after `=` inserts the pair
  and puts the caret inside; typing over the auto-inserted closing quote steps
  past it; a selection is wrapped in quotes.
- **Closing tags**: `</` lists the currently unclosed elements (most recent
  first) with `>` included, so accepting inserts `</div>` in one step.
- **XML**: the same suggestions/auto-close, but tag/attribute names come from the
  document itself and there is no void-element list (`<br>` gets `</br>`).
- Rules live in [src/autotag.cpp](../src/autotag.cpp), free of Win32, and are
  covered by `tests/autotag_test.cpp`; `--tag-check` drives the real
  `WM_CHAR`/`SCN_CHARADDED` path and writes `build\tag-check.txt`.

## Language servers (optional)

`LanguageDef::lspCommand` is a command line such as `"clangd"`,
`"pyright-langserver --stdio"` or `"typescript-language-server --stdio"`.
NightCode resolves the executable on `PATH` and in `%APPDATA%\npm`,
`%LOCALAPPDATA%\pnpm`, `%ProgramFiles%\nodejs`, then starts it over stdio. npm
`.cmd` shims are launched through `cmd.exe /c`.

Only one server process is kept: switching from a `.py` tab to a `.cpp` tab stops
pyright and starts clangd, then re-sends `textDocument/didOpen`. Diagnostics,
`didChange`, completion, F12 and formatting all use the active server. When the
executable is missing the status bar names it and highlighting/completion fall
back to Lexilla.

Verification with pyright:

```powershell
npm install -g pyright
.\build\NightCode.exe --lsp-check bad_python.py
# build\nightcode-diag.txt:
# lsp started=1 running=1 language=python errors=2 warnings=0 completion=200 ...
```

## Language modes and pins

- Opening a file auto-detects by name/extension (`openFile`).
- `Ctrl+K M` (also "Change Language Mode" in the command palette) overrides the
  mode for that tab. The choice is **pinned**: Save As keeps it rather than
  re-guessing from the new extension, like VS Code.
- Untitled buffers start as Plain Text.
- A tab stores its own `LanguageId`, so switching tabs does not depend on open
  order.

## Verifying

```powershell
.\build.ps1
.\tests\run.ps1                                  # languages_test.cpp: every extension round-trips
.\build\NightCode.exe --diag samples\demo.cpp    # build\nightcode-diag.txt: lexer=3 language=cpp
.\build\NightCode.exe --language python samples\demo.cpp --diag
.\build\NightCode.exe --demo-language            # opens the picker for screenshots
.\build\NightCode.exe --tag-check demo.html      # build\tag-check.txt
.\build\NightCode.exe --lsp-check demo.py        # build\nightcode-diag.txt: lsp ...
```

`--diag` prints the attached lexer id, its Lexilla name, the registered VS Code
id, and the colour/role of each style, which is the fastest way to prove that a
new row actually reached Scintilla.
