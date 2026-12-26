#define NOMINMAX
#include <windows.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <wrl.h>
#include <xaudio2.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <map>
#include <mutex>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "spatial.h"
#include "audio_route.h"
#include "quiet_capture.h"
#include "player.h"

namespace spatial {
namespace {

using Microsoft::WRL::ComPtr;
constexpr std::size_t queueSize = 6;
constexpr UINT32 sampleRate = 48000;   // capture and playback at the game mixer's rate
constexpr UINT32 maxFrames = 4096;

std::mutex requestLock;
Mix requested;
bool localRequested = false;
std::wstring targetApp = L"spotify.exe";   // empty: any app playing on a separate output
std::thread* worker = nullptr;
std::atomic<bool> stopping{false};
std::atomic<Status> playback{Status::Idle};
std::atomic<float> inPeak{0}, outPeak{0};
std::atomic<float> recent{0};
// Captured audio waiting for the game mixer: a single-writer (capture thread), single-reader (the game's
// decoder, under game_radio's lock) float ring with no lock, so the game's audio thread never waits on capture.
constexpr std::size_t gameCapacity = 131072;   // frames, about 2.73 s
std::array<float, gameCapacity * 2> gameRing{};
std::atomic<std::size_t> gameWrite{0}, gameRead{0};
std::atomic<bool> gamePush{false}, gameMute{false};
std::atomic<unsigned> gameFlush{0};
std::atomic<float> gameRateVal{1.f};
std::atomic<unsigned> gameJumpCount{0};   // times the music had to skip ahead to catch up
std::atomic<bool> autoRouteFlag{true};
std::atomic<bool> autoRouteRestoreReq{false};
std::atomic<bool> quietFlag{true};
std::mutex routeInfoLock;
std::string routeInfoText;
std::mutex appsLock;
std::vector<AudioApp> detectedApps;

std::atomic<HWND> g_watchedGameHwnd{nullptr};
HHOOK g_wndHook = nullptr;
HHOOK g_msgHook = nullptr;
std::atomic<bool> g_exitHooksInstalled{false};
std::atomic<void (*)()> g_exitPauseFn{nullptr};
std::atomic<bool> g_exitPauseRan{false};
std::atomic<ULONGLONG> g_closingAt{0};   // the game began to close: apps are put back, and none is moved again
constexpr ULONGLONG kClosingFor = 10000; // still there after this, the close was cancelled

void runExitPauseAndRestore() {
    g_closingAt.store(GetTickCount64(), std::memory_order_release);   // first, so the worker can't move one back
    if (!g_exitPauseRan.exchange(true, std::memory_order_acq_rel)) {
        if (auto fn = g_exitPauseFn.load(std::memory_order_acquire)) fn();
    }
    quiet::restoreNow();
    audio_route::restoreAllGlobal();
}

BOOL WINAPI onConsoleCtrl(DWORD ctrlType) {
    if (ctrlType == CTRL_CLOSE_EVENT || ctrlType == CTRL_C_EVENT ||
        ctrlType == CTRL_BREAK_EVENT || ctrlType == CTRL_LOGOFF_EVENT ||
        ctrlType == CTRL_SHUTDOWN_EVENT) {
        runExitPauseAndRestore();
    }
    return FALSE;  // let the process continue its normal exit
}

bool isClosingMessage(UINT msg, WPARAM wParam) {
    return msg == WM_CLOSE || msg == WM_DESTROY || msg == WM_ENDSESSION || msg == WM_QUIT ||
           (msg == WM_SYSCOMMAND && (wParam & 0xFFF0) == SC_CLOSE);
}

LRESULT CALLBACK onGameWndCall(int code, WPARAM wParam, LPARAM lParam) {
    if (code >= 0 && lParam) {
        const auto* cwp = reinterpret_cast<const CWPSTRUCT*>(lParam);
        const HWND target = g_watchedGameHwnd.load(std::memory_order_relaxed);
        if (cwp->hwnd == target && isClosingMessage(cwp->message, cwp->wParam))
            runExitPauseAndRestore();
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

LRESULT CALLBACK onGameGetMsg(int code, WPARAM wParam, LPARAM lParam) {
    if (code >= 0 && lParam) {
        const auto* msg = reinterpret_cast<const MSG*>(lParam);
        const HWND target = g_watchedGameHwnd.load(std::memory_order_relaxed);
        if (msg->message == WM_QUIT || (msg->hwnd == target && isClosingMessage(msg->message, msg->wParam)))
            runExitPauseAndRestore();
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

HWND findGameMainWindow() {
    struct Search { DWORD pid; HWND best; long area; bool sga; } s{GetCurrentProcessId(), nullptr, 0, false};
    EnumWindows([](HWND h, LPARAM l) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(l);
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid != s.pid || !IsWindowVisible(h)) return TRUE;
        wchar_t cls[64]{};
        GetClassNameW(h, cls, 64);
        if (!_wcsicmp(cls, L"ViceFXCard") || !_wcsicmp(cls, L"ViceHookOverlay")) return TRUE;
        RECT r{};
        if (!GetClientRect(h, &r)) return TRUE;
        const long area = (r.right - r.left) * (r.bottom - r.top);
        const bool sga = !_wcsicmp(cls, L"sgaWindowClass");
        if ((sga && !s.sga) || (sga == s.sga && area > s.area)) { s.best = h; s.area = area; s.sga = sga; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&s));
    return s.area > 0 ? s.best : nullptr;
}

void ensureExitHooks() {
    if (!g_exitHooksInstalled.exchange(true)) {
        SetConsoleCtrlHandler(onConsoleCtrl, TRUE);
    }
    if (!g_wndHook || !g_msgHook) {
        if (HWND gw = findGameMainWindow()) {
            const DWORD tid = GetWindowThreadProcessId(gw, nullptr);
            if (tid) {
                g_watchedGameHwnd.store(gw, std::memory_order_relaxed);
                // No module: the window is this process's own. Given one, Windows loads the file a second time where the
                // runner keeps it under another path, and in Standalone that started a whole second ViceWave.
                if (!g_wndHook) g_wndHook = SetWindowsHookExW(WH_CALLWNDPROC, onGameWndCall, nullptr, tid);
                if (!g_msgHook) g_msgHook = SetWindowsHookExW(WH_GETMESSAGE, onGameGetMsg, nullptr, tid);
            }
        }
    }
}

void removeWindowHook() {
    if (g_wndHook) {
        UnhookWindowsHookEx(g_wndHook);
        g_wndHook = nullptr;
    }
    if (g_msgHook) {
        UnhookWindowsHookEx(g_msgHook);
        g_msgHook = nullptr;
    }
    g_watchedGameHwnd.store(nullptr, std::memory_order_relaxed);
}

std::string utf8FromWide(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

void setRouteInfo(const std::string& text) {
    const std::lock_guard<std::mutex> guard(routeInfoLock);
    routeInfoText = text;
}

int mediaPlayerPriority(const std::wstring& exe) {
    static const wchar_t* const kPreferred[] = {
        L"spotifast.exe", L"spotify.exe", L"tidalplayer.exe", L"tidal.exe",
        L"pear-desktop.exe", L"youtube music.exe",
        L"chrome.exe", L"msedge.exe", L"firefox.exe", L"brave.exe", L"opera.exe", L"vivaldi.exe",
        L"vlc.exe", L"foobar2000.exe", L"musicbee.exe", L"mpv.exe", L"aimp.exe", L"winamp.exe"
    };
    static const wchar_t* const kDenied[] = {
        L"discord.exe", L"discordptb.exe", L"discordcanary.exe", L"teams.exe", L"ms-teams.exe",
        L"zoom.exe", L"obs64.exe", L"obs32.exe", L"audiodg.exe", L"svchost.exe",
        L"steamwebhelper.exe", L"explorer.exe", L"shellexperiencehost.exe", L"nvidia broadcast.exe"
    };
    for (size_t i = 0; i < std::size(kPreferred); ++i)
        if (_wcsicmp(exe.c_str(), kPreferred[i]) == 0) return static_cast<int>(100 - i);
    for (const wchar_t* d : kDenied)
        if (_wcsicmp(exe.c_str(), d) == 0) return -1;
    return 10;
}
void pushGameFloat(const float* samples, UINT32 frames) {
    const std::size_t w = gameWrite.load(std::memory_order_relaxed);
    const std::size_t r = gameRead.load(std::memory_order_acquire);
    const std::size_t room = gameCapacity - (w - r);
    const std::size_t n = (std::min<std::size_t>)(frames, room);   // full: the reader stalled, drop the rest
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t at = (w + i) % gameCapacity;
        gameRing[2 * at] = samples ? samples[2 * i] : 0.f;
        gameRing[2 * at + 1] = samples ? samples[2 * i + 1] : 0.f;
    }
    gameWrite.store(w + n, std::memory_order_release);
}
void pushGameShort(const short* samples, UINT32 frames) {
    const std::size_t w = gameWrite.load(std::memory_order_relaxed);
    const std::size_t r = gameRead.load(std::memory_order_acquire);
    const std::size_t room = gameCapacity - (w - r);
    const std::size_t n = (std::min<std::size_t>)(frames, room);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t at = (w + i) % gameCapacity;
        gameRing[2 * at] = samples ? samples[2 * i] / 32768.f : 0.f;
        gameRing[2 * at + 1] = samples ? samples[2 * i + 1] / 32768.f : 0.f;
    }
    gameWrite.store(w + n, std::memory_order_release);
}

struct Route {
    DWORD pid = 0;
    std::wstring sink;
    std::wstring output;
    std::wstring quietExe;   // set: turned down by Quiet Capture, on whichever output it plays
    bool valid() const { return pid && !sink.empty() && !output.empty(); }
    bool operator==(const Route& other) const {
        return pid == other.pid && sink == other.sink && output == other.output && quietExe == other.quietExe;
    }
};

std::wstring fullPathForProcess(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    std::wstring path(32768, L'\0');
    DWORD size = static_cast<DWORD>(path.size());
    const bool ok = QueryFullProcessImageNameW(process, 0, path.data(), &size) != FALSE;
    CloseHandle(process);
    if (!ok) return {};
    path.resize(size);
    return path;
}

std::wstring pathForProcess(DWORD pid) {
    const auto path = fullPathForProcess(pid);
    return path.substr(path.find_last_of(L"\\/") + 1);
}

std::wstring deviceId(IMMDevice& device) {
    LPWSTR id = nullptr;
    if (FAILED(device.GetId(&id))) return {};
    std::wstring result(id);
    CoTaskMemFree(id);
    return result;
}

// The app to capture: one named process (Spotify, Spotifast) or, with app empty, any app playing on an
// output other than the default one. In "any" mode Windows system sounds and the game itself are skipped,
// and the app already being captured is kept while it still plays there.
bool appExeMatches(const std::wstring& exe, const std::wstring& target) {
    if (_wcsicmp(exe.c_str(), target.c_str()) == 0) return true;
    // TIDAL desktop plays audio from a child process named TIDALPlayer.exe.
    if (_wcsicmp(target.c_str(), L"tidal.exe") == 0 && _wcsicmp(exe.c_str(), L"tidalplayer.exe") == 0) return true;
    if (_wcsicmp(target.c_str(), L"tidalplayer.exe") == 0 && _wcsicmp(exe.c_str(), L"tidal.exe") == 0) return true;
    return false;
}

Route findRoute(IMMDeviceEnumerator& devices, const std::wstring& app, const std::wstring& sink, const Route& current) {
    ComPtr<IMMDevice> output;
    ComPtr<IMMDeviceCollection> collection;
    if (FAILED(devices.GetDefaultAudioEndpoint(eRender, eConsole, &output)) ||
        FAILED(devices.EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection)))
        return {};

    Route route;
    route.output = deviceId(*output.Get());
    const bool any = app.empty();
    const DWORD self = GetCurrentProcessId();
    Route keep;
    UINT count = 0;
    if (FAILED(collection->GetCount(&count))) return {};
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> endpoint;
        ComPtr<IAudioSessionManager2> manager;
        ComPtr<IAudioSessionEnumerator> sessions;
        if (FAILED(collection->Item(i, &endpoint)) ||
            FAILED(endpoint->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr,
                reinterpret_cast<void**>(manager.GetAddressOf()))) ||
            FAILED(manager->GetSessionEnumerator(&sessions))) continue;
        const auto id = deviceId(*endpoint.Get());
        int sessionCount = 0;
        if (id.empty() || FAILED(sessions->GetCount(&sessionCount))) continue;
        for (int j = 0; j < sessionCount; ++j) {
            ComPtr<IAudioSessionControl> control;
            ComPtr<IAudioSessionControl2> identity;
            AudioSessionState state;
            DWORD pid = 0;
            if (FAILED(sessions->GetSession(j, &control)) ||
                FAILED(control->GetState(&state)) || state != AudioSessionStateActive ||
                FAILED(control.As(&identity)) || FAILED(identity->GetProcessId(&pid)) || !pid)
                continue;
            if (any) {
                if (pid == self || identity->IsSystemSoundsSession() == S_OK || id == route.output ||
                    (!sink.empty() && id != sink)) continue;
                if (_wcsicmp(pathForProcess(pid).c_str(), L"AppleMusic.exe") == 0) continue;
                if (pid == current.pid && id == current.sink) { keep = route; keep.pid = pid; keep.sink = id; }
                if (!route.pid) { route.pid = pid; route.sink = id; }
                continue;
            }
            const auto exe = pathForProcess(pid);
            if (!appExeMatches(exe, app)) continue;
            if ((!sink.empty() && id != sink) || id == route.output) continue;
            if (pid == current.pid && id == current.sink) { keep = route; keep.pid = pid; keep.sink = id; }
            if (!route.pid) { route.pid = pid; route.sink = id; }
        }
    }
    return keep.pid ? keep : route;
}

// Finds an active music app currently playing on the default speakers so Auto-Route can move it onto an idle
// non-default output without touching the system default device or the game itself.
bool findDefaultAppToRoute(IMMDeviceEnumerator& devices, const std::wstring& app, std::wstring& outDefaultId,
                           DWORD& outPid, std::wstring& outExe) {
    ComPtr<IMMDevice> output;
    ComPtr<IAudioSessionManager2> manager;
    ComPtr<IAudioSessionEnumerator> sessions;
    if (FAILED(devices.GetDefaultAudioEndpoint(eRender, eConsole, &output)) ||
        FAILED(output->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr,
            reinterpret_cast<void**>(manager.GetAddressOf()))) ||
        FAILED(manager->GetSessionEnumerator(&sessions)))
        return false;
    outDefaultId = deviceId(*output.Get());
    int count = 0;
    if (outDefaultId.empty() || FAILED(sessions->GetCount(&count))) return false;
    const bool any = app.empty();
    const DWORD self = GetCurrentProcessId();
    int bestPri = -1;
    DWORD bestPid = 0;
    std::wstring bestExe;
    for (int i = 0; i < count; ++i) {
        ComPtr<IAudioSessionControl> control;
        ComPtr<IAudioSessionControl2> identity;
        AudioSessionState state;
        DWORD pid = 0;
        if (FAILED(sessions->GetSession(i, &control)) ||
            FAILED(control->GetState(&state)) || state != AudioSessionStateActive ||
            FAILED(control.As(&identity)) || FAILED(identity->GetProcessId(&pid)) || !pid)
            continue;
        if (pid == self || identity->IsSystemSoundsSession() == S_OK) continue;
        const auto exe = pathForProcess(pid);
        if (exe.empty()) continue;
        if (!any) {
            if (!appExeMatches(exe, app)) continue;
            outPid = pid;
            outExe = exe;
            return true;
        }
        if (_wcsicmp(exe.c_str(), L"AppleMusic.exe") == 0) continue;
        const int pri = mediaPlayerPriority(exe);
        if (pri > bestPri) { bestPri = pri; bestPid = pid; bestExe = exe; }
    }
    if (!bestPid) return false;
    outPid = bestPid;
    outExe = bestExe;
    return true;
}

