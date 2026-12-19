#pragma once

#include <cstdio>
#include <initializer_list>
#include <vector>
#include <string>

namespace online_import {

// One explicit download at a time. The child process does all network and conversion work.
inline HANDLE job = nullptr, process = nullptr;
inline const char* message = "Idle";
inline const char* failure = "Import failed.";
inline char detail[200] = "";        // the failure in words, from the tool's last ERROR line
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
             L"youtu.be"})
        if (_wcsicmp(host.c_str(), allowed) == 0) return true;
    return false;
}

inline std::wstring addonFolder();

// ViceWave's own copies first: <build>\ViceWaveTools beside the mods folder (setup puts yt-dlp, FFmpeg and Node
// there), then PATH.
inline std::wstring toolsFolder() {
    const auto install = addonFolder();
    return install.empty() ? std::wstring{} : install + L"..\\ViceWaveTools\\";
}

inline std::wstring executable(const wchar_t* name) {
    if (const auto tools = toolsFolder(); !tools.empty()) {
        wchar_t full[MAX_PATH]{};
        const auto own = tools + name;
        if (GetFullPathNameW(own.c_str(), MAX_PATH, full, nullptr) && GetFileAttributesW(full) != INVALID_FILE_ATTRIBUTES)
            return full;
    }
    const auto envSize = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    if (!envSize || envSize > 32768) return {};
    std::wstring paths(envSize, L'\0');
    if (!GetEnvironmentVariableW(L"PATH", paths.data(), envSize)) return {};
    wchar_t result[32768];
    const auto size = SearchPathW(paths.c_str(), name, nullptr, std::size(result), result, nullptr);
    return size && size < std::size(result) ? std::wstring(result, size) : std::wstring{};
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

inline void start(const std::wstring& url, const std::wstring& folder, int playlistLimit = 0) {
    if (process) { message = "A download is already running."; return; }
    if (!supportedUrl(url)) { message = "Choose a YouTube or YouTube Music HTTPS track link."; return; }
    const auto downloader = executable(L"yt-dlp.exe");
    const auto ffmpeg = executable(L"ffmpeg.exe");
    if (downloader.empty() || ffmpeg.empty()) { message = "yt-dlp or FFmpeg is missing. Run ViceWave setup again to add them."; return; }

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
             std::wstring(L"--extract-audio"), std::wstring(L"--audio-format"), std::wstring(L"mp3"),
             std::wstring(L"--embed-metadata"), std::wstring(L"--max-filesize"), std::wstring(L"100M"),
             std::wstring(L"--ffmpeg-location"), ffmpeg, std::wstring(L"--paths"), output,
             std::wstring(L"--output"), std::wstring(L"%(title).100B [%(id)s].%(ext)s")})
        argument(command, value);
    if (playlistLimit > 0) {
        argument(command, L"--yes-playlist");
        argument(command, L"--playlist-end");
        argument(command, std::to_wstring(playlistLimit));
    } else argument(command, L"--no-playlist");
    const auto node = executable(L"node.exe");
    if (!node.empty()) {
        argument(command, L"--js-runtimes");
        argument(command, L"node:" + node);
    }
    // YouTube sign-in chosen in setup: yt-dlp.conf in the tools folder (browser cookies or a cookies file).
    if (const auto tools = toolsFolder(); !tools.empty()) {
        wchar_t full[MAX_PATH]{};
        const auto config = tools + L"yt-dlp.conf";
        if (GetFullPathNameW(config.c_str(), MAX_PATH, full, nullptr) && GetFileAttributesW(full) != INVALID_FILE_ATTRIBUTES) {
            argument(command, L"--config-locations");
            argument(command, full);
        }
    }
    argument(command, L"--");
    argument(command, url);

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
    if (process) { message = "An import is already running."; return; }
    const auto node = executable(L"node.exe");
    if (node.empty()) { message = "Install Node.js on PATH for Plex and Subsonic."; return; }
    const auto install = addonFolder();
    if (install.empty()) { message = "Could not find the server import helper."; return; }
    const auto script = install + L"server-library.mjs";
    if (GetFileAttributesW(script.c_str()) == INVALID_FILE_ATTRIBUTES) {
        message = "Install server-library.mjs beside SpotifyRadio.asi.";
        return;
    }
    const auto config = data + kind + L".json";
    if (GetFileAttributesW(config.c_str()) == INVALID_FILE_ATTRIBUTES) {
        message = "Add plex.json or subsonic.json to the ViceWave data folder.";
        return;
    }
    std::wstring command;
    for (const auto& value : {node, script, std::wstring(kind), config, folder}) argument(command, value);
    launch(node, command, folder, "Synchronizing server library...", "Server import failed. Check the connection and private configuration.");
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
    if (!process || WaitForSingleObject(process, 0) != WAIT_OBJECT_0) return false;
    DWORD code = 1;
    GetExitCodeProcess(process, &code);
    closeHandles();
    if (code == 0) message = "Import finished. The library will rescan.";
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
