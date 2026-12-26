#pragma once

// Audio/UI signals for the 1.0.2.1 radio receivers. The widget observer passes
// every update through to the game and fills the WKTT labels through its text setter.
#include <atomic>
#include <intrin.h>

namespace native_listening {

enum class Channel : unsigned char { Unknown, Wktt, Other };
enum class Power : unsigned char { Unknown, Off, On };

inline constexpr uintptr_t textVtable = 0x61a2c90, updateRva = 0x22b8850;
inline constexpr uintptr_t uiReturn = 0x2a2239a, powerQuery = 0x4c083b0, setterRva = 0xb84d20;
inline constexpr char brand[] = "Vice Spotify";
inline constexpr uint32_t radioPage = 0x2c790e9c, stationLabel = 0xf73ec61a;
inline constexpr uint32_t songLabel = 0x9809dd82, artistLabel = 0x9cd9cb41, artistLabelAlt = 0x37ed7580;
inline constexpr uint32_t rawText = 0x6844ca32, displayText = 0xb5a7cd47;
inline constexpr uint32_t styleProperty = 0xb90f95b4, poweredOffStyle = 0x44fe7615;

using Update = void (*)(uintptr_t, const uint32_t*);
using SetRaw = void (*)(uintptr_t, const char*);
inline uintptr_t image = 0;
inline Update original = nullptr;
inline SetRaw setRaw = nullptr;
inline thread_local bool settingText = false;
inline bool hooked = false, powerAvailable = false, vehicleReceiver = false, vehiclePredicate = false;
inline constexpr uintptr_t vehicleRadioCanPlay = 0x51235f0;
inline constexpr uintptr_t resolveRadioEntity = 0x350170, resolveEntityReceiver = 0x1be5130;
inline std::atomic<uint64_t> uiAt{0};   // last radio wheel text update: the wheel is open
inline std::atomic<bool> enabled{false};
inline std::atomic<bool> extraStation{false};   // ViceWave has a station of its own: WKTT is just another one
inline std::atomic<Channel> channel{Channel::Unknown};
inline std::atomic<Power> power{Power::Unknown};
inline std::atomic<unsigned> volume{100};
inline std::atomic<uint64_t> tuneAt{0};
inline std::atomic<uint32_t> otherLabelKey{0};
inline std::atomic<uintptr_t> otherCaller{0};
// Diagnostics: every radio-page text label seen while Vice Spotify is selected (name hash, text, where from), so
// the lines the game fills from the carried show can be found.
struct SeenLabel { uint32_t name; uint32_t from; char text[48]; };
inline SRWLOCK seenLock = SRWLOCK_INIT;
inline SeenLabel seen[48]{};
inline std::atomic<unsigned> seenCount{0};
inline void noteLabel(uint32_t name, uintptr_t from, const char* text) {
    if (!*text || !TryAcquireSRWLockExclusive(&seenLock)) return;
    const unsigned count = seenCount.load(std::memory_order_relaxed);
    bool known = false;
    for (unsigned i = 0; i < count && !known; ++i) known = seen[i].name == name && std::strncmp(seen[i].text, text, 47) == 0;
    if (!known && count < sizeof(seen) / sizeof(seen[0])) {
        seen[count].name = name;
        seen[count].from = static_cast<uint32_t>(from);
        size_t n = 0;
        while (text[n] && n < 47) { seen[count].text[n] = text[n]; ++n; }
        seen[count].text[n] = 0;
        seenCount.store(count + 1, std::memory_order_release);
    }
    ReleaseSRWLockExclusive(&seenLock);
}   // diagnostics: where else the song line was set from (image offset)   // diagnostics: a non-text property that changed the song line

struct WheelTrack {
    char title[96]{};
    char artist[96]{};
};

inline SRWLOCK trackLock = SRWLOCK_INIT;
inline WheelTrack wheelTrack;
inline char stationName[96] = "Vice Spotify";
inline char previousStationName[96] = "Vice Spotify";
inline std::atomic<bool> showTrack{true};
inline std::atomic<bool> overlayTrack{false};
inline std::atomic<uint32_t> trackVersion{0}, appliedVersion{0};
inline std::atomic<DWORD> uiThreadId{0};

inline void copyLabel(char (&out)[96], const char* text) {
    size_t size = 0;
    while (text[size] && size < sizeof(out) - 1) ++size;
    while (size && (static_cast<unsigned char>(text[size]) & 0xC0) == 0x80) --size;
    for (size_t i = 0; i < size; ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        out[i] = c < 32 || c == 127 ? ' ' : c == '~' ? '-' : text[i];
    }
    out[size] = 0;
}

inline void publishTrack(const char* title, const char* artist) {
    WheelTrack next{};
    copyLabel(next.title, title);
    copyLabel(next.artist, artist);
    bool changed = false;
    AcquireSRWLockExclusive(&trackLock);
    if (std::strcmp(wheelTrack.title, next.title) != 0 || std::strcmp(wheelTrack.artist, next.artist) != 0) {
        wheelTrack = next;
        changed = true;
    }
    ReleaseSRWLockExclusive(&trackLock);
    if (changed) trackVersion.fetch_add(1, std::memory_order_release);
}

inline void publishStationName(const char* name) {
    char cleaned[96]{};
    copyLabel(cleaned, *name ? name : brand);
    AcquireSRWLockExclusive(&trackLock);
    if (_stricmp(cleaned, stationName) != 0) {
        std::memcpy(previousStationName, stationName, sizeof stationName);
        std::memcpy(stationName, cleaned, sizeof stationName);
    }
    ReleaseSRWLockExclusive(&trackLock);
}

inline std::atomic<uintptr_t> songWidget{0}, artistWidget{0}, artistAltWidget{0};
inline void observe(bool active) {
    if (enabled.exchange(active) && !active) {
        songWidget = 0;
        artistWidget = 0;
        artistAltWidget = 0;
        channel = Channel::Unknown;
        power = Power::Unknown;
        volume = 100;
        tuneAt = 0;
    }
}

inline bool textAt(uintptr_t widget, char (&text)[96]) {
    text[0] = 0;
    uintptr_t address = 0;
    if (!wktt::read(widget + 0x190, address) || !address) return false;
    const size_t toPageEnd = 4096u - static_cast<size_t>(address & 4095u);
    const size_t first = toPageEnd < sizeof(text) ? toPageEnd : sizeof(text);
    SIZE_T got = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address), text, first, &got) || !got) {
        text[0] = 0;
        return false;
    }
    if (std::memchr(text, 0, got)) {
        text[sizeof(text) - 1] = 0;
        return true;
    }
    if (got == first && first < sizeof(text)) {
        SIZE_T got2 = 0;
        if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address + first), text + first, sizeof(text) - first, &got2) &&
            got2 && std::memchr(text + first, 0, got2)) {
            text[sizeof(text) - 1] = 0;
            return true;
        }
    }
    text[0] = 0;
    return false;
}

