#pragma once

namespace spatial {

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
Status status();
struct Level { float in, out; };
Level level();
   // peaks since the last call: captured from the app, sent to your speakers
float loudness();   // the latest captured peak, 0..1, without resetting anything

}
