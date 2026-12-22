// Auto-Route after a crash, for real: a test program plays silence, is moved to a spare output and the "game" dies without
// putting anything back; the next one has to. Needs Windows with a second sound output. Nothing stays changed.
//   cl /std:c++17 /EHsc /utf-8 sound_outputs.cpp winmm.lib ole32.lib user32.lib advapi32.lib
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include <wrl/client.h>
#define private public
#include "../src/audio/audio_route.h"
#undef private

using Microsoft::WRL::ComPtr;
static int failures = 0;
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }
static HANDLE run(const std::wstring& exe, const std::wstring& args, bool wait) {
    std::wstring line = L"\"" + exe + L"\" " + args;
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return nullptr;
    CloseHandle(pi.hThread);
    if (wait) WaitForSingleObject(pi.hProcess, 15000);
    return pi.hProcess;
}
static std::wstring defaultId(IMMDeviceEnumerator& all) {
    ComPtr<IMMDevice> d;
    LPWSTR id = nullptr;
    if (FAILED(all.GetDefaultAudioEndpoint(eRender, eConsole, &d)) || FAILED(d->GetId(&id))) return {};
    std::wstring out(id);
    CoTaskMemFree(id);
    return out;
}
static BOOL muted(IMMDeviceEnumerator& all, const std::wstring& id) {
    ComPtr<IMMDevice> d;
    ComPtr<IAudioEndpointVolume> v;
    BOOL m = -1;
    if (SUCCEEDED(all.GetDevice(id.c_str(), &d)) && SUCCEEDED(d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr, &v))) v->GetMute(&m);
    return m;
}
static void playSilence(int seconds) {
    WAVEFORMATEX f{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
    HWAVEOUT out = nullptr;
    static short none[48000 * 2]{};
    WAVEHDR h{reinterpret_cast<LPSTR>(none), sizeof none, 0, 0, WHDR_BEGINLOOP | WHDR_ENDLOOP, 1000};
    if (waveOutOpen(&out, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL)) return;
    waveOutPrepareHeader(out, &h, sizeof h);
    waveOutWrite(out, &h, sizeof h);
    Sleep(DWORD(seconds) * 1000);
}

int wmain(int argc, wchar_t** argv) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IMMDeviceEnumerator> all;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&all));
    const std::wstring mode = argc > 1 ? argv[1] : L"";
    if (mode == L"play") { playSilence(20); return 0; }
    if (mode == L"route") {            // the game: moves the app, mutes the output, crashes
        audio_route::Router r;
        audio_route::Endpoint sink;
        const DWORD pid = wcstoul(argv[2], nullptr, 10);
        const std::wstring app = argv[3], def = defaultId(*all.Get());
        if (!r.pickIdleSink(*all.Get(), def, L"", app, sink) || !r.routeProcess(pid, app, sink)) TerminateProcess(GetCurrentProcess(), 3);
        r.muteSink(*all.Get(), sink.id, def, app);
        TerminateProcess(GetCurrentProcess(), 7);
    }
    wchar_t self[MAX_PATH], temp[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    GetTempPathW(MAX_PATH, temp);
    SetEnvironmentVariableW(L"LOCALAPPDATA", temp);              // the notes go there, not to the real ones
    const std::wstring music = std::wstring(temp) + L"vw_test_music.exe", other = std::wstring(temp) + L"vw_test_other.exe";
    CopyFileW(self, music.c_str(), FALSE);
    CopyFileW(self, other.c_str(), FALSE);
    DeleteFileW(audio_route::detail::noteFile().c_str());

    audio_route::Router r;
    audio_route::Endpoint sink;
    const auto def = defaultId(*all.Get());
    if (!r.pickIdleSink(*all.Get(), def, L"", L"vw_test_music.exe", sink)) { printf("  SKIP  no spare sound output here\n"); return 0; }
    const BOOL before = muted(*all.Get(), sink.id);
    const HANDLE player = run(music, L"play", false);
    Sleep(1000);
    const DWORD pid = GetProcessId(player);
    r.init();
    const auto was = r.readPersisted(pid, eConsole);
    DWORD code = 0;
    const HANDLE game = run(self, L"route " + std::to_wstring(pid) + L" vw_test_music.exe", true);
    GetExitCodeProcess(game, &code);
    check(code == 7, "the game moved the app and died");
    check(r.readPersisted(pid, eConsole) != was, "the app is left on the spare output");
    check(muted(*all.Get(), sink.id) == TRUE, "which is left muted");
    check(!audio_route::detail::readNotes().apps.empty(), "and it is written down");

    Sleep(500);
    ComPtr<IMMDevice> dev;
    all->GetDevice(sink.id.c_str(), &dev);
    check(!audio_route::detail::usedByOthers(*dev.Get(), L"vw_test_music.exe"), "the music app itself doesn't count as somebody else");
    r.recover(*all.Get());
    check(r.readPersisted(pid, eConsole) == was, "the next start puts the app back");
    check(muted(*all.Get(), sink.id) == before, "and the output's sound");
    check(GetFileAttributesW(audio_route::detail::noteFile().c_str()) == INVALID_FILE_ATTRIBUTES, "the notes are gone");

    // An app that closed while it was moved: put back when it next runs.
    check(r.routeProcess(pid, L"vw_test_music.exe", sink), "moved again");
    TerminateProcess(player, 0);
    WaitForSingleObject(player, 3000);
    r.restoreAll();
    check(audio_route::detail::globalLeft().size() == 1, "closed meanwhile: remembered");
    const HANDLE again = run(music, L"play", false);
    Sleep(1000);
    r.recoverApps();
    check(r.readPersisted(GetProcessId(again), eConsole) == was && audio_route::detail::globalLeft().empty(), "and put back when it runs again");

    // Somebody else on the spare output: it is neither picked nor muted.
    const HANDLE call = run(other, L"play", false);
    Sleep(800);
    check(r.routeProcess(GetProcessId(call), L"vw_test_other.exe", sink), "a call on the spare output");
    Sleep(1500);
    if (audio_route::detail::usedByOthers(*dev.Get(), L"vw_test_music.exe")) {
        audio_route::Endpoint pick;
        check(!r.pickIdleSink(*all.Get(), def, L"", L"vw_test_music.exe", pick) || pick.id != sink.id, "it isn't picked");
        r.muteSink(*all.Get(), sink.id, def, L"vw_test_music.exe");
        check(muted(*all.Get(), sink.id) == before, "nor muted");
    } else printf("  SKIP  Windows didn't move the running test sound\n");
    r.restoreAll();
    TerminateProcess(call, 0);
    TerminateProcess(again, 0);
    Sleep(300);
    DeleteFileW(music.c_str());
    DeleteFileW(other.c_str());
    check(muted(*all.Get(), sink.id) == before, "everything as it was");
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
