#pragma once

// Quiet Capture: the music app stays on its own output, turned down to -80 dB in Windows' volume mixer, and ViceWave turns
// what it captures back up. No second output is needed. Muting the app, or 0, would silence the capture as well: Windows
// takes it after the app's own volume.
//
// The idea is c4k3ss's, from GTA-VI-Spotify-Radio (MIT, https://github.com/c4k3ss/GTA-VI-Spotify-Radio). This is our own code.
//
// Windows remembers an app's volume for each output, so what was changed is also kept in a file until it is put back: after a
// crash the next start does it, once the app runs.
#include "audio_route.h"

#include <atomic>
#include <cmath>

namespace quiet {

constexpr float low = 1e-4f;              // -80 dB
constexpr float lowLimit = low * 1.5f;    // positive volumes up to here are ours
constexpr ULONGLONG settle = 200;         // ms until everything captured is at the new volume

struct App {
    std::wstring device;                  // the output's id
    std::wstring exe;
    float volume = 1.f;                   // yours, 0..1
};

namespace detail {
using Microsoft::WRL::ComPtr;
inline std::mutex& lock() { static std::mutex m; return m; }
inline std::mutex& sessionsLock() { static std::mutex m; return m; }   // note and mixer changes on the worker or on close
inline std::vector<App>& held() { static std::vector<App> v; return v; }   // turned down now
inline std::vector<App>& left() { static std::vector<App> v; return v; }   // still down as the app or the output was gone
inline std::atomic<ULONGLONG> openAt{0};                                   // captured audio counts from then on, 0 not at all
inline std::atomic<ULONGLONG> blockedUntil{0};                             // the game is closing: leave the app alone

inline bool same(const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) == 0; }
inline App* find(std::vector<App>& list, const std::wstring& device, const std::wstring& exe) {
    for (auto& a : list) if (a.device == device && same(a.exe, exe)) return &a;
    return nullptr;
}
inline std::wstring noteFile() {
    const auto file = audio_route::detail::noteFile();
    return file.empty() ? file : file.substr(0, file.find_last_of(L'\\') + 1) + L"quiet-apps.txt";
}
// With the lock held.
inline bool writeNotes() {
    const auto file = noteFile();
    if (file.empty()) return false;
    if (held().empty() && left().empty()) { DeleteFileW(file.c_str()); return true; }
    std::string text = "game\t" + std::to_string(GetCurrentProcessId()) + "\n";
    for (const auto* list : {&held(), &left()})
        for (const auto& a : *list)
            text += "app\t" + audio_route::detail::narrow(a.device) + "\t" + audio_route::detail::narrow(a.exe) + "\t" +
                    std::to_string(static_cast<int>(std::lround(a.volume * 10000))) + "\n";
    FILE* f = nullptr;
    if (_wfopen_s(&f, (file + L".new").c_str(), L"wb") || !f) return false;
    const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    return fclose(f) == 0 && ok && MoveFileExW((file + L".new").c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING);
}
// Every sound the app has open on any output: fn(output id, its volume).
template <class Fn> void each(IMMDeviceEnumerator& devices, const std::wstring& exe, Fn fn) {
    ComPtr<IMMDeviceCollection> all;
    UINT outputs = 0;
    if (FAILED(devices.EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &all)) || FAILED(all->GetCount(&outputs))) return;
    for (UINT i = 0; i < outputs; ++i) {
        ComPtr<IMMDevice> dev;
        ComPtr<IAudioSessionManager2> manager;
        ComPtr<IAudioSessionEnumerator> sessions;
        LPWSTR raw = nullptr;
        int count = 0;
        if (FAILED(all->Item(i, &dev)) || FAILED(dev->GetId(&raw)) || !raw) continue;
        const std::wstring id(raw);
        CoTaskMemFree(raw);
        if (FAILED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr,
                reinterpret_cast<void**>(manager.GetAddressOf()))) ||
            FAILED(manager->GetSessionEnumerator(&sessions)) || FAILED(sessions->GetCount(&count))) continue;
        for (int j = 0; j < count; ++j) {
            ComPtr<IAudioSessionControl> control;
            ComPtr<IAudioSessionControl2> identity;
            ComPtr<ISimpleAudioVolume> volume;
            AudioSessionState state;
            DWORD pid = 0;
            if (FAILED(sessions->GetSession(j, &control)) || FAILED(control->GetState(&state)) || state == AudioSessionStateExpired ||
                FAILED(control.As(&identity)) || FAILED(identity->GetProcessId(&pid)) || !pid || pid == GetCurrentProcessId() ||
                !same(audio_route::detail::exeOf(pid), exe) || FAILED(control.As(&volume))) continue;
            fn(id, *volume.Get());
        }
    }
}
// Your volume back, wherever it is still at ours.
inline bool putBack(IMMDeviceEnumerator& devices, const App& a) {
    bool seen = false, pending = false;
    each(devices, a.exe, [&](const std::wstring& id, ISimpleAudioVolume& v) {
        if (id != a.device) return;
        seen = true;
        float now = 0;
        if (FAILED(v.GetMasterVolume(&now)) ||
            (now > 0.f && now <= lowLimit && FAILED(v.SetMasterVolume(a.volume, nullptr))))
            pending = true;
    });
    return seen && !pending;
}
// With sessionsLock held. Keep the notes until restoration succeeds.
inline void putBackAll(IMMDeviceEnumerator& devices, const std::vector<App>& apps) {
    bool changed = false;
    for (const auto& a : apps) {
        if (!putBack(devices, a)) continue;
        const std::lock_guard<std::mutex> guard(lock());
        if (App* old = find(left(), a.device, a.exe)) {
            left().erase(left().begin() + (old - left().data()));
            changed = true;
        }
    }
    if (changed) {
        const std::lock_guard<std::mutex> guard(lock());
        writeNotes();
    }
}
inline void putBackHeld(IMMDeviceEnumerator& devices, const std::wstring* keep = nullptr) {
    std::vector<App> apps;
    {
        const std::lock_guard<std::mutex> guard(lock());
        for (auto it = held().begin(); it != held().end();) {
            if (keep && same(it->exe, *keep)) { ++it; continue; }
            apps.push_back(*it);
            left().push_back(std::move(*it));
            it = held().erase(it);
        }
        if (!keep || !apps.empty()) openAt = 0;
    }
    putBackAll(devices, apps);
}
}  // namespace detail

