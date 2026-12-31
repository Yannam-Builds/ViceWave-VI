#pragma once

#include <algorithm>
#include <cstdio>
#include <cstdarg>
#include <atomic>
#include <memory>
#include "download_io.h"
#include <cstring>
#include <cwctype>
#include <initializer_list>
#include <vector>
#include <string>

#include "../net_gate.h"

namespace online_import {

// One explicit download at a time. The child process does all network and conversion work.
inline HANDLE job = nullptr, process = nullptr;
inline const char* message = "Idle";
inline bool succeeded = false;        // how the last one ended
inline const char* failure = "Import failed.";
inline char detail[200] = "";        // the failure in words, from the tool's last ERROR line
inline bool wholeList = false;        // the one running, or the last one, was a playlist
inline int saved = 0, missed = 0;     // of a playlist's songs, once it has ended
inline bool paused = false;           // YouTube stopped answering partway through a playlist: the rest is for later
inline std::wstring logPath;          // %TEMP%\ViceWave-import.log: the tool's whole output, kept for the last run

// Small, bounded event log. Never include URLs, commands, cookie paths or song titles.
inline void diagnosticSync(const char* event, const char* format, ...) {
    wchar_t temp[MAX_PATH + 1]{};
    const DWORD n = GetTempPathW(MAX_PATH + 1, temp);
    if (!n || n > MAX_PATH) return;
    const auto path = std::wstring(temp) + L"ViceWave-download-diagnostics.log";
    HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA | FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(file, &size) && size.QuadPart > 1024 * 1024) {
        CloseHandle(file);
        file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
    }
    char details[240]{};
    va_list args;
    va_start(args, format);
    vsnprintf(details, sizeof details, format, args);
    va_end(args);
    SYSTEMTIME now{};
    GetLocalTime(&now);
    char line[384]{};
    const int count = snprintf(line, sizeof line, "%04u-%02u-%02u %02u:%02u:%02u.%03u pid=%lu tid=%lu %s %s\r\n",
        now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds,
        GetCurrentProcessId(), GetCurrentThreadId(), event, details);
    if (count > 0) {
        DWORD written = 0;
        WriteFile(file, line, static_cast<DWORD>(std::min<int>(count, sizeof line - 1)), &written, nullptr);
    }
    CloseHandle(file);
}
inline void diagnostic(const char* event, const char* format, ...) {
    char details[240]{};
    va_list args;
    va_start(args, format);
    vsnprintf(details, sizeof details, format, args);
    va_end(args);
    const std::string name(event), text(details);
    download_io::post([name, text] { diagnosticSync(name.c_str(), "%s", text.c_str()); });
}

struct TailSnapshot { unsigned generation; std::string text; };
inline std::shared_ptr<const TailSnapshot> tailSnapshot;
inline std::atomic<bool> tailPending{false};
inline unsigned tailGeneration = 0; // script thread only
inline ULONGLONG tailNext = 0;
inline void resetTail() { ++tailGeneration; tailNext = 0; }

inline int diagnosticSong = -1, diagnosticBucket = -1;
inline ULONGLONG diagnosticStart = 0;
inline void diagnosticProgress(int song, int total, int percent) {
    const int bucket = percent / 25;
    if (song == diagnosticSong && bucket == diagnosticBucket) return;
    diagnosticSong = song;
    diagnosticBucket = bucket;
    diagnostic("progress", "song=%d total=%d percent=%d elapsed_ms=%llu", song, total, percent,
        static_cast<unsigned long long>(GetTickCount64() - diagnosticStart));
}

inline bool supportedUrl(const std::wstring& url) {
    constexpr wchar_t scheme[] = L"https://";
    if (url.size() > 2048 || url.compare(0, std::size(scheme) - 1, scheme) != 0) return false;
    for (wchar_t c : url) {
        if (c <= 32 || c >= 127 || c == L'\\' || c == L'"') return false;
    }
    const auto slash = url.find(L'/', std::size(scheme) - 1);
    if (slash == std::wstring::npos || slash + 1 == url.size()) return false;
    const auto host = url.substr(std::size(scheme) - 1, slash - (std::size(scheme) - 1));
    for (const wchar_t* allowed : {L"www.youtube.com", L"youtube.com", L"music.youtube.com",
             L"m.youtube.com", L"youtu.be"})
        if (_wcsicmp(host.c_str(), allowed) == 0) return true;
    return false;
}

