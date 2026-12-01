# Builds and runs every tests\*_test.cpp. Exit code is non-zero when a test fails.
#
#   .\tests\run.ps1

$ErrorActionPreference = 'Stop'

$toolchains = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Directory |
    Where-Object { $_.Name -like 'MartinStorsjo.LLVM-MinGW*' }
if (-not $toolchains) { throw "LLVM-MinGW not found. Run: winget install MartinStorsjo.LLVM-MinGW.UCRT" }
$bin = Get-ChildItem $toolchains[0].FullName -Directory -Recurse -Depth 2 |
    Where-Object { $_.Name -eq 'bin' } | Select-Object -First 1
$cxx = Join-Path $bin.FullName 'x86_64-w64-mingw32-clang++.exe'

$root = Split-Path $PSScriptRoot -Parent
$lexillaInc = Join-Path $root 'third_party\lexilla\include'
$out = Join-Path $root 'build\tests'
New-Item -ItemType Directory -Force -Path $out | Out-Null

$failed = 0
$tests = Get-ChildItem $PSScriptRoot -Filter '*_test.cpp'
if (-not $tests) { Write-Host "no tests found"; exit 0 }

foreach ($test in $tests) {
    $exe = Join-Path $out ($test.BaseName + '.exe')
    Write-Host "`n=== $($test.Name) ==="

    $sources = @($test.FullName)
    # Pull in the implementation files the test needs, by convention: a test named
    # <area>_test.cpp links src\<area>.cpp when it exists.
    $impl = Join-Path $root ("src\" + ($test.BaseName -replace '_test$', '') + '.cpp')
    if (Test-Path $impl) { $sources += $impl }
    # A test whose module depends on another one declares it on a `// deps:` line,
    # e.g. `// deps: gitgraph.cpp` for tests/scm_test.cpp. That keeps the runner
    # free of a hardcoded per-test table.
    foreach ($line in (Get-Content $test.FullName -TotalCount 20)) {
        if ($line -match '^\s*//\s*deps:\s*(.+)$') {
            foreach ($name in ($matches[1] -split '[, ]+')) {
                if (-not $name) { continue }
                $extra = Join-Path $root ("src\" + $name)
                if ((Test-Path $extra) -and ($sources -notcontains $extra)) { $sources += $extra }
            }
        }
    }
    # Every module may call T(Str), so the string table is always linked.
    $i18n = Join-Path $root 'src\i18n.cpp'
    if ((Test-Path $i18n) -and ($sources -notcontains $i18n)) { $sources += $i18n }

    & $cxx '-std=c++20' '-O1' '-DNOMINMAX' '-DWIN32_LEAN_AND_MEAN' '-DUNICODE' '-D_UNICODE' `
        "-I$root\src" "-I$lexillaInc" @sources '-static' '-lgdi32' '-luser32' '-lmsimg32' '-lshlwapi' '-lwindowscodecs' '-lole32' '-lwinhttp' '-o' $exe
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  build failed"
        $failed++
        continue
    }

    & $exe
    if ($LASTEXITCODE -ne 0) { $failed++ }
}

Write-Host ""
if ($failed -eq 0) {
    Write-Host "ALL TESTS PASSED"
    exit 0
}
Write-Host "$failed test file(s) failed"
exit 1