// Turns the app down on every output it plays on, and any other app back up. Called again and again while it plays: a sound
// it opens later is turned down too. False if there was nothing to turn down, or no way to note it first.
inline bool lower(IMMDeviceEnumerator& devices, const std::wstring& exe) {
    using namespace detail;
    if (exe.empty()) return false;
    const std::unique_lock<std::mutex> sessions(sessionsLock(), std::try_to_lock);
    if (!sessions || GetTickCount64() < blockedUntil.load()) return false;
    putBackHeld(devices, &exe);
    bool any = false;
    each(devices, exe, [&](const std::wstring& id, ISimpleAudioVolume& v) {
        float now = 0;
        BOOL muted = FALSE;
        if (GetTickCount64() < blockedUntil.load() || FAILED(v.GetMasterVolume(&now)) || now <= 0.f ||
            FAILED(v.GetMute(&muted)) || muted) return;
        {
            const std::lock_guard<std::mutex> guard(lock());
            if (App* mine = find(held(), id, exe)) {
                if (now > lowLimit) {
                    const float before = mine->volume;
                    mine->volume = now;                        // you moved its slider meanwhile
                    if (!writeNotes()) { mine->volume = before; return; }
                }
            } else {
                App* old = find(left(), id, exe);
                const float before = old ? old->volume : -1.f;
                App a{id, exe, now > lowLimit ? now : (before >= 0.f ? before : 1.f)};
                if (old) left().erase(left().begin() + (old - left().data()));
                held().push_back(a);
                if (!writeNotes()) {                         // before it goes quiet, or not at all
                    held().pop_back();
                    if (before >= 0.f) left().push_back({id, exe, before});
                    return;
                }
            }
        }
        if (GetTickCount64() < blockedUntil.load()) return;
        if (now > lowLimit) {
            openAt = 0;
            if (FAILED(v.SetMasterVolume(low, nullptr))) return;
        }
        any = true;
        if (!openAt.load()) openAt = GetTickCount64() + settle;
    });
    if (GetTickCount64() < blockedUntil.load()) {
        putBackHeld(devices);
        return false;
    }
    return any;
}

inline bool holding() {
    const std::lock_guard<std::mutex> guard(detail::lock());
    return !detail::held().empty();
}

