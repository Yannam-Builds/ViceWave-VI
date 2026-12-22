#pragma once

// Lightweight, read-only startup update check against GitHub Releases API.
// Never downloads or executes binaries inside the game process (zero AV false positives);
// only notifies the player to open ViceWave Setup when a newer stable release is out.
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>

#include "net_gate.h"
#include "version.h"

#pragma comment(lib, "winhttp.lib")

namespace update_check {

inline constexpr int kVerMajor = VICEWAVE_MAJOR;
inline constexpr int kVerMinor = VICEWAVE_MINOR;
inline constexpr int kVerPatch = VICEWAVE_PATCH;

namespace detail {
inline std::mutex& lock() { static std::mutex m; return m; }
inline std::string& latestTag() { static std::string s; return s; }
inline std::atomic<bool>& started() { static std::atomic<bool> b{false}; return b; }
inline std::atomic<bool>& stopping() { static std::atomic<bool> b{false}; return b; }
inline std::atomic<bool>& hasUpdate() { static std::atomic<bool> b{false}; return b; }
inline std::atomic<bool>& notified() { static std::atomic<bool> b{false}; return b; }
inline std::atomic<HINTERNET>& activeSession() { static std::atomic<HINTERNET> h{nullptr}; return h; }
inline std::thread*& workerPtr() { static std::thread* t = nullptr; return t; }

inline bool isSafeTag(const std::string& tag) {
    if (tag.empty() || tag.size() > 32) return false;
    for (unsigned char c : tag) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
                        (c >= 'a' && c <= 'z') || c == '.' || c == '_' || c == '-' || c == '+';
        if (!ok) return false;
    }
    return true;
}

inline bool parseSemver(const std::string& tag, int& maj, int& min, int& pat) {
    maj = min = pat = 0;
    size_t i = 0;
    while (i < tag.size() && (tag[i] == 'v' || tag[i] == 'V' || tag[i] == ' ')) ++i;
    if (i >= tag.size() || tag[i] < '0' || tag[i] > '9') return false;
    char* end = nullptr;
    maj = static_cast<int>(strtol(tag.c_str() + i, &end, 10));
    if (end && *end == '.') {
        min = static_cast<int>(strtol(end + 1, &end, 10));
        if (end && *end == '.')
            pat = static_cast<int>(strtol(end + 1, &end, 10));
    }
    return true;
}

inline bool isNewer(const std::string& tag) {
    int maj = 0, min = 0, pat = 0;
    if (!parseSemver(tag, maj, min, pat)) return false;
    if (maj != kVerMajor) return maj > kVerMajor;
    if (min != kVerMinor) return min > kVerMinor;
    return pat > kVerPatch;
}

inline std::string extractJsonString(const std::string& body, const char* key) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t pos = 0;
    while ((pos = body.find(needle, pos)) != std::string::npos) {
        size_t i = pos + needle.size();
        while (i < body.size() && (body[i] == ' ' || body[i] == '\t' || body[i] == '\r' || body[i] == '\n')) ++i;
        if (i >= body.size() || body[i] != ':') { pos += needle.size(); continue; }
        ++i;
        while (i < body.size() && (body[i] == ' ' || body[i] == '\t' || body[i] == '\r' || body[i] == '\n')) ++i;
        if (i >= body.size() || body[i] != '"') return {};
        const size_t q1 = i;
        size_t q2 = q1 + 1;
        while (q2 < body.size() && body[q2] != '"') {
            if (body[q2] == '\\' && q2 + 1 < body.size()) ++q2;
            ++q2;
        }
        if (q2 >= body.size() || q2 <= q1 + 1) return {};
        return body.substr(q1 + 1, q2 - q1 - 1);
    }
    return {};
}

inline void runWorker() {
    if (stopping().load(std::memory_order_acquire) || !net::allowed()) return;
    HINTERNET session = WinHttpOpen(L"ViceWave/" VICEWAVE_VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return;
    activeSession().store(session, std::memory_order_release);
    WinHttpSetTimeouts(session, 2500, 2500, 2500, 2500);
    HINTERNET host = WinHttpConnect(session, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (host) {
        HINTERNET req = WinHttpOpenRequest(host, L"GET",
            L"/repos/Yannam-Builds/spotify-radio-kerosene/releases/latest", nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (req) {
            const wchar_t* hdr = L"Accept: application/vnd.github+json\r\n";
            if (!stopping().load(std::memory_order_acquire) && net::allowed() &&
                WinHttpSendRequest(req, hdr, static_cast<DWORD>(wcslen(hdr)), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(req, nullptr)) {
                DWORD code = 0, sz = sizeof(code);
                if (WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        nullptr, &code, &sz, nullptr) && code == 200) {
                    std::string body;
                    char buf[2048];
                    DWORD read = 0;
                    while (!stopping().load(std::memory_order_acquire) && net::allowed() &&
                           WinHttpReadData(req, buf, sizeof(buf), &read) && read > 0) {
                        body.append(buf, read);
                        if (body.size() >= 65536) break;
                    }
                    const std::string tag = extractJsonString(body, "tag_name");
                    if (isSafeTag(tag) && isNewer(tag)) {
                        {
                            std::lock_guard<std::mutex> guard(lock());
                            latestTag() = tag;
                        }
                        hasUpdate().store(true, std::memory_order_release);
                    }
                }
            }
            WinHttpCloseHandle(req);
        }
        WinHttpCloseHandle(host);
    }
    if (activeSession().exchange(nullptr, std::memory_order_acq_rel) == session)
        WinHttpCloseHandle(session);
}
}  // namespace detail

inline void start() {
    if (detail::started().exchange(true)) return;
    detail::stopping().store(false, std::memory_order_release);
    try {
        detail::workerPtr() = new std::thread(detail::runWorker);
    } catch (...) {
        detail::started().store(false, std::memory_order_release);
    }
}

inline void stop() {
    detail::stopping().store(true, std::memory_order_release);
    if (HINTERNET s = detail::activeSession().exchange(nullptr, std::memory_order_acq_rel))
        WinHttpCloseHandle(s);
    if (std::thread* t = detail::workerPtr()) {
        detail::workerPtr() = nullptr;
        if (t->joinable()) t->join();
        delete t;
    }
    detail::started().store(false, std::memory_order_release);
}

inline std::string availableTag() {
    if (!detail::hasUpdate().load(std::memory_order_acquire)) return {};
    std::lock_guard<std::mutex> guard(detail::lock());
    return detail::latestTag();
}

// Returns true once when a newer release was detected.
inline bool consumeToast(char* out, size_t cap) {
    if (!detail::hasUpdate().load(std::memory_order_acquire)) return false;
    if (detail::notified().exchange(true)) return false;
    const std::string tag = availableTag();
    if (tag.empty()) return false;
    snprintf(out, cap, "ViceWave %s is out (open ViceWave Setup to update)", tag.c_str());
    return true;
}

}  // namespace update_check