std::wstring friendlyAppLabel(const std::wstring& exe) {
    if (_wcsicmp(exe.c_str(), L"chrome.exe") == 0) return L"Chrome";
    if (_wcsicmp(exe.c_str(), L"msedge.exe") == 0) return L"Edge";
    if (_wcsicmp(exe.c_str(), L"firefox.exe") == 0) return L"Firefox";
    if (_wcsicmp(exe.c_str(), L"brave.exe") == 0) return L"Brave";
    if (_wcsicmp(exe.c_str(), L"opera.exe") == 0) return L"Opera";
    if (_wcsicmp(exe.c_str(), L"vivaldi.exe") == 0) return L"Vivaldi";
    if (_wcsicmp(exe.c_str(), L"spotify.exe") == 0) return L"Spotify";
    if (_wcsicmp(exe.c_str(), L"spotifast.exe") == 0) return L"Spotifast";
    if (_wcsicmp(exe.c_str(), L"tidal.exe") == 0 || _wcsicmp(exe.c_str(), L"tidalplayer.exe") == 0) return L"TIDAL";
    if (_wcsicmp(exe.c_str(), L"vlc.exe") == 0) return L"VLC";
    if (_wcsicmp(exe.c_str(), L"discord.exe") == 0) return L"Discord";
    if (_wcsicmp(exe.c_str(), L"applemusic.exe") == 0) return L"Apple Music";
    if (_wcsicmp(exe.c_str(), L"foobar2000.exe") == 0) return L"foobar2000";
    if (_wcsicmp(exe.c_str(), L"musicbee.exe") == 0) return L"MusicBee";
    std::wstring label = exe;
    if (label.size() > 4 && _wcsicmp(label.c_str() + label.size() - 4, L".exe") == 0)
        label.resize(label.size() - 4);
    if (!label.empty()) label[0] = static_cast<wchar_t>(towupper(label[0]));
    return label;
}

