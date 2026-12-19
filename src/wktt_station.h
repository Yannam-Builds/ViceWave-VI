#pragma once

// Game-build-specific radio registry integration. The WKTT identity and the
// empty station type were verified against ViceWave's VODKA run.
#include <array>
#include <cstdint>
#include <cstring>

namespace wktt {

constexpr std::uint32_t slot = 20;
constexpr std::uint32_t key = 0x8aa15692;
constexpr std::uint32_t vault = 0x914c61b6;
constexpr std::uint32_t stationCount = 141;
constexpr std::uint32_t unlockedCount = 22;
constexpr std::uintptr_t managerGlobal = 0xab5cdf8;
constexpr std::uintptr_t gameLock = 0xaad44e0;
constexpr std::uintptr_t lockEnter = 0x4b40, lockLeave = 0x4d9dab0;
constexpr std::uintptr_t allocate = 0x4f97130, construct = 0x1984410, initialize = 0x242ecb0;
constexpr std::size_t tableOffset = 0x40, totalOffset = 0x840, unlockedOffset = 0x964;
constexpr std::size_t metadataOffset = 0x360;
constexpr std::uint64_t nameNative = 0xFB9357464D7135EAull;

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

inline bool supported(std::uintptr_t base) {
    constexpr std::uint8_t allocBytes[]{0xba,0x10,0,0,0,0xe9,0x36,0x50,0xe0,0xff};
    constexpr std::uint8_t ctorBytes[]{0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xec,0x38,0xc5,0xf8,0x29,0x74,0x24,0x20,0x48,0x89,0xd7,0x48,0x89,0xce,0xe8};
    constexpr std::uint8_t initBytes[]{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x80,0,0,0};
    constexpr std::uint8_t lockBytes[]{0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x28,0x8b,0x69,0x1c,0x48};
    constexpr std::uint8_t unlockBytes[]{0x48,0x8b,0x01,0xff,0x49,0x10,0x75,0x2a,0x49,0xb8,0,0,0,0,0xff,0xff};
    constexpr std::uint8_t countBytes[]{0x48,0x8b,0x05,0x61,0x4a,0xf5,0x05,0x8b,0x80,0x64,0x09,0,0,0xc3};
    constexpr std::uint8_t lookupBytes[]{0x39,0x91,0x40,0x08,0,0,0x76,0x08,0x89,0xd0,0x48,0x8b,0x44,0xc1,0x40,0xc3,0x31,0xc0,0xc3};
    constexpr std::uint8_t appendBytes[]{0x48,0x63,0x87,0x40,0x08,0,0,0x8d,0x48,0x01,0x89,0x8f,0x40,0x08,0,0,0x4c,0x89,0x64,0xc7,0x40};
    return base && getGameVersion() == 1794606036 && nativeExists(nameNative) &&
        matches(base + allocate, allocBytes) && matches(base + construct, ctorBytes) &&
        matches(base + initialize, initBytes) && matches(base + lockEnter, lockBytes) &&
        matches(base + lockLeave, unlockBytes) && matches(base + 0x4c08390, countBytes) &&
        matches(base + 0x5335960, lookupBytes) && matches(base + 0x19843c9, appendBytes);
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

class Station {
public:
    enum class Result { Waiting, Ready, Unsupported };

    Result prepare(int selected, bool useCarrier = false) {
        if (failed) return Result::Unsupported;
        if (published) return Result::Ready;
        if (!base) {
            base = reinterpret_cast<std::uintptr_t>(getGameBase());
            if (!supported(base)) return reject();
        }
        if (selected != 255 && selected != -1) return Result::Waiting;
        // Saves unlock stations as the story goes (22 late on). WKTT only has to be one of them.
        const int unlockedNow = AUDIO::GET_NUM_UNLOCKED_RADIO_STATIONS();
        seenUnlocked = unlockedNow;
        if (unlockedNow <= static_cast<int>(slot) || unlockedNow > static_cast<int>(stationCount)) return Result::Waiting;
        if (static_cast<std::uint32_t>(AUDIO::GET_RADIO_STATION_NAME(slot)) != key) return reject();

        Lock guard(base);
        std::uintptr_t current = 0;
        std::uint32_t total = 0, unlocked = 0;
        if (!read(base + managerGlobal, current) || !current ||
            !read(current + totalOffset, total) || !read(current + unlockedOffset, unlocked) ||
            total != stationCount || unlocked != static_cast<std::uint32_t>(unlockedNow)) {
            seenTotal = total;
            return Result::Waiting;
        }
        std::array<std::uintptr_t, stationCount> stations{};
        if (!read(current + tableOffset, stations)) return reject();
        if (replacement && (current != manager || stations[slot] != original)) return reject();
        if (!replacement && !build(current, stations, useCarrier, unlocked)) return reject();
        tableEntry(manager) = replacement;
        published = true;
        return Result::Ready;
    }

    bool hasCarrier() const { return published && carrier; }
    int seenUnlocked = -1;          // what the game reported on the last try, for the log
    std::uint32_t seenTotal = 0;
    // What the carrier search saw: the Vault station's index (-1: none), its track count, and whether its list was readable.
    int vaultIndex = -1, vaultMatches = 0;
    std::uint32_t vaultCount = 0, vaultFlags = 0;
    bool vaultEntries = false, vaultEntryRead = false;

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

    void restore() {
        if (!published) return;
        Lock guard(base);
        std::uintptr_t current = 0, actual = 0;
        if (read(base + managerGlobal, current) && current == manager &&
            read(current + tableOffset + slot * sizeof(std::uintptr_t), actual) && actual == replacement)
            tableEntry(manager) = original;
        published = false;
    }

private:
    using Descriptor = std::array<std::uint8_t, 80>;

    static std::uintptr_t& tableEntry(std::uintptr_t manager) {
        return reinterpret_cast<std::uintptr_t*>(manager + tableOffset)[slot];
    }

    static std::uint32_t field(const Descriptor& data, std::size_t at) {
        std::uint32_t value;
        std::memcpy(&value, data.data() + at, sizeof(value));
        return value;
    }

    static void setField(Descriptor& data, std::size_t at, std::uint32_t value) {
        std::memcpy(data.data() + at, &value, sizeof(value));
    }

    bool build(std::uintptr_t current, const std::array<std::uintptr_t, stationCount>& stations, bool useCarrier,
               std::uint32_t unlocked) {
        Descriptor empty{};
        std::uint32_t order = 0;
        struct TrackList { std::uintptr_t entries; std::uint32_t count, flags; std::uintptr_t state; };
        static_assert(sizeof(TrackList) == 24);
        TrackList carrierTracks{};
        bool foundEmpty = false;
        for (std::size_t i = 0; i < stations.size(); ++i) {
            std::uintptr_t address = 0;
            Descriptor data{};
            if (!stations[i] || !read(stations[i] + metadataOffset, address) || !read(address, data) ||
                data[0] != 0x10 || (field(data, 8) == key) != (i == slot))
                return false;
            const auto category = field(data, 1) & 0x3c;
            if (i < unlocked && category) return false;
            if (i == slot) order = field(data, 12);
            if (field(data, 8) == vault) {
                ++vaultMatches;
                if (vaultIndex < 0) vaultIndex = static_cast<int>(i);
            }
            if (useCarrier && i >= unlocked && field(data, 8) == vault)
                read(stations[i] + 0x3b8, carrierTracks);
            if (field(data, 8) == 0xc774fde1 && category == 0x10 && field(data, 0x3c) == 0) {
                empty = data;
                foundEmpty = true;
            }
        }
        if (!foundEmpty || order != 22000) return false;
        auto* descriptor = static_cast<Descriptor*>(VirtualAlloc(nullptr, sizeof(Descriptor),
            MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!descriptor) return false;
        void* station = reinterpret_cast<void* (*)(std::size_t)>(base + allocate)(0x660);
        if (!station) {
            VirtualFree(descriptor, 0, MEM_RELEASE);
            return false;
        }
        *descriptor = empty;
        setField(*descriptor, 1, field(empty, 1) & ~0x3cu);
        setField(*descriptor, 8, key);
        setField(*descriptor, 12, order);
        reinterpret_cast<void* (*)(void*, const void*)>(base + construct)(station, descriptor);
        reinterpret_cast<void (*)(void*)>(base + initialize)(station);
        std::uintptr_t trackEntry = 0;
        vaultCount = carrierTracks.count;
        vaultFlags = carrierTracks.flags;
        vaultEntries = carrierTracks.entries != 0;
        vaultEntryRead = carrierTracks.entries && read(carrierTracks.entries, trackEntry) && trackEntry;
        trackEntry = 0;
        if (useCarrier && carrierTracks.entries && carrierTracks.count && carrierTracks.count <= 64) {
            std::memcpy(static_cast<std::uint8_t*>(station) + 0x3b8, &carrierTracks, sizeof carrierTracks);
            carrier = true;
        }
        manager = current;
        original = stations[slot];
        replacement = reinterpret_cast<std::uintptr_t>(station);
        // Receivers can still reference this descriptor after tuning away.
        // Leave the game-owned station and its descriptor alive until exit.
        return true;
    }

    Result reject() {
        failed = true;
        return Result::Unsupported;
    }

    std::uintptr_t base = 0, manager = 0, original = 0, replacement = 0;
    bool published = false, failed = false, carrier = false;
};

} // namespace wktt
