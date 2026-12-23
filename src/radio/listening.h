#pragma once
#include <cmath>

namespace listening {

enum class Source { None, Car, Headphones, Speaker, Phone };

struct Point { float x, y, z; };

// A phone call or a scripted talk of yours: the music in your headphones makes room for it. The game switches their radio
// off as a call starts, which can come a moment before the talking is seen, so that alone keeps it down for a while too.
struct Talk {
    double now = 0, until = -1;
    bool was = false;
    void radioCut(double time) { now = time; if (until < time + 2.5) until = time + 2.5; }
    bool update(double time, bool talking) {   // true when it changed
        now = time;
        if (talking && until < time + 2) until = time + 2;   // over the pause between two lines
        const bool changed = hushed() != was;
        was = hushed();
        return changed;
    }
    bool hushed() const { return now < until; }
    float level() const { return hushed() ? .15f : 1.f; }
};

// The game plays the headphones' music quieter than Windows does. While the game is about to play it, Windows' way is
// silent; when the game doesn't come within three seconds, it is heard after all.
struct Handover {
    double since = -1;
    bool silent(double time, bool coming, bool playing) {
        if (!coming) { since = -1; return false; }
        if (playing) { since = -1; return true; }
        if (since < 0) since = time;
        return time - since < 3;
    }
};

inline bool withinRange(Point a, Point b, float radius) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return radius > 0 && x*x + y*y + z*z <= radius*radius;
}

// phone: play was pressed in the phone app with Phone picked. On foot that is your own choice, so it comes first.
inline Source choose(bool inCar, bool carSelected, bool headphones, bool withinSpeaker, bool phone = false) {
    if (inCar) return carSelected ? Source::Car : Source::None;
    if (phone) return Source::Phone;
    if (headphones) return Source::Headphones;
    return withinSpeaker ? Source::Speaker : Source::None;
}

// The boombox is one of the game's own radios, with a radio wheel of its own. It plays from the moment it is put down;
// after that its wheel decides: Turn Off, Turn On, another station. The wheel's state is shared by every receiver
// (cars, headphones, other radios), so only what changes while you stand at the boombox counts.
struct BoomboxSwitch {
    enum class Tuned { Unknown, Ours, Other };
    enum class Power { Unknown, Off, On };
    bool on = true;            // the music may play from it
    bool tuned = false;        // its wheel is on our station and on: the game plays the radio too

    void placed(unsigned long long tune, Tuned station, Power power) { on = true; tuned = false; seen(tune, station, power); }
    // True when the wheel switched it on or off.
    bool update(unsigned long long tune, Tuned station, Power power, bool standingAtIt) {
        const bool retuned = tune != lastTune || station != lastStation, switched = power != lastPower;
        seen(tune, station, power);
        if (!standingAtIt || (!retuned && !switched)) return false;
        const bool was = on;
        if (station == Tuned::Other || power == Power::Off) on = tuned = false;
        else if (station == Tuned::Ours && (retuned || power == Power::On)) on = tuned = true;
        return on != was;
    }

private:
    unsigned long long lastTune = 0;
    Tuned lastStation = Tuned::Unknown;
    Power lastPower = Power::Unknown;
    void seen(unsigned long long tune, Tuned station, Power power) { lastTune = tune; lastStation = station; lastPower = power; }
};

inline bool expandCard(bool paused, double now, double changedUntil) {
    return paused || now < changedUntil;
}

// A radio prop heard from `listener`. Quieter and duller with distance, panned by where the
// camera faces. heading is the camera's rotation.z in degrees (GTA: 0 = north, counter-clockwise).
struct Emit { float left, right, cutoff; };

inline Emit speaker(Point listener, Point source, float heading, float range, float volume) {
    const float dx = source.x - listener.x, dy = source.y - listener.y, dz = source.z - listener.z;
    const float d = std::sqrt(dx*dx + dy*dy + dz*dz);
    if (range <= 0 || d >= range) return {0, 0, 900};
    const float t = d / range;                       // 0 at the prop, 1 at the edge
    const float closeness = 1.f - t;
    const float gain = closeness * closeness * (volume < 0 ? 0 : volume > 1 ? 1 : volume);
    const float cutoff = 18000.f * std::pow(900.f / 18000.f, t);  // 18 kHz beside it, 900 Hz at the edge
    float pan = 0;
    const float flat = std::sqrt(dx*dx + dy*dy);
    if (flat > 1.5f) {
        const float h = heading * 3.14159265f / 180.f;
        pan = 0.7f * (dx * std::cos(h) + dy * std::sin(h)) / flat;  // dot with the camera's right
    }
    const float a = (pan + 1.f) * 0.78539816f;
    const float l = 1.41421356f * std::cos(a), r = 1.41421356f * std::sin(a);
    return {gain * (l > 1 ? 1 : l), gain * (r > 1 ? 1 : r), cutoff};
}

}
