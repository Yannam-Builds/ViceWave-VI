#pragma once
// VISE's own game UI table (vise_gameui_api_v1: core/include/vise/game_ui.hpp in github.com/letilav0/VISE), looked up while
// the game runs, so every edition works with and without VISE. The table only grows at its end; the numbers below are the
// places of its calls. All of it on the script thread.
#include <windows.h>
#include <cstdint>

namespace vise {

enum Call { AppAdd = 15, AppRemove = 16, PictureRelease = 34, PictureBind = 35, PhoneIsOpen = 39, PhoneRect = 40, AppPoll = 45,
    PictureRgba = 71, TextSet = 74, TextClear = 75, OverlaySet = 77, kCalls };
constexpr int kOk = 0, kUnavailable = 7;

struct Table {
    uint32_t size = 0, version = 0, available = 0, reserved = 0;
    void* ctx = nullptr;
    void* calls[kCalls]{};
};
inline Table table;

using GetTable = int (*)(void*, uint32_t);
inline GetTable getter() {
    const HMODULE core = GetModuleHandleW(L"vise_core.dll");
    return core ? reinterpret_cast<GetTable>(reinterpret_cast<void*>(GetProcAddress(core, "vise_core_get_gameui_api"))) : nullptr;
}
inline bool here() { return getter() != nullptr; }                 // VISE is in the game, ready or not
enum class State { None, NotYet, TooOld, Ready };                  // too old: before 0.9.7
inline State state() {
    if (table.available) return State::Ready;
    const auto get = getter();
    if (!get) return State::None;
    Table now;
    if (!get(&now, sizeof now) || !now.available) return State::NotYet;
    if (now.version != 1 || now.size < sizeof now) return State::TooOld;
    table = now;
    return State::Ready;
}
template <class... A> int call(Call which, A... a) {
    return reinterpret_cast<int (*)(void*, A...)>(table.calls[which])(table.ctx, a...);
}

}  // namespace vise
