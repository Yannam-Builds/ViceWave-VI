// ViceWave (formerly Spotify Radio): a Kerosene addon that plays your PC's media on the Vice Spotify station.
//
// It controls whatever plays on Windows through the system media controls: Spotify, Spotifast, a YouTube tab in
// Chrome / Edge / Firefox, VLC, and any app that shows up in Windows' media flyout. The game itself is never
// controlled through the Windows media session. It plays on the Vice Spotify station (WKTT's slot) or with another configured trigger. On a GTA
// station, or out of the car with the engine off, it pauses. In a radio wheel on Vice Spotify: B next, X previous, Y volume. A player
// card in Spotify's style (drawn through ViceHook's overlay) shows the cover, title, artist and progress.
// No login, no web key, no helper program. This file is written from scratch.
//
// Build with build.bat, then copy SpotifyRadio.asi next to Kerosene.asi in the mods folder.
#define NOMINMAX
#include "kerosene_addon.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "natives.h"  // ViceHook SDK (and main.h: drawing, getPadState, blockGameInput)

#include "media.h"
#include "listening.h"
#include "wktt_station.h"
#include "native_listening.h"
#include "spatial.h"
#include "vicefx.h"
#include <algorithm>

namespace {

constexpr int kOnDemandIndex = 140;  // the radio menu's ON DEMAND tab is station 140 on 1.0.2.1

const char* const kModes[5]     = {"Radio OFF", "ON DEMAND", "Any Vehicle", "Button Only", "Vice Spotify"};
const char* const kSources[3]   = {"Any App", "Spotify (desktop)", "Spotifast"};
const char* const kCards[3]     = {"Off", "When Track Changes (5 sec)", "Always"};
const char* const kStyles[2]    = {"Classic", "Animated"};
const char* const kShrinks[3]   = {"Left", "Center", "Right"};

// The pad, through ViceHook's getPadState (newer than ViceHook 0.3.2, so looked up at run time).
struct Pad { unsigned short buttons; unsigned char lt, rt; short lx, ly, rx, ry; };
typedef BOOL (*GetPadFn)(Pad*);
GetPadFn g_getPad = nullptr;
constexpr unsigned short kB = 0x2000, kX = 0x4000, kY = 0x8000;

const KeroseneApiV1* g_api = nullptr;

bool g_enabled   = false;
int  g_mode      = 4;
wktt::Station g_station;
bool g_stationReady = false, g_stationReported = false;
int  g_source    = 0;
bool g_pauseExit = true;

// The card
int  g_card   = 1;    // 0 off, 1 briefly after a change, 2 always
int g_cardX = 100;
int g_cardY = 0;
int  g_size   = 100;  // percent

double g_clock = 0;
double g_showUntil = 0;
int g_lastStatus = media::NOT_RUNNING;
double g_previewUntil = 0;
int  g_style = 1;          // 0 classic (ViceHook overlay), 1 animated (ViceFX)
int g_shrink = 1;          // where the animated card shrinks to: 0 left, 1 centre, 2 right
bool g_viz = false;        // visualizer bars on the animated card
bool g_fxFailed = false;   // ViceFX couldn't start: the classic card stands in
vicefx::State g_fxLast;
media::State g_st{};
char g_lastTrack[192] = "";

// Covers: ViceHook can't free a texture, so each file is loaded once and kept.
struct ArtTex { char path[260]; int tex; };
ArtTex g_arts[128];  // a cover and its blurred background per track: 64 tracks a session
int g_artCount = 0;

// The game window's size in pixels (the overlay works in 0..1 of it).
float g_W = 2560, g_H = 1440;
double g_winCheck = -10;

double g_timer = 0;
spatial::Status g_loggedRoute = spatial::Status::Idle;
bool   g_wanted = false;     // the rules said "play" at the last check
bool   g_played = false;     // the play request for this ride has been sent
bool   g_warned = false;     // "start a player" shown for this ride
bool   g_inCar  = false;
bool g_nativeReady = false;      // radio wheel observer and receiver power read are attached
bool g_lastPowered = true;
uint64_t g_footSince = 0;        // when we last stood up out of a car (ms)
uint64_t g_speakerTune = 0;      // the radio prop tune that placed the speaker
bool g_propWasWktt = false;
Entity g_lastCar{};               // the car you last sat in
bool g_lastCarOn = false;         // ...and it was on Vice Spotify, switched on, when you got out
bool g_emitterCar = false;        // the outdoor speaker playing is that car, not a Radio prop
listening::Point g_carPos{};
// Loading straight into a car tuned to WKTT: the takeover waits for no station to be playing, so the
// car is tuned to OFF for a moment and back once Vice Spotify is in place (VISE's menu tunes the same way).
constexpr uint64_t kChangeEntityRadio = 0xBB4785FF35F169D8ull;   // AUDIO::_CHANGE_ENTITY_RADIO_STATION
constexpr Hash kRadioOff = 0x077E9145;
Entity g_retuneCar{};
bool g_retuneTried = false;       // the radio wheel showed Vice Spotify at the last check
// Y in the radio wheel steps the car radio and Clef headphones volume, like the Radio prop's own prompt.
constexpr int kLevels[3] = {100, 60, 30};
int g_level = 0;
double g_levelLog = 0;
char g_levelLine[200] = "";
bool g_speakerPlaced = false;
bool g_speakerNearby = false;
int g_speakerRange = 35;
listening::Point g_speaker{};
listening::Source g_listening = listening::Source::None;
bool   g_ride   = false;     // the addon played (or you pressed play) in this car: pause it when you get out
unsigned short g_prevButtons = 0;
bool   g_rbHeld = false, g_rbUsed = false;
KeroItem g_volItem = 0;
int g_volShown = -1;     // the volume the Volume row shows (read from the mixer)

char g_status[96] = "-";
char g_track[200] = "-";
char g_radio[96]  = "-";

void toast(const char* t) { if (g_api && g_api->notify) g_api->notify(g_api->context, t); }
void logInfo(const char* t) { if (g_api && g_api->log) g_api->log(g_api->context, KEROSENE_LOG_INFO, t); }

bool safeNow() {
    if (!PLAYER::PLAYER_PED_ID().valid()) return false;
    if (DLC::GET_IS_LOADING_SCREEN_ACTIVE()) return false;
    if (!CAM::IS_SCREEN_FADED_IN()) return false;
    return true;
}

struct Radio {
    bool inCar = false;
    int  index = -1;
    bool off = false;
    bool onDemand = false;
    bool spotify = false;
    bool powered = true;   // the receiver you're listening to (car radio or Clef headphones) is switched on
};

// The wheel's Turn Off keeps WKTT selected, so the station index alone can't tell on from off.
// In a car: that car's receiver "enabled" byte, as ViceWave reads it. On foot: the Clef headphones'.
// The wheel's own OFF state is the fallback when a read isn't available.
bool receiverPowered(bool inCar) {
    if (!g_nativeReady) return true;
    const bool wheelOn = native_listening::power.load() != native_listening::Power::Off;
    if (inCar) {
        const Entity vehicle = PED::GET_VEHICLE_PED_IS_USING(PLAYER::PLAYER_PED_ID(), FALSE);
        const int on = vehicle.valid() ? native_listening::vehiclePowered(&vehicle) : -1;
        return on < 0 ? wheelOn : on == 1;
    }
    if (native_listening::powerAvailable) return native_listening::headsetPowered();
    return wheelOn;
}

Radio readRadio() {
    Radio r;
    r.inCar = PED::IS_PED_IN_ANY_VEHICLE(PLAYER::PLAYER_PED_ID(), FALSE, FALSE, FALSE) != FALSE;
    // On foot this is the Clef headphones' station (255 with none on or tuned).
    r.index = AUDIO::GET_PLAYER_RADIO_STATION_INDEX();
    r.off = r.index < 0 || r.index > 254;
    r.onDemand = r.index == kOnDemandIndex;
    r.spotify = g_stationReady && r.index == wktt::slot &&
        static_cast<std::uint32_t>(AUDIO::GET_RADIO_STATION_NAME(r.index)) == wktt::key;
    if (r.spotify) r.powered = receiverPowered(r.inCar);
    return r;
}

const char* statusText(int s) {
    switch (s) {
        case media::PLAYING: return "Playing";
        case media::PAUSED:  return "Paused";
        case media::STOPPED: return "Stopped";
        default:             return "Nothing to control";
    }
}

void togglePlay(const media::State& st) {
    if (st.status == media::NOT_RUNNING) { toast("ViceWave: nothing is open to play."); return; }
    if (st.status == media::PLAYING) media::pause(); else media::play();
}

bool mediaHere() {
    return g_listening != listening::Source::None || (g_inCar && g_ride);
}

const char* sourceLabel() {
    switch (g_listening) {
        case listening::Source::Headphones: return "Clef headphones";
        case listening::Source::Speaker: return g_emitterCar ? "Car (outside)" : "Radio prop";
        default: return "Car radio";
    }
}

listening::Point playerLocation() {
    const auto p = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), FALSE);
    return {p.x, p.y, p.z};
}

