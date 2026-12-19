param([Parameter(Mandatory = $true)][string]$ImagePath)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$image = [System.Drawing.Image]::FromFile($ImagePath)
try {
    if ($image.Width -gt 8192 -or $image.Height -gt 8192) { throw 'Artwork exceeds 8192 pixels per side.' }
    $format = [System.Drawing.Imaging.PixelFormat]::Format32bppArgb
    $bitmap = [System.Drawing.Bitmap]::new(256, 256, $format)
    try {
        $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
        try {
            $graphics.CompositingMode = [System.Drawing.Drawing2D.CompositingMode]::SourceCopy
            $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $scale = 256.0 / [Math]::Max($image.Width, $image.Height)
            $width = [Math]::Max(1, [int]($image.Width * $scale))
            $height = [Math]::Max(1, [int]($image.Height * $scale))
            $graphics.DrawImage($image, [int]((256 - $width) / 2), [int]((256 - $height) / 2), $width, $height)
        } finally { $graphics.Dispose() }
        $rectangle = [System.Drawing.Rectangle]::new(0, 0, 256, 256)
        $data = $bitmap.LockBits($rectangle, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, $format)
        try {
            $row = [byte[]]::new(1024)
            $rgba = [byte[]]::new(262144)
            for ($y = 0; $y -lt 256; $y++) {
                [Runtime.InteropServices.Marshal]::Copy([IntPtr]::Add($data.Scan0, $y * $data.Stride), $row, 0, 1024)
                for ($x = 0; $x -lt 1024; $x += 4) {
                    $i = $y * 1024 + $x
                    $rgba[$i] = $row[$x + 2]
                    $rgba[$i + 1] = $row[$x + 1]
                    $rgba[$i + 2] = $row[$x]
                    $rgba[$i + 3] = $row[$x + 3]
                }
            }
            [Console]::OpenStandardOutput().Write($rgba, 0, $rgba.Length)
        } finally { $bitmap.UnlockBits($data) }
    } finally { $bitmap.Dispose() }
} finally { $image.Dispose() }
