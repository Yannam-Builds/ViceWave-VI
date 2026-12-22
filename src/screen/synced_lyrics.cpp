#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include "synced_lyrics.h"

#include "../net_gate.h"
#include "../version.h"
#pragma comment(lib, "winhttp.lib")

namespace lyrics {
namespace {

struct Track {
    std::wstring directory;
    std::string title, artist, album;
    int duration = 0;
    int language = 0;  // 0=Original, 1=English, 2=Spanish, 3=Any
    bool words = false;
    bool operator==(const Track& other) const {
        return directory == other.directory && title == other.title && artist == other.artist &&
            album == other.album && duration == other.duration && language == other.language && words == other.words;
    }
};

std::atomic<int> preferredLang{0};

std::mutex lock;
std::condition_variable changed;
Track current;
std::vector<Line> lines;
unsigned version = 1;                  // changes with the lines
std::thread* thread = nullptr;
bool queued = false, finish = false;
std::atomic<bool> stopping{false};
std::atomic<HINTERNET> activeHttp{nullptr};
bool unreached = false;               // the lookup going on couldn't reach a server (the lookup thread's own)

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

// One GET; the body on 200, empty otherwise.
std::string fetch(const std::wstring& query, const wchar_t* server = L"lrclib.net") {
    if (stopping.load(std::memory_order_acquire) || !net::allowed()) return {};
    HINTERNET rawSession = WinHttpOpen(L"ViceWave/" VICEWAVE_VERSION L" (https://github.com/Yannam-Builds/spotify-radio-kerosene)", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!rawSession) return {};
    struct Reached { bool ok = false; ~Reached() { if (!ok) unreached = true; } } reached;
    activeHttp.store(rawSession, std::memory_order_release);
    struct SessionGuard {
        HINTERNET s;
        ~SessionGuard() {
            if (activeHttp.exchange(nullptr, std::memory_order_acq_rel) == s)
                WinHttpCloseHandle(s);
        }
    } sessionGuard{rawSession};
    WinHttpSetTimeouts(rawSession, 2500, 2500, 2500, 2500);
    const HttpHandle host{WinHttpConnect(rawSession, server, INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!host.value) return {};
    const HttpHandle request{WinHttpOpenRequest(host.value, L"GET", query.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    if (!request.value) return {};
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof redirects);
    if (stopping.load(std::memory_order_acquire) ||
        !WinHttpSendRequest(request.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.value, nullptr)) return {};
    DWORD code = 0, size = sizeof(code);
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &size, nullptr)) return {};
    reached.ok = code != 429 && code < 500;
    if (code != 200) return {};
    reached.ok = false;                // until all of it is here
    char chunk[4096];
    std::string response;
    const auto deadline = GetTickCount64() + 6000;
    for (;;) {
        if (stopping.load(std::memory_order_acquire)) return {};
        DWORD count = 0;
        if (!WinHttpReadData(request.value, chunk, sizeof chunk, &count) || GetTickCount64() > deadline || !net::allowed()) return {};
        if (!count) break;
        response.append(chunk, count);
        if (response.size() > 2 * 1024 * 1024) return {};
    }
    reached.ok = true;
    return response;
}

std::string lower(std::string text);

struct LangScore {
    int enHits = 0;
    int esHits = 0;
    bool taggedTranslation = false;
};

LangScore analyzeLyrics(const std::string& text, const std::string& meta) {
    LangScore s;
    const std::string lowMeta = lower(meta);
    if (lowMeta.find("traduc") != std::string::npos || lowMeta.find("español") != std::string::npos ||
        lowMeta.find("espanol") != std::string::npos || lowMeta.find("spanish") != std::string::npos ||
        lowMeta.find("subtitul") != std::string::npos)
        s.taggedTranslation = true;

    // Strip LRC timestamps and scan words + Spanish diacritics
    std::string body;
    body.reserve(text.size());
    bool inBracket = false;
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '[') { inBracket = true; continue; }
        if (c == ']') { inBracket = false; body += ' '; continue; }
        if (c == '\n' || c == '\r') { inBracket = false; body += ' '; continue; }
        if (inBracket) continue;
        // Detect UTF-8 Spanish punctuation/letters and fold accented vowels to ASCII so Spanish words match intact.
        if (c == 0xC2 && i + 1 < text.size()) {
            const unsigned char c2 = static_cast<unsigned char>(text[i + 1]);
            if (c2 == 0xBF || c2 == 0xA1) { s.esHits += 4; ++i; body += ' '; continue; }
        } else if (c == 0xC3 && i + 1 < text.size()) {
            const unsigned char c2 = static_cast<unsigned char>(text[i + 1]);
            if (c2 == 0xB1 || c2 == 0x91) { s.esHits += 4; ++i; body += 'n'; continue; }
            if (c2 == 0xA1 || c2 == 0x81) { s.esHits += 1; ++i; body += 'a'; continue; }
            if (c2 == 0xA9 || c2 == 0x89) { s.esHits += 1; ++i; body += 'e'; continue; }
            if (c2 == 0xAD || c2 == 0x8D) { s.esHits += 1; ++i; body += 'i'; continue; }
            if (c2 == 0xB3 || c2 == 0x93) { s.esHits += 1; ++i; body += 'o'; continue; }
            if (c2 == 0xBA || c2 == 0x9A) { s.esHits += 1; ++i; body += 'u'; continue; }
        } else if (c == 0xE2 && i + 2 < text.size() && static_cast<unsigned char>(text[i + 1]) == 0x80 &&
                   static_cast<unsigned char>(text[i + 2]) == 0x99) {
            i += 2; body += '\''; continue;
        }
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '\'')
            body += (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : char(c);
        else
            body += ' ';
    }

