// The phone app with VISE running: the tile is VISE's, and without VISE it stays with ViceHook. Both are stand-ins made from
// this file, so no game is needed. Build three times from an x64 prompt, in an empty folder (SDK: ViceHook's, with ViceHook.lib):
//   cl /LD /DFAKE_VICEHOOK phone_vise.cpp /Fe:ViceHook.dll /link /NOIMPLIB   and   cl /LD /DFAKE_VISE phone_vise.cpp /Fe:vise_core.dll
//   cl /std:c++17 /EHsc /utf-8 /I..\src /I..\src\phone /I..\src\library /I..\src\audio /I..\src\screen /I..\src\radio /ISDK\inc
//      phone_vise.cpp ..\src\radio\station_icon.cpp SDK\ViceHook.lib user32.lib ole32.lib windowscodecs.lib
// Both folders need ViceWaveStation/logo.png from installer, or link src/voice_resources.rc compiled with rc.
// Then the same again in another folder with ViceHook.dll built with /DVISES_OWN: VISE's ViceHook.dll, without the phone calls.
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#define OUT_ extern "C" __declspec(dllexport)

#if defined(FAKE_VICEHOOK)
OUT_ int tiles = 0, up = 0, shown = 0;
OUT_ uint32_t focus = 0;
#ifndef VISES_OWN
OUT_ BOOL phoneAppAdd(uint32_t, uint64_t) { tiles = 1; return TRUE; }
OUT_ BOOL phoneAppRemove(uint32_t) { tiles = 0; return TRUE; }
OUT_ int phoneAppShown(uint32_t) { return shown; }
OUT_ uint32_t phoneFocusedApp() { return focus; }
OUT_ BOOL phoneScreenShow(int) { return TRUE; }
OUT_ BOOL phoneScreenOpen() { return up; }
OUT_ int eventSubscribe(HMODULE, const char*, void*, void*) { return 1; }
OUT_ BOOL eventUnsubscribe(int) { return TRUE; }
OUT_ int layerBegin(int) { static int n = 0; return ++n; }
OUT_ void layerEnd() {}
OUT_ void layerFree(int) {}
#endif
OUT_ int createTextureFromPixels(const uint32_t*, int, int) { return 1; }
OUT_ BOOL setTexturePixels(int, const uint32_t*, int, int) { return TRUE; }
static bool kept[256];                    // as ViceHook: a kept key reads as up for everyone, but not in the handler
OUT_ void blockGameKey(int vk) { kept[vk & 255] = true; }
OUT_ int isKept(int vk) { return kept[vk & 255]; }
OUT_ void (*handler)(DWORD, WORD, BYTE, BOOL, BOOL, BOOL, BOOL) = nullptr;
OUT_ void keyboardHandlerRegister(void (*h)(DWORD, WORD, BYTE, BOOL, BOOL, BOOL, BOOL)) { handler = h; }
OUT_ void keyboardHandlerUnregister(void*) { handler = nullptr; }
OUT_ void press(int vk, int down) { if (handler) handler(vk, 1, 0, FALSE, FALSE, !down, !down); }
OUT_ int panels = 0, inside = 1;
OUT_ void drawImage(int, float x, float y, float w, float h, float) { ++panels; if (x < 0 || y < 0 || x + w > 1 || y + h > 1 || h < .5f) inside = 0; }
OUT_ void drawRect(float, float, float, float, uint32_t) {}
OUT_ void blockGameInput(uint32_t) {}
OUT_ int cancelOff = 0, controlsOff = 0;     // how often the game's Back, and any control, was switched off
static uint64_t call_[8]; static int args_ = 0; static uint64_t id_ = 0, answer_[16];
OUT_ void nativeInit(uint64_t id) { id_ = id; args_ = 0; }
OUT_ void nativePush64(uint64_t v) { if (args_ < 8) call_[args_++] = v; }
OUT_ uint64_t* nativeCall() { if (id_ == 0xF863094301664992ull && args_ == 3 && !call_[0] && !call_[2]) { ++controlsOff; cancelOff += call_[1] == 0x156F7119; } return answer_; }
#elif defined(FAKE_VISE)
struct Api { uint32_t size, version, available, reserved; void* ctx; void* calls[90]; };
OUT_ int ready = 0, addAnswer = 7, giveId = 1, pollAnswer = 0, launches = 0, tile = 0, overlay = 0, adds = 0, size = sizeof(Api);
static int add(void* c, const char* name, const char* label, uint64_t icon, uint32_t* id) {
    ++adds; *id = 0;
    if (c != &ready || strcmp(name, "vicewave") || strcmp(label, "ViceWave") || !icon) return 2;
    if (giveId) *id = 0x4C415008, tile = 1;
    return addAnswer;
}
static int removeApp(void*, uint32_t id) { if (id == 0x4C415008) tile = 0; return 0; }
static int poll(void*, uint32_t id, uint32_t* out) { *out = 0; if (id == 0x4C415008 && launches) { --launches; *out = id; } return pollAnswer; }
static int cover(void*, uint32_t token, int32_t on, const char*) { if (token == 0x4C415008) overlay = on; return 0; }
OUT_ int bound = 0, phone = 0, middle = 0;
static int rgba(void*, const char*, uint32_t w, uint32_t h, const uint8_t* p, size_t n, uint64_t* key) {
    if (w != 256 || h != 256 || n != 256 * 256 * 4) return 2;
    middle = p[(128 * 256 + 128) * 4 + 3];
    *key = 77;
    return 0;
}
static int bindPicture(void*, uint64_t asset, uint64_t key) { if (asset != 0x1F5A153C36033D58ull) return 2; bound = key == 77; return 0; }
static int release(void*, uint64_t) { return 0; }
static int isOpen(void*, int32_t* o) { *o = phone; return 0; }
static int rect(void*, float* x, float* y, float* w, float* h) { *x = .775f; *y = .445f; *w = .175f; *h = .485f; return 0; }
OUT_ int vise_core_get_gameui_api(void* out, uint32_t room) {
    if (!ready) return 0;
    Api a{static_cast<uint32_t>(size), 1, 1, 0, &ready, {}};
    a.calls[15] = (void*)add; a.calls[16] = (void*)removeApp; a.calls[45] = (void*)poll; a.calls[77] = (void*)cover;
    a.calls[34] = (void*)release; a.calls[35] = (void*)bindPicture; a.calls[39] = (void*)isOpen; a.calls[40] = (void*)rect; a.calls[71] = (void*)rgba;
    a.size = a.size < room ? a.size : room;
    memcpy(out, &a, a.size);
    return 1;
}
#else
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "phone_app.cpp"
#include "station_icon.h"
namespace phone_ui {   // the screen itself isn't what is tested
struct Renderer {};
Screen::Screen() {} Screen::~Screen() {}
void Screen::setModel(Model) {} void Screen::open() {} void Screen::openDownloads() {}
static int turned = 0;
void Screen::turnTab(int dir) { turned += dir; }
bool Screen::showFolder(const std::wstring&, Action&) { return false; }
static int lastKey = -1;
bool Screen::key(Key key, bool, Action&, bool) { lastKey = int(key); return key != Key::Back; }
bool Screen::typing() { return false; } void Screen::type(const std::wstring&) {}
std::wstring Screen::picked() { return {}; } bool Screen::settle(unsigned long long, Action&) { return false; }
const uint32_t* Screen::render(double) { static uint32_t p[kWidth * kHeight]; return p; }
const uint32_t* Screen::renderName() { return render(0); }
bool Screen::moving() const { return false; } std::string Screen::error() const { return {}; }
}
static std::string said;
static int failures = 0;
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }
static unsigned long long now = 1000;
static void step(unsigned short buttons = 0, int ms = 33, bool keyboard = false) { now += ms; phone_app::tick(now, {buttons, keyboard}); }
static int panel() {
    LoadLibraryW(L"vise_core.dll");
    const HMODULE vh = GetModuleHandleW(L"ViceHook.dll"), vise = GetModuleHandleW(L"vise_core.dll");
    const auto H = [&](const char* n) -> int& { return *reinterpret_cast<int*>(GetProcAddress(vh, n)); };
    const auto V = [&](const char* n) -> int& { return *reinterpret_cast<int*>(GetProcAddress(vise, n)); };
    const auto log = [](const char* line) { said += line; said += '\n'; };
    const auto press = reinterpret_cast<void (*)(int, int)>(GetProcAddress(vh, "press"));
    check(phone_app::start(log), "VISE's own ViceHook.dll: the app starts");
    step(0, 1100); V("ready") = 1; step(0, 1100);
    check(V("tile") == 1, "its tile is on VISE's phone");
    V("phone") = 1; V("launches") = 1; step(); Sleep(400); step(); step();
    check(phone_app::open() && H("panels") > 0 && H("inside"), "chosen: its screen is drawn over the phone, inside the window");
    step(0, 33, true);
    press(VK_BACK, 1); step(0, 33, true); press(VK_BACK, 0); step(0, 33, true); step(0, 33, true); Sleep(100);
    const int drawn = H("panels"); step(); step();
    check(!phone_app::open() && H("panels") == drawn, "Backspace closes it and it is gone");
    V("launches") = 1; step(); V("phone") = 0; step();
    check(!phone_app::open(), "putting the phone away closes it");
    phone_app::stop();
    check(!V("tile"), "stop takes the tile away");
    station_icon::start(); Sleep(500); station_icon::tick(5000);
    check(V("bound") == 1 && station_icon::throughVise(), "the station's icon is answered with ViceWave's");
    station_icon::stop();
    check(!V("bound"), "and given back");
    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures;
}
int main() {
    if (!GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "phoneAppAdd")) return panel();
    const HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    const auto H = [&](const char* n) -> int& { return *reinterpret_cast<int*>(GetProcAddress(vh, n)); };
    const auto log = [](const char* line) { said += line; said += '\n'; };
    const auto has = [&](const char* t) { return said.find(t) != std::string::npos; };

    static int kept = 0;
    check(phone_app::start(log, [](bool) { ++kept; }) && H("tiles") == 1, "no VISE: the tile is ViceHook's");
    H("up") = 1;
    step(); step(0, 3500);
    check(has("isn't on it"), "a phone without the tile is in the log");
    H("up") = 0;
    const HMODULE vise = LoadLibraryW(L"vise_core.dll");
    const auto V = [&](const char* n) -> int& { return *reinterpret_cast<int*>(GetProcAddress(vise, n)); };
    step(0, 1100);
    check(H("tiles") == 1 && !V("adds"), "VISE not ready yet: ViceHook keeps it");
    V("ready") = 1; V("giveId") = 0;
    step(0, 1100);
    check(H("tiles") == 1 && V("adds") == 1, "VISE can't yet: asked again later");
    V("giveId") = 1;
    step(); check(V("adds") == 1, "at most once a second");
    step(0, 1100);
    check(V("tile") && H("tiles") == 0 && has("through VISE"), "VISE has the tile, ViceHook doesn't");
    step(0, 1100); check(V("adds") == 2, "and isn't asked again");
    H("up") = 1; V("launches") = 1;
    step(0x1000);
    check(kept == 1, "the phone underneath gets no buttons while it is open");
    check(phone_app::open() && V("overlay") == 1, "chosen on VISE's page: opens, and VISE leaves its pages alone");
    step(0x0200); step(0x0200); check(phone_ui::turned == 1, "RB turns one tab, however long it is held"); kept = 1;
    step(0x0100); check(phone_ui::turned == 0, "LB the other way"); kept = 1;
    step(0); step(0x0300); check(phone_ui::turned == 0, "both at once: neither"); kept = 1;
    step(0); step(0x2000);
    check(!phone_app::open() && V("overlay") == 1, "Back closes it; VISE waits until the button is let go");
    check(kept == 3, "nor the press that closed it");
    int off = H("cancelOff");
    check(off > 5 && H("controlsOff") > off * 20, "the phone's own controls are off in the game while it is open");
    step(0); check(H("cancelOff") == off + 1, "and just after the press that closed it");
    step(0, 400); off = H("cancelOff"); step(0); check(H("cancelOff") == off, "then they are the game's again");
    step(0); step(0); check(kept == 3 && !V("overlay"), "then VISE has its pages back");
    V("launches") = 1; step(); H("up") = 0; step();
    check(!phone_app::open() && !V("overlay"), "putting the phone away closes it");
    const auto press = reinterpret_cast<void (*)(int, int)>(GetProcAddress(vh, "press"));
    H("up") = 1; V("launches") = 1; step(0, 33, true); step(0, 33, true);
    phone_ui::lastKey = -1; press(VK_DOWN, 1); step(0, 33, true); press(VK_DOWN, 0); step(0, 33, true);
    check(reinterpret_cast<int (*)(int)>(GetProcAddress(vh, "isKept"))(VK_DOWN) && phone_ui::lastKey == int(phone_ui::Key::Down), "a key kept from the game still works in the app");
    press(VK_RETURN, 1); step(0, 33, true); press(VK_RETURN, 0); step(0, 33, true);
    check(phone_ui::lastKey == int(phone_ui::Key::Ok), "Enter too");
    press(VK_BACK, 1); step(0, 33, true); press(VK_BACK, 0); step(0, 33, true); step(0, 33, true);
    check(!phone_app::open(), "and Backspace closes it");
    H("up") = 0; step();
    phone_app::stop();
    check(!V("tile") && !H("tiles"), "stop takes the tile away");
    V("pollAnswer") = 5; phone_app::start(log); step(0, 1100);
    check(!V("tile") && H("tiles") == 1 && has("didn't take it"), "VISE that can't report launches: back to ViceHook's");
    phone_app::stop(); vise::table = {}; V("pollAnswer") = 0; V("size") = 200; said.clear();
    phone_app::start(log); step(0, 1100);
    check(!V("tile") && H("tiles") == 1 && has("too old"), "an older VISE: ViceHook's");
    phone_app::stop();
    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures;
}
#endif
