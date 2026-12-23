// ViceWave as an app on the in-game phone. See phone_app.h.
#define NOMINMAX
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include "natives.h"   // ViceHook SDK
#include "phone_app.h"

namespace phone_app {
namespace {

constexpr uint32_t joaat(const char* t) {
    uint32_t h = 0;
    for (; *t; ++t) { h += static_cast<unsigned char>(*t); h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11;
    return h + (h << 15);
}
constexpr uint32_t kApp = joaat("vicewave_phone_app");
constexpr uint32_t kChosen = 0xE15DE0A1;                  // phone_select's item when a home tile is chosen
constexpr uint64_t kIcon = 0x1F5A153C36033D58ull;         // the station's wheel icon in the UI store: ViceWave's logo

// Looked up at run time, so ViceWave still loads on an older ViceHook.
struct Hook {
    BOOL (*appAdd)(uint32_t, uint64_t) = nullptr;
    BOOL (*appRemove)(uint32_t) = nullptr;
    uint32_t (*focused)() = nullptr;
    BOOL (*show)(int) = nullptr;
    BOOL (*screenOpen)() = nullptr;
    int (*subscribe)(HMODULE, const char*, void (*)(const char*, const char*, void*), void*) = nullptr;
    BOOL (*unsubscribe)(int) = nullptr;
    int (*layerBegin)(int) = nullptr;
    void (*layerEnd)() = nullptr;
    void (*layerFree)(int) = nullptr;
    int (*texture)(const uint32_t*, int, int) = nullptr;
    BOOL (*setPixels)(int, const uint32_t*, int, int) = nullptr;
    void (*blockKey)(int) = nullptr;
    int (*keyToText)(DWORD, char*, int) = nullptr;
    void (*releaseTexture)(int) = nullptr;
} hook;

LogFn g_log = nullptr;
bool g_started = false;
int g_event = 0;
std::unique_ptr<phone_ui::Screen> g_screen;
std::deque<phone_ui::Action> g_actions;
bool g_chosen = false, g_open = false, g_linger = false, g_noScreenLogged = false;
unsigned short g_before = 0;
unsigned g_keysBefore = 0;
int g_held = -1;                    // the direction held, for repeats
unsigned long long g_repeatAt = 0, g_modelAt = 0;

// ---- the painter ------------------------------------------------------------------------------------------------------
enum class Showing { None, Name, App };
std::thread g_painter;
std::mutex g_lock;
std::condition_variable g_wake;
Showing g_want = Showing::None;     // under g_lock, with the next two
bool g_dirty = false, g_quit = false;
std::string g_painterError;

HMODULE self() {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&self), &module);
    return module;
}

void paintLoop() {
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    // Two pictures in two layers, shown in turn: ViceHook paints the phone again when the layer changes.
    int textures[2] = {-1, -1}, layers[2] = {0, 0}, turn = 0;
    Showing shown = Showing::None;
    bool again = false;
    int names = 0;   // how often the name is still put there again
    for (;;) {
        Showing want;
        bool dirty;
        {
            std::unique_lock<std::mutex> guard(g_lock);
            // The song's time and lyrics move on their own: a few frames a second are plenty for them.
            const auto pause = again ? std::chrono::milliseconds(33) : std::chrono::milliseconds(200);
            if (shown == Showing::App) g_wake.wait_for(guard, pause, [&] { return g_quit || g_dirty || g_want != shown; });
            else if (shown == Showing::Name && names > 0) g_wake.wait_for(guard, std::chrono::milliseconds(200), [&] { return g_quit || g_want != shown; });
            else g_wake.wait(guard, [&] { return g_quit || g_want != shown; });
            if (g_quit) break;
            want = g_want;
            if (want == shown && want == Showing::Name) {
                // The same name a few times more: the app whose tile had the focus before may clear the screen after we drew.
                guard.unlock();
                --names;
                if (layers[turn]) hook.show(layers[turn]);
                continue;
            }
            dirty = g_dirty;
            g_dirty = false;
        }
        static_cast<void>(dirty);
        again = false;
        if (want == Showing::None) {
            hook.show(0);
            shown = want;
            continue;
        }
        const uint32_t* pixels = want == Showing::App ? g_screen->render(double(GetTickCount64()) / 1000) : g_screen->renderName();
        if (!pixels) {
            const std::lock_guard<std::mutex> guard(g_lock);
            if (g_painterError.empty()) g_painterError = "could not draw the phone screen: " + g_screen->error();
            hook.show(0);
            shown = want;
            continue;
        }
        turn ^= 1;
        if (textures[turn] < 0) textures[turn] = hook.texture(pixels, phone_ui::kWidth, phone_ui::kHeight);
        else hook.setPixels(textures[turn], pixels, phone_ui::kWidth, phone_ui::kHeight);
        if (!layers[turn] && textures[turn] >= 0) {
            const int layer = hook.layerBegin(0);
            if (layer > 0) {
                drawImage(textures[turn], 0, 0, 1, 1, 1);
                hook.layerEnd();
                layers[turn] = layer;
            }
        }
        if (layers[turn]) hook.show(layers[turn]);
        if (want == Showing::Name) names = 3;
        shown = want;
        again = want == Showing::App && g_screen->moving();
    }
    hook.show(0);
    for (const int layer : layers) if (layer) hook.layerFree(layer);
    if (hook.releaseTexture) for (const int texture : textures) if (texture >= 0) hook.releaseTexture(texture);
    if (com) CoUninitialize();
}
void want(Showing next, bool dirty) {
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        if (g_want == next && !dirty) return;
        g_want = next;
        g_dirty = g_dirty || dirty;
    }
    g_wake.notify_all();
}