inline std::wstring addonFolder();

// <build>\ViceWaveTools, beside the mods folder.
inline std::wstring toolsFolder() {
    const auto install = addonFolder();
    return install.empty() ? std::wstring{} : install + L"..\\ViceWaveTools\\";
}

inline std::wstring envVar(const wchar_t* name) {
    const auto n = GetEnvironmentVariableW(name, nullptr, 0);
    if (!n || n > 32768) return {};
    std::wstring out(n, L'\0');
    const auto got = GetEnvironmentVariableW(name, out.data(), n);
    out.resize(got);
    return out;
}

inline std::wstring checkFileInDir(const std::wstring& dir, const wchar_t* name) {
    if (dir.empty()) return {};
    std::wstring candidate = dir;
    if (candidate.back() != L'\\' && candidate.back() != L'/') candidate += L'\\';
    candidate += name;
    wchar_t full[MAX_PATH]{};
    if (GetFullPathNameW(candidate.c_str(), MAX_PATH, full, nullptr)) {
        const DWORD attr = GetFileAttributesW(full);
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) return full;
    }
    return {};
}

// The tools setup downloaded, in ViceWave's own folder. Nowhere else on the PC is looked at.
inline std::wstring executable(const wchar_t* name) { return checkFileInDir(toolsFolder(), name); }

// Node.js, for the music server helper only.
inline std::wstring nodeOnPath() {
    if (auto own = executable(L"node.exe"); !own.empty()) return own;
    std::wstring result(32768, L'\0');
    const auto size = SearchPathW(nullptr, L"node.exe", nullptr, static_cast<DWORD>(result.size()), result.data(), nullptr);
    if (!size || size >= result.size()) return {};
    result.resize(size);
    return result;
}

inline void argument(std::wstring& command, const std::wstring& value) {
    if (!command.empty()) command += L' ';
    command += L'"';
    size_t slashes = 0;
    for (wchar_t c : value) {
        if (c == L'\\') { ++slashes; continue; }
        command.append(c == L'"' ? 2 * slashes + 1 : slashes, L'\\');
        slashes = 0;
        command += c;
    }
    command.append(2 * slashes, L'\\');
    command += L'"';
}

inline void closeHandles() {
    if (process) CloseHandle(process);
    if (job) CloseHandle(job);
    process = job = nullptr;
}

inline void launch(const std::wstring& binary, std::wstring& command, const std::wstring& folder,
                   const char* notice, const char* failureText) {
    failure = failureText;
    resetTail();
    diagnosticStart = GetTickCount64();
    diagnosticSong = diagnosticBucket = -1;
    diagnostic("worker_launch", "playlist=%d", wholeList ? 1 : 0);
    job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit)) {
        const DWORD error = GetLastError();
        diagnostic("worker_setup_failed", "win32=%lu", error);
        closeHandles();
        message = "Could not set up the download worker.";
        return;
    }
    // The tool's output goes to a log only it inherits, so a failure can say why.
    wchar_t temp[MAX_PATH + 1]{};
    const DWORD tempLength = GetTempPathW(MAX_PATH + 1, temp);
    logPath = tempLength && tempLength <= MAX_PATH ? std::wstring(temp) + L"ViceWave-import.log" : std::wstring{};
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    HANDLE log = logPath.empty() ? INVALID_HANDLE_VALUE :
        CreateFileW(logPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof startup;
    std::vector<unsigned char> attributes;
    if (log != INVALID_HANDLE_VALUE) {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        attributes.resize(size);
        auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        if (InitializeProcThreadAttributeList(list, 1, 0, &size) &&
            UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &log, sizeof log, nullptr, nullptr)) {
            startup.lpAttributeList = list;
            startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
            startup.StartupInfo.hStdOutput = startup.StartupInfo.hStdError = log;
            startup.StartupInfo.hStdInput = nullptr;
        }
    }
    PROCESS_INFORMATION child{};
    const BOOL started = CreateProcessW(binary.c_str(), command.data(), nullptr, nullptr, startup.lpAttributeList != nullptr,
            CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr, folder.c_str(),
            &startup.StartupInfo, &child);
    const DWORD startError = started ? ERROR_SUCCESS : GetLastError();
    if (startup.lpAttributeList) DeleteProcThreadAttributeList(startup.lpAttributeList);
    if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
    if (!started) {
        diagnostic("process_start_failed", "win32=%lu", startError);
        closeHandles();
        message = "Could not start the import tool.";
        return;
    }
    process = child.hProcess;
    const bool running = AssignProcessToJobObject(job, process) && ResumeThread(child.hThread) != DWORD(-1);
    const DWORD resumeError = running ? ERROR_SUCCESS : GetLastError();
    CloseHandle(child.hThread);
    if (!running) {
        diagnostic("worker_resume_failed", "win32=%lu", resumeError);
        TerminateProcess(process, 1);
        closeHandles();
        message = "Could not start the download worker.";
        return;
    }
    diagnostic("worker_started", "child_pid=%lu", child.dwProcessId);
    message = notice;
}

