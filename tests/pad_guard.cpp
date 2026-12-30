// pad_guard.h against a stand-in for the runner: GameInput.dll (/DFAKE_GAMEINPUT) hands this program readings as a runner hands
// them to the game, and this program is the "game" with the import. Run with "hidden" it wipes its import directory first, as
// some runners do.
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>

struct State { uint32_t buttons; float rest[6]; };
#ifdef FAKE_GAMEINPUT
static State g_pad{};
static bool g_there = false;
static long g_open = 0;
extern "C" __declspec(dllexport) void fakePad(bool there, uint32_t buttons) { g_there = there; g_pad.buttons = buttons; for (float& f : g_pad.rest) f = 0.5f; }
extern "C" __declspec(dllexport) long openReadings() { return g_open; }
static HRESULT WINAPI unused() { DebugBreak(); return E_FAIL; }
static ULONG WINAPI releaseReading(void*) { return --g_open; }
static bool WINAPI gamepadState(void*, State* out) { if (!g_there) return false; *out = g_pad; return true; }
static void* g_readingTable[30];
static void* g_reading = g_readingTable;
static HRESULT WINAPI currentReading(void*, uint32_t kind, void*, void** out) {
    if (kind != 0x40000 || !g_there) { *out = nullptr; return 0x838A0003; }
    ++g_open; *out = &g_reading; return S_OK;
}
static void* g_inputTable[20];
static void* g_input = g_inputTable;
extern "C" __declspec(dllexport) HRESULT WINAPI GameInputCreate(void** out) {
    for (void*& f : g_inputTable) f = reinterpret_cast<void*>(&unused);
    g_inputTable[4] = reinterpret_cast<void*>(&currentReading);
    if (!g_readingTable[22]) {
        for (void*& f : g_readingTable) f = reinterpret_cast<void*>(&unused);
        g_readingTable[2] = reinterpret_cast<void*>(&releaseReading);
        g_readingTable[22] = reinterpret_cast<void*>(&gamepadState);
    }
    *out = &g_input;
    return S_OK;
}
#else
#define getGameBase realGetGameBase
#include "natives.h"
#undef getGameBase
static BYTE* getGameBase() { return reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr)); }
#include "pad_guard.h"
extern "C" __declspec(dllimport) HRESULT WINAPI GameInputCreate(void**);

static int g_failed = 0;
static void check(const char* what, bool ok) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++g_failed; }
static char g_said[256] = "";
static void say(const char* line) { strcpy_s(g_said, line); }

int main(int argc, char** argv) {
    void* input = nullptr;
    GameInputCreate(&input);                                   // the game's own
    const HMODULE dll = GetModuleHandleW(L"GameInput.dll");
    const auto pad = reinterpret_cast<void (*)(bool, uint32_t)>(GetProcAddress(dll, "fakePad"));
    const auto open = reinterpret_cast<long (*)()>(GetProcAddress(dll, "openReadings"));
    if (argc > 1 && !strcmp(argv[1], "hidden")) {
        auto* base = getGameBase();
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
        DWORD old; VirtualProtect(nt, sizeof *nt, PAGE_READWRITE, &old);
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT] = {};
    }
    State s{};
    const auto game = [&](uint32_t* buttons) {                 // what the game gets, the way it asks
        void* reading = nullptr;
        using Current = HRESULT(WINAPI*)(void*, uint32_t, void*, void**);
        if (FAILED(reinterpret_cast<Current>((*static_cast<void***>(input))[4])(input, 0x40000, nullptr, &reading))) return false;
        void** t = *static_cast<void***>(reading);
        const bool ok = reinterpret_cast<bool(WINAPI*)(void*, State*)>(t[22])(reading, &s);
        reinterpret_cast<ULONG(WINAPI*)(void*)>(t[2])(reading);
        *buttons = s.buttons;
        return ok;
    };
    uint32_t b = 0;
    pad_guard::keep();
    pad_guard::tick(1, false, say);
    check("without a pad it leaves everything alone", !g_said[0] && !pad_guard::detail::input);
    pad(false, 0);
    pad_guard::tick(1, true, say);
    check("a pad the runner doesn't show yet: it tries again later", !g_said[0] && !pad_guard::detail::done);
    pad(true, 0x3FFF);
    pad_guard::tick(100, true, say);
    check("not before three seconds", !pad_guard::detail::done);
    pad_guard::tick(4000, true, say);
    check("then it is in, and says so", strstr(g_said, "are kept from the game") != nullptr);
    check("the game gets every button while ViceWave is closed", game(&b) && b == 0x3FFF);
    pad_guard::keep();
    check("open: no d-pad, A or B", game(&b) && b == (0x3FFFu & ~0x3CCu));
    pad_guard::keep(true); check("the phone app open: no LB or RB either", game(&b) && b == (0x3FFFu & ~0xFCCu));
    pad_guard::keep(); check("the menu open: they are the game's again", game(&b) && b == (0x3FFFu & ~0x3CCu));
    check("the sticks and triggers still get through", s.rest[0] == 0.5f && s.rest[5] == 0.5f);
    Sleep(150); pad_guard::keep(); Sleep(150);
    check("still kept while it goes on asking", game(&b) && !(b & 0x3CC));
    Sleep(200);
    check("given back by itself after the last frame", game(&b) && b == 0x3FFF);
    pad_guard::keep(); pad_guard::stop();
    check("given back at once when ViceWave stops", game(&b) && b == 0x3FFF);

    void** slot = &(*static_cast<void***>([&] { void* r = nullptr; using C = HRESULT(WINAPI*)(void*, uint32_t, void*, void**);
        reinterpret_cast<C>((*static_cast<void***>(input))[4])(input, 0x40000, nullptr, &r);
        reinterpret_cast<ULONG(WINAPI*)(void*)>((*static_cast<void***>(r))[2])(r); return r; }()))[22];
    void* before = *slot; auto* data = pad_guard::detail::data;
    pad_guard::detail::data = nullptr; pad_guard::detail::input = nullptr; pad_guard::detail::done = false; pad_guard::detail::nextTry = 0;
    pad_guard::tick(9000, true, say);
    check("a reload uses the filter that is there", *slot == before && pad_guard::detail::data == data);
    pad(false, 0); pad_guard::keep();
    check("no pad: the game is told so", !game(&b));
    check("every reading was given back", open() == 0);
    puts(g_failed ? "FAILED" : "all passed");
    return g_failed;
}
#endif
