# Generates the icon set in assets/icons as PNGs.
#
# Windows 7 has no Segoe MDL2 Assets, so icons are shipped as files instead of
# glyphs. Two colour variants are generated because Direct2D cannot tint a
# bitmap cheaply: "-normal" (#858585) and "-active" (#FFFFFF).
#
#   .\tools\make-icons.ps1

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$root = Split-Path $PSScriptRoot -Parent
$out = Join-Path $root 'assets\icons'
New-Item -ItemType Directory -Force -Path $out | Out-Null

$colors = @{ normal = [System.Drawing.Color]::FromArgb(133, 133, 133);
             active = [System.Drawing.Color]::White }
$sizes = @(16, 32)

function New-Pen([System.Drawing.Color]$c, [single]$w) {
    $p = New-Object System.Drawing.Pen($c, $w)
    $p.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $p.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    $p.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    return $p
}

# Each icon draws inside a unit square, scaled to the target size.
$icons = @{
    'files' = {
        param($g, $s, $pen)
        $g.DrawRectangle($pen, $s * 0.22, $s * 0.16, $s * 0.40, $s * 0.50)
        $g.DrawRectangle($pen, $s * 0.40, $s * 0.34, $s * 0.40, $s * 0.50)
    }
    'search' = {
        param($g, $s, $pen)
        $g.DrawEllipse($pen, $s * 0.20, $s * 0.20, $s * 0.42, $s * 0.42)
        $g.DrawLine($pen, $s * 0.58, $s * 0.58, $s * 0.80, $s * 0.80)
    }
    'scm' = {
        param($g, $s, $pen)
        $g.DrawEllipse($pen, $s * 0.22, $s * 0.12, $s * 0.16, $s * 0.16)
        $g.DrawEllipse($pen, $s * 0.62, $s * 0.12, $s * 0.16, $s * 0.16)
        $g.DrawEllipse($pen, $s * 0.22, $s * 0.72, $s * 0.16, $s * 0.16)
        $g.DrawLine($pen, $s * 0.30, $s * 0.28, $s * 0.30, $s * 0.72)
        $g.DrawLine($pen, $s * 0.30, $s * 0.20, $s * 0.70, $s * 0.20)
    }
    'run' = {
        param($g, $s, $pen)
        $g.DrawLine($pen, [single]($s * 0.30), [single]($s * 0.20), [single]($s * 0.78), [single]($s * 0.50))
        $g.DrawLine($pen, [single]($s * 0.78), [single]($s * 0.50), [single]($s * 0.30), [single]($s * 0.80))
        $g.DrawLine($pen, [single]($s * 0.30), [single]($s * 0.80), [single]($s * 0.30), [single]($s * 0.20))
    }
    'settings' = {
        param($g, $s, $pen)
        $g.DrawEllipse($pen, $s * 0.30, $s * 0.30, $s * 0.40, $s * 0.40)
        for ($i = 0; $i -lt 6; $i++) {
            $a = [math]::PI * 2 * $i / 6
            $x1 = $s * 0.5 + [math]::Cos($a) * $s * 0.24
            $y1 = $s * 0.5 + [math]::Sin($a) * $s * 0.24
            $x2 = $s * 0.5 + [math]::Cos($a) * $s * 0.38
            $y2 = $s * 0.5 + [math]::Sin($a) * $s * 0.38
            $g.DrawLine($pen, [single]$x1, [single]$y1, [single]$x2, [single]$y2)
        }
    }
    'chevron-right' = {
        param($g, $s, $pen)
        $g.DrawLine($pen, [single]($s * 0.40), [single]($s * 0.28), [single]($s * 0.62), [single]($s * 0.50))
        $g.DrawLine($pen, [single]($s * 0.62), [single]($s * 0.50), [single]($s * 0.40), [single]($s * 0.72))
    }
    'chevron-down' = {
        param($g, $s, $pen)
        $g.DrawLine($pen, [single]($s * 0.28), [single]($s * 0.40), [single]($s * 0.50), [single]($s * 0.62))
        $g.DrawLine($pen, [single]($s * 0.50), [single]($s * 0.62), [single]($s * 0.72), [single]($s * 0.40))
    }
    'file' = {
        param($g, $s, $pen)
        $g.DrawRectangle($pen, $s * 0.28, $s * 0.16, $s * 0.44, $s * 0.68)
        $g.DrawLine($pen, $s * 0.40, $s * 0.36, $s * 0.60, $s * 0.36)
        $g.DrawLine($pen, $s * 0.40, $s * 0.50, $s * 0.60, $s * 0.50)
        $g.DrawLine($pen, $s * 0.40, $s * 0.64, $s * 0.54, $s * 0.64)
    }
    'folder' = {
        param($g, $s, $pen)
        $g.DrawLine($pen, [single]($s * 0.18), [single]($s * 0.30), [single]($s * 0.44), [single]($s * 0.30))
        $g.DrawLine($pen, [single]($s * 0.44), [single]($s * 0.30), [single]($s * 0.52), [single]($s * 0.40))
        $g.DrawLine($pen, [single]($s * 0.52), [single]($s * 0.40), [single]($s * 0.82), [single]($s * 0.40))
        $g.DrawLine($pen, [single]($s * 0.82), [single]($s * 0.40), [single]($s * 0.82), [single]($s * 0.74))
        $g.DrawLine($pen, [single]($s * 0.82), [single]($s * 0.74), [single]($s * 0.18), [single]($s * 0.74))
        $g.DrawLine($pen, [single]($s * 0.18), [single]($s * 0.74), [single]($s * 0.18), [single]($s * 0.30))
    }
    'close' = {
        param($g, $s, $pen)
        $g.DrawLine($pen, $s * 0.32, $s * 0.32, $s * 0.68, $s * 0.68)
        $g.DrawLine($pen, $s * 0.68, $s * 0.32, $s * 0.32, $s * 0.68)
    }
}

