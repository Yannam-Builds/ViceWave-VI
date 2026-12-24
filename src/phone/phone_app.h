#pragma once
// ViceWave as an app on the in-game phone: the tile, the buttons while it is open, and its screen (phone_ui.h) handed to
// ViceHook. Needs ViceHook 0.26.0 (phoneAppAdd, phoneScreenShow, phoneFocusedApp and the phone_select event); on an
// older one, or on VISE's own ViceHook.dll, VISE 0.9.7 does it with a panel over the phone. Without either start() says so and
// nothing else happens. Everything is called from the script thread.
#include "phone_ui.h"

namespace phone_app {

using LogFn = void (*)(const char* line);

struct Input {
    unsigned short buttons = 0;   // getPadState's
    bool keyboard = false;        // the game window is in front
};

// Called on every tick the phone underneath must not get the buttons; typing: nor any key. ViceHook's own block misses pads
// the runner reads by itself (a PlayStation pad on VODKA), so Kerosene's is asked too.
using KeepFn = void (*)(bool typing);

bool start(LogFn log, KeepFn keep = nullptr);   // false: this ViceHook or game build can't have a phone app
void stop();
void tick(unsigned long long now, const Input& input);
bool open();                      // the app is on the phone's screen
bool wantsModel(unsigned long long now);   // time for a fresh setModel (often while open, else never)
void setModel(phone_ui::Model model);
void openFolder(const std::wstring& path);       // on the page that picks the music folder
void openLinks();                                // the page with the pasted links
void type(const std::wstring& text);             // into the search box
std::wstring picked();                           // the video under the mark while the app is open, or empty
bool take(phone_ui::Action& action);       // the next thing the player asked for

}  // namespace phone_app
