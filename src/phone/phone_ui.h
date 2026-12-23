#pragma once
// The ViceWave app's screens on the in-game phone: what is shown, how the buttons move through it, and the drawing.
// Nothing here touches the game or ViceHook, so tools/phone_preview.cpp can render every screen to a PNG.
//
// One thread sets the model and sends keys; another calls render(). They share a lock held only for copies.
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "synced_lyrics.h"

namespace phone_ui {

constexpr int kWidth = 512, kHeight = 1024;   // the phone's screen texture

enum class Key { Up, Down, Left, Right, Ok, Back };
enum class Tab { Playing, Library, Queue, Lyrics, Sources };
constexpr int kTabs = 5;

struct Song {
    int id = -1;
    std::wstring title, artist, album, cover;
    double seconds = 0;
};
using Songs = std::shared_ptr<const std::vector<Song>>;

struct App {
    std::wstring exe, label, path;
    bool active = false;          // making sound right now
};

struct Download {
    enum class State { Waiting, Running, Done, Failed };
    int id = 0;
    std::wstring title, note;     // note: what went wrong, or how a playlist went
    std::wstring part;            // of a playlist: "3 of 25"
    State state = State::Waiting;
    int percent = -1;
};

// One setting on a settings page. The add-on names them, and does what a press asks for.
struct Setting {
    enum class Kind { Switch, Value, Folder };
    int id = 0, page = 0;
    Kind kind = Kind::Switch;
    std::wstring title, value;
    bool on = false;
};
struct Folder {
    std::wstring path, parent;    // parent: "" at the drives
    std::vector<std::wstring> names;
    int songs = 0;
    bool readable = true;
};
constexpr const char* kFonts[] = {"Bahnschrift", "Segoe UI", "Trebuchet", "Georgia", "Consolas"};
constexpr const char* kColours[] = {"Cover Color", "Pink", "Blue", "Green", "Amber", "White"};

struct Model {
    int font = 0, colour = 0;     // of the app itself: kFonts, kColours
    bool tint = true;             // the colour behind everything
    std::vector<std::wstring> pages;      // the settings pages, and what is on them
    std::vector<std::wstring> pageNotes;
    std::vector<Setting> settings;
    std::wstring folderPath;      // where picking a music folder starts
    std::shared_ptr<const Folder> folder; // the one read last
    bool enabled = true;          // ViceWave's own switch
    bool local = false;           // playing your own files (else a Windows app)
    bool nothing = true;          // no song and no app to control
    bool playing = false, shuffle = false, repeating = false, boombox = false;
    bool onFoot = true;           // out of a car: the phone or the boombox can play
    bool toPhone = true;          // of those two, the one picked
    std::wstring source;          // "Local Files", "Chrome"...
    std::wstring output;          // where it is heard: "Car radio"... ("" when it isn't)
    std::wstring title, artist, album, art;
    double position = -1, duration = -1;
    int volume = -1;              // the player's, 0 to 100 (-1: it has none to change)
    unsigned long long stamp = 0; // GetTickCount64() of position
    bool seekable = false;
    int seekStep = 10;            // seconds a press moves
    bool folderSet = false, scanning = false;
    Songs songs;                  // the library (the same pointer until it changes)
    std::shared_ptr<const std::vector<int>> queue;   // song ids in play order
    int queueAt = -1;
    bool queueScoped = false;
    int songId = -1;              // the song playing, in the library
    std::shared_ptr<const std::vector<lyrics::Line>> lyrics;
    bool onlineLyrics = false;
    std::vector<App> apps;
    std::vector<Download> downloads;   // newest first
    int playlistLimit = 2000;
    std::wstring notice;          // about the last paste
    std::wstring app;             // the app picked by hand ("" when following)
};

enum class Act { None, Toggle, Next, Previous, Quieter, Louder, Mute, Shuffle, Repeat, Boombox, OnPhone, OnBoombox, PlaySong, PlayQueued, UseLocal, UseAny, UseApp, Paste, Download, Set, Browse, UseFolder, PastePath, Seek, PasteList };
struct Action {
    Act act = Act::None;
    int id = -1;                  // PlaySong: the song, or -1 for the first of the scope; PlayQueued: the song; Download: which
    std::vector<int> scope;       // PlaySong: the queue is only these (empty: the whole library)
    std::wstring exe;             // UseApp; Browse and UseFolder: the path
    double seconds = 0;           // Seek: the place in the song
    int dir = 0;                  // Set: -1 or 1 a step down or up, 0 the next one round
};

enum class Kind { Header, Note, ShuffleAll, Artists, Albums, Artist, Album, PlayAll, Song, Local, Any, App, Downloads, Paste, Download, Settings, Page, Setting, Folder, FolderUp, UseFolder, PastePath, PickFolder, PasteList };
struct Row {
    Kind kind = Kind::Song;
    int id = -1;
    std::wstring title, sub, cover;
    bool on = false;              // chosen, or making sound
    std::shared_ptr<const std::vector<int>> songs;   // an artist's or album's
    bool selectable() const { return kind != Kind::Header && kind != Kind::Note; }
};
using Rows = std::shared_ptr<const std::vector<Row>>;

// One list on the screen: its rows and the row picked. `key` changes when another list takes its place.
struct List {
    std::wstring title;
    Rows rows;
    int at = 0;
    unsigned key = 0;
    bool downloads = false;       // the pasted links
    int page = -1;                // a settings page
    std::wstring path;            // a folder being looked at
};

struct View {
    Model model;
    Tab tab = Tab::Playing;
    double scrub = -1;                // the place picked on the seek bar, until the song is there
    unsigned long long scrubAt = 0, scrubSent = 0;   // last moved, and handed over (0: not yet)
    int scrubHeld = 0;
    int focusRow = 0, focusCol = 2;   // Playing: -1 the seek bar, 0 shuffle to repeat, 1 the volume, 2 where it plays
    std::vector<List> library;        // the open lists, the last one on top
    List queue, sources;
    std::vector<List> settings;       // over Apps: the pages, a page, then the folders opened
    bool fast = false;                // running through a long list: show the letter
};

class Renderer;

class Screen {
public:
    Screen();
    ~Screen();
    void setModel(Model model);
    void open();                                    // back to Playing
    void openTab(Tab tab);
    void openDownloads();
    bool showFolder(const std::wstring& path, Action& action);   // false: no folder is being picked
    // Moves through the screens. False when Back leaves the app. `action` is what the press asks for.
    bool key(Key key, bool repeating, Action& action);
    bool settle(unsigned long long now, Action& action);   // each tick: true when a place picked on the seek bar is final
    Tab tab();
    // Premultiplied BGRA, kWidth x kHeight; null when Direct2D isn't there. Render thread only.
    const uint32_t* render(double seconds);
    const uint32_t* renderName();                   // the name under the tile on the home screen, the rest clear
    bool moving() const;                            // something is still sliding or loading: render again soon
    std::string error() const;

private:
    void buildLibrary();
    void buildQueue();
    void showDownloads();
    void buildSources();
    void buildSettings();
    void openSettings(int page);
    void openFolder(const std::wstring& path, Action& action);
    std::mutex lock;
    View view;
    unsigned nextKey = 1;
    std::unique_ptr<Renderer> renderer;
};

}  // namespace phone_ui