// The video id in "title [id].mp3", or nothing.
inline std::wstring idOf(const std::wstring& name) {
    constexpr size_t tail = 17;   // [id].mp3
    if (name.size() < tail || _wcsicmp(name.c_str() + name.size() - 5, L"].mp3") != 0 || name[name.size() - tail] != L'[') return {};
    const auto id = name.substr(name.size() - tail + 1, 11);
    for (wchar_t c : id) if (!(c < 128 && iswalnum(c)) && c != L'-' && c != L'_') return {};
    return id;
}
// Writes the songs in the folder in the tool's own "already downloaded" form. Made new each time: a song you deleted
// comes back.
inline std::wstring listHave(const std::wstring& musicFolder, const std::wstring& downloadFolder) {
    wchar_t temp[MAX_PATH + 1]{};
    const DWORD length = GetTempPathW(MAX_PATH + 1, temp);
    if (!length || length > MAX_PATH) return {};
    const auto path = std::wstring(temp) + L"ViceWave-have.txt";
    FILE* out = nullptr;
    if (_wfopen_s(&out, path.c_str(), L"wb") || !out) return {};
    const auto configured = musicFolder + L"\\" + downloadFolder;
    const auto legacy = musicFolder + L"\\Online";
    const auto scan = [&](const std::wstring& folder) {
        WIN32_FIND_DATAW data{};
        if (const HANDLE find = FindFirstFileW((folder + L"\\*.mp3").c_str(), &data); find != INVALID_HANDLE_VALUE) {
            do {
                if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                    if (const auto id = idOf(data.cFileName); !id.empty() && (data.nFileSizeLow || data.nFileSizeHigh))
                        fprintf(out, "youtube %ls\n", id.c_str());
            } while (FindNextFileW(find, &data));
            FindClose(find);
        }
    };
    scan(configured);
    if (_wcsicmp(configured.c_str(), legacy.c_str()) != 0) {
        scan(legacy);
    }
    fclose(out);
    return path;
}

