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

BOOL (*g_remove)(int) = nullptr;
HANDLE g_thread = nullptr;
std::array<std::atomic<int>, 2> g_swaps{};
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

std::vector<uint8_t> encode(const std::vector<uint8_t>& rgba) {
    std::vector<uint8_t> out(kBytes);
    for (int by = 0; by < kBlocks; ++by) for (int bx = 0; bx < kBlocks; ++bx) {
        const uint8_t* texel[16];
        int darkest = 1 << 30, brightest = -1;
        uint16_t low = 0, high = 0;
        bool clear = false;
        for (int i = 0; i < 16; ++i) {
            const uint8_t* p = texel[i] = &rgba[size_t((by * 4 + i / 4) * kSide + bx * 4 + i % 4) * 4];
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
        uint8_t* to = &out[size_t(blockAt(uint32_t(bx), uint32_t(by))) * 8];
        std::memcpy(to, &c0, 2);
        std::memcpy(to + 2, &c1, 2);
        std::memcpy(to + 4, &picks, 4);
    }
    return out;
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

std::vector<uint8_t> fromPicture(const std::wstring& file) {
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scale;
    ComPtr<IWICFormatConverter> convert;
    std::vector<uint8_t> rgba(size_t(kSide) * kSide * 4);
    if (file.empty() || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(wic->CreateBitmapScaler(&scale)) ||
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
    g_thread = CreateThread(nullptr, 0, [](void*) -> DWORD {
        const HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
        using AddFn = int (*)(const char*, uint64_t, uint32_t, uint32_t, const void*);
        const auto add = vh ? reinterpret_cast<AddFn>(reinterpret_cast<void*>(GetProcAddress(vh, "textureSwapAdd"))) : nullptr;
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
        const auto bytes = own ? encode(g_rgba) : builtIn();
        if (!own) g_rgba = decode(bytes);
        if (com) CoUninitialize();
        g_drawn = true;
        if (!add || !g_remove) {
            if (!vise::here()) say("vicewave: station icon: this ViceHook can't swap textures (0.25.0 and newer can); using the game file's");
            return 0;
        }
        bool ok = !bytes.empty();
        for (size_t i = 0; ok && i < std::size(kStored); ++i) {
            g_swaps[i] = add("ttdb_ui.ttpf", kOffset, kStored[i], kBytes, bytes.data());
            ok = g_swaps[i] != 0;
        }
        say(!ok ? "vicewave: station icon: the swap was refused (ViceHook.log says why)" :
            own ? "vicewave: station icon: your logo is ready in memory" : "vicewave: station icon: ViceWave's logo is ready in memory");
        return 0;
    }, nullptr, 0, nullptr);
}
void tick(unsigned long long now) {
    if (g_picture || g_tries >= 60 || !g_drawn || g_rgba.empty() || now < g_nextTry) return;
    g_nextTry = now + 1000;
    if (vise::state() != vise::State::Ready) return;
    ++g_tries;
    uint64_t picture = 0;
    int how = vise::call(vise::PictureRgba, "vicewave_station", uint32_t(kSide), uint32_t(kSide), static_cast<const uint8_t*>(g_rgba.data()),
        g_rgba.size(), &picture);
    if (how == vise::kOk && picture) how = vise::call(vise::PictureBind, uint64_t(kAsset), picture);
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
        vise::call(vise::PictureBind, uint64_t(kAsset), uint64_t(0));
        vise::call(vise::PictureRelease, g_picture);
    }
    g_picture = g_nextTry = 0;
    g_tries = 0;
    g_drawn = false;
    for (auto& swap : g_swaps) if (const int id = swap.exchange(0); id && g_remove) g_remove(id);
}

}  // namespace station_icon
