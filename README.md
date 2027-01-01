<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/assets/vicewave-hero-dark.svg">
    <img src=".github/assets/vicewave-hero-light.svg" width="620" alt="ViceWave">
  </picture>
</p>

<p align="center">
  <a href="https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/tag/v2.1.0"><img src="https://img.shields.io/badge/download-v2.1.0-ff2e88?style=for-the-badge" alt="Download ViceWave v2.1.0"></a>
  <a href="https://discord.gg/kXcbRZvH8G"><img src="https://img.shields.io/badge/join-Discord-24292f?style=for-the-badge&logo=discord&logoColor=white" alt="Join the ViceWave Discord"></a>
</p>

<p align="center">
  <a href="https://github.com/Yannam-Builds/ViceWave-VI/releases"><img src="https://img.shields.io/github/downloads/Yannam-Builds/ViceWave-VI/total?color=ff2e88&label=downloads" alt="Total Downloads"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-3C8D72" alt="GPL-3.0 license"></a>
  <a href="#setup"><img src="https://img.shields.io/badge/Windows-x64-4d8edb" alt="Windows x64"></a>
  <a href="#setup"><img src="https://img.shields.io/badge/Kerosene_or_Standalone-ViceHook_%2F_VISE-6c647a" alt="Kerosene or Standalone on ViceHook / VISE"></a>
</p>

<p align="center">
  <a href="#requirements">Requirements</a> ·
  <a href="#setup">Setup</a> ·
  <a href="#features">Features</a> ·
  <a href="docs/guide.md">Guide</a> ·
  <a href="docs/menu.md">Menu</a> ·
  <a href="docs/troubleshooting.md">Help</a> ·
  <a href="CHANGELOG.md">Changelog</a>
</p>

ViceWave puts your own music on a real in-game radio station. Play Spotify, Spotifast, a YouTube tab, any music app on your PC or your own music folder, tune to **Vice Spotify** in the radio wheel, and the song comes out of the car, your headphones, the in-game phone or a boombox. Turn the radio off and it pauses. Walk away from a running car and it fades with distance.

## See it in action

| Phone, headphones and car | Lyrics and settings |
|:---:|:---:|
| [![Playing music from the ViceWave app on the in-game phone, walking with headphones, then driving](docs/images/phone-and-car.webp)](https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/download/v2.0.0/ViceWave-2.0-phone-and-car.mp4) | [![Changing the font and color of the on-screen lyrics from the phone](docs/images/lyrics-and-settings.webp)](https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/download/v2.0.0/ViceWave-2.0-lyrics-and-settings.mp4) |
| [Full clip with sound (2:05)](https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/download/v2.0.0/ViceWave-2.0-phone-and-car.mp4) | [Full clip with sound (1:43)](https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/download/v2.0.0/ViceWave-2.0-lyrics-and-settings.mp4) |

### The phone app

![The five tabs of the phone app: Playing, Library, Queue, Lyrics and Apps](docs/images/phone-app.webp)

### On-screen lyrics

![Six of the lyrics looks, with different fonts, colors and backings](docs/images/lyrics-styles.webp)

# REQUIREMENTS

> [!IMPORTANT]
> ## GAME VERSION **1.0.2.1**
> ## KEROSENE **0.14.5-ALPHA OR NEWER**
> ## VICEHOOK **0.29.2 OR NEWER**
> ## WINDOWS 10 OR 11, **64-BIT**
>
> **SETUP CAN GET BOTH FOR YOU**, from their official releases. ViceWave will not start on an older Kerosene.

