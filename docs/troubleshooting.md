# Troubleshooting

[Back to the README](../README.md)

## Not working?

| What you see | What to do |
|---|---|
| ViceWave says **Waiting** in Kerosene | Your Kerosene is too old. Run setup again and let it update Kerosene |
| No ViceWave tile on the phone | Check ViceHook is 0.29.2 or newer, then restart the game |
| Nothing plays from Spotify or a browser | Check **Auto-Route App Audio** is on, and that Windows lists a second sound output. See [Audio routing](guide.md#audio-routing) |
| Downloads fail | Install yt-dlp and FFmpeg, or read the reason under the download |
| Anything else | Run **Make ViceWave Log.bat** from the ZIP and attach the file to an [issue](https://github.com/Yannam-Builds/spotify-radio-kerosene/issues) |

## Uninstall and logs

The zip has more tools next to setup. They remember the folders you gave setup, so you can press Enter through them.

- **Uninstall ViceWave.bat** removes ViceWave (either edition) and puts the original WKTT icon back. Your settings and the station folder stay for a reinstall.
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
| `ViceWave-2.0.2-Setup.msi` | `56f761babf28965a4c92251487d44c06f0aa24c4e7bb9b45b25f522c3e33c199` |
| `ViceWave-2.0.2-Kerosene-Workshop.zip` | `ee57d852a79ef2c9a09bf2c490ee0b4a6f5a56a83686de6f0622316d7355a255` |
| `ViceWave-2.0.2-win64.zip` | `fa2874446fe9bafff9c846d80976f6329bcfe2975d3a9e860406267bee5310bd` |
| `SpotifyRadio.asi` | `0af9668365212aebae11be7df24c17a977e97560dde8516b3dc08e68b3a8f46c` |
| `ViceWaveStandalone.asi` | `1254489aaf308ebdf2885671d0872f53e115396b01b5089a5742186018b1bd4e` |
| `ViceWaveStudio.exe` | `d7259e6b700b418ca92bc2c595fe65c2a0f3300d2d983fc407d8afe0cb465947` |
| `custom-index.lsix` | `168c7aa6f509d99be57b4357eda9532d20d39670937266fb7b17df131b10963c` |
