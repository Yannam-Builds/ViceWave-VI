ViceWave 1.5
============

Install (or update from 1.0 or 1.0.2)
-------------------------------------
1. Close the game and extract the entire ZIP.
2. Run "Install ViceWave.bat". Paste your game folder and your build folder
   (VODKA, larp, VIctory...). Press Enter to reuse the folders from last time.
3. No Kerosene in that build? Setup offers to install Kerosene 0.14 (with
   ViceHook) from this ZIP, using Kerosene's own installer. An older Kerosene
   gets the same offer as an update; your Kerosene settings stay.
4. Setup installs the add-on, patches the WKTT icon, and copies the import
   tools (yt-dlp, FFmpeg, Node) into <build>\ViceWaveTools.
5. It asks for your Local Files music folder and, optionally, a YouTube
   sign-in for imports.
6. Launch the game, open Kerosene > Addons > ViceWave, switch on Enabled,
   and tune to the WKTT slot (Vice Spotify by default).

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

Items tagged EXP are untested. Game Mixer (playing through the game's own
car radio sound) is one of them and needs a packet index this alpha doesn't
ship, so leave it off.

YouTube imports
---------------
Kerosene > ViceWave > Import Music. Setup put yt-dlp and FFmpeg in
<build>\ViceWaveTools, so nothing else is needed. When an import fails,
Download Status says why. "YouTube refused the download" means yt-dlp needs
an update: run setup again and say yes to the yt-dlp check.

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