// ---- the game window -------------------------------------------------------------------------------------------------

struct FindWin { DWORD pid; long area; float w, h; };
BOOL CALLBACK enumWin(HWND h, LPARAM l) {
    auto* f = reinterpret_cast<FindWin*>(l);
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != f->pid || !IsWindowVisible(h)) return TRUE;
    RECT r;
    if (!GetClientRect(h, &r)) return TRUE;
    const long a = (r.right - r.left) * (r.bottom - r.top);
    if (a > f->area) { f->area = a; f->w = float(r.right - r.left); f->h = float(r.bottom - r.top); }
    return TRUE;
}
void readWindow() {
    FindWin f{GetCurrentProcessId(), 0, 0, 0};
    EnumWindows(enumWin, reinterpret_cast<LPARAM>(&f));
    if (f.area > 0 && f.w > 100 && f.h > 100) { g_W = f.w; g_H = f.h; }
}

// ---- drawing in pixels -------------------------------------------------------------------------------------------------

float g_alpha = 1.0f;
uint32_t col(uint32_t rgb, float a = 1.0f) {
    const float v = a * g_alpha * 255.0f + 0.5f;
    return (rgb << 8) | static_cast<uint32_t>(v < 1.0f ? 1.0f : (v > 255.0f ? 255.0f : v));
}
// Snapped to whole pixels, so shapes built from rows or columns meet without gaps or overlaps.
void rectPx(float x, float y, float w, float h, uint32_t c) {
    const float x0 = floorf(x + 0.5f), y0 = floorf(y + 0.5f), x1 = floorf(x + w + 0.5f), y1 = floorf(y + h + 0.5f);
    if (x1 <= x0 || y1 <= y0) return;
    drawRect(x0 / g_W, y0 / g_H, (x1 - x0) / g_W, (y1 - y0) / g_H, c);
}
void imagePx(int tex, float x, float y, float w, float h, float a) {
    const float x0 = floorf(x + 0.5f), y0 = floorf(y + 0.5f);
    drawImage(tex, x0 / g_W, y0 / g_H, floorf(w + 0.5f) / g_W, floorf(h + 0.5f) / g_H, a * g_alpha);
}
// A rounded rectangle, built from one-pixel rows at the corners.
void roundPx(float x, float y, float w, float h, float r, uint32_t c) {
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    const int rows = static_cast<int>(ceilf(r));
    for (int i = 0; i < rows; ++i) {
        const float dy = r - (i + 0.5f);
        const float in = r - sqrtf(r * r - dy * dy > 0 ? r * r - dy * dy : 0);
        rectPx(x + in, y + i, w - 2 * in, 1, c);
        rectPx(x + in, y + h - i - 1, w - 2 * in, 1, c);
    }
    rectPx(x, y + rows, w, h - 2 * rows, c);
}
// A triangle pointing right (dir 1) or left (dir -1), from one-pixel columns.
void triPx(float x, float y, float w, float h, int dir, uint32_t c) {
    const int cols = static_cast<int>(ceilf(w));
    for (int i = 0; i < cols; ++i) {
        const float hh = h * (1.0f - (i + 0.5f) / w);
        const float cx = dir > 0 ? x + i : x + w - i - 1;
        rectPx(cx, y + (h - hh) / 2, 1, hh, c);
    }
}
void textPx(const char* t, float x, float y, float size, uint32_t c, int align) {
    drawText(t, x / g_W, y / g_H, size / g_H, c, align);
}