// YouTube sign-in chosen in setup: allowlist only --cookies / --cookies-from-browser from yt-dlp.conf
// so untrusted config lines cannot inject --exec or override safety flags.
inline void signIn(std::wstring& command) {
    if (const auto tools = toolsFolder(); !tools.empty()) {
        std::wstring full(32768, L'\0');
        const auto config = tools + L"yt-dlp.conf";
        const DWORD len = GetFullPathNameW(config.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr);
        if (len > 0 && len < full.size()) {
            full.resize(len);
            const DWORD attr = GetFileAttributesW(full.c_str());
            if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                FILE* cf = nullptr;
                if (_wfopen_s(&cf, full.c_str(), L"rb") == 0 && cf) {
                    char line[1024]{};
                    while (fgets(line, sizeof line, cf)) {
                        std::string s(line);
                        while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
                        size_t start = 0;
                        while (start < s.size() && (s[start] == ' ' || s[start] == '\t')) ++start;
                        s = s.substr(start);
                        if (s.empty() || s[0] == '#') continue;
                        auto toW = [](const std::string& u) -> std::wstring {
                            const int n = MultiByteToWideChar(CP_UTF8, 0, u.c_str(), -1, nullptr, 0);
                            if (n <= 1) return {};
                            std::wstring w(size_t(n - 1), L'\0');
                            MultiByteToWideChar(CP_UTF8, 0, u.c_str(), -1, w.data(), n);
                            return w;
                        };
                        if (s.rfind("--cookies-from-browser ", 0) == 0) {
                            std::string val = s.substr(23);
                            while (!val.empty() && val.front() == ' ') val.erase(val.begin());
                            if (!val.empty() && val.front() == '"' && val.back() == '"' && val.size() >= 2)
                                val = val.substr(1, val.size() - 2);
                            if (!val.empty()) { argument(command, L"--cookies-from-browser"); argument(command, toW(val)); break; }
                        } else if (s.rfind("--cookies ", 0) == 0) {
                            std::string val = s.substr(10);
                            while (!val.empty() && val.front() == ' ') val.erase(val.begin());
                            if (!val.empty() && val.front() == '"' && val.back() == '"' && val.size() >= 2)
                                val = val.substr(1, val.size() - 2);
                            if (!val.empty()) { argument(command, L"--cookies"); argument(command, toW(val)); break; }
                        }
                    }
                    fclose(cf);
                }
            }
        }
    }
}

inline void start(const std::wstring& url, const std::wstring& folder, int playlistLimit = 0,
                  const std::wstring& downloadFolder = L"Online") {
    if (!net::allowed()) { message = "Offline Mode is on. Switch it off to go online."; return; }
    if (process) { message = "A download is already running."; return; }
    if (!supportedUrl(url)) { message = "Choose a YouTube or YouTube Music HTTPS track link."; return; }
    const auto downloader = executable(L"yt-dlp.exe");
    const auto ffmpeg = executable(L"ffmpeg.exe");
    const auto quickjs = executable(L"qjs.exe"), node = executable(L"node.exe");   // YouTube needs one to solve its puzzles
    if (downloader.empty() || ffmpeg.empty() || (quickjs.empty() && node.empty())) {
        message = "YouTube tools are missing. Run ViceWave setup and choose to download them (about 140 MB).";
        return;
    }

    // Playlist imports use yt-dlp's playlist metadata to create a named folder directly under the music root.
    // A single link uses the configured folder for one-off imports.
    const bool isPlaylist = playlistLimit > 0;
    const std::wstring output = isPlaylist ? folder : folder + L"\\" + downloadFolder;
    const auto attributes = GetFileAttributesW(folder.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        message = "Open or create the Music Folder first.";
        return;
    }
    std::wstring command;
    for (const auto& value : {downloader, std::wstring(L"--ignore-config"),
             std::wstring(L"--no-overwrites"), std::wstring(L"--windows-filenames"),
             std::wstring(L"--socket-timeout"), std::wstring(L"15"), std::wstring(L"--retries"), std::wstring(L"3"),
             std::wstring(L"--fragment-retries"), std::wstring(L"3"), std::wstring(L"--newline"),
             std::wstring(L"--encoding"), std::wstring(L"utf-8"), std::wstring(L"--progress-template"),
             std::wstring(L"download:VW|%(progress._percent_str)s\t%(info.playlist_autonumber)s\t%(info.n_entries)s\t%(info.playlist_title)s\t%(info.title)s"),
             std::wstring(L"--extract-audio"), std::wstring(L"--audio-format"), std::wstring(L"mp3"),
             std::wstring(L"--embed-metadata"), std::wstring(L"--max-filesize"), std::wstring(L"100M"),
             std::wstring(L"--ffmpeg-location"), ffmpeg, std::wstring(L"--paths"), output,
             std::wstring(L"--output"), isPlaylist
                 ? std::wstring(L"%(playlist_title|Online)s/%(title).100B [%(id)s].%(ext)s")
                 : std::wstring(L"%(title).100B [%(id)s].%(ext)s")})
        argument(command, value);
    if (isPlaylist) {
        argument(command, L"--yes-playlist");
        argument(command, L"--playlist-end");
        argument(command, std::to_wstring(playlistLimit));
        argument(command, L"--ignore-errors");     // one song that is gone doesn't end the rest
        // Check the configured download folder and the legacy Online folder for existing video IDs.
        if (const auto have = listHave(folder, downloadFolder); !have.empty()) {
            argument(command, L"--download-archive");
            argument(command, have);
        }
        // Completed files in the new playlist folder are protected by --no-overwrites.
    } else argument(command, L"--no-playlist");
    // Made in a folder of its own and moved over when it's done: the library opens a new song as soon as it sees one, and
    // the tool couldn't finish it then (a second copy, "song.temp.mp3", was left behind).
    wchar_t temp[MAX_PATH + 1]{};
    if (const DWORD length = GetTempPathW(MAX_PATH + 1, temp); length && length <= MAX_PATH) {
        argument(command, L"--paths");
        argument(command, std::wstring(L"temp:") + temp + L"ViceWave-download");
    }
    argument(command, L"--js-runtimes");
    argument(command, quickjs.empty() ? L"node:" + node : L"quickjs:" + quickjs);
    signIn(command);
    argument(command, L"--no-exec");
    argument(command, L"--");
    argument(command, url);

    wholeList = isPlaylist;
    paused = false;
    launch(downloader, command, folder, "Downloading...", "Import failed. Check the link, or update the YouTube tools in ViceWave setup.");
}

