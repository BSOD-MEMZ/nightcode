# Builds NightCode with LLVM-MinGW (clang + UCRT, static, single exe).
#
#   .\build.ps1                  # release, x64, output in build\
#   .\build.ps1 -Debug           # debug symbols
#   .\build.ps1 -Arch x86        # 32-bit x86 (Win7 SP1+)
#   .\build.ps1 -Arch arm64      # Windows 10/11 ARM64
#   .\build.ps1 -OutDir build\stage\x86 -Arch x86   # per-arch output folder
#
# Requires: winget install MartinStorsjo.LLVM-MinGW.UCRT

param(
    [switch]$Debug,
    [switch]$Clean,
    [string]$Arch = 'x64',
    [string]$OutDir = 'build'
)

$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'tools\arch.ps1')
$archInfo = Get-NightCodeArch $Arch

$binDir = $null
$toolchains = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Directory -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -like 'MartinStorsjo.LLVM-MinGW*' }
if ($toolchains) {
    $bin = Get-ChildItem $toolchains[0].FullName -Directory -Recurse -Depth 2 |
        Where-Object { $_.Name -eq 'bin' } |
        Select-Object -First 1
    if ($bin) { $binDir = $bin.FullName }
}
if (-not $binDir) {
    $cmd = Get-Command "$($archInfo.Triple)-clang++.exe" -ErrorAction SilentlyContinue
    if (-not $cmd) { $cmd = Get-Command "$($archInfo.Triple)-clang++" -ErrorAction SilentlyContinue }
    if ($cmd) { $binDir = Split-Path $cmd.Source -Parent }
}
if (-not $binDir) {
    throw "LLVM-MinGW not found. Run: winget install MartinStorsjo.LLVM-MinGW.UCRT"
}

$env:PATH = "$binDir;$env:PATH"
$cxx = Join-Path $binDir "$($archInfo.Triple)-clang++.exe"
$resource = Join-Path $binDir "$($archInfo.Triple)-windres.exe"

$root = $PSScriptRoot
$scintilla = Join-Path $root 'third_party\scintilla'
$lexilla = Join-Path $root 'third_party\lexilla'
$scintillaLib = Join-Path $root "build\lib\$($archInfo.Name)\libnightcode_editor.a"
$outDir = if ([System.IO.Path]::IsPathRooted($OutDir)) { $OutDir } else { Join-Path $root $OutDir }

# Clean only the app outputs; the editor core library lives under build\lib too,
# so rebuild it afterwards if it went away.
if ($Clean) {
    Remove-Item (Join-Path $outDir 'NightCode.exe') -Force -ErrorAction SilentlyContinue
    Remove-Item (Join-Path $outDir 'nightcode-res.o') -Force -ErrorAction SilentlyContinue
    # The app object cache moved under build\obj\app\<arch>\<mode>; clean only
    # this architecture's cache, not the other two.
    Remove-Item (Join-Path $root "build\obj\app\$($archInfo.Name)") -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item (Join-Path $outDir 'themes') -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item (Join-Path $outDir 'prompts') -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item (Join-Path $outDir 'assets') -Recurse -Force -ErrorAction SilentlyContinue
}

# Always let the editor-core script decide whether anything needs rebuilding.
# It now checks headers and object timestamps, so an edit under third_party that
# changes a class layout (Editor.h) cannot leave a half-old library behind when
# only build.ps1 is run. It exits immediately when every object is current.
Write-Host "Checking editor core for $($archInfo.Name)..."
& (Join-Path $root 'build-editor.ps1') -Arch $archInfo.Name
if ($LASTEXITCODE -ne 0) { throw "Editor core build failed." }
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$sources = Get-ChildItem (Join-Path $root 'src') -Filter *.cpp | ForEach-Object { $_.FullName }

$common = @(
    '-std=c++20', '-municode', '-mwindows', '-DNOMINMAX', '-DWIN32_LEAN_AND_MEAN',
    '-DUNICODE', '-D_UNICODE', '-D_WIN32_WINNT=0x0601', '-DWINVER=0x0601',
    "-march=$($archInfo.March)",
    "-I$lexilla\include", "-I$lexilla\lexlib", "-I$scintilla\include", "-I$($root)\src"
)

