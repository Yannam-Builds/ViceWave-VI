#pragma once

// GTA VI 1.0.2.1: ViceWave heard through the game's own audio.
//
// WKTT's station carries the Vault's long show (wktt_station.h), so the game streams a real recording on it, in
// the car or from any radio tuned to it. Every radio packet goes through the Xbox audio interface the runner
// emulates: EnqueueCommand(PROCESS) hands the decoder one compressed packet, DequeueResult hands back the
// decoded float PCM. Packets are fingerprinted when they are queued, because some runners (VODKA) decode on
// their own threads afterwards and the packet may already be reused when the result comes back. A packet index
// (custom-index.lsix, which the player supplies: CRC32 of two consecutive packets -> recording) names the
// recording each stream plays. The stream whose recording is as long as the game says WKTT's current track is
// gets ViceWave's music written over its decoded sound before the game places it in the world, so distance,
// the car's cabin and the game's radio volume apply as they do to any station.
#include <algorithm>
#include <array>
#include <cmath>
#include <atomic>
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

// ---- the packet index ----------------------------------------------------------------------------------------
inline std::vector<std::pair<uint64_t, uint32_t>> index;       // sorted by key
inline std::unordered_map<uint32_t, uint32_t> packetsOf;       // recording -> packets it has in the index
constexpr uint32_t showPackets = 15000;
inline std::vector<uint32_t> showRecordings;                   // recordings long enough to be a show

inline bool loadIndex(const std::wstring& file) {
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, file.c_str(), L"rb") || !fp) return false;
    std::unique_ptr<FILE, decltype(&fclose)> source(fp, fclose);
    char magic[8]{};
    uint32_t count = 0;
    if (fread(magic, 1, sizeof magic, fp) != sizeof magic || std::memcmp(magic, "LSIX\x01\0\0\0", 8) ||
        fread(&count, sizeof count, 1, fp) != 1 || !count || count > 8000000) return false;
    std::vector<unsigned char> raw(size_t(count) * 12);
    if (fread(raw.data(), 1, raw.size(), fp) != raw.size()) return false;
    std::vector<std::pair<uint64_t, uint32_t>> entries(count);
    std::unordered_map<uint32_t, uint32_t> counts;
    for (uint32_t i = 0; i < count; ++i) {
        std::memcpy(&entries[i].first, &raw[size_t(i) * 12], 8);
        std::memcpy(&entries[i].second, &raw[size_t(i) * 12 + 8], 4);
        ++counts[entries[i].second];
    }
    std::sort(entries.begin(), entries.end());
    // WKTT carries the Vault's 84-minute show (5014.1 s). The index samples every 8th packet after the first 64,
    // so Vault is ~31,394 pairs (recording 1731). The two other long shows belong to other stations: WWFM
    // (~45,254 pairs, ~7232 s) and On-U (~18,835 pairs, ~3005 s). Pick the single recording in Vault's band.
    constexpr uint32_t vaultMinPairs = 25000, vaultMaxPairs = 38000, vaultTargetPairs = 31394;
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

