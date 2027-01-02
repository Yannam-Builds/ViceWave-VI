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
#include "keys.h"
#ifdef VICEWAVE_STANDALONE
#include "pad_guard.h"
#endif
#include "kerosene_addon.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "natives.h"  // ViceHook SDK (and main.h: drawing, getPadState, blockGameInput)

#include "media.h"
#include "player.h"
#include "online_import.h"
#include "synced_lyrics.h"
#include "wheel_panel.h"
#include "listening.h"
#include "wktt_station.h"
#include "station_key.h"
#include "game_radio.h"
#include "native_listening.h"
#include "spatial.h"
#include "vicefx.h"
#include "update_check.h"
#include "phone_app.h"
#include "phone_headphones.h"
#include "headphones_guard.h"
#include "lyrics_fx.h"
#include "folders.h"
#include "downloads.h"
#include "youtube.h"
#include "station_icon.h"
#include "vise.h"
#include <algorithm>
#include <map>
#include <set>
#include <memory>
#include <string>

#ifdef VICEWAVE_STANDALONE
void saveStandaloneConfig();
#ifdef VICEWAVE_VISE
#define VICEWAVE_EDITION "VISE"
#else
#define VICEWAVE_EDITION "Standalone"
#endif
#endif

namespace {

constexpr int kOnDemandIndex = 140;  // the radio menu's ON DEMAND tab is station 140 on 1.0.2.1

const char* const kModes[5]     = {"Radio OFF", "ON DEMAND", "Any Vehicle", "Button Only", "Vice Spotify"};
constexpr int kLocalSource = 3;
const char* const kSources[] = {"Any Music", "Spotify (desktop)", "Spotifast", "Local Files", "TIDAL"};
constexpr int kSourceCount = static_cast<int>(std::size(kSources));
static_assert(media::TIDAL == 4);
const char* const kCards[4]     = {"Off", "When Track Changes (5 sec)", "Always", "Always, Pill After 2 sec"};
const char* const kStyles[2]    = {"Classic", "Animated"};
const char* const kPills[9]     = {"Top Left", "Top Centre", "Top Right", "Middle Left", "Middle Centre", "Middle Right",
                                   "Bottom Left", "Bottom Centre", "Bottom Right"};

// The pad, through ViceHook's getPadState (newer than ViceHook 0.3.2, so looked up at run time).
struct Pad { unsigned short buttons; unsigned char lt, rt; short lx, ly, rx, ry; };
typedef BOOL (*GetPadFn)(Pad*);
GetPadFn g_getPad = nullptr;
typedef void (*BlockGameInputFn)(uint32_t);
BlockGameInputFn g_blockInput = nullptr;
constexpr unsigned short kView = 0x0020, kRS = 0x0080, kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000;
bool g_stickShortcuts = true;   // out of the wheel: hold the right stick, then X / B / A

const KeroseneApiV1* g_api = nullptr;

bool g_enabled   = false;
int  g_mode      = 4;
enum class Choice { Pending, Ready, Windows };
Choice g_choice = Choice::Pending;
// Keep the saved Play On setting intact. Button Only works without a wheel entry.
int playMode() { return g_mode == 4 && g_choice == Choice::Windows ? 3 : g_mode; }
wktt::Station g_station;
bool g_stationReady = false, g_stationReported = false;
bool g_nativeAudio = true, g_carrierReported = false, g_gameRouteLogged = false, g_debugLog = false;
bool g_dynamicTheme = true, g_autoRoute = true, g_quietCapture = true;
std::wstring g_routeApp;  // empty = Auto (follows Source / active audio app); else specific exe e.g. L"chrome.exe"
int  g_source    = 0;
player::Settings g_librarySettings;
std::wstring g_libraryFolder, g_libraryData;
bool g_showLyrics = false, g_onlineLyrics = false, g_keyboard = false, g_wheelSeek = true, g_wheelPanel = false;
bool g_seekStrip = true;
float g_seekStripY = 34.f;
int g_seekDirection = 0;
KeroItem g_sourceItem = 0;
int g_libraryVolume = 100;
player::Status g_libraryStatus;
bool g_libraryFailed = false, g_libraryStarted = false;
bool g_pauseExit = true, g_pauseUnfocused = false, g_resumeFocus = false;
int g_seekStep = 10, g_volumeStep = 5, g_holdMs = 1200, g_controlPreset = 0;
bool g_holdControls = false;
float g_lyricsX = 50.f, g_lyricsY = 82.f;
int g_lyricsSize = 21;
int g_lyricsFont = 1, g_lyricsAnimation = lyrics_fx::Fade, g_lyricsFade = 1, g_lyricsColour = 0, g_lyricsBacking = 0;
bool g_lyricsNext = false;
int g_phoneFont = 0, g_phoneColour = 0;
bool g_phoneTint = true;
bool g_saveSoon = false;          // a setting was changed on the phone (Standalone writes its .ini)
std::shared_ptr<const std::vector<lyrics::Line>> g_words;   // the song's lyrics: the .lrc beside it, else what the online lookup found
int g_lyricsSample = 0;
unsigned long long g_lyricsSampleAt = 0;
double g_lyricsPreview = 0;       // a made-up line shows until then, to judge a style by
int g_lyricsLang = 0;  // 0=Original, 1=English, 2=Spanish, 3=Any
const char* const kLyricsLangs[] = {"Original", "English", "Spanish", "Any"};
double g_lastSeekAt = -10.0;
const char* const kControlPresets[] = {"Both", "Automatic", "Xbox", "PlayStation", "Keyboard"};
bool g_lastPad = false;
std::wstring g_removeTrack;

// The card
int  g_card   = 1;    // 0 off, 1 briefly after a change, 2 always (full card), 3 always (pill 2 s after a change)
double g_pillAt = 0;  // Show Card 3: the full card until then, the pill after
float g_cardX = 100.f;
float g_cardY = 0.f;
float g_size  = 100.f;  // percent

double g_clock = 0;
double g_showUntil = 0;
double g_volumeAt = -10;
int g_volumeFrom = 100, g_volumeTo = 100;

void showVolume(int from, int to) {
    if (from == to) return;
    const double age = g_clock - g_volumeAt;
    if (age >= 1.15) g_volumeFrom = from;
    else {
        const double t = std::clamp(age / .28, 0.0, 1.0);
        g_volumeFrom += static_cast<int>((g_volumeTo - g_volumeFrom) * (t * t * (3 - 2 * t)));
    }
    g_volumeTo = to;
    g_volumeAt = g_clock;
}

bool showingVolume() { return g_clock - g_volumeAt < 1.15; }
int g_lastStatus = media::NOT_RUNNING;
double g_previewUntil = 0;
int  g_style = 1;          // 0 classic (ViceHook overlay), 1 animated (ViceFX)
int g_shrink = 7;          // where the pill sits on the big card: 0-2 top, 3-5 middle, 6-8 bottom (left, centre, right)
bool g_viz = false;        // visualizer bars on the animated card
bool g_fxFailed = false;   // ViceFX couldn't start: the classic card stands in
vicefx::State g_fxLast;
media::State g_st{};
char g_lastTrack[192] = "";

struct ArtTex { char path[260]; int tex; };
ArtTex g_arts[128];  // the last 128 covers and backgrounds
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
bool g_nativeAttempted = false;  // one-shot guard so failed attach doesn't flood logs at 4 Hz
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
double g_retuneAt = -10.0;       // last retune attempt when spawning on stock WKTT
// Y in the radio wheel steps the car radio and Clef headphones volume, like the Radio prop's own prompt.
constexpr int kLevels[3] = {100, 60, 30};
const char* const kRadioLevels[3] = {"High", "Medium", "Low"};
int g_level = 0;
KeroItem g_levelItem = 0;
double g_levelLog = 0;
char g_levelLine[200] = "";
bool g_speakerPlaced = false;
bool g_speakerNearby = false;
// The boombox: a speaker prop of ViceWave's own, put down in front of you, that the music plays from.
struct BoomboxModel { const char* name; uint64_t key; };
constexpr BoomboxModel kBoomboxes[] = {
    {"Portable Speaker", 0x0BC2D03B8F26694Cull},     // prop_am_speaker_portable_01a
    {"Portable Speaker 2", 0xFF912A346F0A3213ull},   // prop_am_speaker_portable_02a
    {"Radio", 0xCFB4AD68C80E22A4ull}};               // prop_am_radio_01a
const char* const kBoomboxNames[] = {kBoomboxes[0].name, kBoomboxes[1].name, kBoomboxes[2].name};
int g_boomboxModel = 0;
Object g_boombox{};
listening::Point g_boomboxPos{};
bool g_boomboxBusy = false;        // being put down (it takes a few frames)
bool g_boomboxHeard = false;       // the speaker playing is the boombox
listening::BoomboxSwitch g_boomboxSwitch;
// The phone app
bool g_phoneApp = true, g_phoneTried = false;
int g_phoneAttempts = 0;
double g_phoneRetryAt = 0;
bool g_phoneOut = true;            // on foot, the app plays from the phone (else the boombox): the switch on its Playing screen
bool g_phonePlay = false;          // it is playing from the phone now
// Headphones on your character while it does
int g_headphones = phone_headphones::Headphones, g_headphonesColour = 0;
uint32_t g_headphonesItem = 0;     // what ViceWave put on, on g_headphonesPed
Ped g_headphonesPed{};
bool g_headphonesBusy = false, g_headphonesTried = false;
bool g_headphonesOwn = false;      // your own pair was on already
bool g_headsetTuned = false;       // ViceWave put the headphones' own radio on Vice Spotify: its wheel controls the music now
int g_headsetTries = 0;
listening::Talk g_talk;
// Songs played from the phone's YouTube search. They are fetched whole before they play: the one pressed at once, the
// next two of the list while one plays.
struct Online {
    std::vector<youtube::Hit> list;      // what plays, and what comes after it
    int at = -1, sent = -1;              // the one playing, and the last one the player has
    std::wstring name;                   // what it goes on with: an album's title, or similar songs
    std::wstring mixFor;                 // the song a mix was asked for
    int missed = 0;                      // in a row that didn't come
};
struct OwnSong { int id; std::wstring file; };
struct HitState {
    youtube::Hit wanted;                 // pressed, on its way
    Online then;                         // the list it starts
    Online now;
    std::wstring fetching;               // what is being fetched, pressed or not
    std::wstring ahead;                  // the last one fetched for being under the mark
    std::wstring failed, why, picked;
    double pickedAt = 0, wantedAt = 0, startedAt = -10;
    std::map<std::wstring, youtube::Sound> ready;    // fetched this session
    std::map<std::wstring, OwnSong> library;         // videos you have
} g_hit;
bool g_similar = true, g_skipTalk = true;
bool g_libraryAllSongs = true, g_libraryArtists = true, g_libraryAlbums = true, g_libraryPlaylists = true;
bool g_playlistsInLibrary = false; // default to the current upstream layout
std::wstring g_downloadFolderName = L"Online";
std::vector<std::wstring> g_past;        // searches, newest first
bool g_pastRead = false;
double g_headsetAt = 0;
bool g_headphonesKeep = true;      // Persistent Headphones
bool g_headphonesStopped = false;  // you stopped the music on the phone, or moved it to the boombox: they may come off
bool g_headphonesSwap = false;     // another style or colour was picked
bool g_headphonesLost = false;     // the game took them off: put them back
int g_headphonesFails = 0;
double g_headphonesCheck = 0, g_guardCheck = 0;
double g_wheelAt = -10, g_dressAt = -10;   // a wheel was up; you could have taken them off yourself
double g_headphonesUntil = 0;      // they stay on a moment after the music stops
bool g_iconTried = false;
KeroItem g_shuffleItem = 0;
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

void toast(const char* t) {
#ifdef VICEWAVE_STANDALONE
    if (t && *t) showNotification(t);
#else
    if (g_api && g_api->notify) g_api->notify(g_api->context, t);
#endif
}
void logInfo(const char* t) {
#ifdef VICEWAVE_STANDALONE
    if (t && *t) logLine(t);
#else
    if (g_api && g_api->log) g_api->log(g_api->context, KEROSENE_LOG_INFO, t);
#endif
}

bool safeNow() {
    if (!PLAYER::PLAYER_PED_ID().valid()) return false;
    if (DLC::GET_IS_LOADING_SCREEN_ACTIVE()) return false;
    if (!CAM::IS_SCREEN_FADED_IN()) return false;
    return true;
}

void dropHeadset();
void headsetTick();
bool headphonesWanted();
// Kerosene's clean recording mode: an addon that draws its own things draws nothing then.
bool cleanMode() {
#ifdef VICEWAVE_STANDALONE
    return false;
#else
    return g_api && KEROSENE_API_HAS(g_api, get_state) && (g_api->get_state(g_api->context) & KEROSENE_STATE_CLEAN_MODE);
#endif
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
    const int wkttIdx = g_station.activeSlot();
    r.spotify = g_stationReady && wkttIdx >= 0 && r.index == wkttIdx &&
        static_cast<std::uint32_t>(AUDIO::GET_RADIO_STATION_NAME(r.index)) == g_station.id();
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

bool localSource() { return g_source == kLocalSource; }

void playSource() { if (localSource()) player::play(); else media::play(); }
void pauseSource() {
    if (localSource()) { player::pause(); spatial::setLocal({}); }
    else media::pause();
}
bool onlineStep(int dir);
void nextTrack() { if (!localSource()) media::next(); else if (!onlineStep(1)) player::next(); }
void previousTrack() { if (!localSource()) media::prev(); else if (!onlineStep(-1)) player::previous(); }
void setPlayerVolume(int value) {
    if (localSource()) g_libraryVolume = value;
    else media::setVolume(value);
}

void copyUtf8(char* out, size_t capacity, const std::string& value) {
    if (!capacity) return;
    size_t bytes = std::min(capacity - 1, value.size());
    while (bytes > 0 && bytes < value.size() && (static_cast<unsigned char>(value[bytes]) & 0xC0) == 0x80) --bytes;
    memcpy(out, value.data(), bytes);
    out[bytes] = 0;
}

media::State sourceState() {
    if (!localSource()) return media::get();
    const auto& local = g_libraryStatus;
    media::State s;
    snprintf(s.app, sizeof s.app, "Local Files");
    s.volume = g_libraryVolume;
    if (!local.songs && local.file.empty()) return s;   // a searched song plays without any of your own
    s.status = local.playing ? media::PLAYING : media::PAUSED;
    s.posMs = static_cast<long long>(local.position * 1000);
    s.durMs = local.length > 0 ? static_cast<long long>(local.length * 1000) : -1;
    s.seekable = s.durMs > 0;
    s.stamp = local.stamp;
    copyUtf8(s.title, sizeof s.title, local.title);
    copyUtf8(s.artist, sizeof s.artist, local.artist);
    copyUtf8(s.track, sizeof s.track, local.artist.empty() ? local.title : local.artist + " - " + local.title);
    if (!WideCharToMultiByte(CP_UTF8, 0, local.art.c_str(), -1, s.art, sizeof s.art, nullptr, nullptr))
        s.art[0] = 0;
    char sidecar[sizeof s.art];
    std::memcpy(sidecar, s.art, sizeof sidecar);
    media::localCover(local.file, sidecar, s);
    return s;
}

void togglePlay(const media::State& st) {
    if (st.status == media::NOT_RUNNING) {
        toast(localSource() ? "ViceWave: choose a Music Folder containing audio files." : "ViceWave: nothing is open to play.");
        return;
    }
    if (st.status == media::PLAYING) pauseSource(); else playSource();
}

bool mediaHere() {
    return g_listening != listening::Source::None || (g_inCar && g_ride);
}

const char* sourceLabel() {
    switch (g_listening) {
        case listening::Source::Headphones: return "Clef headphones";
        case listening::Source::Speaker: return g_boomboxHeard ? "Boombox" : g_emitterCar ? "Car (outside)" : "Radio prop";
        case listening::Source::Phone: return "Phone";
        default: return "Car radio";
    }
}

// The radio wheel's state, in the boombox's words.
listening::BoomboxSwitch::Tuned wheelStation() {
    using Tuned = listening::BoomboxSwitch::Tuned;
    const auto ch = native_listening::channel.load();
    return ch == native_listening::Channel::Wktt ? Tuned::Ours : ch == native_listening::Channel::Other ? Tuned::Other : Tuned::Unknown;
}
listening::BoomboxSwitch::Power wheelPower() {
    using Power = listening::BoomboxSwitch::Power;
    const auto p = native_listening::power.load();
    return p == native_listening::Power::Off ? Power::Off : p == native_listening::Power::On ? Power::On : Power::Unknown;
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
    ArtTex* slot = nullptr;
    if (g_artCount < 128) slot = &g_arts[g_artCount++];
    else {                             // the oldest one makes room
        static int oldest = 0;
        static const auto release = reinterpret_cast<void (*)(int)>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "releaseTexture")));
        slot = &g_arts[oldest];
        oldest = (oldest + 1) % 128;
        if (release && slot->tex >= 0) release(slot->tex);
    }
    ArtTex& a = *slot;
    snprintf(a.path, sizeof a.path, "%s", path);
    a.tex = createTexture(path);
    return a.tex;
}

// The player card. Laid out in reference pixels at 1080p and scaled to the window and the Size setting.
bool animatedCard() { return g_style == 1 && !g_fxFailed && vicefx::running(); }

bool viceWheelOpen(unsigned long long now);

void drawCard() {
    if (animatedCard() || cleanMode() || viceWheelOpen(GetTickCount64())) return;
    const bool preview = g_clock < g_previewUntil;
    if (!preview) {
        if (!g_enabled || g_card == 0 || !mediaHere()) return;
        if (g_card == 1 && g_clock >= g_showUntil && !showingVolume()) return;
    }
    g_alpha = 1.0f;
    if (!preview && g_card == 1 && !showingVolume() && g_showUntil - g_clock < 0.4) g_alpha = static_cast<float>((g_showUntil - g_clock) / 0.4);

    const float s = std::min({(g_H / 1080.f) * (g_size / 100.f), g_W / 436.f, g_H / 168.f});
    const float W = 380.f * s, H = 112.f * s, margin = 28.f * s;
    const float x = margin + (g_W - 436.f * s) * (g_cardX / 100.f);
    const float y = margin + (g_H - 168.f * s) * (g_cardY / 100.f);
    auto X = [&](float px) { return x + px * s; };
    auto Y = [&](float px) { return y + px * s; };

    const media::State& st = g_st;
    const bool none = st.status == media::NOT_RUNNING;

    // Show Card "Always, Pill After 2 sec": a pill at Pill Position on the card's space once the change is old.
    if (!preview && g_card == 3 && g_clock >= g_pillAt && !showingVolume() && st.status != media::PAUSED) {
        const int spot = std::clamp(g_shrink, 0, 8);
        const float pw = 250 * s, ph = 48 * s;
        const float px = x + (W - pw) * ((spot % 3) * .5f), py = y + (H - ph) * ((spot / 3) * .5f);
        roundPx(px, py, pw, ph, 24 * s, col(0x181818, 0.95f));
        const int cover = none ? -1 : artTexture(st.art);
        const int pillArt = cover >= 0 ? cover : artTexture(media::icon(media::ICON_BRAND));
        if (pillArt >= 0) imagePx(pillArt, px + 8 * s, py + 8 * s, 32 * s, 32 * s, 1.0f);
        char line[200];
        clip(line, sizeof line, none ? "Nothing playing" : (st.title[0] ? st.title : st.track), static_cast<int>(186 / (14 * 0.56f)));
        textPx(line, px + 50 * s, py + 15 * s, 14 * s, col(0xFFFFFF), 0);
        if (st.durMs > 0 && st.posMs >= 0) {
            double pos = static_cast<double>(st.posMs);
            if (st.status == media::PLAYING) pos += static_cast<double>(GetTickCount64() - st.stamp);
            const float frac = static_cast<float>(std::clamp(pos / st.durMs, 0.0, 1.0));
            const float left = px + 24 * s, width = pw - 48 * s;
            rectPx(left, py + ph - 4 * s, width, 1.5f * s, col(0xFFFFFF, 0.2f));
            rectPx(left, py + ph - 4 * s, width * frac, 1.5f * s, col(0xFFFFFF, 0.9f));
        }
        return;
    }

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
    const char* sub = none ? (localSource() ? "Choose a music folder" : "Open a music app") : (st.artist[0] ? st.artist : st.app);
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
    const float volumeAge = static_cast<float>(g_clock - g_volumeAt);
    const float blend = std::clamp(std::min(volumeAge / .14f, (1.15f - volumeAge) / .16f), 0.f, 1.f);
    const float savedAlpha = g_alpha;
    g_alpha *= std::clamp(1 - 2 * blend, 0.f, 1.f);
    if (2 * blend < 1 && btn >= 0 && icons[media::ICON_PREV] >= 0 && icons[media::ICON_NEXT] >= 0) {
        imagePx(icons[media::ICON_PREV], cx - 51 * s, cy - 7 * s, 14 * s, 14 * s, 0.80f);
        imagePx(icons[media::ICON_NEXT], cx + 37 * s, cy - 7 * s, 14 * s, 14 * s, 0.80f);
        imagePx(btn, cx - 16 * s, cy - 16 * s, 32 * s, 32 * s, 1.0f);
    } else if (2 * blend < 1) {  // use simple shapes until the icons are ready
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

    if (blend > .5f) {
        g_alpha = savedAlpha * (2 * blend - 1);
        const float t = std::clamp(volumeAge / .28f, 0.f, 1.f);
        const float eased = t * t * (3 - 2 * t);
        const float gain = std::clamp((g_volumeFrom + (g_volumeTo - g_volumeFrom) * eased) / 100.f, 0.f, 1.f);
        const float left = cx - 70 * s, width = 140 * s;
        roundPx(left, cy - 2 * s, width, 4 * s, 2 * s, col(0xFFFFFF, .24f));
        if (gain > 0) roundPx(left, cy - 2 * s, width * gain, 4 * s, 2 * s, col(0xFF84BA));
        roundPx(left + width * gain - 3 * s, cy - 3 * s, 6 * s, 6 * s, 3 * s, col(0xFFFFFF));
    }
    g_alpha = savedAlpha;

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
bool seekStripOpen(unsigned long long now) {
    return g_seekStrip && viceWheelOpen(now) && ((g_st.posMs >= 0 && g_st.durMs > 0) ||
        (native_listening::showTrack.load() && (g_st.title[0] || g_st.track[0]))) &&
        native_listening::power.load() != native_listening::Power::Off;
}
wheel_panel::Panel wheelPanelState();

#ifdef VICEWAVE_STANDALONE
bool standaloneEditorOpen();
bool standaloneEditorBlocking();
bool standaloneEditorCardPreview();
bool standaloneEditorPillPreview();
bool standaloneEditorSeekPreview();
vicefx::EditorState standaloneEditorState();
#endif

void pushCard() {
    const bool wheelActive = viceWheelOpen(GetTickCount64());
    const bool showWheel = g_wheelPanel && wheelActive;
#ifdef VICEWAVE_STANDALONE
    const bool editorOpen = standaloneEditorOpen();
    const bool showSeek = seekStripOpen(GetTickCount64()) || standaloneEditorSeekPreview();
    if ((!showWheel && !showSeek && !editorOpen && g_style != 1) || g_fxFailed) {
#else
    const bool showSeek = seekStripOpen(GetTickCount64());
    if ((!showWheel && !showSeek && g_style != 1) || g_fxFailed || cleanMode()) {
#endif
        native_listening::overlayTrack = false;
        if (vicefx::running() && (g_fxLast.show || g_fxLast.showWheel || g_fxLast.showSeek || g_fxLast.editor.open)) {
            g_fxLast = {};
            vicefx::update(g_fxLast);
        }
        return;
    }
    if (!vicefx::running()) {
        static bool tried = false;
        if (tried) { g_fxFailed = true; logInfo("vicewave: animated card unavailable, using the classic card"); return; }
        tried = true;
        if (!vicefx::start()) { g_fxFailed = true; logInfo("vicewave: animated card could not start, using the classic card"); return; }
    }
    const media::State& st = g_st;
    const bool preview = g_clock < g_previewUntil;
    const bool listening = g_enabled && mediaHere() && st.status != media::NOT_RUNNING;
    const bool recent = g_clock < g_showUntil || showingVolume();
    vicefx::State s;
    s.wheelActive = wheelActive;
    s.showWheel = showWheel;
    s.showSeek = showSeek;
    s.seekMetadata = showSeek && native_listening::showTrack.load();
    const bool prevOverlay = native_listening::overlayTrack.exchange(s.seekMetadata);
    if (prevOverlay != s.seekMetadata) native_listening::refreshLiveTrack(true);
    s.seekY = static_cast<float>(g_seekStripY);
    s.seekDirection = g_seekDirection;
    if (showSeek && g_st.seekable && g_wheelSeek && g_controlPreset != 4 && (g_controlPreset != 1 || g_lastPad))
        s.seekPrompts = g_controlPreset == 2 ? seek_strip::Prompts::Xbox :
                        g_controlPreset == 3 ? seek_strip::Prompts::PlayStation : seek_strip::Prompts::Both;
    if (showWheel) s.wheel = wheelPanelState();
    const bool stablePaused = st.status == media::PAUSED && (g_clock - g_lastSeekAt > 0.9);
    s.show = g_style == 1 && !wheelActive &&
        (preview ||
#ifdef VICEWAVE_STANDALONE
         standaloneEditorCardPreview() ||
#endif
         (listening && safeNow() && (g_card >= 2 || (g_card == 1 && recent))));
#ifdef VICEWAVE_STANDALONE
    s.expanded = wheelActive ? g_fxLast.expanded :
        (!standaloneEditorPillPreview() && (preview || standaloneEditorCardPreview() || g_card == 1 || g_card == 2 || stablePaused ||
        (g_card == 3 && (g_clock < g_pillAt || showingVolume()))));
    s.editor = standaloneEditorState();
#else
    s.expanded = wheelActive ? g_fxLast.expanded :
        (preview || g_card == 1 || g_card == 2 || stablePaused ||
        (g_card == 3 && (g_clock < g_pillAt || showingVolume())));
#endif
    s.showVolume = showingVolume();
    s.volume = g_volumeTo / 100.f;
    s.previousVolume = g_volumeFrom / 100.f;
    s.playing = st.status == media::PLAYING;
    s.visualizer = g_viz && spatial::status() == spatial::Status::Playing;
    s.dynamicTheme = g_dynamicTheme;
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
    const bool same = s.wheelActive == l.wheelActive && s.showSeek == l.showSeek && s.seekMetadata == l.seekMetadata && s.seekY == l.seekY && s.seekPrompts == l.seekPrompts &&
        s.seekDirection == l.seekDirection && s.showWheel == l.showWheel && (!s.showWheel || s.wheel == l.wheel) &&
        s.show == l.show && s.expanded == l.expanded && s.playing == l.playing && s.visualizer == l.visualizer &&
        s.dynamicTheme == l.dynamicTheme &&
        s.showVolume == l.showVolume && s.volume == l.volume &&
        !s.visualizer && s.title == l.title && s.artist == l.artist && s.art == l.art && s.duration == l.duration &&
        s.cardX == l.cardX && s.cardY == l.cardY && s.size == l.size && s.shrink == l.shrink &&
        s.editor == l.editor && std::abs(s.position - l.position) < 0.01;
    if (same) return;
    g_fxLast = s;
    vicefx::update(s);
}

// These bindings are only active on the ViceWave station. Other stations retain their own wheel controls.
void rules(bool lookupOk, std::size_t resolvedIds);
void startLibrary(bool browsing = false);
void stepVolume(int delta);
void selectSourceOffset(int direction);

// The game rewrites the wheel's labels only while it opens, turns to another station or closes, so after a
// second or two of holding it open the labels alone say it's shut (and the closing burst says it opened again).
// The input pressed last before the wheel came up (the radio button) keeps it open while it's held; once it's
// let go, the labels' closing burst is ignored. A wheel opened by a tap (nothing held) still goes by the labels.
struct WheelHold {
    unsigned long long keyDown[256]{};
    unsigned long long padDown[16]{};
    bool open = false;
    int key = 0;                       // the key holding the wheel open, or 0
    unsigned short pad = 0;            // the pad button holding it open, or 0
    unsigned long long quietUntil = 0; // label updates before this are the wheel closing
    bool weapons = false;              // the weapon wheel is up: the same screen in the game, with the same station labels
    int logged = 0;
} g_hold;

bool labelsActive(unsigned long long now) {
    const auto at = native_listening::uiAt.load();
    return g_enabled && g_nativeReady && !g_hold.weapons && at > g_hold.quietUntil && (now <= at || now - at < 850);
}

void trackWheelHold(unsigned long long now) {
    auto& h = g_hold;
    if (!g_enabled || !g_nativeReady) { h.open = h.weapons = false; return; }
    for (int vk = 0x08; vk < 0xFF; ++vk) {
        if (!(keys::down(vk))) h.keyDown[vk] = 0;
        else if (!h.keyDown[vk]) h.keyDown[vk] = now;
    }
    Pad pad{};
    if (g_getPad) g_getPad(&pad);
    for (int b = 0; b < 16; ++b) {
        if (!(pad.buttons & (1u << b))) h.padDown[b] = 0;
        else if (!h.padDown[b]) h.padDown[b] = now;
    }
    // LB or Tab holds the weapon wheel. It shows the headphones' station too, so its labels must not count, nor the
    // last ones as it closes.
    const bool weapons = !h.open && ((pad.buttons & 0x0100) || h.keyDown[VK_TAB]);
    if (h.weapons && !weapons) h.quietUntil = now + 1000;
    h.weapons = weapons;
    const bool labels = labelsActive(now);
    if (!h.open) {
        if (!labels) return;
        h.open = true;
        h.key = 0; h.pad = 0;
        unsigned long long newest = 0;
        for (int vk = 0x08; vk < 0xFF; ++vk)
            if (h.keyDown[vk] && now - h.keyDown[vk] < 1500 && h.keyDown[vk] > newest) { newest = h.keyDown[vk]; h.key = vk; }
        for (int b = 0; b < 16; ++b)
            if (h.padDown[b] && now - h.padDown[b] < 1500 && h.padDown[b] > newest) { newest = h.padDown[b]; h.key = 0; h.pad = 1u << b; }
        if (h.logged < 3) {
            ++h.logged;
            char line[96];
            if (h.key) snprintf(line, sizeof line, "vicewave: radio wheel open, held by key 0x%02X", h.key);
            else if (h.pad) snprintf(line, sizeof line, "vicewave: radio wheel open, held by pad button 0x%04X", h.pad);
            else snprintf(line, sizeof line, "vicewave: radio wheel open, nothing held (the labels decide)");
            logInfo(line);
            const int taken = station_icon::reads();
            const char* const vise = station_icon::throughVise() ? ", VISE shows it" : "";
            if (taken < 0) snprintf(line, sizeof line, "vicewave: station icon: not swapped by ViceHook%s", vise);
            else snprintf(line, sizeof line, "vicewave: station icon: the game has taken it %d times%s", taken, vise);
            logInfo(line);
        }
        return;
    }
    if (h.key || h.pad) {
        const bool held = (h.key && h.keyDown[h.key]) || (h.pad && (pad.buttons & h.pad));
        if (!held) {
            h.open = false;
            h.quietUntil = now + 1000;
            if (h.logged <= 3) logInfo("vicewave: radio wheel closed (its button let go)");
        }
    } else if (!labels) {
        h.open = false;
    }
}

bool viceWheelOpen(unsigned long long now) {
    return g_enabled && g_nativeReady && native_listening::channel.load() == native_listening::Channel::Wktt &&
        (g_hold.open || labelsActive(now));
}

enum class WheelAction { Toggle, Next, Previous, Forward, Back, Louder, Quieter, NextSource, PreviousSource };
struct WheelBinding {
    WheelAction action;
    const char* label;
    int key;
    const char* keyName;
    unsigned short pad;
};

constexpr WheelBinding kWheelBindings[] = {
    {WheelAction::Toggle, "Play / Pause", VK_PAUSE, "Pause", 0},
    {WheelAction::Next, "Next Song", VK_END, "End", kB},
    {WheelAction::Previous, "Previous Song", VK_HOME, "Home", kX},
    {WheelAction::Forward, "Seek Forward", 'O', "O", 0},
    {WheelAction::Back, "Seek Back", 'U', "U", 0},
    {WheelAction::Louder, "Volume Up", VK_OEM_PLUS, "=", 0},
    {WheelAction::Quieter, "Volume Down", VK_OEM_MINUS, "-", 0},
    {WheelAction::NextSource, "Next Source", VK_NEXT, "PgDn", 0},
    {WheelAction::PreviousSource, "Previous Source", VK_PRIOR, "PgUp", 0},
};

void seekTrack(int seconds) {
    if (!g_st.seekable) return;
    g_lastSeekAt = g_clock;
    if (localSource()) player::seekBy(seconds);
    else media::seekBy(seconds);
}

void runWheelAction(WheelAction action) {
    switch (action) {
        case WheelAction::Toggle: togglePlay(sourceState()); break;
        case WheelAction::Next: nextTrack(); break;
        case WheelAction::Previous: previousTrack(); break;
        case WheelAction::Forward: seekTrack(1); break;
        case WheelAction::Back: seekTrack(-1); break;
        case WheelAction::Louder: stepVolume(g_volumeStep); break;
        case WheelAction::Quieter: stepVolume(-g_volumeStep); break;
        case WheelAction::NextSource: selectSourceOffset(1); break;
        case WheelAction::PreviousSource: selectSourceOffset(-1); break;
    }
}

void wheelSeek(unsigned char trigger, unsigned long long now, unsigned long long& repeatAt, int direction) {
    if (trigger < 48) { repeatAt = 0; return; }
    if (!repeatAt || now >= repeatAt) {
        seekTrack(direction * (trigger >= 180 ? g_seekStep : 1));
        repeatAt = now + (repeatAt ? 300 : 500);
    }
}

// Names the part of a frame that held the game up, in the log. step("name") starts a part and ends the one before.
void step(const char* name, int detail = -1) {
    static const char* part = nullptr;
    static int partDetail = -1;
    static ULONGLONG since = 0;
    const ULONGLONG now = GetTickCount64();
    if (part && now - since >= 200) {
        char line[160];
        if (partDetail >= 0) snprintf(line, sizeof line, "vicewave: slow: %s %d took %llu ms", part, partDetail, now - since);
        else snprintf(line, sizeof line, "vicewave: slow: %s took %llu ms", part, now - since);
        logInfo(line);
    }
    part = name; partDetail = detail; since = now;
}
bool gameFocused() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

// Y in the wheel and A with the right stick held: High, Medium, Low.
void cycleRadioVolume() {
    const int from = kLevels[g_level];
    g_level = (g_level + 1) % 3;
    showVolume(from, kLevels[g_level]);
    g_timer = 1.0;
    g_saveSoon = true;
    if (g_api && g_levelItem) g_api->item_set_list(g_api->context, g_levelItem, g_level);
    char line[64];
    snprintf(line, sizeof line, "vicewave: receiver volume %d%%", kLevels[g_level]);
    logInfo(line);
}

// Out of the radio wheel, while ViceWave plays: hold the right stick in, then X for the previous track,
// B for the next and A to step Radio Volume. A and B are kept from the game while the stick is held.
void readStickShortcuts(unsigned long long now) {
    static unsigned short previous = 0;
    if (!g_stickShortcuts || !g_getPad || !g_enabled || g_controlPreset == 4 || viceWheelOpen(now) ||
        g_listening == listening::Source::None || !safeNow()) { previous = 0; return; }
    Pad pad{};
    if (!g_getPad(&pad)) { previous = 0; return; }
    const bool held = (pad.buttons & kRS) != 0;
    const auto pressed = held ? static_cast<unsigned short>(pad.buttons & ~previous) : 0;
    previous = pad.buttons;
    if (!held) return;
    blockGameInput(VH_BLOCK_PAD_NAV);
#ifdef VICEWAVE_STANDALONE
    pad_guard::keep();
#else
    if (g_api && KEROSENE_API_HAS(g_api, input_capture)) g_api->input_capture(g_api->context, KEROSENE_CAPTURE_PAD_NAV);
#endif
    if (pressed & kX) previousTrack();
    if (pressed & kB) nextTrack();
    if (pressed & kA) cycleRadioVolume();
}

void readWheel() {
    static unsigned long long leftRepeat = 0, rightRepeat = 0;
    static unsigned previousKeys = 0;
    static unsigned long long keyLeftRepeat = 0, keyRightRepeat = 0;
    static unsigned long long playAt = 0, repeatAt = 0;
    static bool playFired = false, repeatFired = false;
    static bool wasOpen = false;
    const auto now = GetTickCount64();
    // A pad keeps working in the game with another window in front, so only keyboard keys need the game focused.
    const bool open = viceWheelOpen(now), focused = gameFocused();
    if (!open) {
        wasOpen = false;
        leftRepeat = rightRepeat = playAt = repeatAt = keyLeftRepeat = keyRightRepeat = 0;
        playFired = repeatFired = false;
        g_seekDirection = 0;
        return;
    }
    Pad pad{};
    if (g_getPad && g_controlPreset != 4) g_getPad(&pad);
    unsigned keys = 0;
    for (size_t i = 0; i < std::size(kWheelBindings) && focused && g_controlPreset != 2 && g_controlPreset != 3; ++i)
        if (keys::down(kWheelBindings[i].key)) keys |= 1u << i;
    const auto pressed = wasOpen ? static_cast<unsigned short>(pad.buttons & ~g_prevButtons) : 0;
    const unsigned pressedKeys = wasOpen ? keys & ~previousKeys : 0;
    g_prevButtons = pad.buttons;
    previousKeys = keys;
    wasOpen = true;
    if (pressedKeys) g_lastPad = false;
    else if (pressed || pad.lt >= 48 || pad.rt >= 48) g_lastPad = true;
    if (g_holdControls) {
        const auto held = [&](unsigned short button, unsigned long long& since, bool& fired) {
            if (!(pad.buttons & button)) { since = 0; fired = false; return false; }
            if (!since) since = now;
            if (fired || now - since < static_cast<unsigned long long>(g_holdMs)) return false;
            fired = true;
            return true;
        };
        if (held(kRS, playAt, playFired)) togglePlay(sourceState());
        if (held(kView, repeatAt, repeatFired) && localSource()) player::repeat();
    }
    for (size_t i = 0; i < std::size(kWheelBindings); ++i) {
        const auto& binding = kWheelBindings[i];
        if ((pressedKeys & (1u << i)) || (pressed & binding.pad)) runWheelAction(binding.action);
    }
    // Only these keys are kept from the game, and no pad button: ViceHook's pad block takes the d-pad along (and its whole
    // keyboard block every key), so the button that holds the wheel open would look let go and pressed again, and a tap of
    // it switches the radio off.
    if (keys) {
        static const auto blockKey = reinterpret_cast<void (*)(int)>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "blockGameKey")));
        for (size_t i = 0; i < std::size(kWheelBindings) && blockKey; ++i) if (keys & (1u << i)) blockKey(kWheelBindings[i].key);
    }
    static int padLogs = 0;   // the first presses seen in the wheel, so a button that does nothing can be traced
    if (pressed && padLogs < 12) {
        ++padLogs;
        char line[96];
        snprintf(line, sizeof line, "vicewave: wheel pad press 0x%04X (held 0x%04X)", pressed, pad.buttons);
        logInfo(line);
    }
    if (pressed & kY) cycleRadioVolume();
    const bool triggerSeek = g_wheelSeek && g_st.seekable;
    constexpr unsigned seekForwardKey = 1u << 3, seekBackKey = 1u << 4;
    const auto repeatKey = [&](unsigned bit, unsigned long long& due, int direction) {
        if (!(keys & bit) || !g_st.seekable) { due = 0; return; }
        if (pressedKeys & bit) due = now + 450;
        else if (due && now >= due) { seekTrack(direction); due = now + 175; }
    };
    repeatKey(seekBackKey, keyLeftRepeat, -1);
    repeatKey(seekForwardKey, keyRightRepeat, 1);
    const bool backward = (keys & seekBackKey) || (triggerSeek && pad.lt >= 48);
    const bool forward = (keys & seekForwardKey) || (triggerSeek && pad.rt >= 48);
    g_seekDirection = backward == forward || !g_st.seekable ? 0 : backward ? -1 : 1;
    if (g_seekDirection != 0) g_lastSeekAt = g_clock;
    if (triggerSeek) {
        wheelSeek(pad.lt, now, leftRepeat, -1);
        wheelSeek(pad.rt, now, rightRepeat, 1);
    }
}