void scanAudioApps(IMMDeviceEnumerator& devices) {
    ComPtr<IMMDeviceCollection> collection;
    if (FAILED(devices.EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection))) return;
    UINT epCount = 0;
    if (FAILED(collection->GetCount(&epCount))) return;
    const DWORD self = GetCurrentProcessId();
    std::map<std::wstring, AudioApp> found;
    for (UINT i = 0; i < epCount; ++i) {
        ComPtr<IMMDevice> endpoint;
        ComPtr<IAudioSessionManager2> manager;
        ComPtr<IAudioSessionEnumerator> sessions;
        if (FAILED(collection->Item(i, &endpoint)) ||
            FAILED(endpoint->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr,
                reinterpret_cast<void**>(manager.GetAddressOf()))) ||
            FAILED(manager->GetSessionEnumerator(&sessions)))
            continue;
        int sc = 0;
        if (FAILED(sessions->GetCount(&sc))) continue;
        for (int j = 0; j < sc; ++j) {
            ComPtr<IAudioSessionControl> control;
            ComPtr<IAudioSessionControl2> identity;
            AudioSessionState state{};
            DWORD pid = 0;
            if (FAILED(sessions->GetSession(j, &control)) ||
                FAILED(control->GetState(&state)) || state == AudioSessionStateExpired ||
                FAILED(control.As(&identity)) || FAILED(identity->GetProcessId(&pid)) || !pid)
                continue;
            if (pid == self || identity->IsSystemSoundsSession() == S_OK) continue;
            const auto exe = pathForProcess(pid);
            if (exe.empty() || _wcsicmp(exe.c_str(), L"audiodg.exe") == 0 ||
                _wcsicmp(exe.c_str(), L"svchost.exe") == 0) continue;
            std::wstring key = exe;
            for (auto& c : key) c = static_cast<wchar_t>(towlower(c));
            const bool active = state == AudioSessionStateActive;
            auto it = found.find(key);
            if (it == found.end()) {
                found[key] = AudioApp{exe, friendlyAppLabel(exe), fullPathForProcess(pid), active};
            } else if (active) {
                it->second.active = true;
            }
        }
    }
    std::vector<AudioApp> list;
    list.reserve(found.size());
    for (auto& kv : found) list.push_back(std::move(kv.second));
    std::sort(list.begin(), list.end(), [](const AudioApp& a, const AudioApp& b) {
        if (a.active != b.active) return a.active > b.active;
        return _wcsicmp(a.label.c_str(), b.label.c_str()) < 0;
    });
    const std::lock_guard<std::mutex> guard(appsLock);
    detectedApps = std::move(list);
}