// Copies src into dst, at most maxChars characters (UTF-8), with "..." when it was cut.
void clip(char* dst, size_t cap, const char* src, int maxChars) {
    size_t i = 0;
    int chars = 0;
    while (src[i] && chars < maxChars) {
        ++i;
        while ((static_cast<unsigned char>(src[i]) & 0xC0) == 0x80) ++i;
        ++chars;
    }
    if (!src[i] && i < cap) { memcpy(dst, src, i + 1); return; }
    if (i + 4 > cap) i = cap - 4;
    while (i > 0 && (static_cast<unsigned char>(src[i]) & 0xC0) == 0x80) --i;
    memcpy(dst, src, i);
    memcpy(dst + i, "...", 4);
}

void fmtTime(char* out, size_t cap, long long ms) {
    const long long s = ms / 1000;
    if (s >= 3600) snprintf(out, cap, "%lld:%02lld:%02lld", s / 3600, (s / 60) % 60, s % 60);
    else snprintf(out, cap, "%lld:%02lld", s / 60, s % 60);
}

int artTexture(const char* path) {
    if (!path[0]) return -1;
    for (int i = 0; i < g_artCount; ++i)
        if (strcmp(g_arts[i].path, path) == 0) return g_arts[i].tex;
    if (g_artCount >= 128) return -1;
    ArtTex& a = g_arts[g_artCount++];
    snprintf(a.path, sizeof a.path, "%s", path);
    a.tex = createTexture(path);
    return a.tex;
}

// The player card. Laid out in reference pixels at 1080p and scaled to the window and the Size setting.
bool animatedCard() { return g_style == 1 && !g_fxFailed && vicefx::running(); }

void drawCard() {
    if (animatedCard()) return;
    const bool preview = g_clock < g_previewUntil;
    if (!preview) {
        if (!g_enabled || g_card == 0 || !mediaHere()) return;
        if (g_card == 1 && g_clock >= g_showUntil) return;
    }
    g_alpha = 1.0f;
    if (!preview && g_card == 1 && g_showUntil - g_clock < 0.4) g_alpha = static_cast<float>((g_showUntil - g_clock) / 0.4);

    const float s = std::min({(g_H / 1080.f) * (g_size / 100.f), g_W / 436.f, g_H / 168.f});
    const float W = 380.f * s, H = 112.f * s, margin = 28.f * s;
    const float x = margin + (g_W - 436.f * s) * (g_cardX / 100.f);
    const float y = margin + (g_H - 168.f * s) * (g_cardY / 100.f);
    auto X = [&](float px) { return x + px * s; };
    auto Y = [&](float px) { return y + px * s; };

    const media::State& st = g_st;
    const bool none = st.status == media::NOT_RUNNING;

    // Background: the cover, blurred and darkened, so the card takes the song's colours. Plain dark until it's ready.
    const int bg = none ? -1 : artTexture(st.bg);
    if (bg >= 0) imagePx(bg, x, y, W, H, 1.0f);
    else roundPx(x, y, W, H, 8 * s, col(0x181818, 0.97f));

    // Cover
    const int art = none ? -1 : artTexture(st.art);
    const int tex = art >= 0 ? art : artTexture(media::icon(media::ICON_BRAND));
    if (tex >= 0) imagePx(tex, X(12), Y(12), 88 * s, 88 * s, 1.0f);
    else roundPx(X(12), Y(12), 88 * s, 88 * s, 4 * s, col(0xFFFFFF, 0.08f));

    // Title and artist
    const float tx = X(112), tw = 256;
    char title[200], artist[120];
    clip(title, sizeof title, none ? "Nothing playing" : (st.title[0] ? st.title : st.track), static_cast<int>(tw / (16 * 0.56f)));
    const char* sub = none ? "Open Spotify or a video" : (st.artist[0] ? st.artist : st.app);
    clip(artist, sizeof artist, sub, static_cast<int>(tw / (13.5f * 0.52f)));
    textPx(title, tx, Y(15), 16 * s, col(0xFFFFFF), 0);
    textPx(artist, tx, Y(37), 13.5f * s, col(0xFFFFFF, 0.70f), 0);

    // Controls: previous, play / pause, next
    const float cx = X(112 + tw / 2), cy = Y(70);
    static int icons[4] = {-2, -2, -2, -2};  // smooth images from the media worker; -2 not loaded yet
    if (icons[0] == -2 && media::icon(0)[0])
        for (int i = 0; i < 4; ++i) icons[i] = createTexture(media::icon(i));
    const bool playing = st.status == media::PLAYING;
    const int btn = icons[playing ? media::ICON_PAUSE : media::ICON_PLAY];
    if (btn >= 0 && icons[media::ICON_PREV] >= 0 && icons[media::ICON_NEXT] >= 0) {
        imagePx(icons[media::ICON_PREV], cx - 51 * s, cy - 7 * s, 14 * s, 14 * s, 0.80f);
        imagePx(icons[media::ICON_NEXT], cx + 37 * s, cy - 7 * s, 14 * s, 14 * s, 0.80f);
        imagePx(btn, cx - 16 * s, cy - 16 * s, 32 * s, 32 * s, 1.0f);
    } else {  // drawn from rectangles until the images are ready
        const uint32_t grey = col(0xFFFFFF, 0.80f);
        rectPx(cx - 50 * s, cy - 6 * s, 2.5f * s, 12 * s, grey);
        triPx(cx - 47 * s, cy - 6 * s, 9 * s, 12 * s, -1, grey);
        triPx(cx + 38 * s, cy - 6 * s, 9 * s, 12 * s, 1, grey);
        rectPx(cx + 47.5f * s, cy - 6 * s, 2.5f * s, 12 * s, grey);
        roundPx(cx - 16 * s, cy - 16 * s, 32 * s, 32 * s, 16 * s, col(0xFFFFFF));
        if (playing) {
            rectPx(cx - 5 * s, cy - 6 * s, 3.5f * s, 12 * s, col(0x000000));
            rectPx(cx + 1.5f * s, cy - 6 * s, 3.5f * s, 12 * s, col(0x000000));
        } else {
            triPx(cx - 3.5f * s, cy - 6.5f * s, 10 * s, 13 * s, 1, col(0x000000));
        }
    }

    // Progress
    const float by = Y(97), bx0 = X(146), bx1 = X(334);
    float frac = 0;
    if (!none && st.durMs > 0 && st.posMs >= 0) {
        long long pos = st.posMs;
        if (st.status == media::PLAYING) pos += static_cast<long long>(GetTickCount64() - st.stamp);
        if (pos > st.durMs) pos = st.durMs;
        frac = static_cast<float>(pos) / static_cast<float>(st.durMs);
        char a[16], b[16];
        fmtTime(a, sizeof a, pos);
        fmtTime(b, sizeof b, st.durMs);
        textPx(a, X(140), Y(91), 11 * s, col(0xFFFFFF, 0.65f), 2);
        textPx(b, X(340), Y(91), 11 * s, col(0xFFFFFF, 0.65f), 0);
    }
    roundPx(bx0, by, bx1 - bx0, 4 * s, 2 * s, col(0xFFFFFF, 0.25f));
    if (frac > 0) roundPx(bx0, by, (bx1 - bx0) * frac, 4 * s, 2 * s, col(0xFFFFFF));
}

