#pragma once
// The station's icon on the radio wheel (and the phone tile) without touching the game's files. For a station of ViceWave's
// own, a test picture nobody sees becomes the logo; when it takes WKTT's place, WKTT's does. ViceHook hands the game
// ViceWave's picture when it reads that one from the UI texture store (ViceHook 0.25.0), and VISE shows it in place of WKTT's (VISE
// 0.9.7). Whichever is there is used, both when both are. ViceHook's only answers the game's own
// file: one that setup has already patched is read at other sizes, and keeps the picture in it.
#include <cstdint>
#include <string>

namespace station_icon {

// Called as the add-on is loaded: the game may read the icon long before there is a world to play in. The picture is
// ViceWaveStation\logo.png, or the built-in ViceWave logo when that is missing or unreadable.
void start();
void tick(unsigned long long now);   // on the script thread, for VISE
bool throughVise();      // VISE shows it
int reads();             // how often the game has taken it; -1: nothing is swapped
std::string takeLog();   // how it went, once (the work is done on a thread of its own)
uint64_t picture();      // the picture that is ViceWave's logo now, for the station and the phone tile
void takeWktts();        // ViceWave has no station of its own after all: WKTT's picture becomes the logo
void stop();

}  // namespace station_icon