class Activation final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    IActivateAudioInterfaceCompletionHandler, Microsoft::WRL::FtmBase> {
public:
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HRESULT result = E_PENDING;
    ComPtr<IAudioClient> client;
    AUDIOCLIENT_ACTIVATION_PARAMS settings{};
    PROPVARIANT parameters{};

    ~Activation() { if (ready) CloseHandle(ready); }

    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation* operation) override {
        ComPtr<IUnknown> audio;
        HRESULT status = E_FAIL;
        result = operation->GetActivateResult(&status, &audio);
        if (SUCCEEDED(result)) result = status;
        if (SUCCEEDED(result)) result = audio.As(&client);
        SetEvent(ready);
        return S_OK;
    }
};

// The synthetic speaker mix is shared by desktop capture and the local library.
void mixSamples(const short* input, short* output, UINT32 frames, Mix mix, float& filtered) {
    const float safeCut = std::isfinite(mix.cutoff) ? std::clamp(mix.cutoff, 20.f, sampleRate * 0.45f) : 1000.f;
    const float filter = 1.f - std::exp(-6.2831853f * safeCut / sampleRate);
    const float gainL = std::isfinite(mix.left) ? std::clamp(mix.left, 0.f, 2.f) : 0.f;
    const float gainR = std::isfinite(mix.right) ? std::clamp(mix.right, 0.f, 2.f) : 0.f;
    static thread_local float nowL = 0, nowR = 0;   // gliding to the volume set, in about 50 ms
    float peakIn = 0, peakOut = 0;
    for (UINT32 i = 0; i < frames; ++i) {
        nowL += (gainL - nowL) * .0004f;
        nowR += (gainR - nowR) * .0004f;
        const float left = input ? input[2*i] : 0.f;
        const float right = input ? input[2*i+1] : 0.f;
        if (mix.mode == Mode::Emitter) filtered += filter * ((left + right) * .5f - filtered);
        const float outL = std::clamp((mix.mode == Mode::Emitter ? filtered : left) * nowL, -32768.f, 32767.f);
        const float outR = std::clamp((mix.mode == Mode::Emitter ? filtered : right) * nowR, -32768.f, 32767.f);
        output[2*i] = static_cast<short>(std::lround(outL));
        output[2*i+1] = static_cast<short>(std::lround(outR));
        peakIn = std::max(peakIn, std::max(std::abs(left), std::abs(right)));
        peakOut = std::max(peakOut, static_cast<float>(std::max(std::abs(int(output[2*i])), std::abs(int(output[2*i+1])))));
    }
    recent = peakIn / 32768.f;
    if (peakIn / 32768.f > inPeak.load()) inPeak = peakIn / 32768.f;
    if (peakOut / 32768.f > outPeak.load()) outPeak = peakOut / 32768.f;
}

class LocalOutput {
public:
    LocalOutput() {
        WAVEFORMATEX format{WAVE_FORMAT_PCM, 2, sampleRate, sampleRate * 4, 4, 16, 0};
        ready = SUCCEEDED(XAudio2Create(&engine)) &&
            SUCCEEDED(engine->CreateMasteringVoice(&master, 2, sampleRate)) &&
            SUCCEEDED(engine->CreateSourceVoice(&voice, &format)) &&
            SUCCEEDED(voice->Start());
    }

