// ViceFX: the animated player card, drawn on the GPU in its own small window over the game.
// Direct2D on a DirectComposition swap chain; it renders only while something moves and sleeps otherwise.
// The add-on fills a State on its tick and calls update(); a thread of ViceFX's own does the rest.
#pragma once
#include <cmath>
#include <string>
#include <vector>
#include "wheel_panel.h"
#include "seek_strip.h"

namespace vicefx {

enum class EditorKind : int { Toggle = 0, Choice = 1, Slider = 2 };

struct EditorItem {
    std::wstring label;
    std::wstring value;
    EditorKind kind = EditorKind::Toggle;
    bool on = false;
    float fraction = 0.f;
    bool operator==(const EditorItem& o) const {
        return label == o.label && value == o.value && kind == o.kind && on == o.on &&
               std::abs(fraction - o.fraction) < 0.0005f;
    }
};

struct EditorState {
    bool open = false;
    int tab = 0;
    int selected = 0;
    int pulseDir = 0;
    unsigned int pulseSeq = 0;
    std::vector<std::wstring> tabs;
    std::vector<EditorItem> items;
    std::wstring subtitle;
    std::wstring hint;
    bool operator==(const EditorState& o) const {
        return open == o.open && tab == o.tab && selected == o.selected &&
               pulseDir == o.pulseDir && pulseSeq == o.pulseSeq &&
               tabs == o.tabs && items == o.items && subtitle == o.subtitle && hint == o.hint;
    }
};

struct State {
    bool wheelActive = false, showWheel = false, showSeek = false, seekMetadata = false;
    seek_strip::Prompts seekPrompts = seek_strip::Prompts::None;
    int seekDirection = 0;
    float seekY = 29.f;
    wheel_panel::Panel wheel;
    EditorState editor;
    bool show = false;       // the card belongs on screen now
    bool expanded = true;    // full card; false rests as the pill
    bool playing = false;
    bool visualizer = false;
    bool dynamicTheme = true;
    bool showVolume = false;
    float volume = 1.f, previousVolume = 1.f;
    float level = 0;         // loudness of what plays, 0..1 (drives the visualizer)
    std::wstring title, artist;
    std::wstring art;        // cover image file; empty: the ViceWave logo
    std::wstring fallbackArt;
    double position = -1;    // seconds at `stamp`, -1 without a timeline
    double duration = -1;
    unsigned long long stamp = 0;  // GetTickCount64() when position was read
    float cardX = 0, cardY = 100;  // percent of the free space in the game window, as the classic card
    float size = 100;              // percent
    int shrink = 7;                // where the pill rests on the big card: 0-2 top, 3-5 middle, 6-8 bottom (left, centre, right)
};

bool start();        // starts the render thread; false if it couldn't (the add-on then uses the classic card)
void stop();
bool running();      // false after a failure the renderer couldn't recover from
void update(const State& state);
std::vector<std::string> takeLog();  // messages for the add-on's log, emptied on each call

}  // namespace vicefx
