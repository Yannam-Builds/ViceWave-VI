// Renders the on-screen lyrics in every font, animation and backing to PNG sheets, no game needed:
//   lyrics_preview.exe <output folder> [cover.png]
#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include "../src/screen/lyrics_fx.h"
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
using namespace lyrics_fx;
using Microsoft::WRL::ComPtr;

static bool save(const std::wstring& file, const uint32_t* px, int kWidth, int kHeight) {
    ComPtr<IWICImagingFactory> f;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    return px && SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) &&
        SUCCEEDED(f->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) && SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(kWidth, kHeight)) &&
        SUCCEEDED(frame->SetPixelFormat(&format)) && SUCCEEDED(frame->WritePixels(kHeight, kWidth * 4, kWidth * kHeight * 4,
            reinterpret_cast<BYTE*>(const_cast<uint32_t*>(px)))) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}


constexpr int kW = 1920, kH = 1080;
static int failures = 0;
static double slowest = 0;
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }

// Strips of the picture under each other, over a bright-to-dark street of a background.
struct Sheet {
    int rows, high; std::vector<uint32_t> px;
    Sheet(int n, int h) : rows(n), high(h), px(size_t(kW) * n * h) {
        for (int y = 0; y < n * h; ++y) for (int x = 0; x < kW; ++x) {
            const int v = 235 - x * 200 / kW + ((x / 24 + y / 24) & 1) * 14;
            px[size_t(y) * kW + x] = 0xFF000000 | unsigned(v) << 16 | unsigned(v * 9 / 10) << 8 | unsigned(v * 8 / 10);
        }
    }
    void put(int row, const Painter::Picture& p, int from) {
        for (int y = 0; y < p.height; ++y) for (int x = 0; x < p.width; ++x) {
            const int ty = p.top + y - from, tx = p.left + x;
            if (ty < 0 || ty >= high || tx < 0 || tx >= kW) continue;
            uint32_t& d = px[(size_t(row) * high + ty) * kW + tx];
            const uint32_t s = p.pixels[size_t(y) * p.width + x], a = 255 - (s >> 24);
            uint32_t out = 0xFF000000;
            for (int c = 0; c < 24; c += 8) out |= std::min(255u, (s >> c & 255) + (d >> c & 255) * a / 255) << c;
            d = out;
        }
    }
};

