#pragma once
// The folders on this PC, for picking the music folder on the in-game phone. Read on a thread of its own: a sleeping disk
// or a network drive may take seconds to answer.
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <vector>

#pragma comment(lib, "shell32.lib")

namespace folders {

constexpr wchar_t kDrives[] = L"PC";       // the list of drives

struct Listing {
    std::wstring path, parent;             // parent: "" at the drives
    std::vector<std::wstring> names;       // full paths at the drives, plain names elsewhere
    int songs = 0;                         // audio files right here (not in the folders below)
    bool readable = true;
};
using Result = std::shared_ptr<const Listing>;

inline std::wstring clean(std::wstring path) {
    for (auto& c : path) if (c == L'/') c = L'\\';
    while (path.size() > 3 && path.back() == L'\\') path.pop_back();
    if (path.size() == 2 && path[1] == L':') path += L'\\';
    return path;
}
inline std::wstring parentOf(const std::wstring& path) {
    if (path == kDrives) return L"";
    const auto cut = path.find_last_of(L'\\');
    if (path.size() <= 3 || cut == std::wstring::npos) return kDrives;
    if (path.compare(0, 2, L"\\\\") == 0 && std::count(path.begin(), path.end(), L'\\') <= 3) return kDrives;   // \\server\share
    return cut == 2 ? path.substr(0, 3) : path.substr(0, cut);
}
inline std::wstring join(const std::wstring& path, const std::wstring& name) {
    if (path == kDrives) return name;
    return path.back() == L'\\' ? path + name : path + L"\\" + name;
}
// The folder a song is in, seen from the music folder: "Party", "Party\\2024", "" right in it. A song of a folder that a
// shortcut leads to is elsewhere: that folder's own name then.
inline std::wstring under(const std::wstring& root, const std::wstring& song) {
    const auto file = clean(song);
    const auto cut = file.find_last_of(L'\\');
    if (cut == std::wstring::npos) return L"";
    const auto dir = file.substr(0, cut);
    const size_t n = root.size() - (!root.empty() && root.back() == L'\\' ? 1 : 0);
    if (dir.size() >= n && _wcsnicmp(dir.c_str(), root.c_str(), n) == 0 && (dir.size() == n || dir[n] == L'\\')) {
        // walk() appends a separator even to a drive root or a path pasted with a trailing slash.
        const auto first = dir.find_first_not_of(L'\\', n);
        return first == std::wstring::npos ? L"" : dir.substr(first);
    }
    const auto last = dir.find_last_of(L'\\');
    return last == std::wstring::npos ? L"" : dir.substr(last + 1);
}
inline bool audio(const wchar_t* name) {
    const wchar_t* dot = wcsrchr(name, L'.');
    if (!dot) return false;
    for (const wchar_t* e : {L".mp3", L".flac", L".wav", L".ogg", L".m4a", L".aac", L".wma"}) if (_wcsicmp(dot, e) == 0) return true;
    return false;
}
inline Result read(const std::wstring& path) {
    auto out = std::make_shared<Listing>();
    out->path = path;
    out->parent = parentOf(path);
    if (path == kDrives) {
        wchar_t all[512]{};
        GetLogicalDriveStringsW(511, all);
        for (const wchar_t* d = all; *d; d += wcslen(d) + 1) out->names.push_back(d);
        return out;
    }
    WIN32_FIND_DATAW f{};
    const HANDLE h = FindFirstFileExW(join(path, L"*").c_str(), FindExInfoBasic, &f, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) { out->readable = false; return out; }
    do {
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (f.cFileName[0] == L'.' || f.cFileName[0] == L'$' || (f.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
            out->names.push_back(f.cFileName);
        } else if (audio(f.cFileName)) ++out->songs;
    } while (FindNextFileW(h, &f) && out->names.size() < 5000);
    FindClose(h);
    std::sort(out->names.begin(), out->names.end(), [](const std::wstring& a, const std::wstring& b) {
        return CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a.c_str(), -1, b.c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN;
    });
    return out;
}
// The Windows Music folder.
inline std::wstring music() {
    PWSTR found = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Music, 0, nullptr, &found)) && found) out = found;
    CoTaskMemFree(found);
    return out.empty() ? kDrives : out;
}

inline std::future<Result> reading;
inline std::wstring wanted;                // asked for while another was being read
inline Result current;
inline void tick() {
    if (reading.valid()) {
        if (reading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        try { current = reading.get(); } catch (...) {}
    }
    if (wanted.empty()) return;
    const auto path = std::move(wanted);
    wanted.clear();
    try { reading = std::async(std::launch::async, [path] { return read(path); }); } catch (...) {}
}
inline void open(const std::wstring& path) { wanted = path; tick(); }
inline void stop() {                       // waits for a read under way: its code must not be unloaded under it
    wanted.clear();
    if (reading.valid()) reading.wait();
    reading = {};
    current = nullptr;
}

}  // namespace folders
