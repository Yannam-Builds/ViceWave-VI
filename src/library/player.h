// ViceWave's own music player: songs from a folder, decoded and queued here (no app to capture).
// One worker thread scans the folder, decodes ahead into a two-second buffer and keeps the queue; a second,
// low-priority thread measures loudness. The audio side pulls finished 48 kHz stereo samples with read().
#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "synced_lyrics.h"

namespace player {

using LogFn = void (*)(const char* line);

enum class Mood { Normal, Chase, HighSpeed, Rain, Night };

struct Settings {
    bool shuffle = true;
    bool autoplay = true;
    bool radioClock = true;      // songs keep moving while ViceWave isn't heard (not while paused)
    bool rememberPosition = false;
    bool level = true;           // even out song loudness
    float levelTarget = -14;     // LUFS
    int repeatCount = 1;         // how many more plays a repeat gives; 0 = until you stop it
    int crossfade = 3;           // seconds of equal-power crossfade between tracks; 0 = pure gapless
    bool lookUp = true;          // names and covers for songs imported from YouTube, from YouTube
    bool dynamicMood = true;     // switch to Chase / HighSpeed / Rain / Night subfolders when present
};

struct Status {
    bool ready = false;          // folder scanned
    int songs = 0;               // in the library
    bool playing = false;        // false: paused or nothing to play
    bool repeating = false;
    bool shuffle = true;
    bool hasLyrics = false;
    Mood activeMood = Mood::Normal;
    bool hasMoodFolders = false;
    std::string title, artist, album, lyric;
    std::wstring file, art;      // the song file; a cover image file beside it ("" if none)
    double position = 0, length = 0;   // seconds
    unsigned long long stamp = 0;      // GetTickCount64() of position
    int index = -1, count = 0;         // place in the queue
};

// The library and the queue, for lists (the phone app). Songs are named by an id that stays the same all session.
struct ResumePoint { int song = -1; double seconds = 0; std::wstring folder; };
ResumePoint resumePoint();
struct SongInfo {
    int id = -1;
    std::string title, artist, album;
    std::wstring file, cover;    // the song file; a cover image file beside it ("" if none)
    double seconds = 0;
    std::wstring folder;         // playlist path from the music folder, including shortcut names
};
struct Queue {
    std::vector<int> songs;      // ids, in play order
    int at = -1;                 // place of the song being heard
    bool scoped = false;         // playing one artist, album or folder only
};

void start(const std::wstring& musicFolder, const std::wstring& dataFolder, const Settings& settings, LogFn log);
void stop();
void configure(const Settings& settings);

void play();
void pause();
void toggle();
void next();
void previous();                 // restarts the song if more than 3 s in
void seekBy(double seconds);
void seekTo(double seconds);
// Plays a song now. `scope` limits the queue to these ids (one artist or album); empty is the whole library.
// A folder playlist supplies its own scope. id -1 starts the scope from its first song (shuffled when shuffle is on).
void playSong(int id, std::vector<int> scope = {}, std::wstring playlist = {});
// Plays a file from outside the library now (a song found by the phone's search); the queue goes on after it.
// cuts: parts of it to leave out, from and to in seconds, in order; lengths and places are then those of what is left.
struct File {
    std::wstring path, cover;
    std::string title, artist;
    std::vector<std::pair<double, double>> cuts;
};
void playFile(const File& file);
void queueFile(const File& file);   // after the one playing now, and those queued like this before
void holdFiles(bool on);            // more of them are coming: when the last one ends, wait for the next
void playQueued(int id);         // jumps to a song already in the queue
std::shared_ptr<const std::vector<SongInfo>> library();   // the same pointer until the library changes; never null
Queue queue();
bool songLyrics(const std::wstring& file, std::vector<lyrics::Line>& out);   // false: busy, ask again
void repeat();                   // toggle repeat of the song playing (Settings::repeatCount more plays)
void setShuffle(bool on);
void setMood(Mood mood, bool crossfadeNow = true);
bool removeCurrent(const std::wstring& expected = {});            // moves the file to removed-music and skips; false if it couldn't
void heard(bool on);             // whether ViceWave is the station being heard right now (radio clock)

// Pull up to `frames` stereo frames (48 kHz, 16-bit interleaved). Returns frames written; fewer (or 0)
// when paused or starved. Call from one audio thread.
size_t read(short* out, size_t frames);
size_t tryRead(short* out, size_t frames);
void preferGameOutput(bool active);
Status status();
std::wstring musicFolder();

}  // namespace player
