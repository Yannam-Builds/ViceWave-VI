# Changelog

## 2.2.0 (in testing)

### New

- **Suspect Native and Darner**: music plays through the car's own radio there too. These builds decode the game's sound themselves, and ViceWave can now work with that. If Game Mixer can't set up the radio, ViceWave uses Windows audio.
- **Your folders are playlists.** Every folder in your music folder is under Library > Playlists on the phone, with the songs of its subfolders. New songs join when ViceWave rescans. Thanks to Daniel for the idea and the first version.
- **Smart resume** remembers where you were in each folder playlist and in local mixes of 10 minutes or more. It's off by default: switch it on in the phone app, or with Remember Position under Music Library.
- **A new look for the phone player**: colors from the cover, a sunset when a song has no cover, larger synced lyrics, and a selection that's easier to see.
- **LB and RB change tabs** anywhere in the phone app, and long download errors scroll. Both by Daniel.
- **Setup finds Suspect and Vodka Continued.** It also says which features need ViceHook, and the Windows app has Repair wheel for the station's logo.

### Fixed

- With VISE, the station could go missing, and stay missing after loading a save. On some builds it still takes WKTT's place.
- The phone app never came back if it couldn't be added the first time. ViceWave tries again now, and tells you when the station isn't available.
- With some controllers, the phone moved behind ViceWave and opened other apps. Thanks to Ms. Mizna for the logs.
- A damaged song could freeze playback. It's skipped now.
- After you replaced a song file with one of a different size, playback could start in the middle of the new one.
- Quiet Capture could turn an app you had at zero volume all the way up.
- The radio wheel could show color bars instead of the station's logo.
- Replace WKTT was out of reach at the bottom of the Standalone and VISE menus. Thanks to Daniel for the report.
- Switching from the Workshop version to full setup lost your station name and logo.
- The `.bat` setup could delete your own yt-dlp settings when you changed the YouTube sign-in.
- Log reports could show your Windows user name and unrelated programs.

## 2.1.0

- **WKTT keeps its own logo.** Setup puts it back where an older ViceWave had written over it, and writes ViceWave's logo over a test picture the game never uses.
- **One file.** What Game Mixer needs is built into the `.asi`. Setup removes the old 24 MB `custom-index.lsix`.
- **Change name and logo.bat** in the `ViceWaveStation` folder opens a small window for your own station name and logo. A logo has to be a square PNG, 256 to 2048 pixels a side and at most 5 MB.
- **Fewer skips.** When a busy PC makes the game's sound run slow, the music keeps up with it instead of jumping ahead.
- **A station of its own**: Vice Spotify is an extra station on the radio wheel now, and WKTT is back with its own shows and logo. It needs ViceHook 0.24.0 or newer; without it, or with **Replace WKTT** on, ViceWave takes WKTT's place as before.
- **Fixed**: "WKTT takeover unavailable on this build" on the right game version, when another mod or the launcher had replaced the game's unlock function. ViceWave uses the replaced one now, and its log shows what it found there.
- **No second sound output needed any more**: with **Quiet Capture** (on by default) your music app stays where it is, turned down so far you can't hear it, and ViceWave turns it back up inside the game. Its own volume comes back when you pause, quit, or start the game again after a crash. If an app can't be heard that way, ViceWave moves it to a spare output as before. Switch it off on the first page to always do that. Thanks to c4k3ss for the idea.
- **Fixed**: with VISE in the game before ViceHook, as on LARP More Better, Vice Spotify had no name, song or artist on the radio wheel.
- **Fixed**: removing a song could freeze the game for a moment when your music is on another drive.
- **Fixed**: a long list of waiting downloads was cut short after a restart.
- **Fixed**: YouTube search on the phone could stop working when the local player was switched off or restarted.
- **ViceWave's log** tells gaps in the music from time spent waiting for the app, and no longer says the icon was taken "-1 times".

## 2.0.5

