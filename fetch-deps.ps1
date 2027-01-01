# Fetches the vendored editor core: Scintilla + Lexilla (both HPND licensed).
# Run once after cloning NightCode. build-editor.ps1 will also call it if the
# sources are missing.

param([switch]$Force)

$ErrorActionPreference = 'Stop'

$root = $PSScriptRoot
$tp = Join-Path $root 'third_party'

$packages = @(
    @{
        Name   = 'scintilla'
        Url    = 'https://www.scintilla.org/scintilla569.zip'
        Dir    = 'scintilla'
        Sha256 = 'FDDC637AFA6E3A9205A5AD67C777D711A921ED2797D792F3034010C1BE1539D6'
    },
    @{
        Name   = 'lexilla'
        Url    = 'https://www.scintilla.org/lexilla555.zip'
        Dir    = 'lexilla'
        Sha256 = '713ADA097B7DA0594638E2C5723D8DEA486653C23EC2E0C12631DF7E5B7F0991'
    }
)

New-Item -ItemType Directory -Force -Path $tp | Out-Null

foreach ($pkg in $packages) {
    $dest = Join-Path $tp $pkg.Dir
    if ((Test-Path $dest) -and -not $Force) {
        Write-Host "$($pkg.Dir) already present"
        continue
    }

    $zip = Join-Path $tp ($pkg.Name + '.zip')
    if (-not (Test-Path $zip) -or $Force) {
        Write-Host "downloading $($pkg.Url)"
        $ProgressPreference = 'SilentlyContinue'
        Invoke-WebRequest -Uri $pkg.Url -OutFile $zip -TimeoutSec 180
    }

    if ($pkg.Sha256) {
        $actual = (Get-FileHash -Path $zip -Algorithm SHA256).Hash.ToUpperInvariant()
        if ($actual -ne $pkg.Sha256.ToUpperInvariant()) {
            throw "SHA256 mismatch for $($pkg.Name): expected $($pkg.Sha256), got $actual"
        }
        Write-Host "verified $($pkg.Name) SHA256"
    }

    Write-Host "extracting $($pkg.Name)"
    Expand-Archive -Path $zip -DestinationPath $tp -Force
}

# Apply NightCode's local patches (patches/*.patch, unified diffs against the
# pristine zips above) so a re-fetch cannot silently wipe vendored changes.
# Currently: scintilla-pixel-offset.patch (SCI_SETVERTICALPIXELOFFSET plus
# SCI_SETFRACTIONALSCROLLPOS, which shifts the painted client and repaints only
# the newly exposed band).
# All patches are relative to third_party/scintilla and applied there.
# NOTE: the patch file is piped through stdin on purpose — this machine's
# Git for Windows patch.exe silently no-ops when given a file argument.
$patchesDir = Join-Path $root 'patches'
$patchFiles = @(Get-ChildItem -Path $patchesDir -Filter '*.patch' -ErrorAction SilentlyContinue)
$patchTarget = Join-Path $tp 'scintilla'
if ($patchFiles.Count -gt 0) {
    $patchExe = Get-Command patch.exe -ErrorAction SilentlyContinue
    if (-not $patchExe) {
        # Derive the location from git.exe on PATH (Git for Windows keeps
        # patch.exe in <git-root>\usr\bin), then fall back to the usual
        # install roots.
        $candidates = @()
        $gitExe = Get-Command git.exe -ErrorAction SilentlyContinue
        if ($gitExe) {
            $candidates += Join-Path (Split-Path (Split-Path $gitExe.Source)) 'usr\bin\patch.exe'
        }
        $candidates += @("$env:ProgramFiles\Git\usr\bin\patch.exe",
                         "${env:ProgramFiles(x86)}\Git\usr\bin\patch.exe")
        foreach ($candidate in $candidates) {
            if ($candidate -and (Test-Path $candidate)) { $patchExe = $candidate; break }
        }
    }
    if (-not $patchExe) {
        throw "patch.exe not found (Git for Windows provides it); cannot apply vendored patches"
    }
    $patchExePath = if ($patchExe -is [System.Management.Automation.CommandInfo]) { $patchExe.Source } else { [string]$patchExe }
    foreach ($patchFile in $patchFiles) {
        Write-Host "applying $($patchFile.Name)"
        Get-Content $patchFile.FullName -Raw |
            & $patchExePath --forward -p1 -d $patchTarget --no-backup-if-mismatch
        if ($LASTEXITCODE -ne 0) { throw "patch $($patchFile.Name) failed with exit $LASTEXITCODE" }
        $rej = Get-ChildItem -Path $tp -Recurse -Filter '*.rej'
        if ($rej) { throw "patch $($patchFile.Name) left .rej files: $($rej.FullName -join ', ')" }
    }
}

Write-Host "third_party ready:"
Get-ChildItem $tp -Directory | ForEach-Object { "  $($_.Name)" }
