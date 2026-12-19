ViceWave 1.5.1
==============

Install (or update from 1.0 or 1.0.2)
-------------------------------------
1. Close the game and extract the ZIP.
2. Run "Install ViceWave.bat". Setup checks Node.js first because it runs
   the installer. If it is missing, setup offers to install it with WinGet.
3. Enter the game and build folders once. Setup installs missing Kerosene
   and ViceHook into that build from the official release, then checks
   FFmpeg and yt-dlp and installs missing copies through WinGet.
4. Review the selected folders and confirm the ViceWave install. Setup
   patches the WKTT icon and lets you choose a music folder.
5. Reopen the launcher if any Windows tools were installed. Open Kerosene >
   Addons > ViceWave, switch on Enabled, and tune to the WKTT slot.

WinGet comes with Microsoft App Installer. Already installed dependencies
are reused. If WinGet is unavailable, install the prerequisites from their
official sites and run the same setup again.

Updating from ViceWave 1.0 needs nothing special: run setup over it. Your
ViceWave settings carry over and the 1.0 add-on is kept as
SpotifyRadio.asi.previous (it never loads).

Make the station yours
----------------------
Before the first install, edit ViceWaveStation/station.ini and replace
ViceWaveStation/logo.png. The defaults are Vice Spotify and the ViceWave
logo. A square 256 x 256 PNG looks best.

After install, edit the copies in the build's mods/ViceWaveStation folder,
then run "Update Station Artwork.bat" with the game closed. Keep the Name=
line in UTF-8, up to 95 bytes. Builds sharing the same game data share the
WKTT icon.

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
Player starts on Any Music: whatever plays on Windows (Spotify, YouTube in a
browser, VLC...). For your own files choose Local Files.

To capture a desktop player, send the app to a separate silent Windows
output, keep it unmuted, and leave the game on your usual output.

Menu
----
Kerosene > ViceWave has what you use every drive (Now Playing, Car Radio,
Radio Volume). Everything else sits on its own page: Player Card, Lyrics,
Radio Wheel, Shortcuts, Music Library, Import Music, On Foot, Experimental.
Settings from an older version carry over to their new page.

Items tagged EXP are untested. Game Mixer (Experimental page) plays your
music through the car radio's own sound instead of your speakers: the car
radio switches it on and off, and distance and the cabin sound like any
station. Setup installs the packet index it needs. Switch it on, restart
the game, and tune to Vice Spotify. For app audio, the app still has to
play on a separate silent output.

The packet index is the Vice Spotify show's part of the index published by
GTA6 Custom Radio (github.com/kunaiss/GTA-6-Custom-Radio-Station), a port
of GTA6-FM by mastersword64. Thanks to both.

YouTube imports
---------------
Use Kerosene > ViceWave > Import Music. Setup checks yt-dlp and FFmpeg before
installing ViceWave. It searches Windows PATH and <build>\ViceWaveTools.
Manual downloads are available from https://github.com/yt-dlp/yt-dlp/releases
and https://ffmpeg.org/download.html. Keep the FFmpeg DLLs and ffprobe beside
ffmpeg.exe when using a shared build. Download Status shows import errors.

YouTube sign-in is only needed when an import says YouTube wants one (a bot
check or an age-restricted video). Run "YouTube Sign-in.bat". Chrome and Edge
lock their cookies, so sign in with Firefox, or save a youtube.com cookies
file. A spare Google account is safer.

Uninstall
---------
"Uninstall ViceWave.bat" removes the add-on, restores the stock WKTT icon and
moves ViceWaveTools to a backup folder. The station folder stays.
"Make ViceWave Log.bat" saves a diagnostic report to your Desktop.

Licenses: LICENSE (ViceWave, GPL-3.0), THIRD-PARTY-NOTICES.txt and the
licenses folder for everything else in this ZIP.

Project: https://github.com/Yannam-Builds/spotify-radio-kerosene
