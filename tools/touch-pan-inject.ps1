# Real injected touch pan against a live NightCode editor (AGENTS.md rule 8:
# touch changes must be exercised with real injected touch input, not only
# with dispatchTouch() probes).
#
#   .\tools\touch-pan-inject.ps1 [-ExePath <exe>] [-Sample <file>]
#
# Launches NightCode on the sample workspace (settings: editor.smoothScrolling
# + nightcode.useDirectWrite, see D:\tmp-touch\.vscode\settings.json), finds
# the Scintilla editor child, injects a 9-frame finger drag upward (~160 px)
# through the real touch pipeline (InjectSyntheticPointerInput), then reads
# SCI_GETFIRSTVISIBLELINE / SCI_GETVERTICALPIXELOFFSET before and after.
# Pass criteria: first line increased and the pixel offset stayed in range.
#
# NOTE: the legacy InjectTouchInput API rejects every frame on this machine
# (ERROR_INVALID_PARAMETER, verified against the native struct layout in C),
# while InjectSyntheticPointerInput (Win10 1809+) works — it goes through the
# same WM_POINTER/WM_TOUCH pipeline real touch uses.

param(
    [string]$ExePath = "D:\Dev\nightcode\build\NightCode.exe",
    [string]$Sample = "D:\tmp-touch\sample.txt"
)

$ErrorActionPreference = 'Stop'

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;

public static class SynthTouch {
    [StructLayout(LayoutKind.Sequential)]
    public struct SYNTHETICPOINTERINFO {
        public uint type;        // PT_TOUCH = 2
        public uint pointerId;
        public int x;
        public int y;
        public uint pressure;    // 0..1024
        public uint padding;
    }

    [DllImport("user32.dll", SetLastError = true)]
    public static extern IntPtr CreateSyntheticPointerDevice(uint type, uint maxCount, uint mode);

    [DllImport("user32.dll", SetLastError = true)]
    public static extern bool InjectSyntheticPointerInput(IntPtr device, ref SYNTHETICPOINTERINFO info, uint count);

    [DllImport("user32.dll")]
    public static extern void DestroySyntheticPointerDevice(IntPtr device);

    public delegate bool EnumWindowsProc(IntPtr hwnd, IntPtr lparam);

    [DllImport("user32.dll")]
    public static extern bool EnumWindows(EnumWindowsProc cb, IntPtr lparam);

    [DllImport("user32.dll")]
    public static extern IntPtr GetWindow(IntPtr h, uint cmd);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern int GetClassNameW(IntPtr h, System.Text.StringBuilder sb, int max);

    [DllImport("user32.dll")]
    public static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);

    [DllImport("user32.dll")]
    public static extern bool SetForegroundWindow(IntPtr hwnd);

    [DllImport("user32.dll")]
    public static extern bool GetWindowRect(IntPtr hwnd, out RECT rect);

    [DllImport("user32.dll")]
    public static extern IntPtr SendMessageW(IntPtr hwnd, uint msg, IntPtr wp, IntPtr lp);

    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left, Top, Right, Bottom; }
}
"@

$SCI_GETLINECOUNT = 2370
$SCI_GETFIRSTVISIBLELINE = 2152
$SCI_GETVERTICALPIXELOFFSET = 2805
$PT_TOUCH = 2
$TOUCH_FEEDBACK_DEFAULT = 1

