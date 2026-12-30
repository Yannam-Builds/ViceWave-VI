#pragma once

// Game-build-specific radio registry integration. The WKTT identity and the
// empty station type were verified against ViceWave's VODKA run.
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace wktt {

inline bool nativeStreamIds = false;  // Native table indices include zero.

constexpr std::uint32_t key = 0x8aa15692;
constexpr std::uint32_t vault = 0x914c61b6;
constexpr std::uint32_t maxStations = 256;
constexpr std::uintptr_t managerGlobal = 0xab5cdf8;
constexpr std::uintptr_t gameLock = 0xaad44e0;
constexpr std::uintptr_t lockEnter = 0x4b40, lockLeave = 0x4d9dab0;
constexpr std::uintptr_t allocate = 0x4f97130, construct = 0x1984410, initialize = 0x242ecb0;
constexpr std::size_t tableOffset = 0x40, totalOffset = 0x840, unlockedOffset = 0x964;
constexpr std::size_t metadataOffset = 0x360;
constexpr std::uint64_t nameNative = 0xFB9357464D7135EAull;
// Global audPcmSource pool (0x4da9610 / 0x4da9630) and vtables for deterministic WKTT stream ownership.
constexpr std::uintptr_t pcmPoolLookup = 0x4da9610, pcmPoolActive = 0x4da9630;
constexpr std::uintptr_t pcmPoolBaseRva = 0x9af29f8, pcmPoolCapRva = 0x9af2a00, pcmPoolStrideRva = 0x9af2a04;
constexpr std::uintptr_t pcmPoolBitsRva = 0x9aeb630;
constexpr std::uintptr_t wavePlayerVtable = 0x65f4e20, opusDecoderVtable = 0x65f4730;
constexpr std::size_t wavePlayerDecoderOffset = 0x60, opusDecoderStreamOffset = 0x5b58;

template<class T>
bool read(std::uintptr_t address, T& result) {
    SIZE_T size = 0;
    return address && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address),
        &result, sizeof(result), &size) && size == sizeof(result);
}

template<std::size_t N>
bool matches(std::uintptr_t address, const std::uint8_t (&signature)[N]) {
    std::uint8_t bytes[N];
    return read(address, bytes) && std::memcmp(bytes, signature, N) == 0;
}

inline bool isDetour(std::uintptr_t address) {
    std::uint8_t b[6]{};
    if (!read(address, b)) return false;
    // Standard x64 inline detours placed by runners/loaders (e.g. LARP_LOCK_SHARD / SysDependency futex):
    // E9 rel32, EB rel8, FF 25 [rip+disp32], 48/49 B8..BF imm64 (mov reg64, imm64; jmp reg), 68 imm32 (push; ret).
    return b[0] == 0xe9 || b[0] == 0xeb || (b[0] == 0xff && b[1] == 0x25) ||
        ((b[0] == 0x48 || b[0] == 0x49) && b[1] >= 0xb8 && b[1] <= 0xbf) || b[0] == 0x68;
}

template<std::size_t N, std::size_t M>
bool matchesOrHooked(std::uintptr_t address, const std::uint8_t (&prologue)[N],
                     std::size_t bodyOffset, const std::uint8_t (&body)[M]) {
    return matches(address, prologue) || (isDetour(address) && matches(address + bodyOffset, body));
}

