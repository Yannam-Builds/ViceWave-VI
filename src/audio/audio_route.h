#pragma once

// Zero-config per-app audio endpoint routing on Windows 10 (1803+) and Windows 11.
//
// Uses Windows' internal WinRT AudioPolicyConfig factory (the exact API Windows Settings -> Volume Mixer uses)
// to temporarily move a desktop music app (Spotify, Spotifast, Chrome, VLC, etc.) off the default speakers onto
// an idle non-default output while ViceWave captures it, and restores every moved app cleanly on exit or when
// Auto-Route / ViceWave is switched off. Never modifies the system default audio device.
#define NOMINMAX
#include <windows.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <propsys.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>
#include <roapi.h>
#include <tlhelp32.h>
#include <winstring.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#pragma comment(lib, "runtimeobject.lib")

namespace audio_route {

struct Endpoint {
    std::wstring id;
    std::wstring name;
    int score = 0;
};

struct SavedApp {
    DWORD pid = 0;
    std::wstring exe;
    std::wstring prevConsole;
    std::wstring prevMultimedia;
    std::wstring routedName;
    std::wstring routedTo;      // the policy's name for the output ViceWave moved it to
};

struct MutedSink {
    std::wstring id;
    BOOL prevMute = FALSE;
    std::wstring app;           // the music app it was muted for
};

namespace detail {
inline std::mutex& globalLock() {
    static std::mutex m;
    return m;
}
inline std::map<DWORD, SavedApp>& globalMoved() {
    static std::map<DWORD, SavedApp> m;
    return m;
}
inline std::map<std::wstring, MutedSink>& globalMuted() {
    static std::map<std::wstring, MutedSink> m;
    return m;
}
// Apps still on the output ViceWave moved them to, because they or the game had closed: put back when they next run.
inline std::vector<SavedApp>& globalLeft() {
    static std::vector<SavedApp> v;
    return v;
}
inline std::wstring exeOf(DWORD pid) {
    std::wstring path(1024, L'\0');
    DWORD size = static_cast<DWORD>(path.size());
    const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    const bool ok = p && QueryFullProcessImageNameW(p, 0, path.data(), &size);
    if (p) CloseHandle(p);
    if (!ok) return {};
    path.resize(size);
    return path.substr(path.find_last_of(L"\\/") + 1);
}
inline bool still(DWORD pid, const std::wstring& exe) {
    return _wcsicmp(exeOf(pid).c_str(), exe.c_str()) == 0;
}
// What to undo is kept in a file too: after a crash nothing in memory is left to undo it from.
inline std::wstring noteFile() {
    wchar_t local[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    if (!n || n >= MAX_PATH) return {};
    const std::wstring folder = std::wstring(local) + L"\\ViceWave";
    CreateDirectoryW(folder.c_str(), nullptr);
    return folder + L"\\sound-outputs.txt";
}
inline std::string narrow(const std::wstring& w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
inline std::wstring widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n > 0 ? n : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
// With globalLock held.
inline void writeNotes() {
    const auto file = noteFile();
    if (file.empty()) return;
    if (globalMoved().empty() && globalMuted().empty() && globalLeft().empty()) { DeleteFileW(file.c_str()); return; }
    std::string text = "game\t" + std::to_string(GetCurrentProcessId()) + "\n";
    for (const auto& m : globalMuted()) text += "mute\t" + narrow(m.first) + "\t" + (m.second.prevMute ? "1" : "0") + "\n";
    const auto app = [&](const SavedApp& a) {
        text += "app\t" + narrow(a.exe) + "\t" + narrow(a.prevConsole) + "\t" + narrow(a.prevMultimedia) + "\t" + narrow(a.routedTo) + "\n";
    };
    for (const auto& m : globalMoved()) app(m.second);
    for (const auto& a : globalLeft()) app(a);
    FILE* f = nullptr;
    if (_wfopen_s(&f, (file + L".new").c_str(), L"wb") || !f) return;
    const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    if (fclose(f) == 0 && ok) MoveFileExW((file + L".new").c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING);
}
struct Notes { std::vector<MutedSink> muted; std::vector<SavedApp> apps; };
// The notes of a game that is no longer running.
inline Notes readNotes() {
    Notes out;
    FILE* f = nullptr;
    if (_wfopen_s(&f, noteFile().c_str(), L"rb") || !f) return out;
    char line[4096];
    while (fgets(line, sizeof line, f)) {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        std::vector<std::wstring> part;
        for (size_t from = 0;;) {
            const size_t to = s.find('\t', from);
            part.push_back(widen(s.substr(from, to == std::string::npos ? to : to - from)));
            if (to == std::string::npos) break;
            from = to + 1;
        }
        if (part[0] == L"game" && part.size() == 2) {
            const DWORD pid = wcstoul(part[1].c_str(), nullptr, 10);
            const auto exe = pid == GetCurrentProcessId() ? std::wstring{} : exeOf(pid);
            if (!exe.empty() && still(GetCurrentProcessId(), exe)) { out = {}; break; }   // another copy of the game is using them
        } else if (part[0] == L"mute" && part.size() == 3) out.muted.push_back({part[1], part[2] == L"1" ? TRUE : FALSE, L""});
        else if (part[0] == L"app" && part.size() == 5) {
            SavedApp a;
            a.exe = part[1]; a.prevConsole = part[2]; a.prevMultimedia = part[3]; a.routedTo = part[4];
            out.apps.push_back(std::move(a));
        }
    }
    fclose(f);
    return out;
}
// Whether something other than `app` plays on that output (the game and Windows' own sounds apart).
inline bool usedByOthers(IMMDevice& dev, const std::wstring& app) {
    Microsoft::WRL::ComPtr<IAudioSessionManager2> manager;
    Microsoft::WRL::ComPtr<IAudioSessionEnumerator> sessions;
    int count = 0;
    if (FAILED(dev.Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast<void**>(manager.GetAddressOf()))) ||
        FAILED(manager->GetSessionEnumerator(&sessions)) || FAILED(sessions->GetCount(&count))) return false;
    for (int i = 0; i < count; ++i) {
        Microsoft::WRL::ComPtr<IAudioSessionControl> control;
        Microsoft::WRL::ComPtr<IAudioSessionControl2> identity;
        AudioSessionState state;
        DWORD pid = 0;
        if (FAILED(sessions->GetSession(i, &control)) || FAILED(control->GetState(&state)) || state != AudioSessionStateActive ||
            FAILED(control.As(&identity)) || FAILED(identity->GetProcessId(&pid)) || !pid || pid == GetCurrentProcessId() ||
            identity->IsSystemSoundsSession() == S_OK) continue;
        const auto exe = exeOf(pid);
        if (!exe.empty() && _wcsicmp(exe.c_str(), L"audiodg.exe") != 0 && _wcsicmp(exe.c_str(), app.c_str()) != 0) return true;
    }
    return false;
}
inline void restoreMutedFresh(const std::map<std::wstring, MutedSink>& mutedSnap) {
    if (mutedSnap.empty()) return;
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> devices;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&devices)))) return;
    for (const auto& kv : mutedSnap) {
        Microsoft::WRL::ComPtr<IMMDevice> dev;
        Microsoft::WRL::ComPtr<IAudioEndpointVolume> epVol;
        if (SUCCEEDED(devices->GetDevice(kv.first.c_str(), &dev)) &&
            SUCCEEDED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
                reinterpret_cast<void**>(epVol.GetAddressOf())))) {
            epVol->SetMute(kv.second.prevMute, nullptr);
        }
    }
}
inline bool writePersistedFresh(DWORD pid, ERole role, const std::wstring& devStr, void* policy,
                                HRESULT (STDMETHODCALLTYPE* setFn)(void*, DWORD, EDataFlow, ERole, HSTRING)) {
    if (!policy || !setFn) return false;
    if (devStr.empty())
        return SUCCEEDED(setFn(policy, pid, eRender, role, nullptr));
    HSTRING hs = nullptr;
    if (FAILED(WindowsCreateString(devStr.c_str(), static_cast<UINT32>(devStr.size()), &hs))) return false;
    const HRESULT hr = setFn(policy, pid, eRender, role, hs);
    WindowsDeleteString(hs);
    return SUCCEEDED(hr);
}
}  // namespace detail