inline bool radioText(uintptr_t widget, uint32_t& name) {
    uintptr_t table = 0;
    uint32_t scope = 0;
    return wktt::read(widget, table) && table == image + textVtable &&
        wktt::read(widget + 0x80, scope) && scope == radioPage &&
        wktt::read(widget + 0x134, name);
}

// Every label the WKTT slot can show: ours, older Spotify Radio / ViceWave names, and the
// stock WKTT entries across the game's localization tables (list verified by ViceWave).
inline bool stockWktt(const char* label) {
    if (extraStation.load(std::memory_order_relaxed)) return false;
    constexpr const char* labels[]{
        "WKTT", "NSLV", "WKTT (Sabemos la verdad)", "~fo|FontName=$font7~WKTT~fo~",
        u8"\u6d1e\u82e5\u89c2\u706b", u8"\u771f\u76f8\u5927\u63ed\u79d8",
        "Spotify Radio", "ViceWave Radio",
    };
    for (const auto* l : labels) if (_stricmp(label, l) == 0) return true;
    return false;
}

inline Channel station(const char* label) {
    if (!*label) return Channel::Unknown;
    if (_stricmp(label, brand) == 0 || stockWktt(label)) return Channel::Wktt;
    if (!TryAcquireSRWLockShared(&trackLock)) return Channel::Unknown;
    const bool own = _stricmp(label, stationName) == 0 || _stricmp(label, previousStationName) == 0;
    ReleaseSRWLockShared(&trackLock);
    return own ? Channel::Wktt : Channel::Other;
}

inline void action(const char* text) {
    if (channel != Channel::Wktt) return;
    if (_stricmp(text, "Turn On") == 0 || _stricmp(text, "Encender") == 0) power = Power::Off;
    else if (_stricmp(text, "Turn Off") == 0 || _stricmp(text, "Apagar") == 0) power = Power::On;
    else {
        const auto* name = std::strstr(text, "Volume ");
        if (!name) return;
        name += 7;
        if (_stricmp(name, "Low") == 0) volume = 30;
        else if (_stricmp(name, "Medium") == 0) volume = 60;
        else if (_stricmp(name, "High") == 0 || _stricmp(name, "Loud") == 0) volume = 100;
    }
}

