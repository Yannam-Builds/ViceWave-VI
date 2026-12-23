#pragma once

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <initializer_list>
#include <vector>
#include <string>

#include "../net_gate.h"

#pragma comment(lib, "advapi32.lib")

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

// Check <build>\ViceWaveTools beside the mods folder, then PATH.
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

// PATH as Windows has it now. The game keeps the PATH from when its launcher started, so a tool installed since isn't in it.
inline std::wstring savedPath(HKEY root, const wchar_t* key) {
    DWORD bytes = 0;
    if (RegGetValueW(root, key, L"Path", RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS || bytes < sizeof(wchar_t)) return {};
    std::wstring out(bytes / sizeof(wchar_t) + 1, L'\0');
    bytes = static_cast<DWORD>(out.size() * sizeof(wchar_t));
    if (RegGetValueW(root, key, L"Path", RRF_RT_REG_SZ, nullptr, out.data(), &bytes) != ERROR_SUCCESS) return {};
    out.resize(wcsnlen(out.c_str(), out.size()));
    return out;
}

inline std::wstring findInPaths(const std::wstring& paths, const wchar_t* name) {
    for (size_t at = 0; at < paths.size();) {
        const auto end = std::min(paths.find(L';', at), paths.size());
        auto dir = paths.substr(at, end - at);
        at = end + 1;
        dir.erase(std::remove(dir.begin(), dir.end(), L'"'), dir.end());
        if (dir.size() < 3 || (dir[1] != L':' && dir[0] != L'\\')) continue;   // full paths only
        if (auto found = checkFileInDir(dir, name); !found.empty()) return found;
    }
    return {};
}

inline std::vector<std::wstring> subfolders(const std::wstring& dir, const wchar_t* pattern) {
    std::vector<std::wstring> out;
    WIN32_FIND_DATAW data{};
    const HANDLE find = FindFirstFileW((dir + L"\\" + pattern).c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return out;
    do {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && data.cFileName[0] != L'.') out.push_back(dir + L"\\" + data.cFileName);
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return out;
}

// WinGet's own package folders: without the right to make links it puts nothing in WinGet/Links.
inline std::wstring findInWinget(const std::wstring& packages, const wchar_t* name) {
    for (const wchar_t* pattern : {L"*yt-dlp*", L"*ffmpeg*"}) {
        for (const auto& package : subfolders(packages, pattern)) {
            if (auto found = checkFileInDir(package, name); !found.empty()) return found;
            for (const auto& sub : subfolders(package, L"*")) {
                if (auto found = checkFileInDir(sub, name); !found.empty()) return found;
                if (auto found = checkFileInDir(sub + L"\\bin", name); !found.empty()) return found;
            }
        }
    }
    return {};
}

// Setup looks in the same places (FindToolOnPath): keep the two alike, or it says "installed" and the game doesn't.
inline std::wstring executable(const wchar_t* name) {
    if (const auto tools = toolsFolder(); !tools.empty()) {
        if (auto found = checkFileInDir(tools, name); !found.empty()) return found;
    }
    if (const auto paths = envVar(L"PATH"); !paths.empty()) {
        std::wstring result(32768, L'\0');
        const auto size = SearchPathW(paths.c_str(), name, nullptr, static_cast<DWORD>(result.size()), result.data(), nullptr);
        if (size && size < result.size()) { result.resize(size); return result; }
    }
    if (auto found = findInPaths(savedPath(HKEY_CURRENT_USER, L"Environment"), name); !found.empty()) return found;
    if (auto found = findInPaths(savedPath(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"), name); !found.empty()) return found;
    // Fall back to common Windows package-manager install locations in case PATH is stale.
    const auto localApp = envVar(L"LOCALAPPDATA");
    const auto profile = envVar(L"USERPROFILE");
    const auto progFiles = envVar(L"ProgramFiles");
    const auto progData = envVar(L"ProgramData");
    const std::wstring fallbacks[] = {
        localApp.empty() ? std::wstring{} : localApp + L"\\Microsoft\\WinGet\\Links",
        localApp.empty() ? std::wstring{} : localApp + L"\\Microsoft\\WindowsApps",
        profile.empty() ? std::wstring{} : profile + L"\\scoop\\shims",
        progData.empty() ? std::wstring{} : progData + L"\\chocolatey\\bin",
        L"C:\\ffmpeg\\bin",
        progFiles.empty() ? std::wstring{} : progFiles + L"\\ffmpeg\\bin",
        progFiles.empty() ? std::wstring{} : progFiles + L"\\yt-dlp",
        localApp.empty() ? std::wstring{} : localApp + L"\\Programs\\yt-dlp",
    };
    for (const auto& dir : fallbacks) {
        if (auto found = checkFileInDir(dir, name); !found.empty()) return found;
    }
    return localApp.empty() ? std::wstring{} : findInWinget(localApp + L"\\Microsoft\\WinGet\\Packages", name);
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
    job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit)) {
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
    if (startup.lpAttributeList) DeleteProcThreadAttributeList(startup.lpAttributeList);
    if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
    if (!started) {
        closeHandles();
        message = "Could not start the import tool.";
        return;
    }
    process = child.hProcess;
    const bool running = AssignProcessToJobObject(job, process) && ResumeThread(child.hThread) != DWORD(-1);
    CloseHandle(child.hThread);
    if (!running) {
        TerminateProcess(process, 1);
        closeHandles();
        message = "Could not start the download worker.";
        return;
    }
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
inline std::wstring listHave(const std::wstring& folder) {
    wchar_t temp[MAX_PATH + 1]{};
    const DWORD length = GetTempPathW(MAX_PATH + 1, temp);
    if (!length || length > MAX_PATH) return {};
    const auto path = std::wstring(temp) + L"ViceWave-have.txt";
    FILE* out = nullptr;
    if (_wfopen_s(&out, path.c_str(), L"wb") || !out) return {};
    WIN32_FIND_DATAW data{};
    if (const HANDLE find = FindFirstFileW((folder + L"\\*.mp3").c_str(), &data); find != INVALID_HANDLE_VALUE) {
        do {
            if (const auto id = idOf(data.cFileName); !id.empty() && (data.nFileSizeLow || data.nFileSizeHigh))
                fprintf(out, "youtube %ls\n", id.c_str());
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    fclose(out);
    return path;
}

inline void start(const std::wstring& url, const std::wstring& folder, int playlistLimit = 0) {
    if (!net::allowed()) { message = "Offline Mode is on. Switch it off to go online."; return; }
    if (process) { message = "A download is already running."; return; }
    if (!supportedUrl(url)) { message = "Choose a YouTube or YouTube Music HTTPS track link."; return; }
    const auto downloader = executable(L"yt-dlp.exe");
    const auto ffmpeg = executable(L"ffmpeg.exe");
    if (downloader.empty() || ffmpeg.empty()) {
        message = downloader.empty() && ffmpeg.empty() ? "YouTube imports need yt-dlp and FFmpeg. Install them from ViceWave setup, Tools." :
            downloader.empty() ? "yt-dlp.exe wasn't found. Put it in the ViceWaveTools folder beside mods." :
            "ffmpeg.exe wasn't found. Put it in the ViceWaveTools folder beside mods.";
        return;
    }

    const std::wstring output = folder + L"\\Online";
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
             std::wstring(L"--output"), std::wstring(L"%(title).100B [%(id)s].%(ext)s")})
        argument(command, value);
    if (playlistLimit > 0) {
        argument(command, L"--yes-playlist");
        argument(command, L"--playlist-end");
        argument(command, std::to_wstring(playlistLimit));
        argument(command, L"--ignore-errors");     // one song that is gone doesn't end the rest
        // Songs in the folder already are skipped without asking YouTube, so a long list goes on where it stopped.
        if (const auto have = listHave(output); !have.empty()) {
            argument(command, L"--download-archive");
            argument(command, have);
        }
    } else argument(command, L"--no-playlist");
    const auto node = executable(L"node.exe");
    if (!node.empty()) {
        argument(command, L"--js-runtimes");
        argument(command, L"node:" + node);
    }
    // YouTube sign-in chosen in setup: allowlist only --cookies / --cookies-from-browser from yt-dlp.conf
    // so untrusted config lines cannot inject --exec or override safety flags.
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
    argument(command, L"--no-exec");
    argument(command, L"--");
    argument(command, url);

    wholeList = playlistLimit > 0;
    paused = false;
    launch(downloader, command, folder, "Downloading...", "Import failed. Check the URL and update yt-dlp if needed.");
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
    const auto node = executable(L"node.exe");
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
inline std::string logTail() {
    const HANDLE file = CreateFileW(logPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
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

// The last "ERROR:" line of the tool's log, in words a player can act on.
inline void explainFailure() {
    detail[0] = 0;
    if (logPath.empty()) return;
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, logPath.c_str(), L"rb") || !fp) return;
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
    if (has("403")) snprintf(detail, sizeof detail, "YouTube refused the download. Update yt-dlp (run: yt-dlp -U) and try again.");
    else if (has("timed out") || has("getaddrinfo") || has("Unable to connect") || has("Connection"))
        snprintf(detail, sizeof detail, "Couldn't reach YouTube's servers. Check your connection and try again.");
    else if (has("Sign in")) snprintf(detail, sizeof detail, "YouTube wants a sign-in for this video. Choose YouTube sign-in in ViceWave setup.");
    else if (has("cookie")) snprintf(detail, sizeof detail, "YouTube sign-in failed: the cookies could not be read. Run setup again.");
    else if (has("unavailable") || has("Private video")) snprintf(detail, sizeof detail, "That video is unavailable or private.");
    else if (has("File is larger")) snprintf(detail, sizeof detail, "That track is over the 100 MB limit.");
    else snprintf(detail, sizeof detail, "Import failed:%.170s", line.c_str());
}

// True once, when a download or server sync has just ended: status() then says how.
inline bool poll() {
    if (!process) return false;
    if (WaitForSingleObject(process, 0) != WAIT_OBJECT_0) {
        static ULONGLONG next = 0;
        const auto now = GetTickCount64();
        if (!wholeList || now < next) return false;
        next = now + 1000;
        const char* why = refusal(logTail());
        if (!why) return false;
        paused = true;
        closeHandles();   // ends the tool too
        countList();
        succeeded = false;
        snprintf(detail, sizeof detail, "%d saved. %s.", saved, why);
        message = detail;
        return true;
    }
    DWORD code = 1;
    GetExitCodeProcess(process, &code);
    closeHandles();
    if (wholeList) countList();
    // A playlist with a few songs gone ends as an error, but the others are there.
    succeeded = code == 0 || (wholeList && saved > 0);
    if (succeeded) message = "Import finished. The library will rescan.";
    else {
        explainFailure();
        message = detail[0] ? detail : failure;
    }
    return true;
}

inline void cancel() {
    if (!process) return;
    closeHandles();
    message = "Download cancelled.";
}

inline const char* status() { return message; }

}  // namespace online_import
