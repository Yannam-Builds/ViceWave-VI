// Quiet Capture for real: a test program plays a tone, too quiet to hear, on the default output. ViceWave's own capture code
// turns it down, gets it back at full size, puts its volume back, and does the same after a "game" that crashed. Needs
// Windows with a sound output. Nothing stays changed.
//   cl /std:c++17 /EHsc /utf-8 /await:strict quiet_capture.cpp winmm.lib ole32.lib user32.lib advapi32.lib mmdevapi.lib xaudio2.lib
#include "../src/audio/audio_route.h"
static bool closeOnNote = false;
static BOOL WINAPI writeRecoveryNote(LPCWSTR from, LPCWSTR to, DWORD flags);
#define MoveFileExW writeRecoveryNote
#include "../src/audio/quiet_capture.h"
#undef MoveFileExW
#include "../src/audio/spatial.cpp"

static BOOL WINAPI writeRecoveryNote(LPCWSTR from, LPCWSTR to, DWORD flags) {
    const BOOL ok = MoveFileExW(from, to, flags);
    if (ok && closeOnNote) {
        closeOnNote = false;
        quiet::detail::blockedUntil = GetTickCount64() + 5000;   // close begins just after the note is installed
    }
    return ok;
}
#include <mmsystem.h>
#include <cstdio>
using Microsoft::WRL::ComPtr;
namespace player { std::size_t read(short*, std::size_t) { return 0; } }

static int failures = 0;
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }
static std::wstring self() { wchar_t p[MAX_PATH]{}; GetModuleFileNameW(nullptr, p, MAX_PATH); return p; }
static const wchar_t* tone = L"vw_quiet_tone.exe";
static PROCESS_INFORMATION run(const std::wstring& exe, const std::wstring& args) {
    std::wstring line = L"\"" + exe + L"\" " + args;
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    return pi;
}
static float now(IMMDeviceEnumerator& all) {
    float v = -1;
    quiet::detail::each(all, tone, [&](const std::wstring&, ISimpleAudioVolume& s) { s.GetMasterVolume(&v); });
    return v;
}
constexpr float yours = 0.01f;   // the tone's own volume in the mixer: -40 dB
static void playTone(int seconds) {
    std::vector<short> samples(48000 * 2);
    WAVEFORMATEX f{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
    HWAVEOUT out = nullptr;
    if (waveOutOpen(&out, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL)) return;
    // Silence until its volume is down, then the tone.
    WAVEHDR quietHeader{reinterpret_cast<LPSTR>(samples.data()), DWORD(samples.size() * 2), 0, 0, 0, 0};
    waveOutPrepareHeader(out, &quietHeader, sizeof quietHeader);
    waveOutWrite(out, &quietHeader, sizeof quietHeader);
    Sleep(150);
    ComPtr<IMMDeviceEnumerator> all;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&all));
    ComPtr<IMMDevice> dev;
    ComPtr<IAudioSessionManager> manager;
    ComPtr<ISimpleAudioVolume> volume;
    if (FAILED(all->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) ||
        FAILED(dev->Activate(__uuidof(IAudioSessionManager), CLSCTX_INPROC_SERVER, nullptr, &manager)) ||
        FAILED(manager->GetSimpleAudioVolume(nullptr, FALSE, &volume)) || FAILED(volume->SetMasterVolume(yours, nullptr))) return;
    static std::vector<short> loud(48000 * 2);
    for (int i = 0; i < 48000; ++i) loud[2 * i] = loud[2 * i + 1] = short(8192 * std::sin(6.283185307 * 440 * i / 48000));   // 0.25
    WAVEHDR h{reinterpret_cast<LPSTR>(loud.data()), DWORD(loud.size() * 2), 0, 0, WHDR_BEGINLOOP | WHDR_ENDLOOP, 1000};
    waveOutPrepareHeader(out, &h, sizeof h);
    waveOutWrite(out, &h, sizeof h);
    Sleep(DWORD(seconds) * 1000);
}
struct Heard { float peak = 0, rms = 0; double error = 1; std::size_t frames = 0; };
static Heard listen(int ms) {
    std::vector<float> all;
    float block[960];
    const auto start = GetTickCount64();
    std::size_t asked = 0;
    while (GetTickCount64() < start + ms) {
        for (; asked < std::size_t(GetTickCount64() - start) * 48; asked += 480) {   // at the pace the game reads
            const auto n = spatial::readGame(block, 480);
            all.insert(all.end(), block, block + n * 2);
        }
        Sleep(5);
    }
    Heard h;
    h.frames = all.size() / 2;
    for (std::size_t i = 0; i < h.frames; ++i) h.peak = (std::max)(h.peak, std::fabs(all[2 * i]));
    // What isn't the tone, in each 25 ms (the reader keeps pace by 0.15 %, which shifts a longer one); the worst.
    constexpr std::size_t part = 1200;
    double total = 0;
    std::size_t parts = 0;
    h.error = 0;
    for (std::size_t from = 0; from + part <= h.frames; from += part, ++parts) {
        double sum = 0, sn = 0, cs = 0;
        for (std::size_t i = 0; i < part; ++i) {
            const double v = all[2 * (from + i)], a = 6.283185307179586 * 440 * double(i) / 48000;
            sum += v * v; sn += v * std::sin(a); cs += v * std::cos(a);
        }
        total += sum;
        h.error = (std::max)(h.error, sum > 0 ? 1 - 2 * (sn * sn + cs * cs) / part / sum : 1.);
    }
    if (parts) h.rms = float(std::sqrt(total / double(parts * part)));
    return h;
}

