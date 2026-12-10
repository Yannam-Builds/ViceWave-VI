// Spotify Radio: a Kerosene addon that plays your PC's media in your cars.
//
// It controls whatever plays on Windows through the system media controls: Spotify, Spotifast, a YouTube tab in
// Chrome / Edge / Firefox, VLC, and any app that shows up in Windows' media flyout. The game itself is never
// controlled. With the car radio off (or on its ON DEMAND tab, or in any car, as you choose) it plays; on a GTA
// station, or out of the car, it pauses. Right stick held + d-pad up / right / left: play-pause, next, previous. A player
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

namespace {

constexpr int kOnDemandIndex = 140;  // the radio menu's ON DEMAND tab is station 140 on 1.0.2.1

const char* const kModes[4]     = {"Radio OFF", "ON DEMAND", "Any Vehicle", "Button Only"};
const char* const kSources[3]   = {"Any App", "Spotify (desktop)", "Spotifast"};
const char* const kButtons[3]   = {"Off", "Right Stick + D-pad", "A Play-Pause, X Next"};
const char* const kCards[3]     = {"Off", "Auto (few seconds)", "Always"};
const char* const kPositions[6] = {"Top right", "Top left", "Top centre", "Bottom right", "Bottom left", "Bottom centre"};

// The pad, through ViceHook's getPadState (newer than ViceHook 0.3.2, so looked up at run time).
struct Pad { unsigned short buttons; unsigned char lt, rt; short lx, ly, rx, ry; };
typedef BOOL (*GetPadFn)(Pad*);
GetPadFn g_getPad = nullptr;
constexpr unsigned short kA = 0x1000, kX = 0x4000, kRS = 0x0080;
constexpr unsigned short kUp = 0x0001, kLeft = 0x0004, kRight = 0x0008;

const KeroseneApiV1* g_api = nullptr;

bool g_enabled   = false;
int  g_mode      = 0;
int  g_source    = 0;
int  g_buttons   = 1;
bool g_pauseExit = true;

// The card
int  g_card   = 1;    // 0 off, 1 a few seconds after something changes, 2 always
int  g_pos    = 0;    // kPositions
int  g_nudgeX = 0;    // percent of the window, + is right
int  g_nudgeY = 0;    // percent of the window, + is down
int  g_size   = 100;  // percent

double g_clock = 0;
double g_showUntil = 0;
double g_previewUntil = 0;
media::State g_st{};
char g_lastTrack[192] = "";
int  g_lastStatus = -9;

// Covers: ViceHook can't free a texture, so each file is loaded once and kept.
struct ArtTex { char path[260]; int tex; };
ArtTex g_arts[128];  // a cover and its blurred background per track: 64 tracks a session
int g_artCount = 0;

// The game window's size in pixels (the overlay works in 0..1 of it).
float g_W = 2560, g_H = 1440;
double g_winCheck = -10;

double g_timer = 0;
bool   g_wanted = false;     // the rules said "play" at the last check
bool   g_played = false;     // the play request for this ride has been sent
bool   g_warned = false;     // "start a player" shown for this ride
bool   g_inCar  = false;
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
};

Radio readRadio() {
    Radio r;
    r.inCar = PED::IS_PED_IN_ANY_VEHICLE(PLAYER::PLAYER_PED_ID(), FALSE, FALSE, FALSE) != FALSE;
    if (!r.inCar) return r;
    r.index = AUDIO::GET_PLAYER_RADIO_STATION_INDEX();
    r.off = r.index < 0 || r.index > 254;
    r.onDemand = r.index == kOnDemandIndex;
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
    if (st.status == media::NOT_RUNNING) { toast("Spotify Radio: nothing is open to play."); return; }
    if (st.status == media::PLAYING) media::pause(); else media::play();
}