    ~LocalOutput() {
        if (voice) voice->DestroyVoice();
        if (master) master->DestroyVoice();
    }

    Status process(Mix mix) {
        if (!ready) return Status::Unavailable;
        XAUDIO2_VOICE_STATE state{};
        voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        while (state.BuffersQueued < queue.size()) {
            auto& out = queue[next];
            const auto frames = static_cast<UINT32>(player::read(out.data(), out.size() / 2));
            if (!frames) return state.BuffersQueued ? Status::Playing : Status::WaitingForAudio;
            mixSamples(out.data(), out.data(), frames, mix, filtered);
            XAUDIO2_BUFFER block{};
            block.AudioBytes = frames * 4;
            block.pAudioData = reinterpret_cast<const BYTE*>(out.data());
            if (FAILED(voice->SubmitSourceBuffer(&block))) return Status::Unavailable;
            next = (next + 1) % queue.size();
            ++state.BuffersQueued;
        }
        return Status::Playing;
    }

private:
    ComPtr<IXAudio2> engine;
    IXAudio2MasteringVoice* master = nullptr;
    IXAudio2SourceVoice* voice = nullptr;
    std::array<std::array<short, 480 * 2>, 2> queue{};
    std::size_t next = 0;
    float filtered = 0;
    bool ready = false;
};

class Stream {
public:
    explicit Stream(const Route& route) : quietExe(route.quietExe) {
        auto activation = Microsoft::WRL::Make<Activation>();
        if (!activation || !activation->ready) return;
        activation->settings.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
        activation->settings.ProcessLoopbackParams = {route.pid, PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE};
        activation->parameters.vt = VT_BLOB;
        activation->parameters.blob = {sizeof(activation->settings), reinterpret_cast<BYTE*>(&activation->settings)};

        ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
        if (FAILED(ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient),
            &activation->parameters, activation.Get(), &operation))) return;
        const auto deadline = GetTickCount64() + 2500;
        while (!stopping && GetTickCount64() < deadline) {
            if (WaitForSingleObject(activation->ready, 25) == WAIT_OBJECT_0) {
                if (SUCCEEDED(activation->result)) client = activation->client;
                break;
            }
        }
        if (!client) return;
        WAVEFORMATEX pcmFmt{WAVE_FORMAT_PCM, 2, sampleRate, sampleRate * 4, 4, 16, 0};
        WAVEFORMATEX floatFmt{WAVE_FORMAT_IEEE_FLOAT, 2, sampleRate, sampleRate * 8, 8, 32, 0};
        HRESULT initHr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
            2000000, 0, &floatFmt, nullptr);
        if (SUCCEEDED(initHr)) captureFloat = true;
        else initHr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
            2000000, 0, &pcmFmt, nullptr);
        if (!quietExe.empty() && !captureFloat) return;   // 16 bits have nothing left at -80 dB
        if (FAILED(initHr) ||
            FAILED(client->GetService(IID_PPV_ARGS(&capture))) ||
            FAILED(XAudio2Create(&engine)) ||
            FAILED(engine->CreateMasteringVoice(&master, 2, sampleRate, 0, route.output.c_str())) ||
            FAILED(engine->CreateSourceVoice(&voice, &pcmFmt)) ||
            FAILED(voice->Start()) || FAILED(client->Start())) return;
        good = true;
    }

    ~Stream() {
        if (voice) voice->DestroyVoice();
        if (master) master->DestroyVoice();
        if (client && good) client->Stop();
    }

    bool okay() const { return good; }
    bool hasSamples() const { return sawSamples; }

    bool process(Mix mix) {
        UINT32 frames = 0;
        for (auto hr = capture->GetNextPacketSize(&frames); ; hr = capture->GetNextPacketSize(&frames)) {
            if (FAILED(hr)) return false;
            if (!frames) return true;
            BYTE* bytes = nullptr;
            DWORD flags = 0;
            if (FAILED(capture->GetBuffer(&bytes, &frames, &flags, nullptr, nullptr))) return false;
            bool silent = !bytes || (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
            if (!quietExe.empty() && !silent) {
                boosted.resize(std::size_t(frames) * 2);
                silent = !booster.boost(reinterpret_cast<const float*>(bytes), boosted.data(), boosted.size(),
                                        quiet::volume(quietExe), GetTickCount64());
                bytes = reinterpret_cast<BYTE*>(boosted.data());
            }
            // The game route gets every captured block, whatever the speaker queue below is doing.
            if (gamePush.load(std::memory_order_relaxed)) {
                if (captureFloat) pushGameFloat(silent ? nullptr : reinterpret_cast<const float*>(bytes), frames);
                else pushGameShort(silent ? nullptr : reinterpret_cast<const short*>(bytes), frames);
            }
            XAUDIO2_VOICE_STATE state{};
            voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            const bool available = frames <= maxFrames && state.BuffersQueued < queueSize;
            auto& out = queue[next];
            if (available) {
                const short* mixIn = nullptr;
                if (!silent) {
                    if (captureFloat) {
                        const auto* fs = reinterpret_cast<const float*>(bytes);
                        for (UINT32 i = 0; i < frames * 2; ++i)
                            scratch[i] = static_cast<short>(std::clamp(std::lround(fs[i] * 32767.f), -32768l, 32767l));
                        mixIn = scratch.data();
                    } else mixIn = reinterpret_cast<const short*>(bytes);
                }
                mixSamples(mixIn, out.data(), frames, mix, filtered);
                sawSamples = sawSamples || recent.load() > 0;
                if (gameMute.load(std::memory_order_relaxed))
                    std::fill(out.begin(), out.begin() + frames * 2, short(0));   // heard through the game instead
            }
            if (FAILED(capture->ReleaseBuffer(frames))) return false;
            if (available) {
                XAUDIO2_BUFFER block{};
                block.AudioBytes = frames * 4;
                block.pAudioData = reinterpret_cast<const BYTE*>(out.data());
                if (FAILED(voice->SubmitSourceBuffer(&block))) return false;
                next = (next + 1) % queueSize;
            }
        }
    }

private:
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    ComPtr<IXAudio2> engine;
    IXAudio2MasteringVoice* master = nullptr;
    IXAudio2SourceVoice* voice = nullptr;
    std::array<std::array<short, maxFrames * 2>, queueSize> queue{};
    std::array<short, maxFrames * 2> scratch{};
    std::size_t next = 0;
    float filtered = 0;
    std::wstring quietExe;
    quiet::Booster booster;
    std::vector<float> boosted;
    bool captureFloat = false;
    bool good = false;
    bool sawSamples = false;
};

