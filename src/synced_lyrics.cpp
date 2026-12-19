#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <condition_variable>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include "synced_lyrics.h"

#pragma comment(lib, "winhttp.lib")

namespace lyrics {
namespace {

struct Track {
    std::wstring directory;
    std::string title, artist, album;
    int duration = 0;
    bool operator==(const Track& other) const {
        return directory == other.directory && title == other.title && artist == other.artist &&
            album == other.album && duration == other.duration;
    }
};

std::mutex lock;
std::condition_variable changed;
Track current;
std::vector<Line> lines;
std::thread thread;
bool queued = false, finish = false;

std::wstring encoded(const std::string& text) {
    constexpr wchar_t hex[] = L"0123456789ABCDEF";
    std::wstring result;
    for (unsigned char c : text) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') result += wchar_t(c);
        else { result += L'%'; result += hex[c >> 4]; result += hex[c & 15]; }
    }
    return result;
}

struct HttpHandle {
    HINTERNET value;
    ~HttpHandle() { if (value) WinHttpCloseHandle(value); }
};

std::mutex statusLock;
std::string lastStatus;
void setStatus(std::string text) { const std::lock_guard<std::mutex> guard(statusLock); lastStatus = std::move(text); }

// One GET to lrclib.net; the body on 200, empty otherwise.
std::string fetch(const std::wstring& query) {
    const HttpHandle session{WinHttpOpen(L"ViceWave/2.0 (ViceWave Kerosene add-on)", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.value) return {};
    WinHttpSetTimeouts(session.value, 2500, 2500, 2500, 2500);
    const HttpHandle host{WinHttpConnect(session.value, L"lrclib.net", INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!host.value) return {};
    const HttpHandle request{WinHttpOpenRequest(host.value, L"GET", query.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    if (!request.value) return {};
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof redirects);
    if (!WinHttpSendRequest(request.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.value, nullptr)) return {};
    DWORD code = 0, size = sizeof(code);
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &size, nullptr) ||
        code != 200) return {};
    char chunk[4096];
    std::string response;
    const auto deadline = GetTickCount64() + 6000;
    for (;;) {
        DWORD count = 0;
        if (!WinHttpReadData(request.value, chunk, sizeof chunk, &count) || GetTickCount64() > deadline) return {};
        if (!count) break;
        response.append(chunk, count);
        if (response.size() > 2 * 1024 * 1024) return {};
    }
    return response;
}

std::string syncedOf(const winrt::Windows::Data::Json::JsonObject& entry) {
    using winrt::Windows::Data::Json::JsonValueType;
    if (!entry.HasKey(L"syncedLyrics") || entry.GetNamedValue(L"syncedLyrics").ValueType() != JsonValueType::String) return {};
    return winrt::to_string(entry.GetNamedString(L"syncedLyrics"));
}

// /api/get: one exact record.
std::string getExact(const std::string& title, const std::string& artist, const std::string& album, int duration) {
    if (title.empty() || artist.empty()) return {};
    const auto query = L"/api/get?track_name=" + encoded(title) + L"&artist_name=" + encoded(artist) +
        (album.empty() ? L"" : L"&album_name=" + encoded(album)) +
        (duration > 0 && duration <= 3600 ? L"&duration=" + std::to_wstring(duration) : L"");
    const auto body = fetch(query);
    if (body.empty()) return {};
    try { return syncedOf(winrt::Windows::Data::Json::JsonObject::Parse(winrt::to_hstring(body))); }
    catch (...) { return {}; }
}

// /api/search: the first result with synced lyrics whose length is within 3 s of the song (any length if unknown).
std::string search(const std::wstring& query, int duration) {
    const auto body = fetch(L"/api/search?" + query);
    if (body.empty()) return {};
    try {
        const auto results = winrt::Windows::Data::Json::JsonArray::Parse(winrt::to_hstring(body));
        for (const auto& value : results) {
            const auto entry = value.GetObject();
            const double length = entry.HasKey(L"duration") &&
                entry.GetNamedValue(L"duration").ValueType() == winrt::Windows::Data::Json::JsonValueType::Number
                ? entry.GetNamedNumber(L"duration") : 0;
            if (duration > 0 && length > 0 && std::abs(length - duration) > 3) continue;
            if (auto lyrics = syncedOf(entry); !lyrics.empty()) return lyrics;
        }
    } catch (...) {}
    return {};
}

std::string trim(std::string text) {
    const auto first = text.find_first_not_of(" \t-_|:");
    if (first == std::string::npos) return {};
    const auto last = text.find_last_not_of(" \t-_|:");
    return text.substr(first, last - first + 1);
}

std::string lower(std::string text) {
    for (auto& c : text) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return text;
}

// A downloaded video's title without its extras: "(Official Video)", "[Lyrics]", "[From GTA VI: The Album]",
// "feat. X". Every bracketed part goes; the plain search below still finds songs whose real name has brackets.
std::string cleanTitle(const std::string& title) {
    std::string out;
    int depth = 0;
    for (char c : title) {
        if (c == '(' || c == '[' || c == '{') { ++depth; continue; }
        if ((c == ')' || c == ']' || c == '}') && depth) { --depth; continue; }
        if (!depth) out += c;
    }
    const auto low = lower(out);
    for (const char* tag : {" feat. ", " feat ", " ft. ", " ft ", " featuring ", " | ", " official video", " official audio",
                            " lyric video", " lyrics", " visualizer", " music video"})
        if (const auto at = low.find(tag); at != std::string::npos) { out.resize(at); break; }
    return trim(out);
}

// A channel name as an artist: "Rick Astley - Topic", "RickAstleyVEVO", "Rick Astley Official".
std::string cleanArtist(const std::string& artist) {
    std::string out = artist;
    for (const char* tag : {" - Topic", "VEVO", " Official", " official"})
        if (const auto at = out.find(tag); at != std::string::npos && at > 0) out.resize(at);
    if (const auto comma = out.find(','); comma != std::string::npos) out.resize(comma);   // the first of several artists
    if (const auto amp = out.find(" & "); amp != std::string::npos) out.resize(amp);
    return trim(out);
}

std::string download(const Track& track) {
    // 1. Exactly as tagged (what Spotify, Spotifast and tidy files give).
    if (auto found = getExact(track.title, track.artist, track.album, track.duration); !found.empty()) {
        setStatus("lyrics: found exact match");
        return found;
    }
    // 2. Cleaned up, and "Artist - Title" split out of a video title.
    std::string title = cleanTitle(track.title), artist = cleanArtist(track.artist);
    if (const auto dash = track.title.find(" - "); dash != std::string::npos) {
        const auto left = cleanArtist(cleanTitle(track.title.substr(0, dash)));
        const auto right = cleanTitle(track.title.substr(dash + 3));
        if (!left.empty() && !right.empty()) {
            if (auto found = getExact(right, left, "", track.duration); !found.empty()) {
                setStatus("lyrics: found from the title's artist and song");
                return found;
            }
            if (auto found = search(L"track_name=" + encoded(right) + L"&artist_name=" + encoded(left), track.duration);
                !found.empty()) {
                setStatus("lyrics: found by search (title's artist and song)");
                return found;
            }
            title = right;
            if (artist.empty()) artist = left;
        }
    }
    if (!title.empty() && !artist.empty() && (title != track.title || artist != track.artist)) {
        if (auto found = getExact(title, artist, "", track.duration); !found.empty()) {
            setStatus("lyrics: found with a cleaned title");
            return found;
        }
    }
    // 3. LRCLIB's search: by fields, then free text.
    if (!title.empty() && !artist.empty())
        if (auto found = search(L"track_name=" + encoded(title) + L"&artist_name=" + encoded(artist), track.duration);
            !found.empty()) {
            setStatus("lyrics: found by search");
            return found;
        }
    if (!title.empty())
        if (auto found = search(L"q=" + encoded(artist.empty() ? title : artist + " " + title), track.duration);
            !found.empty()) {
            setStatus("lyrics: found by text search");
            return found;
        }
    setStatus("lyrics: none on LRCLIB for \"" + (title.empty() ? track.title : title) + "\" by \"" + artist + "\"");
    return {};
}

std::wstring cacheName(const Track& track) {
    // This is a local cache identifier for metadata, not a security check.
    uint64_t id = 14695981039346656037ull;
    for (unsigned char c : track.title + '\n' + track.artist + '\n' + track.album + '\n' + std::to_string(track.duration))
        id = (id ^ c) * 1099511628211ull;
    return track.directory + L"\\" + std::to_wstring(id) + L".lrc";
}

std::string load(const Track& track) {
    const auto path = cacheName(track);
    constexpr size_t limit = 128 * 1024;
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"rb") == 0) {
        std::string contents(limit, '\0');
        const size_t count = fread(contents.data(), 1, contents.size(), file);
        const bool ok = feof(file) != 0;
        fclose(file);
        if (ok && count) { contents.resize(count); setStatus("lyrics: found in the cache"); return contents; }
    }
    auto contents = download(track);
    if (contents.empty() || contents.size() >= limit) return {};
    CreateDirectoryW(track.directory.c_str(), nullptr);
    const auto staged = path + L".new";
    if (_wfopen_s(&file, staged.c_str(), L"wb") == 0) {
        const bool written = fwrite(contents.data(), 1, contents.size(), file) == contents.size();
        const int closeResult = fclose(file);
        if (written && closeResult == 0) MoveFileExW(staged.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
        DeleteFileW(staged.c_str());
    }
    return contents;
}

void run() {
    try { winrt::init_apartment(winrt::apartment_type::multi_threaded); }
    catch (...) { return; }
    for (;;) {
        Track track;
        {
            std::unique_lock<std::mutex> guard(lock);
            changed.wait(guard, [] { return finish || queued; });
            if (finish) break;
            track = current;
            queued = false;
        }
        try {
            auto result = parse(load(track));
            const std::lock_guard<std::mutex> guard(lock);
            if (current == track) lines = std::move(result);
        } catch (...) {}
    }
    winrt::uninit_apartment();
}

} // namespace

