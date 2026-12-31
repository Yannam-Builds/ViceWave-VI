#pragma once
// Links pasted into the phone app: YouTube ones queue up and download into the music folder one after another (the same
// importer the mod menu uses); Spotify ones play in Spotifast. Script thread only.
#include <windows.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cwctype>
#include <string>
#include <vector>
#include "online_import.h"

namespace downloads {

enum class State { Waiting, Running, Done, Failed };
struct Item {
    int id = 0;
    std::wstring url, title, note;
    State state = State::Waiting;
    int percent = -1;            // -1: not known yet
    bool playlist = false;       // all of it
    int at = 0, of = 0;          // which of its songs is downloading
    std::wstring list;           // its name
};
inline std::vector<Item> items;  // newest first
inline int nextId = 1;
inline int running = 0;          // the item the importer is on, 0 for none

inline std::wstring trimmed(std::wstring s) {
    const auto from = s.find_first_not_of(L" \t\r\n\"<");
    if (from == std::wstring::npos) return {};
    const auto to = s.find_first_of(L" \t\r\n\"<>", from);   // only the first word of what was copied
    return s.substr(from, to == std::wstring::npos ? to : to - from);
}
// A copied folder: the whole first line (paths have spaces), without the quotes "Copy as path" puts around it.
inline std::wstring copiedPath(std::wstring s) {
    const auto from = s.find_first_not_of(L" \t\r\n\"");
    if (from == std::wstring::npos) return {};
    s = s.substr(from);
    s.resize(std::min(s.size(), s.find_first_of(L"\r\n\"")));
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t')) s.pop_back();
    return s;
}
// https://open.spotify.com/track/<id>?si=... or spotify:track:<id>, as spotify:track:<id>. Empty when it is neither.
inline std::wstring spotifyUri(const std::wstring& link) {
    std::wstring rest;
    wchar_t between = L'/';
    if (link.rfind(L"spotify:", 0) == 0) { rest = link.substr(8); between = L':'; }
    else if (link.rfind(L"https://open.spotify.com/", 0) == 0) {
        rest = link.substr(25);
        if (rest.rfind(L"intl-", 0) == 0) {
            const auto slash = rest.find(L'/');
            rest = slash == std::wstring::npos ? std::wstring{} : rest.substr(slash + 1);
        }
    } else return {};
    const auto split = rest.find(between);
    if (split == std::wstring::npos) return {};
    const auto kind = rest.substr(0, split);
    auto id = rest.substr(split + 1);
    id = id.substr(0, id.find_first_of(L"?#/"));
    const bool known = kind == L"track" || kind == L"album" || kind == L"playlist" || kind == L"artist";
    if (!known || id.size() != 22 || !std::all_of(id.begin(), id.end(), [](wchar_t c) { return c < 128 && iswalnum(c); })) return {};
    return L"spotify:" + kind + L":" + id;
}
// Playlist pages; a song opened from a playlist is one song.
inline bool playlistLink(const std::wstring& url) { return url.find(L"/playlist?") != std::wstring::npos; }
// Any link with a playlist in it, a song opened from one too.
inline bool hasPlaylist(const std::wstring& url) {
    for (const wchar_t* key : {L"?list=", L"&list="}) {
        const auto at = url.find(key);
        if (at != std::wstring::npos && at + 6 < url.size() && url[at + 6] != L'&') return true;
    }
    return false;
}

inline std::wstring copiedText() {
    std::wstring out;
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return out;
    bool opened = false;
    for (int i = 0; i < 5 && !(opened = OpenClipboard(nullptr) != FALSE); ++i) Sleep(2);   // another program has it for a moment
    if (!opened) return out;
    if (const HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* text = static_cast<const wchar_t*>(GlobalLock(data))) {
            const size_t most = std::min<size_t>(GlobalSize(data) / sizeof(wchar_t), 4096);
            out.assign(text, wcsnlen(text, most));
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    return out;
}

// The menu's text box keeps only the first 40 characters of a link. When what it kept is how the copied link starts, the
// copied one is what was meant.
inline std::wstring uncut(const std::wstring& typed, const std::wstring& copied) {
    const bool cut = typed.size() >= 24 && copied.size() > typed.size() && copied.compare(0, typed.size(), typed) == 0;
    return cut && online_import::supportedUrl(copied) ? copied : typed;
}

// A folder cut the same way: the copied one, when it's a real folder and what the box kept isn't.
inline std::wstring uncutFolder(const std::wstring& typed, const std::wstring& copied) {
    const auto real = [](const std::wstring& path) {
        const DWORD a = GetFileAttributesW(path.c_str());
        return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
    };
    const bool cut = typed.size() >= 24 && copied.size() > typed.size() && _wcsnicmp(copied.c_str(), typed.c_str(), typed.size()) == 0;
    return cut && !real(typed) && real(copied) ? copied : typed;
}

inline Item* find(int id) {
    const auto it = std::find_if(items.begin(), items.end(), [&](const Item& i) { return i.id == id; });
    return it == items.end() ? nullptr : &*it;
}
inline bool pending() {
    return std::any_of(items.begin(), items.end(), [](const Item& i) { return i.state == State::Waiting || i.state == State::Running; });
}
// False when it is in the list already, waiting or running.
inline bool add(const std::wstring& url, bool whole = false) {
    whole = whole || playlistLink(url);
    for (const auto& i : items) if (i.url == url && i.playlist == whole && (i.state == State::Waiting || i.state == State::Running)) return false;
    items.erase(std::remove_if(items.begin(), items.end(), [&](const Item& i) { return i.url == url && i.playlist == whole; }), items.end());
    Item item;
    item.id = nextId++;
    item.url = url;
    item.playlist = whole;
    items.insert(items.begin(), item);
    for (size_t i = items.size(); i-- > 0 && items.size() > 40;)   // the oldest finished ones go
        if (items[i].state == State::Done || items[i].state == State::Failed) items.erase(items.begin() + i);
    return true;
}
// What isn't finished, a line each, the oldest first; restore() puts it back after a restart. Songs that were saved
// already are skipped then, so a list goes on where it stopped.
inline std::string unfinished() {
    std::string out;
    for (size_t i = items.size(); i-- > 0;) {
        if (items[i].state != State::Waiting && items[i].state != State::Running) continue;
        out += items[i].playlist ? "list " : "song ";
        for (const wchar_t c : items[i].url) out += static_cast<char>(c);   // supportedUrl: plain ASCII
        out += '\n';
    }
    return out;
}
inline void restore(const std::string& text) {
    for (size_t from = 0; from < text.size();) {
        auto end = text.find('\n', from);
        if (end == std::string::npos) end = text.size();
        auto line = text.substr(from, end - from);
        from = end + 1;
        while (!line.empty() && line.back() == '\r') line.pop_back();
        const bool list = line.compare(0, 5, "list ") == 0;
        if (!list && line.compare(0, 5, "song ") != 0) continue;
        std::wstring url;
        for (size_t i = 5; i < line.size(); ++i) url += static_cast<wchar_t>(static_cast<unsigned char>(line[i]));
        if (online_import::supportedUrl(url)) add(url, list);
    }
}
// Waiting or running: stopped and gone. Failed: tried again.
inline void press(int id) {
    Item* i = find(id);
    if (!i || i->state == State::Done) return;
    if (i->state == State::Failed) { i->state = State::Waiting; i->note.clear(); i->percent = -1; i->at = i->of = 0; return; }
    if (i->state == State::Running) { online_import::cancel(); running = 0; }
    items.erase(items.begin() + (i - items.data()));
}

// What the downloader's log says now: "VW| 43.1%<tab>song<tab>of<tab>playlist<tab>title" lines ("NA" for what there isn't), then
// the conversion.
inline void readProgress(const std::string& tail, Item& item) {
    const auto at = tail.rfind("VW|");
    if (at == std::string::npos) return;
    const auto end = tail.find_first_of("\r\n", at);
    if (end == std::string::npos) return;                // still being written
    const auto line = tail.substr(at + 3, end - at - 3);
    std::string part[5];
    size_t from = 0;
    for (int n = 0; n < 5; ++n) {
        const auto to = n < 4 ? line.find('\t', from) : line.size();
        if (to == std::string::npos) return;
        part[n] = line.substr(from, to - from);
        from = to + 1;
    }
    const auto text = [](const std::string& s) {
        std::wstring out;
        const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        if (n > 0) {
            out.assign(static_cast<size_t>(n), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
        }
        return out;
    };
    item.percent = std::clamp(static_cast<int>(strtod(part[0].c_str(), nullptr)), 0, 100);
    if (item.playlist) {
        item.at = atoi(part[1].c_str());
        item.of = atoi(part[2].c_str());
        if (part[3] != "NA") item.list = text(part[3]);
    }
    item.title = text(part[4]);
    online_import::diagnosticProgress(item.at, item.of, item.percent);
}
inline std::wstring words(const char* text) {
    std::wstring out;
    for (; *text; ++text) out += static_cast<unsigned char>(*text) < 128 ? static_cast<wchar_t>(*text) : L'?';
    return out;
}
// The importer has just ended (online_import::poll() said so).
inline void ended() {
    Item* i = find(running);
    running = 0;
    if (!i) return;
    if (!online_import::succeeded) { i->state = State::Failed; i->note = words(online_import::status()); }
    else {
        i->state = State::Done;
        i->percent = 100;
        if (i->playlist) {
            if (!i->list.empty()) i->title = i->list;
            const int saved = online_import::saved, missed = online_import::missed;
            i->note = std::to_wstring(saved) + (saved == 1 ? L" song in your library" : L" songs in your library");
            if (missed) i->note += L", " + std::to_wstring(missed) + L" didn't work";
        }
    }
}
// A few times a second: progress of the one running, and the next one's start.
inline void tick(const std::wstring& folder, int playlistLimit, const std::wstring& downloadFolder) {
    if (running) {
        if (Item* i = find(running)) readProgress(online_import::logTail(), *i);
        return;
    }
    if (!net::allowed()) return;                         // they wait until Offline Mode is off
    if (online_import::process) return;                  // the mod menu's own import goes first
    for (size_t n = items.size(); n-- > 0;) {
        auto& i = items[n];
        if (i.state != State::Waiting) continue;
        if (folder.empty()) { i.state = State::Failed; i.note = L"Pick a music folder first."; continue; }
        online_import::start(i.url, folder, i.playlist ? playlistLimit : 0, downloadFolder);
        if (!online_import::process) { i.state = State::Failed; i.note = words(online_import::status()); continue; }
        i.state = State::Running;
        running = i.id;
        return;
    }
}

// Has the running Spotifast play it. False when Spotifast isn't open.
inline bool playInSpotifast(const std::wstring& uri) {
    std::wstring program;
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof entry;
    for (BOOL ok = Process32FirstW(all, &entry); ok && program.empty(); ok = Process32NextW(all, &entry)) {
        if (_wcsicmp(entry.szExeFile, L"spotifast.exe") != 0) continue;
        if (const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID)) {
            wchar_t path[1024];
            DWORD length = 1024;
            if (QueryFullProcessImageNameW(p, 0, path, &length)) program.assign(path, length);
            CloseHandle(p);
        }
    }
    CloseHandle(all);
    if (program.empty()) return false;
    std::wstring command;
    online_import::argument(command, program);
    online_import::argument(command, L"play-uri");
    online_import::argument(command, uri);
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child)) return false;
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return true;
}

}  // namespace downloads