inline void setLabelSafe(uintptr_t widget, const char* label) {
    __try {
        settingText = true;
        setRaw(widget, label);
        settingText = false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        settingText = false;
    }
}

inline void setLabel(uintptr_t widget, const char* label) {
    setLabelSafe(widget, label);
}

// Our track on one of the song/artist lines (or nothing, with the seek strip showing it). A real station's line holds
// a text ID at +0x198 and no string, so it reads as "" while the game draws a song name: setting our text clears it.
inline void showOurTrack(uintptr_t widget, uint32_t name) {
    if (!setRaw || !widget || channel != Channel::Wktt || power == Power::Off) return;
    if (!TryAcquireSRWLockShared(&trackLock)) return;
    const WheelTrack current = wheelTrack;
    ReleaseSRWLockShared(&trackLock);
    const bool show = showTrack.load(std::memory_order_relaxed) && !overlayTrack.load(std::memory_order_relaxed);
    const char* label = show ? (name == songLabel ? current.title : current.artist) : "";
    char shown[96]{};
    textAt(widget, shown);
    uint32_t textId = 0;
    wktt::read(widget + 0x198, textId);
    if (std::strcmp(shown, label) != 0 || textId) setLabel(widget, label);
}
// The same, for a line kept from an earlier update: only if it is still that line.
inline void refreshLine(std::atomic<uintptr_t>& kept, uint32_t expect) {
    uint32_t name = 0;
    const uintptr_t widget = kept.load(std::memory_order_relaxed);
    if (widget && radioText(widget, name) && name == expect) showOurTrack(widget, name);
}

// Refreshes the game's original Scaleform radio-wheel song & artist widgets in place while the wheel stays open
// (handles manual B/X track skips and automatic track advances without closing and reopening the wheel).
inline void refreshLiveTrack(bool force = false) {
    if (!enabled.load(std::memory_order_relaxed) || !setRaw || channel != Channel::Wktt || power == Power::Off) return;
    const DWORD tid = uiThreadId.load(std::memory_order_relaxed);
    if (!tid || tid != GetCurrentThreadId()) return;
    const uint32_t ver = trackVersion.load(std::memory_order_acquire);
    if (!force && ver == appliedVersion.load(std::memory_order_relaxed)) return;
    refreshLine(songWidget, songLabel);
    refreshLine(artistWidget, artistLabel);
    refreshLine(artistAltWidget, artistLabelAlt);
    appliedVersion.store(ver, std::memory_order_relaxed);
}