$mode = if ($Debug) { @('-g', '-O0', '-D_DEBUG') } else { @('-O2', '-DNDEBUG', '-s') }

$objMode = if ($Debug) { 'debug' } else { 'release' }
# Per-arch object cache: build\obj\app\<arch>\<mode>. The cache name includes
# the architecture so x86 and arm64 objects can never be linked into an x64
# build (or the reverse) just because they were the newest ones on disk.
$appObjDir = Join-Path $root "build\obj\app\$($archInfo.Name)\$objMode"
New-Item -ItemType Directory -Force -Path $appObjDir | Out-Null

$exe = Join-Path $outDir 'NightCode.exe'
# Keep the compiled resource in the object cache, not in the output folder:
# it used to be written next to NightCode.exe and ended up inside every release zip.
$res = Join-Path $appObjDir 'nightcode-res.o'

# The link step writes straight over NightCode.exe, so any handle still open on the
# old exe fails with ld.lld's "failed to write output ... Permission denied" and
# leaves the previous build in place. That is nearly always the app itself still
# running, or a real-time AV scan of the exe written a second ago. Wait out a
# transient lock, then name the real problem instead of a linker error.
for ($attempt = 0; ; $attempt++) {
    try {
        if (Test-Path $exe) {
            $probe = [System.IO.File]::Open($exe, 'Open', 'ReadWrite', 'None')
            $probe.Close()
        }
        break
    } catch {
        if ($attempt -lt 15) { Start-Sleep -Milliseconds 200; continue }
        $holder = Get-Process -Name 'NightCode' -ErrorAction SilentlyContinue |
            Where-Object { $_.Path -eq $exe } | Select-Object -First 1
        $reason = if ($holder) {
            "NightCode.exe is still running (PID $($holder.Id))"
        } else {
            "another process holds it ($($_.Exception.Message))"
        }
        throw "$reason. Close the window (or the antivirus scan) and build again: '$exe' cannot be replaced."
    }
}

Write-Host "Compiling resources..."
& $resource -i "$root\NightCode.rc" -o $res -I "$root" -O coff
if ($LASTEXITCODE -ne 0) { throw "Resource compile failed ($LASTEXITCODE)" }

Write-Host "Compiling $($sources.Count) sources (parallel incremental) -> $exe"

$newestHeader = (Get-ChildItem (Join-Path $root 'src') -File |
    Where-Object { $_.Extension -in @('.hpp', '.h', '.inc') } |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1).LastWriteTime

$jobs = @()
$objects = @()
foreach ($src in $sources) {
    $base = [System.IO.Path]::GetFileNameWithoutExtension($src)
    $obj = Join-Path $appObjDir ($base + '.o')
    $objects += $obj
    $srcTime = (Get-Item $src).LastWriteTime
    $upToDate = (Test-Path $obj) -and
        ((Get-Item $obj).LastWriteTime -ge $srcTime) -and
        (-not $newestHeader -or (Get-Item $obj).LastWriteTime -ge $newestHeader)
    if (-not $upToDate) {
        $jobs += [pscustomobject]@{ Src = $src; Obj = $obj }
    }
}