void showCard(double secs = 6.0) { g_showUntil = g_clock + secs; }
bool mediaHere() { return g_inCar && (g_wanted || g_ride); }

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
void drawCard() {
    const bool preview = g_clock < g_previewUntil;
    if (!preview) {
        if (!g_enabled || g_card == 0 || !mediaHere()) return;
        if (g_card == 1 && g_clock >= g_showUntil) return;
    }
    g_alpha = 1.0f;
    if (!preview && g_card == 1 && g_showUntil - g_clock < 0.4) g_alpha = static_cast<float>((g_showUntil - g_clock) / 0.4);

    const float s = (g_H / 1080.0f) * (g_size / 100.0f);
    const float W = 380 * s, H = 112 * s, margin = 28 * s;
    float x = 0, y = 0;
    switch (g_pos) {
        case 0: x = g_W - margin - W; y = margin; break;
        case 1: x = margin;           y = margin; break;
        case 2: x = (g_W - W) / 2;    y = margin; break;
        case 3: x = g_W - margin - W; y = g_H - margin - H; break;
        case 4: x = margin;           y = g_H - margin - H; break;
        default: x = (g_W - W) / 2;   y = g_H - margin - H; break;
    }
    x += g_W * g_nudgeX / 100.0f;
    y += g_H * g_nudgeY / 100.0f;
    auto X = [&](float px) { return x + px * s; };
    auto Y = [&](float px) { return y + px * s; };

    const media::State& st = g_st;
    const bool none = st.status == media::NOT_RUNNING;

    // Background: the cover, blurred and darkened, so the card takes the song's colours. Plain dark until it's ready.
    const int bg = none ? -1 : artTexture(st.bg);
    if (bg >= 0) imagePx(bg, x, y, W, H, 1.0f);
    else roundPx(x, y, W, H, 8 * s, col(0x181818, 0.97f));

    // Cover
    const int tex = none ? -1 : artTexture(st.art);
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

// ---- the pad ---------------------------------------------------------------------------------------------------------
// Hold the right stick in (the game only looks behind) and press the d-pad: up plays / pauses, right is next, left is
// previous. While the stick is held the game doesn't see the d-pad, A or B, so no indicator, phone or menu opens.
// RB is left alone: Kerosene opens its menu with RB + d-pad left. Only while media belongs in this car (or Manual
// Only, in a car).
void readButtons() {
    if (!g_getPad || !g_enabled || g_buttons == 0) return;
    Pad p{};
    if (!g_getPad(&p)) { g_prevButtons = 0; return; }
    const unsigned short now = p.buttons, pressed = now & ~g_prevButtons;
    g_prevButtons = now;
    if (!g_inCar) return;  // the buttons work in any car, whatever the radio plays

    if (g_buttons == 1) {
        if (!(now & kRS)) return;
        blockGameInput(VH_BLOCK_PAD_NAV);
        if (pressed & kUp)    { togglePlay(media::get()); g_played = true; g_ride = true; showCard(); }
        if (pressed & kRight) { media::next(); showCard(); }
        if (pressed & kLeft)  { media::prev(); showCard(); }
        return;
    }
    if (!mediaHere()) return;  // A and X steer the car too: only while your music plays in it
    if (pressed & kA) { togglePlay(media::get()); g_played = true; g_ride = true; showCard(); }
    if (pressed & kX) { media::next(); showCard(); }
}

void KEROSENE_CALL onTick(void*, double dt) {
    g_clock += dt;
    if (g_clock - g_winCheck > 2.0) { g_winCheck = g_clock; readWindow(); }
    readButtons();
    drawCard();

    g_timer += dt;
    if (g_timer < 0.25) return;
    g_timer = 0;

    const media::State st = media::get();
    g_st = st;
    if (strcmp(st.track, g_lastTrack) != 0 || st.status != g_lastStatus) {  // a new track, or play / pause
        snprintf(g_lastTrack, sizeof g_lastTrack, "%s", st.track);
        g_lastStatus = st.status;
        if (mediaHere()) showCard();
    }
    if (st.status == media::NOT_RUNNING) snprintf(g_status, sizeof g_status, "%s", statusText(st.status));
    else snprintf(g_status, sizeof g_status, "%s (%s)", statusText(st.status), st.app);
    snprintf(g_track, sizeof g_track, "%s", st.track[0] ? st.track : "-");
    if (g_volItem && st.volume >= 0 && st.volume != g_volShown) {  // follow the mixer (the app or someone else changed it)
        g_volShown = st.volume;
        g_api->item_set_int(g_api->context, g_volItem, st.volume);
    }

    if (!safeNow()) return;  // loading screens and fades keep whatever was decided before
    const Radio r = readRadio();
    const bool wasInCar = g_inCar;
    g_inCar = r.inCar;
    if (wasInCar && !r.inCar && g_ride && !g_wanted) {  // out of the car after playing by the button
        if (g_enabled && g_pauseExit && st.status == media::PLAYING) media::pause();
        g_ride = false;
    }
    if (!r.inCar) snprintf(g_radio, sizeof g_radio, "On foot");
    else if (r.onDemand) snprintf(g_radio, sizeof g_radio, "ON DEMAND (station %d)", r.index);
    else if (r.off) snprintf(g_radio, sizeof g_radio, "Radio off (station %d)", r.index);
    else snprintf(g_radio, sizeof g_radio, "Station %d", r.index);

    if (!g_enabled) { g_wanted = false; g_played = false; g_warned = false; return; }

    bool want = false;
    if (r.inCar) {
        if (g_mode == 0) want = r.off;
        else if (g_mode == 1) want = r.onDemand;
        else if (g_mode == 2) want = true;
    }

    if (want && !g_wanted) {  // just got in, or just tuned to the trigger
        g_played = false;
        g_warned = false;
        showCard(8.0);
        logInfo("spotify radio: playing rules met");
    }
    if (want) {
        if (!g_played) {
            if (st.status == media::NOT_RUNNING) {
                if (!g_warned) { g_warned = true; toast("Spotify Radio: open Spotify, Spotifast or a video and I'll play it."); }
            } else {
                g_played = true;
                g_ride = true;
                if (st.status != media::PLAYING) media::play();
            }
        }
    } else if (g_wanted) {  // got out, or tuned away
        if (g_pauseExit && st.status == media::PLAYING) media::pause();
        g_ride = false;
    }
    g_wanted = want;
}

void resetRide() { g_wanted = false; g_played = false; g_warned = false; g_ride = false; }
void preview() { g_previewUntil = g_clock + 8.0; }
void KEROSENE_CALL onEnabled(void*, int32_t v)   { g_enabled = v != 0; resetRide(); }
void KEROSENE_CALL onMode(void*, int32_t v)      { g_mode = (v >= 0 && v <= 3) ? v : 0; resetRide(); }
void KEROSENE_CALL onSource(void*, int32_t v)    { g_source = (v >= 0 && v <= 2) ? v : 0; media::setSource(g_source); }
void KEROSENE_CALL onButtons(void*, int32_t v)   { g_buttons = (v >= 0 && v <= 2) ? v : 0; }
void KEROSENE_CALL onPauseExit(void*, int32_t v) { g_pauseExit = v != 0; }
void KEROSENE_CALL onCard(void*, int32_t v)      { g_card = (v >= 0 && v <= 2) ? v : 1; }
void KEROSENE_CALL onPos(void*, int32_t v)       { g_pos = (v >= 0 && v <= 5) ? v : 0; preview(); }
void KEROSENE_CALL onNudgeX(void*, int32_t v)    { g_nudgeX = v; preview(); }
void KEROSENE_CALL onNudgeY(void*, int32_t v)    { g_nudgeY = v; preview(); }
void KEROSENE_CALL onSize(void*, int32_t v)      { g_size = v < 50 ? 50 : (v > 200 ? 200 : v); preview(); }
void KEROSENE_CALL onPreview(void*)              { preview(); }

void KEROSENE_CALL onVolume(void*, int32_t v) {
    if (g_volShown < 0) return;   // nothing read from the mixer yet: never push the row's default (100) onto the app
    if (v == g_volShown) return;  // the row was only brought in line with the mixer
    g_volShown = v;
    media::setVolume(v);
}
void stepVolume(int d) {
    const int base = g_volShown >= 0 ? g_volShown : media::get().volume;
    if (base < 0) { toast("Spotify Radio: the player's volume isn't in Windows' mixer."); return; }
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
void KEROSENE_CALL txtRadio(void*, char* out, uint32_t cap)  { snprintf(out, cap, "%s", g_radio); }

// "Turn Everything Off": stop controlling media. Whatever it is doing stays.
void KEROSENE_CALL onEffectsOff(void*, const KeroEventV1*) { g_enabled = false; resetRide(); }

}  // namespace

extern "C" {
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 1;
    snprintf(out->id, sizeof out->id, "local.pranav.spotify-radio");
    snprintf(out->name, sizeof out->name, "Spotify Radio");
    snprintf(out->version, sizeof out->version, "0.7");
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
    if (!g_getPad) logInfo("spotify radio: this ViceHook has no getPadState, pad buttons are off");

    media::start();
    api->register_tick(c, onTick, nullptr);
    api->subscribe(c, KEROSENE_EVENT_EFFECTS_OFF, onEffectsOff, nullptr);

    const KeroMenu page = api->menu_create(c, "Spotify Radio");

    api->add_header(c, page, "Car Radio");
    api->item_set_saved(c, api->add_toggle(c, page, "Enabled", "Plays and pauses your PC's media by the rules below. Off by default: nothing is touched until you switch this on.", 0, onEnabled, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Play On", "Radio OFF: plays when you switch the car radio off, pauses when you tune to a station. ON DEMAND: the same with the radio's ON DEMAND tab. Any Vehicle: in every car. Button Only: only when you press play. The buttons work in any car whatever you pick.", kModes, 4, 0, onMode, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Player", "Any App: whatever plays on Windows (Spotify, Spotifast, YouTube in a browser, VLC...), never the game. Or keep it to one app.", kSources, 3, 0, onSource, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Pad Buttons", "Hold the right stick in and press the d-pad: up plays or pauses, right skips, left goes back. The game doesn't see the d-pad while the stick is held. Or A and X on the ON DEMAND screen.", kButtons, 3, 1, onButtons, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Pause On Exit", "Pause when you get out of the car or tune away. On by default.", 1, onPauseExit, nullptr), 1);

    api->add_header(c, page, "Player Card");
    api->item_set_saved(c, api->add_list(c, page, "Show Card", "Off: no card. Auto: for a few seconds when you get in, the track changes or you press a button. Always: while your media plays in the car.", kCards, 3, 1, onCard, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Position", "Where the card sits. Changing it shows the card for a few seconds.", kPositions, 6, 0, onPos, nullptr), 1);
    api->item_set_saved(c, api->add_int(c, page, "Move Right", "Moves the card right, or left below 0, in percent of the screen.", 0, -50, 50, 1, "%d%%", onNudgeX, nullptr), 1);
    api->item_set_saved(c, api->add_int(c, page, "Move Down", "Moves the card down, or up below 0, in percent of the screen.", 0, -50, 50, 1, "%d%%", onNudgeY, nullptr), 1);
    api->item_set_saved(c, api->add_int(c, page, "Size", "The card's size.", 100, 50, 200, 10, "%d%%", onSize, nullptr), 1);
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
    return KEROSENE_OK;
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    g_enabled = false;
    g_api = nullptr;
    media::stop();
}
}