// Thread-safe emergency restore callable from WM_CLOSE, SetConsoleCtrlHandler, atexit, or shutdown.
// Initializes WinRT AudioPolicyConfig on the calling thread and restores every app and muted sink.
inline bool restoreAllGlobal() {
    std::map<DWORD, SavedApp> snapshot;
    std::map<std::wstring, MutedSink> mutedSnap;
    {
        std::lock_guard<std::mutex> guard(detail::globalLock());
        if (detail::globalMoved().empty() && detail::globalMuted().empty()) return false;
        snapshot.swap(detail::globalMoved());
        mutedSnap.swap(detail::globalMuted());
    }
    HRESULT roHr = RoInitialize(RO_INIT_MULTITHREADED);
    if (roHr == RPC_E_CHANGED_MODE) roHr = RoInitialize(RO_INIT_SINGLETHREADED);
    const bool roInit = SUCCEEDED(roHr);
    const bool comInit = !roInit && SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    detail::restoreMutedFresh(mutedSnap);
    bool restoredAny = !mutedSnap.empty();
    if (!snapshot.empty()) {
        static const IID kWin11 = {0xab3d4648, 0xe242, 0x459f, {0xb0, 0x2f, 0x54, 0x1c, 0x70, 0x30, 0x63, 0x24}};
        static const IID kWin10 = {0x2a59116d, 0x6c4f, 0x45e0, {0xa7, 0x4f, 0x70, 0x7e, 0x3d, 0xef, 0x77, 0x27}};
        HSTRING cls = nullptr;
        const wchar_t* name = L"Windows.Media.Internal.AudioPolicyConfig";
        if (SUCCEEDED(WindowsCreateString(name, static_cast<UINT32>(wcslen(name)), &cls))) {
            IInspectable* insp = nullptr;
            if (SUCCEEDED(RoGetActivationFactory(cls, __uuidof(IInspectable), reinterpret_cast<void**>(&insp))) && insp) {
                void* raw = nullptr;
                if (FAILED(insp->QueryInterface(kWin11, &raw)))
                    insp->QueryInterface(kWin10, &raw);
                if (raw) {
                    void** vt = *reinterpret_cast<void***>(raw);
                    using SetFn = HRESULT (STDMETHODCALLTYPE*)(void*, DWORD, EDataFlow, ERole, HSTRING);
                    auto setFn = reinterpret_cast<SetFn>(vt[25]);
                    for (const auto& kv : snapshot) {
                        if (!detail::still(kv.first, kv.second.exe)) {   // it closed: put back when it next runs
                            std::lock_guard<std::mutex> guard(detail::globalLock());
                            detail::globalLeft().push_back(kv.second);
                            continue;
                        }
                        const bool ok0 = detail::writePersistedFresh(kv.first, eConsole, kv.second.prevConsole, raw, setFn);
                        const bool ok1 = detail::writePersistedFresh(kv.first, eMultimedia, kv.second.prevMultimedia, raw, setFn);
                        if (ok0 || ok1) restoredAny = true;
                    }
                    static_cast<IUnknown*>(raw)->Release();
                }
                insp->Release();
            }
            WindowsDeleteString(cls);
        }
    }
    if (roInit) RoUninitialize();
    else if (comInit) CoUninitialize();
    {
        std::lock_guard<std::mutex> guard(detail::globalLock());
        detail::writeNotes();
    }
    return restoredAny;
}

