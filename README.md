<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/assets/vicewave-hero-dark.svg">
    <img src=".github/assets/vicewave-hero-light.svg" width="620" alt="ViceWave">
  </picture>
</p>

<p align="center">
  <a href="https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/tag/v1.7"><img src="https://img.shields.io/badge/download-v1.7-ff2e88?style=for-the-badge" alt="Download ViceWave v1.7"></a>
</p>

<p align="center">
  <a href="https://github.com/Yannam-Builds/spotify-radio-kerosene/releases"><img src="https://img.shields.io/github/downloads/Yannam-Builds/spotify-radio-kerosene/total?color=ff2e88&label=downloads" alt="Total Downloads"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-3C8D72" alt="GPL-3.0 license"></a>
  <a href="#download-and-install"><img src="https://img.shields.io/badge/Windows-x64-4d8edb" alt="Windows x64"></a>
  <a href="#download-and-install"><img src="https://img.shields.io/badge/Kerosene_or_Standalone-ViceHook_%2F_VISE-6c647a" alt="Kerosene or Standalone on ViceHook / VISE"></a>
</p>

<p align="center">
  <a href="#see-it-in-action">Demo</a> ·
  <a href="#download-and-install">Install</a> ·
  <a href="#features">Features</a> ·
  <a href="#where-it-plays">Where it plays</a> ·
  <a href="#controls">Controls</a> ·
  <a href="#local-files">Local Files</a> ·
  <a href="#import-music">Import</a> ·
  <a href="#menu">Menu</a> ·
  <a href="#build">Build</a>
</p>

ViceWave puts your own music on a real in-game radio station. Play Spotify, Spotifast, a YouTube tab, any music app on your PC, or your own music folder, tune to **Vice Spotify** in the radio wheel, and the song comes out of the car, your Clef headphones or a Radio you tuned on the street. Switch the radio off in the wheel and it pauses. Walk away from a car you left running and it gets quieter and duller until you're out of range.

> **Spotify Radio is now ViceWave.** This repository used to ship the Spotify Radio Kerosene add-on (v0.7). From 1.0 it carries the ViceWave name, and the separate ViceWave repository is folded in here. The add-on file is still `SpotifyRadio.asi`, and your saved Kerosene settings carry over.

## See it in action

[![ViceWave in a car: the player card shows the song while the radio plays it](.github/assets/vicewave-demo.webp)](https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/download/v1.5/ViceWave-1.5-demo.mp4)

Ten seconds of driving with Vice Spotify on. Click it for the full clip (1:24, 720p, 18 MB) with the menu, the radio wheel and getting in and out of the car.

## Download and install

Get **ViceWave v1.7.1** from the [v1.7.1 Release Page](https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/tag/v1.7.1). Both installers include **Kerosene Edition** (`SpotifyRadio.asi`) and **Standalone Edition — No Kerosene** (`ViceWaveStandalone.asi`):