void readKeyboard() {
    constexpr int keys[] = {VK_SPACE, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_PRIOR, VK_NEXT, 'R'};
    static unsigned previous = 0;
    unsigned current = 0;
    for (size_t i = 0; i < std::size(keys); ++i)
        if (keys::down(keys[i])) current |= 1u << i;
    const unsigned press = current & ~previous;
    previous = current;
    if (!press || !(keys::down(VK_CONTROL)) || !(keys::down(VK_MENU))) return;
    if (!gameFocused() || !safeNow()) return;
    if (press & 1) {
        togglePlay(sourceState());
        if (g_inCar && playMode() == 3) g_ride = true;
    }
    if (press & 2) stepVolume(g_volumeStep);
    if (press & 4) stepVolume(-g_volumeStep);
    if (press & 8) previousTrack();
    if (press & 16) nextTrack();
    if ((press & 32) && localSource()) player::seekBy(-10);
    if ((press & 64) && localSource()) player::seekBy(10);
    if ((press & 128) && localSource()) player::repeat();
}

wheel_panel::Panel wheelPanelState() {
    using wheel_panel::Icon;
    wheel_panel::Panel panel{};
    panel.keyboard = g_controlPreset <= 1 ? g_controlPreset == 0 || !g_lastPad : g_controlPreset == 4;
    panel.controller = g_controlPreset != 4 && (g_controlPreset != 1 || g_lastPad);
    for (const auto& binding : kWheelBindings) {
        const bool seek = binding.action == WheelAction::Back || binding.action == WheelAction::Forward;
        const char* key = panel.keyboard ? binding.keyName : "";
        wheel_panel::Button xbox, playStation;
        if (panel.controller) {
            switch (binding.action) {
                case WheelAction::Next:
                    xbox = {"B", Icon::XboxB}; playStation = {"Circle", Icon::PlayStationCircle}; break;
                case WheelAction::Previous:
                    xbox = {"X", Icon::XboxX}; playStation = {"Square", Icon::PlayStationSquare}; break;
                case WheelAction::Forward:
                    if (g_wheelSeek) { xbox = {"RT", Icon::XboxRT}; playStation = {"R2", Icon::PlayStationR2}; }
                    break;
                case WheelAction::Back:
                    if (g_wheelSeek) { xbox = {"LT", Icon::XboxLT}; playStation = {"L2", Icon::PlayStationL2}; }
                    break;
                default: break;
            }
        }
        if (*key || *xbox.name) panel.rows[panel.count++] = {binding.label, key, xbox, playStation, !seek || g_st.seekable};
    }
    if (panel.controller)
        panel.rows[panel.count++] = {"Radio Volume", "", {"Y", Icon::XboxY}, {"Triangle", Icon::PlayStationTriangle}, true};
    if (panel.controller && g_holdControls) {
        panel.rows[panel.count++] = {"Hold to Play / Pause", "", {"RS", Icon::XboxRS}, {"R3", Icon::PlayStationR3}, true};
        panel.rows[panel.count++] = {"Hold to Repeat", "", {"View", Icon::XboxView}, {"Create", Icon::PlayStationCreate}, localSource()};
    }
    if (g_st.volume >= 0) panel.volume = g_st.volume * kLevels[g_level] / 10000.f;
    return panel;
}

void drawWheelPanelFallback() {
    if (!g_wheelPanel || !g_fxFailed || cleanMode() || !viceWheelOpen(GetTickCount64())) return;
    const auto panel = wheelPanelState();
    const float s = std::min(g_H / 1080.f, g_W / 960.f);
    struct Overlay {
        float s, x, y;
        void surface(float dx, float dy, float w, float h, float radius) {
            box(dx, dy, w, h, radius, 0x171323, .94f);
        }
        void box(float dx, float dy, float w, float h, float radius, unsigned rgb, float alpha) {
            roundPx(x + dx * s, y + dy * s, w * s, h * s, radius * s, col(rgb, alpha));
        }
        void icon(wheel_panel::Icon, float, float, float, float) {}
        void text(const char* line, float dx, float dy, wheel_panel::Face face, unsigned rgb, float alpha, int align) {
            const float size = face == wheel_panel::Face::Title ? 16.f : face == wheel_panel::Face::Small ? 9.5f : 13.5f;
            textPx(line, x + dx * s, y + dy * s, size * s, col(rgb, alpha), align);
        }
    } overlay{s, 32 * s, std::max(0.f, std::min(g_H * .26f, g_H - (wheel_panel::height(panel) + 12) * s))};
    g_alpha = 1.f;
    wheel_panel::draw(overlay, panel);
}

void readWords() {
    static std::string wordsFor;
    static unsigned seen = 0;
    static bool wasBeside = false;
    const std::string song = std::string(g_st.title) + "\n" + g_st.artist;
    const bool beside = localSource() && g_libraryStatus.hasLyrics;
    if (song != wordsFor || beside != wasBeside) { wordsFor = song; wasBeside = beside; g_words.reset(); seen = 0; }
    if (beside) {
        std::vector<lyrics::Line> lines;
        if (!g_words && player::songLyrics(g_libraryStatus.file, lines)) g_words = std::make_shared<const std::vector<lyrics::Line>>(std::move(lines));
    } else if (g_onlineLyrics) {
        std::vector<lyrics::Line> lines;
        if (lyrics::changedSince(seen, lines)) g_words = lines.empty() ? nullptr : std::make_shared<const std::vector<lyrics::Line>>(std::move(lines));
    } else { g_words.reset(); seen = 0; }
}
void drawLyrics() {
    static bool showing = false, failed = false;
    lyrics_fx::State now;
    const bool preview = g_clock < g_lyricsPreview;
    if (((g_showLyrics && mediaHere()) || preview) && g_enabled && safeNow() && !cleanMode()) {
        const auto& st = g_st;
        now.playing = st.status == media::PLAYING;
        now.stamp = st.stamp ? st.stamp : GetTickCount64();
        now.position = st.posMs / 1000.0;
        if (g_showLyrics && mediaHere() && g_words && st.posMs >= 0) {
            const double at = now.position + (now.playing ? double(GetTickCount64() - now.stamp) / 1000 : 0);
            const auto& words = *g_words;
            const auto after = std::upper_bound(words.begin(), words.end(), at, [](double t, const lyrics::Line& l) { return t < l.time; });
            if (after != words.begin()) {
                now.line = wide(std::prev(after)->text.c_str());
                now.begin = std::prev(after)->time;
                now.length = after != words.end() ? after->time - now.begin : 5;
                if (g_lyricsAnimation == lyrics_fx::SingAlong)
                    for (const auto& w : std::prev(after)->words)
                        now.words.push_back({w.time, static_cast<unsigned>(wide(std::prev(after)->text.substr(0, w.at).c_str()).size())});
            }
            if (after != words.end()) now.next = wide(after->text.c_str());
        }
        while (!now.line.empty() && iswspace(now.line.front())) {
            now.line.erase(0, 1);
            for (auto& w : now.words) if (w.at) --w.at;
        }
        if (now.line.empty() && preview) {
            // Two lines, so the change from one to the other shows too.
            const bool second = GetTickCount64() - g_lyricsSampleAt > 2200;
            now.line = second ? L"and this is the line after it" : L"This is how your lyrics look";
            now.next = second ? L"then one more" : L"and this is the line after it";
            now.playing = true;
            now.stamp = g_lyricsSampleAt;
            now.position = g_lyricsSample * 10.0;
            now.begin = now.position + (second ? 2.2 : 0);
            now.length = second ? 2.8 : 2.2;
            if (g_lyricsAnimation == lyrics_fx::SingAlong)
                for (unsigned i = 0, n = 0; i < now.line.size(); ++i)
                    if (!i || now.line[i - 1] == L' ') now.words.push_back({now.begin + .3 * n++, i});
        }
        now.art = wide(st.art);
    }
    now.look = {g_lyricsFont, g_lyricsAnimation, g_lyricsFade, g_lyricsColour, g_lyricsBacking, g_lyricsNext,
        static_cast<float>(g_lyricsSize), g_lyricsX, g_lyricsY};
    const bool own = g_lyricsFont != lyrics_fx::GameFont && !failed;
    if (own) {
        if (now.line.empty() && !showing) return;
        if (!lyrics_fx::running() && !lyrics_fx::start()) failed = true;
        if (const auto error = lyrics_fx::takeError(); !error.empty()) {
            failed = true;
            logInfo(("vicewave: lyrics in your own font aren't available (" + error + "), using the game's").c_str());
        }
        // Only when something changed; the window moves on its own.
        static lyrics_fx::State sent;
        const bool same = now.line == sent.line && now.next == sent.next && now.begin == sent.begin && now.art == sent.art &&
            now.playing == sent.playing && now.stamp == sent.stamp && now.look == sent.look && now.words.size() == sent.words.size();
        if (!same || !showing) { sent = now; lyrics_fx::update(now); }
        showing = !now.line.empty();
        if (!failed) return;
    }
    if (showing && lyrics_fx::running()) lyrics_fx::update({});
    showing = false;
    if (now.line.empty()) return;
    char text[512]{};
    WideCharToMultiByte(CP_UTF8, 0, now.line.c_str(), -1, text, sizeof text - 1, nullptr, nullptr);
    const float s = std::min(g_H / 1080.f, g_W / 960.f);
    char line[256];
    clip(line, sizeof line, text, 102);
    // The game's own font fades in; the other animations need one of ViceWave's.
    static std::string last;
    static double since = 0;
    if (last != text) { last = text; since = g_clock; }
    const double fade = g_lyricsAnimation == lyrics_fx::None ? 0 : lyrics_fx::fadeSeconds(g_lyricsFade);
    const float in = fade > 0 ? static_cast<float>(std::clamp((g_clock - since) / fade, 0.0, 1.0)) : 1.f;
    g_alpha = 1.f;
    const float x = g_W * g_lyricsX / 100.f, y = g_H * g_lyricsY / 100.f, size = g_lyricsSize * s;
    textPx(line, x + s, y + s, size, col(0x000000, .9f * in), 1);
    textPx(line, x, y, size, col(0xF2F2F5, in), 1);
}

void phoneTick(unsigned long long now);

// ---- the player's radio, when the station changes hands ----------------------------------------------------------------
// A station of ViceWave's own: ViceHook (0.24.0) puts an empty one on the radio wheel, and ViceWave's takes its place the way
// it takes WKTT's. Without that ViceHook, or with Replace WKTT on, it is WKTT's place as before.
bool g_replaceWktt = false;
std::uint32_t g_extraHandle = 0; // ViceHook calls only. Station::id() is the registry key.
station_key::Lookup g_lookup;
double g_lookupUntil = 0;
int g_recoveryPoll = 0;
std::uint32_t g_recoveryKey = 0;

// Survives unloading this DLL, but only for this process. A zero key means
// the previous add succeeded and its wheel key was never identified.
std::string stationMarker() {
    return "ViceWaveStation_" + std::to_string(GetCurrentProcessId());
}
void rememberStation(std::uint32_t key) {
    char value[32];
    snprintf(value, sizeof value, "%u %u", g_extraHandle, key);
    if (!SetEnvironmentVariableA(stationMarker().c_str(), value))
        logInfo("vicewave: could not save the station key for reload");
}


station_key::Wheel unlockedStations() {
    const int count = AUDIO::GET_NUM_UNLOCKED_RADIO_STATIONS();
    if (count <= 0 || count > static_cast<int>(wktt::maxStations)) return {};
    station_key::Wheel keys(count);
    for (int i = 0; i < count; ++i)
        keys[i] = static_cast<std::uint32_t>(AUDIO::GET_RADIO_STATION_NAME(i));
    return keys;
}
int g_extraTries = 0;
double g_extraAt = 0;
template <class F> F viceHookCall(const char* name) {
    const HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    return vh ? reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(vh, name))) : nullptr;
}
void useWktt(const char* why) {
    g_choice = Choice::Ready;
    g_station.use(wktt::key);
    native_listening::extraStation = false;
    station_icon::takeWktts();
    logInfo((std::string("vicewave: taking WKTT's place: ") + why).c_str());
}
// The station's name on the wheel. ViceHook gives it, unless VISE was in the game first: ViceHook doesn't find the game's
// text lookup then, the name stays empty, and ViceWave can't tell its own station on the wheel. VISE gives it there.
bool g_nameSettled = false, g_nameByVise = false;
int g_nameTries = 0;
double g_nameAt = 0;
// The wheel list may not exist yet on the tick that created the station.
int g_iconAttempts = 0;
double g_iconAt = 0;
void assignStationIcon() {
    if (!g_extraHandle || g_iconAttempts >= 8 || g_clock < g_iconAt) return;
    const auto icon = viceHookCall<BOOL (*)(uint32_t, uint64_t)>("radioStationIcon");
    if (icon && icon(g_extraHandle, station_icon::picture())) {
        if (g_iconAttempts) logInfo("vicewave: station icon assigned after retry");
        g_iconAttempts = 8;
        return;
    }
    g_iconAt = g_clock + 1;
    if (++g_iconAttempts == 8) logInfo("vicewave: station icon assignment failed after 8 attempts; check ViceHook");
}
void nameStation() {
    if (!g_extraHandle || g_nameSettled || g_clock < g_nameAt) return;
    g_nameAt = g_clock + 1.0;
    char now[96]{};
    const auto get = viceHookCall<int (*)(uint32_t, char*, int)>("textLabelGet");
    if (get && get(g_extraHandle, now, sizeof now) > 0 && now[0]) { g_nameSettled = true; return; }
    const int how = vise::state() == vise::State::Ready ? vise::call(vise::TextSet, g_extraHandle, native_listening::brand) : vise::kUnavailable;
    if (how == vise::kOk) {
        g_nameSettled = g_nameByVise = true;
        logInfo("vicewave: the station's name is given by VISE (ViceHook couldn't)");
    } else if (++g_nameTries >= 60) {
        g_nameSettled = true;
        char line[128];
        snprintf(line, sizeof line, "vicewave: the station has no name on the wheel (ViceHook couldn't give it one, VISE said %d)", how);
        logInfo(line);
    }
}
using TuneFn = BOOL (*)(uint32_t);
TuneFn stationTune();

bool dropExtra(bool missing = false) {
    if (!g_extraHandle || g_station.id() != g_extraHandle) return false;
    if (const auto tune = stationTune()) tune(0);
    if (!g_station.restore()) return false;
    // Also when the station is gone from the wheel: ViceHook keeps its record of it until told, and two records
    // of one station would leave the second behind at the next removal.
    const auto remove = viceHookCall<BOOL (*)(uint32_t)>("radioStationRemove");
    if (!remove || (!remove(g_extraHandle) && !missing)) {
        logInfo("vicewave: could not remove the added station");
        return false;
    }
    if (g_nameByVise) vise::call(vise::TextClear, g_extraHandle);
    g_nameSettled = g_nameByVise = false;
    g_extraHandle = 0;
    SetEnvironmentVariableA(stationMarker().c_str(), nullptr);
    native_listening::extraStation = false;
    return true;
}

bool stationFallback(const char* why) {
    g_recoveryPoll = 0;
    g_extraHandle = 0;
    g_station = {};
    native_listening::extraStation = false;
    if (station_key::slot(unlockedStations(), wktt::key) >= 0) {
        useWktt(why);
        toast("ViceWave couldn't set up its station and will use WKTT instead.");
        return true;
    }
    g_choice = Choice::Windows;
    logInfo((std::string("vicewave: ") + why + ", WKTT missing, using Windows audio output").c_str());
    toast(g_mode == 4 ? "ViceWave station unavailable. Press Play for Windows audio in the car." :
        "ViceWave station unavailable. Using Windows audio with your Play On setting.");
    return false;
}

bool resolveExtra(bool sameTick = false) {
    const bool last = g_clock >= g_lookupUntil;
    g_extraAt = g_clock + 0.1;
    const auto wheel = unlockedStations();
    if (wheel.empty()) { g_lookupUntil = g_clock + 3.0; return false; }   // the game is building its radio
    const auto match = g_lookup.poll(g_extraHandle, wheel, last, sameTick);
    if (match.key) {
        g_station.use(match.key);
        g_choice = Choice::Ready;
        native_listening::extraStation = true;
        rememberStation(match.key);
        if (match.key != g_extraHandle) {
            char line[128];
            snprintf(line, sizeof line, "vicewave: station handle=0x%08X key=0x%08X slot=%d",
                g_extraHandle, match.key, match.index);
            logInfo(line);
        } else logInfo("vicewave: a station of its own is on the radio wheel");
        return true;
    }
    if (!last) return false;

    return stationFallback("could not identify the added station");
}

// The station it had is not on the wheel any more: look again, a few times, before anything else is tried.
void recoverStation() {
    logInfo("vicewave: station missing, checking the wheel again");
    g_recoveryKey = g_station.id();
    g_recoveryPoll = 1;
    g_choice = Choice::Pending;
    g_extraAt = g_clock + 0.25;
}

// True once it is settled which station ViceWave takes.
bool chooseStation() {
    if (g_choice == Choice::Ready && g_extraHandle) {
        // Also when ViceWave was switched off while a save loaded: nothing followed the station then.
        const auto wheel = unlockedStations();
        if (!wheel.empty() && station_key::slot(wheel, g_station.id()) < 0) {
            g_station.forgetOldManager();
            recoverStation();
        }
    }
    if (g_choice != Choice::Pending) return g_choice == Choice::Ready;
    if (g_clock < g_extraAt) return false;
    if (!g_recoveryPoll && !g_extraHandle) {
        char value[32]{};
        const DWORD size = GetEnvironmentVariableA(stationMarker().c_str(), value, sizeof value);
        if (size) {
            if (size >= sizeof value || sscanf_s(value, "%u %u", &g_extraHandle, &g_recoveryKey) != 2)
                return stationFallback("could not read the previous station key");
            g_station.use(g_recoveryKey);
            g_recoveryPoll = 1;
        }
    }
    if (g_recoveryPoll) {
        const auto action = station_key::recover(g_extraHandle, g_recoveryKey, wktt::key,
            unlockedStations(), g_recoveryPoll >= 5);
        if (action == station_key::Recovery::Wait) {
            g_extraAt = g_clock + 0.25 * (1 << (g_recoveryPoll - 1));
            if (g_recoveryPoll < 5 && !unlockedStations().empty()) ++g_recoveryPoll;
            return false;
        }
        g_recoveryPoll = 0;
        if (action == station_key::Recovery::Reuse) {
            g_station.restore();
            g_station = {};
            g_station.use(g_recoveryKey);
            g_choice = Choice::Ready;
            native_listening::extraStation = g_extraHandle != 0;
            g_iconAttempts = 0;
            return true;
        }
        if (action != station_key::Recovery::Recreate || !dropExtra(true))
            return stationFallback("could not recover the previous station");
        g_station = {};
        g_extraTries = 0;
    }
    if (g_extraHandle) return resolveExtra();
    if (g_replaceWktt) { useWktt("Replace WKTT is on"); return true; }
    const auto add = viceHookCall<uint32_t (*)(const char*, const char*, const wchar_t*)>("radioStationAdd");
    const auto icon = viceHookCall<BOOL (*)(uint32_t, uint64_t)>("radioStationIcon");
    if (!add || !icon) { useWktt("this ViceHook can't add a station (0.24.0 and newer can)"); return true; }
    g_lookup = {unlockedStations()};
    if (g_lookup.before.empty()) return false;
    g_extraAt = g_clock + 2.0;
    // Reserve the reload guard before an add can consume a stock slot.
    if (!SetEnvironmentVariableA(stationMarker().c_str(), "0 0"))
        return stationFallback("could not save the station for reload");
    g_extraHandle = add("radio_vicewave", native_listening::brand, L"");
    if (!g_extraHandle) {
        SetEnvironmentVariableA(stationMarker().c_str(), nullptr);
        if (++g_extraTries >= 5) return stationFallback("could not add the station after five attempts");
        return false;
    }
    rememberStation(0);
    g_lookupUntil = g_clock + 3.0;
    g_nameTries = g_iconAttempts = 0;
    g_nameAt = g_iconAt = g_clock;
    assignStationIcon();
    return resolveExtra(true);
}

std::uint32_t tuneHandle() {
    return g_extraHandle ? g_extraHandle : wktt::key;
}

// A radio already on WKTT holds the station it was tuned to, so swapping the station leaves it on the old one. ViceHook
// moves the player's car radio to whatever is in WKTT's place now.
std::uint32_t g_carrierTracks = 0;
int g_moveTries = 0;
double g_moveAt = 0;
TuneFn stationTune() {
    const HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    const auto version = vh ? reinterpret_cast<uint32_t (*)()>(reinterpret_cast<void*>(GetProcAddress(vh, "getHookVersion"))) : nullptr;
    // Before 0.27.0 it could crash the game when the car's radio was switched afterwards.
    if (!version || version() < 0x001B00) return nullptr;
    return reinterpret_cast<TuneFn>(reinterpret_cast<void*>(GetProcAddress(vh, "radioStationTune")));
}
bool playerInCar() { return PED::IS_PED_IN_ANY_VEHICLE(PLAYER::PLAYER_PED_ID(), FALSE, FALSE, FALSE) != FALSE; }
void keepStockQuiet() {
    if (!g_enabled) return;
    std::uint32_t ids[8]{}, tracks = 0;
    std::size_t count = 0;
    const bool readStock = g_station.stockStreamIds(ids, count, tracks);
    game_radio::setMuted(ids, readStock ? count : 0);
    if (!g_moveTries || g_clock < g_moveAt || !safeNow()) return;
    if (!g_stationReady || !playerInCar() || g_carrierTracks || AUDIO::GET_PLAYER_RADIO_STATION_INDEX() != g_station.activeSlot()) {
        if (g_carrierTracks) logInfo("vicewave: your car's radio is on Vice Spotify now");
        g_moveTries = 0;
        return;
    }
    const auto tune = stationTune();
    const bool asked = tune && tune(tuneHandle());
    g_moveAt = g_clock + 1.0;
    if (--g_moveTries == 0) logInfo(asked ? "vicewave: your car's radio stayed on the old station; retune it once" :
        "vicewave: your car's radio couldn't be moved to Vice Spotify; retune it once");
}
void handStationBack() {
    const bool had = g_stationReady;
    if (had) game_radio::muteOwned();
    g_station.restore();
    g_stationReady = g_stationReported = false;
    g_carrierTracks = 0;
    g_moveTries = 0;
    g_retuneCar = {};
    if (had && safeNow() && playerInCar() && AUDIO::GET_PLAYER_RADIO_STATION_INDEX() == g_station.activeSlot())
        if (const auto tune = stationTune()) tune(tuneHandle());
}
void applyReplaceWktt(bool replace) {
    if (g_replaceWktt == replace) return;
    g_replaceWktt = replace;
    if (!g_extraHandle && g_choice == Choice::Pending) return;   // nothing is in place yet
    toast(replace ? "ViceWave takes WKTT's place after a restart." : "After a restart, Vice Spotify gets its own place on the wheel unless you use VISE.");
}

void KEROSENE_CALL onTick(void*, double dt) {
    g_clock += dt;
    struct End { ~End() { step(nullptr); } } end;
    step("update check");
    {
        char upMsg[160];
        if (update_check::consumeToast(upMsg, sizeof upMsg)) {
            logInfo(upMsg);
            toast(upMsg);
        }
    }
    step("import poll");
    if (online_import::poll()) {
        char line[260];
        snprintf(line, sizeof line, "vicewave: import: %s", online_import::status());
        logInfo(line);
        downloads::ended();
    }
    step("window size");
    if (g_clock - g_winCheck > 2.0) { g_winCheck = g_clock; readWindow(); }
    step("station");
    if (g_stationReady && !g_station.follow()) {
        recoverStation();
        g_moveTries = 0;
        g_retuneCar = {};
        if (g_nativeReady) native_listening::observe(false);
        g_stationReady = g_stationReported = false;
        game_radio::set(false, false, 0);
        game_radio::setOwnedStreams(nullptr, 0);
        g_carrierTracks = 0;
    }
    if (!g_stationReady) g_station.forgetOldManager();
    keepStockQuiet();
    std::size_t resolvedIds = 0;
    bool lookupOk = false;
    if (g_station.hasCarrier() && safeNow()) {
        std::uint32_t ids[8]{};
        std::size_t idCount = 0;
        std::uint32_t activeTracks = 0;
        lookupOk = g_station.activeStreamIds(ids, idCount, activeTracks);
        resolvedIds = lookupOk ? idCount : 0;
        game_radio::setOwnedStreams(ids, resolvedIds);
        g_carrierTracks = activeTracks;
        static std::uintptr_t lastTrack = 0;
        const auto cues = g_station.clearTrackText();
        if (g_debugLog && cues.cleared && cues.first != lastTrack) {
            lastTrack = cues.first;
            char line[160];
            snprintf(line, sizeof line, "vicewave: game mixer: cleared the show's song text on Vice Spotify (%u track(s), %u cues on the first)",
                cues.tracks, cues.cues);
            logInfo(line);
        }
    }
    step("wheel and keys");
#ifdef VICEWAVE_STANDALONE
    if (!standaloneEditorBlocking()) {
        trackWheelHold(GetTickCount64());
        readWheel();
        readStickShortcuts(GetTickCount64());
        if (g_enabled && g_keyboard) readKeyboard();
    }
#else
    trackWheelHold(GetTickCount64());
    readWheel();
    readStickShortcuts(GetTickCount64());
    if (g_enabled && g_keyboard) readKeyboard();
#endif
    phoneTick(GetTickCount64());
    step("card and lyrics");
    drawCard();
    const auto now = GetTickCount64();
    if ((g_style == 1 && viceWheelOpen(now) != g_fxLast.wheelActive) ||
        (g_wheelPanel && viceWheelOpen(now)) != g_fxLast.showWheel ||
        seekStripOpen(now) != g_fxLast.showSeek || (g_fxLast.showSeek && g_fxLast.seekDirection != g_seekDirection)
#ifdef VICEWAVE_STANDALONE
        || standaloneEditorOpen() || g_fxLast.editor.open
#endif
        ) pushCard();
    drawWheelPanelFallback();
    drawLyrics();

    g_timer += dt;
    if (g_timer < 0.25) return;
    g_timer = 0;
    step("rules");
    rules(lookupOk, resolvedIds);
    step("card state");
    pushCard();
    for (const auto& line : vicefx::takeLog()) logInfo(line.c_str());
}