- **YouTube sign-in in the Windows app**: under Manage, with Firefox or a cookies file, and a test. Only the `.bat` setup had it.
- **New: a VISE edition**, for VISE 0.9.7 or newer without Kerosene. The phone app is on VISE's phone, and its screen is a panel over the phone when ViceHook isn't there. All three editions use ViceHook and VISE, whichever is there, and the Kerosene one goes first when two are installed.
- **The station's logo shows with VISE** even when the game read its own icon first.
- **Setup makes no more 845 MB copies** of the game's icon file. It keeps the original icon in a 7 KB file, and removes the copies older setups made.
- **Fixed**: with VISE and a mod that adds its own phone apps, such as Vice Living, ViceWave was missing from the phone. With VISE 0.9.7 or newer it is on VISE's pages now, with the others.
- **Fixed**: with a PlayStation controller, buttons pressed in the phone app or the Standalone menu also reached the phone or the game behind it. Fixed in every edition.
- **Fixed**: the arrow keys, Enter and Backspace did nothing once the phone app was open, nor any key in the Standalone menu. A controller worked.
- **Fixed**: a song over 100 MB said "Import finished" though nothing was saved.
- **Fixed**: closing the game could leave your music app on a muted sound output until the next start. After a close you cancelled, the next one pauses the music again too.
- **Fixed**: installing or updating Kerosene in setup could replace a newer ViceHook with an older one.
- **Fixed**: a private video was reported as a problem with your cookies.
- **Fixed**: a cookies file saved as `youtube-cookies.txt.txt` wasn't found.
- **Fixed**: a music folder where no song can be played kept a processor core busy.
- **Fixed**: when switching editions in the Windows app failed, the old edition stayed in the backup folder. A problem with the icon no longer makes the whole setup fail.
- **Fixed**: the Windows app could show no edition as chosen when its install page opened.
- **ViceWave's log** has the lines about the station's logo and the phone now.

## 2.0.4

- **Search YouTube on the in-game phone** and play a song without saving it first. Search songs, videos, albums, artists and playlists, with your last searches kept.
- **Two ways to type**: your own keyboard, or a keyboard on the phone's screen for the arrow keys or a controller.
- **Similar songs** play after a searched song, as YouTube Music picks them. Switch it off under **Music Library > Similar Songs**.
- **Skip Talking in Videos** leaves out the parts of a music video that aren't music, using [SponsorBlock](https://sponsor.ajay.app)'s list.
- **Save all** saves a whole album or playlist from the phone, shows how far it is, skips songs you have, and goes on where it stopped after a restart.
- **Fixed**: music could suddenly get loud when a phone call started. It gets quieter for calls and talks now, and comes back up after.
- **Fixed**: with another phone app installed, the two could blink over each other or wipe each other's name on the home screen.

## 2.0.3

- **Setup downloads the YouTube tools for you**: yt-dlp, FFmpeg and QuickJS, from their official releases, after telling you how much space they take. They go in ViceWave's own folder, and the game looks nowhere else on your PC. No WinGet and no PATH. If you have them from an earlier version, run setup once and let it download them.
- **Fixed**: YouTube downloads could fail on PCs without Node.js.
- **Fixed**: importing left a second copy of some songs in your library. The old copies are hidden now.

## 2.0.2

- **Playlists up to 2,000 songs**, from 200. Songs you already have are skipped, so a long playlist can go on where it stopped. When YouTube refuses more for now, ViceWave stops and says so instead of failing song after song.
- **Fixed**: headphones from the phone app floated above her head when you play as the woman. She was given the men's pair.
- **Fixed**: setup said yt-dlp and FFmpeg were installed while the game couldn't find them. Both look in the same places now, and the game says which one is missing.
- **Fixed**: the menu cut pasted links and folder paths to 40 characters. The whole one you copied is used now.

## 2.0.1

- **Setup gets ViceHook and Kerosene for you**, from their official GitHub releases. It offers the newest version when yours is old or missing, checks the download, and keeps a backup of what it replaces. The `.bat` setup can install Standalone now too.
- **Offline Mode**: one switch that keeps ViceWave off the internet.
- **Sing Along**: a lyrics animation that lights up each word as it's sung, with word times from [Karalyr](https://www.karalyr.com). It has few songs so far. Lines without word times just fade in.
- **Fixed in Standalone**: it could load twice, and the two copies kept pausing each other's music.
- **Fixed in Standalone**: it shuts down properly, and saving in Setup or updating no longer resets settings or your music folder.
- **Fixed**: after a crash, your music app could stay muted or on another sound output. ViceWave now puts it back on the next start.
- **Fixed**: the animated card made ViceHook rebuild what it draws with on nearly every frame, which could make the game stutter.
- **Fixed**: skipping a song in the radio wheel could switch the car radio off, most of all when skipping fast.
- **Fixed**: a music app that stopped answering could freeze the game.
- **Fixed**: stutter with Local Files, and covers that stopped appearing after 64 songs.
- **Fixed**: Remember Position with Japanese and other non-English file names, and pasting a folder with a space in its path.
- **Fixed**: edited songs and `.lrc` files are read again, and lyrics are tried again after a lost connection.
- **Fixed**: uninstalling with the `.bat` could put back an old game file after a game update. Only the icon goes back now.
- **Fixed**: syncing with a music server did nothing when the mods folder was a link.

