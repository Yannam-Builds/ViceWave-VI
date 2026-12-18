// ViceFX: the animated player card, drawn on the GPU in its own small window over the game.
// Direct2D on a DirectComposition swap chain; it renders only while something moves and sleeps otherwise.
// The add-on fills a State on its tick and calls update(); a thread of ViceFX's own does the rest.
#pragma once
#include <string>
#include <vector>

namespace vicefx {

struct State {
    bool show = false;       // the card belongs on screen now
    bool expanded = true;    // full card; false rests as the pill
    bool playing = false;
    bool visualizer = false;
    float level = 0;         // loudness of what plays, 0..1 (drives the visualizer)
    std::wstring title, artist;
    std::wstring art;        // cover image file; empty: the ViceWave logo
    std::wstring fallbackArt;
    double position = -1;    // seconds at `stamp`, -1 without a timeline
    double duration = -1;
    unsigned long long stamp = 0;  // GetTickCount64() when position was read
    float cardX = 0, cardY = 100;  // percent of the free space in the game window, as the classic card
    float size = 100;              // percent
    int shrink = 1;                // where the pill rests inside the card's space: 0 left, 1 centre, 2 right
};

bool start();        // starts the render thread; false if it couldn't (the add-on then uses the classic card)
void stop();
bool running();      // false after a failure the renderer couldn't recover from
void update(const State& state);
std::vector<std::string> takeLog();  // messages for the add-on's log, emptied on each call

}  // namespace vicefx