- **Kerosene** comes with the right ViceHook. By hand: [Kerosene releases](https://github.com/ACDevkit/Kerosene/releases), or run `update.bat` in your `mods\Kerosene` folder if you have it already.
- **Standalone Edition** needs no Kerosene, only ViceHook. By hand: [ViceHook releases](https://github.com/0x000NULL/vicehook/releases).
- **VISE Edition** is Standalone for **VISE 0.9.7 or newer**, without Kerosene (LARP More Better, Kelvaroq, VODKA with VISE). Without ViceHook, the phone app's screen is a panel over the phone in your hand. With Kerosene on VISE, take the Kerosene edition.
- **Take out other radio mods** that replace a station. Setup moves the ones it knows to a backup.

**Only for some features:**

| You want | You also need |
|---|---|
| YouTube search and downloads | **yt-dlp**, **FFmpeg** and **QuickJS**. Setup downloads them for you (139 MB, takes 131 MB) |
| Spotify, a browser or another app through the car | **Nothing to set up.** ViceWave turns the app down where it plays, so far that you can't hear it, plays it from the car instead, and gives it its volume back when you pause or quit. You don't need a second sound output |
| The `.bat` setup | **Node.js** (it offers to install it). The `.msi` doesn't need it |

# SETUP

### 1. Close the game

Setup can't replace files the game is using.

### 2. Download one of these

| File | Best for |
|---|---|
| [**ViceWave-2.1.0-Setup.msi**](https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/download/v2.1.0/ViceWave-2.1.0-Setup.msi) (recommended) | A normal Windows installer, English or Español. Finds your build by itself |
| [**ViceWave-2.1.0-win64.zip**](https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/download/v2.1.0/ViceWave-2.1.0-win64.zip) | The `.bat` setup, in a console window |
| [**ViceWave-2.1.0-Kerosene-Workshop.zip**](https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/download/v2.1.0/ViceWave-2.1.0-Kerosene-Workshop.zip) | Install from Kerosene. Plex and Subsonic sync require the full setup |

### 3. Install

**With the `.msi`:** run it and pick your build under **On this PC**, or **Browse folder...** if it isn't listed. Pick the Kerosene, Standalone or VISE edition. If Kerosene or ViceHook is missing or old, the button on the build's card gets it. Then press **Install ViceWave**. Windows may warn about an unknown publisher because the file isn't signed: **More info**, then **Run anyway**.

**With the `.zip`:** extract it, run **Install ViceWave.bat**, pick the edition, then paste or drag in your game folder and your build folder.

Updating from 1.x is the same, and your settings stay.

### 4. Switch it on

1. Start the game and open **Kerosene > Addons > ViceWave**.
2. Turn on **Enabled**. It is off until you do.
3. Get in a car, open the radio wheel and pick **Vice Spotify**.
4. Play something on your PC, or pick your music folder: on the in-game phone, **ViceWave > Apps > Settings > Music**.

**Standalone and VISE** have no Kerosene menu: press **Ctrl + F7**, or **RB + D-pad down**, for its own.

Something not working, installing by hand, or uninstalling? See [troubleshooting](docs/troubleshooting.md).

## Features

- **A real station.** **Vice Spotify** is on every radio wheel next to the game's own stations, with its own name and logo. [Use your own](docs/guide.md#custom-station-name-and-artwork) if you like.
- **Any music source.** Spotify, Spotifast, TIDAL, a browser, anything playing on Windows, or your own music folder.
- **Plays where the game would.** The car, a car you left running, headphones, a boombox or a Radio on the street, with distance, muffling and panning.
- **A phone app** with your library, queue, lyrics, volume, seeking and settings.
- **YouTube search on the phone.** Play a song without saving it, go on with similar ones, or save a whole album or playlist.
- **Headphones** that go on when you play from the phone.
- **Synced lyrics** on screen, in nine fonts and six colors, word by word for songs that have it.
- **YouTube links**, for one song or a whole playlist, downloaded into your music folder.
- **Player card and radio wheel player** with cover art, seek bar and volume, tinted to match the cover.
- **Local files done properly.** Gapless or crossfade, even loudness, shuffle, repeat and mood playlists.
- **Controller and keyboard shortcuts** in and out of the radio wheel.
- **Offline Mode** that keeps ViceWave off the internet.

## Controls

### In the radio wheel

Open the wheel and select **Vice Spotify**.

| Action | Keyboard | Xbox | PlayStation |
| --- | --- | --- | --- |
| Play / pause | Pause | — | — |
| Previous / next track | Home / End | X / B | Square / Circle |
| Seek back / forward | U / O | LT / RT | L2 / R2 |
| Volume down / up | `-` / `=` | — | — |
| Cycle radio volume | — | Y | Triangle |
| Previous / next source | Page Up / Page Down | — | — |

**Radio Volume** cycles High → Medium → Low. **Volume** adjusts the music source. Turn on **Controls Panel** in the **Radio Wheel** settings to show button prompts.

### While the radio wheel is closed

Turn on **Shortcuts → Keyboard Shortcuts** and hold **Ctrl + Alt**. On a controller, hold the **right stick click** (Xbox RS or PlayStation R3). **Stick Shortcuts** are enabled by default.

| Action | Keyboard with Ctrl + Alt | Xbox with RS held | PlayStation with R3 held |
| --- | --- | --- | --- |
| Play / pause | Space | — | — |
| Previous / next track | Left / Right | X / B | Square / Circle |
| Volume down / up | Down / Up | — | — |
| Cycle radio volume | — | A | Cross |
| Seek back / forward 10 seconds in Local Files | Page Up / Page Down | — | — |
| Toggle repeat in Local Files | R | — | — |

### In the phone app

| Action | Keyboard | Xbox | PlayStation |
| --- | --- | --- | --- |
| Move | Arrow keys | D-pad | D-pad |
| Select | Enter | A | Cross |
| Back | Backspace | B | Circle |

See the [controls guide](docs/guide.md#controls) for more.

## Documentation

| Page | What's in it |
|---|---|
| [Guide](docs/guide.md) | The phone app, where music plays, controls, lyrics, Local Files, YouTube links, audio routing, your own station logo |
| [Menu](docs/menu.md) | Every page and setting in the Kerosene menu, and the experimental ones |
| [Troubleshooting](docs/troubleshooting.md) | Fixes, logs, installing by hand, uninstalling, checksums |
| [Building](docs/building.md) | How the code is laid out, building it, tests, releases |
| [Changelog](CHANGELOG.md) | What changed in each version |

## Tested on

2.1 was tested on VODKA and LARP More Better (VISE). The radio itself was tested earlier on SHADDER and Kelvaroq (VISE), and setup also finds LARP, VIctory, Darner, Foxhound and Ocean Drive. Setup in 2.2.0 also finds [Suspect](docs/guide.md#suspect) and Vodka Continued. ViceWave checks the game code it reads before using it, and turns a feature off rather than guessing when something doesn't match.

## Credits

- **Alex Guale Muñoz** for [Spotify Radio](https://github.com/alexguale0508/LARP-SpotifyRadio), where the WKTT station takeover and the radio receiver findings this builds on come from.
- **SardineCat** for the on-foot headgear and portable radio research in LARP-SpotifyRadio.
- **kunaiss** for the [custom radio mod](https://github.com/kunaiss/GTA-6-Custom-Radio-Station), and **mastersword64** for the [original FM mod](https://github.com/mastersword64/GTA6-FM), the mod it's built on: their packet-index approach is what Game Mixer's recognition is modelled on. The index built into ViceWave is generated by its own `tools/build_index.py` (packet fingerprints only, no audio).
- [SponsorBlock](https://sponsor.ajay.app) and the people who mark videos there, for the parts **Skip Talking in Videos** leaves out ([CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/)).
- **c4k3ss** for the idea behind **Quiet Capture**: turn the app down where it plays and turn the capture back up.
- [Kerosene](https://github.com/ACDevkit/Kerosene) for the add-on menu, and ViceHook and [VISE](https://github.com/letilav0/VISE) for the runtime.

Spotify is a trademark of Spotify AB. ViceWave isn't affiliated with or endorsed by Spotify, and the release contains no game files.

## License

[GPL-3.0-or-later](LICENSE).
