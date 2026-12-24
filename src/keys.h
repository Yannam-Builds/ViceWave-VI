#pragma once
// The keys held now. GetAsyncKeyState reads 0 for a key that is kept from the game (blockGameKey, blockGameInput and Kerosene's
// block_key), for the add-on that keeps it as well: the phone app and the standalone menu lost their own keys while open. The
// key handler ViceHook calls gets them all, while the game's window is in front. Script thread only.
#include "natives.h"

namespace keys {
inline bool held[256]{}, listening = false;
inline void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL, BOOL up) {
    if (key < 256 && !(key >= 0xC3 && key <= 0xDA)) held[key] = !up;   // those are the pad's buttons
}
inline bool down(int vk) {
    if (!listening) { listening = true; keyboardHandlerRegister(&onKey); }
    return vk > 0 && vk < 256 && held[vk];
}
inline void stop() {
    if (listening) keyboardHandlerUnregister(&onKey);
    listening = false;
    for (bool& key : held) key = false;
}
}  // namespace keys
