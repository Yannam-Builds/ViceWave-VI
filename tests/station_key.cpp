#include "../src/radio/station_key.h"
#include <cassert>
#include <cstdio>

int main() {
    using namespace station_key;
    constexpr Key handle = 0x9B607172, published = 0x4C415253, wktt = 0x8AA15692;
    const Wheel stock{1, wktt, 2}, replaced{1, published, 2};
    Lookup immediate{stock};
    assert(immediate.poll(handle, {handle, 2, wktt, 1}, false).index == 0);

    Lookup delayed{stock};
    assert(!delayed.poll(handle, stock, false).key);
    assert(!delayed.poll(handle, {1, 2, 3, wktt}, false).key);
    assert(delayed.poll(handle, {3, 1, handle, wktt, 2}, false).key == handle);

    Lookup vise{stock};
    assert(!vise.poll(handle, stock, false).key);
    assert(!vise.poll(handle, replaced, false).key);
    const auto match = vise.poll(handle, {2, 1, published}, true);
    assert(match.key == published && match.index == 2);

    Lookup atOnce{stock};   // another mod adds its own later: no longer our question
    assert(atOnce.poll(handle, replaced, false, true).key == published);
    assert(!Lookup{stock}.poll(handle, stock, false, true).key);
    assert(!Lookup{stock}.poll(handle, {1, 3, published}, false, true).key);

    Lookup several{stock};
    assert(!several.poll(handle, {1, 3, published}, false).key);
    assert(!several.poll(handle, replaced, true).key);
    assert(several.poll(handle, {handle, published, 3}, true).key == handle);
    assert(!Lookup{stock}.poll(handle, {2, wktt, 1}, true).key);
    assert(!Lookup{stock}.poll(handle, {1, published}, true).key);
    assert(!Lookup{replaced}.poll(handle, replaced, true).key);
    const Wheel reload{1, handle, 2};
    assert(Lookup{reload}.poll(handle, reload, false).key == handle);
    assert(recover(handle, handle, wktt, stock, false) == Recovery::Wait);
    assert(recover(handle, handle, wktt, reload, true) == Recovery::Reuse);
    assert(recover(handle, handle, wktt, stock, true) == Recovery::Recreate);
    assert(recover(handle, handle, wktt, {}, true) == Recovery::Wait);
    assert(recover(handle, published, wktt, {}, true) == Recovery::Wait);
    assert(recover(0, wktt, wktt, {1, 2}, true) == Recovery::Wait);
    assert(recover(0, 0, wktt, {1, 2}, true) == Recovery::Fallback);   // reloaded in the middle of an add
    assert(recover(handle, published, wktt, replaced, true) == Recovery::Reuse);
    assert(recover(handle, published, wktt, {published, wktt}, false) == Recovery::Fallback);
    assert(recover(handle, published, wktt, {1, 2}, false) == Recovery::Wait);
    assert(recover(handle, published, wktt, {1, 2}, true) == Recovery::Fallback);
    assert(recover(handle, 0, wktt, replaced, true) == Recovery::Fallback); // unresolved on reload
    assert(recover(0, wktt, wktt, stock, false) == Recovery::Reuse);
    puts("station key OK");
}