void rules(bool lookupOk, std::size_t resolvedIds) {
    if (localSource()) {
        startLibrary();
        g_libraryStatus = player::status();
    }
    step("rules: player state");
    const media::State st = sourceState();
    if (std::strcmp(st.title, g_st.title) || std::strcmp(st.artist, g_st.artist) || st.status != g_st.status)
        native_listening::publishTrack(st.status == media::NOT_RUNNING ? "" : st.title,
            st.status == media::NOT_RUNNING ? "" : st.artist);
    if (g_nativeReady && viceWheelOpen(GetTickCount64()))
        native_listening::refreshLiveTrack();
    g_st = st;
    step("rules: lyrics");
    const bool lyricsWanted = (g_showLyrics && mediaHere()) || phone_app::open();
    if (g_enabled && lyricsWanted && g_onlineLyrics && st.posMs >= 0 &&
        (!localSource() || !g_libraryStatus.hasLyrics)) {
        lyrics::request(g_libraryData, st.title, st.artist, localSource() ? g_libraryStatus.album : "",
            st.durMs > 0 ? static_cast<int>((st.durMs + 500) / 1000) : 0,
            g_lyricsAnimation == lyrics_fx::SingAlong && g_lyricsFont != lyrics_fx::GameFont);
        static std::string lyricStatus;
        if (auto now = lyrics::status(); now != lyricStatus) {
            lyricStatus = now;
            if (!now.empty()) logInfo(("vicewave: " + now).c_str());
        }
    }
    if (lyricsWanted) readWords();
    step("rules: the rest");
    if (st.status != g_lastStatus || strcmp(st.track, g_lastTrack) != 0) {
        g_lastStatus = st.status;
        if (mediaHere()) g_showUntil = g_clock + 5.0;
        g_pillAt = g_clock + 2.0;
        snprintf(g_lastTrack, sizeof g_lastTrack, "%s", st.track);
    }
    if (st.status == media::NOT_RUNNING) snprintf(g_status, sizeof g_status, "%s", statusText(st.status));
    else snprintf(g_status, sizeof g_status, "%s (%s)", statusText(st.status), st.app);
    snprintf(g_track, sizeof g_track, "%s", st.track[0] ? st.track : "-");
    if (g_api && g_volItem && st.volume >= 0 && st.volume != g_volShown) {  // follow the mixer (the app or someone else changed it)
        g_volShown = st.volume;
        g_api->item_set_int(g_api->context, g_volItem, st.volume);
    }

    if (!safeNow()) { game_radio::set(g_station.hasCarrier(), false, 0); player::heard(false); spatial::set({}, nullptr); return; }
    nameStation();
    assignStationIcon();
    if (g_enabled && !g_stationReady && !g_stationReported && chooseStation()) {
        const int tuned = AUDIO::GET_PLAYER_RADIO_STATION_INDEX();
        bool useCarrier = false;
        if (g_nativeAudio) {
            HMODULE module = nullptr;
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&chooseStation), &module);
            const HRSRC found = FindResourceW(module, MAKEINTRESOURCEW(103), MAKEINTRESOURCEW(10));
            const HGLOBAL loaded = found ? LoadResource(module, found) : nullptr;
            try { useCarrier = loaded && game_radio::attach(static_cast<const unsigned char*>(LockResource(loaded)), SizeofResource(module, found)); }
            catch (...) {}
            if (!useCarrier && !g_carrierReported) {
                g_carrierReported = true;
                char line[180];
                snprintf(line, sizeof line, "vicewave: game mixer: %s; using Windows audio output",
                    game_radio::attachError ? game_radio::attachError : "attach failed");
                logInfo(line);
            }
        }
        const bool canMove = playerInCar() && stationTune();
        wktt::nativeStreamIds = useCarrier && game_radio::nativeDecoder;
        const auto result = g_station.prepare(tuned, useCarrier, canMove);
        // Still waiting after 15 s in a game session: say why, once.
        static double waitingSince = -1;
        static bool waitLogged = false;
        if (result != wktt::Station::Result::Waiting) waitingSince = -1;
        else if (waitingSince < 0) waitingSince = g_clock;
        else if (!waitLogged && g_clock - waitingSince > 15) {
            waitLogged = true;
            char line[220];
            snprintf(line, sizeof line, "vicewave: station still waiting: the game reports %d unlocked stations%s, radio on station %d (255: off)",
                g_station.seenUnlocked, g_station.seenSlot >= 0 ? "" : g_station.isExtra() ?
                " and ViceWave's own isn't among them yet" : " and WKTT isn't unlocked in this save yet", tuned);
            logInfo(line);
        }
        game_radio::set(g_station.hasCarrier(), false, 0);
        g_stationReady = result == wktt::Station::Result::Ready;
        if (g_stationReady) {
            if (g_nativeReady) native_listening::observe(true);   // attached already, before a reload
            if (canMove && tuned == g_station.activeSlot()) { g_moveTries = g_station.hasCarrier() ? 5 : 1; g_moveAt = g_clock; }
        }
        const bool tunedStockWktt = tuned >= 0 && tuned < 255 &&
            static_cast<std::uint32_t>(AUDIO::GET_RADIO_STATION_NAME(tuned)) == g_station.id();
        if (result == wktt::Station::Result::Waiting && tunedStockWktt &&
            g_clock - g_retuneAt >= 0.5 &&
            PED::IS_PED_IN_ANY_VEHICLE(PLAYER::PLAYER_PED_ID(), FALSE, FALSE, FALSE) && nativeExists(kChangeEntityRadio)) {
            g_retuneAt = g_clock;
            const Entity car = PED::GET_VEHICLE_PED_IS_USING(PLAYER::PLAYER_PED_ID(), FALSE);
            Hash tempStation = static_cast<Hash>(AUDIO::GET_RADIO_STATION_NAME(0));
            if (tempStation == g_station.id()) tempStation = static_cast<Hash>(AUDIO::GET_RADIO_STATION_NAME(1));
            if (car.valid() && tempStation && tempStation != g_station.id()) {
                const bool first = !g_retuneCar.valid();
                if (vh::invoke<BOOL>(kChangeEntityRadio, car, tempStation, FALSE, FALSE)) {
                    g_retuneCar = car;
                    if (first) logInfo("vicewave: car loaded on the station already, retuning off for a moment");
                }
            }
        }
        if (g_stationReady && g_retuneCar.valid()) {
            if (ENTITY::DOES_ENTITY_EXIST(g_retuneCar))
                vh::invoke<BOOL>(kChangeEntityRadio, g_retuneCar, static_cast<Hash>(g_station.id()), FALSE, FALSE);
            g_retuneCar = {};
            logInfo("vicewave: tuned the car back to Vice Spotify");
        }
        if (result != wktt::Station::Result::Waiting) {
            g_stationReported = true;
            char line[220];
            if (g_stationReady) {
                snprintf(line, sizeof line, "vicewave: %s at slot %d (unlocked %d, total %u)",
                    g_station.isExtra() ? "its own station is ready" : "WKTT replaced", g_station.activeSlot(), g_station.seenUnlocked, g_station.seenTotal);
            } else {
                snprintf(line, sizeof line, "vicewave: this game build's radio registry was not recognized (%s; mask 0x%X, slot %d, unlocked %d, total %u)",
                    g_station.rejectReason ? g_station.rejectReason : "unknown",
                    g_station.seenMask, g_station.seenSlot, g_station.seenUnlocked, g_station.seenTotal);
            }
            logInfo(line);
            if (g_station.seenMask) {
                const std::string locks = wktt::replacedLocks(reinterpret_cast<std::uintptr_t>(getGameBase()));
                if (!locks.empty()) logInfo(("vicewave: another mod or the launcher replaced the game's " + locks).c_str());
            }
            if (!g_stationReady) toast("ViceWave: the radio station is unavailable on this build.");
            else if (useCarrier) {
                if (g_station.hasCarrier()) {
                    logInfo(game_radio::nativeDecoder ? "vicewave: game mixer: host's own decoder" : "vicewave: game mixer: XApu");
                    logInfo(g_station.canTrackStreams() ?
                        "vicewave: game mixer: ready (independent track list, stream ownership + packet index)" :
                        "vicewave: game mixer: ready (independent track list, packet index)");
                } else {
                    logInfo("vicewave: game mixer: carrier track list unavailable; using Windows audio output");
                }
                if (g_debugLog) {
                    char line[200];
                    snprintf(line, sizeof line, "vicewave: Vault search: station %d (%d with its key), %u track list(s), flags 0x%X, independent %d",
                        g_station.vaultIndex, g_station.vaultMatches, g_station.vaultCount, g_station.vaultFlags,
                        g_station.hasOwnedTrackList() ? 1 : 0);
                    logInfo(line);
                }
            }
        }
    }
    if (g_enabled && g_stationReady && !g_nativeReady && !g_nativeAttempted) {
        g_nativeAttempted = true;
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
        if (g_enabled && g_pauseExit && st.status == media::PLAYING) pauseSource();
        g_ride = false;
    }
    if (!r.inCar) snprintf(g_radio, sizeof g_radio, "On foot");
    else if (r.spotify && !r.powered) snprintf(g_radio, sizeof g_radio, "Vice Spotify (switched off)");
    else if (r.spotify) snprintf(g_radio, sizeof g_radio, "Vice Spotify");
    else if (r.onDemand) snprintf(g_radio, sizeof g_radio, "ON DEMAND (station %d)", r.index);
    else if (r.off) snprintf(g_radio, sizeof g_radio, "Radio off (station %d)", r.index);
    else snprintf(g_radio, sizeof g_radio, "Station %d", r.index);

    if (!g_enabled) { game_radio::set(false, false, 0); player::heard(false); g_wanted = false; g_played = false; g_warned = false; spatial::set({}, nullptr); return; }

    if (g_pauseUnfocused && !gameFocused()) {
        if (!g_resumeFocus && g_wanted && st.status == media::PLAYING) {
            g_resumeFocus = true;
            pauseSource();
        }
        game_radio::set(g_station.hasCarrier(), false, 0);
        player::heard(false);
        spatial::set({}, nullptr);
        return;
    }
    if (r.inCar && g_stationReady && AUDIO::IS_RADIO_RETUNING()) {
        if (!r.spotify || !r.powered) game_radio::receiverSelected = false;
        return;
    }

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
        const Entity currentCar = PED::GET_VEHICLE_PED_IS_USING(PLAYER::PLAYER_PED_ID(), FALSE);
        if (g_station.hasCarrier() && currentCar.valid() && g_lastCar.valid() && currentCar != g_lastCar)
            game_radio::onVehicleChanged();
        g_lastCar = currentCar;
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

    // The boombox: where it is now, and what its own radio wheel says.
    const auto here = playerLocation();
    bool atBoombox = false;
    if (g_boombox.valid()) {
        if (!ENTITY::DOES_ENTITY_EXIST(g_boombox)) {
            g_boombox = {};
            logInfo("vicewave: the boombox is gone");
        } else {
            const auto at = ENTITY::GET_ENTITY_COORDS(g_boombox, FALSE);   // it can be kicked around
            g_boomboxPos = {at.x, at.y, at.z};
            atBoombox = !r.inCar && r.off && listening::withinRange(here, g_boomboxPos, 5.f);
        }
        if (g_boomboxSwitch.update(native_listening::tuneAt.load(), wheelStation(), wheelPower(), atBoombox && g_nativeReady)) {
            logInfo(g_boomboxSwitch.on ? "vicewave: boombox switched on at its wheel" : "vicewave: boombox switched off at its wheel");
            if (g_boomboxSwitch.on) { g_phoneOut = g_phonePlay = false; dropHeadset(); }
        }
    }

    // The Radio prop: tuning one to the Spotify station on foot pins the speaker where you stand.
    // Its own Turn Off / Volume prompts come from the radio wheel observer.
    bool propOn = false;
    if (!r.inCar && r.spotify && g_nativeReady) g_speakerTune = native_listening::tuneAt.load();  // the headphones' own wheel
    if (!r.inCar && r.off && g_nativeReady) {
        using namespace native_listening;
        const auto tuned = tuneAt.load();
        const auto ch = channel.load();
        if (atBoombox) g_speakerTune = tuned;                                    // that was the boombox's wheel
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
    const bool nearBoombox = !r.inCar && g_boombox.valid() && g_boomboxSwitch.on && listening::withinRange(here, g_boomboxPos, radius);
    {
        constexpr std::uint64_t kInConversation = 0xEE263907AB4E780Eull;
        const Entity me = PLAYER::PLAYER_PED_ID();
        const bool talking = !r.inCar && safeNow() && nativeExists(kInConversation) &&
            (AUDIO::_IS_PED_IN_ANY_CONVERSATION(me, FALSE) || AUDIO::_IS_PED_IN_ANY_CONVERSATION(me, TRUE));
        if (g_talk.update(g_clock, talking))
            logInfo(!g_talk.hushed() ? "vicewave: headphones' music back up" : talking ? "vicewave: you're in a talk, headphones' music turned down" :
                "vicewave: headphones' radio cut, music turned down for a moment");
    }
    if (safeNow()) headsetTick();       // the headphones' radio may have gone off by itself: the phone goes on before anything pauses
    if (carStopped && g_headphonesKeep && g_headphonesItem && !g_headphonesStopped && st.status == media::PLAYING) {
        g_phonePlay = true;             // out of the car with them still on: the music goes along
        g_headsetTries = 12;
    }
    if (r.inCar) g_phonePlay = false;   // the car's radio takes over
    if (g_headsetTuned && headgear) g_phonePlay = false;   // the headphones' radio plays it now, with its own wheel
    const bool nearProp = propOn && listening::withinRange(here, g_speaker, radius);
    const bool nearCar = carOutside && listening::withinRange(here, g_carPos, radius);
    g_emitterCar = !nearBoombox && !nearProp && nearCar;
    g_speakerNearby = nearBoombox || nearProp || nearCar;
    const int mode = playMode();
    const bool carSelected = (mode != 3 && r.spotify && r.powered) || (mode == 0 && r.off) || (mode == 1 && r.onDemand) ||
        mode == 2 || (mode == 3 && g_ride);
    g_listening = listening::choose(r.inCar, carSelected, headgear, g_speakerNearby, g_phonePlay);
    if (g_listening != listening::Source::Phone) g_phonePlay = false;
    g_boomboxHeard = g_listening == listening::Source::Speaker && nearBoombox;
    bool want = g_listening != listening::Source::None;
    // Keep listening for carrier packets through a hold or manual pause. Selection, power and
    // playback are separate: waiting for the stream must not turn off its detector.
    const bool receiverSelected = want && g_listening != listening::Source::Phone &&
        (g_boomboxHeard ? g_boomboxSwitch.tuned : (r.spotify && r.powered) || g_emitterCar || propOn);
    // Game Mixer in the car: the music is heard only through the car radio's own stream, so the game decides.
    // When that stream isn't playing (the radio is switched off, whatever the power reading says), ViceWave
    // holds the music paused instead of letting it run on silently; it plays again when the stream comes back.
    {
        static double quietSince = -1;
        static bool holding = false;
        const bool mixerCar = receiverSelected && r.inCar && r.spotify && g_station.hasCarrier();
        if (!mixerCar || game_radio::active()) quietSince = -1;
        else if (quietSince < 0) quietSince = g_clock;
        const bool hold = mixerCar && quietSince >= 0 && g_clock - quietSince > 1.5;
        if (hold != holding) {
            holding = hold;
            if (hold) {
                char line[240];
                snprintf(line, sizeof line, "vicewave: game mixer: no carrier for 1.5 s, holding music (slot %d, tracks %u, lookup %s, IDs %zu, last stream %u, index hits %u)",
                    r.index, g_carrierTracks, lookupOk ? "ok" : "unavailable", resolvedIds,
                    game_radio::carrierStreamId.load(), game_radio::carrierStreams.load());
                logInfo(line);
            } else logInfo(mixerCar ? "vicewave: game mixer: carrier resumed" : "vicewave: game mixer: left car receiver");
        }
        if (hold) want = false;
    }
    if (g_debugLog) {
        static int last = -1;
        const int raw = r.inCar && g_nativeReady && g_lastCar.valid() ? native_listening::vehiclePowered(&g_lastCar) : -2;
        const int wheel = static_cast<int>(native_listening::power.load());
        const int now = (r.inCar ? 1 : 0) | (r.spotify ? 2 : 0) | (r.powered ? 4 : 0) | ((raw + 2) << 3) | (wheel << 6) | ((r.index & 0xff) << 8);
        if (now != last) {
            last = now;
            char line[200];
            snprintf(line, sizeof line, "vicewave: radio state: in car %d, station %d%s, powered %d (car byte %d, wheel %d), mixer stream %d",
                r.inCar, r.index, r.spotify ? " (Vice Spotify)" : "", r.powered, raw, wheel, game_radio::active());
            logInfo(line);
        }
        static unsigned labelsLogged = 0;
        for (const unsigned count = native_listening::seenCount.load(std::memory_order_acquire); labelsLogged < count; ++labelsLogged) {
            const auto& seen = native_listening::seen[labelsLogged];
            char line[160];
            snprintf(line, sizeof line, "vicewave: wheel label %08X from game+0x%X: \"%s\"", seen.name, seen.from, seen.text);
            logInfo(line);
        }
        static uintptr_t labelCaller = 0;
        if (const uintptr_t at = native_listening::otherCaller.load(); at != labelCaller) {
            labelCaller = at;
            char line[120];
            snprintf(line, sizeof line, "vicewave: wheel song line set from game+0x%llX; ViceWave's track put back",
                static_cast<unsigned long long>(at));
            logInfo(line);
        }
        static uint32_t labelKey = 0;
        if (const uint32_t key = native_listening::otherLabelKey.load(); key != labelKey) {
            labelKey = key;
            char line[120];
            snprintf(line, sizeof line, "vicewave: wheel song line was set by property %08X; ViceWave's track put back", key);
            logInfo(line);
        }
    }
    if (g_resumeFocus) {
        g_resumeFocus = false;
        if (want && st.status == media::PAUSED) playSource();
    }
    // Specific user-chosen audio app takes priority; otherwise Spotify / Spotifast / TIDAL by name,
    // or any app playing on an output other than the default one.
    const wchar_t* target = !g_routeApp.empty() ? g_routeApp.c_str() :
                            strcmp(st.app, "Spotifast") == 0 ? L"spotifast.exe" :
                            strcmp(st.app, "Spotify") == 0 ? L"spotify.exe" :
                            strcmp(st.app, "TIDAL") == 0 ? L"tidal.exe" : L"";
    const bool capture = want && (localSource() ? st.status == media::PLAYING :
        (!g_routeApp.empty() || st.status != media::NOT_RUNNING));
    spatial::Mix mix{};
    if (capture && g_listening == listening::Source::Speaker) {
        const auto cam = CAM::GET_GAMEPLAY_CAM_ROT(2);
        const float level = g_emitterCar || g_boomboxHeard ? kLevels[g_level] / 100.f : static_cast<float>(native_listening::volume.load()) / 100.f;
        const auto e = listening::speaker(here, g_boomboxHeard ? g_boomboxPos : g_emitterCar ? g_carPos : g_speaker, cam.z, static_cast<float>(g_speakerRange), level);
        mix = {spatial::Mode::Emitter, e.left, e.right, e.cutoff};
    } else if (capture && (g_listening == listening::Source::Headphones || g_listening == listening::Source::Phone)) {
        const float v = kLevels[g_level] / 100.f;
        mix = {spatial::Mode::Headphones, v, v};
    } else if (capture) {
        const float v = kLevels[g_level] / 100.f;
        mix = {spatial::Mode::Cabin, v, v};
    }
    player::heard(localSource() && want);
    const bool carrier = g_station.hasCarrier();
    // A boombox tuned at its own wheel is a radio like any other; before that the game plays nothing on it.
    const bool radioReceiver = want && receiverSelected;
    const float room = g_listening == listening::Source::Headphones || g_listening == listening::Source::Phone ? g_talk.level() : 1.f;
    game_radio::set(carrier, radioReceiver && (localSource() ? st.status == media::PLAYING : capture),
        static_cast<int>(room * (localSource() ? g_libraryVolume * kLevels[g_level] / 100 : kLevels[g_level])), !localSource(), receiverSelected);
    const bool gameRoute = carrier && radioReceiver && game_radio::active();
    if (gameRoute != g_gameRouteLogged) {
        g_gameRouteLogged = gameRoute;
        if (gameRoute) {
            char line[180];
            snprintf(line, sizeof line, "vicewave: game mixer: active (stream %u, %s, %s)",
                game_radio::carrierStreamId.load(),
                game_radio::lastMatchOwned.load() ? "owned" : "index",
                localSource() ? "Local Files" : "app capture");
            logInfo(line);
        } else {
            logInfo("vicewave: game mixer: inactive");
        }
    }
    if (carrier && nativeExists(0xBD161DCEA2827A85ull)) game_radio::trackLength = vh::invoke<float>(0xBD161DCEA2827A85ull, g_station.id());
    {
        static ULONGLONG nextSteady = 0;
        const auto nowMs = GetTickCount64();
        if (g_debugLog) {
            static unsigned reported = 0;
            const unsigned found = game_radio::carrierStreams.load();
            if (found != reported) {
                reported = found;
                char line[200];
                sprintf_s(line, "vicewave: game mixer: index hit (recording %u, %.1f s by index, game says %.1f s)",
                    game_radio::carrierRecording.load(), game_radio::carrierEstimate.load(), game_radio::carrierGameLength.load());
                logInfo(line);
            }
            if (carrier && nowMs > nextSteady) {
                nextSteady = nowMs + 15000;
                char line[360];
                const float peak = game_radio::musicPeak.exchange(0.f);
                const uint32_t targetRec = game_radio::showRecordings.empty() ? 0u : game_radio::showRecordings[0];
                sprintf_s(line, "vicewave: game mixer: %s, stream %u (%s), target %u, replaced %llu, short %llu, peak %.2f (show %.2f), ch %u, app buffer %.2f s, rate %.4f",
                    localSource() ? "Local Files" : "app capture", game_radio::carrierStreamId.load(),
                    game_radio::lastMatchOwned.load() ? "owned" : "index", targetRec,
                    game_radio::replacedFrames.load(), game_radio::shortFrames.load(), peak,
                    game_radio::showPeak.exchange(0.f), game_radio::carrierLastCh.load(),
                    spatial::gameDepth(), spatial::gameRate());
                logInfo(line);
            }
        } else if (gameRoute) {
            if (!nextSteady) nextSteady = nowMs + 60000;   // one compact health line after a minute, then every 5 min while active
            else if (nowMs >= nextSteady) {
                nextSteady = nowMs + 300000;
                char line[220];
                sprintf_s(line, "vicewave: game mixer: steady (%s, %.0f s played, %.2f s of gaps, %.1f s waiting for music, app buffer %.2f s, rate %.4f, %u skips)",
                    localSource() ? "Local Files" : "app capture",
                    game_radio::replacedFrames.load() / 48000.0, game_radio::shortFrames.load() / 48000.0, game_radio::waitFrames.load() / 48000.0,
                    spatial::gameDepth(), spatial::gameRate(), spatial::gameJumps());
                logInfo(line);
            }
        } else {
            nextSteady = 0;
        }
    }
    // Capture fills the game buffer as soon as WKTT carries a show; your speakers go quiet once the game plays it.
    // Inside a car on Vice Spotify with Game Mixer on, music goes only through the car radio (no duplicate speakers).
    // On foot (Clef headphones, parked running car, Radio prop), Game Mixer takes over whenever the game streams
    // WKTT and cleanly falls back to Windows spatial audio otherwise.
    const bool gameOnly = carrier && radioReceiver && r.inCar && r.spotify;
    spatial::feedGame(carrier && radioReceiver && capture && !localSource(), (gameRoute || gameOnly) && !localSource());
    static listening::Handover handover;
    const bool radioComing = carrier && want && (g_listening == listening::Source::Headphones || (g_listening == listening::Source::Phone &&
        g_headsetTries > 0 && (g_headphonesItem || g_headphonesOwn || g_headphonesBusy || headphonesWanted())));
    const float direct = handover.silent(g_clock, radioComing, gameRoute) ? 0.f : room;
    mix.left *= direct;
    mix.right *= direct;
    if ((gameRoute || gameOnly) && localSource()) spatial::setLocal({});
    else if (localSource()) {
        const float gain = g_libraryVolume / 100.f;
        mix.left *= gain;
        mix.right *= gain;
        spatial::setLocal(mix);
    } else spatial::set(mix, target);

    // While listening: a line when what plays changes, or when it plays but nothing reaches the speakers.
    if (want && g_clock - g_levelLog >= 3.0) {
        g_levelLog = g_clock;
        const auto lv = spatial::level();
        const char* route = "idle";
        if (gameRoute || gameOnly) route = gameRoute ? "game" : "waiting-for-carrier";
        else switch (spatial::status()) {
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
        const bool silent = st.status == media::PLAYING && spatial::status() == spatial::Status::Playing && direct > 0 && lv.out < 0.01f;
        if (strcmp(key, g_levelLine) != 0 || silent) { logInfo(line); snprintf(g_levelLine, sizeof g_levelLine, "%s", key); }
    }
    if (localSource() && g_librarySettings.dynamicMood && g_libraryStatus.ready && g_libraryStatus.hasMoodFolders) {
        static double chaseUntil = -10.0, fastSince = -10.0, fastUntil = -10.0;
        static player::Mood sentMood = player::Mood::Normal;
        const bool wanted = nativeExists(0xF6740262543ACD06ull) &&
            PLAYER::GET_PLAYER_WANTED_LEVEL(PLAYER::PLAYER_PED_ID()) > 0;
        if (wanted) chaseUntil = g_clock + 6.0;
        const float speed = (r.inCar && g_lastCar.valid() && nativeExists(0x5ACC207E04945AEFull)) ?
            ENTITY::GET_ENTITY_SPEED(g_lastCar) : 0.f;
        if (speed >= 38.0f) {
            if (fastSince < 0) fastSince = g_clock;
            if (g_clock - fastSince >= 4.0) fastUntil = g_clock + 8.0;
        } else if (speed < 26.0f) {
            fastSince = -10.0;
        }
        const bool raining = nativeExists(0x3ECFDDB46CE4A0B3ull) && MISC::GET_RAIN_LEVEL() >= 0.25f;
        const int hour = nativeExists(0x3D4E6E6637D30DF7ull) ? CLOCK::GET_CLOCK_HOURS() : 12;
        const bool night = hour >= 20 || hour < 5;
        player::Mood wantMood = player::Mood::Normal;
        if (g_clock < chaseUntil) wantMood = player::Mood::Chase;
        else if (g_clock < fastUntil) wantMood = player::Mood::HighSpeed;
        else if (raining) wantMood = player::Mood::Rain;
        else if (night) wantMood = player::Mood::Night;
        if (wantMood != sentMood) {
            sentMood = wantMood;
            player::setMood(wantMood, want);
            const char* name = wantMood == player::Mood::Chase ? "Chase" :
                               wantMood == player::Mood::HighSpeed ? "High Speed" :
                               wantMood == player::Mood::Rain ? "Rain" :
                               wantMood == player::Mood::Night ? "Night" : "Normal";
            char line[96];
            snprintf(line, sizeof line, "vicewave: dynamic mood -> %s", name);
            logInfo(line);
        }
    }
    {
        static std::string lastRouteMsg;
        const std::string routeMsg = spatial::autoRouteInfo();
        if (!routeMsg.empty() && routeMsg != lastRouteMsg) {
            lastRouteMsg = routeMsg;
            logInfo(("vicewave: " + routeMsg).c_str());
        }
    }
    const auto route = spatial::status();
    if (route != g_loggedRoute) {
        g_loggedRoute = route;
        if (route == spatial::Status::Playing) logInfo(localSource() ? "vicewave: local audio playing through XAudio2" : "vicewave: captured app audio and opened routed playback");
        if (route == spatial::Status::NeedsRoute) logInfo("vicewave: waiting for the selected app on a separate output");
        if (route == spatial::Status::Unavailable) logInfo("vicewave: Windows capture or playback failed");
    }
    if (want && !r.inCar) snprintf(g_radio, sizeof g_radio, "%s", sourceLabel());

    if (want && !g_wanted) {  // just got in, or just tuned to the trigger
        g_showUntil = g_clock + 5.0; g_pillAt = g_clock + 2.0;
        g_played = playMode() == 3 && r.inCar;
        g_warned = false;
        logInfo("vicewave: playing rules met");
    }
    if (want) {
        if (!g_played) {
            if (st.status == media::NOT_RUNNING) {
                if (!g_warned && (!localSource() || g_libraryFolder.empty() || g_libraryStatus.ready || g_libraryFailed)) {
                    g_warned = true;
                    toast(localSource() ? "ViceWave: choose a Music Folder containing audio files." :
                        "ViceWave: open Spotify, a video or any music app and I'll play it.");
                }
            } else {
                g_played = true;
                g_ride = true;
                if (st.status != media::PLAYING) playSource();
            }
        }
    } else if (g_wanted) {  // got out, tuned away, or switched the receiver off
        const bool switchedOff = carStopped || (g_boombox.valid() && !g_boomboxSwitch.on) || (r.spotify && !r.powered) ||
            (g_speakerPlaced && native_listening::power.load() == native_listening::Power::Off);
        if ((g_pauseExit || switchedOff) && st.status == media::PLAYING) pauseSource();
        g_ride = false;
    }
    g_wanted = want;
}

void resetRide() {
    player::heard(false);
    spatial::set({}, nullptr);
    g_wanted = false; g_played = false; g_warned = false; g_ride = false;
    g_resumeFocus = false;
    g_removeTrack.clear();
    g_listening = listening::Source::None;
    g_showUntil = 0;
}
void KEROSENE_CALL clearSpeaker(void*) { g_speakerPlaced = g_speakerNearby = false; }
void KEROSENE_CALL onRange(void*, int32_t v) { g_speakerRange = v < 5 ? 5 : v > 100 ? 100 : v; }
void preview() { g_previewUntil = g_clock + 8.0; }
void KEROSENE_CALL onEnabled(void*, int32_t v) {
    if (!v && g_enabled && mediaHere() && sourceState().status == media::PLAYING) pauseSource();
    g_enabled = v != 0;
    if (g_nativeReady) native_listening::observe(g_enabled && g_stationReady);
    if (!g_enabled) {
        dropHeadset();
        game_radio::set(false, false, 0);
        spatial::restoreAutoRoute();
        handStationBack();
    }
    resetRide();
}
void KEROSENE_CALL onMode(void*, int32_t v)      { g_mode = (v >= 0 && v <= 4) ? v : 4; resetRide(); }
// browsing: the phone app lists your songs while something else plays, too.
void startLibrary(bool browsing) {
    if ((!localSource() && !browsing) || g_libraryFolder.empty() || g_libraryData.empty() || g_libraryFailed || g_libraryStarted) return;
    g_librarySettings.autoplay = false;
    try {
        player::start(g_libraryFolder, g_libraryData, g_librarySettings, nullptr);
        g_libraryStarted = true;
    } catch (...) {
        g_libraryFailed = true;
        logInfo("vicewave: could not start the local library worker");
    }
}
void KEROSENE_CALL onSource(void*, int32_t v) {
    v = std::clamp(v, 0, kSourceCount - 1);
    if (v == g_source && g_routeApp.empty()) return;
    if (localSource() || (g_enabled && mediaHere() && sourceState().status == media::PLAYING)) pauseSource();
    resetRide();
    g_source = v;
    g_routeApp.clear();
    media::setAppFilter(L"");
    spatial::restoreAutoRoute();
    g_volShown = -1;
    if (!localSource()) media::setSource(v);
}
void KEROSENE_CALL onMusicFolder(void*, const char* text) {
    const auto folder = wide(text);
    if (folder == g_libraryFolder) return;
    if (localSource()) resetRide();
    player::stop();
    g_libraryStatus = {};
    g_libraryStarted = false;
    g_libraryFailed = false;
    g_libraryFolder = folder;
}
std::wstring g_importUrl;
constexpr int kPlaylistMost = 2000;
int g_playlistLimit = kPlaylistMost;
void KEROSENE_CALL onImportUrl(void*, const char* text) { g_importUrl = downloads::uncut(downloads::trimmed(wide(text)), downloads::trimmed(downloads::copiedText())); }
void KEROSENE_CALL onImportTrack(void*) {
    if (g_libraryFolder.empty()) { toast("ViceWave: choose a Music Folder first."); return; }
    online_import::start(g_importUrl, g_libraryFolder, 0, g_downloadFolderName);
    toast(online_import::status());
}
void KEROSENE_CALL onPlaylistLimit(void*, int32_t count) { g_playlistLimit = std::clamp(count, 1, kPlaylistMost); }
void KEROSENE_CALL onImportPlaylist(void*) {
    if (g_libraryFolder.empty()) { toast("ViceWave: choose a Music Folder first."); return; }
    online_import::start(g_importUrl, g_libraryFolder, g_playlistLimit, g_downloadFolderName);
    toast(online_import::status());
}
void KEROSENE_CALL onServerSync(void* kind) {
    if (g_libraryData.empty() || g_libraryFolder.empty()) { toast("ViceWave: choose a Music Folder first."); return; }
    online_import::startServer(static_cast<const wchar_t*>(kind), g_libraryData, g_libraryFolder);
    toast(online_import::status());
}
wchar_t kPlex[] = L"plex", kSubsonic[] = L"subsonic";
void KEROSENE_CALL onCancelImport(void*) {
    if (downloads::running) downloads::press(downloads::running); else online_import::cancel();
}
void KEROSENE_CALL txtImport(void*, char* out, uint32_t cap) { snprintf(out, cap, "%s", online_import::status()); }
void loadStationName() {
    const auto folder = online_import::addonFolder();
    if (folder.empty()) return;
    FILE* file = nullptr;
    if (_wfopen_s(&file, (folder + L"ViceWaveStation\\station.ini").c_str(), L"rb") != 0 &&
        _wfopen_s(&file, (folder + L"Kerosene\\addons\\local.pranav.spotify-radio\\ViceWaveStation\\station.ini").c_str(), L"rb") != 0)
        return;
    char line[256];
    while (fgets(line, sizeof line, file)) {
        char* key = line;
        if (std::strncmp(key, "\xef\xbb\xbf", 3) == 0) key += 3;
        while (*key == ' ' || *key == '\t') ++key;
        if (_strnicmp(key, "Name=", 5) != 0) continue;
        char* value = key + 5;
        while (*value == ' ' || *value == '\t') ++value;
        const size_t length = std::strcspn(value, "\r\n");
        value[length] = 0;
        size_t trim = length;
        while (trim && (value[trim - 1] == ' ' || value[trim - 1] == '\t')) value[--trim] = 0;
        if (trim < sizeof native_listening::stationName &&
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value, -1, nullptr, 0) > 0)
            native_listening::publishStationName(value);
        break;
    }
    fclose(file);
}
void KEROSENE_CALL onFocusPause(void*, int32_t enabled) { g_pauseUnfocused = enabled != 0; }
void KEROSENE_CALL onControlPreset(void*, int32_t preset) { g_controlPreset = std::clamp(preset, 0, 4); }
void KEROSENE_CALL onHoldControls(void*, int32_t enabled) { g_holdControls = enabled != 0; }
void KEROSENE_CALL onStickShortcuts(void*, int32_t enabled) { g_stickShortcuts = enabled != 0; }
void KEROSENE_CALL onHoldTime(void*, int32_t ms) { g_holdMs = std::clamp(ms, 300, 4000); }
// A sample line, when no real one shows. again: it comes in anew, to see the animation.
void lookAgain(bool again) {
    if (again || g_clock >= g_lyricsPreview) { ++g_lyricsSample; g_lyricsSampleAt = GetTickCount64(); }
    g_lyricsPreview = g_clock + 5.0;
}
template <size_t N> int32_t within(const char* const (&)[N], int32_t v) { return std::clamp<int32_t>(v, 0, static_cast<int32_t>(N) - 1); }
void KEROSENE_CALL onLyricsFont(void*, int32_t v) { g_lyricsFont = within(lyrics_fx::kFonts, v); }
void KEROSENE_CALL onLyricsAnimation(void*, int32_t v) {
    g_lyricsAnimation = v == within(lyrics_fx::kAnimations, v) ? v : lyrics_fx::Fade;   // one that isn't offered any more
}
void KEROSENE_CALL onLyricsFade(void*, int32_t v) { g_lyricsFade = within(lyrics_fx::kFades, v); }
void KEROSENE_CALL onLyricsColour(void*, int32_t v) { g_lyricsColour = within(lyrics_fx::kColours, v); }
void KEROSENE_CALL onLyricsBacking(void*, int32_t v) { g_lyricsBacking = within(lyrics_fx::kBackings, v); }
void KEROSENE_CALL onLyricsNext(void*, int32_t v) { g_lyricsNext = v != 0; }
void KEROSENE_CALL onLyricsPreview(void*) { lookAgain(true); }
void KEROSENE_CALL onPhoneFont(void*, int32_t v) { g_phoneFont = within(phone_ui::kFonts, v); }
void KEROSENE_CALL onPhoneColour(void*, int32_t v) { g_phoneColour = within(phone_ui::kColours, v); }
void KEROSENE_CALL onPhoneTint(void*, int32_t v) { g_phoneTint = v != 0; }
void KEROSENE_CALL onLyricsX(void*, int32_t position) { g_lyricsX = static_cast<float>(std::clamp(position, 10, 90)); }
void KEROSENE_CALL onLyricsY(void*, int32_t position) { g_lyricsY = static_cast<float>(std::clamp(position, 10, 95)); }
void KEROSENE_CALL onLyricsSize(void*, int32_t size) { g_lyricsSize = std::clamp(size, 12, 60); }
void KEROSENE_CALL onSeekStep(void*, int32_t seconds) { g_seekStep = std::clamp(seconds, 1, 60); }
void KEROSENE_CALL onVolumeStep(void*, int32_t step) { g_volumeStep = std::clamp(step, 1, 25); }
void KEROSENE_CALL onMarkRemove(void*) {
    if (!localSource() || g_libraryStatus.file.empty()) { toast("ViceWave: no local track to move."); return; }
    g_removeTrack = g_libraryStatus.file;
    toast("ViceWave: use Confirm Move to move this track to removed-music.");
}
void KEROSENE_CALL onConfirmRemove(void*) {
    if (g_removeTrack.empty()) { toast("ViceWave: select Move Current Track first."); return; }
    const auto selected = std::move(g_removeTrack);
    g_removeTrack.clear();
    toast(player::removeCurrent(selected) ? "ViceWave: track moved to removed-music." :
        "ViceWave: track changed or could not be moved.");
}
void KEROSENE_CALL onNativeAudio(void*, int32_t enabled) { g_nativeAudio = enabled != 0; }
void KEROSENE_CALL onAutoRoute(void*, int32_t enabled) { g_autoRoute = enabled != 0; spatial::setAutoRoute(g_autoRoute); }

