<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/assets/vicewave-hero-dark.svg">
    <img src=".github/assets/vicewave-hero-light.svg" width="620" alt="ViceWave">
  </picture>
</p>

<p align="center">
  <a href="https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/tag/v1.0"><img src="https://img.shields.io/badge/download-v1.0-f2f4f6?style=for-the-badge" alt="Download ViceWave v1.0"></a>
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

Get `ViceWave-1.0.zip` from [ViceWave v1.0](https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/tag/v1.0). `SHA256SUMS.txt` covers it.

1. Close the game. Extract the whole zip and double-click **Install ViceWave.bat**. It runs the setup in a terminal with the copy of Node.js in the zip, so nothing else needs installing. If Windows shows a SmartScreen warning, press More info, then Run anyway.
2. Paste your game folder and your build folder (VODKA or another Kerosene build). Setup finds `game_scarlett_master.exe`, `ViceHook.dll` and `Kerosene.asi` on its own.
3. If an older Spotify Radio or ViceWave station add-on is installed, setup lists it and asks to move it to a backup folder. Nothing is deleted.
4. Confirm. Setup copies `SpotifyRadio.asi` into `mods` and puts the ViceWave icon on the WKTT slot of the radio wheel. The original icon file is kept as a backup.
5. Start the game, open **Kerosene > Addons > ViceWave**, switch on **Enabled**, and tune any radio to **Vice Spotify**.

ViceRPF isn't needed.

## Uninstall and logs

The zip has two more tools next to setup. Both remember the folders you gave setup, so you can press Enter through them.

- **Uninstall ViceWave.bat** removes `SpotifyRadio.asi` and puts the original WKTT icon back from setup's backup.
- **Make ViceWave Log.bat** saves a `ViceWave-log-<date>.txt` on your Desktop: the ViceWave lines from `ViceHook.log`, what's in your mods and plugins folders, the icon state, and whether Spotify or Spotifast is running. Attach it when you open an issue or ask for help.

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

Play / Pause, Next, Previous and the player's own Windows volume are also in the Kerosene menu under **Controls**.

## Audio routing

ViceWave plays the music through the game's side of your speakers. To hear it only from the radio, and not twice:

1. Open Windows **Volume mixer**.
2. Send your music app (Spotify, Spotifast, Chrome, Edge, Firefox, VLC...) to an output you're not listening to (a second device, a virtual cable, a muted monitor) and keep the app unmuted.
3. Leave the game on your normal speakers or headphones.

ViceWave finds that output, captures the app from it and plays it in the game. Check **Kerosene > ViceWave > Now > Audio Route** for *Routed audio playing*. If you skip this step, playback control still works and the music plays normally through Windows.

## Settings

Everything lives in **Kerosene > Addons > ViceWave** and is saved by Kerosene.

| Setting | What it does |
|---|---|
| **Enabled** | Off by default. Nothing is touched until you switch it on. |
| **Play On** | Vice Spotify (default), Radio OFF, ON DEMAND, Any Vehicle, or Button Only. |
| **Player** | Any App, Spotify desktop only, or Spotifast only. |
| **Pause On Exit** | Pause when you tune away, walk out of range, or leave a car with its engine off. On by default. |
| **Radio Prop Range** | How far a Radio prop or a running car carries, 5 to 100 m. |
| **Show Card** | Always, Off, or When Track Changes (5 sec). |
| **Card X, Card Y, Card Size** | Where the player card sits and how big it is. Previews while you adjust. |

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
- GTA VI Xbox build 1.0.2.1 on a runner with ViceHook and [Kerosene](https://github.com/ACDevkit/Kerosene) (tested with 0.13.0-alpha).
- Any app that shows in Windows' media controls: Spotify, Spotifast, a browser tab, VLC. It plays in the game once it sits on a separate output.

Tested on VODKA 0.7.7 with VISE 0.7.0 and Kerosene 0.13.0-alpha. Other Kerosene builds should work but haven't been tried. ViceWave checks the game code it reads before using it, and turns a feature off rather than guessing when something doesn't match. If something misbehaves, run **Make ViceWave Log.bat** and attach the file it saves to an issue.

## Build

Run `src\build.bat` with the Visual Studio C++ tools installed. Set `VICEHOOK_SDK` to the ViceHook SDK folder and add Kerosene's `include` folder to the compiler path if they aren't next to the repository. Tests: `node --test tests/installer.test.mjs`, and compile `tests/listening.cpp` with any C++17 compiler.

## Credits

- **Alex Guale Muñoz** for [Spotify Radio](https://github.com/alexguale0508/LARP-SpotifyRadio), where the WKTT station takeover and the radio receiver findings this builds on come from.
- **SardineCat** for the on-foot headgear and portable radio research in LARP-SpotifyRadio.
- [Kerosene](https://github.com/ACDevkit/Kerosene) for the add-on menu, and ViceHook and [VISE](https://github.com/letilav0/VISE) for the runtime.

Spotify is a trademark of Spotify AB. ViceWave isn't affiliated with or endorsed by Spotify or Rockstar Games, and the release contains no game files.

## License

[GPL-3.0-or-later](LICENSE).
