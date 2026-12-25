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

Write-Host "third_party ready:"
Get-ChildItem $tp -Directory | ForEach-Object { "  $($_.Name)" }