void KEROSENE_CALL onReplaceWktt(void*, int32_t enabled) { applyReplaceWktt(enabled != 0); }
void KEROSENE_CALL onQuietCapture(void*, int32_t enabled) { g_quietCapture = enabled != 0; spatial::setQuietCapture(g_quietCapture); }

std::wstring routeAppLabelW(const std::wstring& exe) {
    if (exe.empty()) return L"Auto";
    for (const auto& a : spatial::runningApps()) {
        if (_wcsicmp(a.exe.c_str(), exe.c_str()) == 0)
            return a.active ? (a.label + L" \u25cf") : a.label;
    }
    std::wstring label = exe;
    if (label.size() > 4 && _wcsicmp(label.c_str() + label.size() - 4, L".exe") == 0)
        label.resize(label.size() - 4);
    if (!label.empty()) label[0] = static_cast<wchar_t>(towupper(label[0]));
    return label;
}

void applyRouteApp(const std::wstring& exe) {
    if (_wcsicmp(g_routeApp.c_str(), exe.c_str()) == 0) return;
    if (localSource() || (g_enabled && mediaHere() && sourceState().status == media::PLAYING)) pauseSource();
    resetRide();
    g_routeApp = exe;
    if (!g_routeApp.empty() && g_source == kLocalSource) {
        g_source = 0;
#ifndef VICEWAVE_STANDALONE
        if (g_api && g_sourceItem) g_api->item_set_list(g_api->context, g_sourceItem, 0);
#endif
    }
    media::setSource(g_routeApp.empty() ? g_source : 0);
    media::setAppFilter(g_routeApp);
    spatial::restoreAutoRoute();
    g_volShown = -1;
}

void cycleRouteApp(int dir) {
    const auto apps = spatial::runningApps();
    std::vector<std::wstring> choices;
    choices.emplace_back();  // "" = Auto
    int currentIdx = 0;
    for (const auto& a : apps) {
        if (!g_routeApp.empty() && _wcsicmp(a.exe.c_str(), g_routeApp.c_str()) == 0)
            currentIdx = static_cast<int>(choices.size());
        choices.push_back(a.exe);
    }
    if (!g_routeApp.empty() && currentIdx == 0) {
        currentIdx = static_cast<int>(choices.size());
        choices.push_back(g_routeApp);
    }
    const int n = static_cast<int>(choices.size());
    if (n <= 1) {
        applyRouteApp(L"");
        return;
    }
    const int next = (currentIdx + dir + n) % n;
    applyRouteApp(choices[static_cast<size_t>(next)]);
}

// Unified selector for Standalone Live Editor: Auto -> Local Files -> every open audio app.
std::wstring unifiedSourceLabelW() {
    if (g_routeApp.empty()) {
        if (g_source == kLocalSource) return L"Local Files";
        if (g_source == 1) return L"Spotify";
        if (g_source == 2) return L"Spotifast";
        if (g_source == 4) return L"TIDAL";
        return L"Auto (Any App)";
    }
    return routeAppLabelW(g_routeApp);
}

void cycleUnifiedSource(int dir) {
    struct Entry { int source; std::wstring app; };
    std::vector<Entry> choices;
    choices.push_back({0, L""});               // Auto (Any App)
    choices.push_back({kLocalSource, L""});    // Local Files
    const auto apps = spatial::runningApps();
    int cur = (g_routeApp.empty() && g_source == kLocalSource) ? 1 : 0;
    for (const auto& a : apps) {
        if (!g_routeApp.empty() && _wcsicmp(a.exe.c_str(), g_routeApp.c_str()) == 0)
            cur = static_cast<int>(choices.size());
        choices.push_back({0, a.exe});
    }
    if (!g_routeApp.empty() && cur == 0) {
        cur = static_cast<int>(choices.size());
        choices.push_back({0, g_routeApp});
    }
    const int n = static_cast<int>(choices.size());
    const int next = (cur + dir + n) % n;
    const auto& pick = choices[static_cast<size_t>(next)];
    if (!pick.app.empty()) {
        applyRouteApp(pick.app);
    } else {
        onSource(nullptr, pick.source);
    }
}

void KEROSENE_CALL txtRouteApp(void*, char* out, uint32_t cap) {
    if (g_routeApp.empty()) {
        const auto apps = spatial::runningApps();
        snprintf(out, cap, "Auto (%zu open)", apps.size());
        return;
    }
    char exeUtf8[128]{};
    WideCharToMultiByte(CP_UTF8, 0, g_routeApp.c_str(), -1, exeUtf8, static_cast<int>(sizeof exeUtf8), nullptr, nullptr);
    const auto lbl = routeAppLabelW(g_routeApp);
    char lblUtf8[128]{};
    WideCharToMultiByte(CP_UTF8, 0, lbl.c_str(), -1, lblUtf8, static_cast<int>(sizeof lblUtf8), nullptr, nullptr);
    snprintf(out, cap, "%s (%s)", lblUtf8, exeUtf8);
}

void KEROSENE_CALL onCycleRouteApp(void*) {
    cycleRouteApp(1);
    char msg[160]{};
    if (g_routeApp.empty()) snprintf(msg, sizeof msg, "ViceWave: Route App -> Auto");
    else {
        char exeUtf8[128]{};
        WideCharToMultiByte(CP_UTF8, 0, g_routeApp.c_str(), -1, exeUtf8, static_cast<int>(sizeof exeUtf8), nullptr, nullptr);
        snprintf(msg, sizeof msg, "ViceWave: Route App -> %s", exeUtf8);
    }
    toast(msg);
}

void KEROSENE_CALL onResetRouteApp(void*) {
    applyRouteApp(L"");
    toast("ViceWave: Route App -> Auto");
}
void KEROSENE_CALL onDynamicTheme(void*, int32_t enabled) { g_dynamicTheme = enabled != 0; preview(); }
void KEROSENE_CALL onCrossfade(void*, int32_t seconds) { g_librarySettings.crossfade = std::clamp(seconds, 0, 8); player::configure(g_librarySettings); }
void KEROSENE_CALL onSimilar(void*, int32_t enabled) { g_similar = enabled != 0; }
void KEROSENE_CALL onSkipTalk(void*, int32_t enabled) { g_skipTalk = enabled != 0; youtube::skipTalk(g_skipTalk); }
void KEROSENE_CALL onLibraryAllSongs(void*, int32_t enabled) { g_libraryAllSongs = enabled != 0; }
void KEROSENE_CALL onLibraryArtists(void*, int32_t enabled) { g_libraryArtists = enabled != 0; }
void KEROSENE_CALL onLibraryAlbums(void*, int32_t enabled) { g_libraryAlbums = enabled != 0; }
void KEROSENE_CALL onLibraryPlaylists(void*, int32_t enabled) { g_libraryPlaylists = enabled != 0; }
void KEROSENE_CALL onLibraryLayout(void*, int32_t mode) { g_playlistsInLibrary = mode != 0; }
bool validDownloadFolderName(const std::wstring& name) {
    if (name.empty() || name.size() > 100 || name == L"." || name == L".." || name.back() == L'.' || name.back() == L' ') return false;
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, name.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (bytes <= 1 || bytes - 1 > KEROSENE_MAX_TEXT) return false;
    for (wchar_t c : name) if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) return false;
    auto stem = name.substr(0, name.find(L'.'));
    while (!stem.empty() && stem.back() == L' ') stem.pop_back();
    for (auto& c : stem) c = static_cast<wchar_t>(towupper(c));
    if (stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL") return false;
    if (stem.size() == 4 && (stem.substr(0, 3) == L"COM" || stem.substr(0, 3) == L"LPT") && stem[3] >= L'1' && stem[3] <= L'9') return false;
    return true;
}
void KEROSENE_CALL onDownloadFolderName(void*, const char* text) {
    const auto name = wide(text ? text : "");
    if (validDownloadFolderName(name)) g_downloadFolderName = name;
}
void KEROSENE_CALL onLookUp(void*, int32_t enabled) { g_librarySettings.lookUp = enabled != 0; player::configure(g_librarySettings); }
void KEROSENE_CALL onDynamicMood(void*, int32_t enabled) { g_librarySettings.dynamicMood = enabled != 0; player::configure(g_librarySettings); }
void KEROSENE_CALL txtMood(void*, char* out, uint32_t cap) {
    if (!localSource()) { snprintf(out, cap, "Local Files only"); return; }
    if (!g_librarySettings.dynamicMood) { snprintf(out, cap, "Off"); return; }
    if (!g_libraryStatus.hasMoodFolders) { snprintf(out, cap, "Add Chase / Fast / Rain / Night folders"); return; }
    const char* name = "Normal";
    switch (g_libraryStatus.activeMood) {
        case player::Mood::Chase: name = "Chase (Wanted)"; break;
        case player::Mood::HighSpeed: name = "High Speed"; break;
        case player::Mood::Rain: name = "Rain"; break;
        case player::Mood::Night: name = "Night"; break;
        default: break;
    }
    snprintf(out, cap, "%s", name);
}
void KEROSENE_CALL onSeekStrip(void*, int32_t enabled) { g_seekStrip = enabled != 0; }
void KEROSENE_CALL onSeekStripY(void*, int32_t height) { g_seekStripY = static_cast<float>(std::clamp(height, 18, 50)); }
void KEROSENE_CALL onWheelPanel(void*, int32_t enabled) { g_wheelPanel = enabled != 0; }
void KEROSENE_CALL onWheelTrack(void*, int32_t enabled) { native_listening::showTrack = enabled != 0; }
void KEROSENE_CALL onWheelSeek(void*, int32_t enabled) { g_wheelSeek = enabled != 0; }
void KEROSENE_CALL onOnlineLyrics(void*, int32_t enabled) { g_onlineLyrics = enabled != 0; if (!enabled) lyrics::clear(); }
// Offline Mode: ViceWave itself stays off the internet. A request already on its way may still end, unread.
void KEROSENE_CALL onOffline(void*, int32_t enabled) {
    const bool online = enabled == 0;
    if (net::allowed() == online) return;
    net::allow(online);
    if (online) {
        update_check::start();
        lyrics::clear();                                 // the song playing gets asked for now
    } else {
        if (auto* i = downloads::find(downloads::running)) { i->state = downloads::State::Waiting; i->percent = -1; }
        downloads::running = 0;                          // starts again once online
        online_import::cancel();
        youtube::cancel();
        g_hit = {};
        player::holdFiles(false);
    }
    logInfo(online ? "vicewave: Offline Mode off" : "vicewave: Offline Mode on, nothing goes online");
}
void KEROSENE_CALL onLyricsLang(void*, int32_t lang) { g_lyricsLang = std::clamp(lang, 0, 3); lyrics::setLanguage(g_lyricsLang); lyrics::clear(); }
void KEROSENE_CALL onLyrics(void*, int32_t enabled) { g_showLyrics = enabled != 0; }
void KEROSENE_CALL onKeyboard(void*, int32_t enabled) { g_keyboard = enabled != 0; }
void selectSourceOffset(int direction) {
    const int next = (g_source + direction + kSourceCount) % kSourceCount;
    onSource(nullptr, next);
    g_saveSoon = true;
    if (g_api && g_sourceItem) g_api->item_set_list(g_api->context, g_sourceItem, next);
}
void KEROSENE_CALL cycleSource(void* direction) { selectSourceOffset(*static_cast<const int*>(direction)); }
int kPreviousSource = -1, kNextSource = 1;
void KEROSENE_CALL onShuffle(void*, int32_t v) { g_librarySettings.shuffle = v != 0; player::configure(g_librarySettings); }
void KEROSENE_CALL onClock(void*, int32_t v) { g_librarySettings.radioClock = v != 0; player::configure(g_librarySettings); }
void KEROSENE_CALL onRemember(void*, int32_t v) { g_librarySettings.rememberPosition = v != 0; player::configure(g_librarySettings); }
void KEROSENE_CALL onLevel(void*, int32_t v) { g_librarySettings.level = v != 0; player::configure(g_librarySettings); }
void KEROSENE_CALL onLevelTarget(void*, int32_t v) { g_librarySettings.levelTarget = static_cast<float>(v); player::configure(g_librarySettings); }
void KEROSENE_CALL onRepeatCount(void*, int32_t v) { g_librarySettings.repeatCount = v; player::configure(g_librarySettings); }
void KEROSENE_CALL onRepeat(void*) { if (localSource()) player::repeat(); }
void KEROSENE_CALL onSeek(void* offset) {
    if (localSource()) player::seekBy(*static_cast<const int*>(offset));
}
int kBackSeconds = -10, kForwardSeconds = 10;
void KEROSENE_CALL txtLibrary(void*, char* out, uint32_t cap) {
    if (!localSource()) { snprintf(out, cap, "Select Local Files under Player"); return; }
    if (g_libraryFolder.empty()) { snprintf(out, cap, "Choose a music folder"); return; }
    if (g_libraryFailed || g_libraryData.empty()) { snprintf(out, cap, "Library unavailable"); return; }
    if (!g_libraryStatus.ready) { snprintf(out, cap, "Scanning"); return; }
    if (!g_libraryStatus.songs) { snprintf(out, cap, "No audio files found"); return; }
    snprintf(out, cap, "%d tracks%s", g_libraryStatus.songs, g_libraryStatus.repeating ? " | Repeat on" : "");
}
void KEROSENE_CALL onPauseExit(void*, int32_t v) { g_pauseExit = v != 0; }
void KEROSENE_CALL onCard(void*, int32_t v)      { g_card = std::clamp(v, 0, 3); }
void KEROSENE_CALL onCardX(void*, int32_t v) { g_cardX = static_cast<float>(std::clamp(v, 0, 100)); preview(); }
void KEROSENE_CALL onCardY(void*, int32_t v) { g_cardY = static_cast<float>(std::clamp(v, 0, 100)); preview(); }
void KEROSENE_CALL onSize(void*, int32_t v)      { g_size = static_cast<float>(std::clamp(v, 50, 200)); preview(); }
void KEROSENE_CALL onPreview(void*)              { preview(); }
void KEROSENE_CALL onStyle(void*, int32_t v)     { g_style = v == 0 ? 0 : 1; preview(); }
void KEROSENE_CALL onViz(void*, int32_t v)       { g_viz = v != 0; }
void KEROSENE_CALL onShrink(void*, int32_t v)    { g_shrink = std::clamp(v, 0, 8); preview(); }

void KEROSENE_CALL onVolume(void*, int32_t v) {
    if (!localSource() && g_volShown < 0) return;   // wait for the mixer before writing app volume
    if (v == g_volShown) return;  // the row was only brought in line with the mixer
    showVolume(g_volShown >= 0 ? g_volShown : g_libraryVolume, v);
    g_volShown = v;
    setPlayerVolume(v);
}
void stepVolume(int d) {
    const int base = g_volShown >= 0 ? g_volShown : sourceState().volume;
    if (base < 0) { toast("ViceWave: the player's volume isn't in Windows' mixer."); return; }
    int v = base + d; v = v < 0 ? 0 : (v > 100 ? 100 : v);
    showVolume(base, v);
    g_volShown = v;
    setPlayerVolume(v);
    if (g_api && g_volItem) g_api->item_set_int(g_api->context, g_volItem, v);
}
void KEROSENE_CALL onVolUp(void*)   { stepVolume(g_volumeStep); }
void KEROSENE_CALL onVolDown(void*) { stepVolume(-g_volumeStep); }
void KEROSENE_CALL onRadioLevel(void*, int32_t v) {
    v = std::clamp(v, 0, 2);
    if (v == g_level) return;
    showVolume(kLevels[g_level], kLevels[v]);
    g_level = v;
    g_timer = 1.0;
}
void KEROSENE_CALL onToggle(void*) { togglePlay(sourceState()); if (g_inCar) g_ride = true; }
void KEROSENE_CALL onNext(void*) { nextTrack(); }
void KEROSENE_CALL onPrev(void*) { previousTrack(); }

void KEROSENE_CALL txtStatus(void*, char* out, uint32_t cap) { snprintf(out, cap, "%s", g_status); }
void KEROSENE_CALL txtTrack(void*, char* out, uint32_t cap)  { snprintf(out, cap, "%s", g_track); }
void KEROSENE_CALL txtRoute(void*, char* out, uint32_t cap) {
    const char* text = localSource() ? "Local library | Windows output" : "Idle";
    switch (spatial::status()) {
        case spatial::Status::Idle: break;
        case spatial::Status::NeedsRoute: text = "Waiting for your music app on a separate Windows output"; break;
        case spatial::Status::WaitingForAudio: text = "Waiting for audio samples"; break;
        case spatial::Status::Playing: text = localSource() ? "Local library playing" : "Routed audio playing"; break;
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

// ---- the boombox ----------------------------------------------------------------------------------------------------------
// Creating a prop waits a few frames, so this runs where waiting is allowed: a Kerosene job, or the standalone's own script.
void KEROSENE_CALL placeBoombox(void*) {
    struct Done { ~Done() { g_boomboxBusy = false; } } done;
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (g_boombox.valid() || !me.valid() || !safeNow() || PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) return;
    const auto at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    const auto ahead = ENTITY::GET_ENTITY_FORWARD_VECTOR(me);
    const float heading = ENTITY::GET_ENTITY_HEADING(me);
    Vector3 pos = at;
    pos.x += ahead.x * 1.3f;
    pos.y += ahead.y * 1.3f;
    pos.z -= .7f;                      // your middle to about the ground; it is set down properly below
    Object prop{};
    if (!spawnObject(kBoomboxes[g_boomboxModel].key, pos, &prop) || !prop.valid()) {
        toast("ViceWave: the game wouldn't put the boombox down here.");
        logInfo("vicewave: the boombox could not be created (ViceHook.log says why)");
        return;
    }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(prop, TRUE, TRUE);          // it stays until you pick it up
    ENTITY::SET_ENTITY_HEADING(prop, heading + 3.14159265f);         // facing you (headings are in radians here)
    OBJECT::PLACE_OBJECT_ON_GROUND_PROPERLY(prop, FALSE, FALSE);
    const auto stands = ENTITY::GET_ENTITY_COORDS(prop, FALSE);
    g_boomboxPos = {stands.x, stands.y, stands.z};
    g_boombox = prop;
    g_phoneOut = false;                // it was put down to be heard
    g_boomboxSwitch.placed(native_listening::tuneAt.load(), wheelStation(), wheelPower());
    g_phonePlay = false;
    dropHeadset();
    g_timer = 1.0;
    logInfo("vicewave: boombox put down");
}
void pickUpBoombox() {
    if (!g_boombox.valid()) return;
    Object prop = g_boombox;
    g_boombox = {};
    g_phoneOut = true;
    if (ENTITY::DOES_ENTITY_EXIST(prop)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&prop));
    g_timer = 1.0;
    logInfo("vicewave: boombox picked up");
}
#ifdef VICEWAVE_STANDALONE
bool g_boomboxAsked = false;
#endif
void KEROSENE_CALL onBoombox(void*) {
    if (g_boombox.valid()) { pickUpBoombox(); return; }
    if (g_boomboxBusy) return;
    if (!g_enabled) { toast("ViceWave: switch Enabled on first."); return; }
    if (g_inCar) { toast("ViceWave: get out of the car to put the boombox down."); return; }
    g_boomboxBusy = true;
#ifdef VICEWAVE_STANDALONE
    g_boomboxAsked = true;
#else
    if (!g_api || !g_api->post_job || g_api->post_job(g_api->context, "Boombox", placeBoombox, nullptr) != KEROSENE_OK) {
        g_boomboxBusy = false;
        toast("ViceWave: the menu is busy, try the boombox again.");
    }
#endif
}
void KEROSENE_CALL onBoomboxModel(void*, int32_t v) { g_boomboxModel = std::clamp(v, 0, static_cast<int>(std::size(kBoomboxes)) - 1); }
void KEROSENE_CALL txtBoombox(void*, char* out, uint32_t cap) {
    snprintf(out, cap, "%s", !g_boombox.valid() ? "Not placed" : !g_boomboxSwitch.on ? "Switched off" : g_boomboxHeard ? "Playing" : "Placed");
}

// ---- headphones for the phone ----------------------------------------------------------------------------------------------
// Waits for the game, so it runs where the boombox does. One job does whatever is needed now: on, off, or nothing.
bool headphonesWanted() {
    return g_enabled && g_headphones != phone_headphones::Off && g_listening == listening::Source::Phone && g_st.status == media::PLAYING;
}
void KEROSENE_CALL changeHeadphones(void*) {
    struct Done { ~Done() { g_headphonesBusy = false; } } done;
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid() || !safeNow()) return;
    const bool back = g_headphonesLost;
    g_headphonesLost = false;
    if (g_headphonesItem && !back) {
        if (g_headphonesPed == me) {
            native_listening::tuneHeadset(0);   // off first, or their radio would play on with nothing on your ears
            phone_headphones::takeOff(me, g_headphonesItem);
        }
        g_headsetTuned = false;
        g_headphonesItem = 0;
        g_headphonesPed = {};
        g_headphonesStopped = g_headphonesSwap = false;
        return;
    }
    if (!back && !headphonesWanted()) return;
    uint32_t item = 0;
    switch (phone_headphones::putOn(me, g_headphones, g_headphonesColour, item)) {
        case phone_headphones::Result::PutOn:
            g_headphonesItem = item;
            g_headphonesPed = me;
            g_headphonesFails = 0;
            g_headphonesCheck = g_clock + 2.0;
            if (back && !g_headsetTuned) g_headsetTries = 12;
            logInfo(back ? "vicewave: the game took the headphones off; they're back on" : "vicewave: headphones on for the phone");
            break;
        case phone_headphones::Result::OwnOnAlready: g_headphonesItem = 0; g_headphonesOwn = true; logInfo("vicewave: you're wearing headphones already, leaving them"); break;
        case phone_headphones::Result::NotSupported: logInfo("vicewave: headphones for the phone need ViceHook 0.29.2 and game build 1.0.2.1"); break;
        case phone_headphones::Result::Failed:
            if (back) { g_headphonesCheck = g_clock + std::min(30.0, 2.0 * ++g_headphonesFails); if (g_headphonesFails > 1) break; }
            logInfo("vicewave: the game wouldn't put the headphones on (ViceHook.log says why)"); break;
    }
}
#ifdef VICEWAVE_STANDALONE
bool g_headphonesAsked = false;
#endif
// The headphones on your character are the game's own radio too: put it on Vice Spotify, and the radio wheel works as if
// you had tuned it yourself.
void headsetTick() {
    static double tunedAt = -10;
    const bool mine = g_headphonesItem && PLAYER::PLAYER_PED_ID() == g_headphonesPed;
    if (g_headphonesItem && !mine) g_headsetTuned = false;
    const bool keep = g_headphonesKeep && mine && !g_headphonesStopped;
    const bool ours = !g_inCar && g_enabled && native_listening::headsetPowered();
    if (g_headsetTuned) {
        if (ours) {
            // Paused, they stay on for two minutes, so the wheel can start the music again. On another station they stay.
            if (!g_headphonesStopped && (g_st.status == media::PLAYING || AUDIO::GET_PLAYER_RADIO_STATION_INDEX() != g_station.activeSlot()))
                g_headphonesUntil = g_clock + 120.0;
        } else {
            g_headsetTuned = false;
            g_headphonesUntil = std::min(g_headphonesUntil, g_clock + 6.0);
            // Switched off by the game, not by you at the wheel: the phone plays on until their radio works again.
            if (keep && !g_inCar && g_clock - g_wheelAt > 2.5 && g_st.status == media::PLAYING) {
                g_phonePlay = true;
                g_headsetTries = 12;
                g_headsetAt = g_clock + (g_clock - tunedAt < 3.0 ? 5.0 : 1.0);
                g_talk.radioCut(g_clock);
                logInfo("vicewave: the game switched the headphones' radio off; the phone plays on");
            }
        }
        return;
    }
    // Switched back on at the wheel.
    if (keep && ours && !g_phonePlay && g_stationReady && g_station.activeSlot() >= 0 && AUDIO::GET_PLAYER_RADIO_STATION_INDEX() == g_station.activeSlot()) {
        g_headsetTuned = true;
        g_headsetTries = 0;
        return;
    }
    if (!g_headsetTries || g_clock < g_headsetAt || !g_phonePlay || g_inCar || g_headphonesBusy || !g_station.station() ||
        (!g_headphonesItem && !g_headphonesOwn)) return;
    if (g_talk.hushed()) return;   // the game wants it off while you're on a call
    if (keep && PED::IS_PED_SWIMMING(PLAYER::PLAYER_PED_ID())) { g_headsetAt = g_clock + 1.0; return; }   // the phone plays till you're out
    const auto result = native_listening::tuneHeadset(g_station.station());
    if (result == native_listening::Headset::On) {
        g_headsetTuned = true;
        g_headsetTries = 0;
        tunedAt = g_clock;
        logInfo("vicewave: the headphones' radio is on Vice Spotify");
        return;
    }
    g_headsetAt = g_clock + 0.5;
    if (--g_headsetTries == 0)
        logInfo(result == native_listening::Headset::None ? "vicewave: these headphones have no radio to tune, so the phone keeps the controls" :
            "vicewave: the headphones' radio didn't take Vice Spotify, so the phone keeps the controls");
}
// Something else plays the music now.
void dropHeadset() {
    g_headsetTries = 0;
    if (g_headphonesItem) g_headphonesStopped = true;
    if (!g_headsetTuned) return;
    g_headsetTuned = false;
    native_listening::tuneHeadset(0);
    g_headphonesUntil = 0;
}
// Persistent Headphones: the game leaves them on in water, in falls and in cars. They come off when you take them off
// (the weapon wheel, or the mod menu) or stop the music on the phone.
void guardTick() {
    if (g_hold.open || g_hold.weapons) g_wheelAt = g_clock;
    bool menu = false;
#ifndef VICEWAVE_STANDALONE
    menu = g_api && KEROSENE_API_HAS(g_api, get_state) && (g_api->get_state(g_api->context) & KEROSENE_STATE_MENU_OPEN);
#endif
    if (menu || g_hold.weapons) g_dressAt = g_clock;
    const bool yours = g_clock - g_dressAt < 2.5;
    static bool raised = false;
    const bool raise = g_enabled && g_headphonesKeep && !yours && safeNow();
    if (raise != raised || g_clock >= g_guardCheck) {
        g_guardCheck = g_clock + 0.25;
        static bool tried = false;
        if (raise && !tried) {
            tried = true;
            logInfo(phone_headphones::attachGuard() ? "vicewave: persistent headphones ready" :
                "vicewave: persistent headphones can't stop the game taking them off on this build; they go back on instead");
        }
        raised = raise;
        phone_headphones::guard(PLAYER::PLAYER_PED_ID(), raise);
    }
    static uint32_t seen[3]{};
    static int logged = 0;
    for (int i = 0; i < 3; ++i) {
        const uint32_t n = headphones_guard::kept[i].load(std::memory_order_relaxed);
        if (n == seen[i]) continue;
        seen[i] = n;
        if (logged++ < 20) {
            char line[120];
            snprintf(line, sizeof line, "vicewave: kept the headphones on (way %d, %u so far%s)", i + 1, n,
                PED::IS_PED_SWIMMING(PLAYER::PLAYER_PED_ID()) ? ", swimming" : g_inCar ? ", in a car" : "");
            logInfo(line);
        }
    }
    // Off some other way: yours to decide if you had a wheel or the menu up, otherwise they go back on.
    if (!g_headphonesKeep || !g_headphonesItem || g_headphonesStopped || g_headphonesSwap || g_headphonesBusy || g_headphonesLost ||
        !safeNow() || g_clock < g_headphonesCheck || !(PLAYER::PLAYER_PED_ID() == g_headphonesPed) ||
        ENTITY::IS_ENTITY_DEAD(PLAYER::PLAYER_PED_ID())) return;
    g_headphonesCheck = g_clock + 0.5;
    if (phone_headphones::wearing(g_headphonesPed, g_headphonesItem) != 0) return;
    if (yours) {
        logInfo("vicewave: you took the headphones off");
        g_headphonesItem = 0;
        g_headphonesPed = {};
        g_headsetTuned = false;
        g_headsetTries = 0;
        g_headphonesTried = true;
        g_headphonesUntil = g_clock + 6.0;
    } else g_headphonesLost = true;
}
void headphonesTick() {
    if (safeNow()) headsetTick();
    guardTick();
    if (!g_headphonesItem) g_headphonesStopped = g_headphonesSwap = false;
    if (headphonesWanted() && !g_headphonesStopped) g_headphonesUntil = std::max(g_headphonesUntil, g_clock + 6.0);
    else if (g_headphonesKeep && g_headphonesItem && g_enabled && !g_headphonesStopped) g_headphonesUntil = std::max(g_headphonesUntil, g_clock + 6.0);
    else if (g_clock >= g_headphonesUntil) g_headphonesTried = g_headphonesOwn = false;
    if (g_headphonesBusy || !safeNow()) return;
    if (g_headphonesItem && !(PLAYER::PLAYER_PED_ID() == g_headphonesPed)) {   // you switched character
        g_headphonesItem = 0;
        g_headphonesPed = {};
        g_headphonesTried = g_headphonesLost = false;
    }
    const bool on = headphonesWanted() && !g_headphonesItem && !g_headphonesTried;
    const bool off = g_headphonesItem && (g_headphonesSwap || g_clock >= g_headphonesUntil);
    if (off) g_headphonesLost = false;
    if (!on && !off && !g_headphonesLost) return;
    if (on) g_headphonesTried = true;   // once each time the music starts, whatever comes of it
    g_headphonesBusy = true;
#ifdef VICEWAVE_STANDALONE
    g_headphonesAsked = true;
#else
    if (!g_api || !g_api->post_job || g_api->post_job(g_api->context, "Headphones", changeHeadphones, nullptr) != KEROSENE_OK) {
        g_headphonesBusy = false;
        if (on) g_headphonesTried = false;
    }
#endif
}
// Another style or colour: the ones on come off now, and the new ones follow while the music plays.
void changeHeadphonesSoon() {
    if (g_headsetTuned) {   // the phone plays while they change
        g_headsetTuned = false;
        g_phonePlay = g_st.status == media::PLAYING;
        g_headsetTries = 12;
    }
    if (g_headphonesItem) g_headphonesSwap = true;
    g_headphonesTried = false;
}
void KEROSENE_CALL onHeadphonesKeep(void*, int32_t v) { g_headphonesKeep = v != 0; g_headphonesStopped = false; }
void KEROSENE_CALL onHeadphones(void*, int32_t v) { g_headphones = std::clamp(v, 0, 2); changeHeadphonesSoon(); }
void KEROSENE_CALL onHeadphonesColour(void*, int32_t v) { g_headphonesColour = std::clamp(v, 0, 5); changeHeadphonesSoon(); }

