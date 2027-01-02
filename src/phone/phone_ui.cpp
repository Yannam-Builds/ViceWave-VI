// The ViceWave app's screens on the in-game phone. See phone_ui.h.
#define NOMINMAX
#include <windows.h>
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <map>
#include <set>
#include "cover_tone.h"
#include "phone_ui.h"
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")

using Microsoft::WRL::ComPtr;
using namespace D2D1;

namespace phone_ui {
namespace {

constexpr float kW = float(kWidth), kH = float(kHeight);
// Everything sits on a 4 px grid. One neutral ramp, one accent (the cover's own colour), and one mark for "here": a thin
// tuner needle, on the song's place, the volume, the picked row and the open tab.
constexpr float kSide = 32, kTop = 104, kTabsTop = 912, kMiniTop = 820;
constexpr float kRowH = 80, kHeadH = 52, kNoteH = 116;
constexpr unsigned kText = 0xFAF8F6, kDim = 0xBAB8BF, kFaint = 0x98969F, kPink = 0xFF779D, kBase = 0x0F0E12, kRaised = 0x222126;

// Segoe MDL2 Assets: on every Windows 10 and 11.
constexpr wchar_t kPlay = 0xF5B0, kPause = 0xF8AE, kPrev = 0xF8AC, kNext = 0xF8AD, kShuffle = 0xE8B1, kRepeat = 0xE8EE,
                  kMuted = 0xE74F, kSpeaker = 0xE7F5, kNote = 0xEC4F, kLibrary = 0xE8F1, kList = 0xE8FD, kWords = 0xE8D2, kPeople = 0xE716,
                  kDisc = 0xE958, kChevron = 0xE76C, kCheck = 0xE73E, kFolder = 0xE8B7, kApps = 0xE74C, kVolume = 0xE767, kPhone = 0xE8EA,
                  kLink = 0xE71B, kPaste = 0xE77F, kDown = 0xE896, kRetry = 0xE72C, kGear = 0xE713, kUp = 0xE74A, kBack = 0xE76B, kHead = 0xE7F6, kCard = 0xE8A1, kPalette = 0xE790, kSearch = 0xE721, kErase = 0xE750, kKeyboard = 0xE765;
// The letters on the screen; under them space, delete and search.
constexpr const wchar_t* kKeys[] = {L"1234567890", L"qwertyuiop", L"asdfghjkl'", L"zxcvbnm&-."};
constexpr float kBoxH = 128;
constexpr float kKeysTop = 536, kKeyH = 72;
constexpr size_t kLongestQuery = 80;
constexpr float kSettingH = 64;

float mixf(float a, float b, float t) { return a + (b - a) * t; }
float unit(float t) { return std::clamp(t, 0.f, 1.f); }
D2D1_COLOR_F rgb(unsigned c, float a = 1) { return ColorF(c, a); }

std::wstring clockText(double seconds) {
    const int s = std::max(0, int(seconds + .5));
    wchar_t out[24];
    if (s >= 3600) swprintf(out, 24, L"%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
    else swprintf(out, 24, L"%d:%02d", s / 60, s % 60);
    return out;
}
std::wstring counted(size_t n, const wchar_t* one, const wchar_t* many) {
    return std::to_wstring(n) + L" " + (n == 1 ? one : many);
}
bool before(const std::wstring& a, const std::wstring& b) {
    return CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a.c_str(), -1, b.c_str(), -1,
        nullptr, nullptr, 0) == CSTR_LESS_THAN;
}
std::wstring folded(std::wstring s) { for (auto& c : s) c = wchar_t(towlower(c)); return s; }

std::wstring leaf(const std::wstring& path);
Row songRow(const Song& s, bool albumPage = false) {
    Row r;
    r.kind = Kind::Song;
    r.id = s.id;
    r.title = s.title;
    r.cover = s.cover;
    r.sub = albumPage ? L"" : s.artist;
    if (s.seconds > 0) r.sub += (r.sub.empty() ? L"" : L"  ") + clockText(s.seconds);
    return r;
}
Row head(std::wstring title) { Row r; r.kind = Kind::Header; r.title = std::move(title); return r; }
Row note(std::wstring title, std::wstring sub) { Row r; r.kind = Kind::Note; r.title = std::move(title); r.sub = std::move(sub); return r; }
Row plain(Kind kind, std::wstring title, std::wstring sub) { Row r; r.kind = kind; r.title = std::move(title); r.sub = std::move(sub); return r; }

int firstPick(const std::vector<Row>& rows) {
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i].selectable()) return int(i);
    return -1;
}
int step(const std::vector<Row>& rows, int at, int dir) {
    for (int i = at + dir; i >= 0 && i < int(rows.size()); i += dir) if (rows[i].selectable()) return i;
    return at;
}
Rows share(std::vector<Row> rows) { return std::make_shared<const std::vector<Row>>(std::move(rows)); }
Rows playlistRows(const Model& m);

// New rows for a list that stays: the same row stays picked where it still exists.
void replaceRows(List& list, Rows rows) {
    Row was;
    const bool had = list.rows && list.at >= 0 && list.at < int(list.rows->size());
    if (had) was = (*list.rows)[list.at];
    int at = -1;
    if (had) {
        const auto same = [&](const Row& r) {
            if (r.kind != was.kind) return false;
            if (r.kind == Kind::Playlist) return _wcsicmp(r.folder.c_str(), was.folder.c_str()) == 0;
            if (r.kind == Kind::Song) return r.id == was.id;
            return r.title == was.title && r.id == was.id;
        };
        if (list.at < int(rows->size()) && same((*rows)[list.at])) at = list.at;
        for (size_t i = 0; at < 0 && i < rows->size(); ++i)
            if (same((*rows)[i])) at = int(i);
    }
    if (at < 0) {
        at = had ? std::min(list.at, int(rows->size()) - 1) : -1;
        if (at < 0 || !(*rows)[at].selectable()) at = firstPick(*rows);
    }
    list.rows = std::move(rows);
    list.at = at;
}

// ---- library lists -----------------------------------------------------------------------------------------------------
// Always advance over separators, including those left in a path by a shortcut or a pasted folder.
template <class Visit>
void playlistPaths(const std::wstring& folder, Visit visit) {
    std::wstring path;
    for (auto start = folder.find_first_not_of(L'\\'); start != std::wstring::npos;) {
        const auto end = folder.find(L'\\', start);
        if (!path.empty()) path += L'\\';
        path.append(folder, start, end - start);
        visit(path);
        if (end == std::wstring::npos) break;
        start = folder.find_first_not_of(L'\\', end);
    }
}
Rows rootRows(const Model& m) {
    std::vector<Row> rows;
    if (m.songs && m.resumeId >= 0) {
        for (const auto& s : *m.songs) if (s.id == m.resumeId) {
            Row r = plain(Kind::Resume, s.title, m.resumeFolder.empty() ? s.artist : m.resumeFolder);
            r.id = s.id;
            r.cover = s.cover;
            r.folder = m.resumeFolder;
            if (!r.folder.empty()) {
                auto ids = std::make_shared<std::vector<int>>();
                const auto prefix = folded(r.folder) + L"\\";
                for (const auto& track : *m.songs)
                    if ((folded(track.folder) + L"\\").find(prefix) == 0) ids->push_back(track.id);
                if (ids->empty()) break;
                r.songs = ids;
            }
            rows.push_back(std::move(r));
            break;
        }
    }
    rows.push_back(plain(Kind::Search, L"Search YouTube", L"Songs, albums and playlists"));
    rows.push_back(plain(Kind::Downloads, L"Add a link", L"-"));   // its second line is made as it is drawn
    if (!m.folderSet) {
        rows.push_back(plain(Kind::PickFolder, L"Choose music folder", L"Any folder on this PC"));
        rows.push_back(note(L"No music folder yet", L"Pick one here, and its songs show up in this list."));
        return share(std::move(rows));
    }
    if (!m.songs || m.songs->empty()) {
        rows.push_back(m.scanning ? note(L"Reading your music...", L"Songs show up here in a moment.")
                                  : note(L"The music folder is empty", L"Add MP3, FLAC, WAV, OGG or M4A files to it."));
        return share(std::move(rows));
    }
    std::set<std::wstring> artists, albums, lists;
    for (const auto& s : *m.songs) {
        if (!s.artist.empty()) artists.insert(folded(s.artist));
        if (!s.album.empty()) albums.insert(folded(s.album));
        playlistPaths(s.folder, [&](const auto& path) { lists.insert(folded(path)); });
    }
    if (m.showAllSongs) {
        if (m.playlistsInLibrary) {
            Row all = plain(Kind::AllSongs, L"All Songs", counted(m.songs->size(), L"song", L"songs"));
            std::vector<int> ids;
            ids.reserve(m.songs->size());
            for (const auto& s : *m.songs) ids.push_back(s.id);
            all.songs = std::make_shared<const std::vector<int>>(std::move(ids));
            if (!m.songs->empty()) all.cover = m.songs->front().cover;
            rows.push_back(std::move(all));
        }
        rows.push_back(plain(Kind::ShuffleAll, L"Shuffle all", counted(m.songs->size(), L"song", L"songs")));
    }
    if (m.showArtists && !artists.empty()) rows.push_back(plain(Kind::Artists, L"Artists", std::to_wstring(artists.size())));
    if (m.showAlbums && !albums.empty()) rows.push_back(plain(Kind::Albums, L"Albums", std::to_wstring(albums.size())));
    if (m.showPlaylists && !lists.empty()) {
        if (m.playlistsInLibrary) {
            rows.push_back(head(L"Playlists"));
            const auto playlists = playlistRows(m);
            rows.insert(rows.end(), playlists->begin(), playlists->end());
        } else rows.push_back(plain(Kind::Playlists, L"Playlists", std::to_wstring(lists.size())));
    }
    if (m.showAllSongs && !m.playlistsInLibrary) {
        rows.push_back(head(L"Songs"));
        const size_t from = rows.size();
        for (const auto& s : *m.songs) rows.push_back(songRow(s));
        std::sort(rows.begin() + from, rows.end(), [](const Row& a, const Row& b) { return before(a.title, b.title); });
    }
    return share(std::move(rows));
}
Rows groupRows(const Model& m, bool albums) {
    struct Group { std::wstring title, artist, cover; std::vector<int> songs; bool many = false; };
    std::map<std::wstring, Group> groups;
    if (m.songs) for (const auto& s : *m.songs) {
        const auto& name = albums ? s.album : s.artist;
        if (name.empty()) continue;
        auto& g = groups[folded(name)];
        if (g.title.empty()) { g.title = name; g.artist = s.artist; }
        else if (g.artist != s.artist) g.many = true;
        if (g.cover.empty()) g.cover = s.cover;
        g.songs.push_back(s.id);
    }
    std::vector<Row> rows;
    for (auto& [key, g] : groups) {
        const auto n = counted(g.songs.size(), L"song", L"songs");
        Row r = plain(albums ? Kind::Album : Kind::Artist, g.title,
            albums && !g.artist.empty() ? (g.many ? L"Various artists" : g.artist) + L"  " + n : n);
        r.cover = g.cover;
        r.songs = std::make_shared<const std::vector<int>>(std::move(g.songs));
        rows.push_back(std::move(r));
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return before(a.title, b.title); });
    return share(std::move(rows));
}
// Every folder in the music folder is a playlist, with the songs of the folders in it.
Rows playlistRows(const Model& m) {
    struct List { std::wstring path, cover; std::vector<int> songs; };
    std::map<std::wstring, List> lists;
    if (m.songs) for (const auto& s : *m.songs) {
        playlistPaths(s.folder, [&](const auto& path) {
            auto& l = lists[folded(path)];
            if (l.path.empty()) l.path = path;
            if (l.cover.empty()) l.cover = s.cover;
            l.songs.push_back(s.id);
        });
    }
    std::vector<List*> sorted;
    for (auto& [key, l] : lists) sorted.push_back(&l);
    std::sort(sorted.begin(), sorted.end(), [](const List* a, const List* b) { return before(a->path, b->path); });
    std::vector<Row> rows;
    for (auto* l : sorted) {
        const auto cut = l->path.find_last_of(L'\\');
        const auto n = counted(l->songs.size(), L"song", L"songs");
        Row r = plain(Kind::Playlist, cut == std::wstring::npos ? l->path : l->path.substr(cut + 1),
            cut == std::wstring::npos ? n : L"in " + leaf(l->path.substr(0, cut)) + L"  " + n);
        r.cover = l->cover;
        r.folder = l->path;
        r.songs = std::make_shared<const std::vector<int>>(std::move(l->songs));
        rows.push_back(std::move(r));
    }
    return share(std::move(rows));
}
Rows playlistSongs(const Model& m, const std::vector<int>& ids) {   // in the order they play: by file name
    std::vector<Row> rows;
    Row all = plain(Kind::PlayAll, L"Play all", counted(ids.size(), L"song", L"songs"));
    all.songs = std::make_shared<const std::vector<int>>(ids);
    rows.push_back(all);
    const std::set<int> want(ids.begin(), ids.end());
    std::vector<std::pair<std::wstring, const Song*>> songs;
    if (m.songs) for (const auto& s : *m.songs) if (want.count(s.id)) songs.push_back({folded(s.file), &s});
    std::stable_sort(songs.begin(), songs.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [name, s] : songs) { Row r = songRow(*s); r.songs = all.songs; rows.push_back(std::move(r)); }
    return share(std::move(rows));
}
Rows songsOf(const Model& m, const std::vector<int>& ids, bool album) {
    std::vector<Row> rows;
    Row all = plain(Kind::PlayAll, L"Play all", counted(ids.size(), L"song", L"songs"));
    all.songs = std::make_shared<const std::vector<int>>(ids);
    const std::set<int> want(ids.begin(), ids.end());
    rows.push_back(all);
    if (m.songs) for (const auto& s : *m.songs) if (want.count(s.id)) {
        Row r = songRow(s, true);
        if (!album && !s.album.empty()) r.sub = s.album + (r.sub.empty() ? L"" : L"  " + r.sub);
        r.songs = all.songs;
        rows.push_back(std::move(r));
    }
    if (!album) std::sort(rows.begin() + 1, rows.end(), [](const Row& a, const Row& b) { return before(a.title, b.title); });
    return share(std::move(rows));
}

