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
| `ViceWave-2.0.5-Setup.msi` | `5452bd0d27bcdc2cc239e946813c2887fe82284d6f180ca93702e2cfb94d04db` |
| `ViceWave-2.0.5-Kerosene-Workshop.zip` | `acedb2e304c2ac43bee71ad1f16a0da9b98127c768b5e3dcf579059ccd7157c5` |
| `ViceWave-2.0.5-win64.zip` | `b39bad8ec7435a1f5e276fdbd85aac28483da9ef774a085e172c27c65f3b1b91` |
| `SpotifyRadio.asi` | `7b0eabc5aaf7aeddc69731ccba51409063d3e609500386c1a1f8c7ffc21b95ff` |
| `ViceWaveStandalone.asi` | `0847df9faf60cd2656a18e41e54855585cd77d8edd8f17f43c076c7a61c61c88` |
| `ViceWaveVISE.asi` | `ac8070f1802198c532651d3799be675559d10cefb60c28c51af9c02b620184e1` |
| `ViceWaveStudio.exe` | `942ba22635fc0b429e2fab21e7b6a4683ec0321d9c26165496319a5e0fff7337` |
| `custom-index.lsix` | `168c7aa6f509d99be57b4357eda9532d20d39670937266fb7b17df131b10963c` |

## Virus scans

Some antivirus programs flag ViceWave's files. It's a false alarm: the source is all here, and you can build it yourself. The add-on gets the detection name `Ulise`, which came from Bitdefender. Bitdefender checked 2.0.3, confirmed it was clean, and doesn't flag 2.0.5. Microsoft's scanner on VirusTotal flags the setup app with `Wacatac.B!ml`, a guess by machine learning.

| File (2.0.5) | VirusTotal, 24 December 2026 |
|---|---|
| `SpotifyRadio.asi` | [3 of 70](https://www.virustotal.com/gui/file/7b0eabc5aaf7aeddc69731ccba51409063d3e609500386c1a1f8c7ffc21b95ff): ALYac, VIPRE and Skyhigh |
| `ViceWaveStandalone.asi` | [3 of 69](https://www.virustotal.com/gui/file/0847df9faf60cd2656a18e41e54855585cd77d8edd8f17f43c076c7a61c61c88): the same ones |
| `ViceWaveVISE.asi` | [3 of 70](https://www.virustotal.com/gui/file/ac8070f1802198c532651d3799be675559d10cefb60c28c51af9c02b620184e1): the same ones |
| `ViceWaveStudio.exe` (setup) | [1 of 70](https://www.virustotal.com/gui/file/942ba22635fc0b429e2fab21e7b6a4683ec0321d9c26165496319a5e0fff7337): Microsoft |

The ZIPs and the MSI hold these files, so they can be flagged too. Compare your download with the checksums above to be sure it's the real one.
