#pragma once

// VC 1.0.2.1: ViceWave heard through the game's own audio.
//
// WKTT's replacement station builds its own independent TrackList carrying the Vault's long show
// (wktt_station.h), so the game streams a real 48 kHz stereo Opus recording on Vice Spotify.
//
// Stream ownership is deterministic: wktt::Station::activeStreamIds() walks WKTT's active tracks
// (+0x14/+0x18 -> syncId at +0x50) through the global audPcmSource pool to audWavePlayer ->
// audDecoderXApuOpus (+0x5b58) to learn WKTT's exact XApu stream IDs. Packet fingerprinting against
// the built-in packet index (CRC32 of two consecutive packets -> recording) acts as an instant cross-check
// when the selected receiver has no resolved IDs. A packet match identifies the show, not a station,
// so never use it over a current list of owners or when the player has tuned elsewhere.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "spatial.h"

namespace game_radio {

#pragma pack(push, 1)
// DequeueResult's record (verified layout).
struct Result {
    uint32_t kind, stream, sequence, options;
    uint64_t context;
    uint32_t state;
    uint64_t stateData, usec;
    HRESULT error;
    uint32_t frames, outputBytes;
    float* output;
    float pitch;
    uint32_t inputBytes;
    const unsigned char* input;
};
#pragma pack(pop)
static_assert(sizeof(Result) == 80 && offsetof(Result, frames) == 48);

// The import slots of the game image that hold the two XApu functions.
constexpr uintptr_t enqueueSlot = 0x6794158, dequeueSlot = 0x6794148;
constexpr uint32_t kActivate = 1, kDeactivate = 2, kProcess = 3;
// EnqueueCommand(PROCESS) record: kind, stream, sequence ... frame count at +36, input length +40,
// input pointer +44, output length +52, output pointer +56.
constexpr size_t cmdFrames = 36, cmdInLen = 40, cmdIn = 44;

using Enqueue = HRESULT (WINAPI*)(void*, const uint8_t*, uint32_t*);
using Dequeue = HRESULT (WINAPI*)(void*, Result*);
inline Enqueue originalEnqueue = nullptr;
inline Dequeue originalDequeue = nullptr;
inline bool hooked = false;
inline std::atomic<bool> nativeDecoder{false};

// ---- the packet index ----------------------------------------------------------------------------------------
inline std::vector<std::pair<uint64_t, uint32_t>> index;       // sorted by key
inline std::unordered_map<uint32_t, uint32_t> packetsOf;       // recording -> packets it has in the index
inline std::vector<uint32_t> showRecordings;                   // Vault recording ID(s)

// The packets of the show WKTT plays, built into the add-on (tools\make_show_index.py).
inline bool loadIndex(const unsigned char* bytes, size_t size) {
    uint32_t count = 0;
    if (!bytes || size < 12 || std::memcmp(bytes, "LSIX\x01\0\0\0", 8)) return false;
    std::memcpy(&count, bytes + 8, sizeof count);
    if (!count || count > 8000000 || size < 12 + size_t(count) * 12) return false;
    const unsigned char* raw = bytes + 12;
    std::vector<std::pair<uint64_t, uint32_t>> entries(count);
    std::unordered_map<uint32_t, uint32_t> counts;
    for (uint32_t i = 0; i < count; ++i) {
        std::memcpy(&entries[i].first, &raw[size_t(i) * 12], 8);
        std::memcpy(&entries[i].second, &raw[size_t(i) * 12 + 8], 4);
        ++counts[entries[i].second];
    }
    std::sort(entries.begin(), entries.end());
    // WKTT carries the Vault's 84-minute show (5014.1 s). Sampling the first 64 pairs and every 8th pair
    // thereafter puts Vault at ~31,394-31,395 pairs, well separated from the next longest shows (~37,568 and
    // ~18,836 pairs). Works with both our full audio.rpf index and a Vault-only index.
    constexpr uint32_t vaultMinPairs = 25000, vaultMaxPairs = 35000, vaultTargetPairs = 31395;
    std::vector<uint32_t> shows;
    uint32_t best = 0, bestDiff = ~0u;
    for (const auto& [recording, packets] : counts) {
        if (packets < vaultMinPairs || packets > vaultMaxPairs) continue;
        const uint32_t diff = packets > vaultTargetPairs ? packets - vaultTargetPairs : vaultTargetPairs - packets;
        if (diff < bestDiff) { best = recording; bestDiff = diff; }
    }
    if (best) shows.push_back(best);
    index.swap(entries);
    packetsOf.swap(counts);
    showRecordings.swap(shows);
    return !showRecordings.empty();
}

inline uint32_t recordingOf(uint64_t key) {
    const auto it = std::lower_bound(index.begin(), index.end(), std::make_pair(key, uint32_t(0)));
    return it != index.end() && it->first == key ? it->second : 0;
}

constexpr auto crcTable() {
    std::array<uint32_t, 256> table{};
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t value = i;
        for (int j = 0; j < 8; ++j) value = (value >> 1) ^ ((value & 1) ? 0xedb88320u : 0);
        table[i] = value;
    }
    return table;
}
inline constexpr auto crc = crcTable();
inline uint32_t fingerprint(const unsigned char* bytes, uint32_t count) {
    uint32_t value = ~0u;
    for (uint32_t i = 0; i < count; ++i) value = crc[(value ^ bytes[i]) & 255] ^ (value >> 8);
    return ~value;
}