// ---- the phone app --------------------------------------------------------------------------------------------------------
void KEROSENE_CALL onPhoneApp(void*, int32_t v) {
    g_phoneApp = v != 0;
    g_phoneTried = false;
    g_phoneAttempts = 0;
    g_phoneRetryAt = 0;
    if (!g_phoneApp) phone_app::stop();
}

std::wstring g_pasteNotice;        // about the last paste, shown for a few seconds
double g_pasteUntil = 0, g_downloadsAt = 0;
// The settings on the phone: the same ones as in the mod menu, which shows and saves what is picked here.
KeroItem g_folderItem = 0, g_downloadFolderItem = 0;
std::map<KeroIntFn, KeroItem> g_items;     // the mod menu's rows, by what they call
KeroItem bind(KeroIntFn fn, KeroItem item) { g_items[fn] = item; return item; }
enum { MusicPage, LyricsPage, HeadphonesPage, CardPage, AppPage, LibraryPage };
struct Option {
    enum Kind { Toggle, List, Number } kind;
    int page;
    const wchar_t* title;
    int (*get)();
    KeroIntFn set;
    const char* const* names = nullptr;   // List
    int low = 0, high = 1, step = 1;
    const wchar_t* after = L"";           // Number: the unit
    bool look = false;                    // of the lyrics on the screen: show a line to judge it by
};
constexpr int kFolderSetting = 1000;
constexpr int kDownloadFolderSetting = 1001;
const char* const kLibraryLayouts[] = {"Songs", "Playlists"};
const std::vector<Option>& options() {
    using O = Option;
    const auto list = [](int page, const wchar_t* title, int (*get)(), KeroIntFn set, const char* const* names, size_t count, bool look = false) {
        return O{O::List, page, title, get, set, names, 0, static_cast<int>(count) - 1, 1, L"", look};
    };
    const auto flag = [](int page, const wchar_t* title, int (*get)(), KeroIntFn set, bool look = false) {
        return O{O::Toggle, page, title, get, set, nullptr, 0, 1, 1, L"", look};
    };
    const auto number = [](int page, const wchar_t* title, int (*get)(), KeroIntFn set, int low, int high, int step, const wchar_t* after, bool look = false) {
        return O{O::Number, page, title, get, set, nullptr, low, high, step, after, look};
    };
    static const std::vector<O> all{
        flag(MusicPage, L"Shuffle", [] { return int(g_librarySettings.shuffle); }, onShuffle),
        number(MusicPage, L"Crossfade", [] { return int(g_librarySettings.crossfade); }, onCrossfade, 0, 8, 1, L" s"),
        flag(MusicPage, L"Even out loudness", [] { return int(g_librarySettings.level); }, onLevel),
        number(MusicPage, L"Songs per playlist", [] { return g_playlistLimit; }, onPlaylistLimit, 50, kPlaylistMost, 50, L""),
        flag(MusicPage, L"Go on with similar songs", [] { return int(g_similar); }, onSimilar),
        flag(MusicPage, L"Skip talking in videos", [] { return int(g_skipTalk); }, onSkipTalk),
        flag(MusicPage, L"Names and covers", [] { return int(g_librarySettings.lookUp); }, onLookUp),
        flag(MusicPage, L"Smart resume", [] { return int(g_librarySettings.rememberPosition); }, onRemember),
        flag(MusicPage, L"Keeps going like a radio", [] { return int(g_librarySettings.radioClock); }, onClock),
        flag(MusicPage, L"Mood folders", [] { return int(g_librarySettings.dynamicMood); }, onDynamicMood),
        flag(MusicPage, L"Pause on exit", [] { return int(g_pauseExit); }, onPauseExit),

        list(LibraryPage, L"Library layout", [] { return int(g_playlistsInLibrary); }, onLibraryLayout, kLibraryLayouts, std::size(kLibraryLayouts)),
        flag(LibraryPage, L"All Songs", [] { return int(g_libraryAllSongs); }, onLibraryAllSongs),
        flag(LibraryPage, L"Artists", [] { return int(g_libraryArtists); }, onLibraryArtists),
        flag(LibraryPage, L"Albums", [] { return int(g_libraryAlbums); }, onLibraryAlbums),
        flag(LibraryPage, L"Playlists", [] { return int(g_libraryPlaylists); }, onLibraryPlaylists),

        flag(LyricsPage, L"Show on screen", [] { return int(g_showLyrics); }, onLyrics, true),
        flag(LyricsPage, L"Find online", [] { return int(g_onlineLyrics); }, onOnlineLyrics),
        list(LyricsPage, L"Font", [] { return g_lyricsFont; }, onLyricsFont, lyrics_fx::kFonts, std::size(lyrics_fx::kFonts), true),
        list(LyricsPage, L"Animation", [] { return g_lyricsAnimation; }, onLyricsAnimation, lyrics_fx::kAnimations, std::size(lyrics_fx::kAnimations), true),
        list(LyricsPage, L"Fade", [] { return g_lyricsFade; }, onLyricsFade, lyrics_fx::kFades, std::size(lyrics_fx::kFades), true),
        list(LyricsPage, L"Color", [] { return g_lyricsColour; }, onLyricsColour, lyrics_fx::kColours, std::size(lyrics_fx::kColours), true),
        list(LyricsPage, L"Behind the text", [] { return g_lyricsBacking; }, onLyricsBacking, lyrics_fx::kBackings, std::size(lyrics_fx::kBackings), true),
        flag(LyricsPage, L"Show the next line", [] { return int(g_lyricsNext); }, onLyricsNext, true),
        number(LyricsPage, L"Size", [] { return g_lyricsSize; }, onLyricsSize, 12, 60, 1, L"", true),
        number(LyricsPage, L"Left to right", [] { return int(std::lround(g_lyricsX)); }, onLyricsX, 10, 90, 2, L"%", true),
        number(LyricsPage, L"Top to bottom", [] { return int(std::lround(g_lyricsY)); }, onLyricsY, 10, 95, 1, L"%", true),
        list(LyricsPage, L"Language", [] { return g_lyricsLang; }, onLyricsLang, kLyricsLangs, std::size(kLyricsLangs)),

        list(HeadphonesPage, L"Headphones", [] { return g_headphones; }, onHeadphones, phone_headphones::kStyles, std::size(phone_headphones::kStyles)),
        list(HeadphonesPage, L"Color", [] { return g_headphonesColour; }, onHeadphonesColour, phone_headphones::kColours, std::size(phone_headphones::kColours)),
        flag(HeadphonesPage, L"Never fall off", [] { return int(g_headphonesKeep); }, onHeadphonesKeep),
        list(HeadphonesPage, L"Boombox", [] { return g_boomboxModel; }, onBoomboxModel, kBoomboxNames, std::size(kBoomboxNames)),
        number(HeadphonesPage, L"Boombox range", [] { return g_speakerRange; }, onRange, 5, 100, 5, L" m"),

        list(CardPage, L"Show card", [] { return g_card; }, onCard, kCards, std::size(kCards)),
        list(CardPage, L"Style", [] { return g_style; }, onStyle, kStyles, std::size(kStyles)),
        flag(CardPage, L"Color from the cover", [] { return int(g_dynamicTheme); }, onDynamicTheme),
        list(CardPage, L"Small card sits", [] { return g_shrink; }, onShrink, kPills, std::size(kPills)),
        number(CardPage, L"Size", [] { return int(std::lround(g_size)); }, onSize, 50, 200, 5, L"%"),
        number(CardPage, L"Left to right", [] { return int(std::lround(g_cardX)); }, onCardX, 0, 100, 2, L"%"),
        number(CardPage, L"Top to bottom", [] { return int(std::lround(g_cardY)); }, onCardY, 0, 100, 2, L"%"),

        flag(AppPage, L"Offline mode", [] { return int(!net::allowed()); }, onOffline),
        list(AppPage, L"Font", [] { return g_phoneFont; }, onPhoneFont, phone_ui::kFonts, std::size(phone_ui::kFonts)),
        list(AppPage, L"Color", [] { return g_phoneColour; }, onPhoneColour, phone_ui::kColours, std::size(phone_ui::kColours)),
        flag(AppPage, L"Tinted background", [] { return int(g_phoneTint); }, onPhoneTint),
        number(AppPage, L"Volume step", [] { return g_volumeStep; }, onVolumeStep, 1, 25, 1, L"%"),
        number(AppPage, L"Seek step", [] { return g_seekStep; }, onSeekStep, 1, 60, 1, L" s"),
    };
    return all;
}
void setOption(int id, int dir) {
    const auto& all = options();
    if (id < 0 || id >= static_cast<int>(all.size())) return;
    const Option& o = all[static_cast<size_t>(id)];
    const int was = o.get();
    int next = was;
    if (o.kind == Option::Toggle) next = dir ? dir > 0 : !was;
    else if (dir == 0) next = was + o.step > o.high ? o.low : was + o.step;          // A goes round
    else if (o.kind == Option::List) next = (was + dir + o.high + 1) % (o.high + 1);  // and so does a list
    else next = std::clamp(was + dir * o.step, o.low, o.high);
    if (next != was) {
        o.set(nullptr, next);
        g_saveSoon = true;
        if (const auto item = g_items.find(o.set); g_api && item != g_items.end()) {
            if (o.kind == Option::Toggle) g_api->item_set_toggle(g_api->context, item->second, next);
            else if (o.kind == Option::List) g_api->item_set_list(g_api->context, item->second, next);
            else g_api->item_set_int(g_api->context, item->second, next);
        }
    }
    if (o.look) lookAgain(o.set == onLyricsFont || o.set == onLyricsAnimation || o.set == onLyricsFade);
}
void setDownloadFolderName(const std::wstring& name) {
    if (!validDownloadFolderName(name)) {
        g_pasteNotice = L"Enter a valid folder name without path separators";
        g_pasteUntil = g_clock + 6.0;
        return;
    }
    if (name == g_downloadFolderName) return;
    g_downloadFolderName = name;
    g_saveSoon = true;
    if (g_api && g_downloadFolderItem) {
        char utf8[512]{};
        if (WideCharToMultiByte(CP_UTF8, 0, name.c_str(), -1, utf8, sizeof utf8, nullptr, nullptr))
            g_api->item_set_text(g_api->context, g_downloadFolderItem, utf8);
    }
}
void useFolder(const std::wstring& path) {
    char text[MAX_PATH * 3]{};
    if (path == folders::kDrives || !WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, text, sizeof text, nullptr, nullptr)) return;
    onMusicFolder(nullptr, text);
    g_saveSoon = true;
    if (g_api && g_folderItem) {
        // Kerosene keeps 128 bytes: a longer path is saved in Windows' short form.
        if (std::strlen(text) > KEROSENE_MAX_TEXT) {
            wchar_t brief[MAX_PATH]{};
            const DWORD n = GetShortPathNameW(path.c_str(), brief, MAX_PATH);
            char less[MAX_PATH * 3]{};
            if (n && n < MAX_PATH && WideCharToMultiByte(CP_UTF8, 0, brief, -1, less, sizeof less, nullptr, nullptr) && std::strlen(less) <= KEROSENE_MAX_TEXT)
                std::memcpy(text, less, sizeof text);
            else toast("ViceWave: that folder's path is too long to remember. It works until you quit.");
        }
        if (std::strlen(text) <= KEROSENE_MAX_TEXT) g_api->item_set_text(g_api->context, g_folderItem, text);
    }
    logInfo("vicewave: phone app: music folder changed");
}
// Typed or pasted in the menu, whose text box keeps 40 characters.
void KEROSENE_CALL onMusicFolderText(void*, const char* text) {
    const auto typed = wide(text), full = downloads::uncutFolder(typed, downloads::copiedPath(downloads::copiedText()));
    if (full != typed) useFolder(full);
    else onMusicFolder(nullptr, text);
}
void fillSettings(phone_ui::Model& m) {
    using S = phone_ui::Setting;
    m.font = g_phoneFont;
    m.colour = g_phoneColour;
    m.tint = g_phoneTint;
    m.pages = {L"Music", L"Lyrics", L"Headphones and boombox", L"Player card", L"This app", L"Library"};
    const auto name = [](const char* const* names, int at) { return wide(names[at]); };
    m.pageNotes = {g_libraryFolder.empty() ? L"No folder yet" : g_libraryFolder,
        !g_showLyrics ? L"Off" : name(lyrics_fx::kFonts, g_lyricsFont) + L", " + name(lyrics_fx::kAnimations, g_lyricsAnimation),
        name(phone_headphones::kStyles, g_headphones), name(kCards, g_card), name(phone_ui::kFonts, g_phoneFont) + L", " + name(phone_ui::kColours, g_phoneColour),
        g_playlistsInLibrary ? L"Playlists" : L"Songs"};
    const auto cut = g_libraryFolder.find_last_of(L"\\/");
    m.settings.push_back({kFolderSetting, MusicPage, S::Kind::Folder, L"Music folder", g_libraryFolder.empty() ? L"Choose" :
        cut == std::wstring::npos || cut + 1 >= g_libraryFolder.size() ? g_libraryFolder : g_libraryFolder.substr(cut + 1), false});
    m.settings.push_back({kDownloadFolderSetting, MusicPage, S::Kind::Text, L"Download folder name", g_downloadFolderName, false});
    const auto& all = options();
    for (size_t i = 0; i < all.size(); ++i) {
        const Option& o = all[i];
        const int v = std::clamp(o.get(), o.low, o.high);
        m.settings.push_back({static_cast<int>(i), o.page, o.kind == Option::Toggle ? S::Kind::Switch : S::Kind::Value, o.title,
            o.kind == Option::List ? wide(o.names[v]) : o.kind == Option::Number ? std::to_wstring(v) + o.after : L"", v != 0});
    }
    m.showAllSongs = g_libraryAllSongs;
    m.showArtists = g_libraryArtists;
    m.showAlbums = g_libraryAlbums;
    m.showPlaylists = g_libraryPlaylists;
    m.playlistsInLibrary = g_playlistsInLibrary;
    static const std::wstring music = folders::music();
    m.folderPath = g_libraryFolder.empty() ? music : folders::clean(g_libraryFolder);
    folders::tick();
    static folders::Result listed;
    static std::shared_ptr<const phone_ui::Folder> shown;
    if (listed != folders::current) {
        listed = folders::current;
        shown = listed ? std::make_shared<const phone_ui::Folder>(phone_ui::Folder{listed->path, listed->parent, listed->names, listed->songs, listed->readable}) : nullptr;
    }
    m.folder = shown;
}
// The video the song playing came from, searched or saved; empty for any other.
std::wstring playingVideo() {
    if (!localSource()) return {};
    const auto& file = g_libraryStatus.file;
    const auto folder = youtube::cacheFolder() + L"\\";
    if (_wcsnicmp(file.c_str(), folder.c_str(), folder.size()) != 0) return song_info::videoId(file);
    const auto id = file.substr(folder.size(), 11);
    return youtube::goodId(id) ? id : std::wstring{};
}
std::wstring pastFile() { return g_libraryData + L"\\searches.txt"; }
void readPast() {
    if (g_pastRead || g_libraryData.empty()) return;
    g_pastRead = true;
    FILE* f = nullptr;
    if (_wfopen_s(&f, pastFile().c_str(), L"rb") || !f) return;
    char line[512];
    while (g_past.size() < 10 && fgets(line, sizeof line, f)) {
        std::string text = line;
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
        if (!text.empty()) g_past.push_back(song_info::toWide(text));
    }
    fclose(f);
}
void savePast() {
    FILE* f = nullptr;
    if (g_libraryData.empty() || _wfopen_s(&f, pastFile().c_str(), L"wb") || !f) return;
    for (const auto& p : g_past) fprintf(f, "%s\n", song_info::toUtf8(p).c_str());
    fclose(f);
}
bool savingLink(const std::wstring& link) {
    return std::any_of(downloads::items.begin(), downloads::items.end(), [&](const downloads::Item& i) {
        return i.url == link && (i.state == downloads::State::Waiting || i.state == downloads::State::Running); });
}
phone_ui::Hit shownHit(const youtube::Hit& h) {
    phone_ui::Hit out;
    out.what = static_cast<phone_ui::Hit::What>(h.what);
    out.id = h.id;
    out.title = h.title;
    out.artist = h.what == youtube::What::Song ? h.artist : h.sub;
    out.cover = youtube::cover(h.art);
    out.seconds = h.seconds;
    if (h.what == youtube::What::Song) {
        out.saved = g_hit.library.count(h.id) > 0 || (!downloads::items.empty() && std::any_of(downloads::items.begin(), downloads::items.end(),
            [link = youtube::link(h.id)](const downloads::Item& i) { return i.url == link && i.state == downloads::State::Done; }));   // the library sees it in a moment
        out.saving = !downloads::items.empty() && savingLink(youtube::link(h.id));
    }
    return out;
}
void fillSearch(phone_ui::Model& m) {
    readPast();
    m.past = g_past;
    const auto r = youtube::results();
    m.searching = r.searching;
    m.searchNote = r.note;
    m.hitLoading = g_hit.wanted.id;
    m.hitPlaying = playingVideo();
    m.hitFailed = g_hit.failed;
    m.hitWhy = g_hit.why;
    if (r.hits) {
        auto hits = std::make_shared<std::vector<phone_ui::Hit>>();
        for (const auto& h : *r.hits) hits->push_back(shownHit(h));
        m.hits = std::move(hits);
    }
    for (const auto& [id, page] : youtube::openPages()) {
        auto p = std::make_shared<phone_ui::Page>();
        p->loading = page->loading;
        p->note = page->note;
        p->sub = page->sub;
        p->canSave = !page->playlist.empty();
        for (const auto& d : downloads::items) if (p->canSave && d.url == page->playlist) {
            using S = downloads::State;
            p->saving = d.state == S::Waiting || d.state == S::Running;
            const auto of = [&] { return std::to_wstring(d.at) + L" of " + std::to_wstring(d.of); };
            if (d.state == S::Waiting) { p->saveTitle = L"Waiting to save"; p->saveSub = L"After the download before it"; }
            else if (d.state == S::Failed) { p->saveTitle = L"Save all again"; p->saveSub = d.note; }
            else if (d.state == S::Done) { p->saveTitle = L"Saved"; p->saveSub = d.note; }
            else if (d.of <= 0) { p->saveTitle = L"Saving"; p->saveSub = L"Starting, about 10 seconds a song"; }
            else {
                p->saveTitle = L"Saving " + of();
                p->saveSub = d.title;
                p->savePercent = (std::max(0, d.at - 1) * 100 + std::clamp(d.percent, 0, 100)) / d.of;
            }
            break;
        }
        for (const auto& h : page->hits) p->hits.push_back(shownHit(h));
        m.webPages[id] = std::move(p);
    }
    if (const auto& o = g_hit.now; o.at >= 0 && m.local) {
        auto list = std::make_shared<std::vector<phone_ui::Hit>>();
        for (size_t i = static_cast<size_t>(o.at); i < o.list.size(); ++i) list->push_back(shownHit(o.list[i]));
        m.online = std::move(list);
        m.onlineName = o.name;
    }
}
phone_ui::Model phoneModel() {
    phone_ui::Model m;
    const auto& st = g_st;
    m.enabled = g_enabled;
    m.local = localSource();
    m.nothing = st.status == media::NOT_RUNNING;
    m.playing = st.status == media::PLAYING;
    m.shuffle = g_librarySettings.shuffle;
    m.boombox = g_boombox.valid();
    m.onFoot = !g_inCar;
    m.toPhone = g_phoneOut && !g_boomboxBusy;
    m.source = m.local ? L"Local Files" : !g_routeApp.empty() ? routeAppLabelW(g_routeApp) : wide(st.app);
    if (g_listening != listening::Source::None) m.output = wide(sourceLabel());
    m.title = wide(st.title[0] ? st.title : st.track);
    m.artist = wide(st.artist);
    m.art = wide(st.art);
    m.position = st.posMs >= 0 ? st.posMs / 1000.0 : -1;
    m.duration = st.durMs > 0 ? st.durMs / 1000.0 : -1;
    m.stamp = st.stamp;
    m.seekable = st.seekable;
    m.seekStep = g_seekStep;
    m.volume = g_volShown >= 0 ? g_volShown : st.volume;
    m.app = g_routeApp;
    m.onlineLyrics = g_onlineLyrics && net::allowed();
    m.notice = g_clock < g_pasteUntil ? g_pasteNotice : L"";
    m.playlistLimit = g_playlistLimit;
    fillSettings(m);
    for (const auto& d : downloads::items) {
        using S = phone_ui::Download::State;
        const std::wstring part = d.of > 0 ? std::to_wstring(d.at) + L" of " + std::to_wstring(d.of) : L"";
        std::wstring title = !d.title.empty() ? d.title : d.playlist ? L"YouTube playlist" : L"YouTube link";
        m.downloads.push_back({d.id, std::move(title), d.note, L"", d.state == downloads::State::Waiting ? S::Waiting :
            d.state == downloads::State::Running ? S::Running : d.state == downloads::State::Done ? S::Done : S::Failed, d.percent});
        m.downloads.back().part = part;
    }
    for (const auto& a : spatial::runningApps()) m.apps.push_back({a.exe, a.label, a.path, a.active});

    // The library, in the app's own words; made again only when it changes.
    startLibrary(true);
    m.folderSet = !g_libraryFolder.empty();
    if (g_libraryStarted) {
        static std::shared_ptr<const std::vector<player::SongInfo>> listed;
        static phone_ui::Songs songs;
        const auto status = m.local ? g_libraryStatus : player::status();
        m.scanning = !status.ready;
        const auto now = player::library();
        if (now != listed || !songs) {
            g_hit.library.clear();
            auto out = std::make_shared<std::vector<phone_ui::Song>>();
            out->reserve(now->size());
            for (const auto& s : *now) out->push_back({s.id, wide(s.title.c_str()), wide(s.artist.c_str()), wide(s.album.c_str()), s.cover, s.seconds, s.folder, s.file});
            listed = now;
            songs = std::move(out);
        }
        if (g_hit.library.empty()) {   // new songs, or Offline Mode emptied it
            for (const auto& s : *now) if (const auto id = song_info::videoId(s.file); !id.empty()) g_hit.library[id] = {s.id, s.file};
        }
        m.songs = songs;
        if (g_librarySettings.rememberPosition) {
            auto saved = player::resumePoint();
            m.resumeId = saved.song;
            m.resumeTime = saved.seconds;
            m.resumeFolder = std::move(saved.folder);
        }
        if (m.local) {
            static std::shared_ptr<const std::vector<int>> order;
            auto queue = player::queue();
            if (!order || *order != queue.songs) order = std::make_shared<const std::vector<int>>(std::move(queue.songs));
            m.queue = order;
            m.queueAt = queue.at;
            m.queueScoped = queue.scoped;
            m.repeating = status.repeating;
            if (queue.at >= 0 && queue.at < static_cast<int>(order->size())) m.songId = (*order)[static_cast<size_t>(queue.at)];
        }
    }

    fillSearch(m);
    readWords();
    m.lyrics = g_words;
    return m;
}

