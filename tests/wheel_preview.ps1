# Offline Windows PowerShell test. Studio is the compiled ViceWaveStudio.exe.
param([Parameter(Mandatory)][string]$Studio)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationCore,WindowsBase
[void][Reflection.Assembly]::LoadFrom((Resolve-Path $Studio).Path)
$root = Join-Path ([IO.Path]::GetTempPath()) ("vicewave-wheel-" + [guid]::NewGuid())
$file = [ViceWaveStudio.Core.RadioIconPatcher]::ArchivePath($root)
New-Item -ItemType Directory -Path (Split-Path $file) | Out-Null
try {
    node (Join-Path $PSScriptRoot 'wheel_fixture.mjs') $file
    if ($LASTEXITCODE) { throw 'Fixture failed' }
    $hash = (Get-FileHash $file).Hash
    $icon = [IO.File]::ReadAllBytes((Join-Path $PSScriptRoot '..\installer\assets\SpotifyRadioLogo.bc1'))
    $old = [ViceWaveStudio.Core.RadioIconPatcher]::InspectArtwork($root,$icon)
    if ($old.Item3 -or (Get-FileHash $file).Hash -ne $hash) { throw 'Inspection must detect mismatch without changing the archive' }
    if (![ViceWaveStudio.Core.RadioIconPatcher]::PlaceStationPicture($root,$icon)) { throw 'Repair skipped' }
    $new = [ViceWaveStudio.Core.RadioIconPatcher]::InspectArtwork($root,$icon)
    if (!$new.Item3 -or $new.Item1.PixelWidth -ne 256 -or $new.Item2.PixelWidth -ne 128 -or !$new.Item1.IsFrozen -or !$new.Item2.IsFrozen) { throw 'Bad wheel previews' }
    foreach ($image in @($new.Item1,$new.Item2)) {
        $pixels = New-Object byte[] ($image.PixelWidth * $image.PixelHeight * 4)
        $image.CopyPixels($pixels, $image.PixelWidth * 4, 0)
        if ($pixels[3] -ne 0 -or $pixels[($image.PixelHeight + 1) * $image.PixelWidth * 2 + 3] -ne 255) { throw 'Incorrect icon transparency' }
    }
    if ([ViceWaveStudio.Core.RadioIconPatcher]::PlaceStationPicture($root,$icon)) { throw 'Rewrote matching artwork' }
    [void][ViceWaveStudio.Core.RadioIconPatcher]::RestoreStationPicture($root)
    if ((Get-FileHash $file).Hash -ne $hash) { throw 'Restore failed' }
    'Preview, repair, recheck, restore passed'
} finally {
    $resolved = (Resolve-Path -LiteralPath $root).Path
    if ($resolved -eq $root -and (Split-Path $resolved -Leaf) -match '^vicewave-wheel-[a-f0-9-]{36}$') { Remove-Item -LiteralPath $resolved -Recurse -Force }
}
