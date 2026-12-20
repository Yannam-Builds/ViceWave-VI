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
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>
#include <roapi.h>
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
// Initializes WinRT AudioPolicyConfig on the calling thread and restores every app currently moved by ViceWave.
inline bool restoreAllGlobal() {
    std::map<DWORD, SavedApp> snapshot;
    {
        std::lock_guard<std::mutex> guard(detail::globalLock());
        if (detail::globalMoved().empty()) return false;
        snapshot.swap(detail::globalMoved());
    }
    const HRESULT roHr = RoInitialize(RO_INIT_MULTITHREADED);
    const bool roInit = SUCCEEDED(roHr);
    static const IID kWin11 = {0xab3d4648, 0xe242, 0x459f, {0xb0, 0x2f, 0x54, 0x1c, 0x70, 0x30, 0x63, 0x24}};
    static const IID kWin10 = {0x2a59116d, 0x6c4f, 0x45e0, {0xa7, 0x4f, 0x70, 0x7e, 0x3d, 0xef, 0x77, 0x27}};
    HSTRING cls = nullptr;
    const wchar_t* name = L"Windows.Media.Internal.AudioPolicyConfig";
    bool restoredAny = false;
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
    if (roInit) RoUninitialize();
    return restoredAny;
}

class Router {
    using SetFn = HRESULT (STDMETHODCALLTYPE*)(void*, DWORD, EDataFlow, ERole, HSTRING);
    using GetFn = HRESULT (STDMETHODCALLTYPE*)(void*, DWORD, EDataFlow, ERole, HSTRING*);

    void* policy = nullptr;
    SetFn setFn = nullptr;
    GetFn getFn = nullptr;
    bool triedInit = false;
    std::map<DWORD, SavedApp> moved;   // pid -> original persisted endpoints to restore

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
            return 60;
        if (low.find(L"digital audio") != std::wstring::npos || low.find(L"s/pdif") != std::wstring::npos ||
            low.find(L"spdif") != std::wstring::npos)
            return 50;
        if (low.find(L"fxsound") != std::wstring::npos)
            return 25;
        return 10;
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

    bool pickIdleSink(IMMDeviceEnumerator& devices, const std::wstring& defaultId, const std::wstring& preferredId, Endpoint& out) {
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
        if (existing != moved.end()) return true;   // already routed by us
        SavedApp saved;
        saved.pid = pid;
        saved.exe = exe;
        saved.prevConsole = readPersisted(pid, eConsole);
        saved.prevMultimedia = readPersisted(pid, eMultimedia);
        saved.routedName = sink.name;
        const std::wstring devStr = policyDeviceString(sink.id);
        const bool ok0 = writePersisted(pid, eConsole, devStr);
        const bool ok1 = writePersisted(pid, eMultimedia, devStr);
        if (!ok0 && !ok1) return false;
        {
            std::lock_guard<std::mutex> guard(detail::globalLock());
            detail::globalMoved()[pid] = saved;
        }
        moved[pid] = std::move(saved);
        return true;
    }

    void restoreProcess(DWORD pid) {
        const auto it = moved.find(pid);
        if (it == moved.end()) return;
        if (policy && setFn) {
            writePersisted(pid, eConsole, it->second.prevConsole);
            writePersisted(pid, eMultimedia, it->second.prevMultimedia);
        }
        moved.erase(it);
        std::lock_guard<std::mutex> guard(detail::globalLock());
        detail::globalMoved().erase(pid);
    }

    void restoreAll() {
        if (policy && setFn) {
            for (const auto& kv : moved) {
                writePersisted(kv.first, eConsole, kv.second.prevConsole);
                writePersisted(kv.first, eMultimedia, kv.second.prevMultimedia);
            }
        }
        moved.clear();
        std::lock_guard<std::mutex> guard(detail::globalLock());
        detail::globalMoved().clear();
    }

    std::wstring currentTargetName() const {
        if (moved.empty()) return {};
        return moved.begin()->second.routedName;
    }

    bool hasRouted() const { return !moved.empty(); }
};

} // namespace audio_route