inline void textUpdate(uintptr_t widget, const uint32_t* property) {
    if (settingText) { original(widget, property); return; }
    uint32_t name = 0;
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    const bool fromWheel = caller == image + uiReturn;
    const bool radio = enabled.load(std::memory_order_relaxed) && property && radioText(widget, name);
    // The song and artist lines also change from other places in the game: with Game Mixer on, Vice Spotify
    // carries a real show, and its track names arrive from the station's own update, not the wheel's. Those
    // count too, for these two lines only.
    const bool songLine = radio && (name == songLabel || name == artistLabel || name == artistLabelAlt);
    if (radio) uiThreadId.store(GetCurrentThreadId(), std::memory_order_relaxed);
    if (radio && name == songLabel) songWidget = widget;
    if (radio && name == artistLabel) artistWidget = widget;
    if (radio && name == artistLabelAlt) artistAltWidget = widget;
    const bool record = radio && channel == Channel::Wktt;
    const bool relevant = radio && (fromWheel || songLine);
    if (songLine && !fromWheel) otherCaller = caller - image;
    const uint32_t key = relevant ? *property : 0;
    char before[96]{};
    if (key == rawText || key == displayText) textAt(widget, before);
    original(widget, property);
    if (record && (*property == rawText || *property == displayText)) {
        char now[96]{};
        uint32_t textId = 0;
        if (textAt(widget, now) && *now) noteLabel(name, caller - image, now);
        else if (wktt::read(widget + 0x198, textId) && textId) {
            snprintf(now, sizeof now, "text ID %08X", textId);
            noteLabel(name, caller - image, now);
        }
    }
    if (!relevant || !enabled.load(std::memory_order_relaxed)) return;
    uint32_t afterName = 0;
    if (!radioText(widget, afterName) || afterName != name) return;
    if (fromWheel) uiAt = GetTickCount64();   // the wheel is open (the station's own updates don't say so)
    if (name == songLabel && key == styleProperty && channel == Channel::Wktt) {
        uint32_t style = 0;
        if (wktt::read(widget + 0x12c, style)) {
            const Power was = power.exchange(style == poweredOffStyle ? Power::Off : Power::On);
            if (was == Power::Off && power == Power::On) {
                refreshLine(songWidget, songLabel);
                refreshLine(artistWidget, artistLabel);
                refreshLine(artistAltWidget, artistLabelAlt);
            }
        }
        return;
    }
    // The song and artist lines: with Game Mixer on, Vice Spotify carries a real show, and the game fills these
    // with the show's own track names through properties other than the text ones. Ours go back in after any of
    // them.
    if (songLine && key != rawText && key != displayText) {
        if (!setRaw || channel != Channel::Wktt || power == Power::Off) return;
        char shown[96]{};
        textAt(widget, shown);
        if (!TryAcquireSRWLockShared(&trackLock)) return;
        const WheelTrack current = wheelTrack;
        ReleaseSRWLockShared(&trackLock);
        const bool show = showTrack.load(std::memory_order_relaxed) && !overlayTrack.load(std::memory_order_relaxed);
        const char* label = show ? (name == songLabel ? current.title : current.artist) : "";
        uint32_t textId = 0;
        wktt::read(widget + 0x198, textId);
        if (std::strcmp(shown, label) != 0 || textId) { otherLabelKey = key; setLabel(widget, label); }
        return;
    }
    if (key != rawText && key != displayText) return;
    char after[96]{};
    textAt(widget, after);
    if (name == stationLabel) {
        auto selected = station(after);
        if (selected == Channel::Unknown) selected = station(before);
        if (selected == Channel::Unknown) return;
        if (channel.exchange(selected) != selected) {
            power = Power::Unknown;
            volume = 100;
        }
        if (selected == Channel::Wktt) {
            tuneAt = GetTickCount64();
            if (setRaw && TryAcquireSRWLockShared(&trackLock)) {
                char name[96];
                std::memcpy(name, stationName, sizeof name);
                ReleaseSRWLockShared(&trackLock);
                if (*after && _stricmp(after, name) != 0) setLabel(widget, name);
            }
            // The song lines were updated before the station name this time round, while another station still
            // counted as selected: put our track on them now, before the game's names get drawn.
            refreshLine(songWidget, songLabel);
            refreshLine(artistWidget, artistLabel);
            refreshLine(artistAltWidget, artistLabelAlt);
            appliedVersion.store(trackVersion.load(std::memory_order_relaxed), std::memory_order_relaxed);
        }
    } else if (songLine) {
        if (!setRaw || channel != Channel::Wktt || power == Power::Off)
            return;
        if (!TryAcquireSRWLockShared(&trackLock)) return;
        const WheelTrack current = wheelTrack;
        ReleaseSRWLockShared(&trackLock);
        const bool show = showTrack.load(std::memory_order_relaxed) && !overlayTrack.load(std::memory_order_relaxed);
        const char* label = show ? (name == songLabel ? current.title : current.artist) : "";
        // A real station's song line holds a text ID at +0x198 and an empty string at +0x190, so it reads as ""
        // here while the game draws the song name. Setting our text clears the ID too.
        uint32_t textId = 0;
        wktt::read(widget + 0x198, textId);
        if ((std::strcmp(after, label) != 0 && (*label || *after)) || textId) setLabel(widget, label);
    } else {
        const Power was = power.load();
        action(before);
        action(after);
        if (was == Power::Off && power == Power::On) {
            refreshLine(songWidget, songLabel);
            refreshLine(artistWidget, artistLabel);
            refreshLine(artistAltWidget, artistLabelAlt);
        }
        if (channel == Channel::Wktt && power != Power::Off) {
            const uint32_t ver = trackVersion.load(std::memory_order_acquire);
            if (ver != appliedVersion.load(std::memory_order_relaxed)) {
                refreshLine(songWidget, songLabel);
                refreshLine(artistWidget, artistLabel);
                refreshLine(artistAltWidget, artistLabelAlt);
                appliedVersion.store(ver, std::memory_order_relaxed);
            }
        }
    }
}