inline std::wstring addonFolder() {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&addonFolder), &module)) {
        return {};
    }
    std::wstring install(32768, L'\0');
    const DWORD length = GetModuleFileNameW(module, install.data(), static_cast<DWORD>(install.size()));
    if (!length || length >= install.size()) return {};
    install.resize(length);
    install.resize(install.find_last_of(L"\\/") + 1);
    return install;
}

inline void startServer(const wchar_t* kind, const std::wstring& data, const std::wstring& folder) {
    if (!net::allowed()) { message = "Offline Mode is on. Switch it off to go online."; return; }
    if (process) { message = "An import is already running."; return; }
    if (!kind || (wcscmp(kind, L"plex") != 0 && wcscmp(kind, L"subsonic") != 0)) {
        message = "Unsupported server type.";
        return;
    }
    const auto fAttr = GetFileAttributesW(folder.c_str());
    if (fAttr == INVALID_FILE_ATTRIBUTES || !(fAttr & FILE_ATTRIBUTE_DIRECTORY)) {
        message = "Open or create the Music Folder first.";
        return;
    }
    const auto node = nodeOnPath();
    if (node.empty()) { message = "Install Node.js on PATH for Plex and Subsonic."; return; }
    const auto install = addonFolder();
    if (install.empty()) { message = "Could not find the server import helper."; return; }
    const auto script = install + L"server-library.mjs";
    if (GetFileAttributesW(script.c_str()) == INVALID_FILE_ATTRIBUTES) {
        message = "Install server-library.mjs beside SpotifyRadio.asi.";
        return;
    }
    std::wstring base = data;
    if (!base.empty() && base.back() != L'\\' && base.back() != L'/') base += L'\\';
    const auto config = base + kind + L".json";
    if (GetFileAttributesW(config.c_str()) == INVALID_FILE_ATTRIBUTES) {
        message = "Add plex.json or subsonic.json to the ViceWave data folder.";
        return;
    }
    std::wstring command;
    for (const auto& value : {node, script, std::wstring(kind), config, folder}) argument(command, value);
    wholeList = false;
    launch(node, command, folder, "Synchronizing server library...", "Server import failed. Check the connection and private configuration.");
}

