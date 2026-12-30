// Offline. cl /std:c++17 /EHsc /I src tests\station_icon_runtime.cpp ole32.lib windowscodecs.lib
#include "../src/radio/station_icon.cpp"
#include <cassert>
#include <set>
#include <tuple>

using namespace station_icon;
using Entry = std::tuple<uint64_t, uint32_t, uint32_t>;
std::set<Entry> pieces;
int calls = 0, failAt = 0, removed = 0, released = 0;
int supply(const char* file, uint64_t offset, uint32_t stored, uint32_t size, const void* bytes) {
    assert(strcmp(file, "ttdb_ui.ttpf") == 0 && bytes);
    if (++calls == failAt) return 0;
    assert(pieces.emplace(offset, stored, size).second);
    return calls;
}
BOOL eraseSwap(int id) { assert(id > 0); ++removed; return TRUE; }
int loadPicture(void*, const char*, uint32_t w, uint32_t h, const uint8_t*, size_t, uint64_t* picture) {
    assert(w == 256 && h == 256);
    *picture = 123;
    return vise::kOk;
}
int bindPicture(void*, uint64_t slot, uint64_t id) {
    assert(slot == kAsset || slot == kSpare);
    return id && failAt ? 1 : vise::kOk;
}
int releasePicture(void*, uint64_t id) { assert(id == 123); ++released; return vise::kOk; }

int main() {
    g_rgba.assign(256 * 256 * 4, 255);
    g_add = supply;
    g_remove = eraseSwap;
    assert(swapSpare());
    assert(pieces.size() == 16);
    for (uint64_t shift : {uint64_t(0), kPatched}) {
        assert(pieces.count({728586240 + shift, 71, 8192}));
        assert(pieces.count({728586496 + shift, 105, 32768}));
        assert(pieces.count({728586240 + shift, 8203, 8192}));
        assert(pieces.count({728594688 + shift, 32779, 32768}));
    }
    dropSwaps();
    assert(removed == 16);
    calls = removed = 0;
    pieces.clear();
    failAt = 6;
    assert(!swapSpare() && removed == 5);
    for (auto& slot : g_swaps) assert(!slot.load());
    vise::table.available = 1;
    vise::table.calls[vise::PictureRgba] = reinterpret_cast<void*>(&loadPicture);
    vise::table.calls[vise::PictureBind] = reinterpret_cast<void*>(&bindPicture);
    vise::table.calls[vise::PictureRelease] = reinterpret_cast<void*>(&releasePicture);
    g_drawn = true;
    g_own = true;
    g_add = nullptr;
    tick(1000);
    assert(!throughVise() && released == 1);
    failAt = 0;
    tick(2000);
    assert(throughVise() && picture() == kSpare);
    failAt = 1;
    takeWktts();
    assert(!throughVise() && released == 2 && picture() == kAsset);
    failAt = 0;
    tick(3000);
    assert(throughVise());
    stop();
    assert(released == 3 && !throughVise());
    puts("station icon runtime passed");
}
