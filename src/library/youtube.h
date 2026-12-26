#pragma once
// YouTube for the phone app: search, the pages of albums, artists and playlists, the mix that goes on from a song, and one
// song's sound, fetched by yt-dlp into a cache in %TEMP% that empties itself. The lists come from YouTube Music itself;
// videos, and songs when it doesn't answer, from yt-dlp's search. Nothing goes into the library. Threads of their own do
// the waiting; the game's thread only asks (search, open, mix, sound) and looks (results, page, takeMix, take).
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "online_import.h"
#include "song_info.h"
#include "yt_music.h"
#pragma comment(lib, "bcrypt.lib")

namespace youtube {

using What = yt_music::What;
struct Hit {
    What what = What::Song;
    std::wstring id;                      // the video, or the page
    std::wstring title, artist, album, sub;
    std::wstring art;                     // its cover's name for cover()
    double seconds = 0;
};
using Hits = std::shared_ptr<const std::vector<Hit>>;
enum Kind { Songs, Videos, Albums, Artists, Playlists };
struct Results {
    bool searching = false;
    std::wstring query, note;             // note: why there is nothing
    int kind = Songs;
    Hits hits;
};
struct Page {
    bool loading = true;
    std::wstring note, title, sub, art;
    std::wstring playlist;                // a link its songs can be saved by
    std::vector<Hit> hits;
};
using PagePtr = std::shared_ptr<const Page>;
struct Mix { std::wstring id; std::vector<Hit> hits; };   // for a song: what goes on from it, itself left out
struct Sound {                            // file, or the error
    std::wstring id, file, error;
    std::vector<std::pair<double, double>> cuts;
};

inline constexpr int kResults = 20;
inline constexpr wchar_t kNoTools[] = L"YouTube tools missing. Run ViceWave setup";
inline constexpr double kLongest = 3 * 3600;      // no ten-hour loops

inline std::wstring cacheFolder() {
    wchar_t temp[MAX_PATH + 1]{};
    const DWORD length = GetTempPathW(MAX_PATH + 1, temp);
    return length && length <= MAX_PATH ? std::wstring(temp) + L"ViceWave-stream" : std::wstring{};
}
inline bool goodId(const std::wstring& id) {
    return id.size() == 11 && std::all_of(id.begin(), id.end(), [](wchar_t c) { return c < 128 && (iswalnum(c) || c == L'-' || c == L'_'); });
}
inline std::wstring link(const std::wstring& id) { return L"https://www.youtube.com/watch?v=" + id; }

// "VW|<id>\t<seconds>\t<channel>\t<title>", as the search below asks for it. False for anything else, and for what can't
// be played as a song: live streams (no length) and very long videos.
inline bool readHit(const std::string& line, Hit& out) {
    if (line.compare(0, 3, "VW|") != 0) return false;
    std::string part[4];
    size_t from = 3;
    for (int n = 0; n < 4; ++n) {
        const auto to = n < 3 ? line.find('\t', from) : line.size();
        if (to == std::string::npos) return false;
        part[n] = line.substr(from, to - from);
        from = to + 1;
    }
    Hit h;
    h.id = h.art = song_info::toWide(part[0]);
    h.seconds = strtod(part[1].c_str(), nullptr);
    if (!goodId(h.id) || h.seconds < 1 || h.seconds > kLongest) return false;
    const auto names = song_info::split(song_info::toWide(part[3]), part[2] == "NA" ? L"" : song_info::toWide(part[2]));
    h.title = names.title;
    h.artist = names.artist;
    if (h.title.empty()) return false;
    out = std::move(h);
    return true;
}

// Why it didn't work, in words that fit under a row on the phone.
inline std::wstring why(const std::string& log) {
    if (const char* refused = online_import::refusal(log)) return song_info::toWide(refused);
    const auto has = [&](const char* what) { return log.find(what) != std::string::npos; };
    if (has("confirm your age")) return L"Age-restricted, needs a YouTube sign-in";
    if (has("Private video") || has("unavailable") || has("not available")) return L"That video isn't available";
    if (has("getaddrinfo") || has("timed out") || has("Unable to connect") || has("Connection")) return L"Can't reach YouTube";
    if (has("HTTP Error 403")) return L"YouTube refused. Update the YouTube tools";
    return L"Didn't work. Try again";
}

// Runs a tool without a window and gives each line it writes to `line`. Its exit code; -1 when it couldn't run, was
// stopped (cancel) or took too long.
inline int run(std::wstring command, const std::wstring& program, const std::atomic<bool>& cancel, unsigned long long most,
               const std::function<void(const std::string&)>& line) {
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    HANDLE read = nullptr, write = nullptr;
    if (!CreatePipe(&read, &write, &inherit, 1 << 16)) return -1;
    SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    bool ready = job && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit);
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof startup;
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdOutput = startup.StartupInfo.hStdError = write;
    SIZE_T size = 0;   // only this one handle goes to it, not whatever else the game has open
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<unsigned char> attributes(size);
    auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    ready = ready && InitializeProcThreadAttributeList(list, 1, 0, &size);
    if (ready) {
        startup.lpAttributeList = list;
        ready = UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &write, sizeof write, nullptr, nullptr) != FALSE;
    }
    PROCESS_INFORMATION child{};
    ready = ready && CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startup.StartupInfo, &child);
    if (startup.lpAttributeList) DeleteProcThreadAttributeList(startup.lpAttributeList);
    CloseHandle(write);
    int result = -1;
    if (ready) {
        if (!AssignProcessToJobObject(job, child.hProcess) || ResumeThread(child.hThread) == DWORD(-1)) TerminateProcess(child.hProcess, 1);
        const auto until = GetTickCount64() + most;
        std::string text;
        for (;;) {
            DWORD waiting = 0;
            if (cancel || GetTickCount64() > until) break;
            if (!PeekNamedPipe(read, nullptr, 0, nullptr, &waiting, nullptr)) waiting = 0;
            if (!waiting) {
                if (WaitForSingleObject(child.hProcess, 25) != WAIT_OBJECT_0) continue;
                if (PeekNamedPipe(read, nullptr, 0, nullptr, &waiting, nullptr) && waiting) continue;   // its last words
                DWORD code = 1;
                GetExitCodeProcess(child.hProcess, &code);
                result = static_cast<int>(code & 0x7FFFFFFF);
                break;
            }
            char buffer[4096];
            DWORD got = 0;
            if (!ReadFile(read, buffer, std::min<DWORD>(waiting, sizeof buffer), &got, nullptr)) continue;
            text.append(buffer, got);
            for (size_t end; (end = text.find('\n')) != std::string::npos; text.erase(0, end + 1)) {
                auto one = text.substr(0, end);
                while (!one.empty() && one.back() == '\r') one.pop_back();
                line(one);
            }
        }
        if (!text.empty()) line(text);
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
    }
    if (job) CloseHandle(job);   // ends it, and what it started
    CloseHandle(read);
    return result;
}