std::wstring configuredSink() {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&configuredSink), &module))
        return {};
    std::wstring file(32768, wchar_t{});
    const DWORD size = GetModuleFileNameW(module, file.data(), static_cast<DWORD>(file.size()));
    if (!size || size == file.size()) return {};
    file.resize(size);
    file.resize(file.find_last_of(wchar_t(92)) + 1);
    file += L"SpotifyRadioSpatial.ini";
    wchar_t endpoint[256]{};
    GetPrivateProfileStringW(L"Spatial", L"SilentEndpoint", L"", endpoint,
        static_cast<DWORD>(std::size(endpoint)), file.c_str());
    return endpoint;
}

void run() {
    const auto sink = configuredSink();
    const HRESULT roHr = RoInitialize(RO_INIT_MULTITHREADED);
    const bool roInit = SUCCEEDED(roHr);
    const bool comInit = !roInit && SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    if (!roInit && !comInit) {
        playback = Status::Unavailable;
        return;
    }
    {
        audio_route::Router autoRouter;
        ComPtr<IMMDeviceEnumerator> devices;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&devices)))) {
            playback = Status::Unavailable;
        } else {
            std::unique_ptr<Stream> stream;
            std::unique_ptr<LocalOutput> local;
            ULONGLONG retryLocal = 0;
            Route route;
            ULONGLONG recheck = 0;
            ULONGLONG silentSince = 0;
            ULONGLONG nextAppScan = 0, nextWindowLook = 0;
            std::wstring previousApp = L"spotify.exe";
            std::wstring noQuiet;                        // the app Quiet Capture couldn't capture: moved to a spare output instead
            const auto moved = [&] { return autoRouter.hasRouted() || quiet::holding(); };
            const auto giveBack = [&] {
                quiet::restore(*devices.Get());
                autoRouter.restoreAll();
            };
            autoRouter.recover(*devices.Get());          // what a crashed game left behind
            quiet::readNotes();
            quiet::recover(*devices.Get());
            while (!stopping) {
                const HWND watched = g_watchedGameHwnd.load(std::memory_order_relaxed);
                if (watched && !IsWindow(watched)) {
                    runExitPauseAndRestore();
                    if (GetTickCount64() >= nextWindowLook) {   // the game may have made itself a new one
                        nextWindowLook = GetTickCount64() + 1000;
                        if (findGameMainWindow()) { removeWindowHook(); ensureExitHooks(); }
                    }
                }
                if (const auto since = g_closingAt.load(std::memory_order_acquire); since && GetTickCount64() - since >= kClosingFor) {
                    g_closingAt.store(0, std::memory_order_relaxed);
                    g_exitPauseRan.store(false, std::memory_order_relaxed);   // the next close pauses the music again
                }
                if (GetTickCount64() >= nextAppScan) {
                    scanAudioApps(*devices.Get());
                    autoRouter.recoverApps();
                    quiet::recover(*devices.Get());
                    autoRouter.unmuteShared(*devices.Get());
                    nextAppScan = GetTickCount64() + 1500;
                }
                Mix mix;
                bool useLocal;
                std::wstring app;
                {
                    const std::lock_guard<std::mutex> guard(requestLock);
                    mix = requested;
                    app = targetApp;
                    useLocal = localRequested;
                }
                if (autoRouteRestoreReq.exchange(false) || !autoRouteFlag.load(std::memory_order_relaxed)) {
                    if (moved()) {
                        giveBack();
                        setRouteInfo("restored app to its original Windows output");
                    }
                }
                if (useLocal && mix.mode != Mode::Silent) {
                    silentSince = 0;
                    if (moved()) {
                        giveBack();
                        setRouteInfo("restored app to its original Windows output");
                    }
                    stream.reset();
                    recheck = 0;
                    if (!local && GetTickCount64() >= retryLocal) local = std::make_unique<LocalOutput>();
                    if (local) {
                        playback = local->process(mix);
                        if (playback == Status::Unavailable) {
                            local.reset();
                            retryLocal = GetTickCount64() + 1000;
                        }
                    }
                    Sleep(local ? 5 : 50);
                    continue;
                }
                local.reset();
                retryLocal = 0;
                if (g_closingAt.load(std::memory_order_acquire)) {
                    stream.reset();
                    recheck = 0;
                    if (moved()) {
                        giveBack();
                        setRouteInfo("restored app to its original Windows output (the game is closing)");
                    }
                    playback = Status::Idle;
                    Sleep(25);
                    continue;
                }
                if (app != previousApp && moved()) {
                    giveBack();
                    setRouteInfo("restored app to its original Windows output");
                }
                if (mix.mode == Mode::Silent || app != previousApp) {
                    stream.reset();
                    recheck = 0;
                    playback = Status::Idle;
                }
                previousApp = app;
                if (mix.mode == Mode::Silent) {
                    if (moved()) {
                        const ULONGLONG nowMs = GetTickCount64();
                        if (!silentSince) silentSince = nowMs;
                        else if (nowMs - silentSince >= 3000) {
                            giveBack();
                            setRouteInfo("restored app to its original Windows output");
                            silentSince = 0;
                        }
                    } else {
                        silentSince = 0;
                    }
                    Sleep(25);
                    continue;
                }
                silentSince = 0;
                if (GetTickCount64() >= recheck) {
                    auto found = findRoute(*devices.Get(), app, sink, route);
                    ensureExitHooks();
                    // Not on an output of its own: turned down where it is. An output picked by hand keeps the old way.
                    const bool useQuiet = quietFlag.load(std::memory_order_relaxed) && autoRouteFlag.load(std::memory_order_relaxed) && sink.empty();
                    if (found.valid() && quiet::holding()) quiet::restore(*devices.Get());   // it moved to an output of its own
                    if (!found.valid() && useQuiet) {
                        std::wstring output, exe;
                        DWORD pid = 0;
                        if (findDefaultAppToRoute(*devices.Get(), app, output, pid, exe) && _wcsicmp(exe.c_str(), noQuiet.c_str()) != 0) {
                            const bool first = !quiet::holding();
                            if (quiet::lower(*devices.Get(), exe)) {
                                found.pid = pid;
                                found.sink = found.output = output;
                                found.quietExe = exe;
                                if (first) setRouteInfo("capturing " + utf8FromWide(exe) + " quietly on its own output");
                            }
                        }
                    }
                    if (!found.valid()) {
                        bool autoMoved = false;
                        if (autoRouteFlag.load(std::memory_order_relaxed)) {
                            std::wstring defId, candExe;
                            DWORD candPid = 0;
                            audio_route::Endpoint idleSink;
                            if (findDefaultAppToRoute(*devices.Get(), app, defId, candPid, candExe) &&
                                autoRouter.pickIdleSink(*devices.Get(), defId, sink, candExe, idleSink) &&
                                autoRouter.routeProcess(candPid, candExe, idleSink)) {
                                autoRouter.muteSink(*devices.Get(), idleSink.id, defId, candExe);
                                ensureExitHooks();
                                autoMoved = true;
                                setRouteInfo("auto-routed " + utf8FromWide(candExe) + " -> " + utf8FromWide(idleSink.name) + "");
                            }
                        }
                        stream.reset();
                        playback = autoMoved || useQuiet ? Status::WaitingForAudio : Status::NeedsRoute;
                        recheck = GetTickCount64() + (autoMoved ? 250 : 750);
                    } else {
                        if (autoRouteFlag.load(std::memory_order_relaxed) && !found.sink.empty() && found.sink != found.output) {
                            autoRouter.muteSink(*devices.Get(), found.sink, found.output, pathForProcess(found.pid));
                            ensureExitHooks();
                        }
                        if (!stream || !(route == found)) {
                            stream.reset();
                            playback = Status::WaitingForAudio;
                            auto candidate = std::make_unique<Stream>(found);
                            if (candidate->okay()) {
                                route = found;
                                stream = std::move(candidate);
                            } else {
                                playback = Status::Unavailable;
                                if (!found.quietExe.empty()) {
                                    noQuiet = found.quietExe;
                                    quiet::restore(*devices.Get());
                                    setRouteInfo("quiet capture didn't work for " + utf8FromWide(noQuiet) + ", trying a spare output");
                                }
                            }
                        }
                        recheck = GetTickCount64() + (stream ? (app.empty() ? 1000 : 2500) : 750);
                    }
                }
                if (stream) {
                    if (stream->process(mix)) playback = stream->hasSamples() ? Status::Playing : Status::WaitingForAudio;
                    else {
                        stream.reset();
                        playback = Status::Unavailable;
                    }
                }
                Sleep(stream ? 8 : 50);
            }
        }
        if (devices) quiet::restore(*devices.Get());
        autoRouter.shutdown();
    }
    if (roInit) RoUninitialize();
    else if (comInit) CoUninitialize();
}

} // namespace

