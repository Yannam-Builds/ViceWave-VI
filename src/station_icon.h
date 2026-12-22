#pragma once
// The station's icon on the radio wheel (and the phone tile) without touching the game's files: ViceHook hands the game
// ViceWave's picture when it reads WKTT's from the UI texture store. Needs ViceHook 0.25.0. Only answers the game's own
// file: one that setup has already patched is read at other sizes, and keeps the picture in it.
#include <string>

namespace station_icon {

// logo: a PNG of your own (ViceWaveStation\logo.png); the built-in ViceWave logo when it is missing or unreadable.
void start(const std::wstring& logo);
std::string takeLog();   // how it went, once (the work is done on a thread of its own)
void stop();

}  // namespace station_icon