class Router {
private:
    using SetFn = HRESULT (STDMETHODCALLTYPE*)(void*, DWORD, EDataFlow, ERole, HSTRING);
    using GetFn = HRESULT (STDMETHODCALLTYPE*)(void*, DWORD, EDataFlow, ERole, HSTRING*);

    void* policy = nullptr;
    SetFn setFn = nullptr;
    GetFn getFn = nullptr;
    bool triedInit = false;
    std::map<DWORD, SavedApp> moved;          // pid -> original persisted endpoints to restore
    std::map<std::wstring, MutedSink> muted;  // endpoint id -> original mute state to restore

    static std::wstring toLower(std::wstring s) {
        for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
        return s;
    }

    static std::wstring policyDeviceString(const std::wstring& mmId) {
        // DEVINTERFACE_AUDIO_RENDER = {e6327cad-dcec-4949-ae8a-991e976a79d2}
        return L"\\\\?\\SWD#MMDEVAPI#" + mmId + L"#{e6327cad-dcec-4949-ae8a-991e976a79d2}";
    }

    bool init() {
        if (triedInit) return policy != nullptr;
        triedInit = true;
        // Win11 (21H2+) and Win10 (1803+) IIDs; both expose SetPersistedDefaultAudioEndpoint at vtable[25]
        // and GetPersistedDefaultAudioEndpoint at vtable[26] (verified live on Win11 AudioSes.dll).
        static const IID kWin11 = {0xab3d4648, 0xe242, 0x459f, {0xb0, 0x2f, 0x54, 0x1c, 0x70, 0x30, 0x63, 0x24}};
        static const IID kWin10 = {0x2a59116d, 0x6c4f, 0x45e0, {0xa7, 0x4f, 0x70, 0x7e, 0x3d, 0xef, 0x77, 0x27}};
        HSTRING cls = nullptr;
        const wchar_t* name = L"Windows.Media.Internal.AudioPolicyConfig";
        if (FAILED(WindowsCreateString(name, static_cast<UINT32>(wcslen(name)), &cls))) return false;
        IInspectable* insp = nullptr;
        if (SUCCEEDED(RoGetActivationFactory(cls, __uuidof(IInspectable), reinterpret_cast<void**>(&insp))) && insp) {
            void* raw = nullptr;
            if (FAILED(insp->QueryInterface(kWin11, &raw)))
                insp->QueryInterface(kWin10, &raw);
            if (raw) {
                void** vt = *reinterpret_cast<void***>(raw);
                policy = raw;
                setFn = reinterpret_cast<SetFn>(vt[25]);
                getFn = reinterpret_cast<GetFn>(vt[26]);
            }
            insp->Release();
        }
        WindowsDeleteString(cls);
        return policy != nullptr;
    }

