# ViceWave: change the radio station's name and logo. Writes station.ini and logo.png in the ViceWaveStation folder it is in,
# which ViceWave reads when the game starts.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$station = Split-Path -Parent $here
$ini = Join-Path $station 'station.ini'
$logo = Join-Path $station 'logo.png'
$builtIn = Join-Path $here 'default-logo.png'
$defaultName = 'Vice Spotify'

function Read-Picture([string]$path) {   # a copy in memory, so the file isn't kept open
    $stream = New-Object IO.MemoryStream(, [IO.File]::ReadAllBytes($path))
    $image = [Drawing.Image]::FromStream($stream)
    try {
        $square = New-Object Drawing.Bitmap 256, 256, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [Drawing.Graphics]::FromImage($square)
        $g.InterpolationMode = 'HighQualityBicubic'; $g.PixelOffsetMode = 'HighQuality'
        $scale = 256.0 / [Math]::Max($image.Width, $image.Height)
        $w = [Math]::Max(1, [int]($image.Width * $scale)); $h = [Math]::Max(1, [int]($image.Height * $scale))
        $g.DrawImage($image, [int]((256 - $w) / 2), [int]((256 - $h) / 2), $w, $h)
        $g.Dispose()
        return $square
    } finally { $image.Dispose(); $stream.Dispose() }
}
# The rules for a logo, the same as in ViceWave itself. '' when the file is fine, else what is wrong with it.
function Test-Logo([string]$path) {
    if ((Get-Item -LiteralPath $path).Length -gt 5MB) { return 'That file is over 5 MB. Use a smaller PNG.' }
    $b = [IO.File]::ReadAllBytes($path)
    if ($b.Length -lt 33 -or [BitConverter]::ToString($b, 0, 8) -ne '89-50-4E-47-0D-0A-1A-0A') { return 'That is not a PNG. Save it as a PNG first.' }
    $w = [uint32]$b[16] * 16777216 + [uint32]$b[17] * 65536 + [uint32]$b[18] * 256 + $b[19]
    $h = [uint32]$b[20] * 16777216 + [uint32]$b[21] * 65536 + [uint32]$b[22] * 256 + $b[23]
    if ($w -ne $h) { return "That picture is $w x $h. It has to be square." }
    if ($w -lt 256) { return "That picture is $w x $h. It has to be at least 256 x 256." }
    if ($w -gt 2048) { return "That picture is $w x $h. It can be 2048 x 2048 at most." }
    return ''
}
function Read-Name {
    if (Test-Path -LiteralPath $ini) {
        foreach ($line in [IO.File]::ReadAllLines($ini)) { if ($line -match '^\s*Name\s*=\s*(.+?)\s*$') { return $Matches[1] } }
    }
    return $defaultName
}
function Test-Name([string]$name) {
    if (-not $name) { return 'Type a name first.' }
    if ([Text.Encoding]::UTF8.GetByteCount($name) -gt 95) { return 'That name is too long. Try a shorter one.' }
    return ''
}
function Save-Station([string]$name, $picture) {   # $picture: $null keeps the logo as it is
    if ($picture) {
        if (Test-Path -LiteralPath $logo) { Copy-Item -LiteralPath $logo (Join-Path $station 'logo-before.png') -Force }
        $picture.Save("$logo.new", [Drawing.Imaging.ImageFormat]::Png)
        Move-Item -LiteralPath "$logo.new" $logo -Force
    }
    [IO.File]::WriteAllText($ini, "# Made by Change name and logo.bat`r`nName=$name`r`n", (New-Object Text.UTF8Encoding $false))
}

$script:chosen = $null
$ink = [Drawing.Color]::FromArgb(238, 236, 243); $dim = [Drawing.Color]::FromArgb(166, 161, 178)
$form = New-Object Windows.Forms.Form -Property @{ Text = 'ViceWave station'; ClientSize = '520,262'; FormBorderStyle = 'FixedDialog'
    MaximizeBox = $false; StartPosition = 'CenterScreen'; BackColor = [Drawing.Color]::FromArgb(27, 25, 33); ForeColor = $ink
    Font = New-Object Drawing.Font('Segoe UI', 10); AutoScaleMode = 'Dpi' }
