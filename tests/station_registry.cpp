// MSVC x64, cl /EHsc /std:c++17 station_registry.cpp. Uses an in-process mock wheel only.
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cassert>
#include <cstdint>
int getGameVersion() { return 0; }
void* getGameBase() { return nullptr; }
bool nativeExists(std::uint64_t) { return false; }
namespace AUDIO {
int GET_NUM_UNLOCKED_RADIO_STATIONS() { return 0; }
int GET_RADIO_STATION_NAME(int) { return 0; }
}
#include "../src/radio/wktt_station.h"

int main() {
    using namespace wktt;
    std::array<std::uint8_t, totalOffset + 4> registry{};
    const auto manager = reinterpret_cast<std::uintptr_t>(registry.data());
    auto owner = manager;
    auto base = reinterpret_cast<std::uintptr_t>(&owner) - managerGlobal;
    auto count = [&](std::uint32_t n) { std::memcpy(registry.data()+totalOffset, &n, sizeof n); };
    const std::uintptr_t station = 0x12345678;
    auto put = [&](int slot) { std::memcpy(registry.data()+tableOffset+slot*sizeof station, &station, sizeof station); };
    std::uint32_t total = 42;
    count(3);
    put(2);
    assert(slotMatches(base, manager, 2, station, total) && total == 3);
    assert(!slotMatches(base, manager, -1, station, total));
    assert(!slotMatches(base, manager, 2, station+1, total) && total == 3);
    count(2); // last slot removed, pointer remains outside the live list
    assert(!slotMatches(base, manager, 2, station, total) && total == 2);
    put(0);
    assert(slotMatches(base, manager, 0, station, total));
    owner = manager + 8;
    assert(!slotMatches(base, manager, 0, station, total) && !total);
    owner = 0;
    assert(!slotMatches(base, manager, 0, station, total) && !total);
    owner = manager;
    count(maxStations + 1);
    assert(!slotMatches(base, manager, 0, station, total) && !total);
    puts("station registry OK");
}