    std::wstring readPersisted(DWORD pid, ERole role) {
        if (!policy || !getFn) return {};
        HSTRING out = nullptr;
        std::wstring res;
        if (SUCCEEDED(getFn(policy, pid, eRender, role, &out)) && out) {
            const wchar_t* raw = WindowsGetStringRawBuffer(out, nullptr);
            if (raw) res = raw;
            WindowsDeleteString(out);
        }
        return res;
    }

    bool writePersisted(DWORD pid, ERole role, const std::wstring& devStr) {
        if (!policy || !setFn) return false;
        if (devStr.empty())
            return SUCCEEDED(setFn(policy, pid, eRender, role, nullptr));
        HSTRING hs = nullptr;
        if (FAILED(WindowsCreateString(devStr.c_str(), static_cast<UINT32>(devStr.size()), &hs))) return false;
        const HRESULT hr = setFn(policy, pid, eRender, role, hs);
        WindowsDeleteString(hs);
        return SUCCEEDED(hr);
    }

    static std::wstring friendlyName(IMMDevice& dev) {
        Microsoft::WRL::ComPtr<IPropertyStore> ps;
        if (FAILED(dev.OpenPropertyStore(STGM_READ, &ps))) return {};
        PROPVARIANT pv;
        PropVariantInit(&pv);
        std::wstring out;
        if (SUCCEEDED(ps->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal)
            out = pv.pwszVal;
        PropVariantClear(&pv);
        return out;
    }

    // Ranks non-default active render endpoints: prefers silent virtual cables/sinks first, then monitors/HDMI,
    // then any other idle non-default output.
    static int scoreSink(const std::wstring& name) {
        const std::wstring low = toLower(name);
        if (low.find(L"vb-audio") != std::wstring::npos || low.find(L"cable input") != std::wstring::npos ||
            low.find(L"virtual") != std::wstring::npos || low.find(L"null") != std::wstring::npos ||
            low.find(L"voicemeeter") != std::wstring::npos || low.find(L"steam streaming") != std::wstring::npos ||
            low.find(L"sonar") != std::wstring::npos)
            return 100;
        if (low.find(L"nvidia high definition") != std::wstring::npos || low.find(L"amd high definition") != std::wstring::npos ||
            low.find(L"hdmi") != std::wstring::npos || low.find(L"displayport") != std::wstring::npos ||
            low.find(L"monitor") != std::wstring::npos)
            return 80;
        if (low.find(L"digital audio") != std::wstring::npos || low.find(L"s/pdif") != std::wstring::npos ||
            low.find(L"spdif") != std::wstring::npos)
            return 70;
        if (low.find(L"fxsound") != std::wstring::npos || low.find(L"boom") != std::wstring::npos ||
            low.find(L"nahimic") != std::wstring::npos)
            return 5;   // audio enhancers mirror back to real speakers; avoid unless nothing else exists
        return 20;
    }

public:
    ~Router() { shutdown(); }

    void shutdown() {
        restoreAll();
        if (policy) {
            static_cast<IUnknown*>(policy)->Release();
            policy = nullptr;
            setFn = nullptr;
            getFn = nullptr;
        }
        triedInit = false;
    }

    bool pickIdleSink(IMMDeviceEnumerator& devices, const std::wstring& defaultId, const std::wstring& preferredId,
                      const std::wstring& app, Endpoint& out) {
        std::wstring commId;
        {
            Microsoft::WRL::ComPtr<IMMDevice> commDev;
            if (SUCCEEDED(devices.GetDefaultAudioEndpoint(eRender, eCommunications, &commDev)) && commDev) {
                LPWSTR cid = nullptr;
                if (SUCCEEDED(commDev->GetId(&cid)) && cid) { commId = cid; CoTaskMemFree(cid); }
            }
        }
        Microsoft::WRL::ComPtr<IMMDeviceCollection> col;
        if (FAILED(devices.EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col))) return false;
        UINT count = 0;
        if (FAILED(col->GetCount(&count))) return false;
        Endpoint best;
        for (UINT i = 0; i < count; ++i) {
            Microsoft::WRL::ComPtr<IMMDevice> dev;
            if (FAILED(col->Item(i, &dev))) continue;
            LPWSTR rawId = nullptr;
            if (FAILED(dev->GetId(&rawId)) || !rawId) continue;
            std::wstring id(rawId);
            CoTaskMemFree(rawId);
            if (id == defaultId) continue;
            if (!preferredId.empty() && id != preferredId) continue;
            if (preferredId.empty() && !commId.empty() && id == commId) continue;
            if (preferredId.empty() && detail::usedByOthers(*dev.Get(), app)) continue;   // a call or a game on your other headset
            const std::wstring name = friendlyName(*dev.Get());
            const int sc = !preferredId.empty() ? 200 : scoreSink(name);
            if (sc > best.score) best = {id, name, sc};
        }
        if (best.id.empty()) return false;
        out = std::move(best);
        return true;
    }