// ---- the animated card ----------------------------------------------------------------------------------------------
std::wstring wide(const char* utf8) {
    if (!utf8 || !*utf8) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    std::wstring out(n > 0 ? n - 1 : 0, L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out.data(), n);
    return out;
}

// Show Card decides when it's on screen, as for the classic card. Always: the full card for 5 s after a change,
// while paused, or with a radio wheel open on Vice Spotify, and the pill the rest of the time.
void pushCard() {
    if (g_style != 1 || g_fxFailed) { if (vicefx::running()) { vicefx::State off; vicefx::update(off); } return; }
    if (!vicefx::running()) {
        static bool tried = false;
        if (tried) { g_fxFailed = true; logInfo("vicewave: animated card unavailable, using the classic card"); return; }
        tried = true;
        if (!vicefx::start()) { g_fxFailed = true; logInfo("vicewave: animated card could not start, using the classic card"); return; }
    }
    const media::State& st = g_st;
    const bool preview = g_clock < g_previewUntil;
    const bool listening = g_enabled && mediaHere() && st.status != media::NOT_RUNNING;
    const bool recent = g_clock < g_showUntil;
    const bool wheel = g_nativeReady && native_listening::channel.load() == native_listening::Channel::Wktt &&
                       GetTickCount64() - native_listening::uiAt.load() < 1500;
    vicefx::State s;
    s.show = preview || (listening && safeNow() && (g_card == 2 || (g_card == 1 && recent)));
    s.expanded = preview || g_card == 1 || recent || wheel || st.status == media::PAUSED;
    s.playing = st.status == media::PLAYING;
    s.visualizer = g_viz && spatial::status() == spatial::Status::Playing;
    s.level = s.visualizer ? spatial::loudness() : 0;
    s.title = wide(st.title[0] ? st.title : (st.track[0] ? st.track : "Nothing playing"));
    s.artist = wide(st.artist[0] ? st.artist : st.app);
    s.art = wide(st.art);
    s.fallbackArt = wide(media::icon(media::ICON_BRAND));
    s.position = st.posMs >= 0 ? st.posMs / 1000.0 : -1;
    s.duration = st.durMs > 0 ? st.durMs / 1000.0 : -1;
    s.stamp = st.stamp;
    s.cardX = static_cast<float>(g_cardX);
    s.cardY = static_cast<float>(g_cardY);
    s.size = static_cast<float>(g_size);
    s.shrink = g_shrink;
    // Only when something changed: the card runs its own clock between updates.
    const auto& l = g_fxLast;
    const bool same = s.show == l.show && s.expanded == l.expanded && s.playing == l.playing && s.visualizer == l.visualizer &&
        !s.visualizer && s.title == l.title && s.artist == l.artist && s.art == l.art && s.duration == l.duration &&
        s.cardX == l.cardX && s.cardY == l.cardY && s.size == l.size && s.shrink == l.shrink && std::abs(s.position - l.position) < 0.01;
    if (same) return;
    g_fxLast = s;
    vicefx::update(s);
}

// ---- the pad ---------------------------------------------------------------------------------------------------------
// In a radio wheel showing Vice Spotify, while it plays: B next track, X previous track, Y volume High / Medium / Low
// (the Radio prop keeps its own volume prompt). The wheel counts as open while it keeps updating its labels.
void readButtons() {
    if (!g_getPad || !g_enabled || !g_nativeReady) return;
    Pad p{};
    if (!g_getPad(&p)) { g_prevButtons = 0; return; }
    const unsigned short now = p.buttons, pressed = now & ~g_prevButtons;
    g_prevButtons = now;
    if (!pressed || g_listening == listening::Source::None) return;
    if (native_listening::channel.load() != native_listening::Channel::Wktt ||
        GetTickCount64() - native_listening::uiAt.load() > 2000) return;
    if (pressed & kB) media::next();
    if (pressed & kX) media::prev();
    const bool ownVolume = g_listening != listening::Source::Speaker || g_emitterCar;
    if ((pressed & kY) && ownVolume) {
        g_level = (g_level + 1) % 3;
        g_timer = 1.0;   // apply the new gain on this frame's update, not the next quarter second
    }
}

void rules();
void pushCard();

