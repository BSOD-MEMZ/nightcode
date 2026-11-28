# NightCode

A Windows-native code editor prototype: **pure Win32 + Scintilla + Direct2D**, no Electron,
no Qt, no .NET. 4.2 MB single executable, ~50 MB idle.

The goal is a VS Code-like experience at Notepad4-class memory (target machine: 4 GB RAM).

![NightCode prototype](docs/img/nightcode-prototype.png)

## What works today

- Native Win32 window with a Direct2D-drawn chrome (activity bar, sidebar, tab strip, status bar)
- Scintilla 5.6.9 + Lexilla 5.5.5 as the text engine (79 lexers compiled in)
- Syntax highlighting driven by VS Code theme files (`colors` + `tokenColors`)
- Autocomplete via `SCI_AUTOCSHOW` with a dark themed popup
- Multi-cursor (Ctrl+D) through Scintilla's built-in multiple-selection API
- Memory-mapped file loading; >20 MB files skip tokenising

## Build

```powershell
winget install MartinStorsjo.LLVM-MinGW.UCRT   # clang + UCRT, no MSVC needed
.\build-editor.ps1                             # Scintilla + Lexilla static lib (~1 min)
.\build.ps1                                    # NightCode.exe (~4 s)
.\build\NightCode.exe samples\demo.cpp
```

Set `NIGHTCODE_GDI=1` to use GDI text rendering: **−21 MB** working set, slightly softer glyphs.

## Layout

```
src/
  main.cpp     Win32 shell, D2D chrome, Scintilla setup, commands
  theme.hpp    Theme model + VS Code theme loader interface
  theme.cpp    JSON parsing, #RRGGBB[AA] colours, TextMate scope -> token role
  syntax.hpp   Lexilla style id -> token role mapping
  json.hpp     Minimal JSON parser (objects, arrays, strings, comments)
themes/
  dark_plus.json   VS Code "Default Dark+" colours, loadable as-is
docs/
  prototype-report.md            measured numbers and gotchas
  highlight-autocomplete-and-vscode-look.md
  npp-tech-stack-and-perf-plan.md
  better-than-npp-options.md
  architecture-options.md
```

## Design notes

The theme pipeline is the interesting part: VS Code themes speak TextMate scopes, Lexilla
speaks numeric style ids. `syntax.hpp` maps ids to a small set of `TokenRole` values, and
`theme.cpp` maps TextMate scope prefixes to the same roles. Either side can change without
touching the other, and any VS Code colour theme can be dropped into `themes/`.

Measured on Win10 x64 (see `docs/prototype-report.md` for the full table):

| | NightCode (GDI) | NightCode (DirectWrite) | Notepad4 |
|---|---|---|---|
| idle memory | 50.3 MB | 71.5 MB | 50.4 MB |
| 5 MB file | 60.7 MB / 46 ms | 82.2 MB / 46 ms | 64.9 MB / 33 ms |
| 50 MB file | 152.9 MB / 96 ms | 174.3 MB / 107 ms | 114.2 MB / 45 ms |

## Licences

Scintilla and Lexilla are HPND (permissive, commercial use allowed; keep the notices).
NightCode's own code is independent. Do **not** copy code from Notepad++ — it is GPL-3.0.