// One phone app at a time, whoever made it: the home screen under an open one still hears the stick, so its focus can come to
// another app's tile. An open app holds this event of the game's process, and the others neither show a name nor open.
const wchar_t* frontName() {
    static wchar_t name[64];
    if (!name[0]) swprintf(name, 64, L"Local\\ViceHook.PhoneApp.Open.%lu", static_cast<unsigned long>(GetCurrentProcessId()));
    return name;
}
void holdFront(bool open) {
    static HANDLE mine = nullptr;
    if (open && !mine) mine = CreateEventW(nullptr, TRUE, TRUE, frontName());
    else if (!open && mine) CloseHandle(mine), mine = nullptr;
}
bool otherInFront() {  // only asked while ours is closed
    const HANDLE theirs = OpenEventW(SYNCHRONIZE, FALSE, frontName());
    if (theirs) CloseHandle(theirs);
    return theirs != nullptr;
}

unsigned number(const char* json, const char* key) {
    const char* at = std::strstr(json, key);
    return at ? static_cast<unsigned>(std::strtoul(at + std::strlen(key), nullptr, 10)) : 0;
}
void onSelect(const char*, const char* json, void*) {
    if (json && number(json, "\"focused\":") == kApp && number(json, "\"item\":") == kChosen) g_chosen = true;
}

}  // namespace

