// ViceWave's logo for its own station has to be laid out in memory the way the game's spare test picture is. Kerosene's
// picture reader works that out from the game's file; both have to agree. Needs ttpf.cpp from Kerosene and the game.
//   station_icon_test.exe <ttdb_ui.ttpf>
#include "../src/radio/station_icon.cpp"
#include "ttpf.h"
int wmain(int argc, wchar_t** argv) {
    std::string why;
    if (argc < 2 || !ttpf::open(argv[1], &why)) return printf("can't open the game's pictures: %s\n", why.c_str()), 2;
    std::vector<uint8_t> rgba(256 * 256 * 4);
    for (size_t i = 0; i < rgba.size(); ++i) rgba[i] = i % 4 == 3 ? 255 : uint8_t(i / 4 * 7 + i % 4 * 60 + i / 1024 * 3);
    station_icon::g_rgba = rgba;
    using namespace station_icon;
    const auto ours = encodeSpare(rgba);
    auto blocks = encodePlain(rgba, 256);
    std::vector<uint8_t> half(128 * 128 * 4);
    for (int y = 0; y < 128; ++y) for (int x = 0; x < 128; ++x) for (int k = 0; k < 4; ++k) {
        const auto at = [&](int dx, int dy) { return int(rgba[size_t((y * 2 + dy) * 256 + x * 2 + dx) * 4 + k]); };
        half[size_t(y * 128 + x) * 4 + k] = uint8_t((at(0, 0) + at(1, 0) + at(0, 1) + at(1, 1) + 2) / 4);
    }
    const auto mip = encodePlain(half, 128);
    blocks.insert(blocks.end(), mip.begin(), mip.end());
    std::vector<ttpf::Piece> pieces;
    if (!ttpf::repaint(kSpare, 256, 256, 2, blocks.data(), &pieces, &why)) return printf("repaint: %s\n", why.c_str()), 1;
    size_t at = 0;
    bool ok = pieces.size() == std::size(kSpareAt);
    for (size_t i = 0; ok && i < pieces.size(); ++i) {
        const auto& p = pieces[i];
        ok = p.offset == kSpareAt[i].offset && p.stored == kSpareAt[i].stored && p.padding == kSpareAt[i].padding && p.bytes.size() == size_t(kSpareAt[i].blocks) * 8 &&
            std::memcmp(p.bytes.data(), &ours[at], p.bytes.size()) == 0;
        at += kSpareAt[i].blocks;
    }
    // and WKTT's: packed and read back it is the same picture
    const auto wktt = encode(rgba), again = encode(decode(wktt));
    ok = ok && wktt.size() == kBytes && decode(again) == decode(wktt);
    printf("station icon: %s\n", ok ? "passed" : "FAILED");
    return !ok;
}
