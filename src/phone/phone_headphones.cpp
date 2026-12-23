// Clef headphones on your character while music plays from the phone. See phone_headphones.h.
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstring>
#include "headphones_guard.h"
#include "phone_headphones.h"

namespace phone_headphones {
namespace {

// The Wardrobe's items: [men's, women's][headphones or earbuds][colour as in kColours]. Item names from Kerosene's catalog (MIT).
constexpr uint32_t kItems[2][2][6] = {
    {{0xDE6DE310, 0xD0B5479F, 0x6CE98009, 0x397E1933, 0x9BDFDDF5, 0xAC1F7E74},
     {0x4389A18C, 0x5D49550B, 0x8F1038A0, 0xE2A45FC7, 0x672D68D3, 0x946EC35D}},
    {{0xFD5152D1, 0xEB352E99, 0x58A3096F, 0xC645E4BB, 0x6AD3ADD0, 0xB45840E0},
     {0x2B6BA4B2, 0xF9FDC1D7, 0x1C9106FD, 0x70E4AFA7, 0x4FC76D69, 0x3EC3CB62}}};
using headphones_guard::kSlots;

struct Piece { uint32_t item, category; uint8_t key[12]; uint32_t hasKey; };   // ViceHook's VhWornKey
static_assert(sizeof(Piece) == 24, "VhWornKey");
using KeysFn = int (*)(Ped, Piece*, int);
using EquipFn = BOOL (*)(Ped, const uint8_t*);
using RemoveFn = BOOL (*)(Ped, uint32_t);
using FindFn = void* (*)(const char*, int*);
using KeyFn = void (*)(uint8_t*, uint32_t, uint32_t, uint32_t);

template <class F> F find(const char* name) {
    const HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    return vh ? reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(vh, name))) : nullptr;
}

// The game's own key builder for a piece of clothing; the key stays empty when the body has no version of the item.
KeyFn builder() {
    static const KeyFn found = [] {
        const auto pattern = find<FindFn>("patternFind");
        int count = 0;
        void* at = pattern ? pattern("56 57 55 53 48 83 EC 28 44 89 C0 44 89 C5 89 11 44 89 49 04 66 C7 41 09 00 03 48 89 CE C6 41 0B FF", &count) : nullptr;
        return count == 1 ? reinterpret_cast<KeyFn>(at) : nullptr;
    }();
    return found;
}
bool build(KeyFn make, uint32_t item, uint32_t body, uint8_t* key) {
    __try {
        make(key, item, body, 0);
        key[10] = 0x0F;   // every level of detail, as the game asks for it
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    uint32_t got = 0;
    std::memcpy(&got, key, 4);
    return got == item && key[11] == 0xFF;
}

}  // namespace

Result putOn(const Ped& ped, int style, int colour, uint32_t& item) {
    item = 0;
    const auto keys = find<KeysFn>("pedWornKeys");
    const auto equip = find<EquipFn>("pedWornEquip");
    if (!keys || !equip || !find<RemoveFn>("pedWornRemove") || !builder()) return Result::NotSupported;
    Piece worn[96]{};
    const int count = std::min(keys(ped, worn, 96), 96);
    if (count < 0) return Result::NotSupported;
    int body = -1;
    for (int i = 0; i < count; ++i) {
        if (std::find(std::begin(kSlots), std::end(kSlots), worn[i].category) != std::end(kSlots)) return Result::OwnOnAlready;
        if (body < 0 && worn[i].hasKey) body = worn[i].key[8] >> 4;
    }
    if (body < 0) return Result::Failed;
    const int kind = style == Earbuds ? 1 : 0;
    colour = std::clamp(colour, 0, 5);
    // Each item is made for one of the two bodies, but the builder makes a key for the other one's too: Jason's pair
    // floated above Lucia's head.
    const uint32_t mine = kItems[PED::IS_PED_MALE(ped) ? 0 : 1][kind][colour];
    alignas(16) uint8_t key[16]{};
    if (!build(builder(), mine, static_cast<uint32_t>(body), key) || !equip(ped, key)) return Result::Failed;
    item = mine;
    return Result::PutOn;
}

bool takeOff(const Ped& ped, uint32_t item) {
    const auto remove = find<RemoveFn>("pedWornRemove");
    return remove && item && remove(ped, item) != FALSE;
}

