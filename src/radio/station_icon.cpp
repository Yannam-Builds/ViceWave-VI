// The station's icon, swapped in memory. See station_icon.h.
#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>
#include "station_icon.h"
#include "vise.h"

using Microsoft::WRL::ComPtr;

namespace station_icon {
namespace {

constexpr int kSide = 256, kBlocks = kSide / 4;
constexpr uint32_t kBytes = kSide * kSide / 2;               // BC1
// WKTT's logo (0x1F5A153C36033D58) in the stock data\ttdb\ui\ttdb_ui.ttpf of build 1.0.2.1: 5,850 bytes in 6,912 of room.
constexpr uint64_t kOffset = 104080640;
constexpr uint32_t kStored[] = {5850, 6912};
// For a station of ViceWave's own: a test picture of four stripes in the same file, 256 x 256 with one mip, in two pieces.
// KERO Radio (Kerosene) uses the one of four triangles.
constexpr uint64_t kSpare = 0xDDC56A09B8ED7C0Eull;
struct Piece { uint64_t offset; uint32_t stored, padding, blocks; };
constexpr Piece kSpareAt[] = {{728586240, 256, 185, 1024}, {728586496, 256, 151, 4096}};
// Setup writes the logo there as well, for where it can't be swapped, always in the same room (installer-radio-icon.mjs).
constexpr Piece kSpareSet[] = {{728586240, 8448, 245, 1024}, {728586240 + 8448, 33024, 245, 4096}};
// Setup before 2.1 wrote ViceWave's logo over WKTT's in the game's file. It takes this much more room, and all after it moved.
constexpr uint64_t kPatched = 8704;
constexpr uint16_t kLayout[] = {
#include "station_icon_layout.inl"
};
static_assert(std::size(kLayout) == 1024 + 4096);

BOOL (*g_remove)(int) = nullptr;
HANDLE g_thread = nullptr;
// Two pieces, each requested either with or without padding, for stock, setup and their shifted variants.
std::array<std::atomic<int>, 16> g_swaps{};
std::vector<uint8_t> g_wktt;                  // the logo as WKTT's picture is kept
std::atomic<bool> g_own{false};               // the spare picture is the logo
int (*g_add)(const char*, uint64_t, uint32_t, uint32_t, const void*) = nullptr;
int (*g_reads)(int) = nullptr;
std::mutex g_logLock;
std::string g_said;
void say(const std::string& line) { const std::lock_guard<std::mutex> guard(g_logLock); g_said += g_said.empty() ? line : "\n" + line; }
// For VISE, which answers the game's own icon with a picture whenever it is drawn, however early the game read its file.
constexpr uint64_t kAsset = 0x1F5A153C36033D58ull;
std::vector<uint8_t> g_rgba;                  // made on the thread, g_drawn says it is done
std::atomic<bool> g_drawn{false};
uint64_t g_picture = 0;
int g_tries = 0;
unsigned long long g_nextTry = 0;

// Where a block sits in the texture's memory: 4 KB tiles of 32 x 16 blocks, their bits woven, the tiles in rows.
uint32_t blockAt(uint32_t x, uint32_t y) {
    const auto bit = [](uint32_t v, int from, int to) { return (v >> from & 1u) << to; };
    return bit(x, 0, 0) | bit(y, 0, 1) | bit(y, 1, 2) | bit(x, 1, 3) | bit(x, 2, 4) | bit(y, 2, 5) | bit(x, 3, 6) | bit(y, 3, 7) |
        bit(x, 4, 8) | bit(x, 5, 9) | bit(y, 4, 10) | bit(y, 5, 11);
}

uint16_t pack(const uint8_t* p) { return uint16_t((p[0] >> 3) << 11 | (p[1] >> 2) << 5 | p[2] >> 3); }
std::array<int, 3> unpack(uint16_t c) { return {(c >> 11 & 31) * 255 / 31, (c >> 5 & 63) * 255 / 63, (c & 31) * 255 / 31}; }

// Row by row, without the weaving, for any square size
std::vector<uint64_t> encodePlain(const std::vector<uint8_t>& rgba, int side) {
    const int blocks = side / 4;
    std::vector<uint64_t> out(size_t(blocks) * blocks);
    for (int by = 0; by < blocks; ++by) for (int bx = 0; bx < blocks; ++bx) {
        const uint8_t* texel[16];
        int darkest = 1 << 30, brightest = -1;
        uint16_t low = 0, high = 0;
        bool clear = false;
        for (int i = 0; i < 16; ++i) {
            const uint8_t* p = texel[i] = &rgba[size_t((by * 4 + i / 4) * side + bx * 4 + i % 4) * 4];
            if (p[3] < 128) { clear = true; continue; }
            const int light = 2 * p[0] + 4 * p[1] + p[2];
            if (light < darkest) { darkest = light; low = pack(p); }
            if (light > brightest) { brightest = light; high = pack(p); }
        }
        const uint16_t c0 = clear ? std::min(low, high) : std::max(low, high), c1 = clear ? std::max(low, high) : std::min(low, high);
        std::array<int, 3> palette[4] = {unpack(c0), unpack(c1), {}, {}};
        const int colours = c0 > c1 ? 4 : 3;   // three colours and clear when c0 <= c1
        for (int k = 0; k < 3; ++k) {
            const int a = palette[0][k], b = palette[1][k];
            palette[2][k] = colours == 4 ? (2 * a + b) / 3 : (a + b) / 2;
            palette[3][k] = (a + 2 * b) / 3;
        }
        uint32_t picks = 0;
        for (int i = 0; i < 16; ++i) {
            uint32_t pick = 3;
            if (texel[i][3] >= 128) {
                int best = 1 << 30;
                for (int c = 0; c < colours; ++c) {
                    int error = 0;
                    for (int k = 0; k < 3; ++k) { const int d = texel[i][k] - palette[c][k]; error += d * d; }
                    if (error < best) { best = error; pick = uint32_t(c); }
                }
            }
            picks |= pick << (2 * i);
        }
        out[size_t(by) * blocks + bx] = uint64_t(c0) | uint64_t(c1) << 16 | uint64_t(picks) << 32;
    }
    return out;
}
std::vector<uint8_t> encode(const std::vector<uint8_t>& rgba) {   // as WKTT's picture is kept
    const auto plain = encodePlain(rgba, kSide);
    std::vector<uint8_t> out(kBytes);
    for (uint32_t y = 0; y < uint32_t(kBlocks); ++y) for (uint32_t x = 0; x < uint32_t(kBlocks); ++x)
        std::memcpy(&out[size_t(blockAt(x, y)) * 8], &plain[size_t(y) * kBlocks + x], 8);
    return out;
}
// As the spare one is kept: the picture, then the same at half the size, both woven into its two pieces.
std::vector<uint64_t> encodeSpare(const std::vector<uint8_t>& rgba) {
    constexpr int half = kSide / 2;
    std::vector<uint8_t> small_(size_t(half) * half * 4);
    for (int y = 0; y < half; ++y) for (int x = 0; x < half; ++x) for (int k = 0; k < 4; ++k) {
        const auto at = [&](int dx, int dy) { return int(rgba[size_t((y * 2 + dy) * kSide + x * 2 + dx) * 4 + k]); };
        small_[size_t(y * half + x) * 4 + k] = uint8_t((at(0, 0) + at(1, 0) + at(0, 1) + at(1, 1) + 2) / 4);
    }
    auto blocks = encodePlain(rgba, kSide);
    const auto mip = encodePlain(small_, half);
    blocks.insert(blocks.end(), mip.begin(), mip.end());
    std::vector<uint64_t> out(std::size(kLayout));
    for (size_t i = 0; i < out.size(); ++i) out[i] = kLayout[i] < blocks.size() ? blocks[kLayout[i]] : 0;
    return out;
}
bool swapIn(uint64_t offset, uint32_t stored, const void* bytes, size_t size) {
    const int id = g_add ? g_add("ttdb_ui.ttpf", offset, stored, uint32_t(size), bytes) : 0;
    if (id <= 0) return false;
    for (auto& swap : g_swaps) if (int none = 0; swap.compare_exchange_strong(none, id)) return true;
    if (g_remove) g_remove(id);
    return false;
}
void dropSwaps() {
    for (auto& swap : g_swaps) if (const int id = swap.exchange(0); id && g_remove) g_remove(id);
}
bool swapWktt() {
    bool ok = !g_wktt.empty();
    for (const uint32_t stored : kStored) ok = ok && swapIn(kOffset, stored, g_wktt.data(), g_wktt.size());
    if (!ok) dropSwaps();
    return ok;
}
bool swapSpare() {
    if (g_rgba.empty()) return false;
    const auto blocks = encodeSpare(g_rgba);
    // A legacy WKTT patch can still be present if the original was lost. Setup then puts the spare logo
    // at the shifted address too. Register matching mip/full pairs, including the shifted setup layout.
    for (const auto* layout : {kSpareAt, kSpareSet}) {
        for (const uint64_t moved : {uint64_t(0), kPatched}) for (const bool padded : {true, false}) {
            size_t at = 0;
            for (size_t n = 0; n < std::size(kSpareAt); ++n) {
                const Piece& p = layout[n];
                if (!swapIn(p.offset + moved, padded ? p.stored : p.stored - p.padding, &blocks[at], size_t(p.blocks) * 8)) {
                    dropSwaps();
                    return false;
                }
                at += p.blocks;
            }
        }
    }
    return true;
}

std::vector<uint8_t> decode(const std::vector<uint8_t>& bytes) {   // the built-in logo is only there as the game keeps it
    std::vector<uint8_t> out(bytes.size() == kBytes ? size_t(kSide) * kSide * 4 : 0);
    for (int by = 0; by < kBlocks && !out.empty(); ++by) for (int bx = 0; bx < kBlocks; ++bx) {
        const uint8_t* from = &bytes[size_t(blockAt(uint32_t(bx), uint32_t(by))) * 8];
        uint16_t c0, c1;
        uint32_t picks;
        std::memcpy(&c0, from, 2);
        std::memcpy(&c1, from + 2, 2);
        std::memcpy(&picks, from + 4, 4);
        const auto a = unpack(c0), b = unpack(c1);
        for (int i = 0; i < 16; ++i) {
            const uint32_t pick = picks >> (2 * i) & 3;
            uint8_t* p = &out[size_t((by * 4 + i / 4) * kSide + bx * 4 + i % 4) * 4];
            const bool clear = c0 <= c1 && pick == 3;
            for (int k = 0; k < 3; ++k)
                p[k] = uint8_t(clear ? 0 : pick == 0 ? a[k] : pick == 1 ? b[k] : c0 <= c1 ? (a[k] + b[k]) / 2 :
                    pick == 2 ? (2 * a[k] + b[k]) / 3 : (a[k] + 2 * b[k]) / 3);
            p[3] = clear ? 0 : 255;
        }
    }
    return out;
}

// The rules for a logo of your own, the same as in ViceWaveStation\files\editor.ps1.
constexpr UINT kLogoLeast = 256, kLogoMost = 2048;
constexpr ULONGLONG kLogoBytes = 5ull * 1024 * 1024;

std::vector<uint8_t> fromPicture(const std::wstring& file) {
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scale;
    ComPtr<IWICFormatConverter> convert;
    std::vector<uint8_t> rgba(size_t(kSide) * kSide * 4);
    WIN32_FILE_ATTRIBUTE_DATA about{};
    GUID kind{};
    UINT width = 0, height = 0;
    if (!file.empty() && GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &about) &&
        (ULONGLONG(about.nFileSizeHigh) << 32 | about.nFileSizeLow) > kLogoBytes) return {};
    if (file.empty() || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetContainerFormat(&kind)) || kind != GUID_ContainerFormatPng ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) || width != height ||
        width < kLogoLeast || width > kLogoMost || FAILED(wic->CreateBitmapScaler(&scale)) ||
        FAILED(scale->Initialize(frame.Get(), kSide, kSide, WICBitmapInterpolationModeFant)) || FAILED(wic->CreateFormatConverter(&convert)) ||
        FAILED(convert->Initialize(scale.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(convert->CopyPixels(nullptr, kSide * 4, UINT(rgba.size()), rgba.data()))) return {};
    return rgba;
}

HMODULE self() {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&blockAt), &module);
    return module;
}
std::vector<uint8_t> builtIn() {
    const HMODULE module = self();
    const HRSRC found = FindResourceW(module, MAKEINTRESOURCEW(102), MAKEINTRESOURCEW(10));
    const HGLOBAL loaded = found && SizeofResource(module, found) == kBytes ? LoadResource(module, found) : nullptr;
    const auto* bytes = loaded ? static_cast<const uint8_t*>(LockResource(loaded)) : nullptr;
    return bytes ? std::vector<uint8_t>(bytes, bytes + kBytes) : std::vector<uint8_t>{};
}

}  // namespace