// ---- what plays where --------------------------------------------------------------------------------------
// The game's length for WKTT's current track (seconds), set from the script thread every tick.
inline std::atomic<float> trackLength{0.f};
inline std::atomic<bool> published{false}, playing{false}, fromApp{false};
inline std::atomic<uint32_t> carrierRecording{0};
inline std::atomic<unsigned long long> shortFrames{0};   // music frames the source had no samples for yet
inline std::atomic<int> gain{100};
inline std::atomic<ULONGLONG> lastCarrier{0};
inline std::atomic<unsigned long long> replacedFrames{0}, musicFrames{0};
// For the log: the recording last taken as WKTT's, its length from the index, and the game's length then.
inline std::atomic<float> carrierEstimate{0.f}, carrierGameLength{0.f};
inline std::atomic<unsigned> carrierStreams{0};
// Diagnostics: every compressed radio packet seen, those found in the index, and the last recording found.
inline std::atomic<unsigned long long> packetsSeen{0}, packetsMatched{0}, sequenceFollows{0};
inline std::atomic<void*> carrierConnection{nullptr};
inline std::atomic<unsigned long long> siblingMatches{0};
inline std::atomic<uint32_t> siblingRecording{0}, siblingStream{0}, carrierStreamId{0};
inline std::atomic<uint32_t> lastMatch{0}, lastMatchPackets{0}, lastFrames{0}, lastInLen{0};
inline std::atomic<ULONGLONG> carrierActivatedAt{0};
constexpr ULONGLONG companionWindow = 700;   // ms between the carrier's start and a layer started with it
inline std::atomic<unsigned long long> companionFrames{0};
inline std::atomic<uint32_t> companionStream{0}, companionRec{0}, companionDiff{0};
inline std::atomic<float> companionPeak{0.f};   // loudest the silenced layer was, since the last log line
inline std::atomic<unsigned long long> nonStereoCarrier{0};
inline std::atomic<uint32_t> carrierLastCh{0}, nearStreamId{0}, nearStreamCh{0}, nearStreamRec{0};
inline std::atomic<float> nearStreamPeak{0.f};

// One receiver plays the music (the one heard first); a second radio on WKTT stays quiet rather than taking every
// other block of it. All of this is touched only under musicLock, so overlapping decoder calls can't mix state.
inline SRWLOCK musicLock = SRWLOCK_INIT;
inline void* primaryConnection = nullptr;
inline uint32_t primaryStream = 0;
inline ULONGLONG primaryAt = 0;
inline unsigned phase = 0;
inline float lastLeft = 0, lastRight = 0, fade = 0, limGain = 1.f;
inline std::atomic<float> musicPeak{0}, showPeak{0};             // loudest music sample written since the last read, 0..1
inline std::atomic<uint32_t> largestRequest{0};     // largest single decoder request, in frames

struct Stream {
    uint32_t previous = 0, sequence = 0;
    bool seen = false;
    bool carrier = false;
    uint32_t recording = 0, matches = 0;
    ULONGLONG activatedAt = 0;
};
inline SRWLOCK streamsLock = SRWLOCK_INIT;
inline std::unordered_map<uint64_t, Stream> streams;
inline uint64_t keyOf(void* connection, uint32_t stream) {
    return uint64_t(reinterpret_cast<uintptr_t>(connection)) * 0x9E3779B97F4A7C15ull ^ stream;
}

// WKTT carries the Vault's long show (recording 1731). Every 64-bit CRC pair in the index is unique across all
// 1.62M entries, so a single match identifies the stream immediately without leaking ~0.5 s of raw Vault audio.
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