namespace detail {
struct Desk {   // one thread
    std::thread thread;
    std::atomic<bool> cancel{false};
};
struct Job { enum { Search, Open, Mix } what; std::wstring text; int kind; unsigned turn; };
inline std::mutex lock;
inline std::condition_variable wake;
inline bool quit = false, started = false;
inline Desk finder, fetcher, painter;
inline std::atomic<bool> skipTalk{true};
inline Results now;                      // under lock, with the next ones
inline std::deque<Job> jobs;             // the finder's
inline unsigned asked = 0;               // searches
inline std::vector<std::pair<std::wstring, PagePtr>> pages;   // the newest last
inline std::deque<youtube::Mix> mixes;
inline std::deque<std::pair<std::wstring, std::wstring>> pictures;   // name and address, the next one first
inline std::set<std::wstring> painted;
inline std::deque<std::wstring> wanted;  // sounds, the next one first
inline std::deque<Sound> done;

inline void tidy(const std::wstring& folder) {   // the newest 60 songs stay, for two days
    struct Old { std::wstring path; unsigned long long at; };
    FILETIME clock{};
    GetSystemTimeAsFileTime(&clock);
    const auto number = [](FILETIME t) { return (static_cast<unsigned long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
    for (const wchar_t* sub : {L"", L"\\part", L"\\covers"}) {
        std::vector<Old> files;
        WIN32_FIND_DATAW data{};
        const HANDLE find = FindFirstFileW((folder + sub + L"\\*").c_str(), &data);
        if (find == INVALID_HANDLE_VALUE) continue;
        do if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) files.push_back({folder + sub + L"\\" + data.cFileName, number(data.ftLastWriteTime)});
        while (FindNextFileW(find, &data));
        FindClose(find);
        std::sort(files.begin(), files.end(), [](const Old& a, const Old& b) { return a.at > b.at; });
        const size_t keep = sub[1] == L'c' ? 400 : sub[1] == L'p' ? 0 : 60;
        for (size_t i = 0; i < files.size(); ++i)
            if (i >= keep || number(clock) - files[i].at > 2ull * 24 * 3600 * 10000000) DeleteFileW(files[i].path.c_str());
    }
}

inline std::string quoted(const std::wstring& text) {
    std::string out = "\"";
    for (const char c : song_info::toUtf8(text)) {
        if (c == '"' || c == '\\') out += '\\';
        if (static_cast<unsigned char>(c) >= 32) out += c;
    }
    return out + "\"";
}
// Asks YouTube Music for one of its pages, in English so the parts of a line can be told apart. Null when it didn't come.
inline json::Value ask(const wchar_t* what, const std::string& fields) {
    const std::string body = "{\"context\":{\"client\":{\"clientName\":\"WEB_REMIX\",\"clientVersion\":\"1.20261214.01.00\",\"hl\":\"en\"}}," + fields + "}";
    DWORD status = 0;
    const auto answer = song_info::get(L"music.youtube.com", std::wstring(L"/youtubei/v1/") + what + L"?prettyPrint=false", status, &body);
    return status == 200 ? json::read(answer) : json::Value{};
}
inline std::vector<Hit> hitsOf(const std::vector<yt_music::Item>& items, const std::wstring& pageArt = {}) {
    std::vector<Hit> out;
    std::vector<std::pair<std::wstring, std::wstring>> covers;
    for (const auto& i : items) {
        Hit h;
        h.what = i.what;
        h.id = song_info::toWide(i.id);
        if (i.what == What::Song && (!goodId(h.id) || i.seconds > kLongest)) continue;
        h.title = song_info::toWide(i.title);
        h.artist = song_info::toWide(i.artist);
        h.album = song_info::toWide(i.album);
        h.sub = song_info::toWide(i.sub);
        h.seconds = i.seconds;
        if (!i.image.empty()) { h.art = h.id; covers.push_back({h.id, song_info::toWide(i.image)}); }
        else if (i.what == What::Song) h.art = pageArt.empty() ? h.id : pageArt;
        if (i.image.empty() && i.what == What::Song && pageArt.empty()) covers.push_back({h.id, L""});
        out.push_back(std::move(h));
    }
    const std::lock_guard<std::mutex> g(lock);   // the newest list's covers come first
    for (auto c = covers.rbegin(); c != covers.rend(); ++c) if (!painted.count(c->first)) pictures.push_front(std::move(*c));
    if (pictures.size() > 300) pictures.resize(300);
    return out;
}

inline std::vector<Hit> findVideos(const std::wstring& query, std::wstring& note) {
    const auto tool = online_import::executable(L"yt-dlp.exe");
    std::vector<Hit> hits;
    if (tool.empty()) { note = kNoTools; return hits; }
    std::string log;
    std::wstring command;
    for (const auto& value : {tool, std::wstring(L"--ignore-config"), std::wstring(L"--flat-playlist"), std::wstring(L"--no-warnings"),
             std::wstring(L"--socket-timeout"), std::wstring(L"10"), std::wstring(L"--encoding"), std::wstring(L"utf-8"), std::wstring(L"--print"),
             std::wstring(L"VW|%(id)s\t%(duration)s\t%(channel)s\t%(title)s"), std::wstring(L"--no-exec"), std::wstring(L"--"),
             L"ytsearch" + std::to_wstring(kResults) + L":" + query})
        online_import::argument(command, value);
    const int code = run(command, tool, finder.cancel, 30000, [&](const std::string& line) {
        Hit h;
        if (readHit(line, h)) hits.push_back(std::move(h));
        else if (log.size() < 8192) log += line + "\n";
    });
    if (hits.empty()) note = code == 0 ? L"Nothing found for that" : why(log);
    const std::lock_guard<std::mutex> g(lock);
    for (auto h = hits.rbegin(); h != hits.rend(); ++h) if (!painted.count(h->id)) pictures.push_front({h->id, L""});
    return hits;
}
inline void find(const Job& job) {
    static constexpr const char* kFilter[] = {"EgWKAQIIAWoKEAkQBRAKEAMQBA==", nullptr, "EgWKAQIYAWoKEAkQBRAKEAMQBA==", "EgWKAQIgAWoKEAkQBRAKEAMQBA==", "EgeKAQQoAEABagoQAxAEEAoQCRAF"};
    std::vector<Hit> hits;
    std::wstring note;
    const int kind = std::clamp(job.kind, 0, 4);
    bool answered = false;
    if (kFilter[kind]) {
        const auto page = ask(L"search", "\"query\":" + quoted(job.text) + ",\"params\":\"" + kFilter[kind] + "\"");
        answered = static_cast<bool>(page);
        if (answered) hits = hitsOf(yt_music::found(page));
    }
    if (hits.empty()) {
        if (kind == Videos || kind == Songs) hits = findVideos(job.text, note);
        else note = answered ? L"Nothing found for that" : L"Can't reach YouTube";
    }
    const std::lock_guard<std::mutex> g(lock);
    if (quit || job.turn != asked) return;
    now.searching = false;
    now.note = hits.empty() ? note : L"";
    now.hits = std::make_shared<const std::vector<Hit>>(std::move(hits));
}
inline void show(const std::wstring& id, Page page) {
    const std::lock_guard<std::mutex> g(lock);
    auto ready = std::make_shared<const Page>(std::move(page));
    for (auto& p : pages) if (p.first == id) { p.second = std::move(ready); return; }
}
inline void open(const std::wstring& id) {
    Page p;
    p.loading = false;
    const auto answer = ask(L"browse", "\"browseId\":" + quoted(id));
    const auto read = yt_music::browsed(answer);
    p.title = song_info::toWide(read.title);
    p.sub = song_info::toWide(read.sub);
    if (!read.playlist.empty()) p.playlist = L"https://music.youtube.com/playlist?list=" + song_info::toWide(read.playlist);
    if (!read.image.empty()) {
        p.art = id;
        const std::lock_guard<std::mutex> g(lock);
        if (!painted.count(id)) pictures.push_front({id, song_info::toWide(read.image)});
    }
    p.hits = hitsOf(read.items, p.art);
    if (p.hits.empty()) p.note = answer ? L"Nothing to play here" : L"Can't reach YouTube";
    show(id, std::move(p));
}
inline void mix(const std::wstring& id) {
    youtube::Mix m;
    m.id = id;
    auto hits = hitsOf(yt_music::mixed(ask(L"next", "\"videoId\":" + quoted(id) + ",\"playlistId\":" + quoted(L"RDAMVM" + id) + ",\"isAudioOnly\":true")));
    for (auto& h : hits) if (h.id != id) m.hits.push_back(std::move(h));
    const std::lock_guard<std::mutex> g(lock);
    mixes.push_back(std::move(m));
}

// SponsorBlock's list of the parts of a music video that aren't music. Only the first four digits of the video's hash are
// sent, so the server doesn't learn which one it is.
inline std::vector<std::pair<double, double>> talk(const std::wstring& id) {
    const auto name = song_info::toUtf8(id);
    unsigned char hash[32]{};
    std::vector<std::pair<double, double>> cuts;
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(name.data())), static_cast<ULONG>(name.size()), hash, sizeof hash) != 0) return cuts;
    wchar_t path[96];
    swprintf(path, 96, L"/api/skipSegments/%02x%02x?category=music_offtopic", hash[0], hash[1]);
    DWORD status = 0;
    const auto answer = json::read(song_info::get(L"sponsor.ajay.app", path, status));
    for (const auto& video : answer.list) if (video["videoID"].text == name)
        for (const auto& s : video["segments"].list)
            if (s["category"].text == "music_offtopic" && s["actionType"].text == "skip")
                cuts.push_back({strtod(s["segment"][0].text.c_str(), nullptr), strtod(s["segment"][1].text.c_str(), nullptr)});
    std::sort(cuts.begin(), cuts.end());
    return cuts;
}