// Play was pressed in the app: in a car it is the radio's, on foot it comes from the phone or the boombox, as picked.
void phoneListen() {
    if (!g_enabled) { toast("ViceWave: switch Enabled on in the menu to hear it."); return; }
    if (playerInCar()) {
        g_ride = true;
        if (g_listening == listening::Source::None && g_mode == 4) {
            if (g_stationReady) toast("ViceWave: tune the car radio to Vice Spotify to hear it.");
            else if (g_choice == Choice::Windows) toast("Station unavailable. Using Windows audio in the car.");
            else if (g_stationReported) toast("Station unavailable. Set Play On to Any Vehicle for Windows audio.");
            else toast("Vice Spotify is still being set up.");
        }
    } else if (g_phoneOut || !g_boombox.valid()) {
        g_phoneOut = g_phonePlay = true;
        g_headsetTries = 12;
        g_headphonesStopped = false;
        g_boomboxSwitch.on = false;    // it stays where it stands, quiet, until you pick it again
    } else {
        g_boomboxSwitch.on = true;
        if (!listening::withinRange(playerLocation(), g_boomboxPos, static_cast<float>(g_speakerRange)))
            toast("ViceWave: the boombox is too far away to hear. Pick Phone to listen here.");
    }
    g_timer = 1.0;
}
void phoneUse(int source, const std::wstring& app) {
    if (!app.empty()) applyRouteApp(app);
    else {
        onSource(nullptr, source);
        if (g_api && g_sourceItem) g_api->item_set_list(g_api->context, g_sourceItem, source);
    }
#ifdef VICEWAVE_STANDALONE
    saveStandaloneConfig();
#endif
    g_timer = 1.0;
}
void pasteLink(bool whole) {
    const auto say = [](const wchar_t* text) { g_pasteNotice = text; g_pasteUntil = g_clock + 6.0; };
    const auto link = downloads::trimmed(downloads::copiedText());
    if (link.empty()) { say(L"Nothing copied. Copy a link on your PC first"); return; }
    if (const auto uri = downloads::spotifyUri(link); !uri.empty()) {
        if (!downloads::playInSpotifast(uri)) { say(L"Open Spotifast to play Spotify links"); return; }
        phoneUse(2, L"");
        phoneListen();
        say(L"Playing in Spotifast");
        logInfo("vicewave: phone app: a Spotify link went to Spotifast");
        return;
    }
    if (!net::allowed()) { say(L"Offline mode is on. Apps, Settings, This app"); return; }
    if (!online_import::supportedUrl(link)) { say(L"That isn't a YouTube or Spotify link"); return; }
    if (g_libraryFolder.empty()) { say(L"Pick a music folder first: Apps, Settings, Music"); return; }
    if (whole && !downloads::hasPlaylist(link)) { say(L"That link has no playlist in it"); return; }
    say(!downloads::add(link, whole) ? L"That one is already on its way" : whole || downloads::playlistLink(link) ? L"Playlist added" :
        downloads::hasPlaylist(link) ? L"Added one song. All of it: Paste playlist" : L"Added");
    g_downloadsAt = 0;
}
// The sound of a hit, if it is here already: fetched before, or a song of yours.
bool soundOf(const std::wstring& id, youtube::Sound& out) {
    if (const auto own = g_hit.library.find(id); own != g_hit.library.end()) { out = {id, own->second.file, {}, {}}; return true; }
    const auto it = g_hit.ready.find(id);
    if (it == g_hit.ready.end() || !song_info::exists(it->second.file)) return false;
    out = it->second;
    return true;
}
player::File fileOf(const youtube::Hit& h, const youtube::Sound& s) {
    return {s.file, youtube::cover(h.art), song_info::toUtf8(h.title), song_info::toUtf8(h.artist), s.cuts};
}
void leaveOnline() {   // something else plays
    g_hit.wanted = {};
    if (g_hit.now.at < 0) return;
    g_hit.now = {};
    player::holdFiles(false);
}
void startHit(const youtube::Sound& s) {
    const auto h = g_hit.wanted;
    g_hit.wanted = {};
    g_hit.now = std::move(g_hit.then);
    g_hit.then = {};
    g_hit.now.sent = g_hit.now.at;
    g_hit.startedAt = g_clock;
    if (!localSource() || !g_routeApp.empty()) phoneUse(kLocalSource, L"");
    player::holdFiles(true);
    player::playFile(fileOf(h, s));
    phoneListen();
    char line[200];
    snprintf(line, sizeof line, "vicewave: phone search: playing %s, %.1f s after the press, %zu parts left out", song_info::toUtf8(s.id).c_str(),
        g_clock - g_hit.wantedAt, s.cuts.size());
    logInfo(line);
}
// Plays list[at] now, and the rest of the list after it.
void playList(std::vector<youtube::Hit> list, int at, const std::wstring& name, const std::wstring& mixFor = {}) {
    if (at < 0 || at >= static_cast<int>(list.size())) return;
    const auto id = list[static_cast<size_t>(at)].id;
    g_hit.failed.clear();
    const auto fail = [&](const wchar_t* why) { g_hit.failed = id; g_hit.why = why; };
    if (g_libraryFolder.empty()) { fail(L"Pick a music folder first"); return; }
    startLibrary(true);
    if (!g_libraryStarted) { fail(L"The player didn't start"); return; }
    g_hit.wanted = list[static_cast<size_t>(at)];
    g_hit.wantedAt = g_clock;
    g_hit.then = {};
    g_hit.then.list = std::move(list);
    g_hit.then.at = at;
    g_hit.then.name = name;
    g_hit.then.mixFor = mixFor;
    youtube::Sound s;
    if (soundOf(id, s)) { startHit(s); return; }
    if (!net::allowed()) { g_hit.wanted = {}; fail(L"Offline mode is on"); return; }
    if (g_hit.fetching != id) { g_hit.fetching = id; youtube::sound(id, true); }   // else it is on its way already
}
void playHit(const std::wstring& id, const std::wstring& page) {
    if (page == L"queue") {
        const auto& o = g_hit.now;
        for (size_t i = 0; i < o.list.size(); ++i) if (o.list[i].id == id) { playList(o.list, static_cast<int>(i), o.name, o.mixFor); return; }
        return;
    }
    if (page.empty()) {          // a result: similar songs go on from it
        const auto r = youtube::results();
        if (r.hits) for (const auto& h : *r.hits) if (h.id == id) { playList({h}, 0, L""); return; }
        return;
    }
    const auto p = youtube::page(page);
    if (!p) return;
    std::vector<youtube::Hit> songs;
    int at = -1;
    for (const auto& h : p->hits) if (h.what == youtube::What::Song) {
        if (at < 0 && (id.empty() || h.id == id)) at = static_cast<int>(songs.size());
        songs.push_back(h);
    }
    playList(std::move(songs), at, L"from " + p->title);
}
// Next and Previous among the searched songs. False when there are none to go to, so the player does it.
bool onlineStep(int dir) {
    if (!g_hit.wanted.id.empty()) return true;           // one is on its way
    const auto& o = g_hit.now;
    if (o.at < 0) return false;
    if (dir < 0) {
        const auto st = sourceState();
        if (st.posMs > 3000 || o.at == 0) { player::seekTo(0); return true; }
        playList(o.list, o.at - 1, o.name, o.mixFor);
        return true;
    }
    if (o.at + 1 >= static_cast<int>(o.list.size())) { leaveOnline(); return false; }
    if (o.sent > o.at) player::next();                   // it is there already
    else playList(o.list, o.at + 1, o.name, o.mixFor);
    return true;
}
// Follows the player through the list, and gets what comes next ready.
void onlineTick() {
    auto& o = g_hit.now;
    if (o.at < 0 || !localSource()) return;
    const auto size = [&] { return static_cast<int>(o.list.size()); };
    if (g_clock - g_hit.startedAt > 3) {
        const auto playing = playingVideo();
        int at = -1;
        for (int i = o.at; i <= o.sent && i < size() && at < 0; ++i) if (o.list[static_cast<size_t>(i)].id == playing) at = i;
        if (at < 0) {
            if (g_libraryStatus.ready && !g_libraryStatus.file.empty() && g_hit.wanted.id.empty()) leaveOnline();
            return;
        }
        if (at != o.at) logInfo(("vicewave: phone search: on to " + song_info::toUtf8(o.list[static_cast<size_t>(at)].id)).c_str());
        o.at = at;
    }
    youtube::Mix mix;
    while (youtube::takeMix(mix)) {
        if (mix.id != o.mixFor) continue;
        std::set<std::wstring> have;
        for (const auto& h : o.list) have.insert(h.id);
        size_t added = 0;
        for (auto& h : mix.hits) if (o.list.size() < 500 && have.insert(h.id).second) { o.list.push_back(std::move(h)); ++added; }
        if (o.name.empty() && added) o.name = L"similar songs";
        char line[120];
        snprintf(line, sizeof line, "vicewave: phone search: %zu similar songs", added);
        logInfo(line);
    }
    const auto& last = o.list.back().id;
    if (g_similar && net::allowed() && size() - o.at <= 3 && o.mixFor != last) { o.mixFor = last; youtube::mix(last); }
    const bool more = o.sent + 1 < size() && o.missed < 4;
    static bool held = true;
    if (const bool hold = more || o.sent > o.at; hold != held || g_clock - g_hit.startedAt < .5) { held = hold; player::holdFiles(hold); }
    while (o.sent + 1 < size() && o.sent < o.at + 2) {
        const auto& next = o.list[static_cast<size_t>(o.sent + 1)];
        youtube::Sound s;
        if (soundOf(next.id, s)) { player::queueFile(fileOf(next, s)); ++o.sent; o.missed = 0; continue; }
        if (g_hit.fetching.empty() && g_hit.wanted.id.empty() && net::allowed() && o.missed < 4) { g_hit.fetching = next.id; youtube::sound(next.id, false); }
        break;
    }
}
// Downloads that weren't finished when the game closed go on the next time.
void keepDownloads() {
    static std::string kept;
    static std::wstring file;
    static std::shared_ptr<const std::string> loaded;
    static bool requested = false, restored = false;
    static double nextAt = 0;
    if (g_libraryData.empty() || g_clock < nextAt) return;
    nextAt = g_clock + 1;
    if (file.empty()) file = g_libraryData + L"\\downloads.txt";
    if (!requested) {
        const auto path = file;
        requested = download_io::post([path] {
            std::string text;
            if (FILE* f = nullptr; !_wfopen_s(&f, path.c_str(), L"rb") && f) {
                char buf[16384];
                for (size_t n; text.size() < (4u << 20) && (n = fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
                fclose(f);
            }
            std::shared_ptr<const std::string> result = std::make_shared<const std::string>(std::move(text));
            std::atomic_store(&loaded, result);
        });
        return;
    }
    if (!restored) {
        const auto data = std::atomic_load(&loaded);
        if (!data) return;
        kept = *data;
        restored = true;
        if (!kept.empty()) { downloads::restore(kept); logInfo("vicewave: downloads from last time go on"); }
    }
    const auto now = downloads::unfinished();
    if (now == kept) return;
    const auto path = file;
    if (download_io::post([path, now] {
        if (FILE* f = nullptr; !_wfopen_s(&f, path.c_str(), L"wb") && f) {
            fwrite(now.data(), 1, now.size(), f);
            fclose(f);
        }
    })) kept = now;
}
// The search's own work, every frame.
void hitTick() {
    youtube::Sound s;
    while (youtube::take(s)) {
        if (g_hit.fetching == s.id) g_hit.fetching.clear();
        if (!s.file.empty()) g_hit.ready[s.id] = s;
        if (g_hit.wanted.id == s.id) {
            if (!s.file.empty()) { startHit(s); continue; }
            g_hit.wanted = {};
            g_hit.failed = s.id;
            g_hit.why = s.error;
        } else if (auto& o = g_hit.now; s.file.empty() && o.at >= 0 && o.sent + 1 < static_cast<int>(o.list.size()) && o.list[static_cast<size_t>(o.sent + 1)].id == s.id) {
            o.list.erase(o.list.begin() + o.sent + 1);   // the next one didn't come: the one after it
            ++o.missed;
        }
        if (s.file.empty()) {
            char line[200];
            snprintf(line, sizeof line, "vicewave: phone search: %s didn't come: %s", song_info::toUtf8(s.id).c_str(), song_info::toUtf8(s.error).c_str());
            logInfo(line);
        }
    }
    onlineTick();
    static bool searching = false;
    static double from = 0;
    if (const auto r = youtube::results(); r.searching != searching) {
        searching = r.searching;
        if (searching) from = g_clock;
        else {
            char line[120];
            snprintf(line, sizeof line, "vicewave: phone search: %zu results in %.1f s", r.hits ? r.hits->size() : 0, g_clock - from);
            logInfo(line);
        }
    }
    // The one under the mark for a moment is likely the next press.
    const auto id = phone_app::picked();
    if (id != g_hit.picked) { g_hit.picked = id; g_hit.pickedAt = g_clock; return; }
    if (id.empty() || g_clock - g_hit.pickedAt < .8 || !g_hit.wanted.id.empty() || !g_hit.fetching.empty() || !net::allowed() || id == g_hit.ahead) return;
    g_hit.ahead = id;
    if (youtube::Sound have; soundOf(id, have)) return;
    g_hit.fetching = id;
    youtube::sound(id, false);
}
void phoneAction(const phone_ui::Action& action) {
    using phone_ui::Act;
    switch (action.act) {   // something else to hear: a searched song still on its way doesn't cut in
        case Act::PlaySong: case Act::PlayQueued: leaveOnline(); break;
        case Act::UseLocal: case Act::UseAny: case Act::UseApp: case Act::Toggle: g_hit.wanted = {}; break;
        default: break;
    }
    switch (action.act) {
        case Act::Toggle: {
            const auto st = sourceState();
            if (st.status == media::PLAYING) {
                pauseSource();
                g_phonePlay = false;
                if (g_headphonesKeep && g_headphonesItem) {   // stopped on the phone: that's when they come off
                    g_headphonesStopped = true;
                    g_headphonesUntil = g_clock + 2.0;
                }
            } else { togglePlay(st); if (st.status != media::NOT_RUNNING) phoneListen(); }
            break;
        }
        case Act::Next: nextTrack(); break;
        case Act::Previous: previousTrack(); break;
        case Act::Quieter: stepVolume(-g_volumeStep); return;   // no rules now: they would read the volume from before
        case Act::Louder: stepVolume(g_volumeStep); return;
        case Act::Mute: {
            static int before = 50;
            const int now = g_volShown >= 0 ? g_volShown : sourceState().volume;
            if (now > 0) before = now;
            stepVolume(now > 0 ? -now : before);
            return;
        }
        case Act::Shuffle:
            g_librarySettings.shuffle = !g_librarySettings.shuffle;
            player::configure(g_librarySettings);
            g_saveSoon = true;
            if (g_api && g_shuffleItem) g_api->item_set_toggle(g_api->context, g_shuffleItem, g_librarySettings.shuffle);
            break;
        case Act::Repeat: if (localSource()) player::repeat(); break;
        case Act::Boombox: onBoombox(nullptr); break;
        case Act::OnPhone: {
            const bool going = g_listening != listening::Source::None && sourceState().status == media::PLAYING;
            g_phoneOut = true;
            g_boomboxSwitch.on = false;
            if (going) phoneListen();   // the music moves over without stopping
            break;
        }
        case Act::OnBoombox:
            if (!g_boombox.valid()) { onBoombox(nullptr); break; }
            g_phoneOut = g_phonePlay = false;
            dropHeadset();
            phoneListen();
            break;
        case Act::PasteList: pasteLink(true); break;
        case Act::Seek: {
            const auto st = sourceState();
            if (!st.seekable || st.posMs < 0) return;
            g_lastSeekAt = g_clock;
            if (localSource()) player::seekTo(action.seconds);
            else {
                const double at = st.posMs / 1000.0 + (st.status == media::PLAYING ? double(GetTickCount64() - st.stamp) / 1000 : 0);
                media::seekBy(static_cast<int>(std::lround(action.seconds - at)));
            }
            return;
        }
        case Act::Set: setOption(action.id, action.dir); return;
        case Act::SetText:
            if (action.id == kDownloadFolderSetting) setDownloadFolderName(action.exe);
            return;
        case Act::Browse: folders::open(action.exe); return;
        case Act::UseFolder: useFolder(action.exe); break;
        case Act::PastePath: {
            const auto path = folders::clean(downloads::copiedPath(downloads::copiedText()));
            const bool looks = path.size() >= 3 && path.size() < MAX_PATH && (path[1] == L':' || path.compare(0, 2, L"\\\\") == 0) ;
            g_pasteNotice = looks ? L"Opened below" : L"Nothing copied that looks like a folder";
            g_pasteUntil = g_clock + 6.0;
            if (looks) phone_app::openFolder(path);
            return;
        }
        case Act::Search:
            g_hit.failed.clear();
            youtube::search(action.exe, action.id);
            g_past.erase(std::remove(g_past.begin(), g_past.end(), action.exe), g_past.end());
            g_past.insert(g_past.begin(), action.exe);
            if (g_past.size() > 10) g_past.resize(10);
            savePast();
            return;
        case Act::ForgetPast: g_past.clear(); savePast(); return;
        case Act::OpenPage: youtube::open(action.exe); return;
        case Act::PlayPage: playHit({}, action.exe); break;
        case Act::SavePage:
            if (const auto p = youtube::page(action.exe); p && !p->playlist.empty() && net::allowed() && !g_libraryFolder.empty()) {
                downloads::add(p->playlist, true);
                logInfo(("vicewave: phone search: saving all of " + song_info::toUtf8(p->title)).c_str());
                g_downloadsAt = 0;
            }
            return;
        case Act::PlayHit: playHit(action.exe, action.page); break;
        case Act::SaveHit:
            if (!net::allowed() || g_libraryFolder.empty()) return;
            downloads::add(youtube::link(action.exe));
            g_downloadsAt = 0;
            return;
        case Act::PasteText: {
            const auto text = downloads::copiedText();
            const auto link = downloads::trimmed(text);
            if (online_import::supportedUrl(link) || !downloads::spotifyUri(link).empty()) { phone_app::openLinks(); pasteLink(false); }
            else phone_app::type(text.substr(0, text.find_first_of(L"\r\n")));
            return;
        }
        case Act::PlaySong:
            if (!localSource() || !g_routeApp.empty()) phoneUse(kLocalSource, L"");
            player::playSong(action.id, action.scope, action.exe);
            phoneListen();
            break;
        case Act::PlayQueued: player::playQueued(action.id); phoneListen(); break;
        case Act::UseLocal: phoneUse(kLocalSource, L""); break;
        case Act::UseAny: phoneUse(0, L""); break;
        case Act::UseApp: phoneUse(0, action.exe); break;
        case Act::Paste: pasteLink(false); break;
        case Act::Download: downloads::press(action.id); g_downloadsAt = 0; break;
        case Act::None: break;
    }
    g_timer = 1.0;   // the rules run this frame, so the screen follows at once
}
#ifdef VICEWAVE_STANDALONE
void keepFromPhone(bool) { pad_guard::keep(true); }   // LB and RB turn its tabs
#else
void keepFromPhone(bool typing) {
    if (!g_api || !KEROSENE_API_HAS(g_api, block_key)) return;
    g_api->input_capture(g_api->context, KEROSENE_CAPTURE_PAD_NAV | (typing ? KEROSENE_CAPTURE_KEYBOARD : 0));
    for (const uint32_t key : {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_BACK}) g_api->block_key(g_api->context, key);
}
#endif
void phoneTick(unsigned long long now) {
    step("phone: start");
    if (!g_iconTried && !g_libraryData.empty()) {
        g_iconTried = true;
        station_icon::start();      // again after a reload; else it was done as this was loaded
    }
    station_icon::tick(now);
    for (std::string lines = station_icon::takeLog(); !lines.empty();) {
        const auto end = lines.find('\n');
        logInfo(lines.substr(0, end).c_str());
        lines = end == std::string::npos ? std::string{} : lines.substr(end + 1);
    }
    if (g_phoneApp && !g_phoneTried && g_clock >= g_phoneRetryAt && safeNow()) {
        const bool last = ++g_phoneAttempts >= 4;
        g_phoneTried = phone_app::start(logInfo, keepFromPhone, last) || last;
        if (!g_phoneTried) g_phoneRetryAt = g_clock + (1 << (g_phoneAttempts - 1));
    }
    step("phone: app");
    phone_app::Input input;
    Pad pad{};
    if (g_getPad && g_getPad(&pad)) input.buttons = pad.buttons;
    input.keyboard = gameFocused();
    phone_app::tick(now, input);
    phone_ui::Action action;
    while (phone_app::take(action)) { step("phone: pressed", static_cast<int>(action.act)); phoneAction(action); }
    step("phone: search");
    hitTick();
    step("phone: downloads");
    keepDownloads();
    if (downloads::pending() && g_clock >= g_downloadsAt) {   // they go on with the phone put away
        g_downloadsAt = g_clock + .4;
    downloads::tick(g_libraryFolder, g_playlistLimit, g_downloadFolderName);
    }
    step("phone: lists");
    if (phone_app::wantsModel(now)) phone_app::setModel(phoneModel());
    step("phone: headphones");
    headphonesTick();
}

// "Turn Everything Off": stop controlling media. Whatever it is doing stays.
void KEROSENE_CALL onEffectsOff(void*, const KeroEventV1*) { onEnabled(nullptr, 0); clearSpeaker(nullptr); pickUpBoombox(); }

// Everything ViceWave started stops here, and the game gets back what it took. Its code may be unloaded right after.
void shutDown() {
    phone_app::stop();
    keys::stop();
#ifdef VICEWAVE_STANDALONE
    pad_guard::stop();
#endif
    station_icon::stop();
    dropHeadset();
    pickUpBoombox();
    g_phoneAttempts = 0;
    g_phoneRetryAt = 0;
    g_phoneTried = g_iconTried = g_boomboxBusy = g_headphonesBusy = g_headphonesTried = false;
    headphones_guard::owner = 0;
    if (g_headphonesItem && safeNow() && PLAYER::PLAYER_PED_ID() == g_headphonesPed)
        phone_headphones::takeOffNow(g_headphonesPed, g_headphonesItem);   // nothing of ours stays on you
    g_headphonesItem = 0;
    g_headphonesLost = g_headphonesStopped = g_headphonesSwap = false;
    g_shuffleItem = g_folderItem = 0;
    g_items.clear();
    g_enabled = false;
    g_nativeAttempted = false;
    spatial::setExitPauseCallback(nullptr);
    net::allow(false);
    update_check::stop();
    native_listening::observe(false);
    game_radio::set(false, false, 0);
    online_import::cancel();
    download_io::stop();
    youtube::stop();
    g_hit = {};
    if (auto* left = downloads::find(downloads::running)) { left->state = downloads::State::Waiting; left->percent = -1; }
    downloads::running = 0;
    lyrics::stop();
    lyrics_fx::stop();
    folders::stop();
    vicefx::stop();
    handStationBack();
    if (safeNow()) dropExtra();
    g_choice = Choice::Pending;
    g_recoveryPoll = 0;
    g_station = {};
    g_lookup = {};
    g_extraHandle = 0;
    g_extraAt = 0;
    g_extraTries = 0;
    spatial::stop();
    player::stop();
    media::stop();
}

}  // namespace

// ---- settings that moved to another menu page ----
// Kerosene saves a setting as "<page>/<label>=<value>" in the add-on's values.ini. When a setting moves from
// the first page ("ViceWave") to a page of its own, its old value is copied over once, so nobody's settings
// reset on the update.
std::map<std::string, std::string> g_savedValues;

std::wstring savedValuesFile() { return g_libraryData.empty() ? std::wstring{} : g_libraryData + L"\\values.ini"; }

void loadSavedValues() {
    g_savedValues.clear();
    const auto path = savedValuesFile();
    FILE* file = nullptr;
    if (path.empty() || _wfopen_s(&file, path.c_str(), L"rb") != 0) return;
    char line[2048];
    while (fgets(line, sizeof line, file)) {
        std::string text = line;
        if (text.compare(0, 3, "\xef\xbb\xbf") == 0) text.erase(0, 3);
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
        if (text.empty() || text[0] == '#') continue;
        const auto equals = text.find('=');
        if (equals == std::string::npos) continue;
        g_savedValues[text.substr(0, equals)] = text.substr(equals + 1);
    }
    fclose(file);
}

// The old value of a moved setting, or nothing if it has a value on its new page already (or never had one).
bool movedValue(const char* page, const char* label, const char* oldLabel, std::string& value, const char* oldPage = "ViceWave") {
    if (g_savedValues.count(std::string(page) + "/" + label)) return false;
    const auto old = g_savedValues.find(std::string(oldPage ? oldPage : "ViceWave") + "/" + (oldLabel ? oldLabel : label));
    if (old == g_savedValues.end()) return false;
    value = old->second;
    // Written now too, so the next launch reads it from the new key even before Kerosene saves again.
    if (FILE* file = nullptr; _wfopen_s(&file, savedValuesFile().c_str(), L"ab") == 0) {
        fprintf(file, "%s/%s=%s\n", page, label, value.c_str());
        fclose(file);
    }
    g_savedValues[std::string(page) + "/" + label] = value;
    return true;
}

enum SettingKind { kToggle, kInt, kList };
void KEROSENE_CALL txtUntested(void*, char* out, uint32_t capacity) { snprintf(out, capacity, "%s", "tagged EXP"); }

// For toggles, whole numbers and lists: shows the old value and applies it.
void carryOver(KeroItem item, const char* page, const char* label, void (KEROSENE_CALL* apply)(void*, int32_t),
               SettingKind kind, const char* oldLabel = nullptr, const char* oldPage = "ViceWave") {
    std::string value;
    if (!item || !movedValue(page, label, oldLabel, value, oldPage)) return;
    char* end = nullptr;
    const long number = strtol(value.c_str(), &end, 10);
    if (end == value.c_str()) return;
    if (kind == kToggle) g_api->item_set_toggle(g_api->context, item, number != 0);
    else if (kind == kInt) g_api->item_set_int(g_api->context, item, static_cast<int32_t>(number));
    else g_api->item_set_list(g_api->context, item, static_cast<int32_t>(number));
    apply(nullptr, static_cast<int32_t>(number));
}

bool readDebugSwitch() {
    wchar_t env[16]{};
    if (GetEnvironmentVariableW(L"VICEWAVE_DEBUG", env, static_cast<DWORD>(std::size(env))) > 0 && env[0] == L'1')
        return true;
    const auto folder = online_import::addonFolder();
    if (folder.empty()) return false;
    return GetPrivateProfileIntW(L"Debug", L"GameMixer", 0, (folder + L"SpotifyRadioSpatial.ini").c_str()) != 0;
}

void carryOverText(KeroItem item, const char* page, const char* label, void (KEROSENE_CALL* apply)(void*, const char*)) {
    std::string value;
    if (!item || !movedValue(page, label, nullptr, value)) return;
    g_api->item_set_text(g_api->context, item, value.c_str());
    apply(nullptr, value.c_str());
}

#ifdef VICEWAVE_STANDALONE
std::atomic<bool> g_standaloneStop{false};
std::atomic<bool> g_standaloneCleaned{false};
HANDLE g_onlyCopy = nullptr;        // held by the copy that runs
HMODULE g_standaloneModule = nullptr;
std::wstring g_iniPath;
FILETIME g_iniTime{};
double g_iniCheckAt = 0;

std::string utf8Of(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out.data(), n, nullptr, nullptr);
    return out;
}

void writeDefaultStandaloneIni(const std::wstring& path) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || !f) return;
    static const char kDefaultIni[] =
        "; ViceWave " VICEWAVE_EDITION " (No Kerosene required)\r\n"
        "; Edit this file or use ViceWave Setup & Studio. Changes reload live in-game within 2 seconds.\r\n"
        "\r\n"
        "[ViceWave]\r\n"
        "Enabled=1\r\n"
        "; PlayOn: 0=Radio OFF, 1=ON DEMAND, 2=Any Vehicle, 3=Button Only, 4=Vice Spotify\r\n"
        "PlayOn=4\r\n"
        "; Player: 0=Any Music, 1=Spotify, 2=Spotifast, 3=Local Files, 4=TIDAL\r\n"
        "Player=0\r\n"
        "PauseOnExit=1\r\n"
        "; OfflineMode: 1 keeps ViceWave off the internet\r\n"
        "OfflineMode=0\r\n"
        "GameMixer=1\r\n"
        "AutoRoute=1\r\n"
        "; QuietCapture: 1 turns the music app down where it plays (no second output needed), 0 moves it to a spare output\r\n"
        "QuietCapture=1\r\n"
        "; ReplaceWKTT: 0=own place on the wheel (with VISE it takes WKTT's place either way), 1=always WKTT's place. After a restart\r\n"
        "ReplaceWKTT=0\r\n"
        "; RouteApp: empty=Auto, or a specific process name like chrome.exe / Spotify.exe / vlc.exe\r\n"
        "RouteApp=\r\n"
        "; RadioVolume: 0=High, 1=Medium, 2=Low\r\n"
        "RadioVolume=0\r\n"
        "\r\n"
        "[PlayerCard]\r\n"
        "; ShowCard: 0=Off, 1=On Track Change, 2=Always, 3=Always (Pill After 2s)\r\n"
        "ShowCard=3\r\n"
        "; CardStyle: 0=Classic, 1=Animated\r\n"
        "CardStyle=1\r\n"
        "AlbumArtAccent=1\r\n"
        "PillPosition=7\r\n"
        "CardX=100\r\n"
        "CardY=0\r\n"
        "CardSize=100\r\n"
        "Visualizer=0\r\n"
        "\r\n"
        "[Lyrics]\r\n"
        "SyncedLyrics=0\r\n"
        "FindLyricsOnline=0\r\n"
        "; LyricsLanguage: 0=Original, 1=English, 2=Spanish, 3=Any\r\n"
        "LyricsLanguage=0\r\n"
        "LyricsX=50\r\n"
        "LyricsY=82\r\n"
        "LyricsSize=21\r\n"
        "; LyricsFont: 0=Game, 1=Bahnschrift, 2=Segoe UI, 3=Trebuchet, 4=Georgia, 5=Impact, 6=Consolas, 7=Segoe Print, 8=Ink Free\r\n"
        "LyricsFont=1\r\n"
        "; LyricsAnimation: 0=None, 1=Fade, 2=Move Up, 3=Zoom, 4=Sing Along (songs whose lyrics time every word)\r\n"
        "LyricsAnimation=1\r\n"
        "; LyricsFade: 0=Quick to 3=Very Slow. LyricsColor: 0=White, 1=Cover, 2=Yellow, 3=Pink, 4=Blue, 5=Green\r\n"
        "LyricsFade=1\r\n"
        "LyricsColor=0\r\n"
        "; LyricsBacking: 0=Shadow, 1=Outline, 2=Dark Box, 3=None\r\n"
        "LyricsBacking=0\r\n"
        "LyricsNextLine=0\r\n"
        "\r\n"
        "[RadioWheel]\r\n"
        "WheelControls=0\r\n"
        "ControlsPanel=0\r\n"
        "TrackAndArtist=1\r\n"
        "SeekStrip=1\r\n"
        "SeekStripY=34\r\n"
        "TriggerSeeking=1\r\n"
        "SeekStep=10\r\n"
        "\r\n"
        "[Shortcuts]\r\n"
        "StickShortcuts=1\r\n"
        "KeyboardShortcuts=1\r\n"
        "VolumeStep=5\r\n"
        "PauseWhenUnfocused=0\r\n"
        "\r\n"
        "[MusicLibrary]\r\n"
        "MusicFolder=\r\n"
        "Shuffle=1\r\n"
        "Crossfade=3\r\n"
        "DynamicMood=1\r\n"
        "RememberPosition=0\r\n"
        "RadioClock=1\r\n"
        "LevelTracks=1\r\n"
        "LoudnessTarget=-14\r\n"
        "RepeatCount=1\r\n"
        "SongNamesAndCovers=1\r\n"
        "; SimilarSongs: a song from the phone's YouTube search goes on with similar ones. SkipTalking: leaves out the parts of a music video that aren't music (SponsorBlock)\r\n"
        "SimilarSongs=1\r\nSkipTalking=1\r\n"
        "PlaylistSongs=2000\r\n"
        "LibraryAllSongs=1\r\nLibraryArtists=1\r\nLibraryAlbums=1\r\nLibraryPlaylists=1\r\nLibraryPlaylistsFirst=0\r\n"
        "DownloadFolderName=Online\r\n"
        "\r\n"
        "[OnFoot]\r\n"
        "RadioPropRange=35\r\n"
        "; BoomboxModel: 0=Portable Speaker, 1=Portable Speaker 2, 2=Radio\r\n"
        "BoomboxModel=0\r\n"
        "PhoneApp=1\r\n"
        "; PhoneHeadphones: 0=Off, 1=Headphones, 2=Earbuds. HeadphonesColor: 0=Black, 1=White, 2=Red, 3=Green, 4=Yellow, 5=Purple\r\n"
        "PhoneHeadphones=1\r\n"
        "HeadphonesColor=0\r\n"
        "PersistentHeadphones=1\r\n";
    fwrite(kDefaultIni, 1, sizeof(kDefaultIni) - 1, f);
    fclose(f);
}

void loadStandaloneConfig(bool initial) {
    if (g_iniPath.empty()) return;
    if (GetFileAttributesW(g_iniPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (!initial) return;
        writeDefaultStandaloneIni(g_iniPath);
    }
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(g_iniPath.c_str(), GetFileExInfoStandard, &info)) return;
    if (!initial && info.ftLastWriteTime.dwLowDateTime == g_iniTime.dwLowDateTime &&
        info.ftLastWriteTime.dwHighDateTime == g_iniTime.dwHighDateTime)
        return;
    g_iniTime = info.ftLastWriteTime;

    // Read ViceWave.ini as UTF-8 (supports accented paths like Música without CP_ACP mojibake).
    std::map<std::string, std::string> iniMap;
    {
        FILE* f = nullptr;
        if (_wfopen_s(&f, g_iniPath.c_str(), L"rb") == 0 && f) {
            std::string raw;
            char buf[2048];
            size_t n = 0;
            while ((n = fread(buf, 1, sizeof buf, f)) > 0) raw.append(buf, n);
            fclose(f);
            if (raw.size() >= 3 && static_cast<unsigned char>(raw[0]) == 0xEF &&
                static_cast<unsigned char>(raw[1]) == 0xBB && static_cast<unsigned char>(raw[2]) == 0xBF)
                raw.erase(0, 3);
            std::string sec;
            auto toLow = [](std::string s) {
                for (char& c : s) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
                return s;
            };
            auto trimS = [](std::string s) {
                size_t a = 0; while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
                size_t b = s.size(); while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
                return s.substr(a, b - a);
            };
            size_t pos = 0;
            while (pos < raw.size()) {
                size_t nl = raw.find('\n', pos);
                if (nl == std::string::npos) nl = raw.size();
                std::string line = trimS(raw.substr(pos, nl - pos));
                pos = nl + 1;
                if (line.empty() || line[0] == ';' || line[0] == '#') continue;
                if (line.front() == '[' && line.back() == ']') { sec = toLow(trimS(line.substr(1, line.size() - 2))); continue; }
                const size_t eq = line.find('=');
                if (eq == std::string::npos || eq == 0) continue;
                iniMap[sec + "/" + toLow(trimS(line.substr(0, eq)))] = trimS(line.substr(eq + 1));
            }
        }
    }
    auto gs = [&](const char* sec, const char* key) -> std::string {
        std::string k = std::string(sec) + "/" + key;
        for (char& c : k) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        auto it = iniMap.find(k);
        return it != iniMap.end() ? it->second : std::string{};
    };
    auto gi = [&](const wchar_t* sec, const wchar_t* key, int def) {
        const std::string v = gs(utf8Of(sec).c_str(), utf8Of(key).c_str());
        if (v.empty()) return def;
        char* end = nullptr;
        const long n = strtol(v.c_str(), &end, 10);
        return (end && end != v.c_str()) ? static_cast<int>(n) : def;
    };
    auto gf = [&](const wchar_t* sec, const wchar_t* key, float def) {
        const std::string v = gs(utf8Of(sec).c_str(), utf8Of(key).c_str());
        if (v.empty()) return def;
        char* end = nullptr;
        const double d = strtod(v.c_str(), &end);
        return (end && end != v.c_str()) ? static_cast<float>(d) : def;
    };
    onOffline(nullptr, gi(L"ViceWave", L"OfflineMode", 0) != 0 ? 1 : 0);
    const int newMode = gi(L"ViceWave", L"PlayOn", 4);
    if (initial || newMode != g_mode) onMode(nullptr, newMode);
    const int newSource = gi(L"ViceWave", L"Player", 0);
    const std::wstring newRouteApp = wide(gs("ViceWave", "RouteApp").c_str());
    if (!newRouteApp.empty()) {
        if (initial || _wcsicmp(newRouteApp.c_str(), g_routeApp.c_str()) != 0) applyRouteApp(newRouteApp);
    } else if (initial || newSource != g_source || !g_routeApp.empty()) {
        onSource(nullptr, newSource);
    }
    onPauseExit(nullptr, gi(L"ViceWave", L"PauseOnExit", 1));
    onNativeAudio(nullptr, gi(L"ViceWave", L"GameMixer", 1));
    onAutoRoute(nullptr, gi(L"ViceWave", L"AutoRoute", 1));
    onQuietCapture(nullptr, gi(L"ViceWave", L"QuietCapture", 1));
    onReplaceWktt(nullptr, gi(L"ViceWave", L"ReplaceWKTT", 0));
    onRadioLevel(nullptr, gi(L"ViceWave", L"RadioVolume", 0));

    const double savedPreview = g_previewUntil;
    onCard(nullptr, gi(L"PlayerCard", L"ShowCard", 3));
    onStyle(nullptr, gi(L"PlayerCard", L"CardStyle", 1));
    onDynamicTheme(nullptr, gi(L"PlayerCard", L"AlbumArtAccent", 1));
    onShrink(nullptr, gi(L"PlayerCard", L"PillPosition", 7));
    g_previewUntil = savedPreview;
    g_cardX = std::clamp(gf(L"PlayerCard", L"CardX", 100.f), 0.f, 100.f);
    g_cardY = std::clamp(gf(L"PlayerCard", L"CardY", 0.f), 0.f, 100.f);
    g_size = std::clamp(gf(L"PlayerCard", L"CardSize", 100.f), 50.f, 200.f);
    onViz(nullptr, gi(L"PlayerCard", L"Visualizer", 0));

    onLyrics(nullptr, gi(L"Lyrics", L"SyncedLyrics", 0));
    onOnlineLyrics(nullptr, gi(L"Lyrics", L"FindLyricsOnline", 0));
    onLyricsLang(nullptr, gi(L"Lyrics", L"LyricsLanguage", 0));
    g_lyricsX = std::clamp(gf(L"Lyrics", L"LyricsX", 50.f), 10.f, 90.f);
    g_lyricsY = std::clamp(gf(L"Lyrics", L"LyricsY", 82.f), 10.f, 95.f);
    onLyricsSize(nullptr, gi(L"Lyrics", L"LyricsSize", 21));
    onLyricsFont(nullptr, gi(L"Lyrics", L"LyricsFont", 1));
    onLyricsAnimation(nullptr, gi(L"Lyrics", L"LyricsAnimation", 1));
    onLyricsFade(nullptr, gi(L"Lyrics", L"LyricsFade", 1));
    onLyricsColour(nullptr, gi(L"Lyrics", L"LyricsColor", 0));
    onLyricsBacking(nullptr, gi(L"Lyrics", L"LyricsBacking", 0));
    onLyricsNext(nullptr, gi(L"Lyrics", L"LyricsNextLine", 0));
    onPhoneFont(nullptr, gi(L"OnFoot", L"PhoneAppFont", 0));
    onPhoneColour(nullptr, gi(L"OnFoot", L"PhoneAppColor", 0));
    onPhoneTint(nullptr, gi(L"OnFoot", L"PhoneAppTint", 1));

    onControlPreset(nullptr, gi(L"RadioWheel", L"WheelControls", 0));
    onWheelPanel(nullptr, gi(L"RadioWheel", L"ControlsPanel", 0));
    onWheelTrack(nullptr, gi(L"RadioWheel", L"TrackAndArtist", 1));
    onSeekStrip(nullptr, gi(L"RadioWheel", L"SeekStrip", 1));
    g_seekStripY = std::clamp(gf(L"RadioWheel", L"SeekStripY", 34.f), 18.f, 50.f);
    onWheelSeek(nullptr, gi(L"RadioWheel", L"TriggerSeeking", 1));
    onSeekStep(nullptr, gi(L"RadioWheel", L"SeekStep", 10));

    onStickShortcuts(nullptr, gi(L"Shortcuts", L"StickShortcuts", 1));
    onKeyboard(nullptr, gi(L"Shortcuts", L"KeyboardShortcuts", 1));
    onVolumeStep(nullptr, gi(L"Shortcuts", L"VolumeStep", 5));
    onFocusPause(nullptr, gi(L"Shortcuts", L"PauseWhenUnfocused", 0));

    onMusicFolder(nullptr, gs("MusicLibrary", "MusicFolder").c_str());
    onShuffle(nullptr, gi(L"MusicLibrary", L"Shuffle", 1));
    onCrossfade(nullptr, gi(L"MusicLibrary", L"Crossfade", 3));
    onDynamicMood(nullptr, gi(L"MusicLibrary", L"DynamicMood", 1));
    onRemember(nullptr, gi(L"MusicLibrary", L"RememberPosition", 0));
    onClock(nullptr, gi(L"MusicLibrary", L"RadioClock", 1));
    onLevel(nullptr, gi(L"MusicLibrary", L"LevelTracks", 1));
    onLevelTarget(nullptr, std::clamp(gi(L"MusicLibrary", L"LoudnessTarget", -14), -24, -8));
    onRepeatCount(nullptr, std::clamp(gi(L"MusicLibrary", L"RepeatCount", 1), 0, 10));
    onLookUp(nullptr, gi(L"MusicLibrary", L"SongNamesAndCovers", 1));
    onSimilar(nullptr, gi(L"MusicLibrary", L"SimilarSongs", 1));
    onSkipTalk(nullptr, gi(L"MusicLibrary", L"SkipTalking", 1));
    onLibraryAllSongs(nullptr, gi(L"MusicLibrary", L"LibraryAllSongs", 1));
    onLibraryArtists(nullptr, gi(L"MusicLibrary", L"LibraryArtists", 1));
    onLibraryAlbums(nullptr, gi(L"MusicLibrary", L"LibraryAlbums", 1));
    onLibraryPlaylists(nullptr, gi(L"MusicLibrary", L"LibraryPlaylists", 1));
    onLibraryLayout(nullptr, gi(L"MusicLibrary", L"LibraryPlaylistsFirst", 0));
    {
        const auto name = gs("MusicLibrary", "DownloadFolderName");
        if (name.empty()) g_downloadFolderName = L"Online";
        else onDownloadFolderName(nullptr, name.c_str());
    }
    // Up to 2.0.1 the key was PlaylistLimit, 100 unless changed.
    const int oldLimit = gi(L"MusicLibrary", L"PlaylistLimit", 100);
    onPlaylistLimit(nullptr, gi(L"MusicLibrary", L"PlaylistSongs", oldLimit == 100 ? kPlaylistMost : oldLimit));
    onRange(nullptr, gi(L"OnFoot", L"RadioPropRange", 35));
    onBoomboxModel(nullptr, gi(L"OnFoot", L"BoomboxModel", 0));
    if (const int style = gi(L"OnFoot", L"PhoneHeadphones", 1), colour = gi(L"OnFoot", L"HeadphonesColor", 0);
        style != g_headphones || colour != g_headphonesColour) { onHeadphones(nullptr, style); onHeadphonesColour(nullptr, colour); }
    if (const bool keep = gi(L"OnFoot", L"PersistentHeadphones", 1) != 0; keep != g_headphonesKeep) onHeadphonesKeep(nullptr, keep ? 1 : 0);
    if (const bool app = gi(L"OnFoot", L"PhoneApp", 1) != 0; app != g_phoneApp) onPhoneApp(nullptr, app ? 1 : 0);

    const bool newEnabled = gi(L"ViceWave", L"Enabled", 1) != 0;
    if (initial || newEnabled != g_enabled) onEnabled(nullptr, newEnabled ? 1 : 0);
    if (initial) g_previewUntil = 0;
    else {
        logInfo("vicewave: standalone settings reloaded from ViceWave.ini");
        toast("ViceWave: settings reloaded");
    }
}

