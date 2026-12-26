#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace spatial {

struct AudioApp {
    std::wstring exe;
    std::wstring label;
    std::wstring path;       // full path of the program, for its icon
    bool active = false;
};

enum class Mode { Silent, Cabin, Headphones, Emitter };
enum class Status { Idle, NeedsRoute, WaitingForAudio, Playing, Unavailable };

struct Mix {
    Mode mode = Mode::Silent;
    float left = 0, right = 0;
    float cutoff = 18000;
};

void start();
void stop();
// app: "spotify.exe", "spotifast.exe", or empty for any app playing on a separate output.
void set(Mix mix, const wchar_t* app);
void setLocal(Mix mix);
Status status();
struct Level { float in, out; };
Level level();
   // peaks since the last call: captured from the app, sent to your speakers
float loudness();
// The game mixer route: captured app audio goes to the game (readGame) instead of your speakers.
// push: keep captured audio for the game; mute: the game plays it now, so your speakers get silence.
void feedGame(bool push, bool mute);
std::size_t readGame(float* out, std::size_t frames);   // 48 kHz stereo float frames (-1..1); one reader only
float gameDepth();                                      // seconds of audio waiting for the game
float gameRate();
unsigned gameJumps();   // skips ahead since the start                                       // current drift-compensation playback rate (~1.0)
void setAutoRoute(bool enabled);                        // automatically move desktop music apps off default speakers
void setQuietCapture(bool enabled);                     // turn the app down where it plays instead of moving it
void restoreAutoRoute();                                // restore any auto-routed app immediately (e.g. when disabled)
void restoreAutoRouteImmediate();                       // synchronous emergency restore (safe on WM_CLOSE / process exit)
void setExitPauseCallback(void (*fn)());                // optional hook run right before exit restore to pause playing music
std::string autoRouteInfo();                            // last auto-route status message for the log/menu
std::vector<AudioApp> runningApps();                    // open Windows audio programs detected via WASAPI

}