function New-Button($text, $x, $y, $w, $main) {
    $b = New-Object Windows.Forms.Button -Property @{ Text = $text; Location = "$x,$y"; Size = "$w,34"; FlatStyle = 'Flat'; UseVisualStyleBackColor = $false
        BackColor = $(if ($main) { $ink } else { [Drawing.Color]::FromArgb(45, 42, 54) }); ForeColor = $(if ($main) { [Drawing.Color]::FromArgb(27, 25, 33) } else { $ink }) }
    $b.FlatAppearance.BorderSize = 0
    $form.Controls.Add($b); return $b
}
$view = New-Object Windows.Forms.PictureBox -Property @{ Location = '24,24'; Size = '160,160'; SizeMode = 'Zoom'; BackColor = [Drawing.Color]::FromArgb(16, 15, 20) }
$label = New-Object Windows.Forms.Label -Property @{ Text = 'Station name'; Location = '208,24'; AutoSize = $true }
$box = New-Object Windows.Forms.TextBox -Property @{ Location = '208,48'; Size = '288,28'; MaxLength = 60; BackColor = [Drawing.Color]::FromArgb(45, 42, 54); ForeColor = $ink; BorderStyle = 'FixedSingle' }
$label2 = New-Object Windows.Forms.Label -Property @{ Text = 'Logo'; Location = '208,92'; AutoSize = $true }
$note = New-Object Windows.Forms.Label -Property @{ Text = 'Square PNG, 256 to 2048 pixels, up to 5 MB. A transparent background looks best.'; Location = '208,156'; Size = '296,40'; ForeColor = $dim; Font = New-Object Drawing.Font('Segoe UI', 9) }
$form.Controls.AddRange(@($view, $label, $box, $label2, $note))
$pick = New-Button 'Choose picture' 208 116 138 $false
$reset = New-Button 'Use the default' 358 116 138 $false
$save = New-Button 'Save' 358 206 138 $true
$form.AcceptButton = $save
$box.Text = Read-Name
$now = $builtIn
if (Test-Path -LiteralPath $logo) { $wrong = Test-Logo $logo; if ($wrong) { $note.Text = 'logo.png is not used. ' + $wrong } else { $now = $logo } }
$view.Image = Read-Picture $now

$pick.Add_Click({
    $dialog = New-Object Windows.Forms.OpenFileDialog -Property @{ Title = 'Choose the station logo'; Filter = 'PNG pictures (*.png)|*.png' }
    if ($dialog.ShowDialog($form) -ne 'OK') { return }
    $wrong = Test-Logo $dialog.FileName
    if ($wrong) { $note.Text = $wrong; return }
    try { $script:chosen = Read-Picture $dialog.FileName; $view.Image = $script:chosen; $note.Text = 'Press Save to keep it.' }
    catch { $note.Text = 'That file could not be opened as a picture. Try another one.' }
})
$reset.Add_Click({
    $script:chosen = Read-Picture $builtIn; $view.Image = $script:chosen; $box.Text = $defaultName
    $note.Text = 'Press Save to go back to the ViceWave name and logo.'
})
$save.Add_Click({
    $name = ($box.Text -replace '[\r\n\t]', ' ').Trim()
    $wrong = Test-Name $name
    if ($wrong) { $note.Text = $wrong; return }
    try { Save-Station $name $script:chosen; $script:chosen = $null; $note.Text = 'Saved. You will see it the next time you start the game.' }
    catch { $note.Text = 'Could not save here. Is the folder read-only?' }
})
if (-not $env:VICEWAVE_EDITOR_TEST) { [void]$form.ShowDialog() }
