# Maps a NightCode architecture name to the LLVM-MinGW target triple, -march value
# and the PE format llvm-objdump reports for it. Dot-sourced by build.ps1,
# build-editor.ps1 and release.ps1 so the three never drift apart.
#
#   x64   Windows x86-64 (Windows 7 SP1 and later)
#   x86   Windows i686   (Windows 7 SP1 and later, 32-bit processes)
#   arm64 Windows ARM64  (Windows 10 ARM64 / Windows 11 ARM64 only - no Win7)
function Get-NightCodeArch {
    param([string]$Arch = 'x64')

    $key = if ($Arch) { $Arch.Trim().ToLowerInvariant() } else { 'x64' }
    switch ($key) {
        'x64' {
            $name = 'x64'; $triple = 'x86_64-w64-mingw32'
            $march = 'x86-64'; $pe = 'coff-x86-64'
        }
        'x86-64' {
            $name = 'x64'; $triple = 'x86_64-w64-mingw32'
            $march = 'x86-64'; $pe = 'coff-x86-64'
        }
        'amd64' {
            $name = 'x64'; $triple = 'x86_64-w64-mingw32'
            $march = 'x86-64'; $pe = 'coff-x86-64'
        }
        'x86' {
            $name = 'x86'; $triple = 'i686-w64-mingw32'
            $march = 'i686'; $pe = 'coff-i386'
        }
        'i686' {
            $name = 'x86'; $triple = 'i686-w64-mingw32'
            $march = 'i686'; $pe = 'coff-i386'
        }
        'ia32' {
            $name = 'x86'; $triple = 'i686-w64-mingw32'
            $march = 'i686'; $pe = 'coff-i386'
        }
        'arm64' {
            $name = 'arm64'; $triple = 'aarch64-w64-mingw32'
            $march = 'armv8-a'; $pe = 'coff-arm64'
        }
        'aarch64' {
            $name = 'arm64'; $triple = 'aarch64-w64-mingw32'
            $march = 'armv8-a'; $pe = 'coff-arm64'
        }
        default {
            throw "Unknown architecture '$Arch'. Use x86, x64 or arm64."
        }
    }

    [pscustomobject]@{
        Name     = $name
        Triple   = $triple
        March    = $march
        PeFormat = $pe
    }
}