void KEROSENE_CALL onTick(void*, double dt) {
    g_clock += dt;
    if (g_clock - g_winCheck > 2.0) { g_winCheck = g_clock; readWindow(); }
    readButtons();
    drawCard();

    g_timer += dt;
    if (g_timer < 0.25) return;
    g_timer = 0;
    rules();
    pushCard();
    for (const auto& line : vicefx::takeLog()) logInfo(line.c_str());
}

void rules() {
    const media::State st = media::get();
    g_st = st;
    if (st.status != g_lastStatus || strcmp(st.track, g_lastTrack) != 0) {
        g_lastStatus = st.status;
        if (mediaHere()) g_showUntil = g_clock + 5.0;
        snprintf(g_lastTrack, sizeof g_lastTrack, "%s", st.track);
    }
    if (st.status == media::NOT_RUNNING) snprintf(g_status, sizeof g_status, "%s", statusText(st.status));
    else snprintf(g_status, sizeof g_status, "%s (%s)", statusText(st.status), st.app);
    snprintf(g_track, sizeof g_track, "%s", st.track[0] ? st.track : "-");
    if (g_volItem && st.volume >= 0 && st.volume != g_volShown) {  // follow the mixer (the app or someone else changed it)
        g_volShown = st.volume;
        g_api->item_set_int(g_api->context, g_volItem, st.volume);
    }

    if (!safeNow()) { spatial::set({}, nullptr); return; }
    if (g_enabled && !g_stationReady && !g_stationReported) {
        const int tuned = AUDIO::GET_PLAYER_RADIO_STATION_INDEX();
        const auto result = g_station.prepare(tuned);
        g_stationReady = result == wktt::Station::Result::Ready;
        if (result == wktt::Station::Result::Waiting && tuned == static_cast<int>(wktt::slot) && !g_retuneTried &&
            PED::IS_PED_IN_ANY_VEHICLE(PLAYER::PLAYER_PED_ID(), FALSE, FALSE, FALSE) && nativeExists(kChangeEntityRadio)) {
            g_retuneTried = true;
            const Entity car = PED::GET_VEHICLE_PED_IS_USING(PLAYER::PLAYER_PED_ID(), FALSE);
            if (car.valid()) {
                vh::invoke<void>(kChangeEntityRadio, car, kRadioOff);
                g_retuneCar = car;
                logInfo("vicewave: car loaded on stock WKTT, tuning off for the takeover");
            }
        }
        if (g_stationReady && g_retuneCar.valid()) {
            if (ENTITY::DOES_ENTITY_EXIST(g_retuneCar)) vh::invoke<void>(kChangeEntityRadio, g_retuneCar, static_cast<Hash>(wktt::key));
            g_retuneCar = {};
            logInfo("vicewave: tuned the car back to Vice Spotify");
        }
        if (result != wktt::Station::Result::Waiting) {
            g_stationReported = true;
            logInfo(g_stationReady ? "vicewave: WKTT replaced at slot 20" :
                "vicewave: this game build's WKTT registry was not recognized");
            if (!g_stationReady) toast("ViceWave: WKTT takeover unavailable on this build.");
        }
    }
    if (g_enabled && g_stationReady && !g_nativeReady) {
        g_nativeReady = native_listening::attach();
        native_listening::observe(g_nativeReady);
        logInfo(!g_nativeReady ? "vicewave: radio wheel observer unavailable; power off in the wheel won't pause" :
            native_listening::powerAvailable ? "vicewave: radio wheel observer and receiver power read attached" :
            "vicewave: radio wheel observer attached; receiver power read unavailable, using wheel prompts");
        if (g_nativeReady && !native_listening::vehicleReceiver)
            logInfo("vicewave: car receiver read unavailable, using the wheel's OFF state in cars");
    }
    const Radio r = readRadio();
    const bool wasInCar = g_inCar;
    g_inCar = r.inCar;
    if (wasInCar != r.inCar && !r.inCar) g_footSince = GetTickCount64();
    if (wasInCar && !r.inCar && g_ride && !g_wanted) {  // out of the car after playing by the button
        if (g_enabled && g_pauseExit && st.status == media::PLAYING) media::pause();
        g_ride = false;
    }
    if (!r.inCar) snprintf(g_radio, sizeof g_radio, "On foot");
    else if (r.spotify && !r.powered) snprintf(g_radio, sizeof g_radio, "Vice Spotify (switched off)");
    else if (r.spotify) snprintf(g_radio, sizeof g_radio, "Vice Spotify");
    else if (r.onDemand) snprintf(g_radio, sizeof g_radio, "ON DEMAND (station %d)", r.index);
    else if (r.off) snprintf(g_radio, sizeof g_radio, "Radio off (station %d)", r.index);
    else snprintf(g_radio, sizeof g_radio, "Station %d", r.index);

    if (!g_enabled) { g_wanted = false; g_played = false; g_warned = false; spatial::set({}, nullptr); return; }

    if (r.inCar && g_stationReady && AUDIO::IS_RADIO_RETUNING()) return;

    if (r.spotify && r.powered != g_lastPowered) {
        g_lastPowered = r.powered;
        logInfo(r.powered ? (r.inCar ? "vicewave: car radio switched on" : "vicewave: headphones switched on")
                          : (r.inCar ? "vicewave: car radio switched off" : "vicewave: headphones switched off"));
    }

    // The car you're in: remember it, and whether it was playing Vice Spotify, for when you get out.
    if (r.inCar) {
        // The car's wheel drives the same station / power signals a Radio prop uses, so a prop
        // tuned earlier can't be trusted after this. Tune it again to hear it.
        if (g_speakerPlaced) { g_speakerPlaced = g_speakerNearby = false; logInfo("vicewave: in a car, forgetting the Radio prop"); }
        g_lastCar = PED::GET_VEHICLE_PED_IS_USING(PLAYER::PLAYER_PED_ID(), FALSE);
        g_lastCarOn = r.spotify && r.powered;
    }
    // Out of it with the engine running and the radio on: it keeps playing from the car, like any car radio.
    // Engine off, radio off, or the car gone: that stops it.
    bool carOutside = false, carStopped = false;
    if (!r.inCar && g_lastCarOn) {
        if (g_nativeReady && g_lastCar.valid() && ENTITY::DOES_ENTITY_EXIST(g_lastCar)) {
            const int on = native_listening::vehiclePowered(&g_lastCar);
            const int engine = native_listening::vehicleCanPlay(&g_lastCar);
            carOutside = on != 0 && engine == 1;
            if (carOutside) {
                const auto c = ENTITY::GET_ENTITY_COORDS(g_lastCar, FALSE);
                g_carPos = {c.x, c.y, c.z};
            }
        }
        if (!carOutside) {
            g_lastCarOn = false;
            carStopped = true;
            logInfo("vicewave: parked car's engine or radio is off, stopping");
        }
    }

    // Clef headphones: on foot, tuned to the Spotify station, and switched on.
    const bool headgear = !r.inCar && r.spotify && r.powered;

    // The Radio prop: tuning one to the Spotify station on foot pins the speaker where you stand.
    // Its own Turn Off / Volume prompts come from the radio wheel observer.
    bool propOn = false;
    if (!r.inCar && r.spotify && g_nativeReady) g_speakerTune = native_listening::tuneAt.load();  // the headphones' own wheel
    if (!r.inCar && r.off && g_nativeReady) {
        using namespace native_listening;
        const auto tuned = tuneAt.load();
        const auto ch = channel.load();
        if (ch == Channel::Other) g_speakerPlaced = false;                       // retuned to a stock station
        else if (ch == Channel::Wktt && tuned && tuned != g_speakerTune && tuned > g_footSince &&
                 (!g_propWasWktt || !g_speakerPlaced)) {   // a new tune, not the wheel refreshing its label
            const auto position = playerLocation();
            if (std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z)) {
                g_speaker = position;
                g_speakerPlaced = true;
                logInfo("vicewave: radio prop tuned, speaker pinned here");
            }
            g_speakerTune = tuned;
        }
        propOn = g_speakerPlaced && ch == Channel::Wktt && power.load() != Power::Off;
    }
    if (g_nativeReady) g_propWasWktt = native_listening::channel.load() == native_listening::Channel::Wktt;
    const float radius = static_cast<float>(g_speakerRange) + (g_speakerNearby ? 3.0f : 0.0f);
    const auto here = playerLocation();
    const bool nearProp = propOn && listening::withinRange(here, g_speaker, radius);
    const bool nearCar = carOutside && listening::withinRange(here, g_carPos, radius);
    g_emitterCar = !nearProp && nearCar;
    g_speakerNearby = nearProp || nearCar;
    const bool carSelected = (r.spotify && r.powered) || (g_mode == 0 && r.off) || (g_mode == 1 && r.onDemand) || g_mode == 2;
    g_listening = listening::choose(r.inCar, carSelected, headgear, g_speakerNearby);
    const bool want = g_listening != listening::Source::None;
    // Spotify and Spotifast are captured by name; any other player (a browser, VLC...) is found as
    // whatever app plays on an output other than the default one.
    const wchar_t* target = strcmp(st.app, "Spotifast") == 0 ? L"spotifast.exe" :
                            strcmp(st.app, "Spotify") == 0 ? L"spotify.exe" : L"";
    const bool capture = want && st.status != media::NOT_RUNNING;
    spatial::Mix mix{};
    if (capture && g_listening == listening::Source::Speaker) {
        const auto cam = CAM::GET_GAMEPLAY_CAM_ROT(2);
        const float level = g_emitterCar ? kLevels[g_level] / 100.f : static_cast<float>(native_listening::volume.load()) / 100.f;
        const auto e = listening::speaker(here, g_emitterCar ? g_carPos : g_speaker, cam.z, static_cast<float>(g_speakerRange), level);
        mix = {spatial::Mode::Emitter, e.left, e.right, e.cutoff};
    } else if (capture && g_listening == listening::Source::Headphones) {
        const float v = kLevels[g_level] / 100.f;
        mix = {spatial::Mode::Headphones, v, v};
    } else if (capture) {
        const float v = kLevels[g_level] / 100.f;
        mix = {spatial::Mode::Cabin, v, v};
    }
    spatial::set(mix, target);

    // While listening: a line when what plays changes, or when it plays but nothing reaches the speakers.
    if (want && g_clock - g_levelLog >= 3.0) {
        g_levelLog = g_clock;
        const auto lv = spatial::level();
        const char* route = "idle";
        switch (spatial::status()) {
            case spatial::Status::NeedsRoute: route = "needs-route"; break;
            case spatial::Status::WaitingForAudio: route = "waiting"; break;
            case spatial::Status::Playing: route = "playing"; break;
            case spatial::Status::Unavailable: route = "unavailable"; break;
            default: break;
        }
        char line[200];
        snprintf(line, sizeof line, "vicewave: %s, app %s %s, route %s, gain %.2f/%.2f, in %.2f out %.2f",
            sourceLabel(), st.app[0] ? st.app : "-", statusText(st.status), route, mix.left, mix.right, lv.in, lv.out);
        char key[200];   // the line without the levels: log when what plays changes, or when nothing reaches the speakers
        snprintf(key, sizeof key, "%s|%s|%d|%s|%.2f|%.2f", sourceLabel(), st.app, st.status, route, mix.left, mix.right);
        const bool silent = st.status == media::PLAYING && spatial::status() == spatial::Status::Playing && lv.out < 0.01f;
        if (strcmp(key, g_levelLine) != 0 || silent) { logInfo(line); snprintf(g_levelLine, sizeof g_levelLine, "%s", key); }
    }
    const auto route = spatial::status();
    if (route != g_loggedRoute) {
        g_loggedRoute = route;
        if (route == spatial::Status::Playing) logInfo("vicewave: captured app audio and opened routed playback");
        if (route == spatial::Status::NeedsRoute) logInfo("vicewave: waiting for the selected app on a separate output");
        if (route == spatial::Status::Unavailable) logInfo("vicewave: Windows capture or playback failed");
    }
    if (want && !r.inCar) snprintf(g_radio, sizeof g_radio, "%s", sourceLabel());

    if (want && !g_wanted) {  // just got in, or just tuned to the trigger
        g_showUntil = g_clock + 5.0;
        g_played = false;
        g_warned = false;
        logInfo("vicewave: playing rules met");
    }
    if (want) {
        if (!g_played) {
            if (st.status == media::NOT_RUNNING) {
                if (!g_warned) { g_warned = true; toast("ViceWave: open Spotify, a video or any music app and I'll play it."); }
            } else {
                g_played = true;
                g_ride = true;
                if (st.status != media::PLAYING) media::play();
            }
        }
    } else if (g_wanted) {  // got out, tuned away, or switched the receiver off
        const bool switchedOff = carStopped || (r.spotify && !r.powered) ||
            (g_speakerPlaced && native_listening::power.load() == native_listening::Power::Off);
        if ((g_pauseExit || switchedOff) && st.status == media::PLAYING) media::pause();
        g_ride = false;
    }
    g_wanted = want;
}