bool start(LogFn log) {
    if (g_started) return true;
    g_log = log;
    const HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    const auto find = [&](auto& f, const char* name) {
        f = vh ? reinterpret_cast<std::remove_reference_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(vh, name))) : nullptr;
        return f != nullptr;
    };
    bool all = find(hook.appAdd, "phoneAppAdd");
    all &= find(hook.appRemove, "phoneAppRemove");
    all &= find(hook.focused, "phoneFocusedApp");
    all &= find(hook.show, "phoneScreenShow");
    all &= find(hook.screenOpen, "phoneScreenOpen");
    all &= find(hook.subscribe, "eventSubscribe");
    all &= find(hook.unsubscribe, "eventUnsubscribe");
    all &= find(hook.layerBegin, "layerBegin");
    all &= find(hook.layerEnd, "layerEnd");
    all &= find(hook.layerFree, "layerFree");
    all &= find(hook.texture, "createTextureFromPixels");
    all &= find(hook.setPixels, "setTexturePixels");
    all &= find(hook.blockKey, "blockGameKey");
    find(hook.releaseTexture, "releaseTexture");
    find(hook.keyToText, "keyToText");
    if (!all) { log("vicewave: phone app: needs ViceHook 0.26.0 or newer"); return false; }
    if (!hook.appAdd(kApp, kIcon)) { log("vicewave: phone app: this game build's phone isn't supported"); return false; }
    hook.focused();   // starts ViceHook's watch on the phone
    g_event = hook.subscribe(self(), "phone_select", &onSelect, nullptr);
    if (!g_event) { hook.appRemove(kApp); log("vicewave: phone app: no phone events from ViceHook"); return false; }
    g_screen = std::make_unique<phone_ui::Screen>();
    g_quit = g_dirty = false;
    g_want = Showing::None;
    g_painterError.clear();
    try { g_painter = std::thread(paintLoop); }
    catch (...) {
        hook.unsubscribe(g_event);
        hook.appRemove(kApp);
        g_screen.reset();
        log("vicewave: phone app: no thread to draw on");
        return false;
    }
    g_started = true;
    log("vicewave: phone app added to the home screen");
    return true;
}

void stop() {
    if (!g_started) return;
    g_started = false;
    hook.unsubscribe(g_event);
    hook.appRemove(kApp);
    { const std::lock_guard<std::mutex> guard(g_lock); g_quit = true; }
    g_wake.notify_all();
    if (g_painter.joinable()) g_painter.join();
    g_screen.reset();
    g_actions.clear();
    g_open = g_chosen = g_linger = false;
    holdFront(false);
}

