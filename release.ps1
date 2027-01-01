# Packages NightCode for a GitHub release (x86 / x64 / arm64) and optionally
# publishes it with the GitHub CLI.
#
#   .\release.ps1                         # build all three, package into dist\
#   .\release.ps1 -Version v1.0.0         # explicit version / tag name
#   .\release.ps1 -Arch x64,arm64         # subset (e.g. skip x86)
#   .\release.ps1 -NoBuild                # reuse the last stage, only repackage
#   .\release.ps1 -Version v1.0.0 -Publish        # tag + push tag + gh release create
#   .\release.ps1 -Version v1.0.0 -Publish -Draft # upload as a draft release
#
# Each package is a zip whose root folder is NightCode-<version>-win-<arch>\
# containing NightCode.exe, themes\, prompts\, assets\, LICENSE, README.md and
# (x64 only) the WinPTY pair for the Windows 7/8 terminal fallback.
#
# Windows support:
#   x86, x64  Windows 7 SP1 or later. Windows 7 needs KB2999226 (UCRT).
#   arm64     Windows 10 ARM64 / Windows 11 ARM64 only (there is no Win7 ARM64).
#   The repository ships WinPTY binaries for x64 only, so the x86 package has
#   no pre-ConPTY terminal fallback on Windows 7/8 (ConPTY on Win10+ is fine).
#
# Requires: LLVM-MinGW (MartinStorsjo.LLVM-MinGW.UCRT), git; for -Publish also
# the GitHub CLI (`gh`, authenticated). No GitHub token is stored by this script.

param(
    [string]$Version = '',
    [string[]]$Arch = @('x64', 'x86', 'arm64'),
    [switch]$NoBuild,
    [switch]$Publish,
    [switch]$Draft,
    [switch]$Prerelease,
    [switch]$AllowDirty,
    [string]$Repo = ''
)

$ErrorActionPreference = 'Stop'

$root = $PSScriptRoot
. (Join-Path $root 'tools\arch.ps1')

# ---- Version ---------------------------------------------------------------
if (-not $Version) {
    $desc = & git -C $root describe --tags --always 2>$null
    if ($LASTEXITCODE -ne 0 -or -not $desc) { throw 'Cannot derive a version (git describe failed). Pass -Version v1.2.3.' }
    $Version = $desc.Trim()
}
if ($Version -notmatch '^[A-Za-z0-9][A-Za-z0-9._+-]*$') {
    throw "Invalid version/tag '$Version': use only letters, digits and . _ + -"
}
$tag = $Version

# ---- Repository checks ------------------------------------------------------
$tracked = (& git -C $root status --porcelain --untracked-files=no 2>$null | Out-String).Trim()
if ($tracked -and -not $AllowDirty) {
    throw "Working tree has uncommitted tracked changes:`n$tracked`nCommit them first (or pass -AllowDirty)."
}
if ($Publish) {
    if ($Draft -and $Prerelease) { throw '-Draft and -Prerelease are mutually exclusive in GitHub releases.' }
    if (-not (Get-Command gh -ErrorAction SilentlyContinue)) {
        throw 'GitHub CLI (gh) not found: https://cli.github.com/ (then run: gh auth login).'
    }
    & gh auth status 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'gh is not authenticated. Run: gh auth login' }
    $tagCommit = (& git -C $root rev-parse -q --verify "refs/tags/$tag^{}" 2>$null)
    $head = (& git -C $root rev-parse HEAD).Trim()
    if ($tagCommit) {
        if ($tagCommit.Trim() -ne $head) {
            throw "Tag '$tag' already exists at $($tagCommit.Trim()), not at HEAD ($head). Check out that commit or choose a new -Version."
        }
        $viewArgs = @('release', 'view', $tag)
        if ($Repo) { $viewArgs += @('--repo', $Repo) }
        & gh @viewArgs 2>$null | Out-Null
        if ($LASTEXITCODE -eq 0) {
            throw "A GitHub release for '$tag' already exists. Delete it or use a new version/tag."
        }
    }
}

# ---- Prepare ------------------------------------------------------------------
$objdump = & {
    $pkg = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -like 'MartinStorsjo.LLVM-MinGW*' } | Select-Object -First 1
    if ($pkg) {
        $bin = Get-ChildItem $pkg.FullName -Directory -Recurse -Depth 2 |
            Where-Object { $_.Name -eq 'bin' } | Select-Object -First 1
        if ($bin) {
            $candidate = Join-Path $bin.FullName 'llvm-objdump.exe'
            if (Test-Path $candidate) { return $candidate }
        }
    }
    $cmd = Get-Command 'llvm-objdump.exe' -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    throw 'llvm-objdump.exe not found (install LLVM-MinGW or put its bin directory on PATH).'
}

if (-not $NoBuild -and (
        -not (Test-Path (Join-Path $root 'third_party\scintilla')) -or
        -not (Test-Path (Join-Path $root 'third_party\lexilla')))) {
    throw 'third_party\scintilla / lexilla are missing. Run .\fetch-deps.ps1 first.'
}