void resetRide() {
    spatial::set({}, nullptr);
    g_wanted = false; g_played = false; g_warned = false; g_ride = false;
    g_listening = listening::Source::None;
    g_showUntil = 0;
}
void KEROSENE_CALL clearSpeaker(void*) { g_speakerPlaced = g_speakerNearby = false; }
void KEROSENE_CALL onRange(void*, int32_t v) { g_speakerRange = v < 5 ? 5 : v > 100 ? 100 : v; }
void preview() { g_previewUntil = g_clock + 8.0; }
void KEROSENE_CALL onEnabled(void*, int32_t v) {
    if (!v && g_enabled && mediaHere() && media::get().status == media::PLAYING) media::pause();
    g_enabled = v != 0;
    if (g_nativeReady) native_listening::observe(g_enabled);
    if (!g_enabled) {
        g_station.restore();
        g_stationReady = false;
        g_stationReported = false;
    }
    resetRide();
}
void KEROSENE_CALL onMode(void*, int32_t v)      { g_mode = (v >= 0 && v <= 4) ? v : 4; resetRide(); }
void KEROSENE_CALL onSource(void*, int32_t v)    { g_source = (v >= 0 && v <= 2) ? v : 0; media::setSource(g_source); }
void KEROSENE_CALL onPauseExit(void*, int32_t v) { g_pauseExit = v != 0; }
void KEROSENE_CALL onCard(void*, int32_t v)      { g_card = std::clamp(v, 0, 2); }
void KEROSENE_CALL onCardX(void*, int32_t v) { g_cardX = std::clamp(v, 0, 100); preview(); }
void KEROSENE_CALL onCardY(void*, int32_t v) { g_cardY = std::clamp(v, 0, 100); preview(); }
void KEROSENE_CALL onSize(void*, int32_t v)      { g_size = v < 50 ? 50 : (v > 200 ? 200 : v); preview(); }
void KEROSENE_CALL onPreview(void*)              { preview(); }
void KEROSENE_CALL onStyle(void*, int32_t v)     { g_style = v == 0 ? 0 : 1; preview(); }
void KEROSENE_CALL onViz(void*, int32_t v)       { g_viz = v != 0; }
void KEROSENE_CALL onShrink(void*, int32_t v)    { g_shrink = std::clamp(v, 0, 2); }