inline Sound fetch(const std::wstring& id) {
    Sound s{id, {}, {}};
    const auto folder = cacheFolder(), file = folder + L"\\" + id + L".m4a";
    if (song_info::exists(file)) { s.file = file; return s; }
    const auto tool = online_import::executable(L"yt-dlp.exe"), ffmpeg = online_import::executable(L"ffmpeg.exe");
    const auto quickjs = online_import::executable(L"qjs.exe"), node = online_import::executable(L"node.exe");
    if (tool.empty() || ffmpeg.empty()) { s.error = kNoTools; return s; }
    // The first way needs none of YouTube's puzzles solved, so a song starts in about 4 seconds instead of 15. The second is
    // the tool's own, with the sign-in from setup, for what the first can't get. YouTube refuses about one download in
    // three at random and gives it a moment later: then the first way goes again.
    bool refused = true;
    for (int way = 0; way < 4; ++way) {
        const bool quick = way < 3;
        if (quick && !refused) continue;
        std::wstring command;
        for (const auto& value : {tool, std::wstring(L"--ignore-config"), std::wstring(L"--no-playlist"), std::wstring(L"--no-warnings"),
                 std::wstring(L"--socket-timeout"), std::wstring(L"10"), std::wstring(L"--encoding"), std::wstring(L"utf-8"), std::wstring(L"--no-progress"),
                 std::wstring(L"--force-overwrites"), std::wstring(L"--format"), std::wstring(L"140/ba[ext=m4a]/ba"), std::wstring(L"--extract-audio"),
                 std::wstring(L"--audio-format"), std::wstring(L"m4a"), std::wstring(L"--ffmpeg-location"), ffmpeg, std::wstring(L"--paths"), folder,
                 std::wstring(L"--paths"), L"temp:" + folder + L"\\part", std::wstring(L"--output"), std::wstring(L"%(id)s.%(ext)s")})
            online_import::argument(command, value);
        if (!quickjs.empty() || !node.empty()) {
            online_import::argument(command, L"--js-runtimes");
            online_import::argument(command, quickjs.empty() ? L"node:" + node : L"quickjs:" + quickjs);
        }
        if (quick) {
            online_import::argument(command, L"--extractor-args");
            online_import::argument(command, L"youtube:player_client=visionos");
        } else online_import::signIn(command);
        online_import::argument(command, L"--no-exec");
        online_import::argument(command, L"--");
        online_import::argument(command, link(id));
        std::string log;
        const int code = run(command, tool, fetcher.cancel, 90000, [&](const std::string& line) { if (log.size() < 16384) log += line + "\n"; });
        if (fetcher.cancel) return s;
        if (code == 0 && song_info::exists(file)) { s.file = file; s.error.clear(); return s; }
        s.error = why(log);
        refused = log.find("HTTP Error 403") != std::string::npos;
        if (online_import::refusal(log)) break;   // asking again makes it worse
    }
    return s;
}