    auto countWord = [&](const char* w) {
        int n = 0;
        const size_t wl = strlen(w);
        size_t pos = 0;
        while ((pos = body.find(w, pos)) != std::string::npos) {
            const bool leftOk = pos == 0 || body[pos - 1] == ' ';
            const bool rightOk = pos + wl == body.size() || body[pos + wl] == ' ';
            if (leftOk && rightOk) ++n;
            pos += wl;
        }
        return n;
    };

    for (const char* w : {"the", "you", "and", "that", "with", "this", "your", "have", "just", "know",
                          "don't", "what", "when", "like", "never", "gonna", "wanna", "we're", "i'm", "it's"})
        s.enHits += countWord(w);
    for (const char* w : {"que", "para", "como", "pero", "cuando", "todo", "esta", "estoy", "eres", "quiero",
                          "siempre", "nunca", "corazon", "por", "con", "una", "los", "las", "del", "donde", "tengo"})
        s.esHits += countWord(w);
    return s;
}

bool titleLooksSpanish(const std::string& title) {
    const LangScore t = analyzeLyrics(title, "");
    return t.esHits >= 2 && t.esHits > t.enHits;
}

int scoreCandidate(const std::string& lrc, const std::string& meta, int lang, bool titleIsEs, double durDiff) {
    int score = 100 - static_cast<int>(std::min(durDiff, 10.0) * 5.0);
    if (lang == 3) return score;  // Any
    const LangScore ls = analyzeLyrics(lrc, meta);
    const int effective = (lang == 0) ? (titleIsEs ? 2 : 1) : lang;
    if (effective == 1) {  // Prefer English / non-Spanish-translation
        if (ls.enHits > ls.esHits) score += 60;
        else if (ls.esHits > ls.enHits + 3) score -= 120;
        if (ls.taggedTranslation) score -= 150;
    } else if (effective == 2) {  // Prefer Spanish
        if (ls.esHits > ls.enHits) score += 80;
        else if (ls.enHits > ls.esHits + 3) score -= 80;
        if (ls.taggedTranslation) score += 30;
    }
    return score;
}

bool isUnwantedTranslation(const std::string& lrc, const std::string& meta, int lang, bool titleIsEs) {
    if (lang == 3) return false;
    const LangScore ls = analyzeLyrics(lrc, meta);
    if (lang == 0) return ls.taggedTranslation;  // Original: only reject explicit fan translations, never native Spanish songs
    if (lang == 1) return ls.taggedTranslation || (ls.esHits >= 6 && ls.esHits > ls.enHits * 2);
    if (lang == 2) return ls.enHits >= 6 && ls.enHits > ls.esHits * 2;
    return false;
}

