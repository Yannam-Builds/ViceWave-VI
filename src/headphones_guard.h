#pragma once
// Persistent Headphones: the game's own calls that take headphones off your character, passed over while the guard is up.
// Only the clothing logic is here, so the tests can run it without the game. Any thread: the game calls these from several.
#include <atomic>
#include <cstdint>
#include <cstring>

namespace headphones_guard {

inline constexpr uint32_t kSlots[] = {0xBCC9A791, 0xC721C2AB, 0x29972BF5};   // headphones, altheadphones, proxyheadphones
inline bool slot(uint32_t category) {
    for (const uint32_t s : kSlots) if (s == category) return true;
    return false;
}

struct List { const uint32_t* data; uint32_t count, capacity; };   // the game's span of categories
static_assert(sizeof(List) == 16, "the game copies it as 16 bytes");

using TakeFn = void (*)(uint8_t* ped, void* vehicle);                                                   // the headphones, by name
using CategoryFn = void (*)(uint8_t* look, uint32_t category, uint8_t flags, uint32_t tell, void* out);  // one category
using CategoriesFn = void (*)(uint8_t* look, const List* list, uint32_t flags, void* out);               // several at once

inline TakeFn take = nullptr;
inline CategoryFn category = nullptr;
inline CategoriesFn categories = nullptr;

inline std::atomic<uint32_t> owner{0};    // the game's number for your character; 0 with the guard down
inline std::atomic<uint32_t> kept[3]{};   // how often each of the three was passed over

inline uint32_t numberOf(const uint8_t* ped) { uint32_t n = 0; std::memcpy(&n, ped + 0x9c, 4); return n; }
inline bool guarded(const uint8_t* ped) {
    const uint32_t mine = owner.load(std::memory_order_acquire);
    return mine && ped && numberOf(ped) == mine;
}
inline const uint8_t* pedOf(const uint8_t* look) {
    uintptr_t at = 0;
    std::memcpy(&at, look + 8, 8);
    return reinterpret_cast<const uint8_t*>(at & ~uintptr_t{15});
}

inline void onTake(uint8_t* ped, void* vehicle) {
    if (guarded(ped)) { ++kept[0]; return; }
    take(ped, vehicle);
}
inline void onCategory(uint8_t* look, uint32_t which, uint8_t flags, uint32_t tell, void* out) {
    if (slot(which) && guarded(pedOf(look))) { ++kept[1]; return; }   // as if none were worn
    category(look, which, flags, tell, out);
}
// The rest of the list still comes off.
inline void onCategories(uint8_t* look, const List* list, uint32_t flags, void* out) {
    uint32_t rest[64], n = 0;
    bool found = false;
    if (list->count <= 64 && owner.load(std::memory_order_relaxed))
        for (uint32_t i = 0; i < list->count; ++i) {
            if (slot(list->data[i])) found = true;
            else rest[n++] = list->data[i];
        }
    if (!found || !guarded(pedOf(look))) { categories(look, list, flags, out); return; }
    ++kept[2];
    if (!n) return;
    const List less{rest, n, n};
    categories(look, &less, flags, out);
}

}  // namespace headphones_guard