void start() {
    if (worker) return;
    stopping = false;
    g_closingAt.store(0, std::memory_order_relaxed);
    g_exitPauseRan.store(false, std::memory_order_relaxed);
    try { worker = new std::thread(run); }
    catch (...) { playback = Status::Unavailable; }
}

void stop() {
    stopping = true;
    if (worker) {
        if (worker->joinable()) worker->join();
        delete worker;
        worker = nullptr;
    }
    if (g_exitHooksInstalled.exchange(false))
        SetConsoleCtrlHandler(onConsoleCtrl, FALSE);
    removeWindowHook();
    quiet::restoreNow();
    audio_route::restoreAllGlobal();
    set({}, nullptr);
    playback = Status::Idle;
}

void set(Mix mix, const wchar_t* app) {
    const std::lock_guard<std::mutex> guard(requestLock);
    requested = mix;
    targetApp = app ? app : L"";
    localRequested = false;
}

void feedGame(bool push, bool mute) {
    if (push && !gamePush.load()) ++gameFlush;   // a new feed starts from fresh audio
    gamePush = push;
    gameMute = push && mute;
}

std::size_t readGame(float* out, std::size_t frames) {
    static unsigned flushSeen = 0;
    static bool primed = false, started = false;
    static double frac = 0.0, rate = 1.0;
    static double smoothAvail = sampleRate * 0.35;
    static float prevL = 0.f, prevR = 0.f;
    static bool hasPrev = false;

    std::size_t r = gameRead.load(std::memory_order_relaxed);
    const std::size_t w = gameWrite.load(std::memory_order_acquire);
    if (const unsigned flush = gameFlush.load(); flush != flushSeen) {
        flushSeen = flush;
        r = w;
        primed = started = hasPrev = false;
        frac = 0.0;
        rate = 1.0;
        smoothAvail = sampleRate * 0.35;
        gameRateVal.store(1.f, std::memory_order_relaxed);
    }
    std::size_t available = w - r;
    constexpr std::size_t targetFrames = sampleRate * 35 / 100;   // 0.35 s target occupancy
    if (!primed) {
        // 0.35 s before the first sound, so the game's first burst of requests doesn't empty it; 0.08 s after a
        // dropout (game_radio fades in and out around it).
        if (available < (started ? sampleRate * 8 / 100 : targetFrames)) {
            gameRead.store(r, std::memory_order_release);
            return 0;
        }
        primed = started = true;
        hasPrev = false;
        frac = 0.0;
        rate = 1.0;
        smoothAvail = static_cast<double>(available);
        gameRateVal.store(1.f, std::memory_order_relaxed);
    }
    if (available > sampleRate * 6 / 5) {   // more than 1.2 s behind (e.g. game stall): jump back to 0.35 s
        r = w - targetFrames;
        available = w - r;
        hasPrev = false;
        frac = 0.0;
        rate = 1.0;
        smoothAvail = static_cast<double>(targetFrames);
        gameRateVal.store(1.f, std::memory_order_relaxed);
        gameJumpCount.fetch_add(1, std::memory_order_relaxed);
    }

    // Gentle clock-drift servo outside a +/-50 ms deadband around 0.35 s. A busy PC lets the game's sound run up to
    // 0.7% slow (measured on VODKA and Coroq), so the music may play up to 0.9% faster (15 cents) to keep up instead
    // of piling up and skipping. It settles where the two match, at about 0.6 s behind for 0.5%. Slower: 0.15%.
    smoothAvail += 0.04 * (static_cast<double>(available) - smoothAvail);
    const double err = smoothAvail - static_cast<double>(targetFrames);
    constexpr double deadband = sampleRate * 0.05;   // +/-50 ms
    double targetRate = 1.0;
    if (err > deadband)
        targetRate = 1.0 + (std::min)(0.009, (err - deadband) / (sampleRate * 40.0));
    else if (err < -deadband)
        targetRate = 1.0 - (std::min)(0.0015, (-err - deadband) / (sampleRate * 80.0));
    rate += std::clamp(targetRate - rate, -0.00004, 0.00004);
    gameRateVal.store(static_cast<float>(rate), std::memory_order_relaxed);

    auto sampleAt = [&](std::size_t idx, int ch) -> float {
        const std::size_t at = (r + idx) % gameCapacity;
        return gameRing[2 * at + ch];
    };
    auto cubic = [](float y0, float y1, float y2, float y3, float t) -> float {
        const float a = -0.5f * y0 + 1.5f * y1 - 1.5f * y2 + 0.5f * y3;
        const float b = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c = -0.5f * y0 + 0.5f * y2;
        return ((a * t + b) * t + c) * t + y1;
    };

    if (std::fabs(rate - 1.0) < 1e-6 && frac < 1e-6) {
        const std::size_t n = (std::min)(frames, available);
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t at = (r + i) % gameCapacity;
            out[2 * i] = gameRing[2 * at];
            out[2 * i + 1] = gameRing[2 * at + 1];
        }
        if (n > 0) {
            const std::size_t lastAt = (r + n - 1) % gameCapacity;
            prevL = gameRing[2 * lastAt];
            prevR = gameRing[2 * lastAt + 1];
            hasPrev = true;
        }
        gameRead.store(r + n, std::memory_order_release);
        if (n < frames) primed = false;
        return n;
    }

    double pos = frac;
    std::size_t produced = 0;
    for (; produced < frames; ++produced) {
        const std::size_t idx = static_cast<std::size_t>(pos);
        if (idx + 2 >= available) break;
        const float t = static_cast<float>(pos - static_cast<double>(idx));
        const float l0 = idx > 0 ? sampleAt(idx - 1, 0) : (hasPrev ? prevL : sampleAt(0, 0));
        const float r0 = idx > 0 ? sampleAt(idx - 1, 1) : (hasPrev ? prevR : sampleAt(0, 1));
        out[2 * produced]     = cubic(l0, sampleAt(idx, 0), sampleAt(idx + 1, 0), sampleAt(idx + 2, 0), t);
        out[2 * produced + 1] = cubic(r0, sampleAt(idx, 1), sampleAt(idx + 1, 1), sampleAt(idx + 2, 1), t);
        pos += rate;
    }
    const std::size_t consumed = (std::min)(static_cast<std::size_t>(std::floor(pos)), available);
    frac = pos - static_cast<double>(consumed);
    if (consumed > 0) {
        const std::size_t lastAt = (r + consumed - 1) % gameCapacity;
        prevL = gameRing[2 * lastAt];
        prevR = gameRing[2 * lastAt + 1];
        hasPrev = true;
    }
    gameRead.store(r + consumed, std::memory_order_release);
    if (produced < frames) {
        primed = false;
        frac = 0.0;
    }
    return produced;
}

