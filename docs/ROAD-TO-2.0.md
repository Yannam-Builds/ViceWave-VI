# Road to ViceWave 2.0

Goal: everything version 1.9.2 of the reference custom radio mod does, as a Kerosene add-on, written from scratch. Their repository has
no licence, so we read it to learn what the game does and write our own code; nothing is copied. Third-party
libraries with their own licences (MinHook, stb_vorbis, dr_libs) may be bundled with their licence files.

Branch: `road-to-2.0`. Each milestone ships as a 1.x release before the next starts.

## M1 · Our own music player (1.1)
The base for every non-app source: ViceWave decodes and queues songs itself instead of only capturing an app.
- [ ] Decoder: Media Foundation (MP3, FLAC, WAV, M4A/AAC, WMA, MP4 audio) + stb_vorbis (OGG), out as 44.1 kHz stereo
- [ ] Music folder: subfolders, folder shortcuts (.lnk), picks up added/removed files while playing
- [ ] Song names from tags (title, artist, album), file name otherwise
- [ ] Queue: shuffle on/off, new songs join without reshuffling, previous restarts after 3 s
- [ ] Seek, play/pause, repeat (count or until stopped)
- [ ] Even out song volume: EBU R128 measured in the background, ReplayGain when tagged, target LUFS, limiter
- [ ] Radio clock: songs keep moving while you're tuned away; per-source clocks
- [ ] Remember position across restarts (optional)
- [ ] Remove the current song (moved to removed-music)
- [ ] Sources list in ViceWave: Local Files + the app sources we have; next/previous source
- [ ] Player output goes through the existing car / headphones / Radio prop mix

## M2 · Controls (1.2)
- [ ] Wheel: seek on LT/RT (light press 1 s, full press N s, hold repeats), next/prev song, next source, volume
- [ ] Holds: play/pause, repeat, next/prev source (hold times configurable)
- [ ] Keyboard shortcuts for everything, working without the wheel
- [ ] Presets: custom, auto, xbox, dualsense, keyboard; rebinding in the Kerosene menu
- [ ] DualSense / DualShock 4 read directly (HID), no DS4Windows
- [ ] Separate volume for ViceWave and for the game's own stations; volume step setting
- [ ] Pause with the game's pause menu; optional pause when the game loses focus

## M3 · Wheel & screen (1.3)
- [ ] Song title/artist under the station name on the wheel; wheel text template; length limits
- [ ] Progress bar and times on the wheel and speaker screens
- [ ] Volume bar on the wheel
- [ ] Controls legend with button icons (keyboard / Xbox / PlayStation), follows the last device used
- [ ] Now-playing pop-up: off / on radio changes / every song; duration
- [ ] Synced lyrics (LRCLIB, cached), one line on screen, all styling options
- [ ] Cover art for local songs (folder image or embedded)
- [ ] Own station logo (logo.png) and logo-off.png; station icon choice

## M4 · Online sources (1.4)
- [ ] YouTube / YouTube Music / SoundCloud links via yt-dlp (+ Deno, FFmpeg), downloaded on first use
- [ ] Link list file editable while playing; add/remove/retry in the menu; cache limit; preload
- [ ] Plex (token, playlists or library, cache)
- [ ] Subsonic / Navidrome / Gonic (token auth, library, shuffle, playlists, bitrate, cache, offline list)
- [ ] Apple Music and TIDAL as named app sources; launch the app when chosen; hide uninstalled apps
- [ ] Per-source gain (boost) for captured apps

## M5 · Through the game's own sound (2.0)
- [ ] Our song index of the game's radio audio (build tool + data file)
- [ ] Hook the game's audio decoder; write ViceWave's music over the hidden station's decoded audio
      → real distance, direction, walls, rooms, car muffling, every speaker in the world
- [ ] Hidden long show as the carrier so streams rarely switch
- [ ] World radios: passing cars, shops and parked cars can pick ViceWave (genre / share %)
- [ ] Our own player stays as the fallback when the hook can't run
