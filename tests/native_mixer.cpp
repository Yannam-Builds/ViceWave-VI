// MSVC x64. Exercise the real rel32 chain without loading an adapter or audio device.
#define NOMINMAX
#include <windows.h>
#include <process.h>
#include <cassert>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>
#include "../src/audio/spatial.h"
namespace player {
void preferGameOutput(bool) {}
size_t tryRead(short* out, size_t frames) {
    std::fill_n(out, frames * 2, short(12000));
    return frames;
}
}
namespace spatial {
void feedGame(bool, bool) {}
size_t readGame(float*, size_t) { return 0; }
}
static uint8_t* base;
void* getGameBase() { return base; }
namespace wktt { bool supported(uintptr_t address) { return address == uintptr_t(base); } }
static bool acceptHook;
static void* installed;
static void WINAPI hostSet(int32_t, uint32_t);
static int installForTest(HMODULE self, void* target, void* detour, void** original, const void* expected, int size) {
    assert(self && target == base + 0x4eaa940 && size >= 5 && !memcmp(target, expected, size));
    *original = reinterpret_cast<void*>(&hostSet);
    if (!acceptHook) return 0;
    installed = detour;
    return 1;
}

// Simulate losing the second CAS without modifying the simulated competitor's bytes.
static void* refuse;
static int exchanges;
static LONG64 exchangeForTest(LONG64* ptr, LONG64 value, LONG64 expected) {
    ++exchanges;
    return ptr == refuse ? ~expected : InterlockedCompareExchange64(ptr, value, expected);
}
#undef InterlockedCompareExchange64
#define InterlockedCompareExchange64 exchangeForTest
#define GetModuleHandleW(name) reinterpret_cast<HMODULE>(base)
#define GetProcAddress(module, name) (&installForTest)
#include "../src/radio/game_radio.h"
#undef GetProcAddress
#undef GetModuleHandleW
#undef InterlockedCompareExchange64