bool open() { return g_open; }
bool wantsModel(unsigned long long now) { return g_open && now >= g_modelAt; }
void setModel(phone_ui::Model model) {
    if (!g_started) return;
    g_modelAt = GetTickCount64() + 250;
    g_screen->setModel(std::move(model));
    if (g_open) want(Showing::App, true);
}
void openFolder(const std::wstring& path) {
    phone_ui::Action action;
    if (g_started && g_screen->showFolder(path, action)) g_actions.push_back(std::move(action));
}
void openLinks() { if (g_started) g_screen->openDownloads(); }
void type(const std::wstring& text) {
    if (!g_started) return;
    g_screen->type(text);
    if (g_open) want(Showing::App, true);
}
std::wstring picked() { return g_open ? g_screen->picked() : std::wstring{}; }
// What the keyboard typed since the last tick. Keys that were down already when the box was reached don't count.
void typeKeys(bool on) {
    static bool down[256]{}, before = false;
    if (!on) { before = false; return; }
    const bool ctrl = GetAsyncKeyState(VK_CONTROL) & 0x8000, alt = GetAsyncKeyState(VK_MENU) & 0x8000;
    std::wstring text;
    for (int vk = 0x20; vk <= 0xE2; ++vk) {
        if (!(vk == VK_SPACE || (vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z') || (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE) || vk >= 0xBA)) continue;
        const bool now = GetAsyncKeyState(vk) & 0x8000, pressed = now && !down[vk];
        down[vk] = now;
        if (!pressed || !before || ctrl != alt) continue;   // both: AltGr
        char out[16]{};
        if (hook.keyToText(static_cast<DWORD>(vk), out, sizeof out) <= 0) continue;
        wchar_t wide[16]{};
        if (MultiByteToWideChar(CP_UTF8, 0, out, -1, wide, 16) > 1) text += wide;
    }
    before = true;
    if (!text.empty()) type(text);
}
bool take(phone_ui::Action& action) {
    if (g_actions.empty()) return false;
    action = std::move(g_actions.front());
    g_actions.pop_front();
    g_modelAt = 0;   // show what it changed at once
    return true;
}

void tick(unsigned long long now, const Input& input) {
    using phone_ui::Key;
    if (!g_started) return;
    {
        std::string error;
        { const std::lock_guard<std::mutex> guard(g_lock); error.swap(g_painterError); }
        static bool said = false;
        if (!error.empty() && !said) { said = true; g_log(("vicewave: phone app: " + error).c_str()); }
    }
    constexpr struct { unsigned short button; int key; Key press; } kButtons[] = {
        {0x0001, VK_UP, Key::Up}, {0x0002, VK_DOWN, Key::Down}, {0x0004, VK_LEFT, Key::Left}, {0x0008, VK_RIGHT, Key::Right},
        {0x1000, VK_RETURN, Key::Ok}, {0x2000, VK_BACK, Key::Back}};
    unsigned keys = 0;
    if (input.keyboard) for (int i = 0; i < 6; ++i) if (GetAsyncKeyState(kButtons[i].key) & 0x8000) keys |= 1u << i;

    const bool up = hook.screenOpen() != FALSE;
    if (g_chosen) {
        g_chosen = false;
        if (up && (g_open || !otherInFront())) {
            if (!g_open) g_log("vicewave: phone app opened");
            g_open = true;
            g_modelAt = 0;
            g_before = input.buttons;   // the press that chose the tile is not one for the app
            g_keysBefore = keys;
            g_held = -1;
            g_screen->open();
        } else if (!up && !g_noScreenLogged) {
            g_noScreenLogged = true;
            g_log("vicewave: phone app: ViceHook can't draw on the phone's screen here");
        }
    }
    if (!up) g_open = false;
    static bool pasting = false;   // Ctrl+V, wherever you are in the app
    const bool paste = g_open && input.keyboard && (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState('V') & 0x8000);
    if (paste) hook.blockKey('V');
    if (paste && !pasting) {
        const bool words = g_screen->typing();
        phone_ui::Action action;
        action.act = words ? phone_ui::Act::PasteText : phone_ui::Act::Paste;
        g_actions.push_back(std::move(action));
        if (!words) g_screen->openDownloads();
        want(Showing::App, true);
    }
    pasting = paste;
    const bool typing = g_open && input.keyboard && hook.keyToText && g_screen->typing();
    typeKeys(typing);
    if (g_open) {
        for (int i = 0; i < 6 && g_open; ++i) {
            const auto& b = kButtons[i];
            const bool down = (input.buttons & b.button) || (keys & (1u << i));
            const bool was = (g_before & b.button) || (g_keysBefore & (1u << i));
            bool repeat = false;
            if (!down) { if (g_held == i) g_held = -1; continue; }
            if (!was) { g_held = i; g_repeatAt = now + 420; }
            else if (g_held == i && (i < 4 || (i == 5 && typing && !(input.buttons & b.button))) && now >= g_repeatAt) { repeat = true; g_repeatAt = now + 85; }
            else continue;
            phone_ui::Action action;
            if (!g_screen->key(b.press, repeat, action, (input.buttons & b.button) != 0)) g_open = false;
            if (action.act != phone_ui::Act::None) g_actions.push_back(std::move(action));
            want(Showing::App, true);
        }
        g_linger = true;
    }
    if (phone_ui::Action seek; g_screen->settle(now, seek)) {
        g_actions.push_back(std::move(seek));
        want(g_open ? Showing::App : Showing::None, g_open);
    }
    g_before = input.buttons;
    g_keysBefore = keys;
    // The phone underneath must not get these: not while the app is open, nor the press that closed it until it is let go.
    if (!g_open && g_linger && !(input.buttons & 0x3000) && !(keys & 0x30)) g_linger = false;
    if (g_open || g_linger) {
        blockGameInput(VH_BLOCK_PAD_NAV | (typing ? VH_BLOCK_KEYBOARD : 0));
        for (const auto& b : kButtons) hook.blockKey(b.key);
    }
    holdFront(g_open);
    want(g_open ? Showing::App : up && hook.focused() == kApp && !otherInFront() ? Showing::Name : Showing::None, false);
}

}  // namespace phone_app
