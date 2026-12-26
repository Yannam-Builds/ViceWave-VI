# Troubleshooting

[Back to the README](../README.md)

## Not working?

| What you see | What to do |
|---|---|
| ViceWave says **Waiting** in Kerosene | Your Kerosene is too old. Run setup again and let it update Kerosene |
| No ViceWave tile on the phone | Check ViceHook is 0.29.2 or newer, then restart the game |
| Nothing plays from Spotify or a browser | Check **Auto-Route App Audio** is on. If **Quiet Capture** is off, Windows also has to list a second sound output. See [Audio routing](guide.md#audio-routing) |
| Downloads fail | Run setup and let it download or update the YouTube tools, or read the reason under the download |
| Anything else | Run **Make ViceWave Log.bat** from the ZIP and attach the file to an [issue](https://github.com/Yannam-Builds/spotify-radio-kerosene/issues) |

## Uninstall and logs

The zip has more tools next to setup. They remember the folders you gave setup, so you can press Enter through them.

- **Uninstall ViceWave.bat** removes ViceWave (any edition) and puts the game's own radio pictures back. Your settings and the station folder stay for a reinstall.
- **Make ViceWave Log.bat** saves a `ViceWave-log-<date>.txt` on your Desktop: the ViceWave lines from `ViceHook.log`, what's in your mods and plugins folders, the icon state, and whether Spotify or Spotifast is running. Attach it when you open an issue or ask for help.
- **YouTube Sign-in.bat** sets up a YouTube sign-in for imports that YouTube blocks (Firefox or a cookies file).
- **Update Station Artwork.bat** applies a changed station name or logo.

## Install by hand

Use your runner's `mods\` folder, or `plugins\` on VISE builds. The files are in the ZIP.

1. Move any older radio `.asi` (Spotify Radio, Larp Radio) out of that folder.
2. Copy **one** of these: `files\SpotifyRadio.asi` (next to `Kerosene.asi`), `files\ViceWaveStandalone.asi` (in `mods\`, with ViceHook) or `files\ViceWaveVISE.asi` (in VISE's `plugins\`).
3. For your own station name and logo, copy the `files\ViceWaveStation` folder next to it and run **Change name and logo.bat** in there.

## Checksums (SHA-256)

| File | SHA-256 |
|---|---|
| `ViceWave-2.1.0-Setup.msi` | `7c070cdf86314f1278546f34596cdc71905d6878d717c734ed4c3aac67be292c` |
| `ViceWave-2.1.0-Kerosene-Workshop.zip` | `a33904c5989ffea98d4091146eb2df57a6187f82ea6c771f512ffe420ca3f3f9` |
| `ViceWave-2.1.0-win64.zip` | `c5a26ef5214500d999af6083945884e4f190bdaee2afd619c80729984290f57e` |
| `SpotifyRadio.asi` | `f87ec3176947b19a6021021a22db4368f7a82860f400bfcd530ee08cf1a17e19` |
| `ViceWaveStandalone.asi` | `f188c705c11e30c9b26d99624217944caf941eb5e70aafd5f779647561c641f5` |
| `ViceWaveVISE.asi` | `3cd29447cdadcd501a0d9136656ef71f8bf6b524ccef7067c9d72cd9dbdc3426` |
| `ViceWaveStudio.exe` | `b930fef7b39a798b131c7b2d75044d5112a3ff01ae696070a3dde3ce8e0c9d20` |

## Virus scans

Some antivirus programs flag ViceWave's files. It's a false alarm: the source is all here, and you can build it yourself. The add-on gets the detection name `Ulise`, which came from Bitdefender. Bitdefender checked 2.0.3, confirmed it was clean, and doesn't flag 2.0.5. Microsoft's scanner on VirusTotal flags the setup app with `Wacatac.B!ml`, a guess by machine learning.

Windows Defender found nothing in the 2.1.0 files on 26 December 2026. The table is for 2.0.5.

| File (2.0.5) | VirusTotal, 24 December 2026 |
|---|---|
| `SpotifyRadio.asi` | [3 of 70](https://www.virustotal.com/gui/file/7b0eabc5aaf7aeddc69731ccba51409063d3e609500386c1a1f8c7ffc21b95ff): ALYac, VIPRE and Skyhigh |
| `ViceWaveStandalone.asi` | [3 of 69](https://www.virustotal.com/gui/file/0847df9faf60cd2656a18e41e54855585cd77d8edd8f17f43c076c7a61c61c88): the same ones |
| `ViceWaveVISE.asi` | [3 of 70](https://www.virustotal.com/gui/file/ac8070f1802198c532651d3799be675559d10cefb60c28c51af9c02b620184e1): the same ones |
| `ViceWaveStudio.exe` (setup) | [1 of 70](https://www.virustotal.com/gui/file/942ba22635fc0b429e2fab21e7b6a4683ec0321d9c26165496319a5e0fff7337): Microsoft |

The ZIPs and the MSI hold these files, so they can be flagged too. Compare your download with the checksums above to be sure it's the real one.