inline HRESULT WINAPI queued(void* connection, const uint8_t* command, uint32_t* total) {
    const Enqueue next = originalEnqueue;
    uint8_t c[64];
    if (!command || !copyFrom(c, command, sizeof c)) return next(connection, command, total);
    uint32_t kind = 0, stream = 0, sequence = 0;
    std::memcpy(&kind, c, 4);
    std::memcpy(&stream, c + 4, 4);
    std::memcpy(&sequence, c + 8, 4);
    if (kind == kActivate) {
        const auto now = GetTickCount64();
        AcquireSRWLockExclusive(&streamsLock);
        Stream& s = streams[keyOf(connection, stream)];
        s = Stream{};
        s.activatedAt = now;
        ReleaseSRWLockExclusive(&streamsLock);
    } else if (kind == kDeactivate) {
        AcquireSRWLockExclusive(&streamsLock);
        streams.erase(keyOf(connection, stream));
        ReleaseSRWLockExclusive(&streamsLock);
        AcquireSRWLockExclusive(&musicLock);
        if (primaryConnection == connection && primaryStream == stream) {
            primaryConnection = nullptr;
            primaryStream = 0;
            primaryAt = 0;
            lastLeft = lastRight = fade = 0;
            limGain = 1.f;
        }
        ReleaseSRWLockExclusive(&musicLock);
    } else if (kind == kProcess && !index.empty()) {
        uint32_t frames = 0, inLen = 0;
        uintptr_t in = 0;
        std::memcpy(&frames, c + cmdFrames, 4);
        std::memcpy(&inLen, c + cmdInLen, 4);
        std::memcpy(&in, c + cmdIn, 8);
        unsigned char packet[4096];
        if (inLen >= 4 && inLen <= sizeof packet && copyFrom(packet, reinterpret_cast<const void*>(in), inLen)) {
            const uint32_t current = fingerprint(packet, inLen);
            ++packetsSeen;
            lastFrames = frames;
            lastInLen = inLen;
            const auto now = GetTickCount64();
            AcquireSRWLockExclusive(&streamsLock);
            if (streams.size() > 4096)   // never grows without bound; the carrier keeps its place
                for (auto it = streams.begin(); it != streams.end();) it = it->second.carrier ? std::next(it) : streams.erase(it);
            Stream& s = streams[keyOf(connection, stream)];
            if (!s.activatedAt) s.activatedAt = now;
            // (The command's sequence number counts across the whole connection, not per stream, so it can't
            // tell whether two packets of one stream follow each other: every pair is looked up.)
            if (s.seen && sequence == s.sequence + 1) ++sequenceFollows;
            if (s.seen && !s.carrier) {
                const uint32_t recording = recordingOf(uint64_t(s.previous) << 32 | current);
                if (recording && connection == carrierConnection.load(std::memory_order_relaxed)) {
                    // Another stream on the carrier's connection: is WKTT playing something else beside the show?
                    ++siblingMatches;
                    siblingRecording = recording;
                    siblingStream = stream;
                }
                if (recording) {
                    ++packetsMatched;
                    lastMatch = recording;
                    const auto counted = packetsOf.find(recording);
                    lastMatchPackets = counted == packetsOf.end() ? 0 : counted->second;
                }
                // The index holds every 8th packet pair after the first 64, so misses in between are normal:
                // only a different recording starts the count again.
                if (recording) {
                    if (recording == s.recording) ++s.matches;
                    else { s.recording = recording; s.matches = 1; }
                }
                if (s.matches >= matchesNeeded && isShow(recording)) {
                    s.carrier = true;
                    carrierConnection = connection;
                    carrierStreamId = stream;
                    carrierActivatedAt = s.activatedAt;
                    noteCarrier(recording, frames);
                    ++carrierStreams;
                }
            }
            s.previous = current;
            s.sequence = sequence;
            s.seen = true;
            ReleaseSRWLockExclusive(&streamsLock);
        }
    }
    return next(connection, command, total);
}

// ---- your music over the decoded sound --------------------------------------------------------------------
inline bool writablePcm(const Result& result) {
    MEMORY_BASIC_INFORMATION memory{};
    if (!VirtualQuery(result.output, &memory, sizeof memory) || memory.State != MEM_COMMIT ||
        memory.Protect & PAGE_GUARD || !(memory.Protect & (PAGE_READWRITE | PAGE_WRITECOPY))) return false;
    const auto offset = reinterpret_cast<uintptr_t>(result.output) - reinterpret_cast<uintptr_t>(memory.BaseAddress);
    return offset <= memory.RegionSize && result.outputBytes <= memory.RegionSize - offset;
}