    // Moves `pid` onto `sink` (both eConsole and eMultimedia), saving its previous persisted endpoint once so
    // restoreAll() returns Windows Volume Mixer to the exact state it was in before ViceWave ran.
    bool routeProcess(DWORD pid, const std::wstring& exe, const Endpoint& sink) {
        if (!pid || sink.id.empty() || !init()) return false;
        const auto existing = moved.find(pid);
        if (existing != moved.end()) {
            std::lock_guard<std::mutex> guard(detail::globalLock());
            if (detail::globalMoved().count(pid)) return true;   // already routed by us
            moved.erase(existing);                               // put back meanwhile (the window's close was cancelled)
        }
        recoverApps();                                           // so what is saved below is your own choice, not ours
        SavedApp saved;
        saved.pid = pid;
        saved.exe = exe;
        saved.prevConsole = readPersisted(pid, eConsole);
        saved.prevMultimedia = readPersisted(pid, eMultimedia);
        saved.routedName = sink.name;
        const std::wstring devStr = policyDeviceString(sink.id);
        saved.routedTo = devStr;
        const bool ok0 = writePersisted(pid, eConsole, devStr);
        const bool ok1 = writePersisted(pid, eMultimedia, devStr);
        if (!ok0 && !ok1) return false;
        {
            std::lock_guard<std::mutex> guard(detail::globalLock());
            detail::globalMoved()[pid] = saved;
            detail::writeNotes();
        }
        moved[pid] = std::move(saved);
        return true;
    }

    // At the start: outputs a crashed game left muted sound again now, and its apps are put back as they run.
    void recover(IMMDeviceEnumerator& devices) {
        const auto notes = detail::readNotes();
        for (const auto& m : notes.muted) setMute(devices, m.id, m.prevMute);
        if (!notes.apps.empty()) {
            std::lock_guard<std::mutex> guard(detail::globalLock());
            auto& left = detail::globalLeft();
            left.insert(left.end(), notes.apps.begin(), notes.apps.end());
        }
        recoverApps();
        std::lock_guard<std::mutex> guard(detail::globalLock());
        detail::writeNotes();
    }
    void recoverApps() {
        std::vector<SavedApp> left;
        {
            std::lock_guard<std::mutex> guard(detail::globalLock());
            left = detail::globalLeft();
        }
        if (left.empty() || !init()) return;
        std::vector<SavedApp> waiting;
        std::vector<std::pair<DWORD, std::wstring>> running;
        const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (all == INVALID_HANDLE_VALUE) return;
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof entry;
        for (BOOL ok = Process32FirstW(all, &entry); ok; ok = Process32NextW(all, &entry)) running.emplace_back(entry.th32ProcessID, entry.szExeFile);
        CloseHandle(all);
        for (const auto& a : left) {
            bool found = false;
            for (const auto& r : running) {
                if (_wcsicmp(r.second.c_str(), a.exe.c_str()) != 0) continue;
                found = true;
                // Only where it is still on the output ViceWave picked: you may have moved it since.
                if (_wcsicmp(readPersisted(r.first, eConsole).c_str(), a.routedTo.c_str()) == 0) writePersisted(r.first, eConsole, a.prevConsole);
                if (_wcsicmp(readPersisted(r.first, eMultimedia).c_str(), a.routedTo.c_str()) == 0) writePersisted(r.first, eMultimedia, a.prevMultimedia);
            }
            if (!found) waiting.push_back(a);
        }
        if (waiting.size() == left.size()) return;
        std::lock_guard<std::mutex> guard(detail::globalLock());
        detail::globalLeft() = std::move(waiting);
        detail::writeNotes();
    }

