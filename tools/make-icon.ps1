# Generates src/icon.ico (multi-size), src/icon_preview.png and docs/icon.png.
#
# The artwork is the EasyCapture "recorder ghost": a violet app tile with a
# white, black-outlined mascot face. Everything is drawn as vector shapes at
# high supersampling and then downsampled, so every ICO entry is a native
# render rather than a rescaled bitmap. The BMP entries ship a real AND mask
# (built from the alpha channel) so legacy renderers never show a black box
# around the rounded tile.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1
#   powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1 -Sheet
param(
    [string]$Out = (Join-Path $PSScriptRoot '..\src\icon.ico'),
    [string]$Preview = (Join-Path $PSScriptRoot '..\src\icon_preview.png'),
    [string]$DocsIcon = (Join-Path $PSScriptRoot '..\docs\icon.png'),
    [string]$SheetPath = (Join-Path $env:TEMP 'easycapture-icon-sheet.png'),
    [int]$PreviewSize = 1024,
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

# Mascot silhouette on a 1x1 canvas: rounded body, two pointed ears, a soft
# notch between them. Filled white, outlined in near-black ink.
function New-HeadPath {
    $p = [System.Drawing.Drawing2D.GraphicsPath]::new()
    $p.StartFigure()
    # left ear tip -> notch between the ears -> right ear tip
    $p.AddBezier([single]0.286, [single]0.132, [single]0.354, [single]0.240,
                 [single]0.410, [single]0.302, [single]0.472, [single]0.312)
    $p.AddBezier([single]0.472, [single]0.312, [single]0.556, [single]0.286,
                 [single]0.648, [single]0.174, [single]0.738, [single]0.176)
    # right ear outer edge -> right cheek
    $p.AddBezier([single]0.738, [single]0.176, [single]0.790, [single]0.276,
                 [single]0.836, [single]0.388, [single]0.828, [single]0.502)
    # right side -> lower right corner
    $p.AddBezier([single]0.828, [single]0.502, [single]0.820, [single]0.618,
                 [single]0.808, [single]0.690, [single]0.760, [single]0.734)
    # chin
    $p.AddBezier([single]0.760, [single]0.734, [single]0.676, [single]0.792,
                 [single]0.520, [single]0.800, [single]0.396, [single]0.780)
    # lower left -> left cheek
    $p.AddBezier([single]0.396, [single]0.780, [single]0.296, [single]0.764,
                 [single]0.228, [single]0.698, [single]0.222, [single]0.588)
    # left side up to the left ear tip
    $p.AddBezier([single]0.222, [single]0.588, [single]0.214, [single]0.466,
                 [single]0.238, [single]0.296, [single]0.286, [single]0.132)
    $p.CloseFigure()
    return $p
}

function Add-SoftShadow([System.Drawing.Graphics]$g, [System.Drawing.Drawing2D.GraphicsPath]$path,
                        [single]$dx, [single]$dy, [System.Drawing.Color]$color) {
    # A wide, very translucent stroke stack fakes a blur: after downsampling it
    # reads as a soft drop shadow without needing an actual blur pass.
    $state = $g.Save()
    $g.TranslateTransform($dx, $dy)
    $fill = [System.Drawing.SolidBrush]::new($color)
    $g.FillPath($fill, $path)
    $fill.Dispose()
    for ($i = 5; $i -ge 1; $i--) {
        $pen = [System.Drawing.Pen]::new([System.Drawing.Color]::FromArgb(5, $color.R, $color.G, $color.B),
                                         [single](0.014 * $i))
        $pen.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
        $g.DrawPath($pen, $path)
        $pen.Dispose()
    }
    $g.Restore($state)
}

function Render-Icon([int]$Size) {
    # Small sizes get more supersampling: their geometry is pushed around by a
    # pixel or two, so extra headroom keeps the ears and eyes even.
    $ss = if ($Size -le 24) { 24 } elseif ($Size -le 48) { 16 } elseif ($Size -le 96) { 12 } else { 8 }
    $S = [single]($Size * $ss)
    $rich = $Size -ge 48
    $detail = $Size -ge 24

    $big = [System.Drawing.Bitmap]::new([int]$S, [int]$S,
                                        [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($big)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
    $g.CompositingMode = [System.Drawing.Drawing2D.CompositingMode]::SourceOver
    $g.Clear([System.Drawing.Color]::Transparent)
    $g.ScaleTransform($S, $S)

    # --- tile ---------------------------------------------------------------
    $pad = [single]0.035
    $bg = New-RoundPath $pad $pad (1 - 2 * $pad) (1 - 2 * $pad) ([single]0.226)
    $tile = New-VGradient ([System.Drawing.RectangleF]::new(0, 0, 1, 1)) `
        @((C 255 '#C08DFF'), (C 255 '#A665F8'), (C 255 '#8B46EC'), (C 255 '#6B27D9')) `
        @([single]0, [single]0.38, [single]0.74, [single]1) ([single]128)
    $g.FillPath($tile, $bg)

    if ($rich) {
        $g.SetClip($bg)

        # Soft violet light pooling behind the mascot.
        $glowPath = [System.Drawing.Drawing2D.GraphicsPath]::new()
        $glowPath.AddEllipse([single]-0.16, [single]-0.22, [single]1.32, [single]1.32)
        $glow = [System.Drawing.Drawing2D.PathGradientBrush]::new($glowPath)
        $glow.CenterColor = C 38 '#FFFFFF'
        $glow.SurroundColors = @((C 0 '#FFFFFF'))
        $glow.CenterPoint = [System.Drawing.PointF]::new([single]0.44, [single]0.36)
        $g.FillPath($glow, $glowPath)

        # Soft light leak across the top-right corner, as in the reference.
        $g.TranslateTransform([single]0.78, [single]0.10)
        $g.RotateTransform(-30)
        $streakPath = [System.Drawing.Drawing2D.GraphicsPath]::new()
        $streakPath.AddEllipse([single]-0.46, [single]-0.15, [single]0.92, [single]0.30)
        $streakBrush = [System.Drawing.Drawing2D.PathGradientBrush]::new($streakPath)
        $streakBrush.CenterColor = C 40 '#FFFFFF'
        $streakBrush.SurroundColors = @((C 0 '#FFFFFF'))
        $streakBrush.CenterPoint = [System.Drawing.PointF]::new([single]0, [single]0)
        $g.FillPath($streakBrush, $streakPath)
        $g.ResetTransform()
        $g.ScaleTransform($S, $S)

        # Top gloss + bottom shade for a little depth.
        $gloss = New-VGradient ([System.Drawing.RectangleF]::new(0, 0, 1, 1)) `
            @((C 44 '#FFFFFF'), (C 10 '#FFFFFF'), (C 0 '#FFFFFF'), (C 0 '#FFFFFF')) `
            @([single]0, [single]0.34, [single]0.62, [single]1) ([single]90)
        $g.FillRectangle($gloss, 0, 0, 1, 1)
        $shade = New-VGradient ([System.Drawing.RectangleF]::new(0, 0, 1, 1)) `
            @((C 0 '#3B0A6B'), (C 0 '#3B0A6B'), (C 44 '#3B0A6B')) @([single]0, [single]0.56, [single]1) ([single]90)
        $g.FillRectangle($shade, 0, 0, 1, 1)
        $g.ResetClip()

        $rim = New-RoundPath ($pad + 0.008) ($pad + 0.008) (1 - 2 * $pad - 0.016) `
            (1 - 2 * $pad - 0.016) ([single]0.220)
        $rimPen = [System.Drawing.Pen]::new((C 86 '#F6ECFF'), [single]0.008)
        $g.DrawPath($rimPen, $rim)
        $rimPen.Dispose(); $rim.Dispose()
        $gloss.Dispose(); $shade.Dispose(); $glow.Dispose(); $glowPath.Dispose(); $streakBrush.Dispose()
    }

    # --- mascot -------------------------------------------------------------
    $head = New-HeadPath
    $ink = C 255 '#0C0A0F'
    $mascot = $g.Save()
    $g.TranslateTransform([single]0.514, [single]0.470)
    $g.ScaleTransform([single]1.055, [single]1.055)
    $g.TranslateTransform([single]-0.514, [single]-0.470)

    if ($rich) {
        Add-SoftShadow $g $head ([single]0.006) ([single]0.020) (C 58 '#2A0B4A')
    }

    $face = New-VGradient ([System.Drawing.RectangleF]::new(0, 0, 1, 1)) `
        @((C 255 '#FFFFFF'), (C 255 '#FAF8FF'), (C 255 '#DED9F1')) `
        @([single]0, [single]0.58, [single]1) ([single]118)
    $g.FillPath($face, $head)

    if ($rich) {
        # Gentle inner shading along the lower-right of the face.
        $g.SetClip($head)
        $faceShade = New-VGradient ([System.Drawing.RectangleF]::new(0, 0, 1, 1)) `
            @((C 0 '#5B4A86'), (C 0 '#5B4A86'), (C 26 '#5B4A86')) @([single]0, [single]0.62, [single]1) ([single]90)
        $g.FillRectangle($faceShade, 0, 0, 1, 1)
        $g.ResetClip()
        $faceShade.Dispose()
    }

    $strokeW = [single][math]::Max(0.050, 1.58 / $Size)
    $outline = [System.Drawing.Pen]::new($ink, $strokeW)
    $outline.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $g.DrawPath($outline, $head)
    $outline.Dispose()

    # Eyes: two tall ovals that lean slightly apart.
    $eyeW = [single]0.132
    $eyeH = [single]0.208
    $eyeTilt = [single]10
    if (-not $detail) { $eyeW = [single]0.148; $eyeH = [single]0.222 }
    $eyeBrush = [System.Drawing.SolidBrush]::new($ink)
    foreach ($eye in @(
            @{ x = [single]0.366; y = [single]0.474; a = -$eyeTilt },
            @{ x = [single]0.630; y = [single]0.474; a = $eyeTilt })) {
        $eyeState = $g.Save()
        $g.TranslateTransform($eye.x, $eye.y)
        $g.RotateTransform($eye.a)
        $g.FillEllipse($eyeBrush, [single](-$eyeW / 2), [single](-$eyeH / 2), $eyeW, $eyeH)
        $g.Restore($eyeState)
    }
    $eyeBrush.Dispose()

    # Mouth: a compact zigzag under the left eye.
    if ($detail) {
        $mouth = [System.Drawing.Drawing2D.GraphicsPath]::new()
        $mouth.AddLines(@(
            [System.Drawing.PointF]::new([single]0.404, [single]0.634),
            [System.Drawing.PointF]::new([single]0.440, [single]0.678),
            [System.Drawing.PointF]::new([single]0.476, [single]0.634),
            [System.Drawing.PointF]::new([single]0.512, [single]0.678)
        ))
        $mouthPen = [System.Drawing.Pen]::new($ink, [single][math]::Max(0.040, 1.35 / $Size))
        $mouthPen.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
        $mouthPen.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
        $mouthPen.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
        $g.DrawPath($mouthPen, $mouth)
        $mouthPen.Dispose(); $mouth.Dispose()
    }
    $g.Restore($mascot)
    $head.Dispose()

    # --- downsample ----------------------------------------------------------
    $out = [System.Drawing.Bitmap]::new($Size, $Size,
                                        [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g2 = [System.Drawing.Graphics]::FromImage($out)
    $g2.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g2.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g2.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
    $g2.CompositingMode = [System.Drawing.Drawing2D.CompositingMode]::SourceCopy
    $g2.DrawImage($big, 0, 0, $Size, $Size)

    $g2.Dispose()
    $g.Dispose()
    $big.Dispose()
    $face.Dispose(); $tile.Dispose(); $bg.Dispose()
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

    # AND mask: 1 bit per pixel, set where the pixel is (mostly) transparent.
    # Without this, legacy icon renderers paint the transparent corners black.
    $maskStride = [int]([math]::Floor(($size + 31) / 32) * 4)
    $mask = New-Object byte[] ($maskStride * $size)
    $alphaThreshold = 32
    for ($y = 0; $y -lt $size; $y++) {
        $src = $y * $stride
        $dst = ($size - 1 - $y) * $maskStride
        for ($x = 0; $x -lt $size; $x++) {
            if ($buf[$src + $x * 4 + 3] -lt $alphaThreshold) {
                $mask[$dst + [int][math]::Floor($x / 8)] = $mask[$dst + [int][math]::Floor($x / 8)] -bor
                                                          (0x80 -shr ($x % 8))
            }
        }
    }

    $ms = [System.IO.MemoryStream]::new()
    $bw = [System.IO.BinaryWriter]::new($ms)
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
    $bw.Write($mask, 0, $mask.Length)
    $bw.Flush()
    $bytes = $ms.ToArray()
    $bw.Dispose(); $ms.Dispose()
    return $bytes
}

function Save-Icon([string]$Path) {
    $sizes = @(16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
    $entries = @()
    foreach ($s in $sizes) {
        $bmp = Render-Icon $s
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

function New-CheckerBrush([int]$cell, [System.Drawing.Color]$a, [System.Drawing.Color]$b) {
    $tile = [System.Drawing.Bitmap]::new($cell * 2, $cell * 2)
    $tg = [System.Drawing.Graphics]::FromImage($tile)
    $ba = [System.Drawing.SolidBrush]::new($a)
    $bb = [System.Drawing.SolidBrush]::new($b)
    $tg.FillRectangle($ba, 0, 0, $cell * 2, $cell * 2)
    $tg.FillRectangle($bb, $cell, 0, $cell, $cell)
    $tg.FillRectangle($bb, 0, $cell, $cell, $cell)
    $tg.Dispose(); $ba.Dispose(); $bb.Dispose()
    return [System.Drawing.TextureBrush]::new($tile)
}

function Draw-Sheet([string]$Path) {
    $colW = 300
    $sheetW = 60 + $colW * 3
    $sheetH = 900
    $bmp = [System.Drawing.Bitmap]::new($sheetW, $sheetH,
                                        [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $g.InterpolationMode = 'HighQualityBicubic'
    $g.PixelOffsetMode = 'HighQuality'
    $g.Clear([System.Drawing.ColorTranslator]::FromHtml('#F3F3F3'))
    $g.FillRectangle([System.Drawing.SolidBrush]::new([System.Drawing.ColorTranslator]::FromHtml('#191919')),
                     0, 300, $sheetW, 300)
    $g.FillRectangle([System.Drawing.SolidBrush]::new([System.Drawing.ColorTranslator]::FromHtml('#3A2B4D')),
                     0, 600, $sheetW, 300)
    $font = [System.Drawing.Font]::new('Segoe UI', 10)
    $small = [System.Drawing.Font]::new('Segoe UI', 8)
    $darkBrush = [System.Drawing.SolidBrush]::new([System.Drawing.ColorTranslator]::FromHtml('#202020'))
    $lightBrush = [System.Drawing.SolidBrush]::new([System.Drawing.ColorTranslator]::FromHtml('#ECECEC'))

    $bands = @(
        @{ y = 0; label = 'Light UI'; ink = $darkBrush; bgx = 30 },
        @{ y = 300; label = 'Dark UI'; ink = $lightBrush; bgx = 30 },
        @{ y = 600; label = 'Transparency'; ink = $lightBrush; bgx = 30 }
    )

    foreach ($band in $bands) {
        $base = $band.y
        $g.DrawString($band.label, $font, $band.ink, 20, ($base + 12))
        if ($band.label -eq 'Transparency') {
            $chk = New-CheckerBrush 10 ([System.Drawing.ColorTranslator]::FromHtml('#6D6D6D')) `
                ([System.Drawing.ColorTranslator]::FromHtml('#4A4A4A'))
            $g.FillRectangle($chk, 20, ($base + 44), 260, 236)
            $chk.Dispose()
        }

        $big = Render-Icon 192
        $g.DrawImage($big, 40, ($base + 44), 192, 192)
        $big.Dispose()
        $g.DrawString('192', $small, $band.ink, 40, ($base + 240))

        $x = 280
        $y = $base + 70
        foreach ($s in @(96, 64, 48, 32, 24, 20, 16)) {
            $b = Render-Icon $s
            $g.DrawImage($b, $x, $y, $s, $s)
            $g.DrawString("$s", $small, $band.ink, ($x + 2), ($y + $s + 6))
            $x += $s + 26
            $b.Dispose()
        }

        $b16 = Render-Icon 16
        $b32 = Render-Icon 32
        $g.InterpolationMode = 'NearestNeighbor'
        $g.DrawImage($b16, 620, ($base + 48), 128, 128)
        $g.DrawImage($b32, 780, ($base + 48), 192, 192)
        $g.InterpolationMode = 'HighQualityBicubic'
        $g.DrawString('16px x8', $small, $band.ink, 620, ($base + 182))
        $g.DrawString('32px x6', $small, $band.ink, 780, ($base + 246))
        $b16.Dispose(); $b32.Dispose()
    }

    $bmp.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose()
    Write-Host "Wrote $Path"
}

function Save-Png([string]$Path, [int]$Size) {
    $dir = Split-Path -Parent $Path
    if (-not (Test-Path -LiteralPath $dir)) { return }
    $bmp = Render-Icon $Size
    $bmp.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    Write-Host "Wrote $Path"
}

if ($Sheet) {
    Draw-Sheet $SheetPath
    return
}

Save-Png $Preview $PreviewSize
if ($DocsIcon) { Save-Png $DocsIcon $PreviewSize }
Save-Icon $Out