using namespace game_radio;
namespace n = game_radio::native;
static n::Entry* table;
static int submissions, steps, sets;
static int complete = -1;
static float* samples;
static void WINAPI hostDecode(const n::Request*) { ++submissions; }
static void WINAPI hostSet(int32_t id, uint32_t state) {
    ++sets;
    if (state == 5) assert(table[id].state == 4 && samples[0] > 0);
    table[id].state = state;
}
static void WINAPI hostResults() {
    ++steps;
    if (complete < 0) return;
    if (installed) reinterpret_cast<n::SetState>(installed)(complete, 5);
    else table[complete].state = 5;
    complete = -1;
}
static LONG64 makeJump(uint8_t* code, void* handler) {
    const uint8_t bytes[]{0xe9,27,0,0,0,0xcc,0xab,0xcd};
    const uint8_t indirect[]{0xff,0x25,0,0,0,0};
    memcpy(code, bytes, 8);
    memcpy(code + 32, indirect, 6);
    memcpy(code + 38, &handler, 8);
    LONG64 value;
    memcpy(&value, code, 8);
    return value;
}
int main(int argc, char**) {
    acceptHook = argc > 1;
    base = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x9af0000, MEM_RESERVE, PAGE_NOACCESS));
    assert(base);
    auto a = base + n::decodeRva, b = base + n::resultsRva;
    for (auto site : {a,b}) assert(VirtualAlloc(site, 64, MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    const uint8_t setter[]{0x48,0x63,0xc1,0x4c,0x8d,0x05,0x16,0xe0,0xc3,0x04,0x48,0x8d,0x04,0x40};
    memcpy(base + n::setRva, setter, sizeof setter);
    table = reinterpret_cast<n::Entry*>(base + n::tableRva);
    assert(VirtualAlloc(table, 4096, MEM_COMMIT, PAGE_READWRITE));
    std::vector<float> block(n::slots * (n::sampleSize + n::packetSize) / 4, -.75f);
    *reinterpret_cast<float**>(base + n::blockRva) = block.data();
    samples = block.data() + (n::slots * n::packetSize + 3 * n::sampleSize) / 4;
    uint8_t packet[]{11,22,1,2,3,4};
    const auto hash = fingerprint(packet + 2, 4);
    const uint64_t pair = (uint64_t(hash) << 32) | hash;
    const uint32_t count = 25000, recording = 17;
    std::vector<uint8_t> ix(12 + count * 12);
    memcpy(ix.data(), "LSIX\1", 5);
    memcpy(ix.data()+8, &count, 4);
    for (size_t i = 12; i < ix.size(); i += 12) {
        memcpy(ix.data()+i, &pair, 8);
        memcpy(ix.data()+i+8, &recording, 4);
    }
    const auto first = makeJump(a, reinterpret_cast<void*>(&hostDecode));
    auto attachNow = [&] { return attach(ix.data(), ix.size()); };
    assert(!attachNow() && attachError && !exchanges && !memcmp(a,&first,8) && !*b);
    const auto second = makeJump(b, reinterpret_cast<void*>(&hostResults));
    refuse = b;
    assert(!attachNow() && attachError && exchanges == 3 && !memcmp(a,&first,8) && !memcmp(b,&second,8));
    refuse = nullptr;
    assert(attachNow() && attachNow() && exchanges == 5 && nativeDecoder);
    for (auto site : {a,b}) {
        assert(site[0] == 0xe9 && site[5] == 0xcc && site[6] == 0xab && site[7] == 0xcd);
        n::Jump j{uintptr_t(site)};
        MEMORY_BASIC_INFORMATION m{};
        assert(j.read() && VirtualQuery(reinterpret_cast<void*>(j.target()), &m, sizeof m));
        assert(m.Protect == PAGE_EXECUTE_READ);
    }
    auto send = [&](const n::Request* r) {
        int before = submissions;
        reinterpret_cast<n::Decode>(a)(r);
        assert(submissions == before + 1);
    };
    auto step = [&](int id = -1) {
        complete = id;
        int before = steps;
        reinterpret_cast<n::Results>(b)();
        assert(steps == before + 1);
    };
    set(true,true,100,false,true);
    uint32_t id = 7;
    n::Request r{uintptr_t(packet),sizeof packet,0,7,0,0,2};
    assert(n::setterInstalled == acceptHook);
    if (acceptHook) {
        id = 0;
        setOwnedStreams(&id,1);
        r.stream = 0;
        table[0] = {4,7680,3};
        send(&r); step(0); step();
        assert(sets == 1 && replacedFrames == 960);
        reinterpret_cast<n::SetState>(installed)(0,2);
        assert(sets == 2 && !primaryConnection && !nativeStreams[0].seen);
        puts("native mixer OK (before publication)");
        return 0;
    }
    auto& e = table[id];
    e = {4,7680,3};
    send(&r); step(7);
    assert(samples[0] == -.75f && packetsSeen == 1);
    e.state = 4;
    packet[0]++;
    send(&r); step(7);
    assert(samples[1919] > 0 && replacedFrames == 960 && packetsMatched == 1);
    samples[0] = -.5f;
    step();
    assert(samples[0] == -.5f && replacedFrames == 960);
    setOwnedStreams(&id,1);
    r.stream = 8;
    table[8] = {4,7680,4};
    send(&r); step(8);
    assert(samples[1920] == -.75f && replacedFrames == 960);
    r.stream = 7;
    r.channels = 1;
    r.drop = 160;
    e = {4,3200,3};
    std::fill_n(samples,1920,-.75f);
    send(&r); step(7);
    assert(samples[799] > 0 && samples[800] == -.75f && replacedFrames == 1760);
    for (int bad : {-1,128}) {
        e = {4,3200,bad};
        send(&r); step(7);
    }
    for (unsigned bad : {0u,3199u,3204u,7684u,~0u}) {
        e = {4,bad,3};
        send(&r); step(7);
    }
    e = {4,3200,3};
    send(nullptr); send(reinterpret_cast<n::Request*>(1));
    for (int bad : {-1,256}) { r.stream = bad; send(&r); }
    r.stream = 7;
    for (int bad : {0,3}) { r.channels = uint8_t(bad); send(&r); }
    r.channels = 1;
    r.bytes = UINT64_MAX; send(&r); step(7); r.bytes = sizeof packet;
    assert(replacedFrames == 1760);
    for (unsigned state : {1u,2u,3u,0u}) {
        e.state = 4;
        setOwnedStreams(&id,1);
        send(&r); step(7);
        assert(primaryConnection == &nativeKey && nativeStreams[id].seen);
        setMuted(&id,1);
        e.state = state; step();
        assert(!isMuted(id) && ownership(id) == Ownership::Unknown && !primaryConnection && !nativeStreams[id].seen);
        e.state = 4;
        samples[0] = -.75f;
        send(&r); step(7);
        assert(samples[0] == -.75f);
    }
    printf("native mixer OK (fallback, %d decode, %d results)\n", submissions, steps);
    // A fresh image for the successful hookInstall case.
    char path[MAX_PATH];
    assert(GetModuleFileNameA(nullptr, path, MAX_PATH) < MAX_PATH);
    fflush(stdout);
    assert(_spawnl(_P_WAIT, path, "native_mixer.exe", "setter", nullptr) == 0);
}
