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
#include <cmath>
#include <mutex>
#include <memory>
#include <string>
#include <thread>

#include "spatial.h"

namespace spatial {
namespace {

using Microsoft::WRL::ComPtr;
constexpr std::size_t queueSize = 6;
constexpr UINT32 sampleRate = 44100;
constexpr UINT32 maxFrames = 4096;

std::mutex requestLock;
Mix requested;
std::wstring targetApp = L"spotify.exe";   // empty: any app playing on a separate output
std::thread worker;
std::atomic<bool> stopping{false};
std::atomic<Status> playback{Status::Idle};
std::atomic<float> inPeak{0}, outPeak{0};
std::atomic<float> recent{0};   // the latest captured block's peak, for the visualizer   // loudest sample since the last level() read, 0..1

struct Route {
    DWORD pid = 0;
    std::wstring sink;
    std::wstring output;
    bool valid() const { return pid && !sink.empty() && !output.empty(); }
    bool operator==(const Route& other) const {
        return pid == other.pid && sink == other.sink && output == other.output;
    }
};

std::wstring pathForProcess(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    std::wstring path(32768, L'\0');
    DWORD size = static_cast<DWORD>(path.size());
    const bool ok = QueryFullProcessImageNameW(process, 0, path.data(), &size) != FALSE;
    CloseHandle(process);
    if (!ok) return {};
    path.resize(size);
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
            FAILED(manager->GetSessionEnumerator(&sessions))) return {};
        const auto id = deviceId(*endpoint.Get());
        int sessionCount = 0;
        if (id.empty() || FAILED(sessions->GetCount(&sessionCount))) return {};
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
                if (pid == current.pid && id == current.sink) { keep = route; keep.pid = pid; keep.sink = id; }
                if (!route.pid) { route.pid = pid; route.sink = id; }
                continue;
            }
            const auto exe = pathForProcess(pid);
            if (_wcsicmp(exe.c_str(), app.c_str()) != 0) continue;
            if ((!sink.empty() && id != sink) || id == route.output || (route.pid && (route.pid != pid || route.sink != id))) return {};
            route.pid = pid;
            route.sink = id;
        }
    }
    return keep.pid ? keep : route;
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

class Stream {
public:
    explicit Stream(const Route& route) {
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
        WAVEFORMATEX format{WAVE_FORMAT_PCM, 2, sampleRate, sampleRate * 4, 4, 16, 0};
        if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
            2000000, 0, &format, nullptr)) ||
            FAILED(client->GetService(IID_PPV_ARGS(&capture))) ||
            FAILED(XAudio2Create(&engine)) ||
            FAILED(engine->CreateMasteringVoice(&master, 2, sampleRate, 0, route.output.c_str())) ||
            FAILED(engine->CreateSourceVoice(&voice, &format)) ||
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
            XAUDIO2_VOICE_STATE state{};
            voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            const bool available = frames <= maxFrames && state.BuffersQueued < queueSize;
            auto& out = queue[next];
            if (available) {
                const auto* samples = reinterpret_cast<const short*>(bytes);
                const bool silent = !samples || (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
                const float filter = 1.f - std::exp(-6.2831853f * mix.cutoff / sampleRate);
                for (UINT32 i = 0; i < frames; ++i) {
                    const float l = silent ? 0.f : samples[2*i];
                    const float r = silent ? 0.f : samples[2*i+1];
                    sawSamples = sawSamples || l != 0.f || r != 0.f;
                    const float mono = (l + r) * .5f;
                    filtered += filter * (mono - filtered);
                    out[2*i] = static_cast<short>((mix.mode == Mode::Emitter ? filtered : l) * mix.left);
                    out[2*i+1] = static_cast<short>((mix.mode == Mode::Emitter ? filtered : r) * mix.right);
                    const float a = (std::max)(std::fabs(l), std::fabs(r)) / 32768.f;
                    const float b = (std::max)(std::abs(int(out[2*i])), std::abs(int(out[2*i+1]))) / 32768.f;
                    if (a > peakIn) peakIn = a;
                    if (b > peakOut) peakOut = b;
                }
            }
            if (available) recent = peakIn;
            if (peakIn > inPeak.load()) inPeak = peakIn;
            if (peakOut > outPeak.load()) outPeak = peakOut;
            peakIn = peakOut = 0;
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
    std::size_t next = 0;
    float filtered = 0, peakIn = 0, peakOut = 0;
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
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        playback = Status::Unavailable;
        return;
    }
    {
        ComPtr<IMMDeviceEnumerator> devices;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&devices)))) {
            playback = Status::Unavailable;
        } else {
            std::unique_ptr<Stream> stream;
            Route route;
            ULONGLONG recheck = 0;
            std::wstring previousApp = L"spotify.exe";
            while (!stopping) {
                Mix mix;
                std::wstring app;
                {
                    const std::lock_guard<std::mutex> guard(requestLock);
                    mix = requested;
                    app = targetApp;
                }
                if (mix.mode == Mode::Silent || app != previousApp) {
                    stream.reset();
                    recheck = 0;
                    playback = Status::Idle;
                }
                previousApp = app;
                if (mix.mode == Mode::Silent) { Sleep(25); continue; }
                if (GetTickCount64() >= recheck) {
                    const auto found = findRoute(*devices.Get(), app, sink, route);
                    if (!found.valid()) {
                        stream.reset();
                        playback = Status::NeedsRoute;
                    } else if (!stream || !(route == found)) {
                        stream.reset();
                        playback = Status::WaitingForAudio;
                        auto candidate = std::make_unique<Stream>(found);
                        if (candidate->okay()) {
                            route = found;
                            stream = std::move(candidate);
                        } else playback = Status::Unavailable;
                    }
                    recheck = GetTickCount64() + 750;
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
    }
    CoUninitialize();
}

} // namespace

void start() {
    if (worker.joinable()) return;
    stopping = false;
    try { worker = std::thread(run); }
    catch (...) { playback = Status::Unavailable; }
}

void stop() {
    stopping = true;
    if (worker.joinable()) worker.join();
    set({}, nullptr);
    playback = Status::Idle;
}

void set(Mix mix, const wchar_t* app) {
    const std::lock_guard<std::mutex> guard(requestLock);
    requested = mix;
    targetApp = app ? app : L"";
}

Status status() { return playback.load(); }

Level level() { return {inPeak.exchange(0), outPeak.exchange(0)}; }

float loudness() { return playback.load() == Status::Playing ? recent.load() : 0.f; }

} // namespace spatial