$releaseRoot = Join-Path $root "build\release\$Version"
$stageRoot = Join-Path $releaseRoot 'stage'
$packagesRoot = Join-Path $releaseRoot 'packages'
$distDir = Join-Path $root 'dist'
if (-not $releaseRoot.StartsWith($root, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "release output escaped the repository: $releaseRoot"
}
New-Item -ItemType Directory -Force -Path $stageRoot, $packagesRoot, $distDir | Out-Null

$archInfos = @()
$seenArch = @{}
foreach ($requested in $Arch) {
    $info = Get-NightCodeArch $requested
    if (-not $seenArch.ContainsKey($info.Name)) {
        $seenArch[$info.Name] = $true
        $archInfos += $info
    }
}
if ($archInfos.Count -eq 0) { throw 'No architectures selected.' }
$assets = @()
$rows = @()
$built = @()

foreach ($info in $archInfos) {
    $archName = $info.Name
    $stageOut = Join-Path $stageRoot $archName
    $exe = Join-Path $stageOut 'NightCode.exe'

    if (-not $NoBuild) {
        if (Test-Path $stageOut) { Remove-Item $stageOut -Recurse -Force }
        Write-Host ""
        Write-Host "===== Building $archName ($($info.Triple)) ====="
        & (Join-Path $root 'build.ps1') -Arch $archName -OutDir $stageOut
        if ($LASTEXITCODE -ne 0) { throw "build.ps1 failed for $archName" }
    }
    if (-not (Test-Path $exe)) {
        throw "No build output for ${archName}: $exe (run without -NoBuild first)."
    }

    # The Win7 import audit runs inside build.ps1; here we check the PE machine
    # type so an arch mix-up (x86 objects linked into the x64 package, say)
    # cannot be published silently.
    $pe = & $objdump -f $exe 2>$null | Out-String
    if ($LASTEXITCODE -ne 0 -or $pe -notmatch [regex]::Escape($info.PeFormat)) {
        throw "$exe is not $($info.PeFormat) (llvm-objdump -f: $($pe.Trim()))"
    }

    $zipBase = "NightCode-$Version-win-$archName"
    $pkgDir = Join-Path $packagesRoot $zipBase
    if (Test-Path $pkgDir) { Remove-Item $pkgDir -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $pkgDir | Out-Null

    # Copy the runtime payload explicitly. Copying the whole stage used to ship
    # the build's nightcode-res.o (an intermediate object) in every zip; an
    # allow-list also keeps future build scratch files out of the release.
    Copy-Item $exe (Join-Path $pkgDir 'NightCode.exe') -Force
    foreach ($folder in @('themes', 'prompts', 'assets')) {
        $srcFolder = Join-Path $stageOut $folder
        if (-not (Test-Path $srcFolder)) { throw "$archName stage is missing $folder\$." }
        $dstFolder = Join-Path $pkgDir $folder
        New-Item -ItemType Directory -Force -Path $dstFolder | Out-Null
        Copy-Item (Join-Path $srcFolder '*') $dstFolder -Recurse -Force
    }
    foreach ($extra in @('winpty.dll', 'winpty-agent.exe', 'winpty-LICENSE.txt')) {
        $srcExtra = Join-Path $stageOut $extra
        if (Test-Path $srcExtra) { Copy-Item $srcExtra (Join-Path $pkgDir $extra) -Force }
    }
    if ($archName -eq 'x64' -and -not (Test-Path (Join-Path $stageOut 'winpty.dll'))) {
        throw 'The x64 stage has no winpty.dll; Windows 7/8 would lose its terminal fallback.'
    }
    Copy-Item (Join-Path $root 'LICENSE') (Join-Path $pkgDir 'LICENSE') -Force
    Copy-Item (Join-Path $root 'README.md') (Join-Path $pkgDir 'README.md') -Force

    $zipPath = Join-Path $distDir "$zipBase.zip"
    if (Test-Path $zipPath) { Remove-Item $zipPath -Force }
    Write-Host "Packing $zipBase.zip..."
    Compress-Archive -Path $pkgDir -DestinationPath $zipPath -CompressionLevel Optimal
    $sha = (Get-FileHash -Algorithm SHA256 -Path $zipPath).Hash.ToLowerInvariant()
    $assets += $zipPath
    $built += [pscustomobject]@{ Arch = $archName; Zip = $zipPath; Sha256 = $sha; PeFormat = $info.PeFormat }

    $win = if ($archName -eq 'arm64') { 'Windows 10/11 ARM64' } else { 'Windows 7 SP1+' }
    $comment = if ($archName -eq 'x64') { 'WinPTY fallback included' }
               elseif ($archName -eq 'x86') { 'no WinPTY fallback (no x86 binaries)' }
               else { 'Win10/11 only' }
    $rows += "| [$zipBase.zip]($zipBase.zip) | $archName | $win | $comment |"
}

# ---- Checksums and release notes ---------------------------------------------
$sumsPath = Join-Path $distDir 'SHA256SUMS.txt'
$sumLines = @($built | ForEach-Object {
    "{0}  {1}" -f $_.Sha256, (Split-Path $_.Zip -Leaf)
})
[System.IO.File]::WriteAllText($sumsPath, ($sumLines -join "`n") + "`n", [System.Text.UTF8Encoding]::new($false))
$assets += $sumsPath

$logRange = '-20'
$prevTag = & git -C $root describe --tags --abbrev=0 2>$null
if ($LASTEXITCODE -eq 0 -and $prevTag) {
    $headTag = & git -C $root describe --tags --exact-match 2>$null
    if ($LASTEXITCODE -eq 0 -and $headTag -and $headTag.Trim() -eq $prevTag.Trim()) {
        $parentTag = & git -C $root describe --tags --abbrev=0 "$($prevTag.Trim())^" 2>$null
        if ($LASTEXITCODE -eq 0 -and $parentTag) { $logRange = "$($parentTag.Trim())..HEAD" }
    } else {
        $logRange = "$($prevTag.Trim())..HEAD"
    }
}
$changeLog = (& git -C $root log --oneline $logRange 2>$null | Out-String).Trim()

$rowText = $rows -join "`n"
$notes = @"
# NightCode $Version

Portable Windows editor, no installer. Extract the zip and run ``NightCode.exe``.

| Download | Arch | Windows | Notes |
|---|---|---|---|
$rowText

## Requirements

- **x86 / x64**: Windows 7 SP1 or later. Windows 7 SP1 needs the Universal C Runtime
  update ([KB2999226](https://support.microsoft.com/kb/2999226)); Windows 8 and later
  include it.
- **arm64**: Windows 10 ARM64 or Windows 11 ARM64. NightCode for ARM64 is a native
  ARM64 build; there is no Windows 7 ARM64.
- The terminal uses ConPTY on Windows 10 1809+ and falls back to WinPTY on Windows 7/8.
  The x64 package ships the WinPTY files; the x86 package does not (no x86 WinPTY
  binaries are vendored), so its terminal is unavailable on Windows 7/8 and works
  through ConPTY on Windows 10+.
- Language servers (clangd, pyright, ...) are optional and not bundled.

## Checksums

``SHA256SUMS.txt`` lists the SHA-256 of every zip in this release.

## Changes

$changeLog
"@
$notesPath = Join-Path $distDir 'release-notes.md'
[System.IO.File]::WriteAllText($notesPath, $notes, [System.Text.UTF8Encoding]::new($false))

# ---- Publish ------------------------------------------------------------------
Write-Host ""
if ($Publish) {
    if (-not (Get-Command gh -ErrorAction SilentlyContinue)) {
        throw 'GitHub CLI (gh) not found: https://cli.github.com/ (then run: gh auth login).'
    }
    & gh auth status 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'gh is not authenticated. Run: gh auth login' }
    if (-not (& git -C $root rev-parse -q --verify "refs/tags/$tag" 2>$null)) {
        & git -C $root tag -a $tag -m "NightCode $tag"
        if ($LASTEXITCODE -ne 0) { throw "Failed to create tag $tag" }
    }
    & git -C $root push origin "refs/tags/$tag"
    if ($LASTEXITCODE -ne 0) { throw "Failed to push tag $tag (check git credentials)" }

    $ghArgs = @('release', 'create', $tag)
    $ghArgs += $assets
    $ghArgs += @('--title', "NightCode $Version", '--notes-file', $notesPath)
    if ($Repo) { $ghArgs += @('--repo', $Repo) }
    if ($Draft) { $ghArgs += '--draft' }
    if ($Prerelease) { $ghArgs += '--prerelease' }
    Write-Host "Creating GitHub release $tag..."
    & gh @ghArgs
    if ($LASTEXITCODE -ne 0) { throw 'gh release create failed (the tag was pushed; fix the cause and re-run with -NoBuild -Publish).' }
    Write-Host "Published $tag."
} else {
    $assetNames = ($assets | ForEach-Object { Split-Path $_ -Leaf }) -join ' '
    Write-Host "Packages are in $distDir"
    $built | ForEach-Object {
        Write-Host ("  {0}  {1}  {2}" -f $_.Arch, (Split-Path $_.Zip -Leaf), $_.Sha256)
    }
    Write-Host ""
    Write-Host "To publish (creates and pushes tag $tag, then uploads):"
    Write-Host "  .\release.ps1 -Version $Version -NoBuild -Publish"
    Write-Host "Manual equivalent:"
    Write-Host "  git tag -a $tag -m `"NightCode $tag`" ; git push origin refs/tags/$tag"
    Write-Host "  gh release create $tag --title `"NightCode $Version`" --notes-file `"$notesPath`" $assetNames"
}
