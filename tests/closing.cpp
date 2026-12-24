// The game closes while the music app is still on the spare output: it goes back to its own and isn't moved again, unless
// the close was cancelled. Needs Windows with a second sound output. Plays silence; nothing stays changed. About 20 s.
//   cl /std:c++17 /EHsc /utf-8 /I..\src /I..\src\library /I..\src\audio /I..\src\screen closing.cpp ..\src\audio\spatial.cpp
//      winmm.lib ole32.lib user32.lib advapi32.lib windowsapp.lib mmdevapi.lib xaudio2.lib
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
#include "audio_route.h"
#undef private
#include "spatial.h"
#include "player.h"

size_t player::read(short* out, size_t frames) { std::fill(out, out + frames * 2, short(0)); return frames; }

static int failures = 0, pauses = 0;
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); fflush(stdout); if (!ok) ++failures; }
static void pump(int ms) {
    for (const auto until = GetTickCount64() + ms; GetTickCount64() < until; Sleep(5))
        for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
}

int wmain(int argc, wchar_t**) {
    if (argc > 1) {
        WAVEFORMATEX f{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
        HWAVEOUT out = nullptr;
        static short none[48000 * 2]{};
        WAVEHDR h{reinterpret_cast<LPSTR>(none), sizeof none, 0, 0, WHDR_BEGINLOOP | WHDR_ENDLOOP, 1000};
        if (waveOutOpen(&out, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL)) return 1;
        waveOutPrepareHeader(out, &h, sizeof h);
        waveOutWrite(out, &h, sizeof h);
        Sleep(60000);
        return 0;
    }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    wchar_t self[MAX_PATH], temp[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    GetTempPathW(MAX_PATH, temp);
    SetEnvironmentVariableW(L"LOCALAPPDATA", temp);              // the notes go there, not to the real ones
    DeleteFileW(audio_route::detail::noteFile().c_str());
    const std::wstring music = std::wstring(temp) + L"vw_test_music.exe";
    CopyFileW(self, music.c_str(), FALSE);
    std::wstring line = L"\"" + music + L"\" play";
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION app{};
    if (!CreateProcessW(music.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &app)) return 1;
    WNDCLASSW c{};
    c.lpfnWndProc = [](HWND w, UINT m, WPARAM a, LPARAM b) -> LRESULT { return m == WM_CLOSE ? 0 : DefWindowProcW(w, m, a, b); };   // asks first, as games do
    c.lpszClassName = L"vw_test_game";
    RegisterClassW(&c);
    const HWND game = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, c.lpszClassName, L"", WS_POPUP | WS_VISIBLE, -3000, -3000, 200, 100, nullptr, nullptr, nullptr, nullptr);

    audio_route::Router look;
    look.init();
    const auto at = [&] { return look.readPersisted(app.dwProcessId, eConsole); };
    pump(1000);
    const auto own = at();
    spatial::setExitPauseCallback([] { ++pauses; });
    spatial::start();
    spatial::Mix mix;
    mix.mode = spatial::Mode::Cabin;
    spatial::set(mix, L"vw_test_music.exe");
    for (int i = 0; i < 50 && at() == own; ++i) pump(100);
    if (at() == own) { printf("  SKIP  no spare sound output here\n"); TerminateProcess(app.hProcess, 0); return 0; }
    pump(1000);
    const auto stays = [&](int ms) { int away = 0; for (int i = 0; i < ms / 20; ++i) { pump(20); away += at() != own; } return away; };

    SendMessageW(game, WM_CLOSE, 0, 0);
    int away = stays(5000);
    printf("  (looked 250 times in 5 s after the close: on the spare output %d times)\n", away);
    check(away <= 2, "the game closes: the app is back on its own output and stays there");
    check(pauses == 1, "and the music was paused");
    pump(7000);
    check(at() != own, "the close was cancelled: the app is moved again");
    SendMessageW(game, WM_CLOSE, 0, 0);
    check(pauses == 2, "the next close pauses the music too");
    DestroyWindow(game);
    away = stays(3000);
    printf("  (looked 150 times in 3 s after the window went: on the spare output %d times)\n", away);
    check(away <= 2, "the window is gone: it stays on its own output");
    spatial::stop();
    check(at() == own, "everything as it was");
    TerminateProcess(app.hProcess, 0);
    WaitForSingleObject(app.hProcess, 3000);
    DeleteFileW(music.c_str());
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