std::string syncedOf(const winrt::Windows::Data::Json::JsonObject& entry) {
    using winrt::Windows::Data::Json::JsonValueType;
    if (!entry.HasKey(L"syncedLyrics") || entry.GetNamedValue(L"syncedLyrics").ValueType() != JsonValueType::String) return {};
    return winrt::to_string(entry.GetNamedString(L"syncedLyrics"));
}

std::string metaOf(const winrt::Windows::Data::Json::JsonObject& entry) {
    using winrt::Windows::Data::Json::JsonValueType;
    std::string out;
    for (const wchar_t* key : {L"trackName", L"albumName", L"artistName"}) {
        if (entry.HasKey(key) && entry.GetNamedValue(key).ValueType() == JsonValueType::String)
            out += winrt::to_string(entry.GetNamedString(key)) + " ";
    }
    return out;
}

// /api/get: one exact record (rejected if it's a wrong-language translation so /api/search can find the right one).
std::string getExact(const std::string& title, const std::string& artist, const std::string& album, int duration,
                     int lang, bool titleIsEs, std::string& fallbackOut) {
    if (title.empty() || artist.empty()) return {};
    const auto query = L"/api/get?track_name=" + encoded(title) + L"&artist_name=" + encoded(artist) +
        (album.empty() ? L"" : L"&album_name=" + encoded(album)) +
        (duration > 0 && duration <= 3600 ? L"&duration=" + std::to_wstring(duration) : L"");
    const auto body = fetch(query);
    if (body.empty()) return {};
    try {
        const auto obj = winrt::Windows::Data::Json::JsonObject::Parse(winrt::to_hstring(body));
        const auto lrc = syncedOf(obj);
        if (lrc.empty()) return {};
        if (isUnwantedTranslation(lrc, metaOf(obj), lang, titleIsEs)) {
            if (fallbackOut.empty()) fallbackOut = lrc;
            return {};
        }
        return lrc;
    } catch (...) { return {}; }
}

