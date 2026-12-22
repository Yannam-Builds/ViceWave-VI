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
| `ViceWave-2.0.1-Setup.msi` | `3bec133bcd3f97f962f4184edb31cc7b9f797afbc12df01c4e1facfe56dea73a` |
| `ViceWave-2.0.1-Kerosene-Workshop.zip` | `6f0d3d4c15a89465d111537a12d52aff064a2a8ae39679ce8e2d9bee5b7500bf` |
| `ViceWave-2.0.1-win64.zip` | `c03c91c09ce93ca9e44b5a956f98be6d72146e669c44225460d2033bb4126147` |
| `SpotifyRadio.asi` | `5872dcef870baa097e0ec7d798f08cf44cd1ab1dac5c3722df684f7dfd0e19ac` |
| `ViceWaveStandalone.asi` | `471e99da3288841a310a1550eb68162fed919d14a47c300be709ee33ae946b5e` |
| `ViceWaveStudio.exe` | `20e6ac7f090765c1c384ddb2941317beaf1608f267b9123f99a9a95f83804eb8` |
| `custom-index.lsix` | `168c7aa6f509d99be57b4357eda9532d20d39670937266fb7b17df131b10963c` |