void saveStandaloneConfig() {
    if (g_iniPath.empty()) return;
    FILE* f = nullptr;
    const std::wstring staged = g_iniPath + L".new";
    if (_wfopen_s(&f, staged.c_str(), L"wb") != 0 || !f) return;
    const std::string musicUtf8 = utf8Of(g_libraryFolder);
    const std::string downloadFolderUtf8 = utf8Of(g_downloadFolderName);
    const std::string routeAppUtf8 = utf8Of(g_routeApp);
    fprintf(f,
        "; ViceWave " VICEWAVE_EDITION " (No Kerosene required)\r\n"
        "; Press Ctrl+F7 in-game for the live editor, or edit here (reloads within 2s).\r\n"
        "\r\n"
        "[ViceWave]\r\n"
        "Enabled=%d\r\n"
        "; PlayOn: 0=Radio OFF, 1=ON DEMAND, 2=Any Vehicle, 3=Button Only, 4=Vice Spotify\r\n"
        "PlayOn=%d\r\n"
        "; Player: 0=Any Music, 1=Spotify, 2=Spotifast, 3=Local Files, 4=TIDAL\r\n"
        "Player=%d\r\n"
        "PauseOnExit=%d\r\n"
        "; OfflineMode: 1 keeps ViceWave off the internet\r\n"
        "OfflineMode=%d\r\n"
        "GameMixer=%d\r\n"
        "AutoRoute=%d\r\n"
        "; QuietCapture: 1 turns the music app down where it plays (no second output needed), 0 moves it to a spare output\r\n"
        "QuietCapture=%d\r\n"
        "; ReplaceWKTT: 0=own place on the wheel (with VISE it takes WKTT's place either way), 1=always WKTT's place. After a restart\r\n"
        "ReplaceWKTT=%d\r\n"
        "; RouteApp: empty=Auto, or a specific process name like chrome.exe / Spotify.exe / vlc.exe\r\n"
        "RouteApp=%s\r\n"
        "; RadioVolume: 0=High, 1=Medium, 2=Low\r\n"
        "RadioVolume=%d\r\n"
        "\r\n"
        "[PlayerCard]\r\n"
        "; ShowCard: 0=Off, 1=On Track Change, 2=Always, 3=Always (Pill After 2s)\r\n"
        "ShowCard=%d\r\n"
        "; CardStyle: 0=Classic, 1=Animated\r\n"
        "CardStyle=%d\r\n"
        "AlbumArtAccent=%d\r\n"
        "PillPosition=%d\r\n"
        "CardX=%.1f\r\n"
        "CardY=%.1f\r\n"
        "CardSize=%.1f\r\n"
        "Visualizer=%d\r\n"
        "\r\n"
        "[Lyrics]\r\n"
        "SyncedLyrics=%d\r\n"
        "FindLyricsOnline=%d\r\n"
        "; LyricsLanguage: 0=Original, 1=English, 2=Spanish, 3=Any\r\n"
        "LyricsLanguage=%d\r\n"
        "LyricsX=%.1f\r\n"
        "LyricsY=%.1f\r\n"
        "LyricsSize=%d\r\n"
        "LyricsFont=%d\r\nLyricsAnimation=%d\r\nLyricsFade=%d\r\nLyricsColor=%d\r\nLyricsBacking=%d\r\nLyricsNextLine=%d\r\n"
        "\r\n"
        "[RadioWheel]\r\n"
        "WheelControls=%d\r\n"
        "ControlsPanel=%d\r\n"
        "TrackAndArtist=%d\r\n"
        "SeekStrip=%d\r\n"
        "SeekStripY=%.1f\r\n"
        "TriggerSeeking=%d\r\n"
        "SeekStep=%d\r\n"
        "\r\n"
        "[Shortcuts]\r\n"
        "StickShortcuts=%d\r\n"
        "KeyboardShortcuts=%d\r\n"
        "VolumeStep=%d\r\n"
        "PauseWhenUnfocused=%d\r\n"
        "\r\n"
        "[MusicLibrary]\r\n"
        "MusicFolder=%s\r\n"
        "Shuffle=%d\r\n"
        "Crossfade=%d\r\n"
        "DynamicMood=%d\r\n"
        "RememberPosition=%d\r\n"
        "RadioClock=%d\r\n"
        "LevelTracks=%d\r\n"
        "LoudnessTarget=%d\r\n"
        "RepeatCount=%d\r\n"
        "SongNamesAndCovers=%d\r\n"
        "PlaylistSongs=%d\r\nSimilarSongs=%d\r\nSkipTalking=%d\r\n"
        "LibraryAllSongs=%d\r\nLibraryArtists=%d\r\nLibraryAlbums=%d\r\nLibraryPlaylists=%d\r\nLibraryPlaylistsFirst=%d\r\n"
        "DownloadFolderName=%s\r\n"
        "\r\n"
        "[OnFoot]\r\n"
        "RadioPropRange=%d\r\n"
        "; BoomboxModel: 0=Portable Speaker, 1=Portable Speaker 2, 2=Radio\r\n"
        "BoomboxModel=%d\r\n"
        "PhoneApp=%d\r\n"
        "; PhoneHeadphones: 0=Off, 1=Headphones, 2=Earbuds. HeadphonesColor: 0=Black, 1=White, 2=Red, 3=Green, 4=Yellow, 5=Purple\r\n"
        "PhoneHeadphones=%d\r\n"
        "HeadphonesColor=%d\r\n"
        "PersistentHeadphones=%d\r\n"
        "PhoneAppFont=%d\r\nPhoneAppColor=%d\r\nPhoneAppTint=%d\r\n",
        g_enabled ? 1 : 0, g_mode, g_source, g_pauseExit ? 1 : 0, net::allowed() ? 0 : 1,
        g_nativeAudio ? 1 : 0, g_autoRoute ? 1 : 0, g_quietCapture ? 1 : 0, g_replaceWktt ? 1 : 0, routeAppUtf8.c_str(), g_level,
        g_card, g_style, g_dynamicTheme ? 1 : 0, g_shrink, g_cardX, g_cardY, g_size, g_viz ? 1 : 0,
        g_showLyrics ? 1 : 0, g_onlineLyrics ? 1 : 0, g_lyricsLang, g_lyricsX, g_lyricsY, g_lyricsSize,
        g_lyricsFont, g_lyricsAnimation, g_lyricsFade, g_lyricsColour, g_lyricsBacking, g_lyricsNext ? 1 : 0,
        g_controlPreset, g_wheelPanel ? 1 : 0, native_listening::showTrack.load() ? 1 : 0,
        g_seekStrip ? 1 : 0, g_seekStripY, g_wheelSeek ? 1 : 0, g_seekStep,
        g_stickShortcuts ? 1 : 0, g_keyboard ? 1 : 0, g_volumeStep, g_pauseUnfocused ? 1 : 0,
        musicUtf8.c_str(), g_librarySettings.shuffle ? 1 : 0, g_librarySettings.crossfade,
        g_librarySettings.dynamicMood ? 1 : 0, g_librarySettings.rememberPosition ? 1 : 0,
        g_librarySettings.radioClock ? 1 : 0, g_librarySettings.level ? 1 : 0,
        static_cast<int>(std::lround(g_librarySettings.levelTarget)), g_librarySettings.repeatCount,
        g_librarySettings.lookUp ? 1 : 0, g_playlistLimit, g_similar ? 1 : 0, g_skipTalk ? 1 : 0,
        g_libraryAllSongs ? 1 : 0, g_libraryArtists ? 1 : 0, g_libraryAlbums ? 1 : 0, g_libraryPlaylists ? 1 : 0, g_playlistsInLibrary ? 1 : 0,
        downloadFolderUtf8.c_str(),
        g_speakerRange, g_boomboxModel, g_phoneApp ? 1 : 0, g_headphones, g_headphonesColour, g_headphonesKeep ? 1 : 0,
        g_phoneFont, g_phoneColour, g_phoneTint ? 1 : 0);
    if (fclose(f) != 0 || !MoveFileExW(staged.c_str(), g_iniPath.c_str(), MOVEFILE_REPLACE_EXISTING)) return;
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (GetFileAttributesExW(g_iniPath.c_str(), GetFileExInfoStandard, &info))
        g_iniTime = info.ftLastWriteTime;
}

struct StandaloneEditor {
    bool open = false;
    bool usingPad = false;
    bool tabFocused = false;
    bool blockLinger = false;
    int tab = 0;
    int selected[4] = {0, 0, 0, 0};
    int pulseDir = 0;
    unsigned int pulseSeq = 0;
    bool dirtySave = false;
    double saveAt = 0;
    double savedUntil = 0;
    double pillPreviewUntil = 0;
    double seekPreviewUntil = 0;

    // Input edge & repeat state
    bool prevToggle = false, prevPadToggle = false;
    bool prevTabL = false, prevTabR = false, prevConfirm = false, prevClose = false;
    int holdUD = 0, holdLR = 0;
    double nextUD = 0, nextLR = 0;
    int lrTicks = 0;
} g_editor;

namespace {
bool standaloneEditorOpen() { return g_editor.open; }
bool standaloneEditorBlocking() { return g_editor.open || g_editor.blockLinger; }
bool standaloneEditorCardPreview() { return g_editor.open && g_editor.tab == 1; }
bool standaloneEditorPillPreview() { return g_editor.open && g_editor.tab == 1 && g_clock < g_editor.pillPreviewUntil; }
bool standaloneEditorSeekPreview() { return g_editor.open && g_editor.tab == 2 && g_clock < g_editor.seekPreviewUntil; }
}  // namespace

int editorTabCount(int tab) {
    switch (tab) {
        case 0: return 10;
        case 1: return 8;
        case 2: return 9;
        case 3: return 8;
        default: return 0;
    }
}

bool editorRowIsSlider(int tab, int row) {
    if (tab == 1) return row == 2 || row == 3 || row == 4;
    if (tab == 2) return row == 3 || row == 4 || row == 5 || row == 8;
    if (tab == 3) return row == 1 || row == 5;
    return false;
}

void editorMarkChanged(int dir) {
    g_editor.pulseDir = dir;
    ++g_editor.pulseSeq;
    g_editor.dirtySave = true;
    g_editor.saveAt = g_clock + 0.35;
}

void editorAdjust(int dir, bool fast) {
    const int tab = g_editor.tab;
    const int row = g_editor.selected[tab];
    const int stepInt = fast ? 2 : 1;
    const float stepFine = fast ? 1.5f : 0.5f;
    const float stepSeek = fast ? 1.0f : 0.5f;
    auto wrap = [](int v, int d, int n) { return (v + d + n) % n; };
    auto snapHalf = [](float v, float lo, float hi) {
        return std::clamp(std::round(v * 2.f) * 0.5f, lo, hi);
    };

    if (tab == 0) {
        switch (row) {
            case 0: onEnabled(nullptr, g_enabled ? 0 : 1); break;
            case 1: onMode(nullptr, wrap(g_mode, dir, 5)); break;
            case 2: cycleUnifiedSource(dir); break;
            case 3: onNativeAudio(nullptr, g_nativeAudio ? 0 : 1); break;
            case 4: onAutoRoute(nullptr, g_autoRoute ? 0 : 1); break;
            case 5: onQuietCapture(nullptr, g_quietCapture ? 0 : 1); break;
            case 6: onRadioLevel(nullptr, wrap(g_level, dir, 3)); break;
            case 7: onPauseExit(nullptr, g_pauseExit ? 0 : 1); break;
            case 8: onOffline(nullptr, net::allowed() ? 1 : 0); break;
            case 9: onReplaceWktt(nullptr, g_replaceWktt ? 0 : 1); break;
        }
    } else if (tab == 1) {
        switch (row) {
            case 0: onCard(nullptr, wrap(g_card, dir, 4)); g_editor.pillPreviewUntil = 0; preview(); break;
            case 1: onStyle(nullptr, g_style == 0 ? 1 : 0); g_editor.pillPreviewUntil = 0; break;
            case 2: g_cardX = snapHalf(g_cardX + dir * stepFine, 0.f, 100.f); g_editor.pillPreviewUntil = 0; preview(); break;
            case 3: g_cardY = snapHalf(g_cardY + dir * stepFine, 0.f, 100.f); g_editor.pillPreviewUntil = 0; preview(); break;
            case 4: g_size = snapHalf(g_size + dir * stepFine, 50.f, 200.f); g_editor.pillPreviewUntil = 0; preview(); break;
            case 5: onShrink(nullptr, wrap(g_shrink, dir, 9)); g_editor.pillPreviewUntil = g_clock + 2.2; break;
            case 6: onDynamicTheme(nullptr, g_dynamicTheme ? 0 : 1); g_editor.pillPreviewUntil = 0; break;
            case 7: onViz(nullptr, g_viz ? 0 : 1); g_editor.pillPreviewUntil = 0; preview(); break;
        }
    } else if (tab == 2) {
        switch (row) {
            case 0: onLyrics(nullptr, g_showLyrics ? 0 : 1); break;
            case 1: onOnlineLyrics(nullptr, g_onlineLyrics ? 0 : 1); break;
            case 2: onLyricsLang(nullptr, wrap(g_lyricsLang, dir, 4)); break;
            case 3: g_lyricsX = snapHalf(g_lyricsX + dir * stepFine, 10.f, 90.f); break;
            case 4: g_lyricsY = snapHalf(g_lyricsY + dir * stepFine, 10.f, 95.f); break;
            case 5: onLyricsSize(nullptr, std::clamp(g_lyricsSize + dir * stepInt, 12, 60)); break;
            case 6: onControlPreset(nullptr, wrap(g_controlPreset, dir, 5)); break;
            case 7: onSeekStrip(nullptr, g_seekStrip ? 0 : 1); break;
            case 8: g_seekStripY = snapHalf(g_seekStripY + dir * stepSeek, 18.f, 50.f); g_editor.seekPreviewUntil = g_clock + 2.5; break;
        }
    } else if (tab == 3) {
        switch (row) {
            case 0: onShuffle(nullptr, g_librarySettings.shuffle ? 0 : 1); break;
            case 1: onCrossfade(nullptr, std::clamp(g_librarySettings.crossfade + dir, 0, 8)); break;
            case 2: onDynamicMood(nullptr, g_librarySettings.dynamicMood ? 0 : 1); break;
            case 3: onClock(nullptr, g_librarySettings.radioClock ? 0 : 1); break;
            case 4: onLevel(nullptr, g_librarySettings.level ? 0 : 1); break;
            case 5: onLevelTarget(nullptr, std::clamp(static_cast<int>(std::lround(g_librarySettings.levelTarget)) + dir, -24, -8)); break;
            case 6: onStickShortcuts(nullptr, g_stickShortcuts ? 0 : 1); break;
            case 7: onKeyboard(nullptr, g_keyboard ? 0 : 1); break;
        }
    }
    editorMarkChanged(dir);
}

bool gameWindowFocused() {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

void standaloneEditorTick() {
    if (g_saveSoon) { g_saveSoon = false; g_editor.dirtySave = true; g_editor.saveAt = g_clock + 0.35; }
    if (g_editor.dirtySave && g_clock >= g_editor.saveAt) {
        g_editor.dirtySave = false;
        saveStandaloneConfig();
        g_editor.savedUntil = g_clock + 1.6;
    }

    const bool focused = gameWindowFocused();
    auto keyDown = [focused](int vk) { return focused && (keys::down(vk)) != 0; };

    Pad pad{};
    const bool hasPad = focused && g_getPad && g_getPad(&pad);
    constexpr unsigned short kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kLB = 0x0100, kRB = 0x0200;

    // Toggle: Ctrl+F7 (keyboard) or RB+D-Pad Down (controller; never clashes with Kerosene RB+Left,
    // ViceMenu RB+Right, Weapon Wheel LB, Radio Wheel D-Pad Left, or Phone D-Pad Up)
    const bool ctrlF7 = keyDown(VK_CONTROL) && keyDown(VK_F7);
    const bool padCombo = hasPad && (pad.buttons & kRB) && (pad.buttons & kDown);
    if ((ctrlF7 && !g_editor.prevToggle) || (padCombo && !g_editor.prevPadToggle)) {
        if (!g_editor.open && g_fxFailed) {
            toast("ViceWave: Live Editor unavailable (Direct2D failed); edit ViceWave.ini");
        } else {
            g_editor.open = !g_editor.open;
            g_editor.usingPad = padCombo && !ctrlF7;
            g_editor.tabFocused = false;
            g_editor.blockLinger = true;
            if (!g_editor.open) {
                if (g_editor.dirtySave) {
                    g_editor.dirtySave = false;
                    saveStandaloneConfig();
                }
            } else if (g_editor.tab == 1) {
                preview();
            }
        }
    }
    g_editor.prevToggle = ctrlF7;
    g_editor.prevPadToggle = padCombo;

    auto anyMenuControlHeld = [&]() {
        if (keyDown(VK_F7) || keyDown(VK_ESCAPE) || keyDown(VK_BACK) || keyDown(VK_RETURN) || keyDown(VK_SPACE) ||
            keyDown(VK_UP) || keyDown(VK_DOWN) || keyDown(VK_LEFT) || keyDown(VK_RIGHT) ||
            keyDown(VK_NUMPAD8) || keyDown(VK_NUMPAD2) || keyDown(VK_NUMPAD4) || keyDown(VK_NUMPAD6) ||
            keyDown(VK_NUMPAD5) || keyDown(VK_NUMPAD0) || keyDown('Q') || keyDown('E') || keyDown(VK_TAB))
            return true;
        if (hasPad && (pad.buttons & (kUp | kDown | kLeft | kRight | kA | kB | kRB)))
            return true;
        return false;
    };

    if (!g_editor.open) {
        if (g_editor.blockLinger) {
            if (anyMenuControlHeld()) {
                if (g_blockInput) g_blockInput(1u | 2u);  // VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV
                pad_guard::keep();
            } else {
                g_editor.blockLinger = false;
            }
        }
        return;
    }

    // Block game keyboard + pad nav every frame while open (just like Kerosene)
    if (g_blockInput) g_blockInput(1u | 2u);
    pad_guard::keep();

    // Close: Esc / Backspace / Numpad 0 / Pad B
    const bool closeKey = keyDown(VK_ESCAPE) || keyDown(VK_BACK) || keyDown(VK_NUMPAD0);
    const bool closePad = hasPad && (pad.buttons & kB);
    const bool closeNow = closeKey || closePad;
    if (closeNow && !g_editor.prevClose) {
        g_editor.open = false;
        g_editor.blockLinger = true;
        if (g_editor.dirtySave) {
            g_editor.dirtySave = false;
            saveStandaloneConfig();
        }
        g_editor.prevClose = true;
        return;
    }
    g_editor.prevClose = closeNow;

    // Tab switching: Q / E / Tab on keyboard (controller uses D-Pad Up onto Tab Bar + D-Pad L/R,
    // which are 100% blocked from the game by VH_BLOCK_PAD_NAV so LB/RB never trigger weapon wheel/handbrake)
    const bool tabL = keyDown('Q');
    const bool tabR = keyDown('E') || keyDown(VK_TAB);
    if (tabL && !g_editor.prevTabL) {
        g_editor.tab = (g_editor.tab + 3) % 4;
        g_editor.usingPad = false;
        if (g_editor.tab == 1) preview();
    } else if (tabR && !g_editor.prevTabR) {
        g_editor.tab = (g_editor.tab + 1) % 4;
        g_editor.usingPad = false;
        if (g_editor.tab == 1) preview();
    }
    g_editor.prevTabL = tabL;
    g_editor.prevTabR = tabR;

    // Up / Down navigation (D-Pad, Arrows, Numpad 8/2); ignored while RB is held for toggle combo
    const bool upK = keyDown(VK_UP) || keyDown(VK_NUMPAD8);
    const bool dnK = keyDown(VK_DOWN) || keyDown(VK_NUMPAD2);
    const bool upP = hasPad && (pad.buttons & kUp) && !(pad.buttons & kRB);
    const bool dnP = hasPad && (pad.buttons & kDown) && !(pad.buttons & kRB);
    const int ud = (upK || upP) ? -1 : (dnK || dnP) ? 1 : 0;
    auto stepVertical = [&](int dir) {
        const int n = editorTabCount(g_editor.tab);
        if (g_editor.tabFocused) {
            g_editor.tabFocused = false;
            g_editor.selected[g_editor.tab] = dir > 0 ? 0 : (n - 1);
        } else if (dir < 0 && g_editor.selected[g_editor.tab] == 0) {
            g_editor.tabFocused = true;
        } else if (dir > 0 && g_editor.selected[g_editor.tab] == n - 1) {
            g_editor.tabFocused = true;
        } else {
            g_editor.selected[g_editor.tab] = (g_editor.selected[g_editor.tab] + dir + n) % n;
        }
    };
    if (ud != 0) {
        g_editor.usingPad = (upP || dnP) && !(upK || dnK);
        if (ud != g_editor.holdUD) {
            g_editor.holdUD = ud;
            stepVertical(ud);
            g_editor.nextUD = g_clock + 0.30;
        } else if (g_clock >= g_editor.nextUD) {
            stepVertical(ud);
            g_editor.nextUD = g_clock + 0.095;
        }
    } else {
        g_editor.holdUD = 0;
    }

    // Left / Right adjust (D-Pad, Arrows, Numpad 4/6) — switches tabs when Tab Bar is focused, else adjusts row
    const bool ltK = keyDown(VK_LEFT) || keyDown(VK_NUMPAD4);
    const bool rtK = keyDown(VK_RIGHT) || keyDown(VK_NUMPAD6);
    const bool ltP = hasPad && (pad.buttons & kLeft) && !(pad.buttons & kRB);
    const bool rtP = hasPad && (pad.buttons & kRight) && !(pad.buttons & kRB);
    const int lr = (ltK || ltP) ? -1 : (rtK || rtP) ? 1 : 0;
    if (lr != 0) {
        g_editor.usingPad = (ltP || rtP) && !(ltK || rtK);
        if (g_editor.tabFocused) {
            if (lr != g_editor.holdLR) {
                g_editor.holdLR = lr;
                g_editor.tab = (g_editor.tab + lr + 4) % 4;
                if (g_editor.tab == 1) preview();
                g_editor.nextLR = g_clock + 0.28;
            } else if (g_clock >= g_editor.nextLR) {
                g_editor.tab = (g_editor.tab + lr + 4) % 4;
                if (g_editor.tab == 1) preview();
                g_editor.nextLR = g_clock + 0.16;
            }
        } else {
            const bool isSlider = editorRowIsSlider(g_editor.tab, g_editor.selected[g_editor.tab]);
            if (lr != g_editor.holdLR) {
                g_editor.holdLR = lr;
                g_editor.lrTicks = 0;
                editorAdjust(lr, false);
                g_editor.nextLR = g_clock + (isSlider ? 0.24 : 0.32);
            } else if (g_clock >= g_editor.nextLR) {
                ++g_editor.lrTicks;
                editorAdjust(lr, isSlider && g_editor.lrTicks > 8);
                g_editor.nextLR = g_clock + (isSlider ? 0.045 : 0.15);
            }
        }
    } else {
        g_editor.holdLR = 0;
        g_editor.lrTicks = 0;
    }

    // Enter / Space / Numpad 5 / Pad A to toggle or step forward (or enter Row 0 from Tab Bar)
    const bool cfK = keyDown(VK_RETURN) || keyDown(VK_SPACE) || keyDown(VK_NUMPAD5);
    const bool cfP = hasPad && (pad.buttons & kA);
    const bool cf = cfK || cfP;
    if (cf && !g_editor.prevConfirm) {
        g_editor.usingPad = cfP && !cfK;
        if (g_editor.tabFocused) {
            g_editor.tabFocused = false;
            g_editor.selected[g_editor.tab] = 0;
        } else {
            editorAdjust(1, false);
        }
    }
    g_editor.prevConfirm = cf;
}

namespace {
vicefx::EditorState standaloneEditorState() {
    vicefx::EditorState s;
    s.open = g_editor.open;
    if (!s.open) return s;
    s.tab = g_editor.tab;
    s.selected = g_editor.tabFocused ? -1 : g_editor.selected[g_editor.tab];
    s.pulseDir = g_editor.pulseDir;
    s.pulseSeq = g_editor.pulseSeq;
    s.tabs = {L"Player", L"Card", L"Lyrics", L"Library"};
    if (g_clock < g_editor.savedUntil) {
        s.subtitle = L"Saved";
    } else {
        const std::string tag = update_check::availableTag();
        s.subtitle = tag.empty() ? L"Live Editor" : (L"Update " + wide(tag.c_str()) + L" available");
    }
    s.hint = g_editor.usingPad
        ? L"D-Pad Nav  \u00b7  Up=Tabs  \u00b7  A Toggle  \u00b7  B Close"
        : L"Ctrl+F7 Close  \u00b7  Q/E Tab  \u00b7  Arrows Adjust";

    auto addToggle = [&](const wchar_t* label, bool on) {
        vicefx::EditorItem it;
        it.label = label;
        it.kind = vicefx::EditorKind::Toggle;
        it.on = on;
        it.value = on ? L"On" : L"Off";
        s.items.push_back(std::move(it));
    };
    auto addChoice = [&](const wchar_t* label, const std::wstring& val) {
        vicefx::EditorItem it;
        it.label = label;
        it.kind = vicefx::EditorKind::Choice;
        it.value = val;
        s.items.push_back(std::move(it));
    };
    auto addSliderInt = [&](const wchar_t* label, int val, int lo, int hi, const wchar_t* unitStr) {
        vicefx::EditorItem it;
        it.label = label;
        it.kind = vicefx::EditorKind::Slider;
        it.fraction = hi > lo ? float(val - lo) / float(hi - lo) : 0.f;
        wchar_t buf[32]{};
        swprintf_s(buf, L"%d%s", val, unitStr);
        it.value = buf;
        s.items.push_back(std::move(it));
    };
    auto addSliderPct = [&](const wchar_t* label, float val, float lo, float hi) {
        vicefx::EditorItem it;
        it.label = label;
        it.kind = vicefx::EditorKind::Slider;
        it.fraction = hi > lo ? (val - lo) / (hi - lo) : 0.f;
        wchar_t buf[32]{};
        swprintf_s(buf, L"%.1f%%", val);
        it.value = buf;
        s.items.push_back(std::move(it));
    };

    static const wchar_t* kPlayOnW[5] = {L"Radio OFF", L"ON DEMAND", L"Any Vehicle", L"Button Only", L"Vice Spotify"};
    static const wchar_t* kSourceW[5] = {L"Any Music", L"Spotify", L"Spotifast", L"Local Files", L"TIDAL"};
    static const wchar_t* kRadioLvlW[3] = {L"High", L"Medium", L"Low"};
    static const wchar_t* kCardModeW[4] = {L"Off", L"On Change", L"Always", L"Pill 2s"};
    static const wchar_t* kCardStyleW[2] = {L"Classic", L"Animated"};
    static const wchar_t* kPillW[9] = {L"Top Left", L"Top Centre", L"Top Right",
        L"Mid Left", L"Mid Centre", L"Mid Right", L"Bot Left", L"Bot Centre", L"Bot Right"};
    static const wchar_t* kPresetW[5] = {L"Both", L"Automatic", L"Xbox", L"PlayStation", L"Keyboard"};

    if (s.tab == 0) {
        addToggle(L"Enabled", g_enabled);
        addChoice(L"Play On", kPlayOnW[std::clamp(g_mode, 0, 4)]);
        addChoice(L"Audio Source", unifiedSourceLabelW());
        addToggle(L"Game Mixer", g_nativeAudio);
        addToggle(L"Auto-Route", g_autoRoute);
        addToggle(L"Quiet Capture", g_quietCapture);
        addChoice(L"Radio Volume", kRadioLvlW[std::clamp(g_level, 0, 2)]);
        addToggle(L"Pause On Exit", g_pauseExit);
        addToggle(L"Offline Mode", !net::allowed());
        addToggle(L"Replace WKTT", g_replaceWktt);
    } else if (s.tab == 1) {
        addChoice(L"Show Card", kCardModeW[std::clamp(g_card, 0, 3)]);
        addChoice(L"Card Style", kCardStyleW[g_style == 0 ? 0 : 1]);
        addSliderPct(L"Card X", g_cardX, 0.f, 100.f);
        addSliderPct(L"Card Y", g_cardY, 0.f, 100.f);
        addSliderPct(L"Card Size", g_size, 50.f, 200.f);
        addChoice(L"Pill Corner", kPillW[std::clamp(g_shrink, 0, 8)]);
        addToggle(L"Album Accent", g_dynamicTheme);
        addToggle(L"Visualizer", g_viz);
    } else if (s.tab == 2) {
        static const wchar_t* kLangW[4] = {L"Original", L"English", L"Espa\u00f1ol", L"Any"};
        addToggle(L"Synced Lyrics", g_showLyrics);
        addToggle(L"Online Lyrics", g_onlineLyrics);
        addChoice(L"Lyrics Lang", kLangW[std::clamp(g_lyricsLang, 0, 3)]);
        addSliderPct(L"Lyrics X", g_lyricsX, 10.f, 90.f);
        addSliderPct(L"Lyrics Y", g_lyricsY, 10.f, 95.f);
        addSliderInt(L"Lyrics Size", g_lyricsSize, 12, 60, L"px");
        addChoice(L"Wheel Prompts", kPresetW[std::clamp(g_controlPreset, 0, 4)]);
        addToggle(L"Seek Strip", g_seekStrip);
        addSliderPct(L"Seek Strip Y", g_seekStripY, 18.f, 50.f);
    } else {
        addToggle(L"Shuffle", g_librarySettings.shuffle);
        addSliderInt(L"Crossfade", g_librarySettings.crossfade, 0, 8, L"s");
        addToggle(L"Dynamic Mood", g_librarySettings.dynamicMood);
        addToggle(L"Radio Clock", g_librarySettings.radioClock);
        addToggle(L"Level Tracks", g_librarySettings.level);
        addSliderInt(L"Loudness", static_cast<int>(std::lround(g_librarySettings.levelTarget)), -24, -8, L" dB");
        addToggle(L"Stick Shortcuts", g_stickShortcuts);
        addToggle(L"Keyboard Keys", g_keyboard);
    }
    return s;
}
}  // namespace

// ViceHook calls this before it unloads its plugins (its reload key), on the script thread.
void standaloneShutdown() {
    if (g_standaloneCleaned.exchange(true)) return;
    if (g_editor.dirtySave || g_saveSoon) saveStandaloneConfig();
    g_editor.dirtySave = g_saveSoon = false;
    g_standaloneStop = true;
    shutDown();
    if (g_onlyCopy) { CloseHandle(g_onlyCopy); g_onlyCopy = nullptr; }   // the copy loaded next may start
}

// One ViceWave to a game. A second copy of this file in the same process would press play and pause against the first.
bool onlyCopy() {
    wchar_t name[64];
    swprintf_s(name, L"Local\\ViceWaveStandalone-%lu", GetCurrentProcessId());
    g_onlyCopy = CreateMutexW(nullptr, FALSE, name);
    if (g_onlyCopy && GetLastError() != ERROR_ALREADY_EXISTS) return true;
    if (g_onlyCopy) CloseHandle(g_onlyCopy);
    g_onlyCopy = nullptr;
    return false;
}

// The Kerosene edition goes first when both are installed (VODKA can load one from mods and one from plugins).
bool keroseneRuns() {
    wchar_t name[64];
    swprintf_s(name, L"Local\\ViceWaveKerosene-%lu", GetCurrentProcessId());
    const HANDLE other = OpenMutexW(SYNCHRONIZE, FALSE, name);
    if (other) CloseHandle(other);
    return other != nullptr;
}

void standaloneMain() {
    if (keroseneRuns()) { logInfo("vicewave: the Kerosene edition is running; this one stays off"); return; }
    g_debugLog = readDebugSwitch();
    loadStationName();
    resetRide();
    g_timer = 0;
    g_prevButtons = 0;
    g_rbHeld = false;
    g_volItem = 0;
    g_volShown = -1;
    if (HMODULE vh = GetModuleHandleW(L"ViceHook.dll")) {
        g_getPad = (GetPadFn)GetProcAddress(vh, "getPadState");
        g_blockInput = (BlockGameInputFn)GetProcAddress(vh, "blockGameInput");
    }
    if (!g_getPad) logInfo("vicewave: this ViceHook has no getPadState, pad buttons are off");
    if (!g_blockInput) logInfo("vicewave: this ViceHook has no blockGameInput, menu input blocking is off");

    const auto folder = online_import::addonFolder();
    if (!folder.empty()) {
        g_libraryData = folder + L"ViceWaveData";
        CreateDirectoryW(g_libraryData.c_str(), nullptr);
        g_iniPath = folder + L"ViceWave.ini";
    }
    media::start();
    spatial::setExitPauseCallback([]() {
        if (g_enabled && g_wanted && !localSource()) media::pauseIfPlayingSync();
    });
    spatial::start();
    loadStandaloneConfig(true);                          // opens the internet gate, unless Offline Mode is on
    logInfo("vicewave: " VICEWAVE_EDITION " edition " VICEWAVE_VERSION " ready (Ctrl+F7 or RB+Down live editor)");
    toast("ViceWave ready (Ctrl+F7 / RB+Down)");

    LARGE_INTEGER freq{}, last{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&last);
    g_iniCheckAt = 0;
    while (!g_standaloneStop.load(std::memory_order_relaxed)) {
        scriptWait(0);
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        double dt = freq.QuadPart ? double(now.QuadPart - last.QuadPart) / double(freq.QuadPart) : (1.0 / 60.0);
        last = now;
        if (dt < 0.0) dt = 0.0;
        if (dt > 0.1) dt = 0.1;
        Pad pad{};
        pad_guard::tick(GetTickCount64(), g_getPad && g_getPad(&pad), logInfo);
        standaloneEditorTick();
        onTick(nullptr, dt);
        if (g_boomboxAsked) { g_boomboxAsked = false; placeBoombox(nullptr); }
        if (g_headphonesAsked) { g_headphonesAsked = false; changeHeadphones(nullptr); }
        if (!g_editor.open && g_clock - g_iniCheckAt > 2.0) {
            g_iniCheckAt = g_clock;
            if (keroseneRuns()) {
                logInfo("vicewave: the Kerosene edition is running; this one stops");
                standaloneShutdown();
                return;
            }
            loadStandaloneConfig(false);
        }
    }
}
#endif

#ifdef VICEWAVE_STANDALONE
BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(mod);
        g_standaloneModule = mod;
        if (!onlyCopy()) { logLine("vicewave: loaded a second time; this copy stays off"); return TRUE; }
        station_icon::start();
        scriptRegister(mod, standaloneMain);
        using Handler = void (*)(HMODULE, void (*)());
        if (const auto before = reinterpret_cast<Handler>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "unloadHandlerRegister"))))
            before(mod, standaloneShutdown);
    } else if (reason == DLL_PROCESS_DETACH) {
        if (reserved != nullptr) {
            // Process terminating: do not join threads, acquire mutexes, or call COM/WinRT under Loader Lock.
            if (g_onlyCopy && g_editor.dirtySave) {
                g_editor.dirtySave = false;
                saveStandaloneConfig();
            }
        } else if (g_onlyCopy) {
            g_standaloneStop = true;
            scriptUnregister(mod);
        }
    }
    return TRUE;
}
#else
#ifndef KEROSENE_ADDON_MANIFEST
typedef struct KeroseneAddonManifestV1 {
    uint32_t magic;
    uint32_t size;
    uint32_t abi_major, abi_minor;
    char id[64 + 1];
    char name[96 + 1];
    char version[32 + 1];
} KeroseneAddonManifestV1;
#define KEROSENE_MANIFEST_MAGIC 0x314D414Bu
#define KEROSENE_ADDON_MANIFEST(id, name, version, abi_minor_) \
    extern "C" KEROSENE_EXPORT const KeroseneAddonManifestV1 kerosene_addon_manifest = { \
        KEROSENE_MANIFEST_MAGIC, sizeof(KeroseneAddonManifestV1), KEROSENE_ADDON_ABI_MAJOR, (abi_minor_), id, name, version}
