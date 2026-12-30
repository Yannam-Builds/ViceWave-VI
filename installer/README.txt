ViceWave 2.2.0
==============

REQUIREMENTS: READ THIS FIRST
=============================

  GAME VERSION 1.0.2.1
  KEROSENE 0.14.5-ALPHA OR NEWER (IT COMES WITH VICEHOOK)
  VICEHOOK 0.29.2 OR NEWER
  WINDOWS 10 OR 11, 64-BIT

  SETUP CAN GET BOTH FOR YOU, from their official releases:
  https://github.com/ACDevkit/Kerosene/releases
  https://github.com/0x000NULL/vicehook/releases
  VICEWAVE WILL NOT START ON AN OLDER KEROSENE.

- Standalone Edition needs no Kerosene, only ViceHook.
- VISE Edition is Standalone for VISE 0.9.7 or newer (LARP More Better,
  Kelvaroq, VODKA with VISE). It needs VISE's ViceHook.dll bridge. Use VISE
  setup to repair or update its loader and bridge.
- YouTube downloads need yt-dlp, FFmpeg and QuickJS. Setup downloads them for
  you: 139 MB, and 131 MB of space (290 MB free while it installs).
- Spotify, a browser or another app: nothing to set up. ViceWave turns
  the app down so far that you can't hear it, plays it in the game instead,
  and gives it its volume back when you pause or quit.

SETUP
=====
1. CLOSE THE GAME and extract the ZIP.
2. Run "Install ViceWave.bat". It needs Node.js and offers to install it.
3. Pick the Kerosene, Standalone or VISE edition, then paste or drag in your game
   folder and your build folder. If ViceHook or Kerosene is missing or old,
   setup offers the newest official release. It asks before each download.
4. Check what it found and confirm. Old radio add-ons go to a backup.
5. Start the game, open Kerosene > Addons > ViceWave and switch on Enabled.
   Standalone and VISE have their own menu: Ctrl+F7, or RB + D-pad down.
6. Tune a car to Vice Spotify and play something.

To play your own files, open ViceWave on the in-game phone and pick your
folder under Apps > Settings > Music.

Updating is the same. Your settings stay, and the add-on you
had is kept as SpotifyRadio.asi.previous, ViceWaveStandalone.asi.previous
or ViceWaveVISE.asi.previous. These backups never load.

Workshop players need the full setup for Plex and Subsonic sync.

If ViceWave says "Waiting" in Kerosene, your Kerosene is too old.

The phone app
-------------
Open the phone and pick the ViceWave tile. Playing, Library, Queue, Lyrics
and Apps are its tabs: left and right change them, A picks, B goes back.
Add a link (in Library) downloads a YouTube song or playlist you copied.
Your character puts on headphones when you play from the phone. They come
off when you unequip them or pause on the phone.

Make the station yours
----------------------
Before the first install, edit files\ViceWaveStation\station.ini and replace
files\ViceWaveStation\logo.png. The defaults are Vice Spotify and the
ViceWave logo. Use a square PNG from 256 to 2048 pixels, up to 5 MB.

After installation, look for ViceWaveStation inside mods or, with VISE,
inside plugins. Run "Change name and logo.bat" there. If you edit station.ini
by hand, keep the Name= line in UTF-8, up to 95 bytes. Close the game and run
"Update Station Artwork.bat" to update the wheel. Builds that use the same
game data share the wheel artwork.

Player card
-----------
Show Card: Off, When Track Changes (5 sec), Always (the full card), or
Always, Pill After 2 sec (the full card for a change, a pause or the volume,
then a pill at Pill Position). Works with both card styles.

Radio wheel
-----------
The title and artist sit above the seek bar, with the volume under it while
it changes. B/Circle skips, X/Square goes back, Y/Triangle steps Radio Volume
(High, Medium, Low). LT/RT seek on supported tracks.
Out of the wheel: hold the right stick in, then X previous, B next, A volume.

Audio
-----
Player starts on Any Music: whatever plays on Windows (Spotify, Spotifast,
YouTube in a browser, VLC...). Auto-Route App Audio and
Quiet Capture are on by default: your music app is turned down so far that
you only hear it in the game, and gets its volume back on pause or exit.
With Quiet Capture off it is moved to a spare Windows sound output instead.

For your own files choose Local Files. Local Files supports gapless
playback, equal-power crossfade (0-8 s under Music Library > Crossfade),
and optional Gameplay Mood Playlists (drop tracks into Chase, Fast / HighSpeed,
Rain, or Night subfolders and switch on Music Library > Dynamic Mood).

Player Card > Album Art Accent (on by default) tints the animated card
and radio wheel seek strip to match the current track's album art.

Menu & Standalone Live Editor
-----------------------------
- Kerosene Edition (SpotifyRadio.asi): Open Kerosene > Addons > ViceWave.
  The main page has what you use every drive (Now Playing, Car Radio, Game Mixer,
  Radio Volume). Everything else sits on its own page: Player Card, Lyrics,
  Radio Wheel, Shortcuts, Music Library, Import Music, On Foot, Experimental.
- Standalone and VISE (ViceWaveStandalone.asi, ViceWaveVISE.asi): Press
  Ctrl+F7 on keyboard or RB+D-Pad Down on controller for the animated live
  in-game editor, or edit ViceWave.ini (auto-reloads within 2 s).

Game Mixer (Car Radio section, on by default) plays your music through the
car radio's own sound instead of Windows speakers: the car radio switches it
on and off, and distance and the cabin sound like any station. The packet index is built
into ViceWave. It contains fingerprints only, without audio. Quiet Capture
works without a separate sound output.
Items tagged EXP on the Experimental page are untested.

The packet index is generated by ViceWave's own tools\build_index.py. The
packet-index approach comes from the custom radio work by kunaiss and mastersword64. Thanks to both.

YouTube imports
---------------
Use Kerosene > ViceWave > Import Music. Setup downloads yt-dlp, FFmpeg and
QuickJS into <build>\ViceWaveTools, beside mods or plugins. ViceWave only
looks there, not in Windows PATH. If downloads stop working, run setup again:
it offers a newer yt-dlp. Download Status shows import errors.

YouTube sign-in is only needed when an import says YouTube wants one (a bot
check or an age-restricted video). Run "YouTube Sign-in.bat". Chrome and Edge
lock their cookies, so sign in with Firefox, or save a youtube.com cookies
file. A spare Google account is safer.

Uninstall
---------
"Uninstall ViceWave.bat" removes the add-on, restores the stock WKTT icon and
moves ViceWaveTools to a backup folder. The station folder stays.
"Make ViceWave Log.bat" saves a diagnostic report to your Desktop (reads
ViceHook.log and VISE's vise.log automatically). Review it before sharing.

Licenses: LICENSE (ViceWave, GPL-3.0) and THIRD-PARTY-NOTICES.txt beside
this file, and files\licenses for everything else in this ZIP.

Project: https://github.com/Yannam-Builds/spotify-radio-kerosene