inline std::uint32_t supportedMask(std::uintptr_t base) {
    constexpr std::uint8_t allocBytes[]{0xba,0x10,0,0,0,0xe9,0x36,0x50,0xe0,0xff};
    constexpr std::uint8_t allocBody[]{0x48,0x83,0xec,0x28,0xe8,0x57,0,0,0,0x34,0x01,0x48,0x83,0xc4,0x28,0xc3};
    constexpr std::uint8_t ctorBytes[]{0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xec,0x38,0xc5,0xf8,0x29,0x74,0x24,0x20,0x48,0x89,0xd7,0x48,0x89,0xce,0xe8};
    constexpr std::uint8_t ctorBody[]{0x00,0xe8,0xea,0x43,0xab,0xfe,0x48,0x8d,0x8e,0x88,0x01,0,0,0xe8,0xde,0x09};
    constexpr std::uint8_t initBytes[]{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x80,0,0,0};
    constexpr std::uint8_t initBody[]{0x64,0x02,0x75,0x08,0x48,0x89,0xce,0x48,0x89,0xf2,0x89,0xc1,0x48,0xc1,0xe8,0x20};
    constexpr std::uint8_t lockBytes[]{0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x28,0x8b,0x69,0x1c,0x48};
    constexpr std::uint8_t lockBody[]{0x00,0x8b,0xb8,0x54,0x14,0,0,0x83,0xff,0xff,0x0f,0x84,0x83,0,0,0};
    constexpr std::uint8_t unlockBytes[]{0x48,0x8b,0x01,0xff,0x49,0x10,0x75,0x2a,0x49,0xb8,0,0,0,0,0xff,0xff};
    constexpr std::uint8_t unlockBody[]{0x4d,0x09,0xc1,0xf0,0x4c,0x0f,0xb1,0x09,0x48,0x39,0xc2,0x75,0xec,0xf7,0xc2,0xfe};
    constexpr std::uint8_t countBytes[]{0x48,0x8b,0x05,0x61,0x4a,0xf5,0x05,0x8b,0x80,0x64,0x09,0,0,0xc3};
    constexpr std::uint8_t lookupBytes[]{0x39,0x91,0x40,0x08,0,0,0x76,0x08,0x89,0xd0,0x48,0x8b,0x44,0xc1,0x40,0xc3,0x31,0xc0,0xc3};
    constexpr std::uint8_t appendBytes[]{0x48,0x63,0x87,0x40,0x08,0,0,0x8d,0x48,0x01,0x89,0x8f,0x40,0x08,0,0,0x4c,0x89,0x64,0xc7,0x40};
    std::uint32_t mask = 0;
    if (!base) return 0x001u;
    if (getGameVersion() != 1794606036) mask |= 0x002u;
    if (!nativeExists(nameNative)) mask |= 0x004u;
    if (!matchesOrHooked(base + allocate, allocBytes, 0x20, allocBody)) mask |= 0x008u;
    if (!matchesOrHooked(base + construct, ctorBytes, 0x20, ctorBody)) mask |= 0x010u;
    if (!matchesOrHooked(base + initialize, initBytes, 0x20, initBody)) mask |= 0x020u;
    if (!matchesOrHooked(base + lockEnter, lockBytes, 0x20, lockBody)) mask |= 0x040u;
    if (!matchesOrHooked(base + lockLeave, unlockBytes, 0x18, unlockBody)) mask |= 0x080u;
    if (!matches(base + 0x4c08390, countBytes)) mask |= 0x100u;
    if (!matches(base + 0x5335960, lookupBytes)) mask |= 0x200u;
    if (!matches(base + 0x19843c9, appendBytes)) mask |= 0x400u;
    return mask;
}

// The game's own lock and unlock (0x40, 0x80) may be somebody else's by now: a launcher or a mod can put its own version
// in their place, in ways isDetour doesn't know. With the build and all the rest as expected they are still the functions
// the game itself calls here, so they are fine to call.
constexpr std::uint32_t replaceable = 0x040u | 0x080u;
inline bool supported(std::uintptr_t base) {
    return (supportedMask(base) & ~replaceable) == 0;
}
// What was found in their place, for the log: "" when both are the game's.
inline std::string replacedLocks(std::uintptr_t base) {
    const std::uint32_t mask = supportedMask(base) & replaceable;
    std::string out;
    struct Part { std::uint32_t bit; std::uintptr_t rva; const char* name; };
    for (const Part& part : {Part{0x040u, lockEnter, "lock"}, Part{0x080u, lockLeave, "unlock"}}) {
        std::uint8_t bytes[24]{};
        if (!(mask & part.bit) || !read(base + part.rva, bytes)) continue;
        out += out.empty() ? "" : "; ";
        out += part.name;
        for (const auto b : bytes) { char hex[8]; snprintf(hex, sizeof hex, " %02X", b); out += hex; }
    }
    return out;
}

inline bool ownershipSupported(std::uintptr_t base) {
    constexpr std::uint8_t lookupBytes[]{0x89,0xc8,0x0f,0xaf,0x05,0xeb,0x93,0xd4,0x04,0x48,0x03,0x05,0xd8,0x93,0xd4,0x04,0xc3};
    constexpr std::uint8_t activeBytes[]{0x0f,0xbf,0xc1,0x39,0x05,0xc7,0x93,0xd4,0x04,0x76,0x16,0x89,0xc1,0x48,0x8d,0x15,0xec,0x1f,0xd4,0x04};
    return base && matches(base + pcmPoolLookup, lookupBytes) && matches(base + pcmPoolActive, activeBytes);
}

