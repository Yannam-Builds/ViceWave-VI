#pragma once

// Audio/UI signals for the 1.0.2.1 radio receivers. The widget observer passes
// every update through to the game. The one edit: the WKTT station label is set to
// "Vice Spotify" through the game's own text setter, as ViceWave does.
#include <atomic>
#include <intrin.h>

namespace native_listening {

enum class Channel : unsigned char { Unknown, Wktt, Other };
enum class Power : unsigned char { Unknown, Off, On };

inline constexpr uintptr_t textVtable = 0x61a2c90, updateRva = 0x22b8850;
inline constexpr uintptr_t uiReturn = 0x2a2239a, powerQuery = 0x4c083b0, setterRva = 0xb84d20;
inline constexpr char brand[] = "Vice Spotify";
inline constexpr uint32_t radioPage = 0x2c790e9c, stationLabel = 0xf73ec61a;
inline constexpr uint32_t songLabel = 0x9809dd82, artistLabel = 0x9cd9cb41;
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
inline std::atomic<Channel> channel{Channel::Unknown};
inline std::atomic<Power> power{Power::Unknown};
inline std::atomic<unsigned> volume{100};
inline std::atomic<uint64_t> tuneAt{0};

inline void observe(bool active) {
    if (enabled.exchange(active) && !active) {
        channel = Channel::Unknown;
        power = Power::Unknown;
        volume = 100;
        tuneAt = 0;
    }
}

inline bool textAt(uintptr_t widget, char (&text)[96]) {
    uintptr_t address = 0;
    if (!wktt::read(widget + 0x190, address) || !address) return false;
    SIZE_T length = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address), text, sizeof(text) - 1, &length) &&
        length == sizeof(text) - 1 && std::memchr(text, 0, length);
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
    return Channel::Other;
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

inline void textUpdate(uintptr_t widget, const uint32_t* property) {
    if (settingText) { original(widget, property); return; }
    uint32_t name = 0;
    const bool relevant = enabled.load(std::memory_order_relaxed) && property &&
        reinterpret_cast<uintptr_t>(_ReturnAddress()) == image + uiReturn && radioText(widget, name);
    const uint32_t key = relevant ? *property : 0;
    char before[96]{};
    if (key == rawText || key == displayText) textAt(widget, before);
    original(widget, property);
    if (!relevant || !enabled.load(std::memory_order_relaxed)) return;
    uint32_t afterName = 0;
    if (!radioText(widget, afterName) || afterName != name) return;
    uiAt = GetTickCount64();
    if (name == songLabel && key == styleProperty && channel == Channel::Wktt) {
        uint32_t style = 0;
        if (wktt::read(widget + 0x12c, style)) power = style == poweredOffStyle ? Power::Off : Power::On;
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
            if (setRaw && _stricmp(after, brand) != 0 && stockWktt(after)) {
                settingText = true;
                setRaw(widget, brand);
                settingText = false;
            }
        }
    } else if (name != songLabel && name != artistLabel) {
        action(before);
        action(after);
    }
}

inline bool attach() {
    if (hooked) return true;
    const auto base = reinterpret_cast<uintptr_t>(getGameBase());
    constexpr uint8_t returnSite[]{0xff,0x90,0x68,0x01,0,0};
    constexpr uint8_t updater[]{0x56,0x48,0x83,0xec,0x30,0x8b,0x02,0x3d,0x31,0xca,0x44,0x68};
    constexpr uint8_t powerBytes[]{0x48,0x83,0xec,0x28,0x48,0x8b,0x05,0x3d,0x4a,0xf5,0x05};
    constexpr uint8_t receiverBytes[]{0x48,0x85,0xc0,0x74,0x08,0x8a,0x80,0xd7,0x03,0,0};
    if (!wktt::supported(base)) return false;
    image = base;
    constexpr uint8_t setterBytes[]{0x56,0x48,0x83,0xec,0x20,0x48,0x89,0xce,0xe8,0x23,0x03,0,0};
    if (wktt::matches(base + setterRva, setterBytes)) setRaw = reinterpret_cast<SetRaw>(base + setterRva);
    powerAvailable = wktt::matches(base + powerQuery, powerBytes) &&
        wktt::matches(base + 0x4c083cd, receiverBytes);
    {   // Per-vehicle receiver lookups, the same ones ViceWave uses for its cabin and exterior radio.
        constexpr uint8_t entity[]{0x56,0x48,0x83,0xec,0x20,0xe8,0x56,0x71,0x0e,0x00};
        constexpr uint8_t receiver[]{0x0f,0xb6,0x41,0x30,0x49,0x89,0xc8,0x83,0xf8,0x02,0x75,0x08};
        constexpr uint8_t enabledRead[]{0x8a,0x80,0xd7,0x03,0,0};
        vehicleReceiver = wktt::matches(base + resolveRadioEntity, entity) &&
            wktt::matches(base + resolveEntityReceiver, receiver) && wktt::matches(base + 0x4c083d2, enabledRead);
        // The stock "this car's radio can play" test: false once the engine is off.
        constexpr uint8_t predicate[]{0x56,0x57,0x48,0x83,0xec,0x28,0x48,0x85,0xc9,0x74,0x3f};
        vehiclePredicate = vehicleReceiver && wktt::matches(base + vehicleRadioCanPlay, predicate);
    }
    if (!wktt::matches(base + uiReturn - sizeof(returnSite), returnSite) ||
        !wktt::matches(base + updateRva, updater)) return false;

    const uintptr_t address = base + textVtable + 0x168;
    uintptr_t entry = 0;
    if (!wktt::read(address, entry) || entry != base + updateRva) return false;
    HMODULE pinned = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(&textUpdate), &pinned)) return false;
    DWORD protection = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(address), sizeof(entry), PAGE_READWRITE, &protection)) return false;
    original = reinterpret_cast<Update>(entry);
    hooked = InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(address),
        reinterpret_cast<void*>(&textUpdate), reinterpret_cast<void*>(entry)) == reinterpret_cast<void*>(entry);
    DWORD previous = 0;
    VirtualProtect(reinterpret_cast<void*>(address), sizeof(entry), protection, &previous);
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

} // namespace native_listening