int wmain(int argc, wchar_t** argv) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const std::wstring mode = argc > 1 ? argv[1] : L"";
    if (mode == L"tone") { playTone(40); return 0; }
    spatial::Mix mix{spatial::Mode::Cabin, 0.f, 0.f, 18000.f};
    if (mode == L"crash") {                      // a game that dies with the app turned down
        spatial::set(mix, tone);
        spatial::start();
        Sleep(3000);
        TerminateProcess(GetCurrentProcess(), 1);
    }
    ComPtr<IMMDeviceEnumerator> all;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&all));
    const auto me = self();
    const auto copy = me.substr(0, me.find_last_of(L'\\') + 1) + tone;
    CopyFileW(me.c_str(), copy.c_str(), FALSE);

    printf("the booster\n");
    {
        quiet::detail::openAt = 1;
        quiet::Booster b;
        float in[4]{0.5e-4f, -0.5e-4f, 0, 1e-4f}, out[4]{};
        check(b.boost(in, out, 4, 1.f, 1000) && std::fabs(out[0] - .5f) < 1e-4f && std::fabs(out[3] - 1.f) < 1e-4f, "-80 dB comes back at full size");
        check(b.boost(in, out, 4, .5f, 1001) && std::fabs(out[0] - .25f) < 1e-4f, "and at the app's own volume");
        float loud[4]{.3f, 0, 0, 0};
        check(!b.boost(loud, out, 4, 1.f, 1002), "a block at normal volume is left out, not blasted");
        check(!b.boost(in, out, 4, 1.f, 1400) && b.boost(in, out, 4, 1.f, 1600), "and so is the half second after it");
        quiet::detail::openAt = 0;
        check(!b.boost(in, out, 4, 1.f, 9000), "nothing before the app is turned down");
    }

    printf("a real app on the default output\n");
    auto app = run(copy, L"tone");
    Sleep(700);
    check(std::fabs(now(*all.Get()) - yours) < 1e-3f, "the test app plays at its own volume");
    for (bool mute : {false, true}) {
        const float initial = mute ? quiet::low : 0.f;
        quiet::detail::each(*all.Get(), tone, [&](const std::wstring&, ISimpleAudioVolume& v) {
            v.SetMasterVolume(initial, nullptr);
            v.SetMute(mute, nullptr);
        });
        check(!quiet::lower(*all.Get(), tone) && !quiet::holding(), mute ? "muted session left alone" : "zero session left alone");
        quiet::restore(*all.Get());
        quiet::detail::each(*all.Get(), tone, [&](const std::wstring&, ISimpleAudioVolume& v) {
            BOOL muted = FALSE;
            float level = -1;
            v.GetMute(&muted);
            v.GetMasterVolume(&level);
            check(bool(muted) == mute && std::fabs(level - initial) < 1e-5f, "original silence survives restore");
            v.SetMasterVolume(yours, nullptr);
            v.SetMute(FALSE, nullptr);
        });
    }
    closeOnNote = true;
    const bool loweredWhileClosing = quiet::lower(*all.Get(), tone);
    check(!closeOnNote && !loweredWhileClosing && std::fabs(now(*all.Get()) - yours) < 1e-5f,
        "close after writing the note leaves the session untouched");
    closeOnNote = false;
    quiet::restore(*all.Get());
    quiet::detail::blockedUntil = 0;

    for (bool mute : {false, true}) {
        check(quiet::lower(*all.Get(), tone), "recovery note installed before the slider changes");
        quiet::detail::each(*all.Get(), tone, [&](const std::wstring&, ISimpleAudioVolume& v) {
            if (mute) v.SetMute(TRUE, nullptr);
            else v.SetMasterVolume(0.f, nullptr);
        });
        quiet::restore(*all.Get());
        quiet::detail::each(*all.Get(), tone, [&](const std::wstring&, ISimpleAudioVolume& v) {
            BOOL muted = FALSE;
            float level = -1;
            v.GetMute(&muted);
            v.GetMasterVolume(&level);
            check(bool(muted) == mute && std::fabs(level - (mute ? yours : 0.f)) < 1e-6f,
                mute ? "restore puts the owned slider back and keeps it muted" : "restore leaves a manually zeroed slider alone");
            v.SetMute(FALSE, nullptr);
            v.SetMasterVolume(yours, nullptr);
        });
        quiet::recover(*all.Get());
    }

    // Left at our own level with nothing in the notes: a crash, and never your choice.
    quiet::detail::each(*all.Get(), tone, [&](const std::wstring&, ISimpleAudioVolume& v) { v.SetMasterVolume(quiet::low, nullptr); });
    quiet::lower(*all.Get(), tone);
    quiet::restore(*all.Get());
    check(now(*all.Get()) > .99f, "our own level without a note comes back up");
    quiet::detail::each(*all.Get(), tone, [&](const std::wstring&, ISimpleAudioVolume& v) { v.SetMasterVolume(yours, nullptr); });

    spatial::set(mix, tone);
    spatial::feedGame(true, false);
    spatial::start();
    Sleep(2000);
    check(now(*all.Get()) < quiet::lowLimit, "it is turned down to -80 dB");
    check(std::fabs(quiet::volume(tone) - yours) < 1e-3f, "its own volume is remembered");
    quiet::volume(tone, 1.f);                    // as if you turned it up on the phone: nothing but the capture changes
    check(now(*all.Get()) < quiet::lowLimit, "a new volume from ViceWave doesn't bring it back to the speakers");
    listen(500);
    const auto h = listen(2500);
    printf("        heard %zu frames, peak %.3f (0.250 sent), rms %.4f, noise and distortion %.1f dB\n", h.frames, h.peak, h.rms, 10 * std::log10(h.error + 1e-12));
    check(h.frames > 48000, "the capture keeps coming");
    check(std::fabs(h.rms - .25f / 1.41421f) < .01f, "at the size it was sent");
    check(h.error < 1e-4, "and clean (noise under -40 dB)");
    quiet::volume(tone, yours);
    spatial::stop();
    check(std::fabs(now(*all.Get()) - yours) < 1e-3f, "its volume is back after the game");
    check(GetFileAttributesW(quiet::detail::noteFile().c_str()) == INVALID_FILE_ATTRIBUTES, "and nothing is left in the notes");

    printf("after a crash\n");
    auto game = run(me, L"crash");
    WaitForSingleObject(game.hProcess, 15000);
    check(now(*all.Get()) < quiet::lowLimit, "a crashed game leaves it turned down");
    quiet::detail::each(*all.Get(), tone, [&](const std::wstring&, ISimpleAudioVolume& v) { v.SetMute(TRUE, nullptr); });
    quiet::detail::blockedUntil = 0;
    spatial::set({}, nullptr);
    spatial::start();
    Sleep(1500);
    check(std::fabs(now(*all.Get()) - yours) < 1e-3f, "the next start puts it back");
    quiet::detail::each(*all.Get(), tone, [&](const std::wstring&, ISimpleAudioVolume& v) {
        BOOL muted = FALSE;
        check(SUCCEEDED(v.GetMute(&muted)) && muted, "crash recovery keeps the restored session muted");
    });
    spatial::stop();
    check(GetFileAttributesW(quiet::detail::noteFile().c_str()) == INVALID_FILE_ATTRIBUTES, "and nothing is left in the notes");
    TerminateProcess(app.hProcess, 0);
    WaitForSingleObject(app.hProcess, 3000);
    Sleep(200);
    DeleteFileW(copy.c_str());
    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures;
}
