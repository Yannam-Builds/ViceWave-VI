# Menu

[Back to the README](../README.md)

Everything lives in **Kerosene > Addons > ViceWave** and is saved by Kerosene. The first page has what you use every drive; the rest sits on its own pages. Settings from 1.0 move to their new page on their own.

| Page | What's on it |
|---|---|
| **ViceWave** (first page) | Now Playing, Play / Pause, Next, Previous, **Enabled** (off until you switch it on), **Play On**, **Player**, **Pause On Exit**, **Game Mixer**, **Auto-Route App Audio**, **Quiet Capture**, **Replace WKTT**, **Radio Volume**, **Volume**, **Offline Mode** |
| **Player Card** | Show Card, Card Style, Dynamic Accent Theme, Pill Position, Card X, Card Y, Card Size, Preview Card |
| **Lyrics** | Synced Lyrics, Find Lyrics Online, Lyrics Language, Lyrics X, Lyrics Y, Lyrics Size, Lyrics Font, Lyrics Animation, Lyrics Fade, Lyrics Color, Behind the Lyrics, Next Line, Preview Lyrics |
| **Radio Wheel** | Wheel Controls (which prompts to show), Controls Panel, Track and Artist, Seek Strip, Seek Strip Y, Trigger Seeking, Seek Step |
| **Shortcuts** | Stick Shortcuts, Keyboard Shortcuts, Volume Step, Pause When Unfocused |
| **Music Library** | Music Folder, Library Status, Shuffle, Crossfade, Song Names and Covers, Dynamic Mood, Remember Position, Radio Clock, Level Tracks, Loudness Target, Repeat Count, Repeat Current Track, Move Current Track, Similar Songs, Skip Talking in Videos |
| **Import Music** | Track Link, Download to Music Folder, Cancel Download, Download Status, Import Playlist, Playlist Track Limit |
| **On Foot** | Clef Headphones, Radio Prop, Radio Prop Range, Forget Radio Prop, Place / Pick Up Boombox, Boombox Model, Phone App, Phone Headphones, Headphones Color, Persistent Headphones, Phone App Font, Phone App Color, Phone App Tint |
| **Experimental** | Visualizer, Sync Plex, Sync Subsonic |

## Offline Mode

Keeps ViceWave off the internet: no update check, online lyrics, song names and covers, YouTube search, downloads or server sync. Lyrics and covers already saved on your PC still work, and waiting downloads carry on when you switch it off. It's also on the phone under **Apps > Settings > This app**, and in Standalone as `OfflineMode=1` in `ViceWave.ini`.

It covers ViceWave in the game. Setup still downloads what you ask it to, and your music app still uses the internet.

## Experimental

Items tagged **EXP** in the menu are untested or only partly tested. Switch them off if anything misbehaves.

- **Visualizer**: bars behind the animated player card.
- **Import Playlist**: playlist downloads, up to a track limit.
- Workshop players need the full setup for Plex and Subsonic. **Sync Plex** and **Sync Subsonic** cache server tracks into the Music Folder, using Node.js and `server-library.mjs` next to the add-on. Put `plex.json` (`server`, `token`, and `playlistId` or `sectionId`) or `subsonic.json` (`server`, `username`, `password`, optional `playlistId`, `shuffle`, `bitrate`) in ViceWave's private Kerosene data folder. Both accept `cacheMiB` (default 2048). Keep these files private.