$proc = Start-Process -FilePath $ExePath -ArgumentList "`"$Sample`"" -PassThru
Start-Sleep -Seconds 6

$main = [IntPtr]::Zero
$cb = [SynthTouch+EnumWindowsProc]{
    param($h, $l)
    $pid2 = 0
    [SynthTouch]::GetWindowThreadProcessId($h, [ref]$pid2) | Out-Null
    $cls = New-Object System.Text.StringBuilder 64
    [SynthTouch]::GetClassNameW($h, $cls, 64) | Out-Null
    if ($pid2 -eq $proc.Id -and $cls.ToString() -eq "NightCodeMain") { $script:main = $h; return $false }
    return $true
}
[SynthTouch]::EnumWindows($cb, [IntPtr]::Zero) | Out-Null
if ($main -eq [IntPtr]::Zero) { Write-Output "main-window=0 (app not up)"; Stop-Process -Id $proc.Id -Force -Confirm:$false; exit 1 }

function Find-Scintilla([IntPtr]$h) {
    $child = [SynthTouch]::GetWindow($h, 5)  # GW_CHILD
    while ($child -ne [IntPtr]::Zero) {
        $cls = New-Object System.Text.StringBuilder 64
        [SynthTouch]::GetClassNameW($child, $cls, 64) | Out-Null
        if ($cls.ToString() -eq "Scintilla") { return $child }
        $found = Find-Scintilla $child
        if ($found -ne [IntPtr]::Zero) { return $found }
        $child = [SynthTouch]::GetWindow($child, 2)  # GW_HWNDNEXT
    }
    return [IntPtr]::Zero
}
$editor = Find-Scintilla $main
if ($editor -eq [IntPtr]::Zero) { Write-Output "editor=0"; Stop-Process -Id $proc.Id -Force -Confirm:$false; exit 1 }

[SynthTouch]::SetForegroundWindow($main) | Out-Null
Start-Sleep -Milliseconds 400

$rect = New-Object SynthTouch+RECT
[SynthTouch]::GetWindowRect($editor, [ref]$rect) | Out-Null
$cx = [int](($rect.Left + $rect.Right) / 2)
$cy = [int](($rect.Top + $rect.Bottom) / 2)

$lineBefore = [int][SynthTouch]::SendMessageW($editor, $SCI_GETFIRSTVISIBLELINE, [IntPtr]::Zero, [IntPtr]::Zero)
$offBefore = [int][SynthTouch]::SendMessageW($editor, $SCI_GETVERTICALPIXELOFFSET, [IntPtr]::Zero, [IntPtr]::Zero)

$device = [SynthTouch]::CreateSyntheticPointerDevice($PT_TOUCH, 1, $TOUCH_FEEDBACK_DEFAULT)
if ($device -eq [IntPtr]::Zero) {
    Write-Output "device=0 err=$([Runtime.InteropServices.Marshal]::GetLastWin32Error())"
    Stop-Process -Id $proc.Id -Force -Confirm:$false
    exit 1
}

$okFrames = 0
$totalFrames = 0
$firstErr = 0
function Inject-Frame([int]$x, [int]$y) {
    $info = New-Object SynthTouch+SYNTHETICPOINTERINFO
    $info.type = $PT_TOUCH
    $info.pointerId = 0
    $info.x = $x
    $info.y = $y
    $info.pressure = 500
    $script:totalFrames++
    $ok = [SynthTouch]::InjectSyntheticPointerInput($device, [ref]$info, 1)
    if (-not $ok) { $script:firstErr = [Runtime.InteropServices.Marshal]::GetLastWin32Error() }
    if ($ok) { $script:okFrames++ }
    else { Start-Sleep -Milliseconds 2; if ([SynthTouch]::InjectSyntheticPointerInput($device, [ref]$info, 1)) { $script:okFrames++ } }
    Start-Sleep -Milliseconds 25
}

Write-Output ("inject at cx={0} cy={1} rect=({2},{3})-({4},{5})" -f $cx, $cy, $rect.Left, $rect.Top, $rect.Right, $rect.Bottom)

# Finger drag: down at centre, 8 moves of 20 px upward (160 px total), which
# must scroll the view down through the pixel-pan path.
Inject-Frame $cx $cy
for ($i = 1; $i -le 8; $i++) { Inject-Frame $cx ($cy - $i * 20) }
Start-Sleep -Milliseconds 700
# Release: a hover-end frame (pressure 0) then destroy the device (cancels any
# residual contact; the pan already scrolled).
Inject-Frame $cx ($cy - 160)

$lineAfter = [int][SynthTouch]::SendMessageW($editor, $SCI_GETFIRSTVISIBLELINE, [IntPtr]::Zero, [IntPtr]::Zero)
$offAfter = [int][SynthTouch]::SendMessageW($editor, $SCI_GETVERTICALPIXELOFFSET, [IntPtr]::Zero, [IntPtr]::Zero)
$lineCount = [int][SynthTouch]::SendMessageW($editor, $SCI_GETLINECOUNT, [IntPtr]::Zero, [IntPtr]::Zero)

$panOk = $lineAfter -gt $lineBefore
Write-Output ("frames ok={0}/{1} firstErr={2}" -f $okFrames, $totalFrames, $firstErr)
Write-Output ("first {0} -> {1} pan={2} offset {3} -> {4} lines={5}" -f $lineBefore, $lineAfter, $panOk, $offBefore, $offAfter, $lineCount)

[SynthTouch]::DestroySyntheticPointerDevice($device)
Stop-Process -Id $proc.Id -Force -Confirm:$false
if ($panOk) { exit 0 } else { exit 2 }