    static bool setMute(IMMDeviceEnumerator& devices, const std::wstring& id, BOOL mute) {
        Microsoft::WRL::ComPtr<IMMDevice> dev;
        Microsoft::WRL::ComPtr<IAudioEndpointVolume> volume;
        return SUCCEEDED(devices.GetDevice(id.c_str(), &dev)) &&
            SUCCEEDED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast<void**>(volume.GetAddressOf()))) &&
            SUCCEEDED(volume->SetMute(mute, nullptr));
    }
    // Something else started playing on an output muted for the music: it has to be heard.
    void unmuteShared(IMMDeviceEnumerator& devices) {
        for (auto it = muted.begin(); it != muted.end();) {
            Microsoft::WRL::ComPtr<IMMDevice> dev;
            if (FAILED(devices.GetDevice(it->first.c_str(), &dev)) || !detail::usedByOthers(*dev.Get(), it->second.app)) { ++it; continue; }
            setMute(devices, it->first, it->second.prevMute);
            std::lock_guard<std::mutex> guard(detail::globalLock());
            detail::globalMuted().erase(it->first);
            detail::writeNotes();
            it = muted.erase(it);
        }
    }

    // Mutes the secondary routing endpoint's master volume (post-loopback) so the app is completely silent
    // on laptop/monitor/secondary speakers while Process Loopback still captures full-volume audio.
    void muteSink(IMMDeviceEnumerator& devices, const std::wstring& sinkId, const std::wstring& defaultId, const std::wstring& app) {
        if (sinkId.empty() || sinkId == defaultId) return;
        if (muted.find(sinkId) != muted.end()) return;
        Microsoft::WRL::ComPtr<IMMDevice> dev;
        Microsoft::WRL::ComPtr<IAudioEndpointVolume> epVol;
        if (FAILED(devices.GetDevice(sinkId.c_str(), &dev)) ||
            FAILED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
                reinterpret_cast<void**>(epVol.GetAddressOf()))))
            return;
        if (detail::usedByOthers(*dev.Get(), app)) return;
        BOOL prev = FALSE;
        if (FAILED(epVol->GetMute(&prev))) return;
        MutedSink ms{sinkId, prev, app};
        {
            std::lock_guard<std::mutex> guard(detail::globalLock());
            detail::globalMuted()[sinkId] = ms;
            detail::writeNotes();                // before it goes quiet
        }
        if (SUCCEEDED(epVol->SetMute(TRUE, nullptr))) {
            muted[sinkId] = ms;
        } else {
            std::lock_guard<std::mutex> guard(detail::globalLock());
            detail::globalMuted().erase(sinkId);
            detail::writeNotes();
        }
    }

    void restoreAll() {
        std::vector<SavedApp> closed;
        if (policy && setFn) {
            for (const auto& kv : moved) {
                if (!detail::still(kv.first, kv.second.exe)) { closed.push_back(kv.second); continue; }
                writePersisted(kv.first, eConsole, kv.second.prevConsole);
                writePersisted(kv.first, eMultimedia, kv.second.prevMultimedia);
            }
        }
        moved.clear();
        if (!muted.empty()) {
            detail::restoreMutedFresh(muted);
            muted.clear();
        }
        std::lock_guard<std::mutex> guard(detail::globalLock());
        for (auto& a : closed) if (detail::globalMoved().count(a.pid)) detail::globalLeft().push_back(std::move(a));
        detail::globalMoved().clear();
        detail::globalMuted().clear();
        detail::writeNotes();
    }

    std::wstring currentTargetName() const {
        if (moved.empty()) return {};
        return moved.begin()->second.routedName;
    }

    bool hasRouted() const { return !moved.empty() || !muted.empty(); }
};

} // namespace audio_route