struct Lock {
    using Routine = void (*)(void*);
    std::uintptr_t base;
    explicit Lock(std::uintptr_t image) : base(image) {
        reinterpret_cast<Routine>(base + lockEnter)(reinterpret_cast<void*>(base + gameLock));
    }
    ~Lock() { reinterpret_cast<Routine>(base + lockLeave)(reinterpret_cast<void*>(base + gameLock)); }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
};

// A removed slot can still contain its previous pointer past the new end of the wheel.
// Never enter a cached station's lock after its manager or slot has disappeared.
inline bool slotMatches(std::uintptr_t base, std::uintptr_t manager, int slot,
                        std::uintptr_t expected, std::uint32_t& total) {
    total = 0;
    std::uintptr_t current = 0, there = 0;
    std::uint32_t count = 0;
    if (!manager || !expected || !read(base + managerGlobal, current) || current != manager ||
        !read(manager + totalOffset, count) || count > maxStations) return false;
    total = count;
    return slot >= 0 && static_cast<std::uint32_t>(slot) < count &&
        read(manager + tableOffset + static_cast<std::size_t>(slot) * sizeof(std::uintptr_t), there) && there == expected;
}

class Station {
public:
    enum class Result { Waiting, Ready, Unsupported };

    // The station whose place is taken: WKTT, or an empty one of ViceWave's own that ViceHook added to the wheel.
    void use(std::uint32_t station) { ours = station; }
    std::uint32_t id() const { return ours; }
    bool isExtra() const { return ours != key; }

    // Another mod adding a station makes the game sort them again, so ours can move. False: it isn't there any more.
    bool follow() {
        if (!published) return true;
        std::uintptr_t there = 0;
        std::uint32_t total = 0;
        published = false;
        if (slotMatches(base, manager, wkttSlot, replacement, total)) return published = true;
        for (std::uint32_t i = 0; i < total; ++i)
            if (read(manager + tableOffset + i * sizeof(std::uintptr_t), there) && there == replacement) {
                wkttSlot = static_cast<int>(i);
                return published = true;
            }
        return false;
    }

    void forgetOldManager() {
        std::uintptr_t current = 0;
        if (manager && (!read(base + managerGlobal, current) || current != manager)) {
            const auto stationKey = ours;
            *this = {};
            ours = stationKey;
        }
    }

