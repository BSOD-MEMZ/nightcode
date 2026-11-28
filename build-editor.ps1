# Builds the editor core (Scintilla 5 + Lexilla 5) into a static library.
# Cached: re-runs are near-instant unless sources change.
#
#   .\build-editor.ps1 [-Force]

param([switch]$Force)

$ErrorActionPreference = 'Stop'

$toolchains = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Directory |
    Where-Object { $_.Name -like 'MartinStorsjo.LLVM-MinGW*' }
if (-not $toolchains) { throw "LLVM-MinGW not found. Run: winget install MartinStorsjo.LLVM-MinGW.UCRT" }
$bin = Get-ChildItem $toolchains[0].FullName -Directory -Recurse -Depth 2 |
    Where-Object { $_.Name -eq 'bin' } | Select-Object -First 1
$cxx = Join-Path $bin.FullName 'x86_64-w64-mingw32-clang++.exe'
$ar = Join-Path $bin.FullName 'llvm-ar.exe'

$root = $PSScriptRoot
$sci = Join-Path $root 'third_party\scintilla'
$lex = Join-Path $root 'third_party\lexilla'
$objRoot = Join-Path $root 'build\obj'
$libDir = Join-Path $root 'build\lib'
$libPath = Join-Path $libDir 'libnightcode_editor.a'

New-Item -ItemType Directory -Force -Path (Join-Path $objRoot 'scintilla'),
    (Join-Path $objRoot 'lexilla'), $libDir | Out-Null

if ($Force -or -not (Test-Path $libPath)) { } else {
    $newestSource = Get-ChildItem $sci, $lex -Recurse -Include *.cxx, *.h |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if ($newestSource.LastWriteTime -lt (Get-Item $libPath).LastWriteTime) {
        Write-Host "Editor core up to date: $libPath"
        exit 0
    }
}

$defs = @(
    '-std=c++20', '-O2', '-DNDEBUG',
    '-D_WIN32_WINNT=0x0A00', '-DWINVER=0x0A00',
    '-DNOMINMAX', '-DWIN32_LEAN_AND_MEAN', '-DUNICODE', '-D_UNICODE',
    '-march=x86-64-v3'
)

$scintillaInc = @("-I$sci\include", "-I$sci\src")
$lexillaInc = @("-I$lex\include", "-I$lex\lexlib", "-I$lex\src", "-I$sci\include")

$jobs = @()
foreach ($f in Get-ChildItem "$sci\src" -Filter *.cxx) {
    $jobs += [pscustomobject]@{
        Src = $f.FullName
        Obj = Join-Path (Join-Path $objRoot 'scintilla') ($f.BaseName + '.o')
        Inc = $scintillaInc
    }
}
foreach ($f in Get-ChildItem "$sci\win32" -Filter *.cxx) {
    if ($f.Name -eq 'ScintillaDLL.cxx') { continue }
    $jobs += [pscustomobject]@{
        Src = $f.FullName
        Obj = Join-Path (Join-Path $objRoot 'scintilla') ('win_' + $f.BaseName + '.o')
        Inc = $scintillaInc
    }
}
foreach ($f in Get-ChildItem "$lex\lexlib" -Filter *.cxx) {
    $jobs += [pscustomobject]@{
        Src = $f.FullName
        Obj = Join-Path (Join-Path $objRoot 'lexilla') ('lib_' + $f.BaseName + '.o')
        Inc = $lexillaInc
    }
}
foreach ($f in Get-ChildItem "$lex\lexers" -Filter *.cxx) {
    $jobs += [pscustomobject]@{
        Src = $f.FullName
        Obj = Join-Path (Join-Path $objRoot 'lexilla') ($f.BaseName + '.o')
        Inc = $lexillaInc
    }
}
foreach ($f in Get-ChildItem "$lex\src" -Filter *.cxx) {
    $jobs += [pscustomobject]@{
        Src = $f.FullName
        Obj = Join-Path (Join-Path $objRoot 'lexilla') ('src_' + $f.BaseName + '.o')
        Inc = $lexillaInc
    }
}

Write-Host "Compiling $($jobs.Count) editor sources..."

$results = $jobs | ForEach-Object -Parallel {
    $cxx = $using:cxx
    $defs = $using:defs
    $job = $_
    if ((Test-Path $job.Obj) -and
        ((Get-Item $job.Obj).LastWriteTime -ge (Get-Item $job.Src).LastWriteTime)) {
        return $null
    }
    $args = @('-c') + $defs + $job.Inc + @($job.Src, '-o', $job.Obj)
    & $cxx @args 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) { return "FAILED: $($job.Src)" }
    return $null
} -ThrottleLimit 12

$failures = $results | Where-Object { $_ }
if ($failures) {
    $failures | ForEach-Object { Write-Host $_ }
    throw "Editor core build failed."
}

if (Test-Path $libPath) { Remove-Item $libPath -Force }
$objects = Get-ChildItem $objRoot -Recurse -Filter *.o | ForEach-Object { $_.FullName }
& $ar rcs $libPath @objects
if ($LASTEXITCODE -ne 0) { throw "ar failed" }

Write-Host ("Built {0} ({1:N0} KB, {2} objects)" -f (Split-Path $libPath -Leaf),
    ((Get-Item $libPath).Length / 1KB), $objects.Count)
