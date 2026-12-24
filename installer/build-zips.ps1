# Packs the two ZIPs of a release from the built add-ons: the portable .bat setup and the Kerosene Workshop package.
# Run installer-ui\build-msi.ps1 first (it builds the .asi files), then this.
param(
    [string]$OutDir                        # default: dist\vicewave-<version> beside the repository
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$repo = Split-Path -Parent $here
$Version = [regex]::Match((Get-Content -Raw (Join-Path $repo 'src\version.h')), 'VICEWAVE_VERSION "([^"]+)"').Groups[1].Value
if (-not $OutDir) { $OutDir = Join-Path (Split-Path -Parent $repo) "dist\vicewave-$Version" }

# files: name in the ZIP -> file on disk. Names use forward slashes, as the ZIP format asks.
function Pack([string]$zip, [System.Collections.Specialized.OrderedDictionary]$files) {
    if (Test-Path $zip) { Remove-Item -Force $zip }
    $archive = [IO.Compression.ZipFile]::Open($zip, 'Create')
    try {
        foreach ($name in $files.Keys) {
            if (-not (Test-Path -LiteralPath $files[$name] -PathType Leaf)) { throw "Missing: $($files[$name])" }
            [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $files[$name], $name, 'Optimal') | Out-Null
        }
    } finally { $archive.Dispose() }
    Write-Host "$zip ($([math]::Round((Get-Item $zip).Length / 1MB, 1)) MB, $($files.Count) files)"
}

$stage = Join-Path $OutDir 'msi-stage'
$top = "ViceWave-$Version"
$win = [ordered]@{}
# Only the .bat files sit at the top; everything else is in folders.
foreach ($bat in Get-ChildItem $here -Filter *.bat | Sort-Object Name) { $win["$top/$($bat.Name)"] = $bat.FullName }
$win["$top/docs/README.txt"] = Join-Path $here 'README.txt'
$win["$top/docs/LICENSE"] = Join-Path $repo 'LICENSE'
$win["$top/docs/THIRD-PARTY-NOTICES.txt"] = Join-Path $stage 'THIRD-PARTY-NOTICES.txt'
foreach ($asi in 'SpotifyRadio.asi', 'ViceWaveStandalone.asi', 'ViceWaveVISE.asi') { $win["$top/files/$asi"] = Join-Path $stage "payload\$asi" }
foreach ($tool in Get-ChildItem $here -File | Where-Object { $_.Extension -eq '.mjs' -or $_.Name -eq 'read-station-icon.ps1' }) { $win["$top/files/$($tool.Name)"] = $tool.FullName }
foreach ($folder in 'assets', 'data', 'ViceWaveStation') {
    foreach ($f in Get-ChildItem (Join-Path $here $folder) -File) { $win["$top/files/$folder/$($f.Name)"] = $f.FullName }
}
foreach ($f in Get-ChildItem (Join-Path $stage 'payload\licenses') -File) { $win["$top/files/licenses/$($f.Name)"] = $f.FullName }
Pack (Join-Path $OutDir "$top-win64.zip") $win

$data = 'Kerosene/addons/local.pranav.spotify-radio'
$shop = [ordered]@{
    'SpotifyRadio.asi' = Join-Path $stage 'payload\SpotifyRadio.asi'
    "$data/custom-index.dat" = Join-Path $here 'data\custom-index.lsix'
    "$data/ViceWaveStation/logo.png" = Join-Path $here 'ViceWaveStation\logo.png'
    "$data/ViceWaveStation/station.ini" = Join-Path $here 'ViceWaveStation\station.ini'
    'LICENSE' = Join-Path $repo 'LICENSE'          # these stay on the site, out of the mods folder
}
foreach ($f in Get-ChildItem (Join-Path $stage 'payload\licenses') -File) { $shop["licenses/$($f.Name)"] = $f.FullName }
Pack (Join-Path $OutDir "$top-Kerosene-Workshop.zip") $shop

$sums = foreach ($f in "$top-Setup.msi", "$top-Kerosene-Workshop.zip", "$top-win64.zip") {
    "$((Get-FileHash (Join-Path $OutDir $f) -Algorithm SHA256).Hash.ToLower())  $f"
}
$sums += foreach ($f in 'payload\SpotifyRadio.asi', 'payload\ViceWaveStandalone.asi', 'payload\ViceWaveVISE.asi', 'ViceWaveStudio.exe', 'payload\data\custom-index.lsix') {
    "$((Get-FileHash (Join-Path $stage $f) -Algorithm SHA256).Hash.ToLower())  $(Split-Path -Leaf $f)"
}
[IO.File]::WriteAllText((Join-Path $OutDir 'SHA256SUMS.txt'), ($sums -join "`n") + "`n", [Text.UTF8Encoding]::new($false))
$sums
