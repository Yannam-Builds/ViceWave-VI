#pragma once
// Clef headphones or earbuds on your character while music plays from the phone. The looks only: the sound is ViceWave's.
// They go on and come off through the game's own equip and removal (ViceHook 0.29.2's pedWornEquip and pedWornRemove).
#include <cstdint>
#include "natives.h"   // ViceHook SDK

namespace phone_headphones {

enum Style { Off = 0, Headphones = 1, Earbuds = 2 };
constexpr const char* kStyles[] = {"Off", "Headphones", "Earbuds"};
constexpr const char* kColours[] = {"Black", "White", "Red", "Green", "Yellow", "Purple"};

enum class Result { PutOn, OwnOnAlready, NotSupported, Failed };

// Both wait for the game (a few frames; up to 6 s for the model to load): only where waiting is allowed.
// item: what went on, for takeOff.
Result putOn(const Ped& ped, int style, int colour, uint32_t& item);
bool takeOff(const Ped& ped, uint32_t item);
void takeOffNow(const Ped& ped, uint32_t item);   // without waiting to see it done: for the way out, build 1.0.2.1 only
int wearing(const Ped& ped, uint32_t item);   // 1 yes, 0 no, -1 can't tell

// Persistent Headphones. attachGuard: once, build 1.0.2.1 only. guard: while on, the game's own calls leave the
// headphones on this character alone.
bool attachGuard();
void guard(const Ped& ped, bool on);

}  // namespace phone_headphones
