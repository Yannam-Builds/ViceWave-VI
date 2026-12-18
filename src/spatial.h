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
void set(Mix mix, bool spotifast);
Status status();
struct Level { float in, out; };
Level level();   // peaks since the last call: captured from the app, sent to your speakers

}
