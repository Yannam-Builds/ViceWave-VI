# Spotify Radio

A [Kerosene](https://github.com/ACDevkit/Kerosene) addon for GTA VI on larp and Vodka: your PC's music plays in your car.

![The player card in game](docs/screenshot.png)

Switch the car radio off and whatever you play on Windows starts: Spotify, Spotifast, a YouTube tab, VLC, anything that shows in Windows' media controls. Tune to a station or get out and it pauses. Or start it with a button in any car.

The addon needs no account or setup of its own: it controls the player you already have open, through Windows. It never touches the game's audio and doesn't connect to the internet.

## Features

- Plays when the car radio is off, pauses on a station or when you get out
- Pad controls in any car: hold the right stick in, then d-pad **up** play / pause, **right** next, **left** previous. The game doesn't see the d-pad while you hold it, so no indicator, phone or menu opens.
- A player card with the cover, title, artist and progress, over a blurred copy of the cover
- Card position, size and visibility set from the menu, with a preview
- The player's own volume from the menu
- Other triggers if you prefer: the radio's ON DEMAND tab, any vehicle, or the button only

## Requirements

- GTA VI 1.0.2.1 on larp, or a larp fork Kerosene supports (Larp-Pre, Vodka...)
- Kerosene 0.10.1-alpha or newer
- Windows 10 or 11

## Install

1. Download the zip from [Releases](../../releases) and check its SHA-256 against `SHA256SUMS.txt`.
2. Close the game.
3. Copy `SpotifyRadio.asi` into the `mods` folder, next to `Kerosene.asi` (`larp\mods\` or `vodka\mods\`).
4. Start the game, open Kerosene (F5 on larp, F4 on Vodka, or RB + d-pad left) and go to **Addons > Spotify Radio > Enabled**.
5. Open your player, get in a car and switch the radio off, or hold the right stick in and press d-pad up.

## Which player

| | Memory | Account | Setup |
|---|---|---|---|
| **[Spotifast](https://github.com/crmne/spotifast)** (recommended for most PCs) | about 100-250 MB | Premium needed to play | One-time: your own Spotify Client ID ([guide](https://spotifast.rocks)) |
| **Spotify desktop app** (high-end PCs, or Spotify Free) | 600 MB to over 1 GB | Free or Premium | None |

Anything else in Windows' media controls works too: YouTube in a browser, VLC, Apple Music... Keep **Player** on *Any App* for those.

## Settings

**Car Radio**

| Setting | What it does |
|---|---|
| Enabled | Off by default. Nothing is controlled until it's on. |
| Play On | **Radio OFF** (default): plays when the radio is off. **ON DEMAND**: the same with the radio's ON DEMAND tab. **Any Vehicle**: every car. **Button Only**: only when you press play. |
| Player | Any App, or only Spotify (desktop), or only Spotifast. |
| Pad Buttons | Right Stick + D-pad (default), A / X while your music plays, or Off. |
| Pause On Exit | Pauses when you get out or tune to a station. On by default. |

**Player Card**: Show Card (Off / Auto / Always), Position, Move Right, Move Down, Size, Preview Card.

**Controls**: Play / Pause, Next, Previous, Volume.

## What it touches

- Windows' media controls (the ones your keyboard's media keys use), to play, pause and skip, and to read the title, cover and position.
- The chosen app's volume in Windows' volume mixer, only when you change it.
- `%TEMP%\SpotifyRadio`: covers and button images for the card, cleared each start.

## Uninstall

Delete `mods\SpotifyRadio.asi`. To forget its settings too, delete `mods\Kerosene\addons\local.pranav.spotify-radio`.

## Troubleshooting

- **Not under Addons**: check `mods\ViceHook.log` for `plugin SpotifyRadio.asi loaded`.
- **Nothing plays**: is Enabled on and the radio off? **Now > Playing** in the menu shows which app it found. "Nothing to control" means no app is in Windows' media controls yet; start a song once by hand.
- **Pad buttons do nothing**: they need the ViceHook that ships with Kerosene 0.10.1. With an older one the log says "pad buttons are off"; the menu controls still work.
- **No cover**: some apps and browser tabs don't give Windows a cover. The card stays dark for those.

## Limits

- The ON DEMAND option looks for radio station 140, its number on game version 1.0.2.1. The default and the buttons don't depend on it.
- The card is drawn over the game, not inside the radio screen.
- ViceHook can't free images, so up to 64 tracks a session get their cover.

## Building

The source is in `src/`. Put the folder in Kerosene's repository as `examples\spotify-radio` and run `build.bat` (Visual Studio 2022 with the C++ workload). It builds against Kerosene's addon header and the ViceHook SDK in that repository.

## Licence

MIT, see [LICENSE](LICENSE).

Spotify Radio is not made by or connected with Spotify, Rockstar Games or the Kerosene authors. "Spotify" is a trademark of Spotify AB, used here only to say which app the addon controls.