int percentOf(const Download& d) { return d.percent < 0 ? 0 : d.percent; }
std::wstring linkLine(const Model& m) {
    size_t left = 0;
    const Download* now = nullptr;
    for (const auto& d : m.downloads) {
        if (d.state == Download::State::Waiting || d.state == Download::State::Running) ++left;
        if (d.state == Download::State::Running) now = &d;
    }
    if (!left) return L"YouTube or Spotify";
    std::wstring line = now ? L"Downloading  " + (now->part.empty() ? std::to_wstring(percentOf(*now)) + L"%" : now->part) : L"Waiting";
    return left > 1 ? line + L"  " + std::to_wstring(left) + L" left" : line;
}
Row hitRow(const Model& m, const Hit& h) {
    if (h.what == Hit::What::Header) return head(h.title);
    Row r = plain(Kind::Hit, h.title, L"");
    r.video = h.id;
    r.what = h.what;
    r.cover = h.cover;
    r.on = h.saved || h.saving;
    if (h.what != Hit::What::Song) r.sub = h.artist;
    else if (h.id == m.hitFailed) r.sub = m.hitWhy;
    else if (h.id == m.hitLoading) r.sub = L"Loading...";
    else if (h.saving) r.sub = L"Saving to your library";
    else {
        r.sub = h.seconds > 0 ? clockText(h.seconds) : L"";
        if (!h.artist.empty()) r.sub += (r.sub.empty() ? L"" : L"  ") + h.artist;
        if (h.saved) r.sub = L"In your library  " + r.sub;
    }
    return r;
}
Rows searchRows(const Model& m, const std::wstring& query, int kind) {
    std::vector<Row> rows;
    rows.push_back(plain(Kind::SearchBox, L"", L"-"));
    rows.push_back(plain(Kind::PhoneKeys, L"Phone keyboard", L"Or type on your own keyboard"));
    if (query.empty()) {   // nothing typed: what was searched before
        if (m.past.empty()) rows.push_back(note(L"Search for a song or an artist", L"Songs play without being saved."));
        else {
            rows.push_back(head(L"Recent"));
            for (const auto& p : m.past) rows.push_back(plain(Kind::Past, p, L""));
            rows.push_back(plain(Kind::ForgetPast, L"Clear recent searches", L""));
        }
    } else if (m.searching) rows.push_back(note(L"Searching...", L""));
    else if (!m.searchNote.empty()) rows.push_back(note(m.searchNote, L""));
    else if (m.hits && !m.hits->empty()) {
        rows.push_back(head(kKinds[std::clamp(kind, 0, 4)]));
        for (const auto& h : *m.hits) rows.push_back(hitRow(m, h));
    }
    return share(std::move(rows));
}
Rows webRows(const Model& m, const std::wstring& id) {
    std::vector<Row> rows;
    const auto it = m.webPages.find(id);
    const Page* p = it == m.webPages.end() ? nullptr : it->second.get();
    if (!p || p->loading) { rows.push_back(note(L"Loading...", L"")); return share(std::move(rows)); }
    if (!p->note.empty()) { rows.push_back(note(p->note, L"")); return share(std::move(rows)); }
    size_t songs = 0;
    for (const auto& h : p->hits) songs += h.what == Hit::What::Song;
    if (songs) rows.push_back(plain(Kind::PlayPage, L"Play all", counted(songs, L"song", L"songs") + (p->sub.empty() ? L"" : L"  " + p->sub)));
    if (songs && p->canSave) {
        Row r = plain(Kind::SavePage, p->saveTitle.empty() ? L"Save all" : p->saveTitle, p->saveTitle.empty() ? L"As MP3s in your library" : p->saveSub);
        r.on = p->saving;
        r.id = p->savePercent;
        rows.push_back(std::move(r));
    }
    for (const auto& h : p->hits) rows.push_back(hitRow(m, h));
    return share(std::move(rows));
}
Rows downloadRows(const Model& m) {
    std::vector<Row> rows;
    rows.push_back(plain(Kind::Paste, L"Paste link", m.notice.empty() ? L"One song. Copy it on your PC first" : m.notice));
    rows.push_back(plain(Kind::PasteList, L"Paste playlist", L"All its songs, up to " + std::to_wstring(m.playlistLimit)));
    if (m.downloads.empty()) {
        rows.push_back(note(L"Nothing added yet", L"YouTube songs are saved to your music folder. Spotify links play in Spotifast."));
        return share(std::move(rows));
    }
    rows.push_back(head(L"Downloads"));
    for (const auto& d : m.downloads) {
        using S = Download::State;
        Row r = plain(Kind::Download, d.title, d.state == S::Waiting ? L"Waiting" : d.state == S::Done ? (d.note.empty() ? L"In your library" : d.note) :
            d.state == S::Failed ? (d.note.empty() ? L"Didn't work" : d.note) : d.percent < 0 ? L"Starting" :
            d.part + (d.part.empty() ? L"" : L"  ") + (d.percent >= 100 ? L"Making the MP3" : std::to_wstring(d.percent) + L"%"));
        r.id = d.id;
        r.on = d.state == S::Done;
        rows.push_back(std::move(r));
    }
    return share(std::move(rows));
}

std::wstring leaf(const std::wstring& path) {
    if (path == L"PC") return L"This PC";
    const auto cut = path.find_last_of(L'\\');
    return cut == std::wstring::npos || cut + 1 >= path.size() ? path : path.substr(cut + 1);
}
Rows pageRows(const Model& m) {
    std::vector<Row> rows;
    for (size_t i = 0; i < m.pages.size(); ++i) {
        Row r = plain(Kind::Page, m.pages[i], i < m.pageNotes.size() ? m.pageNotes[i] : L"");
        r.id = int(i);
        rows.push_back(std::move(r));
    }
    return share(std::move(rows));
}
Rows settingRows(const Model& m, int page) {
    std::vector<Row> rows;
    for (const auto& s : m.settings) if (s.page == page) {
        Row r = plain(Kind::Setting, s.title, s.value);
        r.id = s.id;
        r.on = s.on;
        rows.push_back(std::move(r));
    }
    return share(std::move(rows));
}
Rows folderRows(const Model& m, const std::wstring& path) {
    std::vector<Row> rows;
    const auto* f = m.folder && m.folder->path == path ? m.folder.get() : nullptr;
    if (!f) { rows.push_back(note(L"Reading...", path == L"PC" ? L"" : path)); return share(std::move(rows)); }
    const bool drives = path == L"PC";
    if (!drives && f->readable) {
        rows.push_back(plain(Kind::UseFolder, L"Use this folder", f->songs ? counted(size_t(f->songs), L"song", L"songs") + L" right here"
            : f->names.empty() ? L"No songs in it" : L"Folders inside count too"));
        rows.back().cover = path;
    }
    if (!f->parent.empty()) { rows.push_back(plain(Kind::FolderUp, L"Up one level", leaf(f->parent))); rows.back().cover = f->parent; }
    rows.push_back(plain(Kind::PastePath, L"Paste a path", m.notice.empty() ? L"Copy it on your PC, then press here" : m.notice));
    if (!f->readable) rows.push_back(note(L"Can't open that folder", path));
    else if (!f->names.empty()) rows.push_back(head(drives ? L"Drives" : L"Folders"));
    for (const auto& n : f->names) {
        Row r = plain(Kind::Folder, n, L"");
        r.cover = drives ? n : path.back() == L'\\' ? path + n : path + L"\\" + n;
        rows.push_back(std::move(r));
    }
    return share(std::move(rows));
}
double placeOf(const Model& m) {
    if (m.position < 0) return -1;
    const double run = m.playing ? double(GetTickCount64() - m.stamp) / 1000 : 0;
    return m.duration > 0 ? std::min(m.position + run, m.duration) : m.position + run;
}
bool canSeek(const Model& m) { return !m.nothing && m.seekable && m.position >= 0 && m.duration > 1; }
const Setting* settingOf(const Model& m, int id) {
    for (const auto& s : m.settings) if (s.id == id) return &s;
    return nullptr;
}

}  // namespace

// ---- drawing -------------------------------------------------------------------------------------------------------------
class Renderer {
public:
    std::string error;
    bool moving = false;

    const uint32_t* draw(const View& v, double now) {
        if (!start()) return nullptr;
        const double dt = last > 0 ? std::clamp(now - last, 0.0, .1) : 0;
        last = now;
        moving = false;
        loads = 2;
        target->BeginDraw();
        target->SetTransform(Matrix3x2F::Identity());
        style(v.model);
        accentFrom(v.model);
        backdrop(v.model, v.tab == Tab::Playing || v.tab == Tab::Lyrics);
        header(v);
        const bool letters = v.keys && (v.editingSetting >= 0 || (v.tab == Tab::Library && !v.library.empty() && v.library.back().search));
        const bool mini = !letters && v.tab != Tab::Playing && !v.model.nothing;
        const float bottom = letters ? kKeysTop - 8 : mini ? kMiniTop - 8 : kTabsTop - 10;
        switch (v.tab) {
            case Tab::Playing: playing(v); break;
            case Tab::Library: if (!v.library.empty()) list(v.library.back(), v, bottom, dt); break;
            case Tab::Queue: list(v.queue, v, bottom, dt); break;
            case Tab::Lyrics: words(v, bottom, dt); break;
            case Tab::Sources: list(v.settings.empty() ? v.sources : v.settings.back(), v, bottom, dt); break;
        }
        if (v.tab != Tab::Playing) onPlayer = false;
        if (mini) miniPlayer(v);
        if (letters) keys(v);
        tabs(v);
        return finish();
    }

    const uint32_t* drawName() {
        if (!start()) return nullptr;
        target->BeginDraw();
        target->SetTransform(Matrix3x2F::Identity());
        target->Clear(ColorF(0, 0.f));
        constexpr float w = 176, h = 54, y = 868;
        const float x = (kW - w) / 2;
        box(x, y, w, h, 12, rgb(kRaised, .96f));
        text(L"ViceWave", bold26, x, y, w, h, rgb(kText), DWRITE_TEXT_ALIGNMENT_CENTER);
        return finish();
    }

private:
    ComPtr<ID2D1Factory> factory;
    ComPtr<IDWriteFactory> write;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> canvas;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> ink;
    ComPtr<IDWriteTextFormat> bold38, bold30, bold26, body22, small19, icon26, icon34, icon52, letter, icon18;
    std::vector<uint32_t> pixels = std::vector<uint32_t>(size_t(kWidth) * kHeight);
    bool tried = false, ready = false;
    double last = 0;
    int loads = 0;                     // pictures that may still be read from disk this frame
    unsigned accent = kPink;
    std::wstring accentArt = L"?";
    bool toned = false;                // the cover has a colour to give
    struct Picture { ComPtr<ID2D1Bitmap> bitmap; unsigned long long used = 0; };
    std::map<std::wstring, Picture> pictures;
    unsigned long long uses = 0;
    unsigned listKey = 0;
    float scroll = 0, wordScroll = 0;
    struct Line { ComPtr<IDWriteTextLayout> layout; float y, h; };
    std::vector<Line> lines;           // the lyrics of wordsOf, laid out
    std::shared_ptr<const std::vector<lyrics::Line>> wordsOf;

