#pragma once
// The one colour a cover gives: the average of its pixels, leaning hard on vivid ones, lifted until it reads on a dark
// background. False when the picture can't be read or has no colour to give.
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

inline bool coverTone(IWICImagingFactory* wic, const std::wstring& art, unsigned& rgb) {
    using Microsoft::WRL::ComPtr;
    if (art.empty()) return false;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> convert;
    ComPtr<IWICBitmapScaler> tiny;
    if (FAILED(wic->CreateDecoderFromFilename(art.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(wic->CreateFormatConverter(&convert)) ||
        FAILED(convert->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(wic->CreateBitmapScaler(&tiny)) || FAILED(tiny->Initialize(convert.Get(), 24, 24, WICBitmapInterpolationModeFant))) return false;
    uint32_t px[24 * 24]{};
    if (FAILED(tiny->CopyPixels(nullptr, 24 * 4, sizeof px, reinterpret_cast<BYTE*>(px)))) return false;
    double best = 0, sum[3]{};
    for (uint32_t p : px) {
        const float c[3] = {float(p >> 16 & 255), float(p >> 8 & 255), float(p & 255)};
        const float hi = std::max({c[0], c[1], c[2]}), lo = std::min({c[0], c[1], c[2]});
        if (hi < 40) continue;
        const double weight = std::pow((hi - lo) / hi, 2.0) * hi;
        best += weight;
        for (int i = 0; i < 3; ++i) sum[i] += c[i] * weight;
    }
    if (best <= 900) return false;
    float c[3], hi = 1, lo = 255;
    for (int i = 0; i < 3; ++i) { c[i] = float(sum[i] / best); hi = std::max(hi, c[i]); lo = std::min(lo, c[i]); }
    if (hi - lo <= 18) return false;
    unsigned out = 0;
    for (float v : c) out = out << 8 | unsigned(std::clamp(std::max(v * 236 / hi, 96.f), 0.f, 255.f));   // never pure
    rgb = out;
    return true;
}