#endif
#ifndef KEROSENE_ADDON_REQUIRES
enum { KEROSENE_MAX_REQUIRE = 128 };
#define KEROSENE_ADDON_REQUIRES(...) \
    extern "C" KEROSENE_EXPORT const char kerosene_addon_requires[][KEROSENE_MAX_REQUIRE] = {__VA_ARGS__, ""}
#endif

KEROSENE_ADDON_MANIFEST("local.pranav.spotify-radio", "ViceWave", VICEWAVE_VERSION, 1);
KEROSENE_ADDON_REQUIRES("kerosene >= 0.14.5");

extern "C" {
// A plugin reload leaves the copy before this one in memory (the game may still be calling into it), and Kerosene would
// find that one first. So each copy signs in when it's loaded, and an older one turns Kerosene down.
struct NewestCopy {
    static constexpr const wchar_t* kName = L"VICEWAVE_NEWEST_COPY";
    NewestCopy() {
        wchar_t text[32];
        swprintf_s(text, L"%llx", static_cast<unsigned long long>(base()));
        SetEnvironmentVariableW(kName, text);
        station_icon::start();
    }
    static uintptr_t base() {
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(kName), &self);
        return reinterpret_cast<uintptr_t>(self);
    }
    bool newest() const {
        wchar_t text[32]{};
        if (!GetEnvironmentVariableW(kName, text, 32)) return true;
        const auto signedIn = static_cast<uintptr_t>(_wcstoui64(text, nullptr, 16));
        HMODULE there = nullptr;   // it may have been unloaded since
        return signedIn == base() || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(signedIn), &there) ||
            reinterpret_cast<uintptr_t>(there) != signedIn;
    }
} g_thisCopy;

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    if (!g_thisCopy.newest()) return KEROSENE_ERROR;
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 1;
    snprintf(out->id, sizeof out->id, "local.pranav.spotify-radio");
    snprintf(out->name, sizeof out->name, "ViceWave");
    snprintf(out->version, sizeof out->version, VICEWAVE_VERSION);
    return KEROSENE_OK;
}

HANDLE g_runs = nullptr;

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (!KEROSENE_API_HAS(api, item_set_saved) ||
        !KEROSENE_API_HAS(api, subscribe) || !KEROSENE_API_HAS(api, add_text_input))
        return KEROSENE_UNSUPPORTED_ABI;
    g_api = api;
    {   // the other editions stay off while this one runs
        wchar_t name[64];
        swprintf_s(name, L"Local\\ViceWaveKerosene-%lu", GetCurrentProcessId());
        if (!g_runs) g_runs = CreateMutexW(nullptr, FALSE, name);
    }
    g_debugLog = readDebugSwitch();
    loadStationName();
    void* c = api->context;
    resetRide();
    g_timer = 0;
    g_prevButtons = 0;
    g_rbHeld = false;
    g_volItem = 0;
    g_volShown = -1;
    if (HMODULE vh = GetModuleHandleW(L"ViceHook.dll")) {
        g_getPad = (GetPadFn)GetProcAddress(vh, "getPadState");
        g_blockInput = (BlockGameInputFn)GetProcAddress(vh, "blockGameInput");
    }
    if (!g_getPad) logInfo("vicewave: this ViceHook has no getPadState, pad buttons are off");
    if (!g_blockInput) logInfo("vicewave: this ViceHook has no blockGameInput, menu input blocking is off");

    char data[4096]{};
    if (api->get_data_dir && api->get_data_dir(c, data, sizeof data) == KEROSENE_OK) g_libraryData = wide(data);
    media::start();
    spatial::setExitPauseCallback([]() {
        if (g_enabled && g_wanted && !localSource()) media::pauseIfPlayingSync();
    });
    spatial::start();
    api->register_tick(c, onTick, nullptr);
    api->subscribe(c, KEROSENE_EVENT_EFFECTS_OFF, onEffectsOff, nullptr);

    // The menu: the things you use every drive on the first page, everything else on its own page.
    // Settings are saved as "<page>/<label>", so the ones that moved off the first page carry over once from
    // their old "ViceWave/<label>" keys (see carryOver).
    loadSavedValues();
    // Kerosene hands saved values over on the first tick; this one is read now, so nothing goes online before it.
    if (const auto offline = g_savedValues.find("ViceWave/Offline Mode"); offline == g_savedValues.end() || offline->second != "1") onOffline(nullptr, 0);
    else logInfo("vicewave: Offline Mode on, nothing goes online");
    const KeroMenu page = api->menu_create(c, "ViceWave");
    const KeroMenu cardPage = api->menu_create(c, "Player Card");
    const KeroMenu lyricsPage = api->menu_create(c, "Lyrics");
    const KeroMenu wheelPage = api->menu_create(c, "Radio Wheel");
    const KeroMenu keysPage = api->menu_create(c, "Shortcuts");
    const KeroMenu libraryPage = api->menu_create(c, "Music Library");
    const KeroMenu importPage = api->menu_create(c, "Import Music");
    const KeroMenu footPage = api->menu_create(c, "On Foot");
    const KeroMenu labPage = api->menu_create(c, "Experimental");
    auto keep = [&](KeroItem item) { api->item_set_saved(c, item, 1); return item; };
    auto exp = [&](KeroItem item) { if (KEROSENE_API_HAS(api, item_set_badge)) api->item_set_badge(c, item, KEROSENE_BADGE_EXP); return item; };

    // ---- first page ----
    api->add_header(c, page, "Now Playing");
    api->add_info(c, page, "Playing", "What is being controlled, and its state.", txtStatus, nullptr);
    api->add_info(c, page, "Title", "The current track or video.", txtTrack, nullptr);
    api->add_action(c, page, "Play / Pause", "Play or pause.", onToggle, nullptr);
    api->add_action(c, page, "Next", "Next track or video.", onNext, nullptr);
    api->add_action(c, page, "Previous", "Previous track or video.", onPrev, nullptr);

    api->add_header(c, page, "Car Radio");
    keep(api->add_toggle(c, page, "Enabled", "Plays and pauses your PC's media by the rules below. Off by default: nothing is touched until you switch this on.", 0, onEnabled, nullptr));
    keep(api->add_list(c, page, "Play On", "Vice Spotify (the default): tune the radio to Vice Spotify, ViceWave's own station. Radio OFF: plays when you switch the car radio off. ON DEMAND: the same with the radio's ON DEMAND tab. Any Vehicle: in every car. Button Only: only when you press Play.", kModes, 5, 4, onMode, nullptr));
    g_sourceItem = keep(api->add_list(c, page, "Player", "Any Music (default) follows whatever plays on Windows: Spotify, Spotifast, YouTube in a browser, VLC. Local Files plays your own Music Folder.", kSources, kSourceCount, 0, onSource, nullptr));
    bind(onPauseExit, keep(api->add_toggle(c, page, "Pause On Exit", "Pause when you tune away, walk out of range, or get out of a car with its engine off. A car left running keeps playing outside. On by default.", 1, onPauseExit, nullptr)));
    const KeroItem mixerItem = keep(api->add_toggle(c, page, "Game Mixer", "Plays your music through the car radio's own sound instead of Windows speakers, so distance and the cabin treat it like any station. Falls back cleanly if the packet index is missing. Takes effect after a restart.", 1, onNativeAudio, nullptr));
    carryOver(mixerItem, "ViceWave", "Game Mixer", onNativeAudio, kToggle, "Game Mixer", "Experimental");
    carryOver(mixerItem, "ViceWave", "Game Mixer", onNativeAudio, kToggle, "Game Mixer (Experimental)", "ViceWave");
    keep(api->add_toggle(c, page, "Auto-Route App Audio", "Keeps your music app out of your speakers while ViceWave plays it in the game, and puts it back afterwards. Nothing to set up in Windows.", 1, onAutoRoute, nullptr));
    keep(api->add_toggle(c, page, "Quiet Capture", "On: the music app stays where it is, turned down so far that you can't hear it, and ViceWave turns it up again in the game. Off: it is moved to a spare Windows output, which your PC has to have. Needs Auto-Route App Audio.", 1, onQuietCapture, nullptr));
    keep(api->add_toggle(c, page, "Replace WKTT", "Off: Vice Spotify gets its own place on the radio wheel. If you use VISE, it takes WKTT's place either way. On: it always takes WKTT's place. Takes effect after a restart.", 0, onReplaceWktt, nullptr));
    api->add_info(c, page, "Route App", "Currently targeted Windows audio program (Auto follows Player above, or pick a specific open app below).", txtRouteApp, nullptr);
    api->add_action(c, page, "Choose Open Audio App", "Cycle through every currently open Windows audio program (Chrome, Spotify, VLC, Discord, etc.) to route specifically through the car radio.", onCycleRouteApp, nullptr);
    api->add_action(c, page, "Reset Route App (Auto)", "Return to automatic audio app detection.", onResetRouteApp, nullptr);
    g_levelItem = keep(api->add_list(c, page, "Radio Volume", "How loud ViceWave plays from the car radio, Clef headphones or a car left running. Y (Triangle) in the radio wheel steps through the same three.", kRadioLevels, 3, 0, onRadioLevel, nullptr));
    g_volItem = api->add_int(c, page, "Volume", "The music app's own volume (or Local Files'), separate from Radio Volume.", 100, 0, 100, 5, "%d%%", onVolume, nullptr);

    api->add_header(c, page, "Settings");
    bind(onOffline, keep(api->add_toggle(c, page, "Offline Mode", "Keeps ViceWave off the internet: no update check, online lyrics, song names and covers, downloads or server sync. What's already saved on your PC still works.", 0, onOffline, nullptr)));
    api->add_link(c, page, "Player Card", "Card style, position, size and when it shows.", cardPage);
    api->add_link(c, page, "Lyrics", "Synced lyrics and where they sit.", lyricsPage);
    api->add_link(c, page, "Radio Wheel", "Controls, seek strip and seeking inside the radio wheel.", wheelPage);
    api->add_link(c, page, "Shortcuts", "Stick and keyboard shortcuts outside the wheel.", keysPage);
    api->add_link(c, page, "Music Library", "Local Files: folder, shuffle, leveling, repeat.", libraryPage);
    api->add_link(c, page, "Import Music", "Download tracks from YouTube into your Music Folder.", importPage);
    api->add_link(c, page, "On Foot", "Clef headphones and the Radio prop.", footPage);
    api->add_link(c, page, "Experimental", "Untested features. They may not work, or may change.", labPage);

    // ---- Player Card ----
    carryOver(bind(onCard, keep(api->add_list(c, cardPage, "Show Card", "Off, for 5 seconds when the track changes, always as the full card, or always with the full card shrinking to a pill 2 seconds after a change (it opens again for a change, a pause or the volume).", kCards, 4, 1, onCard, nullptr))), "Player Card", "Show Card", onCard, kList);
    carryOver(bind(onStyle, keep(api->add_list(c, cardPage, "Card Style", "Animated: the card shrinks into a pill and slides, fades and morphs smoothly. Classic: the original card.", kStyles, 2, 1, onStyle, nullptr))), "Player Card", "Card Style", onStyle, kList);
    bind(onDynamicTheme, keep(api->add_toggle(c, cardPage, "Album Art Accent", "Tints the animated card glow, progress bar, visualizer and radio wheel seek bar to match the current song's cover art.", 1, onDynamicTheme, nullptr)));
    carryOver(bind(onShrink, keep(api->add_list(c, cardPage, "Pill Position", "Animated card only: where the pill sits on the big card when it shrinks.", kPills, 9, 7, onShrink, nullptr))), "Player Card", "Pill Position", onShrink, kList);
    carryOver(bind(onCardX, keep(api->add_int(c, cardPage, "Card X", "Horizontal position. 0% is left, 100% is right. Previews while you adjust.", 100, 0, 100, 1, "%d%%", onCardX, nullptr))), "Player Card", "Card X", onCardX, kInt);
    carryOver(bind(onCardY, keep(api->add_int(c, cardPage, "Card Y", "Vertical position. 0% is top, 100% is bottom. Previews while you adjust.", 0, 0, 100, 1, "%d%%", onCardY, nullptr))), "Player Card", "Card Y", onCardY, kInt);
    carryOver(bind(onSize, keep(api->add_int(c, cardPage, "Card Size", "Scales the player card.", 100, 50, 200, 5, "%d%%", onSize, nullptr))), "Player Card", "Card Size", onSize, kInt);
    api->add_action(c, cardPage, "Preview Card", "Shows the card for a few seconds to check where it sits.", onPreview, nullptr);

    // ---- Lyrics ----
    carryOver(bind(onLyrics, keep(api->add_toggle(c, lyricsPage, "Synced Lyrics", "Show timed lyrics from a matching .lrc file or the online lookup.", 0, onLyrics, nullptr))), "Lyrics", "Synced Lyrics", onLyrics, kToggle);
    carryOver(bind(onOnlineLyrics, keep(api->add_toggle(c, lyricsPage, "Find Lyrics Online", "Look up lyrics on LRCLIB (sends the track's title, artist and length) when a song has no .lrc file. With Sing Along picked, Karalyr is asked first.", 0, onOnlineLyrics, nullptr))), "Lyrics", "Find Lyrics Online", onOnlineLyrics, kToggle);
    bind(onLyricsLang, keep(api->add_list(c, lyricsPage, "Lyrics Language", "Prefer Original (matches title and skips fan translations), English, Spanish, or Any.", kLyricsLangs, 4, 0, onLyricsLang, nullptr)));
    carryOver(bind(onLyricsX, keep(api->add_int(c, lyricsPage, "Lyrics X", "Lyrics position from the left edge.", 50, 10, 90, 1, "%d%%", onLyricsX, nullptr))), "Lyrics", "Lyrics X", onLyricsX, kInt);
    carryOver(bind(onLyricsY, keep(api->add_int(c, lyricsPage, "Lyrics Y", "Lyrics position from the top edge.", 82, 10, 95, 1, "%d%%", onLyricsY, nullptr))), "Lyrics", "Lyrics Y", onLyricsY, kInt);
    carryOver(bind(onLyricsSize, keep(api->add_int(c, lyricsPage, "Lyrics Size", "Lyrics text size.", 21, 12, 60, 1, "%d", onLyricsSize, nullptr))), "Lyrics", "Lyrics Size", onLyricsSize, kInt);

    const auto names = [&](KeroMenu menu, const char* label, const char* about, const auto& list, int first, KeroIntFn fn) {
        bind(fn, exp(keep(api->add_list(c, menu, label, about, list, static_cast<int32_t>(std::size(list)), first, fn, nullptr))));
    };
    names(lyricsPage, "Lyrics Font", "Game uses the game's own font, which can only fade in. The others are fonts Windows comes with.", lyrics_fx::kFonts, 1, onLyricsFont);
    names(lyricsPage, "Lyrics Animation", "How a new line comes in. Sing Along lights up each word as it is sung, for songs that have word-timed lyrics (few do yet); others fade in. Move Up with Next Line on scrolls like a music app: the next line slides up and grows into place.", lyrics_fx::kAnimations, lyrics_fx::Fade, onLyricsAnimation);
    names(lyricsPage, "Lyrics Fade", "How long the fade or animation takes.", lyrics_fx::kFades, 1, onLyricsFade);
    names(lyricsPage, "Lyrics Color", "The color of the words. Cover Color takes it from the song's cover.", lyrics_fx::kColours, 0, onLyricsColour);
    names(lyricsPage, "Behind the Lyrics", "What keeps the words readable over the game.", lyrics_fx::kBackings, 0, onLyricsBacking);
    bind(onLyricsNext, exp(keep(api->add_toggle(c, lyricsPage, "Next Line", "Shows the coming line, smaller, under the one being sung.", 0, onLyricsNext, nullptr))));
    api->add_action(c, lyricsPage, "Preview Lyrics", "Shows a made-up line for a few seconds when no real one is on the screen.", onLyricsPreview, nullptr);

    // ---- Radio Wheel ----
    carryOver(keep(api->add_list(c, wheelPage, "Wheel Controls", "Which button prompts the wheel shows: keyboard, a controller layout, or automatic.", kControlPresets, 5, 0, onControlPreset, nullptr)), "Radio Wheel", "Wheel Controls", onControlPreset, kList);
    carryOver(keep(api->add_toggle(c, wheelPage, "Controls Panel", "Show the buttons you can use while Vice Spotify is selected in the wheel.", 0, onWheelPanel, nullptr)), "Radio Wheel", "Controls Panel", onWheelPanel, kToggle);
    carryOver(keep(api->add_toggle(c, wheelPage, "Track and Artist", "Show what's playing under the Vice Spotify station.", 1, onWheelTrack, nullptr)), "Radio Wheel", "Track and Artist", onWheelTrack, kToggle);
    carryOver(keep(api->add_toggle(c, wheelPage, "Seek Strip", "Show the track, artist and seek bar under the station, and the Radio Volume bar while it changes.", 1, onSeekStrip, nullptr)), "Radio Wheel", "Seek Strip", onSeekStrip, kToggle);
    carryOver(keep(api->add_int(c, wheelPage, "Seek Strip Y", "Height of the seek strip, as a percentage of the game window. Higher numbers move it down.", 34, 18, 50, 1, "%d%%", onSeekStripY, nullptr)), "Radio Wheel", "Seek Strip Y", onSeekStripY, kInt);
    carryOver(keep(api->add_toggle(c, wheelPage, "Trigger Seeking", "LT and RT seek while the wheel is open. Squeeze lightly to move one second at a time, fully to jump by Seek Step.", 1, onWheelSeek, nullptr)), "Radio Wheel", "Trigger Seeking", onWheelSeek, kToggle);
    carryOver(bind(onSeekStep, keep(api->add_int(c, wheelPage, "Seek Step", "How far a full LT or RT press jumps, and a press on the phone app's seek bar.", 10, 1, 60, 1, "%d sec", onSeekStep, nullptr))), "Radio Wheel", "Seek Step", onSeekStep, kInt);

    // ---- Shortcuts ----
    carryOver(keep(api->add_toggle(c, keysPage, "Stick Shortcuts", "Out of the radio wheel, while ViceWave plays: hold the right stick in, then X for the previous track, B for the next, A for Radio Volume.", 1, onStickShortcuts, nullptr)), "Shortcuts", "Stick Shortcuts", onStickShortcuts, kToggle);
    carryOver(keep(api->add_toggle(c, keysPage, "Keyboard Shortcuts", "Hold Ctrl+Alt: Space plays or pauses, Left/Right changes tracks, Up/Down changes Volume. For Local Files, Page Up/Down seeks and R repeats.", 0, onKeyboard, nullptr)), "Shortcuts", "Keyboard Shortcuts", onKeyboard, kToggle);
    carryOver(bind(onVolumeStep, keep(api->add_int(c, keysPage, "Volume Step", "How far each Volume step moves: = and - in the wheel, and Ctrl+Alt+Up/Down.", 5, 1, 25, 1, "%d%%", onVolumeStep, nullptr))), "Shortcuts", "Volume Step", onVolumeStep, kInt);
    carryOver(keep(api->add_toggle(c, keysPage, "Pause When Unfocused", "Pause ViceWave when you switch away from the game.", 0, onFocusPause, nullptr)), "Shortcuts", "Pause When Unfocused", onFocusPause, kToggle);

    // ---- Music Library ----
    g_folderItem = keep(api->add_text_input(c, libraryPage, "Music Folder", "The root of your local music library. Subfolders are included.", "Full folder path", "", onMusicFolderText, nullptr));
    carryOverText(g_folderItem, "Music Library", "Music Folder", onMusicFolder);
    g_downloadFolderItem = keep(api->add_text_input(c, libraryPage, "Download Folder Name", "Name of the folder for single song downloads inside the Music Folder.", "Folder name", "Online", onDownloadFolderName, nullptr));
    {
        std::string value;
        if (g_downloadFolderItem && movedValue("Music Library", "Download Folder Name", nullptr, value, "Import Music")) {
            api->item_set_text(c, g_downloadFolderItem, value.c_str());
            onDownloadFolderName(nullptr, value.c_str());
        }
    }
    api->add_info(c, libraryPage, "Library Status", "Track count and repeat status.", txtLibrary, nullptr);
    g_shuffleItem = bind(onShuffle, keep(api->add_toggle(c, libraryPage, "Shuffle", "Shuffle the local queue.", 1, onShuffle, nullptr)));
    carryOver(g_shuffleItem, "Music Library", "Shuffle", onShuffle, kToggle);
    bind(onCrossfade, keep(api->add_int(c, libraryPage, "Crossfade", "Smooth equal-power crossfade between local tracks. 0 plays gaplessly without overlap.", 3, 0, 8, 1, "%d sec", onCrossfade, nullptr)));
    bind(onSimilar, keep(api->add_toggle(c, libraryPage, "Similar Songs", "A song from the phone's YouTube search goes on with similar ones, as YouTube Music picks them. Off, your own songs go on after it.", 1, onSimilar, nullptr)));
    bind(onSkipTalk, keep(api->add_toggle(c, libraryPage, "Skip Talking in Videos", "Leaves out the parts of a music video that aren't music, for songs played from the phone's YouTube search. Uses SponsorBlock's list.", 1, onSkipTalk, nullptr)));
    bind(onLookUp, keep(api->add_toggle(c, libraryPage, "Song Names and Covers", "Looks up the artist, title and cover of songs you imported from YouTube, on YouTube, once a song. Songs with their own tags keep them.", 1, onLookUp, nullptr)));
    bind(onDynamicMood, keep(api->add_toggle(c, libraryPage, "Dynamic Mood", "Switches to Chase, Fast, Rain, or Night subfolders inside your Music Folder based on wanted level, speed, weather, and time of day.", 1, onDynamicMood, nullptr)));
    api->add_info(c, libraryPage, "Active Mood", "Current mood playlist for Local Files.", txtMood, nullptr);
    carryOver(bind(onRemember, keep(api->add_toggle(c, libraryPage, "Remember Position", "Resume the last local track, folder playlists and mixes of 10 minutes or longer.", 0, onRemember, nullptr))), "Music Library", "Remember Position", onRemember, kToggle);
    carryOver(bind(onClock, keep(api->add_toggle(c, libraryPage, "Radio Clock", "Songs keep moving while you're tuned away, like a real station (when Pause On Exit is off).", 1, onClock, nullptr))), "Music Library", "Radio Clock", onClock, kToggle);
    carryOver(bind(onLevel, keep(api->add_toggle(c, libraryPage, "Level Tracks", "Even out loudness across local tracks.", 1, onLevel, nullptr))), "Music Library", "Level Tracks", onLevel, kToggle);
    carryOver(keep(api->add_int(c, libraryPage, "Loudness Target", "Target for local tracks when leveling is on.", -14, -24, -8, 1, "%d LUFS", onLevelTarget, nullptr)), "Music Library", "Loudness Target", onLevelTarget, kInt);
    carryOver(keep(api->add_int(c, libraryPage, "Repeat Count", "Extra plays per repeat. Zero repeats until switched off.", 1, 0, 10, 1, "%d", onRepeatCount, nullptr)), "Music Library", "Repeat Count", onRepeatCount, kInt);
    api->add_action(c, libraryPage, "Repeat Current Track", "Toggle repeat for the current local track.", onRepeat, nullptr);
    api->add_action(c, libraryPage, "Move Current Track", "Select the current local track for removal from the library.", onMarkRemove, nullptr);
    api->add_action(c, libraryPage, "Confirm Move", "Move the selected track to removed-music without deleting it.", onConfirmRemove, nullptr);

    // ---- Import Music ----
    api->add_text_input(c, importPage, "Track Link", "Copy a YouTube or YouTube Music link on your PC, then paste it here. Long ones look cut off, but the whole link is used.", "Track URL", "", onImportUrl, nullptr);
    api->add_action(c, importPage, "Download to Music Folder", "Download one track. The library picks it up by itself. Needs the YouTube tools from ViceWave setup.", onImportTrack, nullptr);
    api->add_action(c, importPage, "Cancel Download", "Stop the current download.", onCancelImport, nullptr);
    api->add_info(c, importPage, "Download Status", "Online imports are optional. Local Files works offline.", txtImport, nullptr);
    exp(api->add_action(c, importPage, "Import Playlist", "Download a playlist link into the Music Folder, up to Playlist Track Limit tracks.", onImportPlaylist, nullptr));
    carryOver(exp(bind(onPlaylistLimit, keep(api->add_int(c, importPage, "Playlist Track Limit", "Most songs one playlist import downloads. Songs you have already are skipped.", kPlaylistMost, 50, kPlaylistMost, 50, "%d", onPlaylistLimit, nullptr)))), "Import Music", "Playlist Track Limit", onPlaylistLimit, kInt);

    // ---- On Foot ----
    api->add_info(c, footPage, "Clef Headphones", "Equip them from the Items wheel and tune to Vice Spotify. Turn Off in their wheel pauses. Y in the wheel steps Radio Volume.", txtHeadgear, nullptr);
    api->add_info(c, footPage, "Radio Prop", "Tune a Radio to Vice Spotify. It fades and muffles as you walk away, and follows its Turn Off and Volume.", txtProp, nullptr);
    carryOver(bind(onRange, keep(api->add_int(c, footPage, "Radio Prop Range", "How far the Radio prop carries, in metres.", 35, 5, 100, 5, "%d m", onRange, nullptr))), "On Foot", "Radio Prop Range", onRange, kInt);
    api->add_action(c, footPage, "Forget Radio Prop", "Stop playing from the last Radio you tuned.", clearSpeaker, nullptr);

    api->add_header(c, footPage, "Boombox");
    api->add_action(c, footPage, "Place / Pick Up Boombox", "Puts a speaker down in front of you that your music plays from. It fades as you walk away, as far as Radio Prop Range. Press again to pick it up.", onBoombox, nullptr);
    api->add_info(c, footPage, "Boombox Status", "Whether the boombox is out and playing.", txtBoombox, nullptr);
    bind(onBoomboxModel, keep(api->add_list(c, footPage, "Boombox Model", "What it looks like the next time you put it down.", kBoomboxNames, static_cast<int32_t>(std::size(kBoomboxNames)), 0, onBoomboxModel, nullptr)));
    api->add_header(c, footPage, "Phone");
    exp(keep(api->add_toggle(c, footPage, "Phone App", "ViceWave on the in-game phone: your library, the queue, lyrics and every app with sound on this PC. Needs ViceHook 0.26.0 or newer.", 1, onPhoneApp, nullptr)));

    exp(bind(onHeadphones, keep(api->add_list(c, footPage, "Phone Headphones", "Your character puts these on while music plays from the phone, and takes them off a few seconds after it stops. Your own headphones are left alone.", phone_headphones::kStyles, 3, 1, onHeadphones, nullptr))));
    bind(onHeadphonesColour, keep(api->add_list(c, footPage, "Headphones Color", "The color of the headphones or earbuds above.", phone_headphones::kColours, 6, 0, onHeadphonesColour, nullptr)));
    exp(bind(onHeadphonesKeep, keep(api->add_toggle(c, footPage, "Persistent Headphones", "Headphones stay on in water, in falls, in cars and anywhere else the game would take them off. They come off when you unequip them, or stop the music on the phone.", 1, onHeadphonesKeep, nullptr))));

    names(footPage, "Phone App Font", "The font of the ViceWave app on the phone.", phone_ui::kFonts, 0, onPhoneFont);
    names(footPage, "Phone App Color", "The app's highlight color. Cover Color takes it from the song's cover.", phone_ui::kColours, 0, onPhoneColour);
    bind(onPhoneTint, exp(keep(api->add_toggle(c, footPage, "Phone App Tint", "Tints the app's background with its color.", 1, onPhoneTint, nullptr))));

    // ---- Experimental ----
    api->add_info(c, labPage, "About", "These are untested or only partly tested. Switch them off if anything misbehaves.", txtUntested, nullptr);
    carryOver(exp(keep(api->add_toggle(c, labPage, "Visualizer", "Animated card only: bars behind the card that move with the music.", 0, onViz, nullptr))), "Experimental", "Visualizer", onViz, kToggle);
    exp(api->add_action(c, labPage, "Sync Plex", "Download from your Plex server using plex.json in ViceWave's data folder.", onServerSync, kPlex));
    exp(api->add_action(c, labPage, "Sync Subsonic", "Download from a Subsonic server using subsonic.json in ViceWave's data folder.", onServerSync, kSubsonic));

    return KEROSENE_OK;
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    shutDown();
    if (g_runs) { CloseHandle(g_runs); g_runs = nullptr; }
    g_api = nullptr;
}
}
#endif