// /api/search: scores all synced results within 3 s of the song and picks the best match for the chosen language.
std::string search(const std::wstring& query, int duration, int lang, bool titleIsEs) {
    const auto body = fetch(L"/api/search?" + query);
    if (body.empty()) return {};
    try {
        const auto results = winrt::Windows::Data::Json::JsonArray::Parse(winrt::to_hstring(body));
        std::string best;
        int bestScore = -100000;
        for (const auto& value : results) {
            const auto entry = value.GetObject();
            const double length = entry.HasKey(L"duration") &&
                entry.GetNamedValue(L"duration").ValueType() == winrt::Windows::Data::Json::JsonValueType::Number
                ? entry.GetNamedNumber(L"duration") : 0;
            const double diff = (duration > 0 && length > 0) ? std::abs(length - duration) : 0.0;
            if (duration > 0 && length > 0 && diff > 4.0) continue;
            const auto lrc = syncedOf(entry);
            if (lrc.empty()) continue;
            const int sc = scoreCandidate(lrc, metaOf(entry), lang, titleIsEs, diff);
            if (sc > bestScore) {
                bestScore = sc;
                best = lrc;
            }
        }
        return best;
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

// A downloaded video's title without its extras: "(Official Video)", "[Lyrics]", "[From the soundtrack]",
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
    const int lang = track.language;
    const bool titleIsEs = titleLooksSpanish(track.title);
    std::string fallback;

    // 1. Exactly as tagged (what Spotify, Spotifast and tidy files give).
    if (auto found = getExact(track.title, track.artist, track.album, track.duration, lang, titleIsEs, fallback); !found.empty()) {
        setStatus("lyrics: found exact match");
        return found;
    }
    // 2. Cleaned up, and "Artist - Title" split out of a video title.
    std::string title = cleanTitle(track.title), artist = cleanArtist(track.artist);
    if (const auto dash = track.title.find(" - "); dash != std::string::npos) {
        const auto left = cleanArtist(cleanTitle(track.title.substr(0, dash)));
        const auto right = cleanTitle(track.title.substr(dash + 3));
        if (!left.empty() && !right.empty()) {
            if (auto found = getExact(right, left, "", track.duration, lang, titleIsEs, fallback); !found.empty()) {
                setStatus("lyrics: found from the title's artist and song");
                return found;
            }
            if (auto found = search(L"track_name=" + encoded(right) + L"&artist_name=" + encoded(left), track.duration, lang, titleIsEs);
                !found.empty()) {
                setStatus("lyrics: found by search (title's artist and song)");
                return found;
            }
            title = right;
            if (artist.empty()) artist = left;
        }
    }
    if (!title.empty() && !artist.empty() && (title != track.title || artist != track.artist)) {
        if (auto found = getExact(title, artist, "", track.duration, lang, titleIsEs, fallback); !found.empty()) {
            setStatus("lyrics: found with a cleaned title");
            return found;
        }
    }
    // 3. LRCLIB's search: by fields, then free text (ranked by preferred language).
    if (!title.empty() && !artist.empty())
        if (auto found = search(L"track_name=" + encoded(title) + L"&artist_name=" + encoded(artist), track.duration, lang, titleIsEs);
            !found.empty()) {
            setStatus("lyrics: found by search");
            return found;
        }
    if (!title.empty())
        if (auto found = search(L"q=" + encoded(artist.empty() ? title : artist + " " + title), track.duration, lang, titleIsEs);
            !found.empty()) {
            setStatus("lyrics: found by text search");
            return found;
        }
    if (!fallback.empty()) {
        setStatus("lyrics: using fallback match");
        return fallback;
    }
    setStatus("lyrics: none on LRCLIB for \"" + (title.empty() ? track.title : title) + "\" by \"" + artist + "\"");
    return {};
}

// Karalyr has lyrics that time every word, for few songs so far. Asked only while Sing Along is picked.
std::string wordTimed(const Track& track) {
    if (track.title.empty() || track.artist.empty()) return {};
    const auto ask = [&](const std::string& title, const std::string& artist) -> std::string {
        const auto body = fetch(L"/api/get?track_name=" + encoded(title) + L"&artist_name=" + encoded(artist) +
            (track.duration > 0 && track.duration <= 3600 ? L"&duration=" + std::to_wstring(track.duration) : L""), L"www.karalyr.com");
        if (body.empty()) return {};
        try {
            auto lrc = syncedOf(winrt::Windows::Data::Json::JsonObject::Parse(winrt::to_hstring(body)));
            for (const auto& line : parse(lrc)) if (!line.words.empty()) return lrc;
        } catch (...) {}
        return {};
    };
    if (auto found = ask(track.title, track.artist); !found.empty()) return found;
    const auto title = cleanTitle(track.title), artist = cleanArtist(track.artist);
    if (title.empty() || artist.empty() || (title == track.title && artist == track.artist)) return {};
    return ask(title, artist);
}

std::wstring cacheName(const Track& track, bool words = false) {
    // Versioned with language so changing Lyrics Language or upgrading bypasses stale translated caches.
    uint64_t id = 14695981039346656037ull;
    const std::string key = track.title + '\n' + track.artist + '\n' + track.album + '\n' +
        std::to_string(track.duration) + "\nv2lang=" + std::to_string(track.language) + (words ? "\nwords" : "");
    for (unsigned char c : key)
        id = (id ^ c) * 1099511628211ull;
    return track.directory + L"\\" + std::to_wstring(id) + L".lrc";
}

constexpr size_t limit = 128 * 1024;
std::string saved(const std::wstring& path) {
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"rb") != 0) return {};
    std::string contents(limit, '\0');
    const size_t count = fread(contents.data(), 1, contents.size(), file);
    const bool ok = feof(file) != 0;
    fclose(file);
    contents.resize(ok ? count : 0);
    return contents;
}
void save(const Track& track, const std::wstring& path, const std::string& contents) {
    if (contents.empty() || contents.size() >= limit) return;
    FILE* file = nullptr;
    CreateDirectoryW(track.directory.c_str(), nullptr);
    const auto staged = path + L".new";
    if (_wfopen_s(&file, staged.c_str(), L"wb") == 0) {
        const bool written = fwrite(contents.data(), 1, contents.size(), file) == contents.size();
        const int closeResult = fclose(file);
        if (written && closeResult == 0) MoveFileExW(staged.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
        DeleteFileW(staged.c_str());
    }
}

std::string load(const Track& track) {
    unreached = false;
    if (track.words) {
        const auto path = cacheName(track, true);
        if (auto found = saved(path); !found.empty()) { setStatus("lyrics: word by word, found in the cache"); return found; }
        if (net::allowed())
            if (auto found = wordTimed(track); !found.empty()) { save(track, path, found); setStatus("lyrics: word by word, from Karalyr"); return found; }
        unreached = false;             // the usual lookup says how it went
    }
    const auto path = cacheName(track);
    if (auto found = saved(path); !found.empty()) { setStatus("lyrics: found in the cache"); return found; }
    if (!net::allowed()) { setStatus("lyrics: Offline Mode is on, and none are saved for this song"); return {}; }
    auto found = download(track);
    if (found.empty() && unreached && !stopping) setStatus("lyrics: couldn't reach LRCLIB, trying again in a moment");
    save(track, path, found);
    return found.size() < limit ? found : std::string{};
}

void run() {
    try { winrt::init_apartment(winrt::apartment_type::multi_threaded); }
    catch (...) { return; }
    int failures = 0;                  // of the same song, for want of a connection
    for (;;) {
        Track track;
        {
            std::unique_lock<std::mutex> guard(lock);
            const auto due = [] { return finish || queued; };
            if (!failures) changed.wait(guard, due);
            else if (!changed.wait_for(guard, std::chrono::seconds(std::min(300, 10 << failures)), due) && current.title.empty()) { failures = 0; continue; }
            if (finish) break;
            if (queued) failures = 0;
            track = current;
            queued = false;
        }
        try {
            auto result = parse(load(track));
            failures = result.empty() && unreached && net::allowed() ? std::min(failures + 1, 6) : 0;
            const std::lock_guard<std::mutex> guard(lock);
            if (current == track) { lines = std::move(result); ++version; }
        } catch (...) {}
    }
    winrt::uninit_apartment();
}

} // namespace