    // whileTuned: also take over while the player's radio is on WKTT; the caller then moves that radio across.
    Result prepare(int selected, bool useCarrier = false, bool whileTuned = false) {
        if (failed) return Result::Unsupported;
        if (published) return Result::Ready;
        if (!base) {
            base = reinterpret_cast<std::uintptr_t>(getGameBase());
            seenMask = supportedMask(base);
            if (seenMask & ~replaceable) return reject("unsupported-build");
        }
        // Saves and VISE radio mods can shift WKTT's wheel index. Find it dynamically across unlocked stations.
        const int unlockedNow = AUDIO::GET_NUM_UNLOCKED_RADIO_STATIONS();
        seenUnlocked = unlockedNow;
        if (unlockedNow <= 0 || unlockedNow > static_cast<int>(maxStations)) return Result::Waiting;
        int foundSlot = -1;
        for (int i = 0; i < unlockedNow; ++i) {
            if (static_cast<std::uint32_t>(AUDIO::GET_RADIO_STATION_NAME(i)) == ours) {
                foundSlot = i;
                break;
            }
        }
        seenSlot = foundSlot;
        if (foundSlot < 0) return Result::Waiting;
        if (!original) {   // the game's own WKTT, so its sound can be kept quiet until the takeover
            stock = stockManager = 0;
            std::uintptr_t owner = 0, own = 0;
            if (read(base + managerGlobal, owner) && owner &&
                read(owner + tableOffset + static_cast<std::size_t>(foundSlot) * sizeof(std::uintptr_t), own)) {
                stock = own;
                stockManager = owner;
            }
        }
        if (selected == foundSlot && !whileTuned) return Result::Waiting;

        Lock guard(base);
        std::uintptr_t current = 0;
        std::uint32_t total = 0, unlocked = 0;
        if (!read(base + managerGlobal, current) || !current ||
            !read(current + totalOffset, total) || !read(current + unlockedOffset, unlocked) ||
            total <= static_cast<std::uint32_t>(foundSlot) || total > maxStations ||
            unlocked != static_cast<std::uint32_t>(unlockedNow)) {
            seenTotal = total;
            return Result::Waiting;
        }
        seenTotal = total;
        std::array<std::uintptr_t, maxStations> stations{};
        const std::size_t tableBytes = static_cast<std::size_t>(total) * sizeof(std::uintptr_t);
        SIZE_T got = 0;
        if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(current + tableOffset),
                stations.data(), tableBytes, &got) || got != tableBytes)
            return reject("table-read");
        if (replacement && isExtra()) {
            if (current == manager && stations[foundSlot] == original) wkttSlot = foundSlot;   // it moved
            else replacement = 0;                                                              // ViceHook made it anew
        }
        if (replacement && (current != manager || wkttSlot != foundSlot || stations[foundSlot] != original))
            return reject("replacement-mismatch");
        if (!replacement && !build(current, stations, total, static_cast<std::uint32_t>(foundSlot), useCarrier, unlocked))
            return reject(rejectReason ? rejectReason : "build-failed");
        tableEntry(manager, static_cast<std::uint32_t>(wkttSlot)) = replacement;
        published = true;
        return Result::Ready;
    }

    int activeSlot() const { return wkttSlot; }
    std::uintptr_t station() const { return published ? replacement : 0; }   // the game's object for it
    bool hasCarrier() const { return published && carrier; }
    bool hasOwnedTrackList() const { return published && carrier && ownedTrackList; }
    bool canTrackStreams() const { return published && carrier && streamLookupReady; }
    int seenUnlocked = -1;          // what the game reported on the last try, for the log
    int seenSlot = -1;
    std::uint32_t seenTotal = 0;
    std::uint32_t seenMask = 0;
    const char* rejectReason = nullptr;
    // What the carrier search saw: the Vault station's index (-1: none), its track-list count, and whether WKTT's list is independent.
    int vaultIndex = -1, vaultMatches = 0;
    std::uint32_t vaultCount = 0, vaultFlags = 0;
    bool vaultEntries = false, vaultEntryRead = false;

    // Deterministically resolves the live XApu stream IDs belonging to WKTT's replacement station.
    // Chain (1.0.2.1): replacement +0x14/+0x18 (active tracks, under +0x158 lock) -> track +0x50 (uint16 syncId)
    // -> global audPcmSource pool (0x9af29f8/0x9af2a00/0x9af2a04/0x9aeb630) -> audWavePlayer (vtable 0x65f4e20)
    // matching syncId at +0x2a/+0x2e/+0x32/+0x34 -> audDecoderXApuOpus* at +0x60 (vtable 0x65f4730) -> stream ID at +0x5b58.
    bool activeStreamIds(std::uint32_t (&out)[8], std::size_t& outCount, std::uint32_t& activeTracks) const {
        outCount = 0;
        activeTracks = 0;
        if (!hasCarrier() || !replacement || !streamLookupReady) return false;
        return streamsOf(replacement, out, outCount, activeTracks);
    }
    // The same for the game's own WKTT, which a radio tuned to it before the takeover keeps playing.
    bool stockStreamIds(std::uint32_t (&out)[8], std::size_t& outCount, std::uint32_t& activeTracks) const {
        outCount = 0;
        activeTracks = 0;
        const std::uintptr_t own = original ? original : stock;
        if (failed || !base || !own || !ownershipSupported(base)) return false;
        if (!published) {
            // follow() cannot validate an unpublished station during reload or before takeover.
            std::uint32_t total = 0;
            if (!slotMatches(base, original ? manager : stockManager, original ? wkttSlot : seenSlot, own, total))
                return false;
        }
        const bool found = streamsOf(own, out, outCount, activeTracks);
        if (published || !replacement) return found;
        // Between a reload and the takeover a radio can still be on our own station, playing the show it carries.
        std::uint32_t ours[8]{}, tracks = 0;
        std::size_t count = 0;
        if (streamsOf(replacement, ours, count, tracks))
            for (std::size_t i = 0; i < count && outCount < 8; ++i) out[outCount++] = ours[i];
        return found;
    }
    bool streamsOf(std::uintptr_t station, std::uint32_t (&out)[8], std::size_t& outCount, std::uint32_t& activeTracks) const {
        std::uint16_t syncIds[16]{};
        std::size_t syncCount = 0;
        {
            using Routine = void (*)(void*);
            void* lock = reinterpret_cast<void*>(station + 0x158);
            reinterpret_cast<Routine>(base + lockEnter)(lock);
            std::uint32_t count = 0;
            std::uintptr_t list = 0;
            if (read(station + 0x14, count) && count <= 64 && read(station + 0x18, list) && list) {
                activeTracks = count;
                for (std::uint32_t i = 0; i < count && syncCount < 16; ++i) {
                    std::uintptr_t track = 0;
                    std::uint16_t sid = 0xffff;
                    if (!read(list + i * sizeof(std::uintptr_t), track) || !track || !read(track + 0x50, sid) || sid == 0xffff)
                        continue;
                    bool dup = false;
                    for (std::size_t j = 0; j < syncCount; ++j) if (syncIds[j] == sid) { dup = true; break; }
                    if (!dup) syncIds[syncCount++] = sid;
                }
            }
            reinterpret_cast<Routine>(base + lockLeave)(lock);
        }
        if (!syncCount) return true;
        std::uintptr_t poolBase = 0;
        std::uint32_t poolCap = 0, poolStride = 0;
        if (!read(base + pcmPoolBaseRva, poolBase) || !poolBase ||
            !read(base + pcmPoolCapRva, poolCap) || !poolCap || poolCap > 4096 ||
            !read(base + pcmPoolStrideRva, poolStride) || poolStride < 0x80 || poolStride > 0x1000)
            return false;
        const std::uintptr_t wpVtExpected = base + wavePlayerVtable;
        const std::uintptr_t decVtExpected = base + opusDecoderVtable;
        const std::uint32_t words = (poolCap + 31u) / 32u;
        for (std::uint32_t w = 0; w < words && outCount < 8; ++w) {
            std::uint32_t mask = 0;
            if (!read(base + pcmPoolBitsRva + w * sizeof(std::uint32_t), mask) || !mask) continue;
            for (std::uint32_t bit = 0; bit < 32 && outCount < 8; ++bit) {
                if (!(mask & (1u << bit))) continue;
                const std::uint32_t idx = w * 32u + bit;
                if (idx >= poolCap) break;
                const std::uintptr_t wp = poolBase + static_cast<std::size_t>(idx) * poolStride;
                std::uintptr_t vt = 0;
                if (!read(wp, vt) || vt != wpVtExpected) continue;
                std::uint16_t fields[6]{};   // +0x2a, +0x2c, +0x2e, +0x30, +0x32, +0x34
                if (!read(wp + 0x2a, fields)) continue;
                bool matched = false;
                for (std::size_t j = 0; j < syncCount && !matched; ++j) {
                    const std::uint16_t sid = syncIds[j];
                    if (fields[0] == sid || fields[2] == sid || fields[4] == sid || fields[5] == sid)
                        matched = true;
                }
                if (!matched) continue;
                std::uintptr_t dec = 0, decVt = 0;
                std::uint32_t streamId = 0;
                if (!read(wp + wavePlayerDecoderOffset, dec) || !dec || !read(dec, decVt) || decVt != decVtExpected ||
                    !read(dec + opusDecoderStreamOffset, streamId) || (nativeStreamIds ? streamId >= 256 : !streamId))
                    continue;
                bool dup = false;
                for (std::size_t j = 0; j < outCount; ++j) if (out[j] == streamId) { dup = true; break; }
                if (!dup) out[outCount++] = streamId;
            }
        }
        return true;
    }

    // With the carrier: the show's timed text cues (the song and artist names the radio wheel shows) taken off
    // the tracks WKTT's own station plays, so the game has no song text for Vice Spotify and shows nothing.
    // Station layout (1.0.2.1): its lock at +0x158, active track count at +0x14, track pointers at +0x18; on a
    // track, the cue count at +0xBC (the only reader is the song/artist text lookup) and the cues at +0xC0 (left).
    struct CueReport { std::uint32_t tracks = 0; std::uintptr_t first = 0; std::uint32_t cues = 0; unsigned cleared = 0; };
    CueReport clearTrackText() {
        CueReport report;
        if (!hasCarrier() || !replacement) return report;
        using Routine = void (*)(void*);
        void* lock = reinterpret_cast<void*>(replacement + 0x158);
        reinterpret_cast<Routine>(base + lockEnter)(lock);
        std::uint32_t count = 0;
        std::uintptr_t list = 0;
        if (read(replacement + 0x14, count) && count <= 64 && read(replacement + 0x18, list) && list) {
            report.tracks = count;
            for (std::uint32_t i = 0; i < count; ++i) {
                std::uintptr_t track = 0;
                std::uint32_t cues = 0;
                std::uintptr_t entries = 0;
                if (!read(list + i * sizeof(std::uintptr_t), track) || !track || !read(track + 0xBC, cues) ||
                    !read(track + 0xC0, entries)) continue;
                if (!report.first) { report.first = track; report.cues = cues; }
                if (cues && cues < 100000 && entries) {   // a real cue list: clear its count
                    *reinterpret_cast<volatile std::uint32_t*>(track + 0xBC) = 0;
                    ++report.cleared;
                }
            }
        }
        reinterpret_cast<Routine>(base + lockLeave)(lock);
        return report;
    }

    // A recount can move either object, even after follow() lost the swap. True: our object is not in the
    // radio's table (any more), so ViceHook can take its own station off.
    bool restore() {
        published = false;
        if (!replacement) return true;
        std::uintptr_t current = 0;
        if (!read(base + managerGlobal, current)) return false;
        if (!current || current != manager) return true;   // the game made its radio anew, without ours
        std::uint32_t total = 0;
        slotMatches(base, manager, wkttSlot, replacement, total);
        if (!total) return false;
        Lock guard(base);
        for (std::uint32_t i = 0; i < total; ++i) {
            if (slotMatches(base, manager, i, replacement, total)) {
                tableEntry(manager, i) = original;
                wkttSlot = static_cast<int>(i);
                return slotMatches(base, manager, i, original, total);
            }
            if (slotMatches(base, manager, i, original, total)) {
                wkttSlot = static_cast<int>(i);
                return true;
            }
        }
        return true;
    }