## 2.0.0

- **ViceWave on the in-game phone**: your library, queue, lyrics and every app with sound on your PC, with seeking, volume and its own settings.
- **Headphones that go on by themselves** when you play from the phone, already tuned to Vice Spotify, and stay on in cars and wherever else the game would take them off.
- **A boombox** you can put down in front of you. It fades as you walk away.
- **Pick your music folder on the phone**, without leaving the game.
- **Paste a link** on the phone to download a song or a whole playlist, and watch it arrive.
- **Song names and covers** for songs downloaded from YouTube.
- **Lyrics your way**: nine fonts, fades, six colors, a shadow, outline or box, and the next line sliding up into place.
- **The radio icon works without setup.** On an unpatched game it is swapped in memory while you play, so Workshop and by-hand installs get it too. The two setups still patch the icon file, with a backup.
- **Fixed**: WKTT's own show playing in the background after a reload or when you load in a car, and ViceWave's controls showing on the weapon wheel.

New features have mostly been tested on VODKA with Kerosene 0.14.5-alpha. **Standalone Edition** has the same code, but its new features haven't been tested in the game yet.

## 1.6

- **Multi-runner support + auto-detecting setup**: VODKA, LARP, LARP More Better (both ViceHook `bin\mods` and VISE `bin\plugins`), SHADDER (`engine\mods`), Kelvaroq (both VISE `vise-kelvaroq\plugins` and standalone `mods`), plus VIctory, Darner, Foxhound, and Ocean Drive. Paste or drag your build folder (or runner `.exe`) into `Install ViceWave.bat` and setup detects the exact layout, installs Kerosene `0.14.2-alpha` into the right spot, and patches cleanly.
- **Dynamic WKTT detection + runner detour support**: dynamically locates WKTT across unlocked stations (fixing saves and VISE custom-radio setups where slot order shifts) and accepts runner inline detours on the game's lock functions (`LARP_LOCK_SHARD` / `SysDependency futex` on LARP More Better, SHADDER, and `vodka-rdna`).
- **Zero-config Windows per-app auto-routing**: **Auto-Route App Audio** (on by default) automatically moves your playing music app to a silent Windows output while Vice Spotify plays and restores it on pause or exit.
- **Dynamic album-art accent theming**: the animated player card and radio wheel seek strip smoothly tint to match the current track's album cover.
- **Local Files gapless & equal-power crossfade**: zero-gap transitions and configurable crossfade under **Music Library > Crossfade**.
- **Gameplay-reactive mood playlists**: optional `Chase`, `HighSpeed`, `Rain`, and `Night` subfolders under **Music Library > Mood Playlists**.
- **VISE log support**: **Make ViceWave Log.bat** now reads both `ViceHook.log` and VISE's `vise.log`.

## 1.5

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

## From Spotify Radio 0.7 to ViceWave 1.0

> **Spotify Radio is now ViceWave.** The add-on file is still `SpotifyRadio.asi`, and your saved Kerosene settings carry over. The separate ViceWave repository is folded in here.

- The WKTT slot becomes **Vice Spotify**, with the ViceWave icon and its own name in every radio wheel.
- The radio wheel's Turn On and Turn Off start and stop the music, read from the car's own receiver.
- Clef Headphones and Radio props in the world work as listening devices, with distance fade, muffling and panning.
- A car left running keeps playing outside until the engine goes off.
- Music is routed into the game when the app sits on a separate output.
- Radio wheel buttons replace the right stick and d-pad controls.
- The installer finds your build and moves old station add-ons to a backup.
