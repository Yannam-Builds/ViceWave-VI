#pragma once

// Included inside game_radio. The host owns decoding and the engine owns the slots.
namespace native {
constexpr uintptr_t decodeRva = 0x4F20AD0, resultsRva = 0x4EAA840, setRva = 0x4EAA940;
constexpr uintptr_t tableRva = 0x9AE8C90, blockRva = 0x9AE98A8;
constexpr uint32_t slots = 128, packetSize = 0x280, sampleSize = 0x1E00;
struct Request {
    uintptr_t packet;
    uint64_t bytes;
    uint32_t reserved;
    int32_t stream;
    uint64_t reserved2;
    uint32_t drop;
    uint8_t channels;
};
static_assert(offsetof(Request, stream) == 0x14 && offsetof(Request, channels) == 0x24);
struct Entry { uint32_t state, bytes; int32_t slot; };
static_assert(sizeof(Entry) == 12);
using Decode = void (WINAPI*)(const Request*);
using Results = void (WINAPI*)();
using SetState = void (WINAPI*)(int32_t, uint32_t);
inline Decode nextDecode;
inline Results nextResults;
inline SetState nextSet;
inline bool setterInstalled = false;
inline uintptr_t image;
inline std::atomic<bool> enabled{false};

// Only one packet can hold a stream's slot. A zero channel count means already
// claimed or cancelled. Keep its format and slot together across callbacks.
struct Pending { uint16_t limit; uint8_t channels, slot; };
static_assert(std::atomic<Pending>::is_always_lock_free);
inline std::array<std::atomic<Pending>, 256> pending{};
inline std::array<std::atomic<uint32_t>, 256> observedState{};

inline bool entryAt(uint32_t id, Entry& entry) {
    return id < pending.size() && copyFrom(&entry,
        reinterpret_cast<void*>(image + tableRva + id * sizeof entry), sizeof entry);
}

inline void forget(uint32_t id) {
    pending[id].store({});
    resetStream(&nativeKey, id);
    AcquireSRWLockExclusive(&streamsLock);
    nativeStreams[id] = {};
    ReleaseSRWLockExclusive(&streamsLock);
}

inline void WINAPI decode(const Request* address) {
    Request request{};
    Entry entry{};
    if (enabled && copyFrom(&request, address, offsetof(Request, channels) + 1) &&
        entryAt(request.stream, entry) && entry.state == 4 && uint32_t(entry.slot) < slots &&
        request.channels >= 1 && request.channels <= 2 && request.drop <= 960 &&
        request.bytes > 2 && request.bytes <= packetSize + 2 && request.packet &&
        request.packet <= UINTPTR_MAX - request.bytes) {
        const uint32_t id = request.stream;
        const auto packet = readPacket(request.packet + 2, uint32_t(request.bytes - 2));
        const auto frames = uint16_t(960 - request.drop);
        observedState[id].store(4, std::memory_order_relaxed);
        trackPacket(&nativeKey, id, packet, frames);
        pending[id].store({frames, request.channels, uint8_t(entry.slot)});
    }
    nextDecode(address);
}

inline void finish(uint32_t id, const Entry& entry) {
    const Pending p = pending[id].exchange({});
    if (!p.channels || entry.slot != p.slot || !entry.bytes ||
        entry.bytes > p.limit * p.channels * sizeof(float) || entry.bytes % (p.channels * sizeof(float))) return;
    uintptr_t block = 0;
    if (!copyFrom(&block, reinterpret_cast<void*>(image + blockRva), sizeof block) || !block ||
        block > UINTPTR_MAX - slots * (packetSize + sampleSize)) return;
    Result result{};
    result.stream = id;
    result.output = reinterpret_cast<float*>(block + slots * packetSize + p.slot * sampleSize);
    result.outputBytes = entry.bytes;
    result.frames = entry.bytes / (p.channels * sizeof(float)); // host already removed the prefix
    replacePcm(&nativeKey, result, p.channels, published.load(std::memory_order_relaxed));
}

// The decoder's virtual state test (0x4E644D2) can see the store at 0x4EAA94E.
// Finish before that store whenever ViceHook can intercept it.
inline void WINAPI setState(int32_t stream, uint32_t state) {
    const auto id = uint32_t(stream);
    if (enabled && id < pending.size()) {
        if (state <= 3) {
            forget(id);
        } else if (state == 5) {
            Entry entry{};
            if (entryAt(id, entry) && entry.state == 4) finish(id, entry);
        }
    }
    nextSet(stream, state);
}

inline void WINAPI results() {
    if (!enabled) { nextResults(); return; }
    // Also with setState in place: ViceHook takes that one off when a mod is unloaded, and nobody says so. What it
    // has done already is not done twice (pending is claimed once).
    // Observe transient resets before the host advances them back to READY.
    Entry snapshot[256];
    if (copyFrom(snapshot, reinterpret_cast<void*>(image + tableRva), sizeof snapshot)) {
        for (uint32_t id = 0; id < pending.size(); ++id) {
            const auto state = snapshot[id].state;
            if (observedState[id].load(std::memory_order_relaxed) == state) continue;
            observedState[id].store(state, std::memory_order_relaxed);
            if (state <= 3) forget(id);
        }
    }
    nextResults();
    for (uint32_t id = 0; id < pending.size(); ++id) {
        Entry entry{};
        if (pending[id].load().channels && entryAt(id, entry) && entry.state == 5) finish(id, entry);
    }
}

inline bool executable(uintptr_t address) {
    MEMORY_BASIC_INFORMATION m{};
    return VirtualQuery(reinterpret_cast<void*>(address), &m, sizeof m) && m.State == MEM_COMMIT &&
        !(m.Protect & PAGE_GUARD) && (m.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ |
            PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

struct Jump {
    uintptr_t address;
    LONG64 before{}, after{};
    bool read() {
        return !(address & 15) && copyFrom(&before, reinterpret_cast<void*>(address), sizeof before);
    }
    bool jump() const { return uint8_t(before) == 0xE9; }
    uintptr_t target() const { return address + 5 + int32_t(before >> 8); }
    bool valid() const {
        return executable(address) && executable(target()) && (target() < address || target() >= address + 5);
    }
    bool prepare(uint8_t* stub, void* handler) {
        const auto delta = intptr_t(stub) - intptr_t(address + 5);
        if (delta < INT32_MIN || delta > INT32_MAX) return false;
        after = before;
        const auto displacement = int32_t(delta);
        std::memcpy(reinterpret_cast<char*>(&after) + 1, &displacement, 4);
        // jmp [rip+0], followed by the absolute address. No register clobber.
        const uint8_t jumpBytes[]{0xff, 0x25, 0, 0, 0, 0};
        std::memcpy(stub, jumpBytes, 6);
        std::memcpy(stub + 6, &handler, 8);
        return true;
    }
    bool swap(LONG64 expected, LONG64 desired) const {
        auto slot = reinterpret_cast<LONG64*>(address);
        if (InterlockedCompareExchange64(slot, desired, expected) != expected) return false;
        FlushInstructionCache(GetCurrentProcess(), slot, 8);
        return true;
    }
};

inline uint8_t* nearPage(uintptr_t base) {
    SYSTEM_INFO sys{};
    GetSystemInfo(&sys);
    const uintptr_t mask = sys.dwAllocationGranularity - 1;
    uintptr_t at = base > 0x70000000 ? base - 0x70000000 : mask + 1;
    MEMORY_BASIC_INFORMATION m{};
    while (at < base + 0x7fff0000 && VirtualQuery(reinterpret_cast<void*>(at), &m, sizeof m)) {
        const auto end = uintptr_t(m.BaseAddress) + m.RegionSize;
        if (end <= at) break;
        if (m.State == MEM_FREE && end - at >= 4096) {
            if (auto page = VirtualAlloc(reinterpret_cast<void*>(at), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))
                return static_cast<uint8_t*>(page);
        }
        at = (end + mask) & ~mask;
    }
    return nullptr;
}

struct Writable {
    void* page{};
    DWORD old{};
    bool open(const Jump& j) {
        page = reinterpret_cast<void*>(j.address);
        return VirtualProtect(page, 8, PAGE_EXECUTE_READWRITE, &old) != FALSE;
    }
    ~Writable() {
        DWORD ignored;
        if (old) VirtualProtect(page, 8, old, &ignored);
    }
};

// Ahead of the store that shows a packet to the engine. ViceHook takes the hook off when a mod is unloaded (the way to
// the original stays), so this is asked again at every attach. Somebody else in front of it, or no ViceHook: the pass
// after results() does it alone.
inline void hookSetter(uintptr_t base, HMODULE self) {
    using Hook = int (*)(HMODULE, void*, void*, void**, const void*, int);
    const auto vh = GetModuleHandleW(L"ViceHook.dll");
    const auto hook = vh ? reinterpret_cast<Hook>(GetProcAddress(vh, "hookInstall")) : nullptr;
    constexpr uint8_t setter[]{0x48,0x63,0xc1,0x4c,0x8d,0x05,0x16,0xe0,0xc3,0x04,0x48,0x8d,0x04,0x40};
    auto target = reinterpret_cast<void*>(base + setRva);
    uint8_t actual[sizeof setter];
    if (!hook || !copyFrom(actual, target, sizeof actual) || std::memcmp(actual, setter, sizeof setter)) return;
    setterInstalled = hook(self, target, reinterpret_cast<void*>(&setState),
        reinterpret_cast<void**>(&nextSet), setter, sizeof setter) > 0;
}

inline bool install(uintptr_t base, HMODULE self, Jump& a, Jump& b) {
    Entry entries[256];
    uintptr_t block{};
    if (!a.valid() || !b.valid() || a.target() == b.address || b.target() == a.address ||
        !copyFrom(entries, reinterpret_cast<void*>(base + tableRva), sizeof entries) ||
        !copyFrom(&block, reinterpret_cast<void*>(base + blockRva), sizeof block)) {
        attachError = "invalid host decoder jumps or stream table";
        return false;
    }
    Writable first, second;
    if (!first.open(a) || !second.open(b)) { attachError = "host decoder code protection failed"; return false; }
    auto page = nearPage(base);
    DWORD old;
    if (!page || !a.prepare(page, reinterpret_cast<void*>(&decode)) ||
        !b.prepare(page + 16, reinterpret_cast<void*>(&results)) ||
        !VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &old) || !FlushInstructionCache(GetCurrentProcess(), page, 32)) {
        if (page) VirtualFree(page, 0, MEM_RELEASE);
        attachError = "host decoder jump stubs unavailable";
        return false;
    }
    image = base;
    nextDecode = reinterpret_cast<Decode>(a.target());
    nextResults = reinterpret_cast<Results>(b.target());
    if (!a.swap(a.before, a.after)) {
        VirtualFree(page, 0, MEM_RELEASE);
        attachError = "host decode jump changed";
        return false;
    }
    if (!b.swap(b.before, b.after)) {
        // A thread may already be on its way through the first stub. Keep it callable.
        attachError = a.swap(a.after, a.before) ? "host results jump changed" : "host decode rollback lost ownership";
        return false;
    }
    hookSetter(base, self);
    enabled = true;
    return true;
}
} // namespace native