// Whether that code belongs to a ViceWave loaded before this one in the same game session.
inline bool earlierCopy(uintptr_t code) {
    HMODULE owner = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(code), &owner)) return false;
    wchar_t path[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(owner, path, MAX_PATH);
    if (!length || length >= MAX_PATH) return false;
    const wchar_t* slash = wcsrchr(path, L'\\');
    const wchar_t* name = slash ? slash + 1 : path;
    return _wcsicmp(name, L"SpotifyRadio.asi") == 0 || _wcsicmp(name, L"ViceWaveStandalone.asi") == 0;
}

inline bool attach() {
    if (hooked) return true;
    const auto base = reinterpret_cast<uintptr_t>(getGameBase());
    constexpr uint8_t returnSite[]{0xff,0x90,0x68,0x01,0,0};
    constexpr uint8_t updater[]{0x56,0x48,0x83,0xec,0x30,0x8b,0x02,0x3d,0x31,0xca,0x44,0x68};
    constexpr uint8_t powerBytes[]{0x48,0x83,0xec,0x28,0x48,0x8b,0x05,0x3d,0x4a,0xf5,0x05};
    constexpr uint8_t receiverBytes[]{0x48,0x85,0xc0,0x74,0x08,0x8a,0x80,0xd7,0x03,0,0};
    if (!wktt::supported(base)) return false;
    if (!wktt::matches(base + uiReturn - sizeof(returnSite), returnSite) ||
        !wktt::matches(base + updateRva, updater)) return false;

    constexpr uint8_t setterBytes[]{0x56,0x48,0x83,0xec,0x20,0x48,0x89,0xce,0xe8,0x23,0x03,0,0};
    SetRaw candSetRaw = wktt::matches(base + setterRva, setterBytes) ? reinterpret_cast<SetRaw>(base + setterRva) : nullptr;
    const bool candPower = wktt::matches(base + powerQuery, powerBytes) &&
        wktt::matches(base + 0x4c083cd, receiverBytes);
    bool candVehicleReceiver = false;
    bool candVehiclePredicate = false;
    {   // Per-vehicle receiver lookups, the same ones ViceWave uses for its cabin and exterior radio.
        constexpr uint8_t entity[]{0x56,0x48,0x83,0xec,0x20,0xe8,0x56,0x71,0x0e,0x00};
        constexpr uint8_t receiver[]{0x0f,0xb6,0x41,0x30,0x49,0x89,0xc8,0x83,0xf8,0x02,0x75,0x08};
        constexpr uint8_t enabledRead[]{0x8a,0x80,0xd7,0x03,0,0};
        candVehicleReceiver = wktt::matches(base + resolveRadioEntity, entity) &&
            wktt::matches(base + resolveEntityReceiver, receiver) && wktt::matches(base + 0x4c083d2, enabledRead);
        // The stock "this car's radio can play" test: false once the engine is off.
        constexpr uint8_t predicate[]{0x56,0x57,0x48,0x83,0xec,0x28,0x48,0x85,0xc9,0x74,0x3f};
        candVehiclePredicate = candVehicleReceiver && wktt::matches(base + vehicleRadioCanPlay, predicate);
    }

    const uintptr_t address = base + textVtable + 0x168;
    uintptr_t entry = 0;
    // The game's own function, or an earlier copy of ViceWave's: a plugin reload leaves that one in memory, passing calls on.
    if (!wktt::read(address, entry) || (entry != base + updateRva && !earlierCopy(entry))) return false;
    HMODULE pinned = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(&textUpdate), &pinned)) return false;
    DWORD protection = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(address), sizeof(entry), PAGE_READWRITE, &protection)) return false;
    image = base;
    setRaw = candSetRaw;
    powerAvailable = candPower;
    vehicleReceiver = candVehicleReceiver;
    vehiclePredicate = candVehiclePredicate;
    original = reinterpret_cast<Update>(entry);
    hooked = InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(address),
        reinterpret_cast<void*>(&textUpdate), reinterpret_cast<void*>(entry)) == reinterpret_cast<void*>(entry);
    DWORD previous = 0;
    VirtualProtect(reinterpret_cast<void*>(address), sizeof(entry), protection, &previous);
    if (!hooked) {
        image = 0;
        setRaw = nullptr;
        powerAvailable = false;
        vehicleReceiver = false;
        vehiclePredicate = false;
    }
    return hooked;
}

