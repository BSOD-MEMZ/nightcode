param(
    [string]$OutFile = 'D:\Dev\nightcode\build\shot.png',
    [string]$AppArgs = '--settings-ui-check --settings-ui-hold',
    [int]$WaitSeconds = 5
)

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public class Win32Shot {
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr h);
}
'@

Get-Process NightCode -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 400

$p = Start-Process -FilePath 'D:\Dev\nightcode\build\NightCode.exe' -ArgumentList $AppArgs -PassThru
Start-Sleep -Seconds $WaitSeconds

# A screen capture takes whatever is on top, so the target must be foreground.
$p.Refresh()
if (-not $p.HasExited) {
    [Win32Shot]::ShowWindow($p.MainWindowHandle, 3) | Out-Null   # SW_MAXIMIZE
    [Win32Shot]::BringWindowToTop($p.MainWindowHandle) | Out-Null
    [Win32Shot]::SetForegroundWindow($p.MainWindowHandle) | Out-Null
    Start-Sleep -Milliseconds 1200
    $fg = [Win32Shot]::GetForegroundWindow()
    Write-Host ("foreground_match={0}" -f ($fg -eq $p.MainWindowHandle))
}

$b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$bmp = New-Object System.Drawing.Bitmap($b.Width, $b.Height)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
$bmp.Save($OutFile, [System.Drawing.Imaging.ImageFormat]::Png)
$g.Dispose(); $bmp.Dispose()

if (-not $p.HasExited) { $p.Kill() }
Write-Host "wrote $OutFile"
