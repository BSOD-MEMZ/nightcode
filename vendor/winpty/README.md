# WinPTY (Windows 7 terminal backend)

Early VS Code used WinPTY on Windows versions that predate ConPTY. NightCode
does the same: `src/terminal.cpp` uses ConPTY whenever the running Windows has
`CreatePseudoConsole`, and only then falls back to WinPTY. Windows 10 1809+ and
Windows 11 never load these files.

The binaries here are the x64 WinPTY pair shipped with Git for Windows (the
same provenance as `winpty.dll` / `winpty-agent.exe` used by MSYS2). They import
only Windows 7-era APIs (`kernel32`, `user32`, `advapi32`, `msvcrt`), so they
run on Windows 7 SP1. `winpty.dll` is loaded with `LoadLibrary` by
`src/terminal.cpp`; `winpty.dll` starts `winpty-agent.exe` from the same
directory, so both files are copied next to `NightCode.exe` by `build.ps1`.

- `bin/x64/winpty.dll` — SHA-256 `5D892D04B5051D998907147C514F6AE058E5D0BBBF98E2ED78CD1D30DD5D0360`
- `bin/x64/winpty-agent.exe` — SHA-256 `84F6CE4535F7F3E09B2AEF7D833B9A99BA675B304576D188A1DB349246E41378`

Upstream: https://github.com/rprichard/winpty (MIT, see `LICENSE`).

The application does not import WinPTY statically. On a modern Windows the DLL
and agent are dead files next to the exe; removing them leaves ConPTY untouched.
On Windows 7 without them the terminal reports itself unavailable instead of
crashing.