inline HRESULT WINAPI decoded(void* connection, Result* address) {
    const HRESULT status = originalDequeue(connection, address);
    if (status != S_OK || !published.load(std::memory_order_relaxed) || !address) return status;
    Result result{};
    if (!copyFrom(&result, address, sizeof result) || result.kind != kProcess || result.error != S_OK ||
        !result.frames || result.frames > 5760 || !result.output) return status;
    const uint32_t frameBytes = result.outputBytes / result.frames;
    const uint32_t ch = frameBytes / 4;
    if (ch < 1 || ch > 8 || result.outputBytes != result.frames * ch * 4) return status;
    AcquireSRWLockShared(&streamsLock);
    const auto it = streams.find(keyOf(connection, result.stream));
    const bool known = it != streams.end();
    const bool carrier = known && it->second.carrier;
    const uint32_t rec = known ? it->second.recording : 0;
    const ULONGLONG actAt = known ? it->second.activatedAt : 0;
    ReleaseSRWLockShared(&streamsLock);
    if (!carrier) {
        // A stream the game started together with Vice Spotify's own (within companionWindow ms, on the same
        // connection) is a second layer of the carried show, the bass heard under the music and on its own when
        // the music is paused. It gets silence too. Logged, so the window can be tuned.
        {
            const auto cat = carrierActivatedAt.load(std::memory_order_relaxed);
            if (cat && actAt && connection == carrierConnection.load(std::memory_order_relaxed)) {
                const auto diff = actAt > cat ? actAt - cat : cat - actAt;
                if (diff <= companionWindow && writablePcm(result)) {
                    thread_local std::vector<float> layer;
                    const size_t samples = size_t(result.frames) * ch;
                    layer.resize(samples);
                    float p = 0.f;
                    if (copyFrom(layer.data(), result.output, result.outputBytes))
                        for (size_t i = 0; i < samples; ++i) p = (std::max)(p, std::fabs(layer[i]));
                    std::fill(layer.begin(), layer.end(), 0.f);
                    if (copyTo(result.output, layer.data(), result.outputBytes)) {
                        companionFrames += result.frames;
                        companionStream = result.stream;
                        companionRec = rec;
                        companionDiff = static_cast<uint32_t>(diff);
                        if (p > companionPeak.load(std::memory_order_relaxed)) companionPeak = p;
                    }
                    return status;
                }
            }
        }
        // Companion-stream check: if another stream activated near the carrier on the same connection, note its
        // channel layout and peak (throttled) so any background bass layer shows up in the log.
        const auto cat = carrierActivatedAt.load(std::memory_order_relaxed);
        if (cat && actAt && connection == carrierConnection.load(std::memory_order_relaxed)) {
            const auto diff = actAt > cat ? actAt - cat : cat - actAt;
            if (diff <= 2000) {
                static std::atomic<ULONGLONG> nextProbe{0};
                const auto now = GetTickCount64();
                auto due = nextProbe.load(std::memory_order_relaxed);
                if (now >= due && nextProbe.compare_exchange_strong(due, now + 200, std::memory_order_relaxed)) {
                    thread_local std::vector<float> probe;
                    const size_t samples = size_t(result.frames) * ch;
                    probe.resize(samples);
                    float p = 0.f;
                    if (copyFrom(probe.data(), result.output, result.outputBytes))
                        for (size_t i = 0; i < samples; ++i) p = (std::max)(p, std::fabs(probe[i]));
                    if (p > nearStreamPeak.load(std::memory_order_relaxed)) {
                        nearStreamPeak = p;
                        nearStreamId = result.stream;
                        nearStreamCh = ch;
                        nearStreamRec = rec;
                    }
                }
            }
        }
        return status;
    }
    if (!writablePcm(result)) return status;
    carrierLastCh = ch;
    if (ch != 2) ++nonStereoCarrier;

    thread_local std::vector<float> pcm;
    thread_local float sourceF[5760 * 2];
    thread_local short sourceS[5760 * 2];
    const size_t totalSamples = size_t(result.frames) * ch;
    pcm.assign(totalSamples, 0.f);
    AcquireSRWLockExclusive(&musicLock);
    const auto now = GetTickCount64();
    const bool same = primaryConnection == connection && primaryStream == result.stream;
    if (!same && (!primaryConnection || now - primaryAt > 1500)) {
        primaryConnection = connection;
        primaryStream = result.stream;
        phase = 0;
        lastLeft = lastRight = fade = 0;
        limGain = 1.f;
    }
    const bool primary = primaryConnection == connection && primaryStream == result.stream;
    if (primary) primaryAt = now;
    if (result.frames > largestRequest.load(std::memory_order_relaxed)) largestRequest = result.frames;
    size_t music = 0;
    float peak = 0;
    if (primary) {
        // What the game itself would have played here, for comparing levels in the log.
        float original = 0;
        thread_local std::vector<float> game;
        game.resize(totalSamples);
        if (copyFrom(game.data(), result.output, result.outputBytes))
            for (size_t i = 0; i < totalSamples; ++i) original = (std::max)(original, std::fabs(game[i]));
        if (original > showPeak.load(std::memory_order_relaxed)) showPeak = original;
    }
    if (primary && playing.load(std::memory_order_relaxed)) {
        // Both sources run at the game's own 48 kHz, so samples go across one for one: no resampling.
        const size_t count = result.frames;
        const bool app = fromApp.load(std::memory_order_relaxed);
        size_t available = 0;
        if (app) available = spatial::readGame(sourceF, count);
        else {
            player::preferGameOutput(true);
            for (int attempt = 0; attempt < 200 && !available; ++attempt) {
                available = player::tryRead(sourceS, count);
                if (!available) YieldProcessor();
            }
        }
        if (available < count) shortFrames += count - available;
        music = available;
        // Match stock radio loudness without clipping: modest makeup (+1.9 dB app capture, +3.8 dB for -14 LUFS
        // leveled Local Files) through a stereo-linked peak-riding limiter at 0.96 ceiling, then Radio Volume.
        const float makeup = app ? 1.25f : 1.55f;
        const float vol = gain.load(std::memory_order_relaxed) / 100.f;
        constexpr float kCeiling = 0.96f;
        constexpr float kLimRelease = 0.000104f;   // ~200 ms time constant at 48 kHz
        for (uint32_t i = 0; i < result.frames; ++i) {
            const bool have = i < available;
            if (have) {
                const float inL = app ? sourceF[2 * i] : sourceS[2 * i] / 32768.f;
                const float inR = app ? sourceF[2 * i + 1] : sourceS[2 * i + 1] / 32768.f;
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
            const float l = lastLeft * vol * fade;
            const float r = lastRight * vol * fade;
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
    }
    ReleaseSRWLockExclusive(&musicLock);
    if (copyTo(result.output, pcm.data(), result.outputBytes)) {
        if (primary) lastCarrier = now;
        replacedFrames += result.frames;
        musicFrames += music;
        if (peak > musicPeak.load(std::memory_order_relaxed)) musicPeak = peak;
    }
    return status;
}

inline bool active() {
    const auto at = lastCarrier.load(std::memory_order_relaxed);
    return at && GetTickCount64() - at < 900;
}

// app: the music comes from the captured app (Spotify, Spotifast, any app) instead of Local Files.
inline void set(bool hasCarrier, bool wanted, int volume, bool app = false) {
    if (!hasCarrier || app) player::preferGameOutput(false);
    if (!hasCarrier || !wanted || !app) spatial::feedGame(false, false);   // every stop path ends the app feed
    if (!hasCarrier) lastCarrier = 0;
    fromApp = app;
    gain = std::clamp(volume, 0, 100);
    playing = wanted;
    published = hasCarrier;
}

// Puts `replacement` into an import slot. `original` is published before the slot changes, so a call that
// lands on the hook at once always has somewhere to go.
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

// Loads the index and takes both decoder slots. The add-on stays loaded for the game's lifetime (pinned).
inline bool attach(const std::wstring& indexFile) {
    if (hooked) return true;
    const auto base = reinterpret_cast<uintptr_t>(getGameBase());
    if (!wktt::supported(base) || !loadIndex(indexFile)) return false;
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(&decoded), &self)) return false;
    // Enqueue first: until it runs nothing is recognized, so the dequeue side does nothing either.
    if (!swapSlot(base + enqueueSlot, reinterpret_cast<void*>(&queued), originalEnqueue)) return false;
    if (!swapSlot(base + dequeueSlot, reinterpret_cast<void*>(&decoded), originalDequeue)) {
        restoreSlot(base + enqueueSlot, reinterpret_cast<void*>(&queued), reinterpret_cast<void*>(originalEnqueue));
        return false;
    }
    hooked = true;
    return true;
}

} // namespace game_radio
