// Media control through Windows' media session list (the one the volume flyout and media keys use): Spotify,
// Spotifast, browsers (YouTube, Netflix...), VLC and any other app that registers. Kept in its own file so the WinRT
// headers never meet the game SDK headers.
#pragma once

#include <string>

namespace media {

enum Status { NOT_RUNNING = 0, STOPPED = 1, PAUSED = 2, PLAYING = 3 };
enum Source { ANY = 0, SPOTIFY = 1, SPOTIFAST = 2, TIDAL = 4 };

struct State {
    int  status = NOT_RUNNING;
    char app[48] = "";      // the app being controlled, friendly name
    char track[192] = "";   // "Artist - Title"
    char title[160] = "";
    char artist[96] = "";
    char art[260] = "";     // the cover as an image file (UTF-8 path), "" while there is none
    char bg[260] = "";      // the card's background: the cover blurred, darkened, with rounded corners (PNG)
    bool seekable = false;
    int  volume = -1;       // the app's own volume in Windows' mixer, 0..100 (-1: not found)
    long long posMs = -1;   // position in the track when this was read, -1 when the app gives no timeline
    long long durMs = -1;
    unsigned long long stamp = 0;  // GetTickCount64() when posMs was read
};

void start();               // starts the worker thread (once)
void stop();                // asks it to finish and waits for it
void setSource(int s);      // Select a Windows media session source
void setAppFilter(const std::wstring& exe);  // Lock SMTC metadata/controls to one specific exe (empty = follow source)
void play();                // these only queue a request; the worker does the waiting
void pause();
void pauseIfPlayingSync();  // synchronously pauses the active media session (bounded ~200 ms, for clean game exit)
void next();
void prev();
void seekBy(int seconds);
void setVolume(int pct);  // the app's volume in Windows' mixer, 0..100 (never the game's)
State get();
void localCover(const std::wstring& track, const char* sidecar, State& out);
std::string embeddedCover(const std::wstring& track); // thumbnail extracted for this local audio file
enum Icon { ICON_PLAY = 0, ICON_PAUSE = 1, ICON_PREV = 2, ICON_NEXT = 3, ICON_BRAND = 4 };
const char* icon(int i);  // a smooth PNG for the card ("" until the worker has made them)                // the last state the worker saw

}  // namespace media