$count = 0
foreach ($size in $sizes) {
    foreach ($name in $icons.Keys) {
        foreach ($variant in $colors.Keys) {
            $bmp = New-Object System.Drawing.Bitmap($size, $size)
            $g = [System.Drawing.Graphics]::FromImage($bmp)
            $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
            $g.Clear([System.Drawing.Color]::Transparent)
            $pen = New-Pen $colors[$variant] ([single]($size / 11.0))
            & $icons[$name] $g ([single]$size) $pen
            $pen.Dispose()
            $g.Dispose()

            $file = Join-Path $out ("{0}-{1}-{2}.png" -f $name, $variant, $size)
            $bmp.Save($file, [System.Drawing.Imaging.ImageFormat]::Png)
            $bmp.Dispose()
            $count++
        }
    }
}

Write-Host "wrote $count icons to $out"

# ---------------------------------------------------------------- file types
#
# VS Code ships a colour icon per file type (the Seti theme). Shipping SVG would
# need an SVG rasteriser, so each type is drawn here as a tinted page with a
# short label — same idea, raster, no dependency.

$fileTypes = @(
    @{ name = 'cpp';  color = '#519ABA'; label = 'C+' },
    @{ name = 'h';    color = '#A074C4'; label = 'H'  },
    @{ name = 'c';    color = '#519ABA'; label = 'C'  },
    @{ name = 'cs';   color = '#519ABA'; label = 'C#' },
    @{ name = 'js';   color = '#CBCB41'; label = 'JS' },
    @{ name = 'ts';   color = '#519ABA'; label = 'TS' },
    @{ name = 'json'; color = '#CBCB41'; label = '{}' },
    @{ name = 'md';   color = '#519ABA'; label = 'M'  },
    @{ name = 'py';   color = '#519ABA'; label = 'PY' },
    @{ name = 'rs';   color = '#DEA584'; label = 'RS' },
    @{ name = 'go';   color = '#519ABA'; label = 'GO' },
    @{ name = 'html'; color = '#E37933'; label = '<>' },
    @{ name = 'css';  color = '#519ABA'; label = 'CS' },
    @{ name = 'ps1';  color = '#4B8BBE'; label = 'PS' },
    @{ name = 'txt';  color = '#9A9A9A'; label = 'T'  }
)

foreach ($size in $sizes) {
    foreach ($t in $fileTypes) {
        $bmp = New-Object System.Drawing.Bitmap($size, $size)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAlias
        $g.Clear([System.Drawing.Color]::Transparent)

        $base = [System.Drawing.ColorTranslator]::FromHtml($t.color)
        $brush = New-Object System.Drawing.SolidBrush($base)
        $radius = [single]($size * 0.18)
        $path = New-Object System.Drawing.Drawing2D.GraphicsPath
        $box = New-Object System.Drawing.RectangleF(1, 1, ($size - 2), ($size - 2))
        $d = $radius * 2
        $path.AddArc($box.X, $box.Y, $d, $d, 180, 90)
        $path.AddArc(($box.Right - $d), $box.Y, $d, $d, 270, 90)
        $path.AddArc(($box.Right - $d), ($box.Bottom - $d), $d, $d, 0, 90)
        $path.AddArc($box.X, ($box.Bottom - $d), $d, $d, 90, 90)
        $path.CloseFigure()
        $g.FillPath($brush, $path)
        $path.Dispose(); $brush.Dispose()

        $fontSize = [single]($size * 0.52)
        $font = New-Object System.Drawing.Font('Segoe UI', $fontSize, [System.Drawing.FontStyle]::Bold,
                                              [System.Drawing.GraphicsUnit]::Pixel)
        $white = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::White)
        $fmt = New-Object System.Drawing.StringFormat
        $fmt.Alignment = [System.Drawing.StringAlignment]::Center
        $fmt.LineAlignment = [System.Drawing.StringAlignment]::Center
        $rect = New-Object System.Drawing.RectangleF(0, 0, $size, $size)
        $g.DrawString($t.label, $font, $white, $rect, $fmt)
        $white.Dispose(); $font.Dispose(); $fmt.Dispose(); $g.Dispose()

        $file = Join-Path $out ("type-{0}-normal-{1}.png" -f $t.name, $size)
        $bmp.Save($file, [System.Drawing.Imaging.ImageFormat]::Png)
        $bmp.Dispose()
        $count++
    }
}

Write-Host "total files: $((Get-ChildItem $out).Count)"