int wearing(const Ped& ped, uint32_t item) {
    const auto keys = find<KeysFn>("pedWornKeys");
    Piece worn[96]{};
    const int count = keys ? std::min(keys(ped, worn, 96), 96) : -1;
    if (count <= 0) return -1;   // a character always wears something: the look is being rebuilt
    for (int i = 0; i < count; ++i) if (worn[i].item == item) return 1;
    return 0;
}

namespace {
// Build 1.0.2.1: the function that takes the headphones off, the two that take clothing off by category, and the
// lookup of a character from its script reference.
constexpr uintptr_t kTake = 0x1cf4740, kCategory = 0x3998740, kCategories = 0x3998880, kCharacter = 0x526e340;
constexpr uint8_t kTakeBytes[]{0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x81,0xEC,0xC8,0x02,0,0,0x48,0x89,0xCF,0x48,0x85,0xD2};
constexpr uint8_t kCategoryBytes[]{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xEC,0x38,0x89,0xD5,0x48,0x89,0xCE,0x31,0xC0};
constexpr uint8_t kCategoriesBytes[]{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xEC,0x40,0xC5,0xF8,0x57,0xC0,0x4C,0x89,0xCF};
constexpr uint8_t kCharacterBytes[]{0x56,0x48,0x83,0xEC,0x20,0xE8,0x86,0x8F,0x1C,0xFB,0x48,0x85,0xC0,0x74,0x1E};
using HookFn = int (*)(HMODULE, void*, void*, void**, const void*, int);
using UnhookFn = BOOL (*)(int);
bool g_guard = false;

uint32_t characterNumber(const Ped& ped) {
    const auto at = reinterpret_cast<uintptr_t>(getGameBase()) + kCharacter;
    __try {
        if (std::memcmp(reinterpret_cast<const void*>(at), kCharacterBytes, sizeof kCharacterBytes) != 0) return 0;
        const auto object = reinterpret_cast<const uint8_t* (*)(const Ped*)>(at)(&ped);
        return object ? headphones_guard::numberOf(object) : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
}  // namespace

// The game's own removal of one piece, the one ViceHook's pedWornRemove calls before it waits.
void takeOffNow(const Ped& ped, uint32_t item) {
    constexpr uintptr_t kRemove = 0x19e50c0;
    constexpr uint8_t kBytes[]{0x56,0x57,0x55,0x53,0x48,0x83,0xEC,0x28,0x44,0x89,0xC3,0x89,0xD6,0x89,0xCD,0xE8};
    const uint32_t number = characterNumber(ped);
    if (!number || !item || wearing(ped, item) != 1) return;
    const auto at = reinterpret_cast<uintptr_t>(getGameBase()) + kRemove;
    __try {
        if (std::memcmp(reinterpret_cast<const void*>(at), kBytes, sizeof kBytes) == 0)
            reinterpret_cast<void (*)(uint32_t, uint32_t, uint32_t)>(at)(number, item, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

bool attachGuard() {
    if (g_guard) return true;
    const auto hook = find<HookFn>("hookInstall");
    const auto unhook = find<UnhookFn>("hookRemove");
    const auto base = reinterpret_cast<uint8_t*>(getGameBase());
    HMODULE self = nullptr;
    if (!hook || !unhook || !base || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&attachGuard), &self)) return false;
    namespace g = headphones_guard;
    const int one = hook(self, base + kTake, reinterpret_cast<void*>(&g::onTake), reinterpret_cast<void**>(&g::take), kTakeBytes, sizeof kTakeBytes);
    const int two = one ? hook(self, base + kCategory, reinterpret_cast<void*>(&g::onCategory), reinterpret_cast<void**>(&g::category), kCategoryBytes, sizeof kCategoryBytes) : 0;
    const int three = two ? hook(self, base + kCategories, reinterpret_cast<void*>(&g::onCategories), reinterpret_cast<void**>(&g::categories), kCategoriesBytes, sizeof kCategoriesBytes) : 0;
    g_guard = three != 0;
    if (!g_guard) { if (two) unhook(two); if (one) unhook(one); }   // all three or none
    return g_guard;
}
void guard(const Ped& ped, bool on) {
    headphones_guard::owner.store(on && g_guard ? characterNumber(ped) : 0, std::memory_order_release);
}

}  // namespace phone_headphones
