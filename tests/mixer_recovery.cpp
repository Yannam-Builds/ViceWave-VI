// Run the actual command and PCM callbacks on synthetic buffers. No game or audio device.
#define NOMINMAX
#include <windows.h>
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <algorithm>
#include <iterator>
namespace player {
void preferGameOutput(bool) {}
size_t tryRead(short* out, size_t frames) {
    std::fill_n(out, 2 * frames, short(8000));
    return frames;
}
}
namespace spatial {
void feedGame(bool, bool) {}
size_t readGame(float* out, size_t frames) {
    std::fill_n(out, 2 * frames, .25f);
    return frames;
}
}
namespace wktt { bool supported(uintptr_t) { return false; } }
void* getGameBase() { return nullptr; }
#include "../src/radio/game_radio.h"

using namespace game_radio;
static int connection;
static void send(uint32_t kind, uint32_t id, const uint32_t* bytes = nullptr) {
    uint8_t cmd[64]{};
    uint32_t frames = 480, length = 4, total = 0;
    memcpy(cmd, &kind, 4);
    memcpy(cmd+4, &id, 4);
    memcpy(cmd+cmdFrames, &frames, 4);
    memcpy(cmd+cmdInLen, &length, 4);
    memcpy(cmd+cmdIn, &bytes, sizeof bytes);
    queued(&connection, cmd, &total);
}
static void identify(uint32_t id) {
    uint32_t a = 123, b = 456;
    const auto crcA = fingerprint(reinterpret_cast<uint8_t*>(&a), 4);
    const auto crcB = fingerprint(reinterpret_cast<uint8_t*>(&b), 4);
    game_radio::index = {{(uint64_t(crcA)<<32) | crcB, 42}};
    showRecordings = {42};
    send(kActivate, id);
    send(kProcess, id, &a);
    send(kProcess, id, &b);
}
static float block(uint32_t id) {
    float pcm[960];
    std::fill_n(pcm, 960, -0.75f);
    Result r{};
    r.stream = id; r.kind = kProcess; r.frames = 480;
    r.outputBytes = sizeof pcm; r.output = pcm;
    decoded(&connection, &r);
    return pcm[959];
}
int main() {
    originalEnqueue = [](void*,const uint8_t*,uint32_t*) -> HRESULT {return S_OK;};
    originalDequeue = [](void*,Result*) -> HRESULT {return S_OK;};
    set(true, true, 100, false, true);
    const auto accept = originalEnqueue;
    const Enqueue refuse = [](void*,const uint8_t*,uint32_t*) -> HRESULT {return E_FAIL;};
    int failures = 0;
    for (auto kind : {kActivate, kDeactivate}) {
        uint32_t id = 80 + kind;
        identify(id);
        setOwnedStreams(&id, 1);
        assert(block(id) > 0);
        setMuted(&id, 1);
        originalEnqueue = refuse;
        send(kind, id);
        originalEnqueue = accept;
        if (!isMuted(id) || ownership(id) != Ownership::Ours || primaryStream != id ||
            !streams[keyOf(&connection, id)].carrier) {
            puts(kind == kActivate ? "FAIL refused ACTIVATE" : "FAIL refused DEACTIVATE");
            ++failures;
        }
        send(kDeactivate, id);
    }
    uint32_t a = 123, b = 456;
    send(kActivate, 90);
    send(kProcess, 90, &a);
    const auto key = keyOf(&connection, 90);
    const auto previous = streams.at(key).previous;
    const auto seen = packetsSeen.load(), matched = packetsMatched.load();
    const auto carriers = carrierStreams.load();
    originalEnqueue = refuse;
    send(kProcess, 90, &b);
    send(kProcess, 91, &a);
    originalEnqueue = accept;
    const auto state = streams.at(key);
    if (!state.seen || state.previous != previous || state.matches || state.carrier ||
        streams.count(keyOf(&connection, 91)) || packetsSeen != seen ||
        packetsMatched != matched || carrierStreams != carriers) {
        puts("FAIL refused PROCESS");
        ++failures;
    }
    if (failures) return 1;
    send(kProcess, 90, &b);
    assert(streams.at(key).carrier && packetsMatched == matched + 1);
    send(kDeactivate, 90);
    identify(16);
    assert(block(16)>0 && !lastMatchOwned);
    send(kDeactivate, 16);
    uint32_t own = 30;
    send(kActivate, own);
    setOwnedStreams(&own, 1);
    identify(99);
    assert(block(99)==-.75f);
    assert(block(own)>0 && lastMatchOwned);
    send(kDeactivate, own);
    setOwnedStreams(nullptr, 0);
    identify(31);
    if (block(31)<=0) { puts("FAIL: no index recovery after owned stream 30"); return 1; }
    assert(!lastMatchOwned && active());
    assert(block(99)==-.75f); // simultaneous stock radio
    send(kDeactivate, 31);
    assert(!active());
    set(true, false, 0, false, true); // 1.5s hold: inspect but do not consume player data
    identify(32);
    const auto before = musicFrames.load();
    assert(block(32)==0 && active() && musicFrames.load()==before);
    set(true, true, 100, true, true);
    assert(block(32)>0 && musicFrames.load()==before+480);
    set(true, false, 0);
    assert(block(32)==-.75f); // switched away: no takeover
    onVehicleChanged();
    assert(!active());
    set(true, true, 100, false, true);
    assert(block(71)==-.75f); // unrelated stream
    send(kActivate, 71);
    setOwnedStreams(nullptr, 0);
    assert(block(71)==-.75f);
    setOwnedStreams(&own, 1);
    assert(block(own)>0 && active());
    send(kDeactivate, own);
    send(kActivate, own);
    assert(block(own)==-.75f && !active()); // ID reuse
    setOwnedStreams(&own, 1);
    assert(block(own)>0);
    setOwnedStreams(nullptr, 0);
    assert(block(32)>0 && !lastMatchOwned);
    set(false, false, 0);
    assert(!active() && block(32)==-.75f);
    puts("mixer recovery OK");
}