inline void findLoop() {
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> g(lock);
            wake.wait(g, [] { return quit || !jobs.empty(); });
            if (quit) break;
            job = std::move(jobs.front());
            jobs.pop_front();
            finder.cancel = false;
        }
        if (job.what == Job::Search) find(job);
        else if (job.what == Job::Open) open(job.text);
        else mix(job.text);
    }
}
inline void paintLoop() {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const auto folder = cacheFolder();
    for (;;) {
        std::pair<std::wstring, std::wstring> next;
        {
            std::unique_lock<std::mutex> g(lock);
            wake.wait(g, [] { return quit || !pictures.empty(); });
            if (quit) break;
            next = std::move(pictures.front());
            pictures.pop_front();
            if (painted.count(next.first)) continue;
        }
        if (!net::allowed()) continue;
        const auto file = song_info::coverFile(folder, next.first);
        bool saved = song_info::exists(file);
        const auto host = next.second.find(L'/', 8);   // after "https://"
        if (!saved && host != std::wstring::npos) {
            DWORD status = 0;
            const auto image = song_info::get(next.second.substr(8, host - 8).c_str(), next.second.substr(host), status);
            saved = status == 200 && song_info::saveSquare(image, file);
        }
        if (!saved && goodId(next.first)) song_info::fetchCover(next.first, file, saved);
        if (!saved) continue;
        const std::lock_guard<std::mutex> g(lock);
        painted.insert(next.first);
    }
    if (SUCCEEDED(com)) CoUninitialize();
}
inline void fetchLoop() {
    for (;;) {
        std::wstring id;
        {
            std::unique_lock<std::mutex> g(lock);
            wake.wait(g, [] { return quit || !wanted.empty(); });
            if (quit) break;
            id = wanted.front();
            wanted.pop_front();
            fetcher.cancel = false;
        }
        // Asked for meanwhile, so it takes no time of its own.
        static std::map<std::wstring, std::vector<std::pair<double, double>>> known;
        std::future<std::vector<std::pair<double, double>>> parts;
        if (skipTalk && !known.count(id)) parts = std::async(std::launch::async, talk, id);
        auto s = fetch(id);
        if (parts.valid()) known[id] = parts.get();
        if (skipTalk) if (const auto k = known.find(id); k != known.end()) s.cuts = k->second;
        const std::lock_guard<std::mutex> g(lock);
        if (!fetcher.cancel) done.push_back(std::move(s));
    }
}
}  // namespace detail

