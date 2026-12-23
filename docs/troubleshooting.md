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
| `ViceWave-2.0.3-Setup.msi` | `8ce18256b58068055c08616f264bc120e9b4b7a8359f13662d77ed82fd16c933` |
| `ViceWave-2.0.3-Kerosene-Workshop.zip` | `9932a8a328fda18e17c3ae375738e7f9d735dd0d2667eaaf5a87bf69b5d90f15` |
| `ViceWave-2.0.3-win64.zip` | `cbdc48db911b32258fc3df4d49fbcc68e9aa01109d6102595909a3828df5c015` |
| `SpotifyRadio.asi` | `0764d81382c65f143849e9eb78931143ed56a99d560d2bd4abb761055552c1d6` |
| `ViceWaveStandalone.asi` | `d90a0dbdb7e99444125da78b29c46875e037c7d3bd5c6a6b01a8d25d073697ba` |
| `ViceWaveStudio.exe` | `d887dd97fb64f104154d3e3038c4d6abc5932d6da08723df2244dcd8c0fc9734` |
| `custom-index.lsix` | `168c7aa6f509d99be57b4357eda9532d20d39670937266fb7b17df131b10963c` |

## Virus scans

Some antivirus programs flag ViceWave's add-on file. It's a false alarm: the source is all here, and you can build it yourself. Eight of the nine that flag it give the same Bitdefender detection name, `Ulise`.

| File (2.0.3) | VirusTotal, 23 December 2026 |
|---|---|
| `SpotifyRadio.asi` | [9 of 70](https://www.virustotal.com/gui/file/0764d81382c65f143849e9eb78931143ed56a99d560d2bd4abb761055552c1d6): ALYac, Arcabit, BitDefender, CTX, Emsisoft, eScan, GData, VIPRE and Skyhigh |
| `ViceWaveStudio.exe` (setup) | [0 of 70](https://www.virustotal.com/gui/file/d887dd97fb64f104154d3e3038c4d6abc5932d6da08723df2244dcd8c0fc9734) |

`ViceWaveStandalone.asi` shares most of its code, so expect the same there. The ZIPs and the MSI hold these files, so they can be flagged too. Compare your download with the checksums above to be sure it's the real one.