// The radio in this vehicle: 1 on, 0 off, -1 unknown. handle is the 16-byte script entity.
inline int vehiclePowered(const void* handle) {
    if (!vehicleReceiver || !image) return -1;
    wktt::Lock guard(image);
    const auto entity = reinterpret_cast<uintptr_t (*)(const void*)>(image + resolveRadioEntity)(handle);
    if (!entity) return -1;
    const auto receiver = reinterpret_cast<uintptr_t (*)(uintptr_t)>(image + resolveEntityReceiver)(entity);
    uint8_t on = 0;
    if (!receiver || !wktt::read(receiver + 0x3d7, on)) return -1;
    return on == 1 ? 1 : 0;
}

// Whether a parked car's radio can still be heard (engine running): 1, 0, or -1 unknown.
inline int vehicleCanPlay(const void* handle) {
    if (!vehiclePredicate || !image) return -1;
    wktt::Lock guard(image);
    const auto entity = reinterpret_cast<uintptr_t (*)(const void*)>(image + resolveRadioEntity)(handle);
    if (!entity) return -1;
    return reinterpret_cast<uint8_t (*)(uintptr_t)>(image + vehicleRadioCanPlay)(entity) ? 1 : 0;
}

// The player's own receiver: the Clef headphones on foot. Not the car radio.
inline bool headsetPowered() {
    if (!powerAvailable) return true;
    wktt::Lock guard(image);
    return reinterpret_cast<uint8_t (*)()>(image + powerQuery)() != 0;
}

// The radio of the headphones on your character, set the way the game's own on/off button sets it: these settings at the
// player's own priority, in place of what was asked before, so the radio wheel changes them like any other choice.
// Build 1.0.2.1: the settings' defaults, the routine that applies them, and the lookup of the player's own receiver.
inline constexpr uintptr_t settingsDefaults = 0x14e4890, settingsApply = 0x14e4fc0, playerReceiver = 0x4fd45b0;
inline bool headsetTunable() {
    static const bool found = [] {
        constexpr uint8_t defaults[]{0xc5,0xf8,0x28,0x0d,0x98,0x73,0xc7,0x04,0xc5,0xf8,0x57,0xc0,0x48,0xc7,0x41,0x20};
        constexpr uint8_t apply[]{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x08,0x01,0,0,0x49,0x89,0xcd,0x8b,0x4a,0x24};
        constexpr uint8_t lookup[]{0x4c,0x8b,0x05,0x81,0x28,0xb8,0x05,0xe9,0x64,0,0,0};
        const auto base = reinterpret_cast<uintptr_t>(getGameBase());
        return wktt::supported(base) && wktt::matches(base + settingsDefaults, defaults) &&
            wktt::matches(base + settingsApply, apply) && wktt::matches(base + playerReceiver, lookup);
    }();
    return found;
}
enum class Headset { None, Asked, On };   // no headphones radio; asked for it just now; it plays that station already
// station: the game's object for it, or 0 to switch the headphones off.
inline Headset tuneHeadset(uintptr_t station) {
    if (!headsetTunable()) return Headset::None;
    const auto base = reinterpret_cast<uintptr_t>(getGameBase());
    uintptr_t manager = 0, receivers = 0, playing = 0, radio = 0;
    uint32_t capacity = 0;
    if (!wktt::read(base + wktt::managerGlobal, manager) || !manager || !wktt::read(manager + 0xfa0, capacity) ||
        !wktt::read(manager + 0xfa8, receivers) || !capacity || !receivers) return Headset::None;
    {
        wktt::Lock guard(base);
        radio = reinterpret_cast<uintptr_t (*)(uint32_t, uintptr_t)>(base + playerReceiver)(capacity, receivers);
    }   // the game applies settings from its scripts without this lock, and so does this
    uint8_t on = 0;
    if (!radio || !wktt::read(radio + 0x3d7, on) || !wktt::read(radio + 0x1c0, playing)) return Headset::None;
    if (station ? on == 1 && playing == station : on == 0) return Headset::On;
    alignas(32) uint8_t settings[0x60]{};
    reinterpret_cast<void (*)(void*)>(base + settingsDefaults)(settings);
    const uint32_t state = station ? 1u : 2u, priority = 4;   // 1 on, 2 off
    std::memcpy(settings, &station, 8);
    std::memcpy(settings + 0x20, &state, 4);
    std::memcpy(settings + 0x24, &state, 4);
    std::memcpy(settings + 0x28, &priority, 4);
    settings[0x38] |= 0x40;                                   // in place of the earlier choice
    reinterpret_cast<uint8_t (*)(uintptr_t, void*)>(base + settingsApply)(radio, settings);
    return Headset::Asked;
}

} // namespace native_listening
