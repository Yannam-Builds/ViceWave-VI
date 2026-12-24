# Building

[Back to the README](../README.md)

## Layout

| Folder | What's in it |
|---|---|
| `src` | The add-on (`spotify_radio_addon.cpp`), its build script and resources |
| `src/audio` | Playing sound in the world, loudness, and moving apps to another Windows output |
| `src/library` | The Local Files player, song names, folders, downloads, and reading what other apps play |
| `src/radio` | Taking over the station, its icon, Game Mixer, and who is listening from where |
| `src/phone` | The app on the in-game phone, and the headphones |
| `src/screen` | The player card, the radio wheel player and the lyrics |
| `src/assets` | Logo and controller icons built into the add-on |
| `src/third_party` | stb_vorbis |
| `installer` | The `.bat` setup, the station template and the packet index |
| `installer-ui` | The Windows app and the `.msi` |
| `tests` | Tests, and made-up music for the player tests |
| `tools` | The packet index builder, and previews that draw the phone app and lyrics without the game |
| `docs` | These pages and their pictures |

## Build

Run `src\build.bat` with the Visual Studio C++ tools installed. The version is in `src\version.h`. Set `VICEHOOK_SDK` to the ViceHook SDK folder, and add Kerosene's `include` folder to the compiler's `INCLUDE` path if they aren't next to the repository. Kerosene's header has to be from 0.14.5 or newer. It makes `SpotifyRadio.asi`, `ViceWaveStandalone.asi` and `ViceWaveVISE.asi`.

## Tests

- `node --test tests/installer.test.mjs tests/station-icon.test.mjs`
- The `.cpp` files in `tests` build on their own with any C++17 compiler. `downloads.cpp`, `song_info.cpp`, `lyrics_and_paths.cpp`, `sound_outputs.cpp`, `closing.cpp`, `card_window.cpp` and `player/library_test.cpp` need Windows. The build line for `tests/player/queue_test.cpp` is at its top.
- `tools\phone_preview.bat <folder>` and `tools\lyrics_preview.bat <folder>` draw every screen to pictures and check that the buttons lead where they should.
- `tools\readme_shots.bat <folder>` draws the plain pictures behind the ones in the README.

## Release

Run `installer-ui\build-msi.ps1 -KeroseneRepo <your copy of Kerosene>`, then `installer\build-zips.ps1`. Both take the version from `src\version.h`.