void setLanguage(int lang) {
    preferredLang.store(std::clamp(lang, 0, 3), std::memory_order_relaxed);
}

void request(const std::wstring& dataDir, const std::string& title, const std::string& artist,
    const std::string& album, int duration, bool words) {
    if (dataDir.empty() || title.empty()) { clear(); return; }   // no artist tag: found by title search
    Track track{dataDir + L"\\lyrics", title, artist, album, duration, preferredLang.load(std::memory_order_relaxed), words};
    const std::lock_guard<std::mutex> guard(lock);
    if (track == current) return;
    if (!thread) {
        finish = false;
        stopping.store(false, std::memory_order_release);
        try { thread = new std::thread(run); } catch (...) { return; }
    }
    current = std::move(track);
    lines.clear();
    ++version;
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

bool changedSince(unsigned& seen, std::vector<Line>& out) {
    const std::lock_guard<std::mutex> guard(lock);
    if (seen == version) return false;
    seen = version;
    out = lines;
    return true;
}

void clear() {
    const std::lock_guard<std::mutex> guard(lock);
    if (current.title.empty()) return;
    current = {};
    lines.clear();
    ++version;
    queued = false;
}

void stop() {
    stopping.store(true, std::memory_order_release);
    if (HINTERNET s = activeHttp.exchange(nullptr, std::memory_order_acq_rel))
        WinHttpCloseHandle(s);
    {
        const std::lock_guard<std::mutex> guard(lock);
        finish = true;
        changed.notify_one();
    }
    if (thread) {
        if (thread->joinable()) thread->join();
        delete thread;
        thread = nullptr;
    }
    clear();
}

} // namespace lyrics