int wmain(int argc, wchar_t** argv) {
    if (argc < 2 || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    const std::wstring out = std::wstring(argv[1]) + L"\\";
    State s;
    s.line = L"the line being sung right now"; s.next = L"then the one after it"; s.length = 4; s.playing = true;
    if (argc > 2) s.art = argv[2];
    s.look.size = 30;
    const auto at = [&](Painter& p, double t) {
        LARGE_INTEGER a, b, f; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
        const auto r = p.draw(s, kW, kH, t, t);
        QueryPerformanceCounter(&b); slowest = std::max(slowest, double(b.QuadPart - a.QuadPart) * 1000 / double(f.QuadPart));
        return r;
    };
    const int from = 860;
    {
        const int n = int(std::size(kFonts)) - 1;
        Sheet sheet(n + 1, 120);
        for (int i = 0; i <= n; ++i) {
            Painter p; s.look.font = i ? i : 1; s.look.next = true; s.look.backing = i % 4; s.look.colour = i % 6;
            if (!i) s.line = L"\x6D77\x5CB8\x7DDA  \x0C28\x0C40 \x0C2A\x0C3E\x0C1F  it\x2019s a mix \x266A";
            at(p, 0); sheet.put(i, at(p, 5), from); check(!p.moving(), "at rest once it is in");
            s.line = L"the line being sung right now";
        }
        check(save(out + L"lyrics-fonts.png", sheet.px.data(), kW, sheet.rows * sheet.high), "fonts");
    }
    s.look = {}; s.look.size = 30; s.look.fade = 2;
    for (int a = 1; a < int(std::size(kAnimations)); ++a) {
        Sheet sheet(6, 110);
        Painter p; s.look.animation = a; s.begin = 0; s.line = L"an older line that is leaving now";
        at(p, 0); at(p, 3);
        s.line = L"the line being sung right now"; s.begin = 10;
        s.words.clear();
        if (a == SingAlong) s.words = {{10, 0}, {10.4, 4}, {10.8, 9}, {11.4, 15}, {12.2, 20}, {13, 26}};   // "the", "line", "being", ...
        at(p, 10);
        const double times[] = {10.1, 10.25, 10.5, 10.9, 11.6, 14};
        for (int i = 0; i < 6; ++i) sheet.put(i, at(p, times[i]), from);
        wchar_t name[40]; swprintf(name, 40, L"lyrics-animation-%d.png", a);
        check(save(out + name, sheet.px.data(), kW, sheet.rows * sheet.high), kAnimations[a]);
        s.line.clear(); s.words.clear(); at(p, 14.1); check(at(p, 20).pixels == nullptr, "nothing is left after the last line");
        s.line = L"x";
    }
    {
        Sheet sheet(3, 260);
        s.look = {}; s.look.size = 60; s.look.next = true; s.look.backing = 2; s.begin = 0;
        s.line = L"A long line in the biggest size has to go onto a second row, and one that is far, far longer than that gets cut at the end instead of running on";
        const float xs[] = {50, 10, 90}, ys[] = {82, 10, 95};
        for (int i = 0; i < 3; ++i) {
            Painter p; s.look.x = xs[i]; s.look.y = ys[i];
            at(p, 0); const auto r = at(p, 5);
            int l = 1 << 20, e = -(1 << 20);
            for (int y = 0; y < r.height; ++y) for (int x = 0; x < r.width; ++x) if (r.pixels[size_t(y) * r.width + x] >> 24) { l = std::min(l, r.left + x); e = std::max(e, r.left + x); }
            check(l >= 0 && e < kW, "inside the screen");
            sheet.put(i, r, i == 1 ? 60 : 820);
        }
        Painter p; s.look.x = 10; s.look.size = 21; s.line = L"short"; s.look.next = false; at(p, 0); const auto r = at(p, 5);
        check(std::abs(r.left + r.width / 2 - kW / 10) < 4, "a short line reaches the edge");
        check(save(out + L"lyrics-long.png", sheet.px.data(), kW, sheet.rows * sheet.high), "long lines");
    }
    for (int box = 0; box < 3; box += 2) {   // Move Up with the next line on: it climbs into place
        Sheet sheet(7, 170);
        Painter p; s.look = {}; s.look.size = 34; s.look.animation = Rise; s.look.fade = 2; s.look.next = true; s.look.colour = 2; s.look.backing = box; s.length = 4;
        s.line = L"This is how your lyrics look"; s.next = L"and this is the line after it"; s.begin = 0;
        at(p, 0); sheet.put(0, at(p, 3), 820);
        s.line = s.next; s.next = L"then one more"; s.begin = 4; at(p, 4);
        const double times[] = {4.02, 4.15, 4.3, 4.45, 4.6, 5.5};
        for (int i = 0; i < 6; ++i) sheet.put(i + 1, at(p, times[i]), 820);
        check(!p.moving(), "at rest after the climb");
        check(save(out + (box ? L"lyrics-climb-box.png" : L"lyrics-climb.png"), sheet.px.data(), kW, sheet.rows * sheet.high), "climb");
    }
    for (int big = 1; big <= 2; ++big) for (int a : {int(Fade), int(Rise), int(Zoom)}) {   // how long a frame takes, at 1080p and 4K
        Painter p; s.look = {}; s.look.animation = a; s.look.size = 30; s.look.fade = 3; s.look.next = true; s.begin = 1; s.length = 6;
        s.line = L"the line being sung right now, and it is a long one";
        p.draw(s, kW * big, kH * big, 1, 1);
        LARGE_INTEGER x, y, f; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&x);
        for (int i = 1; i <= 60; ++i) p.draw(s, kW * big, kH * big, 1 + i / 60., 1 + i / 60.);
        QueryPerformanceCounter(&y);
        printf("%s, %dp: %.1f ms a frame\n", kAnimations[a], kH * big, double(y.QuadPart - x.QuadPart) * 1000 / double(f.QuadPart) / 60);
    }
    printf("slowest frame %.1f ms, %d failure(s)\n", slowest, failures);
    return failures ? 1 : 0;
}