// How a playlist's songs went, from the tool's whole output, line by line: each has a part of its own there, and the ones
// that were in the folder already are one line.
struct Tally {
    bool open = false, bad = false;
    void close() { if (open) ++(bad ? missed : saved); open = bad = false; }
    void line(const char* text) {
        if (std::strncmp(text, "VW|", 3) == 0) return;   // progress: nearly all of it
        if (std::strstr(text, "Downloading item ")) { close(); open = true; }
        else if (std::strstr(text, "already been recorded in the archive")) ++saved;
        else if (std::strstr(text, "ERROR:") || std::strstr(text, "File is larger than max-filesize")) bad = true;
    }
};
inline void tally(const std::string& text) {
    saved = missed = 0;
    Tally t;
    for (size_t at = 0; at < text.size();) {
        const auto end = std::min(text.find('\n', at), text.size());
        t.line(text.substr(at, end - at).c_str());
        at = end + 1;
    }
    t.close();
}
inline void countList() {
    saved = missed = 0;
    FILE* fp = nullptr;
    if (logPath.empty() || _wfopen_s(&fp, logPath.c_str(), L"rb") || !fp) return;
    setvbuf(fp, nullptr, _IOFBF, 1 << 16);
    Tally t;
    char buffer[2048];   // a longer line comes in parts, which is fine: the words looked for are at its start
    while (fgets(buffer, sizeof buffer, fp)) t.line(buffer);
    fclose(fp);
    if (!paused) t.close();   // stopped partway: the song it was on isn't there
}

// YouTube has had enough of us: every song after this one would fail too, and asking on makes it longer.
inline const char* refusal(const std::string& log) {
    if (log.find("rate-limited by YouTube") != std::string::npos) return "YouTube needs a break. Go on in an hour";
    if (log.find("not a bot") != std::string::npos) return "YouTube wants a sign-in. See ViceWave setup";
    return nullptr;
}
inline std::string readLogTail(const std::wstring& path) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER size{}, from{};
    char buffer[4096];
    DWORD got = 0;
    if (GetFileSizeEx(file, &size)) {
        from.QuadPart = std::max<LONGLONG>(0, size.QuadPart - static_cast<LONGLONG>(sizeof buffer));
        if (!SetFilePointerEx(file, from, nullptr, FILE_BEGIN) || !ReadFile(file, buffer, sizeof buffer, &got, nullptr)) got = 0;
    }
    CloseHandle(file);
    return std::string(buffer, got);
}

inline std::string logTail() {
    const auto snapshot = std::atomic_load(&tailSnapshot);
    const auto now = GetTickCount64();
    if (!logPath.empty() && now >= tailNext && !tailPending.exchange(true)) {
        const auto path = logPath;
        const unsigned generation = tailGeneration;
        if (download_io::post([path, generation] {
            try {
                auto result = std::make_shared<const TailSnapshot>(TailSnapshot{generation, readLogTail(path)});
                std::atomic_store(&tailSnapshot, result);
            } catch (...) {}
            tailPending.store(false);
        })) tailNext = now + 400;
        else tailPending.store(false);
    }
    return snapshot && snapshot->generation == tailGeneration ? snapshot->text : std::string{};
}

// Nothing was saved, though the tool ends as if all went well.
inline bool tooBig(const std::string& log) { return log.find("File is larger than max-filesize") != std::string::npos; }

// The last "ERROR:" line of the tool's log, in words a player can act on.
inline void explainFailure(const std::wstring& path, char (&detail)[200]) {
    detail[0] = 0;
    if (path.empty()) return;
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, path.c_str(), L"rb") || !fp) return;
    std::string text, line;
    char buffer[4096];
    for (size_t n; (n = fread(buffer, 1, sizeof buffer, fp)) > 0;) {
        text.append(buffer, n);
        if (text.size() > (1u << 20)) text.erase(0, text.size() - (1u << 19));
    }
    fclose(fp);
    for (size_t at = text.rfind("ERROR:"); at != std::string::npos;) {
        const auto end = text.find_first_of("\r\n", at);
        line = text.substr(at + 6, end == std::string::npos ? std::string::npos : end - at - 6);
        break;
    }
    if (line.empty()) return;
    const auto has = [&](const char* what) { return line.find(what) != std::string::npos; };
    if (has("403")) snprintf(detail, sizeof detail, "YouTube refused the download. Run ViceWave setup to update the YouTube tools, then try again.");
    else if (has("timed out") || has("getaddrinfo") || has("Unable to connect") || has("Connection"))
        snprintf(detail, sizeof detail, "Couldn't reach YouTube's servers. Check your connection and try again.");
    else if (has("unavailable") || has("Private video")) snprintf(detail, sizeof detail, "That video is unavailable or private.");
    else if (has("Sign in")) snprintf(detail, sizeof detail, "YouTube wants a sign-in for this video. Choose YouTube sign-in in ViceWave setup.");
    else if (has("cookie")) snprintf(detail, sizeof detail, "YouTube sign-in failed: the cookies could not be read. Run setup again.");
    else snprintf(detail, sizeof detail, "Import failed:%.170s", line.c_str());
}

