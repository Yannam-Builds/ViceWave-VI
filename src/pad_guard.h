#pragma once
// Keeps the d-pad, A and B (and LB and RB when asked) from the game while ViceWave uses them, for every controller. ViceHook only does that for pads the
// runner reads through XInput or SDL 3; a PlayStation pad it reads from HID got through, so the phone behind the app moved too.
// Every runner hands the game its pads through GameInput, so the filter sits there: IGameInputReading::GetGamepadState leaves the
// buttons out until a time keep() renews. The Kerosene edition doesn't need it: Kerosene's input_capture does the same.
//
// After Kerosene's src/pads.cpp (MIT, third_party/LICENSE-kerosene.txt). The filter is a stub in memory of its own that is never
// freed and calls nothing of ours, so the game can go on calling it once ViceWave is gone. Script thread only.
#include "natives.h"
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace pad_guard {
namespace detail {
struct Data {
    void* orig;                    // +0  the reading's own GetGamepadState
    volatile unsigned long long until;   // +8  the buttons are left out before this
    void* now;                     // +16 GetTickCount64
    uint32_t left;                 // +24 the buttons that get through
    uint32_t magic;                // +28
};
constexpr uint32_t kMagic = 0x56415756;                                 // "VWAV"
constexpr uint32_t kNav = 0x4 | 0x8 | 0x40 | 0x80 | 0x100 | 0x200;      // GameInput's A, B and d-pad
constexpr uint32_t kShoulders = 0x400 | 0x800;                         // its LB and RB
constexpr uint32_t kGamepad = 0x40000;
constexpr int kRelease = 2, kCurrentReading = 4, kGamepadState = 22;    // places in the two interfaces' tables (GameInput v0)

// ok = orig(self, out); if (ok && out && now() < until) out->buttons &= left; return ok;
constexpr unsigned char kStub[] = {
    0x56, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xD6, 0x49, 0xBA, 0, 0, 0, 0, 0, 0, 0, 0,   // rsi = out, r10 = data
    0x41, 0xFF, 0x12, 0x89, 0xC3, 0x84, 0xDB, 0x74, 0x2A, 0x48, 0x85, 0xF6, 0x74, 0x25,         // call orig; no reading: done
    0x49, 0xBA, 0, 0, 0, 0, 0, 0, 0, 0, 0x41, 0xFF, 0x52, 0x10,                                 // call now
    0x49, 0xBA, 0, 0, 0, 0, 0, 0, 0, 0, 0x49, 0x3B, 0x42, 0x08, 0x73, 0x07,                     // past until: done
    0x45, 0x8B, 0x5A, 0x18, 0x44, 0x21, 0x1E,                                                   // buttons &= left
    0x89, 0xD8, 0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5E, 0xC3};
constexpr size_t kDataAt[] = {11, 35, 49};

inline Data* data = nullptr;
inline void* input = nullptr;
inline bool done = false;
inline unsigned long long nextTry = 0;

inline bool readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION m{};
    if (!p || !VirtualQuery(p, &m, sizeof m) || m.State != MEM_COMMIT || (m.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    return static_cast<const BYTE*>(p) + n <= static_cast<const BYTE*>(m.BaseAddress) + m.RegionSize;
}
// The data of a stub an earlier copy of ViceWave left there (a hot reload), else null.
inline Data* ours(const void* code) {
    if (!readable(code, sizeof kStub)) return nullptr;
    unsigned char bytes[sizeof kStub];
    memcpy(bytes, code, sizeof bytes);
    Data* d = nullptr;
    memcpy(&d, bytes + kDataAt[0], sizeof d);
    for (const size_t at : kDataAt) memset(bytes + at, 0, sizeof d);
    return !memcmp(bytes, kStub, sizeof bytes) && readable(d, sizeof *d) && d->magic == kMagic ? d : nullptr;
}
inline bool put(void** slot) {
    if (!readable(slot, sizeof *slot)) return false;
    if (Data* before = ours(*slot)) { data = before; return true; }
    auto* d = static_cast<Data*>(VirtualAlloc(nullptr, sizeof(Data), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    auto* code = static_cast<BYTE*>(VirtualAlloc(nullptr, sizeof kStub, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    void* now = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetTickCount64"));
    DWORD old = 0;
    bool ok = d && code && now;
    if (ok) {
        *d = {*slot, 0, now, ~kNav, kMagic};
        memcpy(code, kStub, sizeof kStub);
        for (const size_t at : kDataAt) memcpy(code + at, &d, sizeof d);
        ok = VirtualProtect(code, sizeof kStub, PAGE_EXECUTE_READ, &old) && VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old);
    }
    if (!ok) {
        if (d) VirtualFree(d, 0, MEM_RELEASE);
        if (code) VirtualFree(code, 0, MEM_RELEASE);
        return false;
    }
    FlushInstructionCache(GetCurrentProcess(), code, sizeof kStub);
    InterlockedExchangePointer(slot, code);
    VirtualProtect(slot, sizeof *slot, old, &old);
    data = d;
    return true;
}

using Create = HRESULT(WINAPI*)(void**);
// The runner's GameInputCreate, as it gave it to the game. Runners can empty the game's import directory once they have used it,
// but the entry stays in the image: it is found by the DLL's name then.
inline Create findCreate(BYTE* base) {
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;
    const DWORD size = nt->OptionalHeader.SizeOfImage;
    const auto* section = IMAGE_FIRST_SECTION(nt);
    static const char kName[] = "gameinput.dll";
    for (WORD s = 0; s < nt->FileHeader.NumberOfSections; ++s) {
        const DWORD kind = section[s].Characteristics, from = section[s].VirtualAddress;
        if ((kind & IMAGE_SCN_MEM_EXECUTE) || !(kind & IMAGE_SCN_MEM_READ) || from >= size) continue;
        const BYTE* start = base + from;
        const size_t length = (std::min)(static_cast<size_t>(section[s].Misc.VirtualSize), static_cast<size_t>(size - from));
        if (!readable(start, length)) continue;
        for (size_t i = 0; i + sizeof kName <= length; ++i) {
            if ((start[i] | 0x20) != 'g' || _strnicmp(reinterpret_cast<const char*>(start + i), kName, sizeof kName)) continue;
            const DWORD name = static_cast<DWORD>(from + i);
            for (size_t j = 12; j + 8 <= length; j += 4) {       // an import entry: its name at 12, its functions at 16
                DWORD entry[5];
                memcpy(entry, start + j - 12, sizeof entry);
                if (entry[3] != name || !entry[4] || entry[4] >= size - 8 || !readable(base + entry[4], 8)) continue;
                uintptr_t function;                              // GameInputCreate is all that DLL has
                memcpy(&function, base + entry[4], sizeof function);
                const auto image = reinterpret_cast<uintptr_t>(base);
                if (function > 0xFFFF && !(function >> 47) && (function < image || function >= image + size) &&
                    readable(reinterpret_cast<void*>(function), 1))
                    return reinterpret_cast<Create>(function);
            }
        }
    }
    return nullptr;
}
enum class Found { Yes, NotYet, Never };
inline Found hook(BYTE* base) {
    if (!input) {
        const Create create = findCreate(base);
        if (!create || FAILED(create(&input)) || !input) return Found::Never;
    }
    void** table = *static_cast<void***>(input);
    void* reading = nullptr;
    using Current = HRESULT(WINAPI*)(void*, uint32_t, void*, void**);
    if (FAILED(reinterpret_cast<Current>(table[kCurrentReading])(input, kGamepad, nullptr, &reading)) || !reading) return Found::NotYet;
    void** methods = *static_cast<void***>(reading);
    const bool ok = put(&methods[kGamepadState]);
    reinterpret_cast<ULONG(WINAPI*)(void*)>(methods[kRelease])(reading);
    return ok ? Found::Yes : Found::Never;
}
inline Found guarded(BYTE* base) {
    __try { return hook(base); } __except (EXCEPTION_EXECUTE_HANDLER) { return Found::Never; }
}
}  // namespace detail

// Every frame, with whether a pad is there: the game has a reading to filter only then.
inline void tick(unsigned long long now, bool pad, void (*log)(const char*)) {
    using namespace detail;
    if (done || !pad || now < nextTry) return;
    nextTry = now + 3000;
    auto* base = static_cast<BYTE*>(static_cast<void*>(getGameBase()));
    if (!base) return;
    const Found found = guarded(base);
    if (found == Found::NotYet) return;
    done = true;
    log(found == Found::Yes ? "vicewave: pads: the buttons ViceWave uses are kept from the game, for every kind of controller"
                            : "vicewave: pads: the game's pad input wasn't found; a PlayStation controller's buttons can reach the game too");
}
// Every frame the d-pad, A and B are ViceWave's. They are the game's again a quarter of a second after the last call.
inline void keep(bool shoulders = false) {
    if (!detail::data) return;
    detail::data->left = ~(detail::kNav | (shoulders ? detail::kShoulders : 0));
    detail::data->until = GetTickCount64() + 250;
}
inline void stop() {
    if (detail::data) detail::data->until = 0;
}
}  // namespace pad_guard
