# Builds the editor core (Scintilla 5 + Lexilla 5) into a static library.
# Cached: re-runs are near-instant unless sources change.
#
#   .\build-editor.ps1 [-Force] [-Arch x86|x64|arm64]

param(
    [switch]$Force,
    [string]$Arch = 'x64'
)

$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'tools\arch.ps1')
$archInfo = Get-NightCodeArch $Arch

$cxx = $null
$ar = $null
$toolchains = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Directory -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -like 'MartinStorsjo.LLVM-MinGW*' }
if ($toolchains) {
    $bin = Get-ChildItem $toolchains[0].FullName -Directory -Recurse -Depth 2 |
        Where-Object { $_.Name -eq 'bin' } | Select-Object -First 1
    if ($bin) {
        $cxx = Join-Path $bin.FullName "$($archInfo.Triple)-clang++.exe"
        $ar = Join-Path $bin.FullName 'llvm-ar.exe'
    }
}
if (-not $cxx -or -not (Test-Path $cxx)) {
    $cmd = Get-Command "$($archInfo.Triple)-clang++.exe" -ErrorAction SilentlyContinue
    if (-not $cmd) { $cmd = Get-Command "$($archInfo.Triple)-clang++" -ErrorAction SilentlyContinue }
    if ($cmd) {
        $cxx = $cmd.Source
        $arCandidate = Join-Path (Split-Path $cxx -Parent) 'llvm-ar.exe'
        if (Test-Path $arCandidate) {
            $ar = $arCandidate
        } else {
            $arCmd = Get-Command 'llvm-ar.exe' -ErrorAction SilentlyContinue
            if ($arCmd) { $ar = $arCmd.Source }
        }
    }
}
if (-not $cxx -or -not (Test-Path $cxx)) { throw "LLVM-MinGW not found. Run: winget install MartinStorsjo.LLVM-MinGW.UCRT" }
if (-not $ar -or -not (Test-Path $ar)) { throw "llvm-ar not found next to $cxx or on PATH." }

$root = $PSScriptRoot
$sci = Join-Path $root 'third_party\scintilla'
$lex = Join-Path $root 'third_party\lexilla'
# One object/lib cache per architecture: mixing x86, x64 and arm64 objects in
# one archive would make the linker reject the app (or silently pick the wrong
# Scintilla class layout). The x64 cache used to live in build\obj and
# build\lib; it now lives under the x64 subfolder so a multi-arch release can
# keep all three builds hot at once.
$objRoot = Join-Path $root "build\obj\$($archInfo.Name)"
$libDir = Join-Path $root "build\lib\$($archInfo.Name)"
$libPath = Join-Path $libDir 'libnightcode_editor.a'

New-Item -ItemType Directory -Force -Path (Join-Path $objRoot 'scintilla'),
    (Join-Path $objRoot 'lexilla'), $libDir | Out-Null

# Do not trust the archive's timestamp to mean the objects are current: the
# archive is re-linked from whatever .o files exist, so the per-object check
# below is the only thing that decides whether a source or header change was
# compiled. Skipping that check (the old early exit) is what kept a stale
# ScintillaBase.o alive after Editor.h changed.