void KEROSENE_CALL onVolume(void*, int32_t v) {
    if (g_volShown < 0) return;   // nothing read from the mixer yet: never push the row's default (100) onto the app
    if (v == g_volShown) return;  // the row was only brought in line with the mixer
    g_volShown = v;
    media::setVolume(v);
}
void stepVolume(int d) {
    const int base = g_volShown >= 0 ? g_volShown : media::get().volume;
    if (base < 0) { toast("ViceWave: the player's volume isn't in Windows' mixer."); return; }
    int v = base + d; v = v < 0 ? 0 : (v > 100 ? 100 : v);
    g_volShown = v;
    media::setVolume(v);
    if (g_volItem) g_api->item_set_int(g_api->context, g_volItem, v);
}
void KEROSENE_CALL onVolUp(void*)   { stepVolume(10); }
void KEROSENE_CALL onVolDown(void*) { stepVolume(-10); }
void KEROSENE_CALL onToggle(void*) { togglePlay(media::get()); if (g_inCar) g_ride = true; }
void KEROSENE_CALL onNext(void*) { media::next(); }
void KEROSENE_CALL onPrev(void*) { media::prev(); }

void KEROSENE_CALL txtStatus(void*, char* out, uint32_t cap) { snprintf(out, cap, "%s", g_status); }
void KEROSENE_CALL txtTrack(void*, char* out, uint32_t cap)  { snprintf(out, cap, "%s", g_track); }
void KEROSENE_CALL txtRoute(void*, char* out, uint32_t cap) {
    const char* text = "Idle";
    switch (spatial::status()) {
        case spatial::Status::Idle: break;
        case spatial::Status::NeedsRoute: text = "Waiting for your music app on a separate Windows output"; break;
        case spatial::Status::WaitingForAudio: text = "Waiting for audio samples"; break;
        case spatial::Status::Playing: text = "Routed audio playing"; break;
        case spatial::Status::Unavailable: text = "Windows audio capture or playback failed"; break;
    }
    snprintf(out, cap, "%s", text);
}

void KEROSENE_CALL txtRadio(void*, char* out, uint32_t cap)  { snprintf(out, cap, "%s", g_radio); }
void KEROSENE_CALL txtHeadgear(void*, char* out, uint32_t cap) {
    snprintf(out, cap, "%s", g_listening == listening::Source::Headphones ? "Playing" :
        "Equip from the Items wheel, tune to Vice Spotify");
}
void KEROSENE_CALL txtProp(void*, char* out, uint32_t cap) {
    snprintf(out, cap, "%s", g_listening == listening::Source::Speaker ? "Playing" :
        g_speakerPlaced ? "Tuned, out of range or switched off" : "Tune a Radio to Vice Spotify");
}