float gameDepth() {
    const std::size_t r = gameRead.load(std::memory_order_acquire);
    const std::size_t w = gameWrite.load(std::memory_order_acquire);
    return w > r ? float(w - r) / sampleRate : 0.f;
}

unsigned gameJumps() {
    return gameJumpCount.load(std::memory_order_relaxed);
}

float gameRate() {
    return gameRateVal.load(std::memory_order_relaxed);
}

void setAutoRoute(bool enabled) {
    autoRouteFlag.store(enabled, std::memory_order_relaxed);
    if (!enabled) autoRouteRestoreReq.store(true, std::memory_order_relaxed);
}

void setQuietCapture(bool enabled) {
    if (quietFlag.exchange(enabled) != enabled) autoRouteRestoreReq.store(true, std::memory_order_relaxed);
}

void restoreAutoRoute() {
    autoRouteRestoreReq.store(true, std::memory_order_relaxed);
}

void restoreAutoRouteImmediate() {
    runExitPauseAndRestore();
}

void setExitPauseCallback(void (*fn)()) {
    g_exitPauseFn.store(fn, std::memory_order_release);
}

std::string autoRouteInfo() {
    const std::lock_guard<std::mutex> guard(routeInfoLock);
    return routeInfoText;
}

std::vector<AudioApp> runningApps() {
    const std::lock_guard<std::mutex> guard(appsLock);
    return detectedApps;
}
void setLocal(Mix mix) {
    const std::lock_guard<std::mutex> guard(requestLock);
    requested = mix;
    localRequested = true;
}

Status status() { return playback.load(); }

Level level() { return {inPeak.exchange(0), outPeak.exchange(0)}; }

float loudness() { return playback.load() == Status::Playing ? recent.load() : 0.f; }

} // namespace spatial