inline void start() {
    using namespace detail;
    if (started) return;
    const auto folder = cacheFolder();
    for (const wchar_t* sub : {L"", L"\\part", L"\\covers"}) CreateDirectoryW((folder + sub).c_str(), nullptr);
    tidy(folder);
    quit = false;
    now = {};
    jobs.clear();
    painted.clear();
    finder.cancel = fetcher.cancel = false;
    song_info::begin();
    finder.thread = std::thread(findLoop);
    fetcher.thread = std::thread(fetchLoop);
    painter.thread = std::thread(paintLoop);
    started = true;
}
namespace detail {
inline void clear() {   // under the lock
    finder.cancel = fetcher.cancel = true;
    ++asked;
    now = {};
    jobs.clear();
    pages.clear();
    mixes.clear();
    pictures.clear();
    wanted.clear();
    done.clear();
}
}
inline void stop() {
    using namespace detail;
    if (!started) return;
    {
        const std::lock_guard<std::mutex> g(lock);
        quit = true;
        clear();
    }
    song_info::cancel();
    wake.notify_all();
    for (auto* desk : {&finder, &fetcher, &painter}) if (desk->thread.joinable()) desk->thread.join();
    started = false;
    song_info::begin();   // the player's lyrics and covers ask through it too
}
// Offline Mode: nothing goes on.
inline void cancel() {
    const std::lock_guard<std::mutex> g(detail::lock);
    detail::clear();
}
inline void skipTalk(bool on) { detail::skipTalk = on; }

