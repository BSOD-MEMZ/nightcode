# Fails the build when the executable statically imports an API that is absent on
# Windows 7. The app targets Windows 7 (see build.ps1) and resolves every newer
# entry point with GetProcAddress in src/wincompat.cpp / src/terminal.cpp; an
# accidental direct call would otherwise only show up as a loader error on Win7.
#
#   .\tools\check-win7-imports.ps1 -Exe build\NightCode.exe
#
# UCRT (`api-ms-win-crt-*`) imports are allowed because Windows 7 SP1 gets them
# from KB2999226 (the Win7 requirement is documented in README.md). WinPTY is
# loaded dynamically, so importing winpty.dll is also a failure.
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [string]$Objdump = ''
)

$ErrorActionPreference = 'Stop'

if (-not $Objdump) {
    $cmd = Get-Command 'llvm-objdump.exe' -ErrorAction SilentlyContinue
    if (-not $cmd) { throw 'llvm-objdump.exe not found (pass -Objdump or put the LLVM-MinGW bin on PATH)' }
    $Objdump = $cmd.Source
}

# Functions introduced after Windows 7. Kept as the union of the APIs this
# program (or its dependencies) could plausibly call; extend this first when a
# new "minimum Windows" API is considered. Everything else is resolved through
# GetProcAddress.
$forbidden = @(
    # DPI (Windows 8.1 / 10)
    'GetDpiForWindow', 'GetDpiForSystem', 'GetSystemDpiForProcess',
    'GetSystemMetricsForDpi', 'SetProcessDpiAwarenessContext',
    'SetThreadDpiAwarenessContext', 'GetThreadDpiAwarenessContext',
    'GetWindowDpiAwarenessContext', 'GetDpiForMonitor', 'SetProcessDpiAwareness',
    'GetScaleFactorForMonitor', 'EnableNonClientDpiScaling',
    'AdjustWindowRectExForDpi', 'AreDpiAwarenessContextsEqual',
    # Pointer / touch injection (Windows 8 / 10)
    'GetPointerInfo', 'GetPointerInfoHistory', 'GetPointerFrameInfo',
    'GetPointerFrameInfoHistory', 'GetPointerTouchInfo', 'GetPointerTouchInfoHistory',
    'GetPointerPenInfo', 'GetPointerPenInfoHistory', 'GetPointerFrameTouchInfo',
    'GetPointerFramePenInfo', 'GetPointerType', 'GetPointerCursorId',
    'GetPointerDeviceRects', 'InitializeTouchInjection', 'InjectTouchInput',
    'EnableMouseInPointer', 'IsMouseInPointerEnabled', 'RegisterPointerInputTarget',
    # Clocks, synchronization and threads (Windows 8 / 10)
    'GetSystemTimePreciseAsFileTime', 'WaitOnAddress', 'WakeByAddressSingle',
    'WakeByAddressAll', 'SetThreadDescription', 'GetThreadDescription',
    # Files (Windows 8 / 10)
    'CreateFile2', 'GetTempPath2W',
    # Process mitigation / packages (Windows 8+)
    'SetProcessMitigationPolicy', 'GetProcessMitigationPolicy',
    'GetCurrentPackageFullName', 'GetCurrentPackageId'
)

$lines = & $Objdump -p $Exe 2>$null
if ($LASTEXITCODE -ne 0) { throw "llvm-objdump failed on $Exe" }

$inImports = $false
$dll = ''
$hits = New-Object System.Collections.Generic.List[string]
$imports = 0
foreach ($line in $lines) {
    if ($line -match 'The Import Tables:') { $inImports = $true; continue }
    if (-not $inImports) { continue }
    if ($line -match '^\s*Export Table:') { break }
    if ($line -match 'DLL Name:\s*(\S+)') { $dll = $Matches[1]; continue }
    if ($line -match '^\s+\d+\s+([A-Za-z_?][A-Za-z0-9_@?$]*)\s*$') {
        $name = $Matches[1]
        $imports++
        if ($forbidden -contains $name) {
            $hits.Add("$dll!$name")
        }
    }
}

# The WinPTY fallback is loaded with LoadLibrary only when ConPTY is missing.
if ($lines -match 'DLL Name:\s*winpty\.dll') {
    $hits.Add('winpty.dll (must remain a runtime LoadLibrary)')
}

if ($hits.Count -gt 0) {
    Write-Host "Win7 import audit FAILED for ${Exe}:"
    $hits | Sort-Object -Unique | ForEach-Object { Write-Host "  $_" }
    exit 1
}
Write-Host "Win7 import audit ok ($imports imports; UCRT excepted)"