// Copies game memory that may be gone already; a fault just means "no".
inline bool copyFrom(void* to, const void* from, size_t bytes) {
    if (!from) return false;
    __try { std::memcpy(to, from, bytes); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool copyTo(void* to, const void* from, size_t bytes) {
    __try { std::memcpy(to, from, bytes); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// ---- deterministic WKTT stream ownership -------------------------------------------------------------------
inline SRWLOCK ownedLock = SRWLOCK_INIT;
inline std::array<uint32_t, 8> ownedIds{};
inline size_t ownedCount = 0;
// Receiver selection outlives the temporary hold when the mixer has no packets.
inline std::atomic<bool> receiverSelected{false};
inline std::atomic<bool> lastMatchOwned{false};        // whether the currently active stream was matched by ownership

enum class Ownership { Unknown, Ours, Other };
inline Ownership ownership(uint32_t stream) {
    if (!stream && !nativeDecoder) return Ownership::Other;
    AcquireSRWLockShared(&ownedLock);
    bool found = false;
    for (size_t i = 0; i < ownedCount; ++i) {
        if (ownedIds[i] == stream) { found = true; break; }
    }
    // Both answers must come from the same snapshot. A resolved stream in a previous
    // car says nothing about a new decoder or a temporary lookup failure.
    const auto result = found ? Ownership::Ours : ownedCount ? Ownership::Other : Ownership::Unknown;
    ReleaseSRWLockShared(&ownedLock);
    return result;
}

// Streams to keep silent: the game's own WKTT while ViceWave has the station, and the carried show after ViceWave
// stops, as long as a radio is still playing them. A stream that ends leaves the list, so a reused ID is heard.
inline SRWLOCK mutedLock = SRWLOCK_INIT;
inline std::array<uint32_t, 8> mutedIds{};
inline std::atomic<size_t> mutedCount{0};
inline void setMuted(const uint32_t* ids, size_t count) {
    if (!count && !mutedCount.load(std::memory_order_relaxed)) return;
    count = (std::min)(count, mutedIds.size());
    AcquireSRWLockExclusive(&mutedLock);
    for (size_t i = 0; i < count; ++i) mutedIds[i] = ids[i];
    mutedCount = count;
    ReleaseSRWLockExclusive(&mutedLock);
}
inline bool isMuted(uint32_t stream) {
    if ((!stream && !nativeDecoder) || !mutedCount.load(std::memory_order_relaxed)) return false;
    AcquireSRWLockShared(&mutedLock);
    const auto end = mutedIds.begin() + mutedCount.load(std::memory_order_relaxed);
    const bool found = std::find(mutedIds.begin(), end, stream) != end;
    ReleaseSRWLockShared(&mutedLock);
    return found;
}
inline void unmute(uint32_t stream) {
    if (!isMuted(stream)) return;
    AcquireSRWLockExclusive(&mutedLock);
    const auto end = mutedIds.begin() + mutedCount.load(std::memory_order_relaxed);
    mutedCount = static_cast<size_t>(std::remove(mutedIds.begin(), end, stream) - mutedIds.begin());
    ReleaseSRWLockExclusive(&mutedLock);
}
// ViceWave is stopping: whatever it carried goes quiet instead of turning into the show itself.
inline void muteOwned() {
    uint32_t ids[8]{};
    AcquireSRWLockExclusive(&ownedLock);
    const size_t count = ownedCount;
    for (size_t i = 0; i < count; ++i) ids[i] = ownedIds[i];
    ownedCount = 0;
    ReleaseSRWLockExclusive(&ownedLock);
    setMuted(ids, count);
}

// ---- what plays where --------------------------------------------------------------------------------------
inline std::atomic<float> trackLength{0.f};
inline std::atomic<bool> published{false}, playing{false}, fromApp{false};
inline std::atomic<uint32_t> carrierRecording{0};
inline std::atomic<unsigned long long> shortFrames{0};   // gaps in the music
inline std::atomic<unsigned long long> waitFrames{0};    // nothing to play yet: the app paused, or it was just switched to
inline std::atomic<int> gain{100};
inline std::atomic<ULONGLONG> lastCarrier{0};
inline std::atomic<unsigned long long> replacedFrames{0}, musicFrames{0};
inline std::atomic<float> carrierEstimate{0.f}, carrierGameLength{0.f};
inline std::atomic<unsigned> carrierStreams{0};
inline std::atomic<uint32_t> carrierStreamId{0};
inline std::atomic<unsigned long long> packetsSeen{0}, packetsMatched{0};
inline std::atomic<uint32_t> lastMatch{0}, lastMatchPackets{0}, lastFrames{0}, lastInLen{0};
inline std::atomic<unsigned long long> nonStereoCarrier{0};
inline std::atomic<uint32_t> carrierLastCh{0};

// One receiver plays the music (the one heard first); any secondary WKTT stream gets silence so two
// receivers on Vice Spotify cannot steal alternating blocks. Guarded by musicLock.
inline SRWLOCK musicLock = SRWLOCK_INIT;
inline void* primaryConnection = nullptr;
inline uint32_t primaryStream = 0;
inline ULONGLONG primaryAt = 0;
inline float lastLeft = 0, lastRight = 0, fade = 0, limGain = 1.f, volNow = 0;   // volNow: the volume, gliding to the one set
inline std::atomic<float> musicPeak{0}, showPeak{0};
inline std::atomic<uint32_t> largestRequest{0};

struct Stream {
    uint32_t previous = 0;
    bool seen = false;
    bool carrier = false;
    uint32_t recording = 0, matches = 0;
};
inline SRWLOCK streamsLock = SRWLOCK_INIT;
inline std::unordered_map<uint64_t, Stream> streams;
inline uint64_t keyOf(void* connection, uint32_t stream) {
    return uint64_t(reinterpret_cast<uintptr_t>(connection)) * 0x9E3779B97F4A7C15ull ^ stream;
}

constexpr uint32_t matchesNeeded = 1;
inline bool isShow(uint32_t recording) {
    return std::find(showRecordings.begin(), showRecordings.end(), recording) != showRecordings.end();
}
inline void noteCarrier(uint32_t recording, uint32_t frames) {
    const auto it = packetsOf.find(recording);
    carrierRecording = recording;
    carrierEstimate = it == packetsOf.end() ? 0.f : float(it->second) * 8.f * float(frames) / 48000.f;
    carrierGameLength = trackLength.load(std::memory_order_relaxed);
}

// Under musicLock. Drop the activity timestamp along with the stream so that an old
// receiver cannot keep a newly tuned one in game-only playback.
inline void resetPrimaryLocked() {
    primaryConnection = nullptr;
    primaryStream = 0;
    primaryAt = 0;
    lastCarrier = 0;
    lastLeft = lastRight = fade = 0;
    limGain = 1.f;
}
inline void setOwnedStreams(const uint32_t* ids, size_t count) {
    if (count > ownedIds.size()) count = ownedIds.size();
    bool changed = false;
    AcquireSRWLockExclusive(&ownedLock);
    if (count != ownedCount) changed = true;
    else {
        for (size_t i = 0; i < count; ++i)
            if (ownedIds[i] != ids[i]) { changed = true; break; }
    }
    if (changed) {
        ownedCount = count;
        for (size_t i = 0; i < count; ++i) ownedIds[i] = ids[i];
    }
    ReleaseSRWLockExclusive(&ownedLock);
    if (changed) {
        // If the primary stream is no longer among WKTT's owned streams (e.g. switched cars), release it now
        // so the new car's stream takes over immediately without waiting for the 1.5 s inactivity timeout.
        AcquireSRWLockExclusive(&musicLock);
        if (primaryConnection) {
            bool stillOwned = false;
            for (size_t i = 0; i < count; ++i)
                if (ids[i] == primaryStream) { stillOwned = true; break; }
            if (!stillOwned) resetPrimaryLocked();
        }
        ReleaseSRWLockExclusive(&musicLock);
    }
}

inline void onVehicleChanged() {
    AcquireSRWLockExclusive(&musicLock);
    resetPrimaryLocked();
    ReleaseSRWLockExclusive(&musicLock);
}

inline char nativeKey;
inline std::array<Stream, 256> nativeStreams{};

inline void resetStream(void* connection, uint32_t stream) {
    unmute(stream);
    // Numeric IDs are reused, sometimes before the next game tick.
    AcquireSRWLockExclusive(&ownedLock);
    const auto end = ownedIds.begin() + ownedCount;
    ownedCount = static_cast<size_t>(std::remove(ownedIds.begin(), end, stream) - ownedIds.begin());
    ReleaseSRWLockExclusive(&ownedLock);
    AcquireSRWLockExclusive(&musicLock);
    if (primaryConnection == connection && primaryStream == stream) resetPrimaryLocked();
    ReleaseSRWLockExclusive(&musicLock);
}

struct Packet { uint32_t hash, size; };
inline Packet readPacket(uintptr_t address, uint32_t length) {
    unsigned char bytes[4096];
    if (length < 4 || length > sizeof bytes || !copyFrom(bytes, reinterpret_cast<void*>(address), length)) return {};
    return {fingerprint(bytes, length), length};
}

inline void trackPacket(void* connection, uint32_t stream, Packet packet, uint32_t frames) {
    if (!packet.size) return;
    const auto current = packet.hash, inLen = packet.size;
    ++packetsSeen;
    lastFrames = frames;
    lastInLen = inLen;
    AcquireSRWLockExclusive(&streamsLock);
    if (connection != &nativeKey && streams.size() > 4096)
        for (auto it = streams.begin(); it != streams.end();) it = it->second.carrier ? std::next(it) : streams.erase(it);
    Stream& s = connection == &nativeKey ? nativeStreams[stream] : streams[keyOf(connection, stream)];
    if (s.seen && !s.carrier) {
        const uint32_t recording = recordingOf(uint64_t(s.previous) << 32 | current);
        if (recording) {
            ++packetsMatched;
            lastMatch = recording;
            const auto counted = packetsOf.find(recording);
            lastMatchPackets = counted == packetsOf.end() ? 0 : counted->second;
            if (recording == s.recording) ++s.matches;
            else { s.recording = recording; s.matches = 1; }
        }
        if (s.matches >= matchesNeeded && isShow(recording)) {
            s.carrier = true;
            noteCarrier(recording, frames);
            ++carrierStreams;
        }
    }
    s.previous = current;
    s.seen = true;
    ReleaseSRWLockExclusive(&streamsLock);
}

inline HRESULT WINAPI queued(void* connection, const uint8_t* command, uint32_t* total) {
    const Enqueue next = originalEnqueue;
    uint8_t c[64];
    if (!command || !copyFrom(c, command, sizeof c)) return next(connection, command, total);
    uint32_t kind = 0, stream = 0;
    std::memcpy(&kind, c, 4);
    std::memcpy(&stream, c + 4, 4);
    // The caller can release the packet on submission. Commit only admitted commands.
    uint32_t frames = 0, inLen = 0;
    uintptr_t in = 0;
    if (kind == kProcess && !index.empty()) {
        std::memcpy(&frames, c + cmdFrames, 4);
        std::memcpy(&inLen, c + cmdInLen, 4);
        std::memcpy(&in, c + cmdIn, 8);
    }
    const auto packet = readPacket(in, inLen);
    const HRESULT status = next(connection, command, total);
    if (status != S_OK) return status;
    if (kind == kActivate || kind == kDeactivate) {
        resetStream(connection, stream);
    }
    if (kind == kActivate) {
        AcquireSRWLockExclusive(&streamsLock);
        streams[keyOf(connection, stream)] = Stream{};
        ReleaseSRWLockExclusive(&streamsLock);
    } else if (kind == kDeactivate) {
        AcquireSRWLockExclusive(&streamsLock);
        streams.erase(keyOf(connection, stream));
        ReleaseSRWLockExclusive(&streamsLock);
    } else trackPacket(connection, stream, packet, frames);
    return status;
}

// ---- your music over the decoded sound --------------------------------------------------------------------
inline bool writablePcm(const Result& result) {
    MEMORY_BASIC_INFORMATION memory{};
    if (!VirtualQuery(result.output, &memory, sizeof memory) || memory.State != MEM_COMMIT ||
        memory.Protect & PAGE_GUARD || !(memory.Protect & (PAGE_READWRITE | PAGE_WRITECOPY))) return false;
    const auto offset = reinterpret_cast<uintptr_t>(result.output) - reinterpret_cast<uintptr_t>(memory.BaseAddress);
    return offset <= memory.RegionSize && result.outputBytes <= memory.RegionSize - offset;
}

inline void replacePcm(void* connection, const Result& result, uint32_t ch, bool live) {
    if (ch < 1 || ch > 8 || result.outputBytes != result.frames * ch * 4) return;

    if (isMuted(result.stream)) {
        if (writablePcm(result)) {
            static constexpr std::array<float, 5760 * 8> silence{};
            copyTo(result.output, silence.data(), result.outputBytes);
        }
        return;
    }
    if (!live) return;

    const auto match = ownership(result.stream);
    if (match == Ownership::Other) return;
    const bool owned = match == Ownership::Ours;
    if (!owned) {
        if (!receiverSelected.load(std::memory_order_acquire) || ch != 2) return;
        AcquireSRWLockShared(&streamsLock);
        bool carrier;
        if (connection == &nativeKey) carrier = nativeStreams[result.stream].carrier;
        else {
            const auto it = streams.find(keyOf(connection, result.stream));
            carrier = it != streams.end() && it->second.carrier;
        }
        ReleaseSRWLockShared(&streamsLock);
        if (!carrier) return;
    }
    if (!writablePcm(result)) return;

    // Fixed scratch shared under musicLock. Never grow a vector while the audio lock is held.
    static std::array<float, 5760 * 8> pcm{};
    static float sourceF[5760 * 2];
    static short sourceS[5760 * 2];
    const size_t totalSamples = size_t(result.frames) * ch;
    AcquireSRWLockExclusive(&musicLock);
    if (!published.load() || (!owned && !receiverSelected.load()) || ownership(result.stream) != match) {
        ReleaseSRWLockExclusive(&musicLock);
        return;
    }
    const auto now = GetTickCount64();
    const bool same = primaryConnection == connection && primaryStream == result.stream;
    if (!same && (!primaryConnection || now - primaryAt > 1500)) {
        primaryConnection = connection;
        primaryStream = result.stream;
        lastLeft = lastRight = fade = 0;
        limGain = 1.f;
    }
    const bool primary = primaryConnection == connection && primaryStream == result.stream;
    // A fingerprint alone cannot justify silencing a second independent Vault radio.
    if (!primary && !owned) {
        ReleaseSRWLockExclusive(&musicLock);
        return;
    }
    if (primary) {
        primaryAt = now;
        carrierLastCh = ch;
        if (ch != 2) ++nonStereoCarrier;
    }
    if (result.frames > largestRequest.load(std::memory_order_relaxed)) largestRequest = result.frames;
    size_t music = 0;
    float peak = 0;
    if (primary) {
        float original = 0;
        if (copyFrom(pcm.data(), result.output, result.outputBytes))
            for (size_t i = 0; i < totalSamples; ++i) original = (std::max)(original, std::fabs(pcm[i]));
        if (original > showPeak.load(std::memory_order_relaxed)) showPeak = original;
    }
    std::fill_n(pcm.data(), totalSamples, 0.f);
    if (primary && playing.load(std::memory_order_relaxed)) {
        const size_t count = result.frames;
        const bool app = fromApp.load(std::memory_order_relaxed);
        size_t available = 0;
        if (app) available = spatial::readGame(sourceF, count);
        else {
            player::preferGameOutput(true);
            available = player::tryRead(sourceS, count);
            if (!available) {
                YieldProcessor();
                available = player::tryRead(sourceS, count);
            }
        }
        static size_t missing = 0;   // under musicLock; a third of a second or more without music isn't a gap in it
        if (available < count) missing += count - available;
        if (missing && available == count) {
            (missing < 16000 ? shortFrames : waitFrames) += missing;
            missing = 0;
        }
        music = available;
        // Match stock radio loudness without clipping: modest makeup (+1.9 dB app capture, +3.8 dB for -14 LUFS
        // leveled Local Files) through a stereo-linked peak-riding limiter at 0.96 ceiling, then Radio Volume.
        const float makeup = app ? 1.25f : 1.55f;
        const float vol = gain.load(std::memory_order_relaxed) / 100.f;
        constexpr float kCeiling = 0.96f;
        constexpr float kLimRelease = 0.000104f;   // ~200 ms time constant at 48 kHz
        auto safeSample = [](float x) noexcept {
            return std::isfinite(x) ? std::clamp(x, -4.f, 4.f) : 0.f;
        };
        for (uint32_t i = 0; i < result.frames; ++i) {
            const bool have = i < available;
            if (have) {
                const float inL = safeSample(app ? sourceF[2 * i] : sourceS[2 * i] / 32768.f);
                const float inR = safeSample(app ? sourceF[2 * i + 1] : sourceS[2 * i + 1] / 32768.f);
                const float ml = inL * makeup, mr = inR * makeup;
                const float mag = (std::max)(std::fabs(ml), std::fabs(mr));
                const float need = mag > kCeiling ? kCeiling / mag : 1.f;
                if (need < limGain) limGain = need;
                else limGain += (1.f - limGain) * kLimRelease;
                lastLeft = ml * limGain;
                lastRight = mr * limGain;
            }
            // Out of samples: fade out over 5 ms instead of a click, and back in when they return.
            fade = have ? (std::min)(1.f, fade + 1.f / 240) : (std::max)(0.f, fade - 1.f / 240);
            volNow += (vol - volNow) * .0004f;   // about 50 ms
            const float l = lastLeft * volNow * fade;
            const float r = lastRight * volNow * fade;
            if (ch == 2) {
                pcm[2 * i] = l;
                pcm[2 * i + 1] = r;
            } else if (ch == 1) {
                pcm[i] = 0.5f * (l + r);
            } else {
                pcm[size_t(i) * ch] = l;
                pcm[size_t(i) * ch + 1] = r;
            }
            peak = (std::max)(peak, (std::max)(std::fabs(l), std::fabs(r)));
        }
    } else if (primary && fade > 0.f) {
        const float vol = gain.load(std::memory_order_relaxed) / 100.f;
        for (uint32_t i = 0; i < result.frames && fade > 0.f; ++i) {
            fade = (std::max)(0.f, fade - 1.f / 240);
            volNow += (vol - volNow) * .0004f;   // about 50 ms
            const float l = lastLeft * volNow * fade;
            const float r = lastRight * volNow * fade;
            if (ch == 2) {
                pcm[2 * i] = l;
                pcm[2 * i + 1] = r;
            } else if (ch == 1) {
                pcm[i] = 0.5f * (l + r);
            } else {
                pcm[size_t(i) * ch] = l;
                pcm[size_t(i) * ch + 1] = r;
            }
        }
        if (fade <= 0.f) { lastLeft = 0.f; lastRight = 0.f; }
    }
    if (copyTo(result.output, pcm.data(), result.outputBytes) && primary) {
        carrierStreamId = result.stream;
        lastMatchOwned = owned;
        lastCarrier = now;
        replacedFrames += result.frames;
        musicFrames += music;
        if (peak > musicPeak.load(std::memory_order_relaxed)) musicPeak = peak;
    }
    ReleaseSRWLockExclusive(&musicLock);
}

inline HRESULT WINAPI decoded(void* connection, Result* address) {
    const HRESULT status = originalDequeue(connection, address);
    if (status != S_OK || !address) return status;
    const bool live = published.load(std::memory_order_relaxed);
    if (!live && !mutedCount.load(std::memory_order_relaxed)) return status;
    Result result{};
    if (!copyFrom(&result, address, sizeof result) || result.kind != kProcess || result.error != S_OK ||
        !result.frames || result.frames > 5760 || !result.output) return status;
    const uint32_t frameBytes = result.outputBytes / result.frames;
    const uint32_t ch = frameBytes / 4;
    replacePcm(connection, result, ch, live);
    return status;
}

inline bool active() {
    const auto at = lastCarrier.load(std::memory_order_relaxed);
    return at && GetTickCount64() - at < 900;
}

// app: the music comes from the captured app (Spotify, Spotifast, any app) instead of Local Files.
inline void set(bool hasCarrier, bool wanted, int volume, bool app = false, bool selected = false) {
    receiverSelected = hasCarrier && selected;
    if (!hasCarrier || app) player::preferGameOutput(false);
    if (!hasCarrier || !wanted || !app) spatial::feedGame(false, false);
    if (!hasCarrier && published.exchange(false)) onVehicleChanged();
    fromApp = app;
    gain = std::clamp(volume, 0, 100);
    playing = wanted;
    published = hasCarrier;
}

template <class Fn>
inline bool swapSlot(uintptr_t address, void* replacement, Fn& original) {
    uintptr_t entry = 0;
    MEMORY_BASIC_INFORMATION memory{};
    if (!copyFrom(&entry, reinterpret_cast<void*>(address), sizeof entry) || !entry ||
        !VirtualQuery(reinterpret_cast<void*>(entry), &memory, sizeof memory) || memory.State != MEM_COMMIT ||
        memory.Protect & (PAGE_GUARD | PAGE_NOACCESS) ||
        !(memory.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
        return false;
    original = reinterpret_cast<Fn>(entry);
    MemoryBarrier();
    DWORD protection = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(address), sizeof entry, PAGE_READWRITE, &protection)) return false;
    const bool swapped = InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(address), replacement,
        reinterpret_cast<void*>(entry)) == reinterpret_cast<void*>(entry);
    DWORD previous = 0;
    VirtualProtect(reinterpret_cast<void*>(address), sizeof entry, protection, &previous);
    return swapped;
}

inline void restoreSlot(uintptr_t address, void* mine, void* original) {
    DWORD protection = 0, previous = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(address), sizeof(void*), PAGE_READWRITE, &protection)) return;
    InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(address), original, mine);
    VirtualProtect(reinterpret_cast<void*>(address), sizeof(void*), protection, &previous);
}