struct Completion {
    std::atomic<bool> ready{false};
    int saved = 0, missed = 0;
    bool big = false;
    char error[200]{};
};
inline std::shared_ptr<Completion> completing;
inline DWORD completionCode = 1;
inline const char* completionRefusal = nullptr;

inline void analyzeCompletion(const std::wstring& path, bool list, bool interrupted, Completion& result) {
    if (list) {
        bool open = false, bad = false;
        const auto close = [&] { if (open) ++(bad ? result.missed : result.saved); open = bad = false; };
        FILE* fp = nullptr;
        if (!path.empty() && !_wfopen_s(&fp, path.c_str(), L"rb") && fp) {
            setvbuf(fp, nullptr, _IOFBF, 1 << 16);
            char line[2048];
            while (fgets(line, sizeof line, fp)) {
                if (std::strncmp(line, "VW|", 3) == 0) continue;
                if (std::strstr(line, "Downloading item ")) { close(); open = true; }
                else if (std::strstr(line, "already been recorded in the archive")) ++result.saved;
                else if (std::strstr(line, "ERROR:") || std::strstr(line, "File is larger than max-filesize")) bad = true;
            }
            fclose(fp);
            if (!interrupted) close();
        }
    } else result.big = tooBig(readLogTail(path));
    explainFailure(path, result.error);
    result.ready.store(true, std::memory_order_release);
}

// True once, after the worker has analyzed the completed import.
inline bool poll() {
    if (!process) return false;
    if (completing) {
        if (!completing->ready.load(std::memory_order_acquire)) return false;
        const auto result = completing;
        completing.reset();
        saved = result->saved;
        missed = result->missed;
        closeHandles();
        if (completionRefusal) {
            succeeded = false;
            snprintf(detail, sizeof detail, "%d saved. %s.", saved, completionRefusal);
            message = detail;
            completionRefusal = nullptr;
            return true;
        }
        succeeded = completionCode == 0 || (wholeList && saved > 0);
        if (succeeded && !wholeList && result->big) {
            succeeded = false;
            message = "That song is over the 100 MB limit, so it wasn't saved.";
        } else if (succeeded) message = "Import finished. The library will rescan.";
        else {
            memcpy(detail, result->error, sizeof detail);
            message = detail[0] ? detail : failure;
        }
        return true;
    }
    const auto state = WaitForSingleObject(process, 0);
    const char* why = nullptr;
    DWORD code = 1;
    if (state == WAIT_TIMEOUT) {
        static ULONGLONG next = 0;
        const auto now = GetTickCount64();
        if (!wholeList || now < next) return false;
        next = now + 1000;
        why = refusal(logTail());
        if (!why) return false;
        paused = true;
        diagnostic("worker_paused", "reason=refusal elapsed_ms=%llu", static_cast<unsigned long long>(now - diagnosticStart));
        if (job) TerminateJobObject(job, 1);
    } else {
        GetExitCodeProcess(process, &code);
        diagnostic("worker_exit", "code=%lu elapsed_ms=%llu", code, static_cast<unsigned long long>(GetTickCount64() - diagnosticStart));
    }
    auto result = std::make_shared<Completion>();
    const auto path = logPath;
    const bool list = wholeList, interrupted = why != nullptr;
    if (!download_io::post([result, path, list, interrupted] {
        try { analyzeCompletion(path, list, interrupted, *result); }
        catch (...) { result->ready.store(true, std::memory_order_release); }
    })) return false;
    completionCode = code;
    completionRefusal = why;
    completing = result;
    return false;
}
inline void cancel() {
    completing.reset();
    completionRefusal = nullptr;
    if (!process) return;
    diagnostic("worker_cancel", "elapsed_ms=%llu", static_cast<unsigned long long>(GetTickCount64() - diagnosticStart));
    closeHandles();
    message = "Download cancelled.";
}

inline const char* status() { return message; }

}  // namespace online_import