// The one before is dropped.
inline void search(const std::wstring& query, int kind = Songs) {
    using namespace detail;
    if (!net::allowed()) {
        const std::lock_guard<std::mutex> g(lock);
        now = {false, query, L"Offline Mode is on", kind, nullptr};
        return;
    }
    start();
    {
        const std::lock_guard<std::mutex> g(lock);
        now = {true, query, {}, kind, nullptr};
        jobs.erase(std::remove_if(jobs.begin(), jobs.end(), [](const Job& j) { return j.what == Job::Search; }), jobs.end());
        jobs.push_front({Job::Search, query, kind, ++asked});
        finder.cancel = true;
    }
    wake.notify_all();
}
// An album's, artist's or playlist's page; page() has it, loading at first. Kept while it is among the last twelve.
inline void open(const std::wstring& id) {
    using namespace detail;
    start();
    {
        const std::lock_guard<std::mutex> g(lock);
        for (size_t i = 0; i < pages.size(); ++i) if (pages[i].first == id) {
            auto kept = pages[i];
            pages.erase(pages.begin() + i);
            if (!kept.second->note.empty()) break;      // it didn't come: ask again
            pages.push_back(std::move(kept));
            return;
        }
        Page p;
        if (!net::allowed()) { p.loading = false; p.note = L"Offline Mode is on"; }
        pages.push_back({id, std::make_shared<const Page>(std::move(p))});
        if (pages.size() > 12) pages.erase(pages.begin());
        if (net::allowed()) jobs.push_back({Job::Open, id, 0, 0});
    }
    wake.notify_all();
}
inline PagePtr page(const std::wstring& id) {
    const std::lock_guard<std::mutex> g(detail::lock);
    for (const auto& p : detail::pages) if (p.first == id) return p.second;
    return nullptr;
}
inline std::vector<std::pair<std::wstring, PagePtr>> openPages() { const std::lock_guard<std::mutex> g(detail::lock); return detail::pages; }
inline void mix(const std::wstring& id) {
    using namespace detail;
    if (!goodId(id) || !net::allowed()) return;
    start();
    { const std::lock_guard<std::mutex> g(lock); jobs.push_back({Job::Mix, id, 0, 0}); }
    wake.notify_all();
}
inline bool takeMix(Mix& m) {
    const std::lock_guard<std::mutex> g(detail::lock);
    if (detail::mixes.empty()) return false;
    m = std::move(detail::mixes.front());
    detail::mixes.pop_front();
    return true;
}
// A cover's file once it is here, else empty.
inline std::wstring cover(const std::wstring& art) {
    if (art.empty()) return {};
    const std::lock_guard<std::mutex> g(detail::lock);
    return detail::painted.count(art) ? song_info::coverFile(cacheFolder(), art) : std::wstring{};
}
// urgent: to be played now, so whatever else was being fetched is dropped. Else it waits its turn.
inline void sound(const std::wstring& id, bool urgent) {
    using namespace detail;
    if (!goodId(id) || !net::allowed()) return;
    start();
    {
        const std::lock_guard<std::mutex> g(lock);
        if (urgent) { wanted.clear(); done.clear(); fetcher.cancel = true; }
        wanted.push_back(id);
    }
    wake.notify_all();
}
inline Results results() { const std::lock_guard<std::mutex> g(detail::lock); return detail::now; }
inline bool take(Sound& s) {
    const std::lock_guard<std::mutex> g(detail::lock);
    if (detail::done.empty()) return false;
    s = std::move(detail::done.front());
    detail::done.pop_front();
    return true;
}

}  // namespace youtube