// "Turn Everything Off": stop controlling media. Whatever it is doing stays.
void KEROSENE_CALL onEffectsOff(void*, const KeroEventV1*) { onEnabled(nullptr, 0); clearSpeaker(nullptr); }

}  // namespace

extern "C" {
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 1;
    snprintf(out->id, sizeof out->id, "local.pranav.spotify-radio");
    snprintf(out->name, sizeof out->name, "ViceWave");
    snprintf(out->version, sizeof out->version, "1.0.1-rc1");
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (api->size < sizeof(KeroseneApiV1) || !KEROSENE_API_HAS(api, item_set_saved) || !KEROSENE_API_HAS(api, subscribe))
        return KEROSENE_UNSUPPORTED_ABI;
    g_api = api;
    void* c = api->context;
    resetRide();
    g_timer = 0;
    g_prevButtons = 0;
    g_rbHeld = false;
    g_volItem = 0;
    g_volShown = -1;
    if (HMODULE vh = GetModuleHandleW(L"ViceHook.dll")) g_getPad = (GetPadFn)GetProcAddress(vh, "getPadState");
    if (!g_getPad) logInfo("vicewave: this ViceHook has no getPadState, pad buttons are off");

    media::start();
    spatial::start();
    api->register_tick(c, onTick, nullptr);
    api->subscribe(c, KEROSENE_EVENT_EFFECTS_OFF, onEffectsOff, nullptr);

    const KeroMenu page = api->menu_create(c, "ViceWave");

    api->add_header(c, page, "Car Radio");
    api->item_set_saved(c, api->add_toggle(c, page, "Enabled", "Plays and pauses your PC's media by the rules below. Off by default: nothing is touched until you switch this on.", 0, onEnabled, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Play On", "Radio OFF: plays when you switch the car radio off, pauses when you tune to a station. ON DEMAND: the same with the radio's ON DEMAND tab. Any Vehicle: in every car. Button Only: only when you press Play in Controls below. Vice Spotify: tune the radio to Vice Spotify, the station that replaces WKTT (the default).", kModes, 5, 4, onMode, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Player", "Any App: whatever plays on Windows (Spotify, Spotifast, YouTube in a browser, VLC...), never the game. Or keep it to one app.", kSources, 3, 0, onSource, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Pause On Exit", "Pause when you tune away, walk out of range, or get out of a car with its engine off. A car left running keeps playing outside. On by default.", 1, onPauseExit, nullptr), 1);


    api->add_header(c, page, "On Foot");
    api->add_info(c, page, "Clef Headphones", "Equip them from the Items wheel and tune to Vice Spotify. Turn Off in their wheel pauses. Y in the wheel: volume.", txtHeadgear, nullptr);
    api->add_info(c, page, "Radio Prop", "Tune a Radio to Vice Spotify. It fades and muffles as you walk away, and follows its Turn Off and Volume.", txtProp, nullptr);
    api->add_action(c, page, "Forget Radio Prop", "Stop playing from the last Radio you tuned.", clearSpeaker, nullptr);
    api->item_set_saved(c, api->add_int(c, page, "Radio Prop Range", "How far the Radio prop carries, in metres.", 35, 5, 100, 5, "%d m", onRange, nullptr), 1);

    api->add_header(c, page, "Player Card");
    api->item_set_saved(c, api->add_list(c, page, "Card Style", "Animated: the card shrinks into a pill and slides, fades and morphs smoothly (drawn on the GPU in its own small window). Classic: the original card drawn by ViceHook.", kStyles, 2, 1, onStyle, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Shrink To", "Animated card only: where the card shrinks into the pill. Center keeps it in place; Left or Right pulls it to that edge.", kShrinks, 3, 1, onShrink, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Visualizer", "Animated card only: bars behind the card that move with the music's loudness.", 0, onViz, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Show Card", "When the player card is on screen: always while listening, off, or for 5 seconds when the track changes.", kCards, 3, 1, onCard, nullptr), 1);
    api->item_set_saved(c, api->add_int(c, page, "Card X", "Horizontal position. 0% is left, 100% is right. Previews while you adjust.", 100, 0, 100, 1, "%d%%", onCardX, nullptr), 1);
    api->item_set_saved(c, api->add_int(c, page, "Card Y", "Vertical position. 0% is top, 100% is bottom. Previews while you adjust.", 0, 0, 100, 1, "%d%%", onCardY, nullptr), 1);
    api->item_set_saved(c, api->add_int(c, page, "Card Size", "Scales the player card.", 100, 50, 200, 5, "%d%%", onSize, nullptr), 1);
    api->add_action(c, page, "Preview Card", "Shows the card for a few seconds, anywhere, to check where it sits.", onPreview, nullptr);

    api->add_header(c, page, "Controls");
    api->add_action(c, page, "Play / Pause", "Play or pause.", onToggle, nullptr);
    api->add_action(c, page, "Next", "Next track or video.", onNext, nullptr);
    api->add_action(c, page, "Previous", "Previous track or video.", onPrev, nullptr);
    g_volItem = api->add_int(c, page, "Volume", "The player's own volume in Windows' mixer (Spotify, Spotifast, the browser...). The game's volume is never changed.", 100, 0, 100, 5, "%d%%", onVolume, nullptr);
    api->add_action(c, page, "Volume Up", "+10%.", onVolUp, nullptr);
    api->add_action(c, page, "Volume Down", "-10%.", onVolDown, nullptr);

    api->add_header(c, page, "Now");
    api->add_info(c, page, "Playing", "What is being controlled, and its state.", txtStatus, nullptr);
    api->add_info(c, page, "Title", "The current track or video.", txtTrack, nullptr);
    api->add_info(c, page, "Radio", "What the game reports for the car radio.", txtRadio, nullptr);
    api->add_info(c, page, "Audio Route", "Send your music app (Spotify, Spotifast, a browser, VLC...) to a separate Windows output you don't listen to, and ViceWave plays it in the game.", txtRoute, nullptr);
    return KEROSENE_OK;
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    g_enabled = false;
    vicefx::stop();
    g_station.restore();
    g_api = nullptr;
    spatial::stop();
    media::stop();
}
}