private:
    using Descriptor = std::array<std::uint8_t, 80>;

    static std::uintptr_t& tableEntry(std::uintptr_t manager, std::uint32_t slotIndex) {
        return reinterpret_cast<std::uintptr_t*>(manager + tableOffset)[slotIndex];
    }

    static std::uint32_t field(const Descriptor& data, std::size_t at) {
        std::uint32_t value;
        std::memcpy(&value, data.data() + at, sizeof(value));
        return value;
    }

    static void setField(Descriptor& data, std::size_t at, std::uint32_t value) {
        std::memcpy(data.data() + at, &value, sizeof(value));
    }

    bool build(std::uintptr_t current, const std::array<std::uintptr_t, maxStations>& stations, std::uint32_t total,
               std::uint32_t foundSlot, bool useCarrier, std::uint32_t unlocked) {
        // A regenerated extra station may not have the previous one's independent track list.
        carrier = ownedTrackList = streamLookupReady = false;
        vaultIndex = -1;
        vaultMatches = 0;
        std::uintptr_t wkttAddr = 0;
        Descriptor wkttData{};
        if (!stations[foundSlot] || !read(stations[foundSlot] + metadataOffset, wkttAddr) || !read(wkttAddr, wkttData) ||
            wkttData[0] != 0x10 || field(wkttData, 8) != ours) {
            rejectReason = "wktt-entry-invalid";
            return false;
        }
        const std::uint32_t order = field(wkttData, 12);
        if (!order) {
            rejectReason = "wktt-order-zero";
            return false;
        }

        Descriptor empty{};
        struct TrackListHeader { std::uintptr_t entries; std::uint32_t count, flags; std::uintptr_t state; };
        static_assert(sizeof(TrackListHeader) == 24);
        TrackListHeader vaultTracks{};
        std::uintptr_t vaultDescAddr = 0;
        std::uint32_t vaultDescCount = 0;
        bool foundEmpty = false;
        for (std::uint32_t i = 0; i < total; ++i) {
            std::uintptr_t address = 0;
            Descriptor data{};
            // Skip unrelated or mod-added stations whose metadata differs from stock 0x10 descriptors.
            if (!stations[i] || !read(stations[i] + metadataOffset, address) || !read(address, data) || data[0] != 0x10)
                continue;
            const std::uint32_t stationKey = field(data, 8);
            if (stationKey == ours && i != foundSlot) {
                rejectReason = "duplicate-wktt";
                return false;
            }
            const auto category = field(data, 1) & 0x3c;
            if (stationKey == vault) {
                ++vaultMatches;
                if (vaultIndex < 0) vaultIndex = static_cast<int>(i);
                if (useCarrier && (!vaultDescAddr || i >= unlocked)) {
                    read(stations[i] + 0x3b8, vaultTracks);
                    vaultDescAddr = address;
                    vaultDescCount = field(data, 0x3c);
                }
            }
            if (!foundEmpty && stationKey == 0xc774fde1 && category == 0x10 && field(data, 0x3c) == 0) {
                empty = data;
                foundEmpty = true;
            }
        }
        if (!foundEmpty) {
            rejectReason = "empty-not-found";
            return false;
        }

        // Read Vault's descriptor track-list table (+0x3c count, +0x40 inline entries of 12 bytes each) so
        // station::initialize (0x242ecb0) allocates WKTT's own independent TrackList via AddTrackList (0x14d88e0)
        // instead of aliasing Vault station 22's runtime pointers at +0x3b8.
        constexpr std::size_t listEntryBytes = 12;
        std::array<std::uint8_t, 32 * listEntryBytes> vaultListEntries{};
        std::uint32_t listCount = 0;
        if (useCarrier && vaultDescAddr && vaultDescCount > 0 && vaultDescCount <= 32) {
            const std::size_t bytes = static_cast<std::size_t>(vaultDescCount) * listEntryBytes;
            SIZE_T got = 0;
            if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(vaultDescAddr + 0x40),
                vaultListEntries.data(), bytes, &got) && got == bytes)
                listCount = vaultDescCount;
        }
        const std::size_t descSize = (std::max)(sizeof(Descriptor), std::size_t(0x40) + listCount * listEntryBytes);
        auto* rawDesc = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, descSize,
            MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!rawDesc) {
            rejectReason = "desc-alloc-failed";
            return false;
        }
        void* station = reinterpret_cast<void* (*)(std::size_t)>(base + allocate)(0x660);
        if (!station) {
            VirtualFree(rawDesc, 0, MEM_RELEASE);
            rejectReason = "station-alloc-failed";
            return false;
        }
        Descriptor header = empty;
        setField(header, 1, field(empty, 1) & ~0x3cu);
        setField(header, 8, ours);
        setField(header, 12, order);
        setField(header, 0x3c, listCount);
        std::memcpy(rawDesc, header.data(), sizeof(Descriptor));
        if (listCount)
            std::memcpy(rawDesc + 0x40, vaultListEntries.data(), static_cast<std::size_t>(listCount) * listEntryBytes);
        reinterpret_cast<void* (*)(void*, const void*)>(base + construct)(station, rawDesc);
        reinterpret_cast<void (*)(void*)>(base + initialize)(station);

        TrackListHeader builtTracks{};
        read(reinterpret_cast<std::uintptr_t>(station) + 0x3b8, builtTracks);
        vaultCount = builtTracks.count;
        vaultFlags = builtTracks.flags;
        vaultEntries = builtTracks.entries != 0;
        vaultEntryRead = builtTracks.entries && builtTracks.entries != vaultTracks.entries;
        if (useCarrier && listCount && builtTracks.entries && builtTracks.count && builtTracks.count <= 64 &&
            builtTracks.entries != vaultTracks.entries) {
            carrier = true;
            ownedTrackList = true;
            streamLookupReady = ownershipSupported(base);
        }
        wkttSlot = static_cast<int>(foundSlot);
        manager = current;
        original = stations[foundSlot];
        replacement = reinterpret_cast<std::uintptr_t>(station);
        // Receivers can still reference this descriptor after tuning away.
        // Leave the game-owned station and its descriptor alive until exit.
        return true;
    }

    Result reject(const char* reason) {
        rejectReason = reason;
        failed = true;
        return Result::Unsupported;
    }

    std::uintptr_t base = 0, manager = 0, original = 0, replacement = 0, stock = 0, stockManager = 0;
    std::uint32_t ours = key;
    int wkttSlot = -1;
    bool published = false, failed = false, carrier = false, ownedTrackList = false, streamLookupReady = false;
};

} // namespace wktt
