<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/assets/vicewave-hero-dark.svg">
    <img src=".github/assets/vicewave-hero-light.svg" width="620" alt="ViceWave">
  </picture>
</p>

<p align="center">
  <a href="https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/tag/v1.5"><img src="https://img.shields.io/badge/download-v1.5-f2f4f6?style=for-the-badge" alt="Download ViceWave v1.5"></a>
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-3C8D72" alt="GPL-3.0 license"></a>
  <a href="#download-and-install"><img src="https://img.shields.io/badge/Windows-x64-4d8edb" alt="Windows x64"></a>
  <a href="#requirements"><img src="https://img.shields.io/badge/Kerosene-ViceHook-6c647a" alt="Kerosene on ViceHook"></a>
</p>

<p align="center">
  <a href="#download-and-install">Install</a> ·
  <a href="#where-it-plays">Where it plays</a> ·
  <a href="#radio-wheel-controls">Controls</a> ·
  <a href="#audio-routing">Audio routing</a> ·
  <a href="#settings">Settings</a> ·
  <a href="#build">Build</a> ·
  <a href="#credits">Credits</a>
</p>

ViceWave puts your own music on a real radio station in GTA VI. Play Spotify, Spotifast, a YouTube tab or any music app on your PC, tune to **Vice Spotify** in the radio wheel, and the song comes out of the car, your Clef headphones or a Radio you tuned on the street. Switch the radio off in the wheel and it pauses. Walk away from a car you left running and it gets quieter and duller until you're out of range.

> **Spotify Radio is now ViceWave.** This repository used to ship the Spotify Radio Kerosene add-on (v0.7). From 1.0 it carries the ViceWave name, and the separate ViceWave repository is folded in here. The add-on file is still `SpotifyRadio.asi`, and your saved Kerosene settings carry over.

## Download and install

Get `ViceWave-1.5.0-win64.zip` from [ViceWave v1.5](https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/tag/v1.5). `SHA256SUMS.txt` covers it. Updating from 1.0 works the same way: run the new setup over it, your settings and station artwork stay.

1. Close the game. Extract the whole zip. The top folder holds only the `.bat` tools; everything they use is in `files`.
2. Double-click **Install ViceWave.bat**. It runs the setup in a terminal with the copy of Node.js in the zip, so nothing else needs installing. If Windows shows a SmartScreen warning, press More info, then Run anyway.
3. Paste your game folder and your build folder (VODKA or another Kerosene build), or press Enter to reuse the ones from last time. Setup finds `game_scarlett_master.exe`, `ViceHook.dll` and `Kerosene.asi` on its own.
4. No Kerosene in that build, or an older one? Setup offers to install Kerosene 0.14.0-alpha (with ViceHook) from the zip, using Kerosene's own installer.
5. Confirm. Setup copies `SpotifyRadio.asi` into `mods`, puts the ViceWave icon on the WKTT slot of the radio wheel (the original icon is kept as a backup), copies the import tools (yt-dlp, FFmpeg, Node) into `<build>\ViceWaveTools`, and asks for your music folder.
6. Start the game, open **Kerosene > Addons > ViceWave**, switch on **Enabled**, and tune any radio to **Vice Spotify**.

ViceRPF isn't needed.

## Uninstall and logs

The zip has more tools next to setup. They remember the folders you gave setup, so you can press Enter through them.

- **Uninstall ViceWave.bat** removes `SpotifyRadio.asi` and puts the original WKTT icon back from setup's backup.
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

Outside a car the sound is placed in the world. It fades with distance, loses its highs as you walk off and pans left or right with the camera. A Radio prop follows its own Low, Medium and High volume prompt.

Loading a save straight into a car tuned to WKTT is handled too: ViceWave switches that car's radio off for a moment, takes over the slot, and tunes it back to Vice Spotify.

## Radio wheel controls

With a radio wheel open on Vice Spotify while it plays:

| Button | Action |
|---|---|
| **B** | Next track |
| **X** | Previous track |
| **Y** | Volume High, Medium, Low (car and headphones) |

Play / Pause, Next, Previous, **Radio Volume** (the same High, Medium and Low as Y) and the player's own Windows **Volume** are also on the first page of the Kerosene menu.

## Audio routing

ViceWave can capture a desktop app and play the audio through its XAudio2 output. To avoid hearing two copies:

1. Open Windows **Volume mixer**.
2. Send your music app (Spotify, Spotifast, Chrome, Edge, Firefox, VLC...) to an output you're not listening to (a second device, a virtual cable, a muted monitor) and keep the app unmuted.
3. Leave the game on your normal speakers or headphones.

ViceWave finds that output, captures the app from it and applies the add-on’s radio behavior. **Now Playing** on the menu's first page shows what plays. If you skip this step, playback control still works and the music plays normally through Windows.

## Local music

**Player** starts on **Any Music**, which follows whatever plays on Windows. To play your own files instead, open **Kerosene > Addons > ViceWave**, set **Player** to **Local Files**, and enter a folder under **Music Library**. Tune to **Vice Spotify** to listen. The library scans subfolders and supports MP3, FLAC, WAV, OGG, M4A/AAC, WMA and MP4 audio. It plays through the default Windows output and requires no separate audio device.

- Place `cover.jpg` or `folder.png` in an album folder to show it on the player card.
- **Lyrics > Synced Lyrics** shows timed lyrics: from a UTF-8 `.lrc` file with the same basename as the track, or, with **Find Lyrics Online**, from [LRCLIB](https://lrclib.net). YouTube-style titles ("Artist - Song (Official Video)") are cleaned up before the lookup.
- Under **Shortcuts**, enable **Keyboard Shortcuts** to use **Ctrl+Alt** with **Space** for play/pause, **Left/Right** for tracks, or **Up/Down** for volume. With Local Files, **Page Up/Page Down** seek ten seconds and **R** toggles repeat.

## Import music

Open **ViceWave > Import Music**, paste a single YouTube or YouTube Music track URL and choose **Download to Music Folder**. Completed MP3s go in the music folder's `Online` subfolder and appear in Local Files after a rescan.

Setup puts `yt-dlp.exe`, FFmpeg and Node.js in `<build>\ViceWaveTools`, so imports need nothing else. When an import fails, **Download Status** says why. Local Files works without those tools.

**Import Playlist** (experimental) downloads up to the configured track limit. **Sync Plex** and **Sync Subsonic** (experimental, on the Experimental page) cache server tracks into the Music Folder and use Node.js plus the bundled `server-library.mjs` next to the add-on. Put the relevant JSON file in ViceWave's private Kerosene data folder:

- `plex.json` accepts `server`, `token`, and either `playlistId` or `sectionId`.
- `subsonic.json` accepts `server`, `username`, `password`, and optional `playlistId`, `shuffle`, and `bitrate`.
- Both accept `cacheMiB` (default 2048) and stop when the cache is full. Keep these configuration files private.

## Radio wheel

- The wheel shows the title and artist on a dark seek strip under the station name. Adjust **Seek Strip Y** if a HUD layout shifts the wheel. Tap or hold **U/O**, or use **LT/RT** (**L2/R2**) on sources that support seeking. Keyboard steps and light trigger presses move one second. A full trigger press uses the configured seek step.
- Enable **Controls Panel** to show the keyboard, Xbox and PlayStation bindings. Controller icons are from [Kenney Input Prompts](https://kenney.nl/assets/input-prompts).
- **B** skips, **X** goes back, and **Y** steps Radio Volume (High, Medium, Low). Out of the wheel, hold the **right stick** in and press **X** (previous), **B** (next) or **A** (Radio Volume). The matching PlayStation buttons are Circle, Square, and Triangle.
- **Game Mixer** (Experimental page) plays the music through the game's own car radio sound instead of your speakers. It needs a packet index (`custom-index.lsix`) this release doesn't ship, so leave it off.
- TIDAL is available under **Player**. Start playback in the desktop app before tuning in.

## Custom station name and artwork

Edit `ViceWaveStation/station.ini` and replace `ViceWaveStation/logo.png` before first setup. The template ships with **Vice Spotify** and the original ViceWave logo. Setup copies the files into the selected build's `mods/ViceWaveStation` folder. Updates reuse the installed copies.

For an existing installation, close the game and edit the files under `mods/ViceWaveStation`. The add-on reads the name on launch. Run **Update Station Artwork.bat** to apply a changed PNG to WKTT. Use a square 256 × 256 PNG for best results. The artwork is shared by builds using the same game folder.

## Settings

Everything lives in **Kerosene > Addons > ViceWave** and is saved by Kerosene. The first page has what you use every drive; the rest sits on its own pages. Settings from 1.0 carry over to their new page.

| Page | What's on it |
|---|---|
| **ViceWave** (first page) | Now Playing, Play / Pause, Next, Previous, **Enabled**, **Play On**, **Player**, **Pause On Exit**, **Radio Volume**, **Volume** |
| **Player Card** | Show Card (Off, When Track Changes, Always, Always with a pill after 2 sec), Card Style, Pill Position, Card X, Card Y, Card Size, Preview |
| **Lyrics** | Synced Lyrics, Find Lyrics Online, position and size |
| **Radio Wheel** | Wheel Controls, Controls Panel, Track and Artist, Seek Strip, Seek Strip Y, Trigger Seeking, Seek Step |
| **Shortcuts** | Stick Shortcuts, Keyboard Shortcuts, Volume Step, Pause When Unfocused |
| **Music Library** | Music Folder, Shuffle, Remember Position, Radio Clock, Level Tracks, Loudness Target, Repeat |
| **Import Music** | Track Link, Download, Cancel, Download Status, Import Playlist (experimental) |
| **On Foot** | Clef Headphones, Radio Prop, Radio Prop Range |
| **Experimental** | Game Mixer, Visualizer, Sync Plex, Sync Subsonic (tagged EXP: untested) |

## What's new in 1.5

- **Local Files**: your own music folder, with shuffle, loudness leveling, repeat, cover art and synced lyrics.
- **YouTube imports** with bundled yt-dlp, FFmpeg and Node, clear failure messages and an optional sign-in.
- **Any Music** is the default player: whatever plays on Windows.
- **Radio Volume** (High, Medium, Low) with Y in the wheel, and **stick shortcuts** outside it: hold the right stick, then X, B or A.
- A **seek strip** with title, artist and a volume bar in the radio wheel, on a dark panel that reads over bright scenes.
- **Show Card: Always, pill after 2 sec**, a **Pill Position** grid, and the animated card style.
- **Lyrics** looked up online for downloaded songs too.
- **A cleaner menu**: everything grouped into pages, untested features tagged EXP.
- **Setup** bundles Kerosene 0.14, keeps only the `.bat` tools at the top of the zip, and updates over 1.0 with your settings kept.
- Fixes: the wheel controls work when the game window isn't focused, the volume is found on every audio output, and saves that haven't unlocked all stations still get Vice Spotify.

## What changed from Spotify Radio 0.7

- The WKTT slot becomes **Vice Spotify**, with the ViceWave icon and its own name in every radio wheel.
- The radio wheel's Turn On and Turn Off now start and stop the music, read from the car's own receiver.
- Clef Headphones and Radio props in the world work as listening devices, with distance fade, muffling and panning.
- A car left running keeps playing outside until the engine goes off.
- Music is routed into the game when the app sits on a separate output.
- Radio wheel buttons B, X and Y replace the right stick and d-pad controls.
- The installer finds your build, moves old station add-ons to a backup, and needs no Node.js install.

## Requirements

- Windows 10 or 11, x64.
- GTA VI Xbox build 1.0.2.1 on a runner with ViceHook and [Kerosene](https://github.com/ACDevkit/Kerosene) 0.14.0-alpha (setup can install it).
- Any app that shows in Windows' media controls: Spotify, Spotifast, a browser tab, VLC. It plays in the game once it sits on a separate output.

Tested on VODKA with VISE 0.9.0 and Kerosene 0.14.0-alpha. Other Kerosene builds should work but haven't been tried. ViceWave checks the game code it reads before using it, and turns a feature off rather than guessing when something doesn't match. If something misbehaves, run **Make ViceWave Log.bat** and attach the file it saves to an issue.

## Build

Run `src\build.bat` with the Visual Studio C++ tools installed. Set `VICEHOOK_SDK` to the ViceHook SDK folder and add Kerosene's `include` folder to the compiler path if they aren't next to the repository. Tests: `node --test tests/installer.test.mjs`, and compile `tests/listening.cpp` with any C++17 compiler.

## Credits

- **Alex Guale Muñoz** for [Spotify Radio](https://github.com/alexguale0508/LARP-SpotifyRadio), where the WKTT station takeover and the radio receiver findings this builds on come from.
- **SardineCat** for the on-foot headgear and portable radio research in LARP-SpotifyRadio.
- [Kerosene](https://github.com/ACDevkit/Kerosene) for the add-on menu, and ViceHook and [VISE](https://github.com/letilav0/VISE) for the runtime.

Spotify is a trademark of Spotify AB. ViceWave isn't affiliated with or endorsed by Spotify or Rockstar Games, and the release contains no game files.

## License

[GPL-3.0-or-later](LICENSE).
