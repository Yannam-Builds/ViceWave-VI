# Guide

[Back to the README](../README.md)

- [Suspect](#suspect)
- [Phone app](#phone-app)
- [Where it plays](#where-it-plays)
- [Controls](#controls)
- [Radio wheel player](#radio-wheel-player)
- [Player card](#player-card)
- [Lyrics](#lyrics)
- [Local Files](#local-files)
- [Import music](#import-music)
- [Audio routing](#audio-routing)
- [Game Mixer](#game-mixer)
- [Custom station name and artwork](#custom-station-name-and-artwork)

## Suspect

Select the launcher or `%LOCALAPPDATA%\Suspect` in Setup. Close both engines first. The launcher can stay open.

- **Suspect (both engines)** uses the shared `mods\` folder. Choose Kerosene if you use it, otherwise choose Standalone with ViceHook. Download tools go in `%LOCALAPPDATA%\Suspect\ViceWaveTools`.
- **Suspect Native with VISE** uses `native\native\plugins\`. **Suspect Classic with VISE** uses `versions\v*\plugins\`. Choose the VISE edition for the engine you play. Its `ViceWaveTools` folder sits beside `plugins`. Setup skips engines where `xinput1_4.dll.off` means VISE is off.

Native plays music through the car's own radio. On some VISE setups the station replaces WKTT. The VISE edition needs VISE's ViceHook.dll bridge beside vise_core.dll or in compat or plugins. Use VISE setup if the loader or bridge needs repair.

## Phone app

Open the phone and pick the **ViceWave** tile. The d-pad moves, **A** picks, **B** goes back, and left and right or **LB** and **RB** change tabs. On a keyboard: arrows, Enter and Backspace.

| Tab | What it does |
|---|---|
| **Playing** | Cover, seek bar, shuffle, repeat, volume, and whether it plays from the phone or the boombox. Press up from the play buttons to seek |
| **Library** | Songs, artists, albums and playlists from your music folder, **Search YouTube** and **Add a link** |
| **Queue** | What comes next. Pick a song to jump to it |
| **Lyrics** | The whole song, following along |
| **Apps** | Local Files or any app with sound on your PC, and **Settings** |

**Search YouTube:** pick **Search YouTube** in Library and type a song or an artist on your keyboard, or pick **Phone keyboard** and use the arrow keys or a controller. Left and right on the search box switch between songs, videos, albums, artists and playlists. A song plays a few seconds after you pick it, without being saved. Pick it again while it plays to save it, or open an album or playlist and pick **Save all**. If you close the game, saving goes on the next time.

After a searched song, similar ones play. Songs from music videos skip the parts that aren't music. Both have a switch under **Settings > Music** and on the menu's **Music Library** page. Search needs the same tools as [downloads](#import-music).

**Playlists:** every folder in your music folder is a playlist, with the songs of the folders in it, in the order of their file names. Folders inside a folder are playlists of their own too.

**Add a link:** copy a YouTube link on your PC, then pick **Paste link** for that song or **Paste playlist** for the whole list. A Spotify link plays in Spotifast if it's open.

**Headphones:** your character puts on Clef headphones or earbuds when you play from the phone. They come off when you unequip them or pause on the phone. If you're wearing your own, those are used instead. Change the style and color, or turn it off, under **Settings > Headphones and boombox**.

![Adding a link, the settings, the lyrics settings, and the headphones and boombox settings](images/phone-settings.webp)

## Where it plays

| Where | How it starts | How it stops |
|---|---|---|
| **Car radio** | Tune the car to Vice Spotify | Turn Off in the wheel, tune away, or get out with the engine off |
| **Car left running** | Get out with the engine on and the radio on Vice Spotify | Engine off, radio off, or walk out of range |
| **Clef Headphones** | Equip them from the Items wheel and tune to Vice Spotify | Turn Off in their wheel, or tune away |
| **Phone** | Press play in the phone app | Pause on the phone, or get in a car |
| **Boombox** | Pick **Boombox** in the phone app, or **Place / Pick Up Boombox** on the On Foot page | Pick **Phone**, use its own radio wheel, or walk out of range |
| **Radio prop** | Tune a Radio in the world to Vice Spotify | Its own Turn Off, tuning away, or walking out of range |

Outside a car the sound is placed in the world. It fades with distance, loses its highs as you walk off and pans left or right with the camera. A Radio prop follows its own Low, Medium and High volume prompt, and **Radio Prop Range** (On Foot page) sets how far it carries.

**Play On** (first page) can also start the music on Radio OFF, the ON DEMAND tab, in any vehicle, or only when you press Play. **Pause On Exit** pauses it when you tune away, walk out of range or leave a car with its engine off.

Full ViceHook 0.24.0 or newer adds Vice Spotify as a separate station. On some VISE setups, Vice Spotify takes WKTT's place. Older versions of ViceHook and **Replace WKTT** also use WKTT's slot. Loading a save straight into a car tuned to it is handled too: ViceWave switches that car's radio off for a moment and tunes it back.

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

## Lyrics

Switch on **Synced Lyrics** (Lyrics page). A UTF-8 `.lrc` file with the same name as the track, beside it, is used first. With **Find Lyrics Online**, ViceWave asks [LRCLIB](https://lrclib.net) for the rest, sending the track's title, artist and length. YouTube-style titles ("Artist - Song (Official Video) [id]") are cleaned up before the lookup, and a search fallback only takes a match within 3 seconds of the track's length. Found lyrics are cached.

Pick the look under **Lyrics** in the menu, or on the phone under **Settings > Lyrics**: font, animation, fade speed, color, what's behind the text, size and position. For lyrics that scroll like a music app's, set **Lyrics Animation** to **Move Up** and switch on **Next Line**.

**Sing Along** lights up each word as it's sung. The word times come from [Karalyr](https://www.karalyr.com), which has few songs so far, or from an `.lrc` file with word times beside the song. Lines without them just fade in.

## Local Files

Set **Player** to **Local Files** and pick a folder under **Music Library > Music Folder** (setup asks for one too). The library scans subfolders and plays MP3, FLAC, WAV, OGG, M4A/AAC, WMA and MP4 audio. It needs no separate audio device.

- **Shuffle**, **Repeat Current Track** with a **Repeat Count**, and **Remember Position** (called **Smart resume** on the phone). Enable it for Local Files to restore your last song and folder queue after a restart.
- Look for **Continue listening** at the top of Library to return to a saved mix or folder playlist. Open a folder playlist and choose **Play all** to continue from the last track and time you heard in that folder. Pick an ordinary short song directly to start it from the beginning.
- Local mixes at least 10 minutes long also keep an independent bookmark. Select a mix again to continue. The first 5 seconds and last 15 seconds are excluded. Seek to the start to start over. ViceWave keeps up to 128 recent bookmarks in `resume.tsv` in its data folder. This setting is off by default.
- **Crossfade**: gapless playback by default, or equal-power crossfade (0–8 s) between tracks.
- **Mood Playlists**: drop tracks into `Chase`, `HighSpeed`, `Rain`, or `Night` subfolders and switch on **Mood Playlists** so ViceWave switches automatically during chases, high-speed driving, storms, or night cruising.
- **Level Tracks** evens out loudness to the **Loudness Target** (in LUFS).
- **Radio Clock**: songs keep moving while you're tuned away, like a real station (with Pause On Exit off).
- Put `cover.jpg` or `folder.png` in an album folder to show it on the player card.
- **Move Current Track** then **Confirm Move** takes a track out of the library into a `removed-music` folder. Nothing is deleted.

## Import music

The quickest way is **Add a link** in the [phone app](#phone-app). From the menu: open **Import Music**, paste a single YouTube or YouTube Music track URL and choose **Download to Music Folder**. Completed MP3s go in the music folder's `Online` subfolder and appear in Local Files on their own. **Cancel Download** stops it, and **Download Status** says what happened, including why a download failed (YouTube refused it, a sign-in is needed, the video is unavailable, a timeout, or the file is too big).

Search and downloads need three programs: [yt-dlp](https://github.com/yt-dlp/yt-dlp/releases), [FFmpeg](https://github.com/GyanD/codexffmpeg/releases) and [QuickJS](https://github.com/quickjs-ng/quickjs/releases), which YouTube needs since late 2025. Both setups download them from their official releases into `<build>\ViceWaveTools`, beside your mods folder, and tell you the size first: a 139 MB download that takes 131 MB, with 290 MB free while it installs. ViceWave looks only in that folder, so copies elsewhere on your PC aren't used.

By hand: put `yt-dlp.exe`, `ffmpeg.exe` and `qjs.exe` (rename `qjs-windows-x86_64.exe`) in `ViceWaveTools`.

If downloads stop working, YouTube has usually changed something. Run setup again and take the newer yt-dlp it offers.

If YouTube asks for a sign-in (a bot check or an age-restricted video), open **Manage > YouTube sign-in** in the Windows app, or run **YouTube Sign-in.bat**. Chrome and Edge lock their cookies, so sign in with Firefox, or save a youtube.com cookies file. A spare Google account is safer.

**Import Playlist** (experimental) downloads a playlist into a folder named after the playlist, up to 2,000 songs (**Playlist Track Limit** sets fewer). When resuming, ViceWave skips video IDs already present directly in the configured download folder or the legacy `Online` folder. Those files stay where they are. Existing files with the same name in the playlist folder are also skipped. YouTube limits how many songs you can fetch in an hour: when it says stop, ViceWave stops too and tells you. Go on about an hour later with the same link. 2,000 songs take hours and several GB.

## Audio routing

For the music to come out of the car instead of your speakers, ViceWave captures the app and plays it through the game's audio or its own spatialized output.

With **Auto-Route App Audio** enabled (on by default on the first page), ViceWave keeps your music app (Spotify, Spotifast, Chrome, Edge, Firefox, VLC, TIDAL...) out of your speakers while Vice Spotify plays, and puts everything back on pause, exit, or unload. There are two ways:

- **Quiet Capture** on (the default): the app stays on its output, turned down to about -80 dB, and ViceWave turns it back up in the game. You don't need a second output. In Windows' Volume Mixer the app shows at 0 while this is on. If the game crashes, the volume comes back the next time it starts.
- **Quiet Capture** off, or an app that can't be captured that way: the app is moved to an unused Windows output, such as a monitor with sound or a virtual cable.

Prefer to route it yourself? Switch **Auto-Route App Audio** off, open Windows **Volume mixer**, send your music app to an output you're not listening to (keep the app unmuted), and leave the game on your normal speakers or headphones. **Now Playing** shows what plays. Local Files needs none of this.

## Game Mixer

**Game Mixer** (first page, under **Car Radio**, on by default) plays your music through the car radio's own audio instead of Windows speakers: the car radio switches it on and off, and distance and the cabin sound like any station. What it needs is built into ViceWave (packet fingerprints only, no audio). Changing the Game Mixer toggle takes effect after a restart.

If you hear another station while Vice Spotify is selected, switch to another station and back once. If that does not help, export the diagnostic log immediately. The Game Mixer lines show whether the car has a stream, how ViceWave identified it and whether music reached the decoder. A receiver waiting for a stream pauses playback after 1.5 seconds and keeps checking for the stream.

## Custom station name and artwork

Open the `ViceWaveStation` folder next to ViceWave's `.asi`, double-click **Change name and logo.bat**, type a name or choose a picture, and press **Save**. You see it the next time you start the game.

The logo has to be a square PNG, 256 x 256 to 2048 x 2048 pixels and at most 5 MB. ViceWave uses it at 256 x 256, and a transparent background looks best. A logo that breaks these rules is ignored and the built-in one shows.

**Black, red, green and blue bars** are the game's test picture. Close the game, open ViceWave Setup, select the game folder that contains the active `data\ttdb\ui\ttdb_ui.ttpf`, and open **Station**. The two smaller previews show the actual full and reduced wheel images on disk. Setup checks both against the installed logo automatically. If they differ, click **Repair wheel** to restore the installed image. Use **Apply** for a new logo. Installation and updates also check and apply the artwork. Restart the game. If the bars remain, export the log and include your launcher and edition.

**Update Station Artwork.bat** also writes the logo into the game's file, for builds where it can't be swapped in memory (VODKA without VISE).