if ($jobs.Count -gt 0) {
    Write-Host "  rebuilding $($jobs.Count) changed unit(s) (cached: $($sources.Count - $jobs.Count))..."
    $compileFlags = @('-c') + $common + $mode
    if ($PSVersionTable.PSVersion.Major -ge 7) {
        $results = $jobs | ForEach-Object -Parallel {
            $cxx = $using:cxx
            $flags = $using:compileFlags
            $job = $_
            $out = & $cxx @flags $job.Src '-o' $job.Obj 2>&1 | Out-String
            if ($LASTEXITCODE -ne 0) { return "FAILED: $($job.Src)`n$out" }
            return $null
        } -ThrottleLimit 12
    } else {
        $pool = [runspacefactory]::CreateRunspacePool(1, 12)
        $pool.Open()
        $worker = {
            param($cxx, $flags, $job)
            $out = & $cxx @flags $job.Src '-o' $job.Obj 2>&1 | Out-String
            if ($LASTEXITCODE -ne 0) { return "FAILED: $($job.Src)`n$out" }
            return $null
        }
        $tasks = @()
        foreach ($job in $jobs) {
            $ps = [powershell]::Create()
            $ps.RunspacePool = $pool
            [void]$ps.AddScript($worker).AddArgument($cxx).AddArgument($compileFlags).AddArgument($job)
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
        throw "Compile failed ($($failures.Count) unit(s))."
    }
} else {
    Write-Host "  all $($sources.Count) objects up to date."
}

Write-Host "Linking $exe ($($archInfo.Name))..."
& $cxx @mode $objects $res $scintillaLib `
    '-municode' '-mwindows' `
    '-ldwmapi' '-lcomctl32' '-lgdi32' '-luser32' `
    '-lole32' '-loleaut32' '-luuid' '-lshell32' '-lshlwapi' '-limm32' '-luxtheme' '-lwindowscodecs' '-lmsimg32' '-ladvapi32' '-lwinhttp' `
    '-static' '-o' $exe
if ($LASTEXITCODE -ne 0) { throw "Link failed ($LASTEXITCODE)" }

# The x86/x64 targets are Windows 7: a direct import of a Windows 8/10 API would
# make the loader refuse to start the app there. This fails the build instead,
# pointing at the exact import to replace with a wincompat.cpp / LoadLibrary
# wrapper. arm64 has no Windows 7, but the same audit is still a cheap guard
# against a static import of an API the Win10 ARM64 baseline lacks.
& (Join-Path $root 'tools\check-win7-imports.ps1') -Exe $exe -Objdump (Join-Path $binDir 'llvm-objdump.exe')
if ($LASTEXITCODE -ne 0) { throw "Win7 import audit failed." }

# Copy directory *contents* into an existing destination. The old
# `Copy-Item source dest -Recurse` form nests source under dest when dest still
# exists (e.g. Remove-Item could not delete a file locked by a running app),
# which left build\assets\assets\... and dropped fonts\vs-seti-icon-theme.json
# from its expected path — every Seti file icon then went blank.
function Copy-AppDirectory([string]$source, [string]$destination) {
    if (Test-Path $destination) {
        Remove-Item $destination -Recurse -Force -ErrorAction SilentlyContinue
    }
    New-Item -ItemType Directory -Force -Path $destination | Out-Null
    Copy-Item (Join-Path $source '*') $destination -Recurse -Force
}
foreach ($folder in @('themes', 'prompts', 'assets')) {
    Copy-AppDirectory (Join-Path $root $folder) (Join-Path $outDir $folder)
}

# WinPTY is the Windows 7/8 terminal fallback. Windows 10 1809+ uses ConPTY and
# never loads these files; keeping them beside the exe is what lets one build
# run on both. The DLL and agent are copied together because the DLL launches
# winpty-agent.exe from its own directory. The repository only ships x64 WinPTY
# binaries, so the x86 and arm64 packages omit them: Win10/11 on those targets
# never needs them, and Win7 x86 terminal support would need a 32-bit build of
# WinPTY added under vendor\winpty\bin\x86.
$winptyBin = Join-Path $root "vendor\winpty\bin\$($archInfo.Name)"
if (Test-Path $winptyBin) {
    foreach ($name in @('winpty.dll', 'winpty-agent.exe')) {
        Copy-Item (Join-Path $winptyBin $name) (Join-Path $outDir $name) -Force
    }
    Copy-Item (Join-Path $root 'vendor\winpty\LICENSE') (Join-Path $outDir 'winpty-LICENSE.txt') -Force
} else {
    Write-Host "No WinPTY binaries for $($archInfo.Name); skipping the pre-ConPTY terminal fallback."
}

# MIT requires the licence text to travel with the binary.
Copy-Item (Join-Path $root 'LICENSE') (Join-Path $outDir 'LICENSE') -Force

$info = Get-Item $exe
Write-Host ("Built {0} {1} ({2:N0} KB) -> {3}" -f $archInfo.Name, $info.Name, ($info.Length / 1KB), $exe)
