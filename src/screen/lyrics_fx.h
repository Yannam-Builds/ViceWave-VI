#pragma once
// The lyrics on the game's screen in a font of your choice, with fades and animations. Drawn in a small window of its own
// over the game, on a thread of its own; it draws only while something changes. Painter draws one picture without any
// window, so tools/lyrics_preview.cpp can look at every style.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace lyrics_fx {

constexpr const char* kFonts[] = {"Game", "Bahnschrift", "Segoe UI", "Trebuchet", "Georgia", "Impact", "Consolas", "Segoe Print", "Ink Free"};
constexpr const char* kAnimations[] = {"None", "Fade", "Move Up", "Zoom", "Sing Along"};
constexpr const char* kFades[] = {"Quick", "Normal", "Slow", "Very Slow"};
constexpr const char* kColours[] = {"White", "Cover Color", "Yellow", "Pink", "Blue", "Green"};
constexpr const char* kBackings[] = {"Shadow", "Outline", "Dark Box", "None"};
enum { GameFont = 0 };
// Sing Along lights up each word as it is sung, for songs whose lyrics time every word; other songs fade in.
// The last three are on hold, so no menu lists them.
enum Animation { None, Fade, Rise, Zoom, SingAlong, Words, Letters, Typewriter };
struct Word { double time; unsigned at; };   // at: its first letter's place in State::line
double fadeSeconds(int fade);

struct Look {
    int font = 1, animation = Fade, fade = 1, colour = 0, backing = 0;
    bool next = false;             // the coming line, smaller, under it
    float size = 21, x = 50, y = 82;   // size at 1080p; the middle and the top of the line, in percent of the game window
    bool operator==(const Look& o) const {
        return font == o.font && animation == o.animation && fade == o.fade && colour == o.colour && backing == o.backing &&
            next == o.next && size == o.size && x == o.x && y == o.y;
    }
};
struct State {
    std::wstring line, next, art;  // line: "" shows nothing. art: the cover, for Cover Color
    std::vector<Word> words;       // when each word of the line starts, if the song's lyrics say
    double begin = 0, length = 0;  // when the line starts in the song, and how long it lasts
    double position = 0;           // of the song, at stamp
    unsigned long long stamp = 0;  // GetTickCount64()
    bool playing = false;
    Look look;
};

class Painter {
public:
    Painter();
    ~Painter();
    // Premultiplied BGRA for a game window of w x h: where the picture goes (left, top) and its size. Null: nothing to show.
    struct Picture { const uint32_t* pixels = nullptr; int left = 0, top = 0, width = 0, height = 0; };
    Picture draw(const State& state, int w, int h, double seconds, double songSeconds);
    bool moving() const;           // draw again soon
    std::string error() const;
private:
    struct Parts;
    std::unique_ptr<Parts> p;
};

bool start();
void stop();
bool running();                    // false: draw the lyrics the old way
void update(const State& state);
std::string takeError();

}  // namespace lyrics_fx
