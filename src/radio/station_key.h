#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

namespace station_key {
using Key = std::uint32_t;
using Wheel = std::vector<Key>;

inline int slot(const Wheel& wheel, Key key) {
    const auto it = std::find(wheel.begin(), wheel.end(), key);
    return it == wheel.end() ? -1 : static_cast<int>(it - wheel.begin());
}

enum class Recovery { Wait, Reuse, Recreate, Fallback };

inline Recovery recover(Key handle, Key key, Key wktt, const Wheel& wheel, bool last) {
    if (wheel.empty()) return Recovery::Wait;   // the game is still building its radio
    if (handle && handle != key && slot(wheel, wktt) >= 0) return Recovery::Fallback;
    if (key && slot(wheel, key) >= 0) return Recovery::Reuse;
    if (!last || (!handle && key)) return Recovery::Wait;   // WKTT itself can be locked for a while
    // VISE consumes another stock slot on every successful add, even after removal.
    return handle && key == handle ? Recovery::Recreate : Recovery::Fallback;
}

struct Match {
    Key key = 0;
    int index = -1;
};

struct Lookup {
    Wheel before;
    Key candidate = 0;
    bool ambiguous = false;

    // Keep the original baseline through the recount. A direct match wins even
    // after unrelated changes. Only accept an indirect match on the last poll.
    // sameTick: right after the add, before any other mod ran. One new key is ours for certain then.
    Match poll(Key handle, const Wheel& now, bool last, bool sameTick = false) {
        if (!handle) return {};
        const int direct = slot(now, handle);
        if (direct >= 0) return {handle, direct};
        if (ambiguous || before.empty() || now.size() < before.size()) return {};
        int found = -1;
        for (int i = 0; i < static_cast<int>(now.size()); ++i) {
            const Key key = now[i];
            if (!key || slot(before, key) >= 0) continue;
            if (candidate && candidate != key) {
                ambiguous = true;
                return {};
            }
            candidate = key;
            if (found >= 0) return {}; // duplicate slot during a sort
            found = i;
        }
        if ((!last && !sameTick) || found < 0) return {};
        return {candidate, found};
    }
};
} // namespace station_key