| Installer | Direct Download | VirusTotal | Best For |
|---|---|---|---|
| **GUI Windows Installer (`.msi`)** *(Recommended)* | [ViceWave-1.7.1-Setup.msi](https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/download/v1.7.1/ViceWave-1.7.1-Setup.msi) (19.2 MB) | [0 / 61](https://www.virustotal.com/gui/file/32e357de55353a0cc07543247487350c6947901b4fe005ca96d4996b22c500bb) | Zero Node.js or runtime needed, all-new dark frameless **English / Español** wizard (`ViceWave Setup`), auto-detected PC builds, Install / Update / Uninstall & built-in auto-updater |
| **Kerosene Workshop / Direct Addon (`.zip`)** | [ViceWave-1.7.1-Kerosene-Workshop.zip](https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/download/v1.7.1/ViceWave-1.7.1-Kerosene-Workshop.zip) (19.6 MB) | [0 / 67](https://www.virustotal.com/gui/file/4785b15ffe44331d444f7710e2b132cfd9ac254285ea3095b785b88e5d8cc484) | Clean Kerosene API 1.3 Workshop package (`SpotifyRadio.asi` + `custom-index.dat` + `ViceWaveStation`, no `.bat`/`.msi`) for `kerosene.gg/workshop` & Kerosene's addon installer |
| **Portable `.bat` Installer (`.zip`)** | [ViceWave-1.7.1-win64.zip](https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/download/v1.7.1/ViceWave-1.7.1-win64.zip) (20.3 MB) | [0 / 66](https://www.virustotal.com/gui/file/276baeba63b88bc677a02be871dfd30290494ef12ab5ee6479cd7f4fcb877af1) | Classic `Install ViceWave.bat` or manual drag-and-drop install |

### Option 1: GUI `.msi` Installer (Recommended)

1. Close the game and run **`ViceWave-1.7.1-Setup.msi`** *(if Windows SmartScreen shows "Unknown publisher" on the unsigned `.msi`, click **More info -> Run anyway**)*.
2. **ViceWave Setup** launches automatically on Finish (switch between **English** and **Español** in the top-right).
3. Select your detected build under **On this PC** (auto-detects **VODKA**, **LARP**, **LARP More Better (VISE)**, **SHADDER**, **Kelvaroq (VISE)**, **ZonX**, **VIctory**, **Darner**, **Foxhound**, and **Ocean Drive**), or click **Browse folder...**.
4. Click **Install ViceWave** (or **Update, switch edition, or uninstall** / **Customize station & settings** to manage existing installs).
5. Launch the game and tune to **Vice Spotify**:
   - **Standalone Edition:** Press **`Ctrl + F7`** (keyboard) or **`RB + D-Pad Down`** (controller) to open the animated in-game live editor.
   - **Kerosene Edition:** Open **Kerosene > Addons > ViceWave** and switch on **Enabled**.

### Option 2: Classic `.bat` Installer (`.zip`)

1. Close the game, extract **`ViceWave-1.7.1-win64.zip`**, and run **Install ViceWave.bat**.
2. Paste or drag your game folder and emulator folder; setup auto-detects `mods\` or VISE `plugins\`, backs up old radio add-ons, installs ViceWave + Game Mixer packet index, and patches the WKTT radio icon with a backup.

ViceRPF isn't needed.

### Install by hand

Setup is optional. To skip setup (use your runner's `mods\` folder, or `plugins\` for VISE builds):

1. Move any older radio station `.asi` (Spotify Radio, Larp Radio) out of the target folder.
2. Copy **either** `files\ViceWaveStandalone.asi` (no Kerosene required) **or** `files\SpotifyRadio.asi` (next to `Kerosene.asi`).
3. Copy `files\data\custom-index.lsix` into `<target>\ViceWaveData\` (Standalone) or `<target>\Kerosene\addons\local.pranav.spotify-radio\` (Kerosene) for Game Mixer.
4. Optional: copy the `files\ViceWaveStation` folder into `<target>\` for a custom station name and logo.

By hand you don't get the patched radio-wheel icon (setup changes one game UI file, with a backup).

### Checksums

| File | SHA-256 |
|---|---|
| `ViceWave-1.7.1-Setup.msi` | `32e357de55353a0cc07543247487350c6947901b4fe005ca96d4996b22c500bb` |
| `ViceWave-1.7.1-Kerosene-Workshop.zip` | `4785b15ffe44331d444f7710e2b132cfd9ac254285ea3095b785b88e5d8cc484` |
| `ViceWave-1.7.1-win64.zip` | `276baeba63b88bc677a02be871dfd30290494ef12ab5ee6479cd7f4fcb877af1` |
| `SpotifyRadio.asi` (Kerosene Edition) | `3977f258e40ab165b48b96b8962b3148b0c9cc2feecdc5632263fcdca61dd430` |
| `ViceWaveStandalone.asi` (Standalone Edition) | `4b49309abe58ef91edb38b828b6c244f1bf2b7b3b8dc23cd998487ff87288238` |
| `ViceWaveStudio.exe` | `4fc6da418d29b212f56c5cc60c678a374507bee06f95fa321fb4f52876eb0724` |
| `custom-index.lsix` (Game Mixer packet index) | `168c7aa6f509d99be57b4357eda9532d20d39670937266fb7b17df131b10963c` |

Verify in PowerShell with `Get-FileHash <file>` and compare against `SHA256SUMS.txt` on the release.

## Features

- **A real station.** WKTT's slot becomes **Vice Spotify**, with its own name and logo in every radio wheel. Rename it or swap the logo for your own.
- **Any music source.** **Any Music** follows whatever plays on Windows. Or pick Spotify, Spotifast or TIDAL, or **Local Files** for your own music folder.
- **Plays where the game would.** From the car radio, from a car you left running, from Clef Headphones, or from a Radio in the world, with distance fade, muffling and panning outside the car.
- **The radio controls it.** Turn the radio off and the music pauses; tune back and it carries on.
- **Game Mixer**: your music plays through the car radio's own sound instead of Windows speakers, so the car, the cabin and distance treat it like any station. On by default, with a clean fallback to Windows audio if the packet index is missing.
- **Radio wheel player.** Title, artist, a seek bar and a volume bar under the station name, on a dark panel. Skip, go back, seek and change volume without leaving the wheel.
- **Player card.** An on-screen card with cover art, title and progress: animated or classic, at any position and size, and optionally shrinking into a small pill.
- **Synced lyrics** from `.lrc` files or [LRCLIB](https://lrclib.net), placed and sized where you want them.
- **YouTube imports** straight into your music folder from the in-game menu.
- **Controller and keyboard shortcuts** in and out of the radio wheel.
- **Zero-config audio routing.** **Auto-Route App Audio** (on by default) automatically moves your playing desktop music app to an unused silent Windows output while Vice Spotify plays and restores it on pause or exit.
- **Dynamic album-art theming.** The animated player card and radio wheel seek strip smoothly tint to match the current track's cover art.
- **Gapless & crossfade + mood playlists.** Local Files plays tracks gaplessly with configurable equal-power crossfade (0–10 s), and optional `Chase`, `HighSpeed`, `Rain`, and `Night` subfolders react to gameplay.
- **Setup in one go.** One `.bat` auto-detects VODKA, LARP, LARP More Better, SHADDER, Kelvaroq, VIctory, Darner, Foxhound, and Ocean Drive (both ViceHook `mods\` and VISE `plugins\`), installs what's missing, and keeps your settings.

## Uninstall and logs

The zip has more tools next to setup. They remember the folders you gave setup, so you can press Enter through them.

- **Uninstall ViceWave.bat** removes `SpotifyRadio.asi` and puts the original WKTT icon back from setup's backup. Your settings and the station folder stay for a reinstall.
- **Make ViceWave Log.bat** saves a `ViceWave-log-<date>.txt` on your Desktop: the ViceWave lines from `ViceHook.log`, what's in your mods and plugins folders, the icon state, and whether Spotify or Spotifast is running. Attach it when you open an issue or ask for help.
- **YouTube Sign-in.bat** sets up a YouTube sign-in for imports that YouTube blocks (Firefox or a cookies file).
- **Update Station Artwork.bat** applies a changed station name or logo.

## Where it plays

| Where | How it starts | How it stops |
|---|---|---|
| **Car radio** | Tune the car to Vice Spotify | Turn Off in the wheel, tune away, or get out with the engine off |
| **Car left running** | Get out with the engine on and the radio on Vice Spotify | Engine off, radio off, or walk out of range |
| **Clef Headphones** | Equip them from the Items wheel and tune to Vice Spotify | Turn Off in their wheel, or tune away |
| **Radio prop** | Tune a Radio in the world to Vice Spotify | Its own Turn Off, tuning away, or walking out of range |

Outside a car the sound is placed in the world. It fades with distance, loses its highs as you walk off and pans left or right with the camera. A Radio prop follows its own Low, Medium and High volume prompt, and **Radio Prop Range** (On Foot page) sets how far it carries.

**Play On** (first page) can also start the music on Radio OFF, the ON DEMAND tab, in any vehicle, or only when you press Play. **Pause On Exit** pauses it when you tune away, walk out of range or leave a car with its engine off.

Loading a save straight into a car tuned to WKTT is handled too: ViceWave switches that car's radio off for a moment, takes over the slot, and tunes it back to Vice Spotify.

## Controls

**In the radio wheel**, with Vice Spotify selected:

| Xbox | PlayStation | Keyboard | Action |
|---|---|---|---|
| **B** | Circle | End | Next track |
| **X** | Square | Home | Previous track |
| **Y** | Triangle | | Radio Volume: High, Medium, Low |
| **LT / RT** | L2 / R2 | U / O | Seek back / forward. A light squeeze moves one second, a full press jumps by **Seek Step**. |
| | | Pause | Play / pause |
| | | = / - | Volume up / down by **Volume Step** |

Switch on **Controls Panel** (Radio Wheel page) to see these in the wheel. Controller icons are from [Kenney Input Prompts](https://kenney.nl/assets/input-prompts).

**Out of the wheel**, while ViceWave plays (Shortcuts page):

- **Stick Shortcuts** (on by default): hold the right stick in, then **X** for the previous track, **B** for the next, **A** for Radio Volume.
- **Keyboard Shortcuts**: hold **Ctrl+Alt**, then **Space** plays or pauses, **Left/Right** change tracks, **Up/Down** change Volume. With Local Files, **Page Up/Page Down** seek and **R** toggles repeat.
- **Play / Pause**, **Next** and **Previous** are also on the menu's first page.

**Radio Volume** is how loud ViceWave plays from the car, headphones or a running car. **Volume** is the music app's own volume (or Local Files'), separate from it.

## Radio wheel player

Under the station name, the wheel shows the track's title and artist, a seek bar with elapsed and total time, and a volume bar while Radio Volume changes, all on a dark panel that stays readable over bright scenes. **Seek Strip Y** moves it up or down if a HUD layout shifts the wheel. **Track and Artist** switches the text on or off.

## Player card

The card shows cover art, title, artist, progress and play controls.

- **Show Card**: Off, When Track Changes (5 sec), Always, or Always with the card shrinking to a pill 2 seconds after a change (it opens again for a new track, a pause or a volume change).
- **Card Style**: Animated (slides, fades and morphs into the pill) or Classic.
- **Dynamic Accent Theme**: tints the animated player card and radio wheel seek strip from the track's cover art (on by default).
- **Pill Position**: where the pill sits on the big card, on a 3 × 3 grid.
- **Card X**, **Card Y**, **Card Size** and **Preview Card** to place it.
- **Visualizer** (experimental): bars behind the animated card that move with the music.

## Local Files

Set **Player** to **Local Files** and pick a folder under **Music Library > Music Folder** (setup asks for one too). The library scans subfolders and plays MP3, FLAC, WAV, OGG, M4A/AAC, WMA and MP4 audio. It needs no separate audio device.

- **Shuffle**, **Repeat Current Track** with a **Repeat Count**, and **Remember Position** to resume the last track on the next launch.
- **Crossfade**: gapless playback by default, or equal-power crossfade (0–10 s) between tracks.
- **Mood Playlists**: drop tracks into `Chase`, `HighSpeed`, `Rain`, or `Night` subfolders and switch on **Mood Playlists** so ViceWave switches automatically during chases, high-speed driving, storms, or night cruising.
- **Level Tracks** evens out loudness to the **Loudness Target** (in LUFS).
- **Radio Clock**: songs keep moving while you're tuned away, like a real station (with Pause On Exit off).
- Put `cover.jpg` or `folder.png` in an album folder to show it on the player card.
- **Move Current Track** then **Confirm Move** takes a track out of the library into a `removed-music` folder. Nothing is deleted.

## Lyrics

Switch on **Synced Lyrics** (Lyrics page). A UTF-8 `.lrc` file with the same name as the track, beside it, is used first. With **Find Lyrics Online**, ViceWave asks [LRCLIB](https://lrclib.net) for the rest, sending the track's title, artist and length. YouTube-style titles ("Artist - Song (Official Video) [id]") are cleaned up before the lookup, and a search fallback only takes a match within 3 seconds of the track's length. **Lyrics X**, **Lyrics Y** and **Lyrics Size** place them on screen. Found lyrics are cached.

## Import music

Open **Import Music**, paste a single YouTube or YouTube Music track URL and choose **Download to Music Folder**. Completed MP3s go in the music folder's `Online` subfolder and appear in Local Files on their own. **Cancel Download** stops it, and **Download Status** says what happened, including why a download failed (YouTube refused it, a sign-in is needed, the video is unavailable, a timeout, or the file is too big).

Setup checks [yt-dlp](https://github.com/yt-dlp/yt-dlp/releases) and [FFmpeg](https://ffmpeg.org/download.html) before installing the add-on. Copies on Windows PATH or in `<build>\ViceWaveTools` are reused. Restart the launcher after changing PATH.

If YouTube asks for a sign-in (a bot check or an age-restricted video), run **YouTube Sign-in.bat**. Chrome and Edge lock their cookies, so sign in with Firefox, or save a youtube.com cookies file. A spare Google account is safer.

**Import Playlist** (experimental) downloads a playlist up to **Playlist Track Limit** tracks.

## Audio routing

For the music to come out of the car instead of your speakers, ViceWave captures the app and plays it through the game's audio or its own spatialized output.

With **Auto-Route App Audio** enabled (on by default on the first page), ViceWave automatically moves your active music app (Spotify, Spotifast, Chrome, Edge, Firefox, VLC, TIDAL...) to an unused Windows output device while Vice Spotify plays, then restores it to its original output on pause, exit, or unload. No manual Volume Mixer setup is required as long as Windows has a second output device (such as a second monitor audio device, virtual cable, or secondary sound device).

Prefer to route it yourself? Switch **Auto-Route App Audio** off, open Windows **Volume mixer**, send your music app to an output you're not listening to (keep the app unmuted), and leave the game on your normal speakers or headphones. **Now Playing** shows what plays. Local Files needs none of this.

## Custom station name and artwork

Edit `ViceWaveStation/station.ini` and replace `ViceWaveStation/logo.png` before first setup. The template ships with **Vice Spotify** and the original ViceWave logo. Setup copies the files into the selected build's `mods/ViceWaveStation` folder. Updates reuse the installed copies.

For an existing installation, close the game and edit the files under `mods/ViceWaveStation`. The add-on reads the name on launch. Run **Update Station Artwork.bat** to apply a changed PNG to WKTT. Use a square 256 × 256 PNG for best results. The artwork is shared by builds using the same game folder.

## Menu

Everything lives in **Kerosene > Addons > ViceWave** and is saved by Kerosene. The first page has what you use every drive; the rest sits on its own pages. Settings from 1.0 move to their new page on their own.

| Page | What's on it |
|---|---|
| **ViceWave** (first page) | Now Playing, Play / Pause, Next, Previous, **Enabled** (off until you switch it on), **Play On**, **Player**, **Pause On Exit**, **Game Mixer**, **Auto-Route App Audio**, **Radio Volume**, **Volume** |
| **Player Card** | Show Card, Card Style, Dynamic Accent Theme, Pill Position, Card X, Card Y, Card Size, Preview Card |
| **Lyrics** | Synced Lyrics, Find Lyrics Online, Lyrics X, Lyrics Y, Lyrics Size |
| **Radio Wheel** | Wheel Controls (which prompts to show), Controls Panel, Track and Artist, Seek Strip, Seek Strip Y, Trigger Seeking, Seek Step |
| **Shortcuts** | Stick Shortcuts, Keyboard Shortcuts, Volume Step, Pause When Unfocused |
| **Music Library** | Music Folder, Library Status, Shuffle, Crossfade, Mood Playlists, Remember Position, Radio Clock, Level Tracks, Loudness Target, Repeat Count, Repeat Current Track, Move Current Track |
| **Import Music** | Track Link, Download to Music Folder, Cancel Download, Download Status, Import Playlist, Playlist Track Limit |
| **On Foot** | Clef Headphones, Radio Prop, Radio Prop Range, Forget Radio Prop |
| **Experimental** | Visualizer, Sync Plex, Sync Subsonic |

## Experimental

Items tagged **EXP** in the menu are untested or only partly tested. Switch them off if anything misbehaves.

- **Visualizer**: bars behind the animated player card.
- **Import Playlist**: playlist downloads, up to a track limit.
- **Sync Plex** and **Sync Subsonic** cache server tracks into the Music Folder, using Node.js and `server-library.mjs` next to the add-on. Put `plex.json` (`server`, `token`, and `playlistId` or `sectionId`) or `subsonic.json` (`server`, `username`, `password`, optional `playlistId`, `shuffle`, `bitrate`) in ViceWave's private Kerosene data folder. Both accept `cacheMiB` (default 2048). Keep these files private.

## Game Mixer

**Game Mixer** (first page, under **Car Radio**, on by default) plays your music through the car radio's own audio instead of Windows speakers: the car radio switches it on and off, and distance and the cabin sound like any station. Setup installs the full packet index (`custom-index.lsix`, packet fingerprints only, no audio). If the index is missing, ViceWave falls back cleanly to Windows audio output without playing the stock carrier audio. For desktop app audio the app still has to play on a separate silent output; Local Files needs nothing. Changing the Game Mixer toggle takes effect after a restart.

## What's new in 1.6

- **Multi-runner support + auto-detecting setup**: VODKA, LARP, LARP More Better (both ViceHook `bin\mods` and VISE `bin\plugins`), SHADDER (`engine\mods`), Kelvaroq (both VISE `vise-kelvaroq\plugins` and standalone `mods`), plus VIctory, Darner, Foxhound, and Ocean Drive. Paste or drag your build folder (or runner `.exe`) into `Install ViceWave.bat` and setup detects the exact layout, installs Kerosene `0.14.2-alpha` into the right spot, and patches cleanly.
- **Dynamic WKTT detection + runner detour support**: dynamically locates WKTT across unlocked stations (fixing saves and VISE custom-radio setups where slot order shifts) and accepts runner inline detours on the game's lock functions (`LARP_LOCK_SHARD` / `SysDependency futex` on LARP More Better, SHADDER, and `vodka-rdna`).
- **Zero-config Windows per-app auto-routing**: **Auto-Route App Audio** (on by default) automatically moves your playing music app to a silent Windows output while Vice Spotify plays and restores it on pause or exit.
- **Dynamic album-art accent theming**: the animated player card and radio wheel seek strip smoothly tint to match the current track's album cover.
- **Local Files gapless & equal-power crossfade**: zero-gap transitions and configurable 0–10 s crossfade under **Music Library > Crossfade**.
- **Gameplay-reactive mood playlists**: optional `Chase`, `HighSpeed`, `Rain`, and `Night` subfolders under **Music Library > Mood Playlists**.
- **VISE log support**: **Make ViceWave Log.bat** now reads both `ViceHook.log` and VISE's `vise.log`.

## What's new in 1.5

- **Local Files**: your own music folder, with shuffle, loudness leveling, repeat, cover art and synced lyrics.
- **YouTube imports** with clear failure messages and an optional sign-in.
- **Any Music** is the default player: whatever plays on Windows.
- **Radio Volume** (High, Medium, Low) with Y in the wheel, and **stick shortcuts** outside it.
- A **radio wheel player** with title, artist, seek bar and volume bar on a dark panel.
- **Show Card: Always, pill after 2 sec**, a **Pill Position** grid, and the animated card style.
- **Lyrics** looked up online, for downloaded songs too.
- **A cleaner menu**: grouped into pages, untested features tagged EXP.
- **Game Mixer**: music through the car radio's own sound (on by default), with live stream ownership, drift control, clean fallback, and a full packet index installed by setup.
- **Setup** checks and installs what's missing before installing ViceWave, keeps only the `.bat` tools at the top of the zip, and updates over 1.0 with your settings kept.
- Fixes: the wheel controls work when the game window isn't focused, the volume is found on every audio output, and saves that haven't unlocked all stations still get Vice Spotify.

## What changed from Spotify Radio 0.7

- The WKTT slot becomes **Vice Spotify**, with the ViceWave icon and its own name in every radio wheel.
- The radio wheel's Turn On and Turn Off start and stop the music, read from the car's own receiver.
- Clef Headphones and Radio props in the world work as listening devices, with distance fade, muffling and panning.
- A car left running keeps playing outside until the engine goes off.
- Music is routed into the game when the app sits on a separate output.
- Radio wheel buttons replace the right stick and d-pad controls.
- The installer finds your build and moves old station add-ons to a backup.

## Requirements

- Windows 10 or 11, x64. WinGet installs missing Windows tools, or you can install the prerequisites separately.
- A runner with ViceHook and [Kerosene](https://github.com/ACDevkit/Kerosene) 0.14.2-alpha (setup can install it).
- Any app that shows in Windows' media controls: Spotify, Spotifast, a browser tab, VLC.

Tested on VODKA, LARP More Better (VISE), SHADDER, and Kelvaroq (VISE) with Kerosene and ViceHook/VISE. Other Kerosene builds (LARP, VIctory, Darner, Foxhound, Ocean Drive) are auto-detected too. ViceWave checks the game code it reads before using it, and turns a feature off rather than guessing when something doesn't match. If something misbehaves, run **Make ViceWave Log.bat** and attach the file it saves to an issue.

## Build

Run `src\build.bat` with the Visual Studio C++ tools installed. Set `VICEHOOK_SDK` to the ViceHook SDK folder and add Kerosene's `include` folder to the compiler path if they aren't next to the repository. Tests: `node --test tests/installer.test.mjs`, and compile `tests/listening.cpp` with any C++17 compiler.

## Credits

- **Alex Guale Muñoz** for [Spotify Radio](https://github.com/alexguale0508/LARP-SpotifyRadio), where the WKTT station takeover and the radio receiver findings this builds on come from.
- **SardineCat** for the on-foot headgear and portable radio research in LARP-SpotifyRadio.
- **kunaiss** for the [custom radio mod](https://github.com/kunaiss/GTA-6-Custom-Radio-Station), and **mastersword64** for the [original FM mod](https://github.com/mastersword64/GTA6-FM), the mod it's built on: their packet-index approach is what Game Mixer's recognition is modelled on. The `custom-index.lsix` ViceWave ships is generated by its own `tools/build_index.py` (packet fingerprints only, no audio).
- [Kerosene](https://github.com/ACDevkit/Kerosene) for the add-on menu, and ViceHook and [VISE](https://github.com/letilav0/VISE) for the runtime.

Spotify is a trademark of Spotify AB. ViceWave isn't affiliated with or endorsed by Spotify, and the release contains no game files.

## License

[GPL-3.0-or-later](LICENSE).
