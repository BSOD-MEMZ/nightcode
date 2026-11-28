# Fetches the vendored editor core: Scintilla + Lexilla (both HPND licensed).
# Run once after cloning NightCode. build-editor.ps1 will also call it if the
# sources are missing.

param([switch]$Force)

$ErrorActionPreference = 'Stop'

$root = $PSScriptRoot
$tp = Join-Path $root 'third_party'

$packages = @(
    @{ Name = 'scintilla'; Url = 'https://www.scintilla.org/scintilla569.zip'; Dir = 'scintilla' },
    @{ Name = 'lexilla';   Url = 'https://www.scintilla.org/lexilla555.zip';  Dir = 'lexilla' }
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

    Write-Host "extracting $($pkg.Name)"
    Expand-Archive -Path $zip -DestinationPath $tp -Force
}

Write-Host "third_party ready:"
Get-ChildItem $tp -Directory | ForEach-Object { "  $($_.Name)" }