    bool start() {
        if (tried) return ready;
        tried = true;
        const auto fail = [&](const char* what, HRESULT hr) {
            char line[120];
            snprintf(line, sizeof line, "%s (0x%08lX)", what, static_cast<unsigned long>(hr));
            error = line;
            return false;
        };
        HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf());
        if (FAILED(hr)) return fail("Direct2D", hr);
        hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write.GetAddressOf()));
        if (FAILED(hr)) return fail("DirectWrite", hr);
        hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
        if (FAILED(hr)) return fail("the imaging component", hr);
        hr = wic->CreateBitmap(kWidth, kHeight, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &canvas);
        if (FAILED(hr)) return fail("the canvas", hr);
        hr = factory->CreateWicBitmapRenderTarget(canvas.Get(), RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), &target);
        if (FAILED(hr)) return fail("the render target", hr);
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        target->CreateSolidColorBrush(rgb(kText), &ink);
        if (!typography(0)) return fail("the fonts", E_FAIL);
        return ready = true;
    }
    // Bahnschrift, the road-sign face Windows ships, unless another is picked; scripts a font lacks fall back on their own.
    int face = -1;
    bool typography(int pick) {
        static constexpr const wchar_t* kFaces[] = {L"Bahnschrift", L"Segoe UI", L"Trebuchet MS", L"Georgia", L"Consolas"};
        static constexpr float kScale[] = {1, .96f, .96f, .96f, .92f};
        pick = std::clamp(pick, 0, int(std::size(kFaces)) - 1);
        face = pick;
        const wchar_t* name = has(kFaces[pick]) ? kFaces[pick] : L"Segoe UI";
        const wchar_t* signs = has(L"Segoe Fluent Icons") ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets";
        const float k = kScale[pick];
        const auto strong = pick < 2 ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_BOLD;      // the others have no weight between
        const auto medium = pick == 0 ? DWRITE_FONT_WEIGHT_MEDIUM : pick == 1 ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
        bold38 = font(name, 36 * k, strong);
        bold30 = font(name, 30 * k, strong);
        bold26 = font(name, 25 * k, medium);
        body22 = font(name, 23 * k, DWRITE_FONT_WEIGHT_NORMAL);
        small19 = font(name, 20 * k, DWRITE_FONT_WEIGHT_NORMAL);
        letter = font(name, 64 * k, strong);
        icon26 = font(signs, 26, DWRITE_FONT_WEIGHT_NORMAL);
        icon34 = font(signs, 32, DWRITE_FONT_WEIGHT_NORMAL);
        icon52 = font(signs, 40, DWRITE_FONT_WEIGHT_NORMAL);
        icon18 = font(signs, 18, DWRITE_FONT_WEIGHT_NORMAL);
        wordsOf = nullptr;             // the lyrics are measured again
        return ink && bold38 && bold30 && bold26 && body22 && small19 && letter && icon26 && icon34 && icon52 && icon18;
    }
    void style(const Model& m) { if (m.font != face) typography(m.font); }
    bool has(const wchar_t* family) {
        ComPtr<IDWriteFontCollection> all;
        UINT32 at = 0;
        BOOL found = FALSE;
        return SUCCEEDED(write->GetSystemFontCollection(&all)) && SUCCEEDED(all->FindFamilyName(family, &at, &found)) && found;
    }
    ComPtr<IDWriteTextFormat> font(const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight) {
        ComPtr<IDWriteTextFormat> f;
        write->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &f);
        return f;
    }
    const uint32_t* finish() {
        if (FAILED(target->EndDraw())) return nullptr;
        return SUCCEEDED(canvas->CopyPixels(nullptr, kWidth * 4, UINT(pixels.size() * 4), reinterpret_cast<BYTE*>(pixels.data())))
            ? pixels.data() : nullptr;
    }

    // ---- shapes and text ----
    void box(float x, float y, float w, float h, float r, D2D1_COLOR_F c) {
        ink->SetColor(c);
        target->FillRoundedRectangle(RoundedRect(RectF(x, y, x + w, y + h), r, r), ink.Get());
    }
    void ring(float x, float y, float w, float h, float r, float line, D2D1_COLOR_F c) {
        ink->SetColor(c);
        target->DrawRoundedRectangle(RoundedRect(RectF(x, y, x + w, y + h), r, r), ink.Get(), line);
    }
    // One line, cut with an ellipsis, centred in the height given.
    void text(const std::wstring& s, const ComPtr<IDWriteTextFormat>& f, float x, float y, float w, float h, D2D1_COLOR_F c,
              DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
        if (s.empty() || w <= 0) return;
        ComPtr<IDWriteTextLayout> layout;
        if (FAILED(write->CreateTextLayout(s.c_str(), UINT32(s.size()), f.Get(), w, h, &layout))) return;
        layout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        layout->SetTextAlignment(align);
        layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        ComPtr<IDWriteInlineObject> more;
        write->CreateEllipsisTrimmingSign(f.Get(), &more);
        const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        layout->SetTrimming(&trim, more.Get());
        ink->SetColor(c);
        target->DrawTextLayout(Point2F(x, y), layout.Get(), ink.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP | D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    }
    ComPtr<IDWriteTextLayout> wrapped(const std::wstring& s, const ComPtr<IDWriteTextFormat>& f, float w, float& height) {
        ComPtr<IDWriteTextLayout> layout;
        height = 0;
        if (FAILED(write->CreateTextLayout(s.c_str(), UINT32(s.size()), f.Get(), w, 2000, &layout))) return nullptr;
        DWRITE_TEXT_METRICS m{};
        layout->GetMetrics(&m);
        height = m.height;
        return layout;
    }
    // One line that is too long for its place slides to its end and starts over (Daniel, pull request #2).
    void slide(const std::wstring& s, const ComPtr<IDWriteTextFormat>& f, float x, float y, float w, float h, D2D1_COLOR_F c) {
        const float over = widthOf(s, f) - w;
        if (w <= 0 || over <= 0) { text(s, f, x, y, w, h, c); return; }
        const double way = over / 50., at = std::fmod(last, way + 3.6);   // a moment to read at both ends
        target->PushAxisAlignedClip(RectF(x, y, x + w, y + h), D2D1_ANTIALIAS_MODE_ALIASED);
        text(s, f, x - float(std::clamp(at - 1.8, 0., way) * 50), y, w + over + 8, h, c);
        target->PopAxisAlignedClip();
        moving = true;
    }
    float widthOf(const std::wstring& s, const ComPtr<IDWriteTextFormat>& f) {
        ComPtr<IDWriteTextLayout> layout;
        DWRITE_TEXT_METRICS m{};
        if (FAILED(write->CreateTextLayout(s.c_str(), UINT32(s.size()), f.Get(), 4000, 100, &layout)) || FAILED(layout->GetMetrics(&m))) return 0;
        return m.widthIncludingTrailingWhitespace;
    }
    void glyph(wchar_t c, const ComPtr<IDWriteTextFormat>& f, float cx, float cy, D2D1_COLOR_F color) {
        text(std::wstring(1, c), f, cx - 40, cy - 40, 80, 80, color, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    // ---- pictures ----
    ComPtr<ID2D1Bitmap> decode(const std::wstring& path, int size) {
        ComPtr<IWICBitmapSource> source;
        const auto dot = path.find_last_of(L'.');
        if (dot != std::wstring::npos && _wcsicmp(path.c_str() + dot, L".exe") == 0) {   // a program: its own icon
            HICON icon = nullptr;
            UINT id = 0;
            if (PrivateExtractIconsW(path.c_str(), 0, 64, 64, &icon, &id, 1, 0) < 1 || !icon) return nullptr;
            ComPtr<IWICBitmap> bitmap;
            const HRESULT hr = wic->CreateBitmapFromHICON(icon, &bitmap);
            DestroyIcon(icon);
            if (FAILED(hr)) return nullptr;
            source = bitmap;
        } else {
            ComPtr<IWICBitmapDecoder> decoder;
            ComPtr<IWICBitmapFrameDecode> frame;
            if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
                FAILED(decoder->GetFrame(0, &frame))) return nullptr;
            source = frame;
        }
        UINT w = 0, h = 0;
        if (FAILED(source->GetSize(&w, &h)) || !w || !h) return nullptr;
        const INT edge = INT(std::min(w, h));
        const WICRect crop{(INT(w) - edge) / 2, (INT(h) - edge) / 2, edge, edge};
        ComPtr<IWICBitmapClipper> clip;
        ComPtr<IWICBitmapScaler> scale;
        ComPtr<IWICFormatConverter> convert;
        ComPtr<ID2D1Bitmap> out;
        if (FAILED(wic->CreateBitmapClipper(&clip)) || FAILED(clip->Initialize(source.Get(), &crop)) ||
            FAILED(wic->CreateBitmapScaler(&scale)) ||
            FAILED(scale->Initialize(clip.Get(), size, size, WICBitmapInterpolationModeFant)) ||
            FAILED(wic->CreateFormatConverter(&convert)) ||
            FAILED(convert->Initialize(scale.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
            FAILED(target->CreateBitmapFromWicBitmap(convert.Get(), nullptr, &out))) return nullptr;
        return out;
    }
    ID2D1Bitmap* picture(const std::wstring& path, int size, bool now = false) {
        if (path.empty()) return nullptr;
        const auto key = path + L"|" + std::to_wstring(size);
        auto it = pictures.find(key);
        if (it == pictures.end()) {
            if (!now && loads-- <= 0) { moving = true; return nullptr; }   // the next frame reads it
            it = pictures.emplace(key, Picture{decode(path, size), 0}).first;
            if (pictures.size() > 96) {
                auto old = pictures.end();
                for (auto p = pictures.begin(); p != pictures.end(); ++p)
                    if (p != it && (old == pictures.end() || p->second.used < old->second.used)) old = p;
                if (old != pictures.end()) pictures.erase(old);
            }
        }
        it->second.used = ++uses;
        return it->second.bitmap.Get();
    }
    void paint(ID2D1Bitmap* bitmap, float x, float y, float size, float radius, float alpha = 1) {
        const auto s = bitmap->GetSize();
        ComPtr<ID2D1BitmapBrush> brush;
        if (FAILED(target->CreateBitmapBrush(bitmap, BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP),
            BrushProperties(alpha, Matrix3x2F::Scale(size / s.width, size / s.height) * Matrix3x2F::Translation(x, y)), &brush))) return;
        target->FillRoundedRectangle(RoundedRect(RectF(x, y, x + size, y + size), radius, radius), brush.Get());
    }
    // A cover, or a plain tile until there is one.
    // A small print for tracks with no jacket. The title chooses the palette,
    // sun position and reflection, so the same sleeve follows the track around.
    void sleeve(const std::wstring& title, float x, float y, float side, float radius) {
        unsigned seed = 2166136261u;
        for (auto c : title) seed = (seed ^ unsigned(c)) * 16777619u;
        constexpr unsigned colours[][3] = {
            {0x45223B,0xF86C71,0xFFDC94}, {0x103044,0x35B4BD,0xFFDF98},
            {0x392239,0xDD6284,0xFFAE79}, {0x272844,0x7589D3,0xFFDAB2},
            {0x172E2C,0x609E83,0xFFE5AD}, {0x462334,0xE2724D,0xFFE5AA}
        };
        const auto& c = colours[title.empty() ? 0 : seed % 6];
        box(x,y,side,side,radius,rgb(c[0]));
        const float h = y + side * .59f;
        const float cx = x + side * (title.empty() ? .5f : .38f + float((seed >> 8) % 25) * .01f);
        const float r = side * .262f;
        const bool large = side > 160;
        const int steps = large ? 48 : 9;
        for (int i = 0; i < steps; ++i) {
            float a = float(i) / steps;
            box(x, h - side * .42f * (1-a), side, side * .42f / steps + .6f, 0, rgb(c[1], a*a*.95f));
        }
        ink->SetColor(rgb(c[2]));
        target->FillEllipse(Ellipse(Point2F(cx,h - .055f*side), r,r),ink.Get());
        box(x,h,side,.23f*side,0,rgb(c[0]));
        for (int i = 0; i < (large ? 22 : 6); ++i) {
            seed = seed * 1664525u + 1013904223u;
            float a = float(i) / (large ? 22 : 6);
            float w = side * (.55f - .46f*a) * (.55f + (seed >> 24) / 580.f);
            float dx = side * (float((seed >> 12) & 255) - 128.f) * .00053f;
            box(cx + dx - w/2,h + side * (.013f + a*.32f),w,side*(large ? .008f : .021f),1,rgb(c[2],.93f-a*.86f));
        }
        if (large) {
            for (int i = 0; i < 32; ++i) {
                seed = seed * 1664525u + 1013904223u;
                float z = float(1 + seed % 3);
                box(x+side*(.06f+float(seed>>24)*.0034f),y+side*(.05f+float((seed>>12)&255)*.0008f),z,z,z*.5f,rgb(kText,.68f));
            }
        }
    }
    void cover(const std::wstring& path, const std::wstring& label, float x, float y, float size, float radius, int pixelsWide,
               wchar_t sign = kNote, bool now = false) {
        if (auto* bitmap = picture(path, pixelsWide, now)) { paint(bitmap, x, y, size, radius); return; }
        if (sign == kNote || sign == kDisc || sign == kList) { sleeve(label,x,y,size,radius); return; }
        box(x, y, size, size, radius, rgb(kText, .08f));
        glyph(sign, size > 200 ? icon52 : icon26, x + size / 2, y + size / 2, rgb(kFaint));
    }

    // ---- the background and its colour, from the cover ----
    void accentFrom(const Model& m) {
        static constexpr unsigned kPicked[] = {0, kPink, 0x7CC4FF, 0x86DB8F, 0xF5B95C, 0xE6E7EA};
        if (m.colour > 0 && m.colour < int(std::size(kPicked))) {
            accent = kPicked[m.colour];
            accentArt = L"?";
            toned = accent != kPicked[5];
            return;
        }
        if (m.art == accentArt) return;
        accentArt = m.art;
        accent = kPink;
        toned = coverTone(wic.Get(), m.art, accent);
    }
    // The cover's hue, very dark, falling off into the neutral base. Nothing brighter than the text needs.
    ComPtr<ID2D1LinearGradientBrush> wash, edgeFade;
    unsigned washKey = 0;
    void backdrop(const Model& m, bool hero) {
        target->Clear(rgb(kBase));
        if (!m.tint) return;
        const unsigned key = accent | (hero ? 0x1000000u : 0);
        if (!wash || key != washKey) {
            wash.Reset();
            ComPtr<ID2D1GradientStopCollection> stops;
            const D2D1_GRADIENT_STOP s[] = {{0,rgb(accent,hero ? .28f : .105f)},
                {.58f,rgb(accent,hero ? .08f : .012f)}, {1,rgb(accent,0)}};
            if (SUCCEEDED(target->CreateGradientStopCollection(s,3,&stops)) &&
                SUCCEEDED(target->CreateLinearGradientBrush(LinearGradientBrushProperties(Point2F(0,0),Point2F(132,hero ? 694.f : 420.f)),stops.Get(),&wash)))
                washKey = key;
        }
        if (wash) target->FillRectangle(RectF(0,0,kW,760),wash.Get());
    }
    void signal(float x, float y, bool active) {
        constexpr float levels[] = {9,20,14,24,10};
        for (int i=0;i<5;++i) {
            float h = active ? levels[i] : 4;
            box(x+i*6,y-h/2,3.5f,h,1.75f,rgb(accent));
        }
    }

    // ---- parts ----
    void header(const View& v) {
        std::wstring title;
        if (v.tab == Tab::Playing) {   // what plays, and where it is heard
            const auto& m = v.model;
            const std::wstring to = !m.enabled ? L"Off in the mod menu" : m.output;
            const float half = (kW - 2 * kSide) / 2;
            text(m.nothing || m.source.empty() ? L"ViceWave" : m.source, small19, kSide+40, 34, (to.empty() ? half * 2 : half)-40, 32, rgb(kText));
            signal(kSide,50,m.playing);
            text(to, small19, kSide + half, 34, half, 32, rgb(kDim), DWRITE_TEXT_ALIGNMENT_TRAILING);
            return;
        }
        switch (v.tab) {
            case Tab::Library: title = v.library.size() > 1 ? v.library.back().title : L"Library"; break;
            case Tab::Queue: title = L"Up next"; break;
            case Tab::Lyrics: title = L"Lyrics"; break;
            case Tab::Sources: title = v.settings.empty() ? L"Apps" : v.settings.back().title; break;
            default: break;
        }
        float x = kSide;
        if ((v.tab == Tab::Library && v.library.size() > 1) || (v.tab == Tab::Sources && !v.settings.empty())) {
            text(std::wstring(1, kBack), icon26, x - 4, 40, 28, 48, rgb(kDim));
            x += 32;
        }
        text(title, bold30, x, 40, kW - x - kSide, 48, rgb(kText));
    }

    // The mark for "here".
    void needle(float cx, float cy, float h) { box(cx - 2, cy - h / 2, 4, h, 2, rgb(accent)); }
    void track(float x, float y, float w, float h, float part, D2D1_COLOR_F fill) {
        box(x, y - h / 2, w, h, h / 2, rgb(kText, .16f));
        if (part > 0) box(x, y - h / 2, std::max(h, w * unit(part)), h, h / 2, fill);
    }
    static double place(const Model& m) { return placeOf(m); }

    std::wstring lastJacket, lastTitle;
    double jacketAt = -1, transportAt = -1;
    bool wasPlaying = false, onPlayer = false;
    static float ease(double elapsed) {
        const float u = unit(float(elapsed));
        return 1 - (1-u)*(1-u)*(1-u);
    }
    void playing(const View& v) {
        const auto& m = v.model;
        constexpr float wide = kW - 2 * kSide;
        const float extra = m.onFoot ? 0.f : 1.f;   // in a car there is no output row: the rest takes its room
        const float top = 90 + 12 * extra;
        constexpr float edge = 48, artSize = kW - 2*edge;
        if (!onPlayer || lastJacket != m.art || lastTitle != m.title) {
            lastJacket = m.art;
            lastTitle = m.title;
            jacketAt = onPlayer ? last : last - 1;
        }
        if (!onPlayer || wasPlaying != m.playing) {
            transportAt = onPlayer ? last : last - 1;
            wasPlaying = m.playing;
        }
        onPlayer = true;
        const float reveal = ease((last-jacketAt)/.26);
        const float press = ease((last-transportAt)/.19);
        if (reveal < 1 || press < 1) moving = true;
        const float inset = 9*(1-reveal);
        cover(m.nothing ? L"" : m.art, m.nothing ? L"" : m.title, edge+inset, top+inset, artSize-2*inset, 20, 512, kNote, true);
        if (reveal < 1) box(edge+inset,top+inset,artSize-2*inset,artSize-2*inset,20,rgb(kBase,.55f*(1-reveal)));
        if (m.art.empty() && reveal >= 1) ring(edge + .5f, top + .5f, artSize - 1, artSize - 1, 20, 1, rgb(kText, .10f));

        // The title on one line, or smaller on two when it is long; the artist under it.
        const float base = 604 + 24 * extra;
        const std::wstring title = m.nothing ? L"Nothing playing" : m.title.empty() ? m.source : m.title;
        const std::wstring under = m.nothing ? L"Choose music in Library or Apps" : m.artist;
        const float ty = under.empty() ? base + 16 : base;
        float oneLine = 0;
        if (widthOf(title, bold38) <= wide) text(title, bold38, kSide, ty - 48, wide, 44, rgb(kText));
        else if (auto two = wrapped(title, bold26, wide, oneLine)) {
            two->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, 30, 23);
            two->SetMaxHeight(61);
            oneLine = oneLine > 40 ? 60.f : 30.f;
            const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            ComPtr<IDWriteInlineObject> more;
            write->CreateEllipsisTrimmingSign(bold26.Get(), &more);
            two->SetTrimming(&trim, more.Get());
            ink->SetColor(rgb(kText));
            target->DrawTextLayout(Point2F(kSide, ty - 4 - oneLine), two.Get(), ink.Get(),
                D2D1_DRAW_TEXT_OPTIONS_CLIP | D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        }
        text(under, body22, kSide, base, wide, 28, rgb(kDim));

        const float py = 652 + 32 * extra;
        const bool seeking = v.focusRow == -1;
        const double at = v.scrub >= 0 ? v.scrub : place(m);
        if (!m.nothing && at >= 0 && m.duration > 0) {
            const float part = unit(float(at / m.duration));
            track(kSide, py, wide, seeking ? 10.f : 6.f, part, rgb(accent));
            const float dx = kSide + std::clamp(wide * part, 3.f, wide - 3);
            if (seeking) ring(dx-13,py-13,26,26,13,2,rgb(accent));
            box(dx-7,py-7,14,14,7,rgb(kText));
            text(clockText(at), small19, kSide, py + 12, 120, 24, seeking ? rgb(kText) : rgb(kDim));
            text(clockText(m.duration), small19, kW - kSide - 120, py + 12, 120, 24, rgb(kDim), DWRITE_TEXT_ALIGNMENT_TRAILING);
        }

        // shuffle, previous, play, next, repeat. The pressed-next one is a light disc with a dark sign, wherever it is.
        const float cy = 740 + 40 * extra;
        const struct { wchar_t sign; float x, r; bool shown, on; } keys[] = {
            {kShuffle, kSide + 24, 28, m.local, m.shuffle}, {kPrev, kW / 2 - 104, 32, true, false},
            {m.playing ? kPause : kPlay, kW / 2, 36 + 4*press, true, false}, {kNext, kW / 2 + 104, 32, true, false},
            {kRepeat, kW - kSide - 24, 28, m.local, m.repeating}};
        for (int i = 0; i < 5; ++i) {
            const auto& k = keys[i];
            if (!k.shown) continue;
            const bool here = v.focusRow == 0 && v.focusCol == i, side = i == 0 || i == 4;
            if (here) box(k.x - k.r, cy - k.r, k.r * 2, k.r * 2, k.r, rgb(kText));
            else if (i == 2) box(k.x - k.r, cy - k.r, k.r * 2, k.r * 2, k.r, rgb(kText, .14f));
            glyph(k.sign, side ? icon26 : i == 2 ? icon52 : icon34, k.x, cy, here ? rgb(kBase) : k.on ? rgb(accent) : rgb(side ? kDim : kText));
            if (k.on) box(k.x - 3, cy + k.r + (here ? 4 : -4), 6, 6, 3, rgb(accent));
        }

        // Volume: left and right turn it, A mutes.
        {
            const float vy = 812 + 48 * extra, x = kSide + 44, w = wide - 44 - 52;
            const bool here = v.focusRow == 1, can = m.volume >= 0;
            const auto c = here ? rgb(kText) : rgb(kDim);
            glyph(m.volume == 0 ? kMuted : kVolume, icon26, kSide + 13, vy, c);
            if (can) {
                const float part = m.volume / 100.f;
                track(x, vy, w, here ? 8.f : 4.f, part, here ? rgb(accent) : rgb(kText, .56f));
                if (here) needle(x + std::clamp(w * part, 2.f, w - 2), vy, 28);
                text(std::to_wstring(m.volume), small19, kW - kSide - 48, vy - 14, 48, 28, c, DWRITE_TEXT_ALIGNMENT_TRAILING);
            } else text(L"This app has no volume to set", small19, x, vy - 14, wide - 44, 28, c);
        }

        // Where it plays. In a car it is the car's radio.
        if (m.onFoot) {
            const float oy = 848, h = 48;
            const struct { const wchar_t* name; wchar_t sign; bool on; } spots[] = {
                {L"Phone", kPhone, m.toPhone}, {L"Boombox", kSpeaker, !m.toPhone}, {L"Pick up", 0, false}};
            const int count = m.boombox ? 3 : 2;
            const float gap = 8, w = (wide - gap * (count - 1)) / count;
            for (int i = 0; i < count; ++i) {
                const bool here = v.focusRow == 2 && v.focusCol == i;
                const float x = kSide + i * (w + gap);
                if (!i) box(kSide,oy,wide,h,h/2,rgb(kText,.06f));
                if (here || spots[i].on) box(x, oy, w, h, h/2, here ? rgb(kText) : rgb(kText,.10f));
                const auto c = here ? rgb(kBase) : rgb(spots[i].on ? kText : kDim);
                const float label = widthOf(spots[i].name, small19), sign = spots[i].sign ? 36.f : 0.f, from = x + (w - label - sign) / 2;
                if (sign) glyph(spots[i].sign, icon26, from + 13, oy + h / 2, here ? rgb(kBase) : spots[i].on ? rgb(accent) : rgb(kDim));
                text(spots[i].name, small19, from + sign, oy, label + 8, h, c);
            }
        }
    }

    void miniPlayer(const View& v) {
        const auto& m = v.model;
        box(16, kMiniTop, kW - 32, 80, 12, rgb(kRaised));
        cover(m.art, m.title, 24, kMiniTop + 8, 60, 8, 512, kNote, true);
        const bool named = !m.artist.empty();
        text(m.title.empty() ? m.source : m.title, small19, 100, kMiniTop + (named ? 10.f : 24.f), kW - 100 - 84, 28, rgb(kText));
        text(m.artist, small19, 100, kMiniTop + 38, kW - 100 - 84, 26, rgb(kDim));
        glyph(m.playing ? kPause : kPlay, icon26, kW - 52, kMiniTop + 38, rgb(kText));
        const double at = place(m);
        if (at >= 0 && m.duration > 0) track(24, kMiniTop + 74, kW - 48, 3, float(at / m.duration), rgb(accent));
    }

    void keys(const View& v) {
        const auto one = [&](float x, float y, float w, bool here) {
            box(x + 2, y + 2, w - 4, kKeyH - 4, 8, here ? rgb(kText) : rgb(kText, .08f));
            return here ? rgb(kBase) : rgb(kText);
        };
        const float w = (kW - 32) / 10;
        for (int r = 0; r < 4; ++r) for (int c = 0; c < 10; ++c) {
            const float x = 16 + w * c, y = kKeysTop + kKeyH * r;
            text(std::wstring(1, kKeys[r][c]), bold26, x, y, w, kKeyH, one(x, y, w, v.keyRow == r && v.keyCol == c), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        const float y = kKeysTop + kKeyH * 4;
        auto c = one(16, y, w * 4, v.keyRow == 4 && v.keyCol == 0);
        text(L"Space", body22, 16, y, w * 4, kKeyH, c, DWRITE_TEXT_ALIGNMENT_CENTER);
        c = one(16 + w * 4, y, w * 3, v.keyRow == 4 && v.keyCol == 1);
        glyph(kErase, icon26, 16 + w * 5.5f, y + kKeyH / 2, c);
        c = one(16 + w * 7, y, w * 3, v.keyRow == 4 && v.keyCol == 2);
        text(v.editingSetting >= 0 ? L"Done" : L"Search", body22, 16 + w * 7, y, w * 3, kKeyH, c, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    void searchBox(const View& v, float y, bool here) {
        const bool lit = here || v.keys;
        box(kSide, y + 10, kW - 2 * kSide, 60, 12, rgb(kText, lit ? .14f : .08f));
        if (lit) ring(kSide + 1, y + 11, kW - 2 * kSide - 2, 58, 11, 2, rgb(accent));
        glyph(kSearch, icon26, kSide + 32, y + 40, lit ? rgb(accent) : rgb(kDim));
        const float x = kSide + 60, room = kW - kSide - 20 - x;
        std::wstring shown = v.query;   // its end, when it is too long
        while (shown.size() > 1 && widthOf(shown, bold26) > room - 6) shown.erase(0, IS_HIGH_SURROGATE(shown[0]) ? 2 : 1);
        if (shown.empty()) text(L"Song or artist", bold26, x + (lit ? 8 : 0), y + 10, room, 60, rgb(kFaint));
        else text(shown, bold26, x, y + 10, room, 60, rgb(kText));
        // What to look for: left and right change it.
        float words = 0;
        for (const auto* k : kKinds) words += widthOf(k, small19);
        const float gap = 4, pad = std::max(0.f, (kW - 2 * kSide - gap * 4 - words) / 10);
        float cx = kSide;
        for (int i = 0; i < 5; ++i) {
            const float w = widthOf(kKinds[i], small19) * std::min(1.f,(kW - 2*kSide - gap*4)/std::max(words,1.f)) + pad * 2;
            const bool on = v.kind == i;
            if (on) box(cx, y + 80, w, 40, 20, here ? rgb(kText) : rgb(kText, .16f));
            text(kKinds[i], small19, cx, y + 80, w, 40, on ? (here ? rgb(kBase) : rgb(kText)) : rgb(kDim), DWRITE_TEXT_ALIGNMENT_CENTER);
            cx += w + gap;
        }
        if (lit && std::fmod(last, 1.0) < .6) box(x + (shown.empty() ? 0 : widthOf(shown, bold26)) + 2, y + 26, 3, 28, 1.5f, rgb(accent));
    }

    void tabs(const View& v) {
        static constexpr struct { const wchar_t* name; wchar_t sign; } kAll[kTabs] = {
            {L"Playing", kNote}, {L"Library", kLibrary}, {L"Queue", kList}, {L"Lyrics", kWords}, {L"Apps", kApps}};
        const float w = (kW - 32) / kTabs;
        box(0, kTabsTop, kW, 1, 0, rgb(kText, .08f));
        for (int i = 0; i < kTabs; ++i) {
            const bool here = int(v.tab) == i;
            const float cx = 16 + w * (i + .5f);
            if (here) box(cx - 13, kTabsTop - 1, 26, 3, 1.5f, rgb(accent));
            glyph(kAll[i].sign, icon26, cx, kTabsTop + 30, here ? rgb(accent) : rgb(kFaint));
            text(kAll[i].name, small19, cx - w / 2, kTabsTop + 50, w, 28, here ? rgb(kText) : rgb(kFaint), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }

    static bool category(const Row& r) {
        return r.kind == Kind::AllSongs || r.kind == Kind::Albums || r.kind == Kind::Artists || r.kind == Kind::Playlists;
    }
    static float heightOf(const Row& r) { return r.kind == Kind::Resume ? 140.f : category(r) ? 58.f : r.kind == Kind::Header ? kHeadH : r.kind == Kind::Note ? kNoteH : r.kind == Kind::Setting ? kSettingH : r.kind == Kind::SearchBox ? kBoxH : kRowH; }

    void list(const List& l, const View& v, float bottom, double dt) {
        if (!l.rows) return;
        const auto& rows = *l.rows;
        const float room = bottom - kTop;
        float total = 0, top = 0, high = kRowH;
        for (size_t i = 0; i < rows.size(); ++i) {
            if (int(i) == l.at) { top = total; high = heightOf(rows[i]); }
            total += heightOf(rows[i]);
        }
        const float most = std::max(0.f, total - room);
        float want = scroll;
        if (l.key != listKey) want = std::clamp(top - room * .3f, 0.f, most);
        if (top < want + kRowH) want = top - kRowH;                          // a row of context above and below
        if (top + high > want + room - kRowH) want = top + high - room + kRowH;
        want = std::clamp(want, 0.f, most);
        if (l.key != listKey) { listKey = l.key; scroll = want; }
        else scroll += (want - scroll) * float(1 - std::exp(-dt * 18));
        if (std::abs(want - scroll) < .6f) scroll = want; else moving = true;

        target->PushAxisAlignedClip(RectF(0, kTop - 2, kW, bottom), D2D1_ANTIALIAS_MODE_ALIASED);
        float y = kTop - scroll;
        for (size_t i = 0; i < rows.size(); ++i) {
            const float h = heightOf(rows[i]);
            if (y + h > kTop - 4 && y < bottom) row(rows[i], y, int(i) == l.at, v);
            y += h;
            if (y >= bottom) break;
        }
        target->PopAxisAlignedClip();
        if (bottom >= kMiniTop - 8 && top + high - scroll <= room - 36 && most-scroll > .5f) {
            if (!edgeFade) {
                ComPtr<ID2D1GradientStopCollection> stops;
                const D2D1_GRADIENT_STOP s[] = {{0,rgb(kBase,0)},{1,rgb(kBase)}};
                if (SUCCEEDED(target->CreateGradientStopCollection(s,2,&stops)))
                    target->CreateLinearGradientBrush(LinearGradientBrushProperties(Point2F(0,0),Point2F(0,36)),stops.Get(),&edgeFade);
            }
            if (edgeFade) {
                edgeFade->SetTransform(Matrix3x2F::Translation(0,bottom-36));
                target->FillRectangle(RectF(0,bottom-36,kW,bottom),edgeFade.Get());
            }
        }
        if (most > 0) {   // where you are in a long list
            const float size = std::max(40.f, room * room / total);
            box(kW - 8, kTop + (room - size) * (scroll / most), 3, size, 1.5f, rgb(kText, .24f));
        }
        if (v.fast && l.at >= 0 && l.at < int(rows.size()) && !rows[l.at].title.empty() && rows[l.at].kind != Kind::App) {
            box(kW / 2 - 64, 400, 128, 128, 16, rgb(kRaised));
            text(std::wstring(1, wchar_t(towupper(rows[l.at].title[0]))), letter, kW / 2 - 64, 396, 128, 128, rgb(accent), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }

    void row(const Row& r, float y, bool here, const View& v) {
        const auto& m = v.model;
        if (r.kind == Kind::Resume) {
            box(16,y+2,kW-32,124,18,rgb(accent,here ? .17f : .07f));
            if (here) ring(17,y+3,kW-34,122,17,2,rgb(accent,.85f));
            cover(r.cover,r.title,32,y+18,92,10,120);
            text(L"Continue listening",small19,142,y+15,260,26,rgb(accent));
            text(r.title,bold26,142,y+44,265,34,rgb(kText));
            const auto time = clockText(v.model.resumeTime);
            text(time + (r.sub.empty() ? L"" : L"  ·  " + r.sub),small19,142,y+80,265,28,rgb(kDim));
            box(422,y+40,48,48,24,rgb(kText,here ? 1.f : .12f));
            glyph(kPlay,icon26,447,y+64,here ? rgb(kBase) : rgb(kText));
            return;
        }
        if (category(r)) {
            if (here) { box(16,y+2,kW-32,54,12,rgb(kText,.11f)); needle(18,y+29,24); }
            glyph(r.kind == Kind::AllSongs ? kLibrary : r.kind == Kind::Albums ? kDisc : r.kind == Kind::Artists ? kPeople : kList,icon26,60,y+29,rgb(here ? accent : kDim));
            const float subWidth = std::clamp(widthOf(r.sub, small19) + 12.f, 84.f, 190.f);
            const float subLeft = 434.f - subWidth;
            text(r.title,bold26,104,y,subLeft-116.f,58,rgb(kText));
            text(r.sub,small19,subLeft,y,subWidth,58,rgb(kDim),DWRITE_TEXT_ALIGNMENT_TRAILING);
            glyph(kChevron,icon18,466,y+29,rgb(kFaint));
            return;
        }
        if (r.kind == Kind::Header) { text(r.title, small19, kSide, y + 16, kW - 2 * kSide, 32, rgb(kFaint)); return; }
        if (r.kind == Kind::Note) {
            float h1 = 0, h2 = 0;
            const auto a = wrapped(r.title, bold26, kW - 2 * kSide, h1);
            const auto b = wrapped(r.sub, body22, kW - 2 * kSide, h2);
            ink->SetColor(rgb(kText));
            if (a) target->DrawTextLayout(Point2F(kSide, y + 10), a.Get(), ink.Get());
            ink->SetColor(rgb(kDim));
            if (b) target->DrawTextLayout(Point2F(kSide, y + 16 + h1), b.Get(), ink.Get());
            return;
        }
        if (r.kind == Kind::Setting) { setting(r, y, here, v); return; }
        if (r.kind == Kind::SearchBox) { searchBox(v, y, here); return; }
        if (here) {
            box(16, y + 2, kW - 32, kRowH - 4, 14, rgb(kText,.105f));
            needle(18, y + kRowH / 2, 26);
        }
        const float x = kSide, s = 56, cy = y + kRowH / 2;
        const bool now = r.kind == Kind::Hit ? r.video == m.hitPlaying : r.kind == Kind::Song && r.id >= 0 && r.id == m.songId && m.local;
        wchar_t sign = 0;
        switch (r.kind) {
            case Kind::ShuffleAll: sign = kShuffle; break;
            case Kind::PlayAll: sign = kPlay; break;
            case Kind::Artists: sign = kPeople; break;
            case Kind::Albums: sign = kDisc; break;
            case Kind::Playlists: sign = kList; break;
            case Kind::Local: sign = kFolder; break;
            case Kind::Any: sign = kVolume; break;
            case Kind::Downloads: sign = kLink; break;
            case Kind::Search: case Kind::Past: sign = kSearch; break;
            case Kind::PlayPage: sign = kPlay; break;
            case Kind::SavePage: sign = kDown; break;
            case Kind::ForgetPast: sign = kErase; break;
            case Kind::PhoneKeys: sign = kKeyboard; break;
            case Kind::Paste: case Kind::PastePath: sign = kPaste; break;
            case Kind::PasteList: sign = kList; break;
            case Kind::Settings: sign = kGear; break;
            case Kind::Folder: case Kind::PickFolder: sign = kFolder; break;
            case Kind::FolderUp: sign = kUp; break;
            case Kind::UseFolder: sign = kCheck; break;
            case Kind::Page: {
                static constexpr wchar_t kSigns[] = {kNote, kWords, kHead, kCard, kPalette, kLibrary};
                sign = kSigns[std::clamp(r.id, 0, int(std::size(kSigns)) - 1)];
                break;
            }
            default: break;
        }
        const bool web = r.kind == Kind::Hit, person = r.kind == Kind::Artist || (web && r.what == Hit::What::Artist);
        const Download* d = nullptr;
        if (r.kind == Kind::Download) {
            for (const auto& each : m.downloads) if (each.id == r.id) d = &each;
            sign = !d ? kDown : d->state == Download::State::Done ? kCheck : d->state == Download::State::Failed ? kRetry : kDown;
        }
        const bool lead = r.kind == Kind::ShuffleAll || r.kind == Kind::PlayAll || r.kind == Kind::PlayPage || (r.kind == Kind::SavePage && r.on) || r.kind == Kind::Paste || r.kind == Kind::PasteList || r.kind == Kind::UseFolder;
        if (sign) {
            glyph(sign, icon26, x + s / 2, cy, lead || here ? rgb(accent) : rgb(kDim));
        } else if (r.kind == Kind::App) {
            box(x, y + 12, s, s, 8, rgb(kText, .08f));
            if (auto* icon = picture(r.cover, 64)) paint(icon, x + 10, y + 22, 36, 0);
            else glyph(kApps, icon26, x + s / 2, cy, rgb(kDim));
        } else {
            cover(r.cover, r.title, x, y + 12, s, person ? s / 2 : 8, 120,
                person ? kPeople : r.kind == Kind::Album || (web && r.what == Hit::What::Album) ? kDisc : r.kind == Kind::Playlist || (web && r.what == Hit::What::Playlist) ? kList : kNote);
        }
        float right = kW - 34;
        const bool source = r.kind == Kind::App || r.kind == Kind::Local || r.kind == Kind::Any;
        const bool opens = (web && r.what != Hit::What::Song) || r.kind == Kind::AllSongs || r.kind == Kind::Artists || r.kind == Kind::Albums || r.kind == Kind::Playlists || r.kind == Kind::Artist || r.kind == Kind::Album || r.kind == Kind::Playlist || r.kind == Kind::Downloads || r.kind == Kind::Search ||
            r.kind == Kind::Settings || r.kind == Kind::Page || r.kind == Kind::Folder || r.kind == Kind::PickFolder;
        if (opens) { glyph(kChevron, icon26, right - 8, cy, rgb(kDim)); right -= 32; }
        if (source && r.on) { glyph(kCheck, icon26, right - 10, cy, rgb(accent)); right -= 38; }
        if (now) { signal(right - 26, cy, m.playing); right -= 40; }
        const float tx = x + s + 16;
        const std::wstring under = r.kind == Kind::Downloads ? linkLine(m) : r.sub;
        if (here && d && d->state != Download::State::Done) {   // what A does to it
            const bool again = d->state == Download::State::Failed;
            text(again ? L"Retry" : L"Stop", small19, right - 60, y, 60, kRowH, rgb(accent), DWRITE_TEXT_ALIGNMENT_TRAILING);
            right -= 70;
        }
        if (here && web && !opens && r.video != m.hitLoading) {
            text(!now ? L"Play" : !r.on && v.tab != Tab::Queue ? L"Save" : m.playing ? L"Pause" : L"Play", small19, right - 60, y, 60, kRowH, rgb(accent), DWRITE_TEXT_ALIGNMENT_TRAILING);
            right -= 70;
        }
        if (r.kind == Kind::SavePage && r.on) track(tx, y + kRowH - 8, right - tx, 4, std::max(0, r.id) / 100.f, rgb(accent));
        if (d && d->state == Download::State::Running) track(tx, y + kRowH - 8, right - tx, 3, percentOf(*d) / 100.f, rgb(accent));
        if (r.sub.empty()) text(r.title, bold26, tx, y, right - tx, kRowH, now ? rgb(accent) : rgb(kText));
        else {
            text(r.title, bold26, tx, y + 9, right - tx, 34, now ? rgb(accent) : rgb(kText));
            const bool loud = r.kind == Kind::App && r.id == 1;
            if (loud) box(tx, y + 53, 8, 8, 4, rgb(accent));
            const bool why = (d && d->state == Download::State::Failed) || (r.kind == Kind::Hit && !m.hitFailed.empty() && r.video == m.hitFailed);
            if (why) slide(under, small19, tx, y + 43, right - tx, 28, rgb(kDim));
            else text(under, small19, tx + (loud ? 16 : 0), y + 43, right - tx - (loud ? 16 : 0), 28, rgb(kDim));
        }
    }

    // A setting: its name, and a switch or its value. The picked one shows the way left and right.
    void setting(const Row& r, float y, bool here, const View& v) {
        const auto& m = v.model;
        const Setting* s = settingOf(m, r.id);
        if (!s) return;
        const float cy = y + kSettingH / 2, right = kW - kSide;
        if (here) {
            box(16, y + 2, kW - 32, kSettingH - 4, 12, rgb(kText, .10f));
            needle(18, cy, 28);
        }
        float taken = 60;
        if (s->kind == Setting::Kind::Switch) {
            box(right - 48, cy - 14, 48, 28, 14, s->on ? rgb(accent) : rgb(kText, .16f));
            box(s->on ? right - 24 : right - 44, cy - 10, 20, 20, 10, s->on ? rgb(kBase) : rgb(kDim));
        } else {
            const bool folder = s->kind == Setting::Kind::Folder || s->kind == Setting::Kind::Text;
            const auto& value = v.editingSetting == r.id ? v.settingText : s->value;
            const float most = 232, w = std::min(most, widthOf(value, small19) + 2), side = here || folder ? 26.f : 0.f;
            if (side) glyph(kChevron, icon18, right - 8, cy, here ? rgb(accent) : rgb(kDim));
            text(value, small19, right - side - w, y, w, kSettingH, here ? rgb(kText) : rgb(kDim), DWRITE_TEXT_ALIGNMENT_TRAILING);
            if (here && !folder) glyph(kBack, icon18, right - side - w - 18, cy, rgb(accent));
            taken = side + w + (here && !folder ? 36.f : 12.f);
        }
        text(s->title, body22, kSide, y, right - kSide - taken, kSettingH, rgb(kText));
    }

    void words(const View& v, float bottom, double dt) {
        const auto& m = v.model;
        const float room = bottom - kTop;
        if (!m.lyrics || m.lyrics->empty()) {
            const Row n = m.nothing ? note(L"Nothing playing", L"Lyrics follow the song.")
                : note(L"No lyrics for this one", m.onlineLyrics ? L"Nothing timed was found for it."
                    : m.local ? L"Put an .lrc file beside the song, or switch on Find online in Apps > Settings > Lyrics."
                              : L"Switch on Find online in Apps > Settings > Lyrics.");
            row(n, kTop + 6, false, v);
            return;
        }
        const double at = place(m);
        int now = -1;
        for (size_t i = 0; i < m.lyrics->size() && (*m.lyrics)[i].time <= at; ++i) now = int(i);
        const bool fresh = wordsOf != m.lyrics;
        if (fresh) {   // measured once a song
            wordsOf = m.lyrics;
            lines.clear();
            float y = 0;
            for (const auto& source : *m.lyrics) {
                const auto& t = source.text;
                std::wstring w(t.size() + 1, L'\0');
                w.resize(size_t(std::max(0, MultiByteToWideChar(CP_UTF8, 0, t.data(), int(t.size()), w.data(), int(w.size())))));
                const auto first = w.find_first_not_of(L" \t");
                w = first == std::wstring::npos ? L"\u266A" : w.substr(first);
                float h = 0;
                auto layout = wrapped(w, bold38, kW - 2 * kSide, h);
                h += 22;
                lines.push_back({std::move(layout), y, h});
                y += h;
            }
        }
        const auto& current = lines[size_t(std::max(now, 0))];
        const float want = current.y + current.h / 2 - room * .42f;
        if (fresh) wordScroll = want;
        else wordScroll += (want - wordScroll) * float(1 - std::exp(-dt * 9));
        if (std::abs(want - wordScroll) < .6f) wordScroll = want; else moving = true;
        target->PushAxisAlignedClip(RectF(0, kTop - 2, kW, bottom), D2D1_ANTIALIAS_MODE_ALIASED);
        for (size_t i = 0; i < lines.size(); ++i) {
            const auto& l = lines[i];
            const float ly = kTop + l.y - wordScroll;
            if (!l.layout || ly + l.h < kTop || ly > bottom) continue;
            const float away = float(std::abs(int(i) - now));
            if (int(i)==now) needle(15,ly + (l.h-22)/2,26);
            ink->SetColor(int(i) == now ? rgb(kText) : rgb(kDim, std::max(.38f, .82f - away * .13f)));
            target->DrawTextLayout(Point2F(kSide, ly), l.layout.Get(), ink.Get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        }
        target->PopAxisAlignedClip();
    }
};

// ---- the screen --------------------------------------------------------------------------------------------------------------
Screen::Screen() : renderer(std::make_unique<Renderer>()) {}
Screen::~Screen() = default;

void Screen::open() { openTab(Tab::Playing); }
void Screen::openTab(Tab tab) {
    std::lock_guard<std::mutex> g(lock);
    view.tab = tab;
    view.focusRow = 0;
    view.focusCol = 2;
    view.fast = false;
    view.keys = view.typed = view.jump = false;
    view.editingSetting = -1;
    view.settingText.clear();
    if (view.library.size() > 1) view.library.resize(1);
    view.settings.clear();
}
void Screen::turnTab(int dir) {
    std::lock_guard<std::mutex> g(lock);
    if (view.editingSetting >= 0) { view.editingSetting = -1; view.settingText.clear(); view.keys = view.typed = false; }
    view.tab = Tab((int(view.tab) + dir + kTabs) % kTabs);
    view.fast = false;
}
// The song jumps once, when the bar has been left alone for a moment, not at every step on the way.
bool Screen::settle(unsigned long long now, Action& action) {
    std::lock_guard<std::mutex> g(lock);
    if (view.scrub < 0 || view.scrubSent || now < view.scrubAt + 350) return false;
    view.scrubSent = GetTickCount64();
    action = {};
    action.act = Act::Seek;
    action.seconds = view.scrub;
    return true;
}
Tab Screen::tab() { std::lock_guard<std::mutex> g(lock); return view.tab; }
bool Screen::moving() const { return renderer->moving; }
std::string Screen::error() const { return renderer->error; }

void Screen::buildLibrary() {
    auto& stack = view.library;
    if (stack.empty()) stack.push_back({L"Library", nullptr, 0, nextKey++});
    replaceRows(stack[0], rootRows(view.model));
    // A rescan can replace every id while an artist, album or playlist is still open.
    Rows groups;
    for (size_t i = 1; i < stack.size(); ++i) {
        auto& l = stack[i];
        if (l.group == Kind::Note) continue;
        const bool playlists = l.group == Kind::Playlists;
        const bool albums = l.group == Kind::Albums;
        if (l.group == Kind::AllSongs) {
            std::vector<int> ids;
            if (view.model.songs) for (const auto& song : *view.model.songs) ids.push_back(song.id);
            replaceRows(l, songsOf(view.model, ids, false));
            continue;
        }
        if (!groups) groups = playlists ? playlistRows(view.model) : groupRows(view.model, albums);
        if (!view.model.folderSet || groups->empty()) { stack.resize(i); break; }
        if (l.groupName.empty()) { replaceRows(l, groups); continue; }
        const auto it = std::find_if(groups->begin(), groups->end(), [&](const Row& r) {
            return _wcsicmp((playlists ? r.folder : r.title).c_str(), l.groupName.c_str()) == 0;
        });
        if (it == groups->end()) { stack.resize(i); break; }
        l.title = it->title;
        replaceRows(l, playlists ? playlistSongs(view.model, *it->songs) : songsOf(view.model, *it->songs, albums));
    }
}
void Screen::showDownloads() {
    auto& stack = view.library;
    if (stack.empty()) buildLibrary();
    if (stack.size() < 2 || !stack[1].downloads) {
        stack.resize(1);
        stack.push_back({L"Add a link", nullptr, 0, nextKey++, true});
    }
    replaceRows(stack[1], downloadRows(view.model));
}
void Screen::showSearch() {
    auto& stack = view.library;
    if (stack.empty()) buildLibrary();
    if (stack.size() < 2 || !stack[1].search) {
        stack.resize(1);
        List l{L"Search YouTube", nullptr, 0, nextKey++};
        l.search = true;
        stack.push_back(std::move(l));
    }
    replaceRows(stack[1], searchRows(view.model, view.query, view.kind));
}
void Screen::openWeb(const std::wstring& id, const std::wstring& title) {
    auto& stack = view.library;
    List l{title, nullptr, 0, nextKey++};
    l.web = id;
    stack.push_back(std::move(l));
    if (stack.size() > 12) stack.erase(stack.begin() + 2);   // from artist to artist
    buildWeb();
}
void Screen::buildWeb() {
    for (auto& l : view.library) if (!l.web.empty()) {
        const bool waited = l.rows && l.rows->size() == 1;
        replaceRows(l, webRows(view.model, l.web));
        if (waited) l.at = firstPick(*l.rows);
    }
}
bool Screen::onRow(Kind kind) const {
    if (view.tab != Tab::Library || view.library.empty() || !view.library.back().search) return false;
    const auto& l = view.library.back();
    return l.rows && l.at >= 0 && l.at < int(l.rows->size()) && (*l.rows)[l.at].kind == kind;
}
bool Screen::writing() const { return view.editingSetting >= 0 || onRow(Kind::SearchBox) || (view.keys && view.tab == Tab::Library && !view.library.empty() && view.library.back().search); }
bool Screen::typing() { std::lock_guard<std::mutex> g(lock); return writing() || onRow(Kind::PhoneKeys); }
void Screen::add(const std::wstring& text) {
    auto& buffer = view.editingSetting >= 0 ? view.settingText : view.query;
    for (wchar_t c : text) if (c >= 32 && buffer.size() < kLongestQuery && !(c == L' ' && buffer.empty())) buffer += c;
}
void Screen::type(const std::wstring& text) {
    std::lock_guard<std::mutex> g(lock);
    if (onRow(Kind::PhoneKeys)) view.library.back().at = 0;   // typed there: it goes into the box above
    if (!writing()) return;
    add(text);
    view.typed = true;
    if (view.editingSetting < 0) showSearch();
}
std::wstring Screen::picked() {
    std::lock_guard<std::mutex> g(lock);
    if (view.tab != Tab::Library || view.library.empty() || view.keys) return {};
    const auto& l = view.library.back();
    if (!l.rows || l.at < 0 || l.at >= int(l.rows->size()) || (*l.rows)[l.at].what != Hit::What::Song) return {};
    return (*l.rows)[l.at].video;
}
void Screen::openDownloads() {
    std::lock_guard<std::mutex> g(lock);
    view.tab = Tab::Library;
    view.fast = false;
    showDownloads();
    view.library[1].at = 0;
}
void Screen::buildQueue() {
    const auto& m = view.model;
    std::vector<Row> rows;
    if (m.local && m.online && !m.online->empty()) {
        rows.push_back(head(L"Now playing"));
        for (size_t i = 0; i < m.online->size() && i < 150; ++i) {
            if (i == 1) rows.push_back(head(m.onlineName.empty() ? L"Next" : L"Next  " + m.onlineName));
            rows.push_back(hitRow(m, (*m.online)[i]));
        }
    } else if (!m.local) rows.push_back(note(L"The app has its own queue", L"This list is for Local Files. Next and Previous still work."));
    else if (!m.queue || m.queue->empty() || !m.songs) rows.push_back(note(L"Nothing queued", L"Pick a song in Library."));
    else {
        std::map<int, const Song*> byId;
        for (const auto& s : *m.songs) byId[s.id] = &s;
        const int from = std::max(0, m.queueAt), to = std::min(int(m.queue->size()), from + 150);
        for (int i = from; i < to; ++i) {
            const auto it = byId.find((*m.queue)[i]);
            Song guest{(*m.queue)[i], m.title, m.artist, L"", m.art, m.duration};   // from the search: it isn't in the library
            if (it == byId.end() && i != m.queueAt) continue;
            if (i == from && m.queueAt >= 0) rows.push_back(head(L"Now playing"));
            if (i == from + (m.queueAt >= 0 ? 1 : 0)) rows.push_back(head(m.queueScoped ? L"Next from your pick" : m.shuffle ? L"Next, shuffled" : L"Next"));
            rows.push_back(songRow(it == byId.end() ? guest : *it->second));
        }
    }
    if (!view.queue.key) view.queue.key = nextKey++;
    replaceRows(view.queue, share(std::move(rows)));
}
void Screen::buildSettings() {
    for (auto& l : view.settings) {
        // A folder that was read stays as it was while another is on the screen.
        if (!l.path.empty() && l.rows && l.at >= 0 && (!view.model.folder || view.model.folder->path != l.path)) continue;
        replaceRows(l, !l.path.empty() ? folderRows(view.model, l.path) : l.page >= 0 ? settingRows(view.model, l.page) : pageRows(view.model));
    }
}
void Screen::openSettings(int page) {
    List l;
    l.title = page < 0 ? L"Settings" : page < int(view.model.pages.size()) ? view.model.pages[page] : L"";
    l.key = nextKey++;
    l.page = page;
    view.settings.push_back(std::move(l));
    buildSettings();
}
void Screen::openFolder(const std::wstring& path, Action& action) {
    List l;
    l.title = leaf(path);
    l.key = nextKey++;
    l.path = path;
    view.settings.push_back(std::move(l));
    if (view.settings.size() > 24) view.settings.erase(view.settings.begin() + 2);   // round and round
    buildSettings();
    action.act = Act::Browse;
    action.exe = path;
}
bool Screen::showFolder(const std::wstring& path, Action& action) {
    std::lock_guard<std::mutex> g(lock);
    if (view.settings.empty() || view.settings.back().path.empty()) return false;
    openFolder(path, action);
    return true;
}
void Screen::buildSources() {
    const auto& m = view.model;
    std::vector<Row> rows;
    if (!m.pages.empty()) rows.push_back(plain(Kind::Settings, L"Settings", L"Music folder, lyrics, headphones, looks"));
    rows.push_back(head(L"Play from"));
    Row local = plain(Kind::Local, L"Local Files", !m.folderSet ? L"No music folder yet" :
        m.songs && !m.songs->empty() ? counted(m.songs->size(), L"song", L"songs") : L"Your music folder");
    local.on = m.local;
    rows.push_back(std::move(local));
    Row any = plain(Kind::Any, L"Any music app", L"Follows whatever is playing");
    any.on = !m.local && m.app.empty();
    rows.push_back(std::move(any));
    rows.push_back(head(L"Open on this PC"));
    for (const auto& a : m.apps) {
        Row r = plain(Kind::App, a.label, a.active ? L"Making sound" : L"Quiet");
        r.id = a.active ? 1 : 0;
        r.cover = a.path;
        r.on = !m.app.empty() && _wcsicmp(a.exe.c_str(), m.app.c_str()) == 0;
        rows.push_back(std::move(r));
    }
    if (m.apps.empty()) rows.push_back(note(L"No app has sound open", L"Start Spotify, a browser video or any player and it shows up here."));
    if (!view.sources.key) view.sources.key = nextKey++;
    // An app's row is found again by its name, whether or not it is making sound now.
    const Row was = view.sources.rows && view.sources.at >= 0 && view.sources.at < int(view.sources.rows->size()) ? (*view.sources.rows)[view.sources.at] : Row{};
    replaceRows(view.sources, share(std::move(rows)));
    for (size_t i = 0; i < view.sources.rows->size(); ++i) {
        const auto& r = (*view.sources.rows)[i];
        if (r.selectable() && r.kind == was.kind && r.title == was.title) view.sources.at = int(i);
    }
}

void Screen::setModel(Model model) {
    std::sort(model.apps.begin(), model.apps.end(), [](const App& a, const App& b) { return before(a.label, b.label); });
    std::lock_guard<std::mutex> g(lock);
    const auto& old = view.model;
    if (view.scrub >= 0) {   // the bar stays where it was put until the song has got there
        const bool other = model.title != old.title || std::abs(model.duration - old.duration) > 1;
        const auto sent = view.scrubSent;
        if (other || !canSeek(model) || (sent && ((model.stamp > sent && std::abs(placeOf(model) - view.scrub) < 3) || GetTickCount64() - sent > 1500)))
            view.scrub = -1;
    }
    const bool libraryPreferences = model.showAllSongs != old.showAllSongs || model.showArtists != old.showArtists || model.showAlbums != old.showAlbums || model.showPlaylists != old.showPlaylists || model.playlistsInLibrary != old.playlistsInLibrary;
    const bool library = view.library.empty() || model.songs != old.songs || model.resumeId != old.resumeId || model.resumeFolder != old.resumeFolder || model.folderSet != old.folderSet || model.scanning != old.scanning || libraryPreferences;
    const bool found = old.searching && !model.searching && model.hits && !model.hits->empty();
    const bool queue = !view.queue.rows || model.online || old.online || model.title != old.title || library || model.queue != old.queue || model.queueAt != old.queueAt || model.local != old.local ||
        model.shuffle != old.shuffle || model.queueScoped != old.queueScoped;
    view.model = std::move(model);
    if (libraryPreferences && !view.library.empty()) view.library.resize(1);
    if (view.focusRow == -1 && !canSeek(view.model)) view.focusRow = 0;
    if (!view.model.local && view.focusRow == 0) view.focusCol = std::clamp(view.focusCol, 1, 3);
    if (view.focusRow == 2 && !view.model.boombox && view.model.onFoot) view.focusCol = std::min(view.focusCol, 1);
    if (view.focusRow == 2 && !view.model.onFoot) { view.focusRow = 0; view.focusCol = 2; }
    if (library) buildLibrary();
    if (view.library.size() > 1 && view.library[1].downloads) showDownloads();
    if (view.library.size() > 1 && view.library[1].search) {
        showSearch();
        auto& l = view.library[1];
        if (found && l.at == 0 && !view.keys && view.jump) {   // on to the first result
            for (size_t i = 0; i < l.rows->size(); ++i) if ((*l.rows)[i].kind == Kind::Hit) { l.at = int(i); break; }
            view.jump = false;
        }
    }
    buildWeb();
    if (queue) buildQueue();
    buildSources();
    buildSettings();
}

bool Screen::key(Key k, bool repeating, Action& action, bool pad) {
    std::lock_guard<std::mutex> g(lock);
    action = {};
    auto& v = view;
    const auto& m = v.model;
    v.fast = false;
    const auto turn = [&](int dir) {
        const int next = int(v.tab) + dir;
        if (repeating || next < 0 || next >= kTabs) return;   // holding a direction never flies past a tab
        v.settings.clear();
        v.tab = Tab(next);
        v.focusRow = 0;
        v.focusCol = 2;
        if (v.tab == Tab::Queue && v.queue.rows) v.queue.at = firstPick(*v.queue.rows);
    };
    if (writing()) {
        auto& buffer = v.editingSetting >= 0 ? v.settingText : v.query;
        const bool editing = v.editingSetting >= 0;
        const auto erase = [&] {
            if (buffer.empty()) return;
            buffer.pop_back();
            if (!buffer.empty() && IS_HIGH_SURROGATE(buffer.back())) buffer.pop_back();
        };
        const auto go = [&] {
            while (!buffer.empty() && buffer.back() == L' ') buffer.pop_back();
            if (editing) {
                action.act = Act::SetText;
                action.id = v.editingSetting;
                action.exe = buffer;
                v.editingSetting = -1;
                v.keys = v.typed = false;
                v.settingText.clear();
                return;
            }
            if (buffer.empty()) return;
            v.keys = false;
            v.jump = true;
            v.library.back().at = 0;
            action.act = Act::Search;
            action.exe = v.query;
            action.id = v.kind;
        };
        if (!editing && !v.keys && (k == Key::Left || k == Key::Right)) {   // songs, videos, albums...
            const int next = std::clamp(v.kind + (k == Key::Left ? -1 : 1), 0, 4);
            if (repeating || next == v.kind) return true;
            v.kind = next;
            v.jump = false;
            if (!v.query.empty()) { action.act = Act::Search; action.exe = v.query; action.id = v.kind; }
            return true;
        }
        if (k == Key::Back && !pad && (!buffer.empty() || repeating)) { erase(); if (!editing) showSearch(); return true; }   // the keyboard's Backspace
        if (k == Key::Ok && !pad && (!v.keys || v.typed)) { if (!repeating) go(); return true; }
        if (v.keys) {
            if (k != Key::Back) v.typed = false;
            const int cols = v.keyRow == 4 ? 3 : 10;
            switch (k) {
                case Key::Left: v.keyCol = (v.keyCol + cols - 1) % cols; break;
                case Key::Right: v.keyCol = (v.keyCol + 1) % cols; break;
                case Key::Up:
                    if (v.keyRow == 4) v.keyCol = v.keyCol == 0 ? 1 : v.keyCol == 1 ? 5 : 8;
                    v.keyRow = std::max(0, v.keyRow - 1);
                    break;
                case Key::Down:
                    if (v.keyRow == 3) v.keyCol = v.keyCol < 4 ? 0 : v.keyCol < 7 ? 1 : 2;
                    v.keyRow = std::min(4, v.keyRow + 1);
                    break;
                case Key::Back:
                    v.keys = false;
                    if (editing) { v.editingSetting = -1; v.settingText.clear(); v.typed = false; }
                    break;
                case Key::Ok:
                    if (repeating) break;
                    if (v.keyRow < 4) add(std::wstring(1, kKeys[v.keyRow][v.keyCol]));
                    else if (v.keyCol == 0) add(L" ");
                    else if (v.keyCol == 1) erase();
                    else go();
                    if (!editing) showSearch();
                    break;
            }
            return true;
        }
        if (k == Key::Ok) { if (!repeating) v.keys = true, v.typed = false; return true; }
    }
    if (v.tab == Tab::Playing && v.focusRow == -1 && (k == Key::Left || k == Key::Right)) {
        v.scrubHeld = repeating ? v.scrubHeld + 1 : 0;         // held, it moves faster and faster
        const double by = !repeating ? m.seekStep : v.scrubHeld < 12 ? 5 : v.scrubHeld < 30 ? 10 : std::max(15., m.duration / 60);
        const double from = v.scrub >= 0 ? v.scrub : placeOf(m);
        v.scrub = std::clamp(from + (k == Key::Left ? -by : by), 0., std::max(0., m.duration - 1));
        v.scrubAt = GetTickCount64();
        v.scrubSent = 0;
        return true;
    }
    if (v.tab == Tab::Playing) {
        switch (k) {
            case Key::Up: case Key::Down: {
                const int last = m.onFoot ? 2 : 1;
                const int next = std::clamp(v.focusRow + (k == Key::Up ? -1 : 1), canSeek(m) ? -1 : 0, last);
                if (next == v.focusRow) return true;
                if (next == 2) v.focusCol = m.toPhone ? 0 : 1;             // the one in use
                else v.focusCol = 2;                                       // play
                v.focusRow = next;
                return true;
            }
            case Key::Left:
                if (v.focusRow == 1) { action.act = Act::Quieter; return true; }   // held, it keeps turning
                if (v.focusCol == (v.focusRow == 0 && !m.local ? 1 : 0)) turn(-1); else --v.focusCol;
                return true;
            case Key::Right:
                if (v.focusRow == 1) { action.act = Act::Louder; return true; }
                if (v.focusCol >= (v.focusRow == 2 ? (m.boombox ? 2 : 1) : m.local ? 4 : 3)) turn(1); else ++v.focusCol;
                return true;
            case Key::Back: return false;
            case Key::Ok: break;
        }
        static constexpr Act kActs[3][5] = {{Act::Shuffle, Act::Previous, Act::Toggle, Act::Next, Act::Repeat},
            {Act::Mute, Act::Mute, Act::Mute, Act::Mute, Act::Mute}, {Act::OnPhone, Act::OnBoombox, Act::Boombox, Act::Boombox, Act::Boombox}};
        if (v.focusRow == -1) { if (!repeating) action.act = Act::Toggle; return true; }
        if (!repeating) action.act = kActs[std::clamp(v.focusRow, 0, 2)][std::clamp(v.focusCol, 0, 4)];
        return true;
    }
    // On a settings page left and right change the setting, so they don't turn the tabs there.
    if ((k == Key::Left || k == Key::Right) && v.tab == Tab::Sources && v.settings.size() > 1) {
        const List& l = v.settings.back();
        if (!l.rows || l.at < 0 || l.at >= int(l.rows->size()) || (*l.rows)[l.at].kind != Kind::Setting) return true;
        const Setting* s = settingOf(m, (*l.rows)[l.at].id);
        if (!s || s->kind == Setting::Kind::Folder || s->kind == Setting::Kind::Text || (repeating && s->kind == Setting::Kind::Switch)) return true;
        action.act = Act::Set;
        action.id = s->id;
        action.dir = k == Key::Left ? -1 : 1;
        return true;
    }
    if (k == Key::Left) { turn(-1); return true; }
    if (k == Key::Right) { turn(1); return true; }
    if (v.tab == Tab::Lyrics) {
        if (k == Key::Back) { v.tab = Tab::Playing; v.focusRow = 0; v.focusCol = 2; }
        else if (k == Key::Ok && !repeating) action.act = Act::Toggle;
        return true;
    }
    // Bumpers can reach Library before the first model update on a freshly opened phone.
    if (v.tab == Tab::Library && v.library.empty()) buildLibrary();
    List& l = v.tab == Tab::Library ? v.library.back() : v.tab == Tab::Queue ? v.queue : v.settings.empty() ? v.sources : v.settings.back();
    if (k == Key::Back) {
        if (v.tab == Tab::Sources && !v.settings.empty()) {
            v.settings.pop_back();
            if (!v.settings.empty() && !v.settings.back().path.empty()) { action.act = Act::Browse; action.exe = v.settings.back().path; }
            return true;
        }
        if (v.tab == Tab::Library && v.library.size() > 1) v.library.pop_back();
        else { v.tab = Tab::Playing; v.focusRow = 0; v.focusCol = 2; }
        return true;
    }
    if (!l.rows || l.at < 0 || l.at >= int(l.rows->size())) return true;
    if (k == Key::Up || k == Key::Down) {
        const int dir = k == Key::Up ? -1 : 1;
        const int stride = repeating && l.rows->size() > 80 ? 4 : 1;   // long lists speed up while held
        for (int i = 0; i < stride; ++i) l.at = step(*l.rows, l.at, dir);
        v.fast = stride > 1;
        return true;
    }
    if (repeating) return true;
    const Row r = (*l.rows)[l.at];
    switch (r.kind) {
        case Kind::Resume:
            action = {Act::PlaySong, r.songs ? -1 : r.id, r.songs ? *r.songs : std::vector<int>{}, r.folder};
            break;
        case Kind::ShuffleAll: action = {Act::PlaySong, -1, {}, {}}; break;
        case Kind::PlayAll: action = {Act::PlaySong, -1, *r.songs, l.group == Kind::Playlists ? l.groupName : L""}; break;
        case Kind::AllSongs: {
            std::vector<int> ids;
            if (m.songs) for (const auto& song : *m.songs) ids.push_back(song.id);
            List detail{r.title, songsOf(m, ids, false), 0, nextKey++};
            detail.group = Kind::AllSongs;
            v.library.push_back(std::move(detail));
            break;
        }
        case Kind::Song:
            if (v.tab == Tab::Queue) action = {Act::PlayQueued, r.id, {}, {}};
            else action = {Act::PlaySong, r.id, r.songs ? *r.songs : std::vector<int>{}, l.group == Kind::Playlists ? l.groupName : L""};
            break;
        case Kind::Settings: openSettings(-1); break;
        case Kind::Page: openSettings(r.id); break;
        case Kind::PickFolder:
            v.tab = Tab::Sources;
            v.settings.clear();
            openSettings(-1);
            openSettings(0);
            openFolder(m.folderPath.empty() ? L"PC" : m.folderPath, action);
            break;
        case Kind::Setting: {
            const Setting* s = settingOf(m, r.id);
            if (s && s->kind == Setting::Kind::Folder) { openFolder(m.folderPath.empty() ? L"PC" : m.folderPath, action); break; }
            if (s && s->kind == Setting::Kind::Text) {
                v.editingSetting = s->id;
                v.settingText = s->value;
                v.keys = true;
                v.typed = false;
                v.keyRow = 1;
                v.keyCol = 0;
                break;
            }
            action.act = Act::Set;
            action.id = r.id;
            break;
        }
        case Kind::Folder: case Kind::FolderUp: openFolder(r.cover, action); break;
        case Kind::PastePath: action.act = Act::PastePath; break;
        case Kind::UseFolder:
            action.act = Act::UseFolder;
            action.exe = r.cover;
            while (!v.settings.empty() && !v.settings.back().path.empty()) v.settings.pop_back();
            break;
        case Kind::Search: showSearch(); break;
        case Kind::PhoneKeys: v.library.back().at = 0; v.keys = true; v.typed = false; v.keyRow = 1; v.keyCol = 0; break;
        case Kind::PlayPage: action.act = Act::PlayPage; action.exe = v.library.back().web; break;
        case Kind::SavePage: if (r.on) break; action.act = Act::SavePage; action.exe = v.library.back().web; break;
        case Kind::ForgetPast: action.act = Act::ForgetPast; break;
        case Kind::Past:
            v.query = r.title;
            v.jump = true;
            v.library.back().at = 0;
            action.act = Act::Search;
            action.exe = v.query;
            action.id = v.kind;
            showSearch();
            break;
        case Kind::Hit:
            action.exe = r.video;
            if (r.what != Hit::What::Song) { openWeb(r.video, r.title); action.act = Act::OpenPage; break; }
            action.page = v.tab == Tab::Queue ? L"queue" : v.library.back().web;
            if (v.tab == Tab::Queue && r.video == m.hitPlaying) { action.act = Act::Toggle; break; }
            action.act = r.video == m.hitLoading ? Act::None : r.video != m.hitPlaying ? Act::PlayHit : r.on ? Act::Toggle : Act::SaveHit;
            break;
        case Kind::Downloads: showDownloads(); break;
        case Kind::Paste: action.act = Act::Paste; break;
        case Kind::PasteList: action.act = Act::PasteList; break;
        case Kind::Download: action.act = Act::Download; action.id = r.id; break;
        case Kind::Artists: case Kind::Albums: case Kind::Playlists: {
            auto rows = r.kind == Kind::Playlists ? playlistRows(m) : groupRows(m, r.kind == Kind::Albums);
            List groups{r.title, rows, 0, nextKey++};
            groups.group = r.kind;
            v.library.push_back(std::move(groups));
            break;
        }
        case Kind::Artist: case Kind::Album: case Kind::Playlist: {
            auto rows = r.kind == Kind::Playlist ? playlistSongs(m, *r.songs) : songsOf(m, *r.songs, r.kind == Kind::Album);
            List detail{r.title, rows, 0, nextKey++};
            detail.group = r.kind == Kind::Playlist && l.group == Kind::Note ? Kind::Playlists : l.group;
            detail.groupName = r.kind == Kind::Playlist ? r.folder : r.title;
            v.library.push_back(std::move(detail));
            break;
        }
        case Kind::Local: action.act = Act::UseLocal; break;
        case Kind::Any: action.act = Act::UseAny; break;
        case Kind::App:
            for (const auto& a : m.apps) if (a.label == r.title && a.path == r.cover) { action.act = Act::UseApp; action.exe = a.exe; }
            break;
        default: break;
    }
    return true;
}

const uint32_t* Screen::render(double seconds) {
    View copy;
    { std::lock_guard<std::mutex> g(lock); copy = view; }
    return renderer->draw(copy, seconds);
}
const uint32_t* Screen::renderName() { return renderer->drawName(); }

}  // namespace phone_ui