$defs = @(
    '-std=c++20', '-O2', '-DNDEBUG',
    '-D_WIN32_WINNT=0x0601', '-DWINVER=0x0601',
    '-DNOMINMAX', '-DWIN32_LEAN_AND_MEAN', '-DUNICODE', '-D_UNICODE',
    "-march=$($archInfo.March)"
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

# The object cache used to compare each .o only with its own .cxx, so a header
# edit (the NightCode Scintilla patches change Editor.h's vtable layout) left
# objects compiled against the old class layout. Mixing those with freshly
# compiled ones makes virtual calls land on the wrong slot — a right-click in
# the editor crashed in CaseMapString because of exactly that. Any header newer
# than an object invalidates it, and -Force now really recompiles everything.
$newestHeader = Get-ChildItem $sci, $lex -Recurse -Include *.h, *.hpp |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
$headerStamp = if ($newestHeader) { $newestHeader.LastWriteTime.Ticks } else { 0 }

Write-Host "Compiling $($jobs.Count) editor sources for $($archInfo.Name) ($($archInfo.Triple))..."

if ($PSVersionTable.PSVersion.Major -ge 7) {
    $results = $jobs | ForEach-Object -Parallel {
        $cxx = $using:cxx
        $defs = $using:defs
        $job = $_
        $force = $using:Force
        $headerStamp = $using:headerStamp
        if (-not $force -and (Test-Path $job.Obj)) {
            $objTime = (Get-Item $job.Obj).LastWriteTime.Ticks
            if ($objTime -ge (Get-Item $job.Src).LastWriteTime.Ticks -and
                $objTime -ge $headerStamp) {
                return $null
            }
        }
        $args = @('-c') + $defs + $job.Inc + @($job.Src, '-o', $job.Obj)
        & $cxx @args 2>&1 | Out-Null
        if ($LASTEXITCODE -ne 0) { return "FAILED: $($job.Src)" }
        return $null
    } -ThrottleLimit 12
} else {
    $pool = [runspacefactory]::CreateRunspacePool(1, 12)
    $pool.Open()
    $worker = {
        param($cxx, $defs, $job, $force, $headerStamp)
        if (-not $force -and (Test-Path $job.Obj)) {
            $objTime = (Get-Item $job.Obj).LastWriteTime.Ticks
            if ($objTime -ge (Get-Item $job.Src).LastWriteTime.Ticks -and
                $objTime -ge $headerStamp) {
                return $null
            }
        }
        $compileArgs = @('-c') + $defs + $job.Inc + @($job.Src, '-o', $job.Obj)
        & $cxx @compileArgs 2>&1 | Out-Null
        if ($LASTEXITCODE -ne 0) { return "FAILED: $($job.Src)" }
        return $null
    }
    $tasks = @()
    foreach ($job in $jobs) {
        $ps = [powershell]::Create()
        $ps.RunspacePool = $pool
        [void]$ps.AddScript($worker).AddArgument($cxx).AddArgument($defs).AddArgument($job).AddArgument([bool]$Force).AddArgument($headerStamp)
        $tasks += [pscustomobject]@{ PS = $ps; Handle = $ps.BeginInvoke() }
    }
    $results = @()
    foreach ($t in $tasks) {
        $results += $t.PS.EndInvoke($t.Handle)
        $t.PS.Dispose()
    }
    $pool.Close()
    $pool.Dispose()
}

$failures = $results | Where-Object { $_ }
if ($failures) {
    $failures | ForEach-Object { Write-Host $_ }
    throw "Editor core build failed."
}

# Only the editor core objects belong in the archive. Recursing all of
# build\obj also swept in the app's own main.o (twice: debug and release), so
# an app build could make the archive look stale and the archive carried
# members it must never resolve.
$objects = @(Get-ChildItem (Join-Path $objRoot 'scintilla'), (Join-Path $objRoot 'lexilla') -Recurse -Filter *.o)
$libStamp = if (Test-Path $libPath) { (Get-Item $libPath).LastWriteTime.Ticks } else { 0 }
$newerObject = $objects | Where-Object { $_.LastWriteTime.Ticks -gt $libStamp } | Select-Object -First 1
if (-not $newerObject -and -not $Force) {
    Write-Host "Editor core up to date: $libPath"
    exit 0
}

if (Test-Path $libPath) { Remove-Item $libPath -Force }
$objectPaths = $objects | ForEach-Object { $_.FullName }
& $ar rcs $libPath @objectPaths
if ($LASTEXITCODE -ne 0) { throw "ar failed" }

Write-Host ("Built {0} ({1:N0} KB, {2} objects)" -f (Split-Path $libPath -Leaf),
    ((Get-Item $libPath).Length / 1KB), $objects.Count)
