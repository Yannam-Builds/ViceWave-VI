// The station's icon, swapped in memory. See station_icon.h.
#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>
#include "station_icon.h"

using Microsoft::WRL::ComPtr;

namespace station_icon {
namespace {

constexpr int kSide = 256, kBlocks = kSide / 4;
constexpr uint32_t kBytes = kSide * kSide / 2;               // BC1
// WKTT's logo (0x1F5A153C36033D58) in the stock data\ttdb\ui\ttdb_ui.ttpf of build 1.0.2.1: 5,850 bytes in 6,912 of room.
constexpr uint64_t kOffset = 104080640;
constexpr uint32_t kStored[] = {5850, 6912};

BOOL (*g_remove)(int) = nullptr;
std::thread g_thread;
std::array<int, 2> g_swaps{};
std::mutex g_logLock;
std::string g_said;
void say(const char* line) { const std::lock_guard<std::mutex> guard(g_logLock); g_said = line; }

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
    return encode(rgba);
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

void start(const std::wstring& logo) {
    if (g_thread.joinable()) return;
    const HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    using AddFn = int (*)(const char*, uint64_t, uint32_t, uint32_t, const void*);
    const auto add = vh ? reinterpret_cast<AddFn>(reinterpret_cast<void*>(GetProcAddress(vh, "textureSwapAdd"))) : nullptr;
    g_remove = vh ? reinterpret_cast<BOOL (*)(int)>(reinterpret_cast<void*>(GetProcAddress(vh, "textureSwapRemove"))) : nullptr;
    if (!add || !g_remove) { say("vicewave: station icon: this ViceHook can't swap textures (0.25.0 and newer can); using the game file's"); return; }
    try {
        g_thread = std::thread([logo, add] {
            const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
            auto bytes = fromPicture(logo);
            const bool own = !bytes.empty();
            if (!own) bytes = builtIn();
            if (com) CoUninitialize();
            bool ok = !bytes.empty();
            for (size_t i = 0; ok && i < std::size(kStored); ++i) {
                g_swaps[i] = add("ttdb_ui.ttpf", kOffset, kStored[i], kBytes, bytes.data());
                ok = g_swaps[i] != 0;
            }
            say(!ok ? "vicewave: station icon: the swap was refused (ViceHook.log says why)" :
                own ? "vicewave: station icon: your logo is ready in memory" : "vicewave: station icon: ViceWave's logo is ready in memory");
        });
    } catch (...) {}
}
void stop() {
    if (g_thread.joinable()) g_thread.join();
    for (int& swap : g_swaps) { if (swap && g_remove) g_remove(swap); swap = 0; }
}

}  // namespace station_icon