// Every app back to your volume.
inline void restore(IMMDeviceEnumerator& devices) {
    const std::unique_lock<std::mutex> sessions(detail::sessionsLock(), std::try_to_lock);
    if (sessions) detail::putBackHeld(devices);
}
// The same from any thread, as the game closes.
inline void restoreNow() {
    detail::blockedUntil = GetTickCount64() + 5000;
    // The worker can be inside a mixer call. Leave the persisted notes with it.
    const std::unique_lock<std::mutex> sessions(detail::sessionsLock(), std::try_to_lock);
    if (!sessions || !holding()) return;
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    {
        Microsoft::WRL::ComPtr<IMMDeviceEnumerator> devices;
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&devices))))
            detail::putBackHeld(*devices.Get());
    }
    if (com) CoUninitialize();
}

// At the start: what a game that crashed left turned down.
inline void readNotes() {
    using namespace audio_route::detail;
    FILE* f = nullptr;
    if (_wfopen_s(&f, detail::noteFile().c_str(), L"rb") || !f) return;
    std::vector<App> apps;
    char line[2048];
    while (fgets(line, sizeof line, f)) {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        std::vector<std::string> part;
        for (size_t from = 0;;) {
            const size_t to = s.find('\t', from);
            part.push_back(s.substr(from, to == std::string::npos ? to : to - from));
            if (to == std::string::npos) break;
            from = to + 1;
        }
        if (part[0] == "game" && part.size() == 2) {
            const DWORD pid = strtoul(part[1].c_str(), nullptr, 10);
            const auto exe = pid == GetCurrentProcessId() ? std::wstring{} : exeOf(pid);
            if (!exe.empty() && still(GetCurrentProcessId(), exe)) { apps.clear(); break; }   // another copy of the game uses them
        } else if (part[0] == "app" && part.size() == 4) {
            const float volume = float(atoi(part[3].c_str())) / 10000.f;
            if (volume >= 0.f && volume <= 1.f) apps.push_back({widen(part[1]), widen(part[2]), volume});
        }
    }
    fclose(f);
    const std::lock_guard<std::mutex> guard(detail::lock());
    for (auto& a : apps)
        if (!detail::find(detail::held(), a.device, a.exe) && !detail::find(detail::left(), a.device, a.exe)) detail::left().push_back(std::move(a));
}
// Now and then: apps that were closed, or whose output was off, when their volume was due back.
inline void recover(IMMDeviceEnumerator& devices) {
    const std::unique_lock<std::mutex> sessions(detail::sessionsLock(), std::try_to_lock);
    if (!sessions) return;
    std::vector<App> waiting;
    {
        const std::lock_guard<std::mutex> guard(detail::lock());
        waiting = detail::left();
    }
    detail::putBackAll(devices, waiting);
}

// The app's volume as you know it, 0..1, while it is turned down (-1 when it isn't), and a new one for it.
inline float volume(const std::wstring& exe, float set = -1.f) {
    const std::lock_guard<std::mutex> guard(detail::lock());
    float found = -1.f;
    for (auto& a : detail::held()) {
        if (!detail::same(a.exe, exe)) continue;
        if (set >= 0.f) a.volume = (std::min)(set, 1.f);
        if (found < 0.f) found = a.volume;
    }
    if (set >= 0.f && found >= 0.f) detail::writeNotes();
    return found;
}

// Turns captured blocks back up. Anything louder than an app at -80 dB can be was captured before Windows turned it down, or
// after you turned it up: at 10,000 times its size that would be a blast, so it is left out, and the half second after it.
class Booster {
    ULONGLONG quietUntil = 0;

public:
    // False: leave this block out.
    bool boost(const float* in, float* out, size_t samples, float volume, ULONGLONG now) {
        const ULONGLONG from = detail::openAt.load();
        if (!from || now < from || volume < 0.f) return false;
        float peak = 0;
        for (size_t i = 0; i < samples; ++i) {
            if (!std::isfinite(in[i])) return false;
            peak = (std::max)(peak, std::fabs(in[i]));
        }
        if (peak > low * 2.f) { quietUntil = now + 500; return false; }
        if (now < quietUntil) return false;
        const float gain = volume / low;
        for (size_t i = 0; i < samples; ++i) out[i] = std::clamp(in[i] * gain, -1.f, 1.f);
        return true;
    }
};

}  // namespace quiet