inline const char* attachError = nullptr;

#include "native_mixer.h"

// Chain both host jumps or use the stock XApu imports. Only a complete attachment
// permits the station to carry the show. Otherwise keep it silent and use Windows audio.
inline bool attach(const unsigned char* indexBytes, size_t indexSize) {
    const auto base = reinterpret_cast<uintptr_t>(getGameBase());
    if (hooked) {
        HMODULE pinned = nullptr;
        if (nativeDecoder && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&decoded), &pinned)) native::hookSetter(base, pinned);
        return true;
    }
    attachError = nullptr;
    if (!wktt::supported(base)) { attachError = "unsupported build"; return false; }
    native::Jump decode{base + native::decodeRva}, results{base + native::resultsRva};
    if (!decode.read() || !results.read()) { attachError = "unreadable decoder entry"; return false; }
    // One alone is somebody's own hook, and XApu still decodes; unless it is a host known to decode by itself.
    if (decode.jump() != results.jump() && (GetModuleHandleW(L"suspect_native.dll") || GetModuleHandleW(L"darner_native.dll"))) { attachError = "only one decoder entry is redirected"; return false; }
    if (!loadIndex(indexBytes, indexSize)) { attachError = "the built-in packet index is damaged"; return false; }
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(&decoded), &self)) { attachError = "module pin failed"; return false; }
    if (decode.jump() && results.jump()) {
        if (!native::install(base, self, decode, results)) return false;
        nativeDecoder = true;
        hooked = true;
        return true;
    }
    if (!swapSlot(base + enqueueSlot, reinterpret_cast<void*>(&queued), originalEnqueue)) {
        attachError = "XApu enqueue import slot mismatch";
        return false;
    }
    if (!swapSlot(base + dequeueSlot, reinterpret_cast<void*>(&decoded), originalDequeue)) {
        restoreSlot(base + enqueueSlot, reinterpret_cast<void*>(&queued), reinterpret_cast<void*>(originalEnqueue));
        attachError = "XApu dequeue import slot mismatch";
        return false;
    }
    hooked = true;
    return true;
}

} // namespace game_radio