void request(const std::wstring& dataDir, const std::string& title, const std::string& artist,
    const std::string& album, int duration) {
    if (dataDir.empty() || title.empty()) { clear(); return; }   // no artist tag: found by title search
    Track track{dataDir + L"\\lyrics", title, artist, album, duration};
    const std::lock_guard<std::mutex> guard(lock);
    if (track == current) return;
    if (!thread.joinable()) {
        finish = false;
        try { thread = std::thread(run); } catch (...) { return; }
    }
    current = std::move(track);
    lines.clear();
    queued = true;
    changed.notify_one();
}

std::string status() {
    const std::lock_guard<std::mutex> guard(statusLock);
    return lastStatus;
}

std::string lineAt(double seconds) {
    const std::lock_guard<std::mutex> guard(lock);
    const auto next = std::upper_bound(lines.begin(), lines.end(), seconds,
        [](double time, const Line& line) { return time < line.time; });
    return next == lines.begin() ? std::string{} : std::prev(next)->text;
}

void clear() {
    const std::lock_guard<std::mutex> guard(lock);
    if (current.title.empty()) return;
    current = {};
    lines.clear();
    queued = false;
}

void stop() {
    {
        const std::lock_guard<std::mutex> guard(lock);
        finish = true;
        changed.notify_one();
    }
    if (thread.joinable()) thread.join();
    clear();
}

} // namespace lyrics