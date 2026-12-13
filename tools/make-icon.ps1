# Generates src/icon.ico (multi-size, crisp) and src/icon_preview.png.
# The artwork is drawn as vector shapes at high supersampling, then downsampled.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1
#   powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1 -Variant A
#   powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1 -Sheet
param(
    [ValidateSet('A', 'B', 'C')][string]$Variant = 'B',
    [string]$Out = (Join-Path $PSScriptRoot '..\src\icon.ico'),
    [string]$Preview = (Join-Path $PSScriptRoot '..\src\icon_preview.png'),
    [string]$SheetPath = (Join-Path $env:TEMP 'easycapture-icon-candidates.png'),
    [switch]$Sheet
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

function C([int]$a, [string]$hex) {
    $c = [System.Drawing.ColorTranslator]::FromHtml($hex)
    return [System.Drawing.Color]::FromArgb($a, $c.R, $c.G, $c.B)
}

function New-RoundPath([single]$x, [single]$y, [single]$w, [single]$h, [single]$r) {
    $p = [System.Drawing.Drawing2D.GraphicsPath]::new()
    $d = [single]([math]::Min($r * 2, [math]::Min($w, $h)))
    if ($d -le 0) {
        $p.AddRectangle([System.Drawing.RectangleF]::new($x, $y, $w, $h))
        return $p
    }
    $p.AddArc($x, $y, $d, $d, 180, 90)
    $p.AddArc(($x + $w - $d), $y, $d, $d, 270, 90)
    $p.AddArc(($x + $w - $d), ($y + $h - $d), $d, $d, 0, 90)
    $p.AddArc($x, ($y + $h - $d), $d, $d, 90, 90)
    $p.CloseFigure()
    return $p
}

function New-VGradient([System.Drawing.RectangleF]$rect, [System.Drawing.Color[]]$colors,
                       [single[]]$positions, [single]$angle) {
    $b = [System.Drawing.Drawing2D.LinearGradientBrush]::new($rect, $colors[0],
                                                             $colors[$colors.Length - 1], $angle)
    $blend = [System.Drawing.Drawing2D.ColorBlend]::new($colors.Length)
    $blend.Colors = $colors
    $blend.Positions = $positions
    $b.InterpolationColors = $blend
    return $b
}

function Render-Icon([int]$Size, [string]$V) {
    $ss = if ($Size -le 32) { 20 } elseif ($Size -le 64) { 12 } else { 8 }
    $S = [single]($Size * $ss)

    $big = [System.Drawing.Bitmap]::new([int]$S, [int]$S,
                                        [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($big)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
    $g.CompositingMode = [System.Drawing.Drawing2D.CompositingMode]::SourceOver
    $g.Clear([System.Drawing.Color]::Transparent)
    $g.ScaleTransform($S, $S)

    # --- background squircle -------------------------------------------------
    $pad = [single]0.03
    $bg = New-RoundPath $pad $pad (1 - 2 * $pad) (1 - 2 * $pad) ([single]0.225)
    $c1 = C 255 '#5A96FF'
    $c2 = C 255 '#3E6BFF'
    $c3 = C 255 '#6A3BFF'
    $c4 = C 255 '#8E3BFF'
    $grad = New-VGradient ([System.Drawing.RectangleF]::new(0, 0, 1, 1)) @($c1, $c2, $c3, $c4) `
        @([single]0, [single]0.42, [single]0.78, [single]1) ([single]125)
    $g.FillPath($grad, $bg)

    # Subtle depth: light at the top, shade at the bottom. Skipped for tiny
    # sizes where it would only muddy the pixels.
    if ($Size -ge 32) {
        $g.SetClip($bg)
        $gloss = New-VGradient ([System.Drawing.RectangleF]::new(0, 0, 1, 1)) `
            @((C 46 '#FFFFFF'), (C 8 '#FFFFFF'), (C 0 '#FFFFFF')) @([single]0, [single]0.55, [single]1) ([single]90)
        $g.FillRectangle($gloss, 0, 0, 1, 1)
        $shade = New-VGradient ([System.Drawing.RectangleF]::new(0, 0, 1, 1)) `
            @((C 0 '#000000'), (C 0 '#000000'), (C 40 '#000000')) @([single]0, [single]0.62, [single]1) ([single]90)
        $g.FillRectangle($shade, 0, 0, 1, 1)
        $g.ResetClip()

        $rim = New-RoundPath ($pad + 0.007) ($pad + 0.007) (1 - 2 * $pad - 0.014) `
            (1 - 2 * $pad - 0.014) ([single]0.22)
        $rimPen = [System.Drawing.Pen]::new((C 60 '#FFFFFF'), [single]0.008)
        $g.DrawPath($rimPen, $rim)
        $rimPen.Dispose(); $rim.Dispose()
        $gloss.Dispose(); $shade.Dispose()
    }

    $ink = C 255 '#FFFFFF'
    $red = C 255 '#FF3B4E'

    switch ($V) {
        'A' {
            # Play + record badge
            $tri = [System.Drawing.Drawing2D.GraphicsPath]::new()
            $tri.AddPolygon(@(
                [System.Drawing.PointF]::new([single]0.385, [single]0.325),
                [System.Drawing.PointF]::new([single]0.385, [single]0.675),
                [System.Drawing.PointF]::new([single]0.685, [single]0.500)
            ))
            $triPen = [System.Drawing.Pen]::new($ink, [single]0.070)
            $triPen.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
            $g.FillPath([System.Drawing.SolidBrush]::new($ink), $tri)
            $g.DrawPath($triPen, $tri)

            $bx = [single]0.728; $by = [single]0.294; $br = [single]0.108
            if ($Size -ge 24) {
                $ring = [System.Drawing.SolidBrush]::new((C 235 '#FFFFFF'))
                $g.FillEllipse($ring, ($bx - $br - [single]0.026), ($by - $br - [single]0.026),
                               (($br + [single]0.026) * 2), (($br + [single]0.026) * 2))
                $ring.Dispose()
            }
            $dotPath = [System.Drawing.Drawing2D.GraphicsPath]::new()
            $dotPath.AddEllipse(($bx - $br), ($by - $br), ($br * 2), ($br * 2))
            $dot = [System.Drawing.Drawing2D.PathGradientBrush]::new($dotPath)
            $dot.CenterColor = C 255 '#FF7D88'
            $dot.SurroundColors = @($red)
            $dot.CenterPoint = [System.Drawing.PointF]::new([single]($bx - 0.03), [single]($by - 0.035))
            $g.FillPath($dot, $dotPath)
            $dot.Dispose(); $dotPath.Dispose()
            $triPen.Dispose(); $tri.Dispose()
        }
        'B' {
            # Screen outline + record dot
            $screen = New-RoundPath ([single]0.225) ([single]0.255) ([single]0.550) ([single]0.405) ([single]0.080)
            $frame = [System.Drawing.Pen]::new($ink, [single]0.055)
            $frame.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
            $g.DrawPath($frame, $screen)

            # Small monitor stand, only where it can still read at native size.
            if ($Size -ge 48) {
                $stand = [System.Drawing.Pen]::new($ink, [single]0.045)
                $stand.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
                $stand.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
                $g.DrawLine($stand, [single]0.500, [single]0.660, [single]0.500, [single]0.738)
                $g.DrawLine($stand, [single]0.405, [single]0.748, [single]0.595, [single]0.748)
                $stand.Dispose()
            }

            $cx = [single]0.500; $cy = [single]0.458; $r = [single]0.098
            $dotPath = [System.Drawing.Drawing2D.GraphicsPath]::new()
            $dotPath.AddEllipse(($cx - $r), ($cy - $r), ($r * 2), ($r * 2))
            $dot = [System.Drawing.Drawing2D.PathGradientBrush]::new($dotPath)
            $dot.CenterColor = C 255 '#FF7D88'
            $dot.SurroundColors = @($red)
            $dot.CenterPoint = [System.Drawing.PointF]::new([single]($cx - 0.03), [single]($cy - 0.035))
            $g.FillPath($dot, $dotPath)
            $dot.Dispose(); $dotPath.Dispose()
            $frame.Dispose(); $screen.Dispose()
        }
        'C' {
            # Record ring
            $pen = [System.Drawing.Pen]::new($ink, [single]0.070)
            $g.DrawEllipse($pen, [single]0.245, [single]0.245, [single]0.510, [single]0.510)
            $pen.Dispose()
            $cx = [single]0.500; $cy = [single]0.500; $r = [single]0.150
            $dotPath = [System.Drawing.Drawing2D.GraphicsPath]::new()
            $dotPath.AddEllipse(($cx - $r), ($cy - $r), ($r * 2), ($r * 2))
            $dot = [System.Drawing.Drawing2D.PathGradientBrush]::new($dotPath)
            $dot.CenterColor = C 255 '#FF7D88'
            $dot.SurroundColors = @($red)
            $dot.CenterPoint = [System.Drawing.PointF]::new([single]($cx - 0.04), [single]($cy - 0.05))
            $g.FillPath($dot, $dotPath)
            $dot.Dispose(); $dotPath.Dispose()
        }
    }

    # --- downsample ----------------------------------------------------------
    $out = [System.Drawing.Bitmap]::new($Size, $Size,
                                        [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g2 = [System.Drawing.Graphics]::FromImage($out)
    $g2.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g2.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g2.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
    $g2.DrawImage($big, 0, 0, $Size, $Size)

    $g2.Dispose()
    $g.Dispose()
    $big.Dispose()
    $grad.Dispose()
    $bg.Dispose()
    return $out
}

function Get-IconBmpBytes([System.Drawing.Bitmap]$Bmp) {
    $size = $Bmp.Width
    $rect = [System.Drawing.Rectangle]::new(0, 0, $size, $size)
    $data = $Bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly,
                          [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $stride = $data.Stride
    $buf = New-Object byte[] ($stride * $size)
    [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $buf, 0, $buf.Length)
    $Bmp.UnlockBits($data)

    $ms = [System.IO.MemoryStream]::new()
    $bw = [System.IO.BinaryWriter]::new($ms)
    $maskStride = [int]([math]::Floor(($size + 31) / 32) * 4)
    $bw.Write([uint32]40)
    $bw.Write([int32]$size)
    $bw.Write([int32]($size * 2))
    $bw.Write([uint16]1)
    $bw.Write([uint16]32)
    $bw.Write([uint32]0)
    $bw.Write([uint32]($size * $size * 4 + $maskStride * $size))
    $bw.Write([int32]0); $bw.Write([int32]0); $bw.Write([uint32]0); $bw.Write([uint32]0)
    for ($y = $size - 1; $y -ge 0; $y--) {
        $bw.Write($buf, $y * $stride, $size * 4)
    }
    $zeros = New-Object byte[] ($maskStride * $size)
    $bw.Write($zeros, 0, $zeros.Length)
    $bw.Flush()
    $bytes = $ms.ToArray()
    $bw.Dispose(); $ms.Dispose()
    return $bytes
}

function Save-Icon([string]$Path, [string]$V) {
    $sizes = @(16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
    $entries = @()
    foreach ($s in $sizes) {
        $bmp = Render-Icon $s $V
        if ($s -ge 256) {
            $ms = [System.IO.MemoryStream]::new()
            $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
            $bytes = $ms.ToArray()
            $ms.Dispose()
        } else {
            $bytes = Get-IconBmpBytes $bmp
        }
        $entries += [pscustomobject]@{ Size = $s; Bytes = $bytes }
        $bmp.Dispose()
    }

    $ms = [System.IO.MemoryStream]::new()
    $bw = [System.IO.BinaryWriter]::new($ms)
    $bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$entries.Count)
    $offset = 6 + 16 * $entries.Count
    foreach ($e in $entries) {
        $dim = if ($e.Size -ge 256) { 0 } else { $e.Size }
        $bw.Write([byte]$dim); $bw.Write([byte]$dim)
        $bw.Write([byte]0); $bw.Write([byte]0)
        $bw.Write([uint16]1); $bw.Write([uint16]32)
        $bw.Write([uint32]$e.Bytes.Length)
        $bw.Write([uint32]$offset)
        $offset += $e.Bytes.Length
    }
    foreach ($e in $entries) { $bw.Write($e.Bytes, 0, $e.Bytes.Length) }
    $bw.Flush()
    $dir = (Resolve-Path -LiteralPath (Split-Path -Parent $Path)).Path
    [System.IO.File]::WriteAllBytes((Join-Path $dir (Split-Path -Leaf $Path)), $ms.ToArray())
    $bw.Dispose(); $ms.Dispose()
    Write-Host ("Wrote {0} ({1} bytes, {2} sizes)" -f $Path, (Get-Item $Path).Length, $entries.Count)
}

function Draw-Sheet([string]$Path) {
    $variants = @('A', 'B', 'C')
    $labels = @{ A = 'A - Play + record badge'; B = 'B - Screen + dot'; C = 'C - Record ring' }
    $colW = 320
    $sheetW = 40 + $colW * $variants.Count
    $sheetH = 760
    $bmp = [System.Drawing.Bitmap]::new($sheetW, $sheetH,
                                        [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $g.InterpolationMode = 'HighQualityBicubic'
    $g.PixelOffsetMode = 'HighQuality'
    $g.Clear([System.Drawing.ColorTranslator]::FromHtml('#F3F3F3'))
    $font = [System.Drawing.Font]::new('Segoe UI', 11)
    $small = [System.Drawing.Font]::new('Segoe UI', 8)
    $darkBrush = [System.Drawing.SolidBrush]::new([System.Drawing.ColorTranslator]::FromHtml('#202020'))
    $lightBrush = [System.Drawing.SolidBrush]::new([System.Drawing.ColorTranslator]::FromHtml('#ECECEC'))
    $darkPanel = [System.Drawing.SolidBrush]::new([System.Drawing.ColorTranslator]::FromHtml('#1B1B1B'))
    $g.FillRectangle($darkPanel, 0, 380, $sheetW, 380)
    $darkPanel.Dispose()

    for ($i = 0; $i -lt $variants.Count; $i++) {
        $v = $variants[$i]
        $cx = 40 + $colW * $i + $colW / 2
        $g.DrawString($labels[$v], $font, $darkBrush, (40 + $colW * $i + 8), 10)
        $g.DrawString($labels[$v], $font, $lightBrush, (40 + $colW * $i + 8), 390)

        $big = Render-Icon 192 $v
        $g.DrawImage($big, [int]($cx - 96), 44, 192, 192)
        $g.DrawImage($big, [int]($cx - 96), 424, 192, 192)
        $big.Dispose()

        $x = 40 + $colW * $i + 8
        foreach ($s in @(64, 48, 32, 24, 16)) {
            $b = Render-Icon $s $v
            $g.DrawImage($b, $x, 250, $s, $s)
            $x += $s + 12
            $b.Dispose()
        }

        $b16 = Render-Icon 16 $v
        $g.InterpolationMode = 'NearestNeighbor'
        $g.DrawImage($b16, (40 + $colW * $i + 8), 590, 128, 128)
        $b16.Dispose()
        $b32 = Render-Icon 32 $v
        $g.DrawImage($b32, (40 + $colW * $i + 150), 558, 192, 192)
        $b32.Dispose()
        $g.DrawString('16px x8', $small, $lightBrush, (40 + $colW * $i + 8), 722)
        $g.DrawString('32px x6', $small, $lightBrush, (40 + $colW * $i + 150), 722)
        $g.InterpolationMode = 'HighQualityBicubic'
    }
    $bmp.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose()
    Write-Host "Wrote $Path"
}

if ($Sheet) {
    Draw-Sheet $SheetPath
    return
}

$previewBmp = Render-Icon 512 $Variant
$previewBmp.Save($Preview, [System.Drawing.Imaging.ImageFormat]::Png)
$previewBmp.Dispose()
Write-Host "Wrote $Preview"
Save-Icon $Out $Variant