std::string takeLog() {
    const std::lock_guard<std::mutex> guard(g_logLock);
    std::string out;
    out.swap(g_said);
    return out;
}

// Everything is done on the thread: this can be called while the add-on's own globals are still being made, and the thread
// only runs once they are. No std::thread: one that nobody stopped would end the whole game as it closes.
void start() {
    if (g_thread) return;
    {
        const HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
        // chooseStation can create a station even on a bridge without textureSwapAdd. In that case
        // VISE or the setup-patched texture still needs the spare key, and WKTT must keep its own.
        g_own = vh && GetProcAddress(vh, "radioStationAdd") && GetProcAddress(vh, "radioStationIcon");
    }
    g_thread = CreateThread(nullptr, 0, [](void*) -> DWORD {
        const HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
        using AddFn = int (*)(const char*, uint64_t, uint32_t, uint32_t, const void*);
        g_add = vh ? reinterpret_cast<AddFn>(reinterpret_cast<void*>(GetProcAddress(vh, "textureSwapAdd"))) : nullptr;
        g_remove = vh ? reinterpret_cast<BOOL (*)(int)>(reinterpret_cast<void*>(GetProcAddress(vh, "textureSwapRemove"))) : nullptr;
        g_reads = vh ? reinterpret_cast<int (*)(int)>(reinterpret_cast<void*>(GetProcAddress(vh, "textureSwapReads"))) : nullptr;
        wchar_t path[MAX_PATH]{};
        const DWORD length = GetModuleFileNameW(self(), path, MAX_PATH);
        std::wstring folder(path, length < MAX_PATH ? length : 0), logo;
        folder.resize(folder.find_last_of(L"\\/") + 1);
        for (const wchar_t* place : {L"ViceWaveStation\\logo.png", L"Kerosene\\addons\\local.pranav.spotify-radio\\ViceWaveStation\\logo.png"})
            if (logo.empty() && !folder.empty() && GetFileAttributesW((folder + place).c_str()) != INVALID_FILE_ATTRIBUTES) logo = folder + place;
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        g_rgba = fromPicture(logo);
        const bool own = !g_rgba.empty();
        g_wktt = own ? encode(g_rgba) : builtIn();
        if (!own) g_rgba = decode(g_wktt);
        if (!own && !logo.empty())
            say("vicewave: station icon: logo.png isn't used: it has to be a square PNG, 256 to 2048 pixels a side and at most 5 MB");
        if (com) CoUninitialize();
        g_drawn = true;
        if (!g_add || !g_remove) {
            if (!vise::here()) say("vicewave: station icon: this ViceHook can't swap textures (0.25.0 and newer can); using the game file's");
            return 0;
        }
        // WKTT keeps its own picture as long as ViceWave can have a station beside it.
        const bool ok = g_own ? swapSpare() : swapWktt();
        say(!ok ? "vicewave: station icon: the swap was refused (ViceHook.log says why)" :
            own ? "vicewave: station icon: your logo is ready in memory" : "vicewave: station icon: ViceWave's logo is ready in memory");
        return 0;
    }, nullptr, 0, nullptr);
}
uint64_t picture() { return g_own ? kSpare : kAsset; }
void takeWktts() {
    if (g_thread) WaitForSingleObject(g_thread, INFINITE);
    if (!g_own.exchange(false)) return;
    if (g_picture) {
        vise::call(vise::PictureBind, uint64_t(kSpare), uint64_t(0));
        if (vise::call(vise::PictureBind, uint64_t(kAsset), g_picture) != vise::kOk) {
            vise::call(vise::PictureRelease, g_picture);
            g_picture = g_nextTry = 0;
            g_tries = 0;
            say("vicewave: station icon: VISE couldn't bind WKTT's icon, retrying");
        }
    }
    dropSwaps();
    if (g_add && g_remove && !swapWktt()) say("vicewave: station icon: the swap was refused (ViceHook.log says why)");
}
void tick(unsigned long long now) {
    if (g_picture || g_tries >= 60 || !g_drawn || g_rgba.empty() || now < g_nextTry) return;
    g_nextTry = now + 1000;
    if (vise::state() != vise::State::Ready) return;
    ++g_tries;
    uint64_t picture = 0;
    int how = vise::call(vise::PictureRgba, "vicewave_station", uint32_t(kSide), uint32_t(kSide), static_cast<const uint8_t*>(g_rgba.data()),
        g_rgba.size(), &picture);
    if (how == vise::kOk && picture) {
        how = vise::call(vise::PictureBind, station_icon::picture(), picture);
        if (how != vise::kOk) vise::call(vise::PictureRelease, picture);
    }
    if (how == vise::kOk && picture) {
        g_picture = picture;
        say("vicewave: station icon: shown through VISE");
    } else if (g_tries == 60) say("vicewave: station icon: VISE didn't take it (" + std::to_string(how) + ")");
}
bool throughVise() { return g_picture != 0; }
int reads() {
    int all = -1;
    for (const auto& swap : g_swaps) if (swap && g_reads) all = std::max(all, 0) + std::max(0, g_reads(swap));
    return all;
}
void stop() {
    if (g_thread) { WaitForSingleObject(g_thread, INFINITE); CloseHandle(g_thread); g_thread = nullptr; }
    if (g_picture) {
        vise::call(vise::PictureBind, picture(), uint64_t(0));
        vise::call(vise::PictureRelease, g_picture);
    }
    g_picture = g_nextTry = 0;
    g_tries = 0;
    g_drawn = false;
    dropSwaps();
}

}  // namespace station_icon
