# Troubleshooting

[Back to the README](../README.md)

## Not working?

| What you see | What to do |
|---|---|
| ViceWave says **Waiting** in Kerosene | Your Kerosene is too old. Run setup again and let it update Kerosene |
| No ViceWave tile on the phone | Check ViceHook is 0.29.2 or newer, then restart the game |
| Nothing plays from Spotify or a browser | Check **Auto-Route App Audio** is on, and that Windows lists a second sound output. See [Audio routing](guide.md#audio-routing) |
| Downloads fail | Run setup and let it download or update the YouTube tools, or read the reason under the download |
| Anything else | Run **Make ViceWave Log.bat** from the ZIP and attach the file to an [issue](https://github.com/Yannam-Builds/spotify-radio-kerosene/issues) |

## Uninstall and logs

The zip has more tools next to setup. They remember the folders you gave setup, so you can press Enter through them.

- **Uninstall ViceWave.bat** removes ViceWave (any edition) and puts the original WKTT icon back. Your settings and the station folder stay for a reinstall.
- **Make ViceWave Log.bat** saves a `ViceWave-log-<date>.txt` on your Desktop: the ViceWave lines from `ViceHook.log`, what's in your mods and plugins folders, the icon state, and whether Spotify or Spotifast is running. Attach it when you open an issue or ask for help.
- **YouTube Sign-in.bat** sets up a YouTube sign-in for imports that YouTube blocks (Firefox or a cookies file).
- **Update Station Artwork.bat** applies a changed station name or logo.

## Install by hand

Use your runner's `mods\` folder, or `plugins\` on VISE builds. The files are in the ZIP.

1. Move any older radio `.asi` (Spotify Radio, Larp Radio) out of that folder.
2. Copy **one** of these: `files\SpotifyRadio.asi` (next to `Kerosene.asi`), `files\ViceWaveStandalone.asi` (in `mods\`, with ViceHook) or `files\ViceWaveVISE.asi` (in VISE's `plugins\`).
3. For Game Mixer, copy `files\data\custom-index.lsix` into `Kerosene\addons\local.pranav.spotify-radio\`, or `ViceWaveData\` for Standalone and VISE.
4. For your own station name and logo, copy the `files\ViceWaveStation` folder too.

## Checksums (SHA-256)

| File | SHA-256 |
|---|---|
| `ViceWave-2.0.4-Setup.msi` | `5327f1e049f03e503f568cb6e3b3743adaa336744724c5c065beafe732e7bf1b` |
| `ViceWave-2.0.4-Kerosene-Workshop.zip` | `10e491d86a4db9aa7cd5c74e72a459382b3f7e026d2d011a70693e18cec8f3f1` |
| `ViceWave-2.0.4-win64.zip` | `955943504033777f7d21f1b9a22983c772ee33ab635ecba107178dc9ab03b7f4` |
| `SpotifyRadio.asi` | `7371ae6e0e9969cf50c24f9e30691a1bfc59e5dd73fd0678d6c898287b2db0bf` |
| `ViceWaveStandalone.asi` | `8fe348bc660e23c66a763e8ed70706ef925e94d38bff6cc6fef13c2d1886fc9b` |
| `ViceWaveStudio.exe` | `a5e02022153628b50d4f48cf811bf2d9385a14ddb83f71ad57b8aa381f2a85bd` |
| `custom-index.lsix` | `168c7aa6f509d99be57b4357eda9532d20d39670937266fb7b17df131b10963c` |

## Virus scans

Some antivirus programs flag ViceWave's add-on file. It's a false alarm: the source is all here, and you can build it yourself. Most of those that flag it give the same Bitdefender detection name, `Ulise`. Bitdefender checked 2.0.3 and confirmed it was clean, but new builds can still be flagged until its updates catch up.

| File (2.0.4) | VirusTotal, 23 December 2026 |
|---|---|
| `SpotifyRadio.asi` | [10 of 70](https://www.virustotal.com/gui/file/7371ae6e0e9969cf50c24f9e30691a1bfc59e5dd73fd0678d6c898287b2db0bf): ALYac, Arcabit, BitDefender, CTX, Emsisoft, eScan, GData, VIPRE, Skyhigh and SecureAge |
| `ViceWaveStandalone.asi` | [9 of 69](https://www.virustotal.com/gui/file/8fe348bc660e23c66a763e8ed70706ef925e94d38bff6cc6fef13c2d1886fc9b): the same ones without SecureAge |
| `ViceWaveStudio.exe` (setup) | [0 of 70](https://www.virustotal.com/gui/file/a5e02022153628b50d4f48cf811bf2d9385a14ddb83f71ad57b8aa381f2a85bd) |

The ZIPs and the MSI hold these files, so they can be flagged too. Compare your download with the checksums above to be sure it's the real one.
