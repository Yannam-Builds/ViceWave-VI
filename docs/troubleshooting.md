# Troubleshooting

[Back to the README](../README.md)

## Not working?

| What you see | What to do |
|---|---|
| ViceWave says **Waiting** in Kerosene | Your Kerosene is too old. Update it to 0.14.5-alpha or newer |
| No ViceWave tile on the phone | Check ViceHook is 0.29.2, then restart the game |
| Nothing plays from Spotify or a browser | Check **Auto-Route App Audio** is on, and that Windows lists a second sound output. See [Audio routing](guide.md#audio-routing) |
| Downloads fail | Install yt-dlp and FFmpeg, or read the reason under the download |
| Anything else | Run **Make ViceWave Log.bat** from the ZIP and attach the file to an [issue](https://github.com/Yannam-Builds/spotify-radio-kerosene/issues) |

## Uninstall and logs

The zip has more tools next to setup. They remember the folders you gave setup, so you can press Enter through them.

- **Uninstall ViceWave.bat** removes `SpotifyRadio.asi` and puts the original WKTT icon back from setup's backup. Your settings and the station folder stay for a reinstall.
- **Make ViceWave Log.bat** saves a `ViceWave-log-<date>.txt` on your Desktop: the ViceWave lines from `ViceHook.log`, what's in your mods and plugins folders, the icon state, and whether Spotify or Spotifast is running. Attach it when you open an issue or ask for help.
- **YouTube Sign-in.bat** sets up a YouTube sign-in for imports that YouTube blocks (Firefox or a cookies file).
- **Update Station Artwork.bat** applies a changed station name or logo.

## Install by hand

Use your runner's `mods\` folder, or `plugins\` on VISE builds. The files are in the ZIP.

1. Move any older radio `.asi` (Spotify Radio, Larp Radio) out of that folder.
2. Copy **either** `files\SpotifyRadio.asi` (next to `Kerosene.asi`) **or** `files\ViceWaveStandalone.asi`. Not both.
3. For Game Mixer, copy `files\data\custom-index.lsix` into `Kerosene\addons\local.pranav.spotify-radio\`, or `ViceWaveData\` for Standalone.
4. For your own station name and logo, copy the `files\ViceWaveStation` folder too.

## Checksums (SHA-256)

| File | SHA-256 |
|---|---|
| `ViceWave-2.0.0-Setup.msi` | `8c3039c1a5aaac0fcaf120298fc10f28997ae697252ed121aa6af870bf4a4e27` |
| `ViceWave-2.0.0-Kerosene-Workshop.zip` | `48a4e4df1603c9473d4292849daecdb5e4358c28cf1e6615a1b9e689633cb773` |
| `ViceWave-2.0.0-win64.zip` | `dcfd05941e4334a8f5f255fe163ba06e22b5aa325c5346abbe6acd7518adc992` |
| `SpotifyRadio.asi` | `f14509b97124d01ae29da281aef1d3fafc3c38d4ab2112af12dd3a0254042212` |
| `ViceWaveStandalone.asi` | `02498d89a143b56b212b558f334d614615d6d3ad2b403be0fd74217f5e69f783` |
| `ViceWaveStudio.exe` | `16e753cf17dc75cd51a1815395106356b4fd72de91c3a332878526bf4d06371e` |
| `custom-index.lsix` | `168c7aa6f509d99be57b4357eda9532d20d39670937266fb7b17df131b10963c` |
