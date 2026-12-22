// Draws the pictures of the phone app and the on-screen lyrics that the README and docs use, no game needed:
//   readme_shots.exe <output folder> <folder with cover1.png to cover4.png>
// Everything in them is made up. The lyrics come out see-through, one file each.
// Build and run: tools\readme_shots.bat
#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cstdio>
#include "phone_ui.h"
#include "lyrics_fx.h"
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
using Microsoft::WRL::ComPtr;

static int failures = 0;
static void save(const std::wstring& file, const uint32_t* px, int w, int h, const GUID& from) {
    ComPtr<IWICImagingFactory> f;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IWICFormatConverter> convert;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    const bool ok = px && SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) &&
        SUCCEEDED(f->CreateBitmapFromMemory(w, h, from, w * 4, w * h * 4, reinterpret_cast<BYTE*>(const_cast<uint32_t*>(px)), &bitmap)) &&
        SUCCEEDED(f->CreateFormatConverter(&convert)) &&
        SUCCEEDED(convert->Initialize(bitmap.Get(), format, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(f->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) && SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(w, h)) &&
        SUCCEEDED(frame->SetPixelFormat(&format)) && SUCCEEDED(frame->WriteSource(convert.Get(), nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
    if (!ok) { ++failures; printf("FAILED: %ls\n", file.c_str()); }
}

static void phone(const std::wstring& out, const std::wstring& art) {
    using namespace phone_ui;
    Screen screen;
    double now = 1;
    const auto shot = [&](const wchar_t* name) {
        const uint32_t* px = nullptr;
        for (int i = 0; i < 80; ++i) { px = screen.render(now += .05); if (!px || !screen.moving()) break; }
        save(out + name + L".png", px, kWidth, kHeight, GUID_WICPixelFormat32bppBGRA);
    };
    Action act;
    const auto press = [&](Key k, int times = 1) { while (times--) screen.key(k, false, act); };

    const struct { const wchar_t* title; const wchar_t* artist; const wchar_t* album; int cover; double s; } made[] = {
        {L"Neon Causeway", L"Harbour Lights", L"Night Swim", 1, 214}, {L"Copper Sky", L"Ode & Alder", L"Fields", 3, 178},
        {L"Glass Tide", L"Mira Sol", L"Undertow", 2, 199}, {L"Rain on Fifth", L"Paper Radio", L"Late Show", 4, 233},
        {L"Slow Traffic", L"Mira Sol", L"Undertow", 2, 226}, {L"Paper Lanterns", L"Harbour Lights", L"Night Swim", 1, 187},
        {L"Second Exit", L"Ode & Alder", L"Fields", 3, 203}, {L"Last Ferry", L"Mira Sol", L"Undertow", 2, 251},
        {L"Static and Stars", L"Paper Radio", L"Late Show", 4, 262}, {L"Palm Shade", L"Harbour Lights", L"Night Swim", 1, 195}};
    const auto cover = [&](int n) { return art + L"cover" + std::to_wstring(n) + L".png"; };
    auto songs = std::make_shared<std::vector<Song>>();
    auto queue = std::make_shared<std::vector<int>>();
    for (const auto& s : made) { queue->push_back(int(songs->size())); songs->push_back({int(songs->size()), s.title, s.artist, s.album, cover(s.cover), s.s}); }
    auto words = std::make_shared<std::vector<lyrics::Line>>();
    for (const char* line : {"Windows down, the bridge is ours", "the water holds the city lights", "", "you hum the part we never learned", "and I pretend I know the words",
        "Neon on the causeway", "carry me across", "one more mile before the morning", "one more song before we stop", "Neon on the causeway"})
        words->push_back({double(words->size() * 10), line});

    Model m;
    m.nothing = false; m.local = true; m.playing = true; m.shuffle = true; m.folderSet = true; m.seekable = true;
    m.source = L"Local Files"; m.output = L"Clef headphones"; m.title = made[0].title; m.artist = made[0].artist; m.album = made[0].album; m.art = cover(1);
    m.position = 53; m.duration = 214; m.stamp = GetTickCount64(); m.songs = songs; m.queue = queue; m.queueAt = 0; m.songId = 0; m.lyrics = words; m.volume = 60;
    m.apps = {{L"browser.exe", L"Browser", L"", false}, {L"player.exe", L"Music player", L"", true}, {L"chat.exe", L"Voice chat", L"", false}};
    m.pages = {L"Music", L"Lyrics", L"Headphones and boombox", L"Player card", L"This app"};
    m.pageNotes = {L"D:\\Music", L"Bahnschrift, Move Up", L"Headphones", L"Always, Pill After 2 sec", L"Bahnschrift, Cover Color"};
    using SK = Setting::Kind;
    m.settings = {{0, 1, SK::Switch, L"Show on screen", L"", true}, {1, 1, SK::Switch, L"Find online", L"", true}, {2, 1, SK::Value, L"Font", L"Bahnschrift", true},
        {3, 1, SK::Value, L"Animation", L"Move Up", true}, {4, 1, SK::Value, L"Fade", L"Normal", true}, {5, 1, SK::Value, L"Color", L"Cover Color", true},
        {6, 1, SK::Value, L"Behind the text", L"Shadow", true}, {7, 1, SK::Switch, L"Show the next line", L"", true}, {8, 1, SK::Value, L"Size", L"24", true},
        {9, 1, SK::Value, L"Left to right", L"50%", true}, {10, 1, SK::Value, L"Top to bottom", L"82%", true},
        {20, 2, SK::Value, L"Headphones", L"Headphones", true}, {21, 2, SK::Value, L"Color", L"Black", true}, {22, 2, SK::Switch, L"Never fall off", L"", true},
        {23, 2, SK::Value, L"Boombox", L"Radio", true}, {24, 2, SK::Value, L"Boombox range", L"35 m", true}};
    m.folderPath = L"D:\\Music";
    screen.setModel(m); screen.open(); shot(L"playing");
    screen.openTab(Tab::Library); shot(L"library");
    using DS = Download::State;
    m.downloads = {{3, L"Weekend Drive", L"", L"3 of 25", DS::Running, 43}, {2, L"Rain on Fifth", L"", L"", DS::Waiting, -1}, {1, L"Night Swim (Full Album)", L"10 songs in your library", L"", DS::Done, 100}};
    screen.setModel(m); press(Key::Ok); shot(L"add-a-link"); press(Key::Back);
    screen.openTab(Tab::Queue); shot(L"queue");
    screen.openTab(Tab::Lyrics); shot(L"lyrics");
    screen.openTab(Tab::Sources); shot(L"apps");
    press(Key::Ok); shot(L"settings");
    press(Key::Down); press(Key::Ok); shot(L"settings-lyrics"); press(Key::Back);
    press(Key::Down); press(Key::Ok); shot(L"settings-headphones");
}

static void onScreen(const std::wstring& out, const std::wstring& art) {
    using namespace lyrics_fx;
    const struct { const wchar_t* line; const wchar_t* next; int font, colour, backing; } looks[] = {
        {L"Neon on the causeway", L"carry me across", 1, 0, 0}, {L"Neon on the causeway", L"carry me across", 2, 1, 1}, {L"Neon on the causeway", L"carry me across", 4, 2, 2},
        {L"Neon on the causeway", L"carry me across", 5, 3, 0}, {L"Neon on the causeway", L"carry me across", 6, 4, 1}, {L"Neon on the causeway", L"carry me across", 8, 5, 0}};
    int n = 0;
    for (const auto& k : looks) {
        State s;
        s.line = k.line; s.next = k.next; s.length = 4; s.playing = true; s.art = art + L"cover1.png";
        s.look.size = 60; s.look.next = true; s.look.font = k.font; s.look.colour = k.colour; s.look.backing = k.backing;
        Painter p;
        p.draw(s, 1920, 1080, 0, 0);
        const auto r = p.draw(s, 1920, 1080, 5, 5);
        save(out + L"line-" + std::to_wstring(++n) + L".png", r.pixels, r.width, r.height, GUID_WICPixelFormat32bppPBGRA);
    }
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3 || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    const std::wstring out = std::wstring(argv[1]) + L"\\", art = std::wstring(argv[2]) + L"\\";
    phone(out, art);
    onScreen(out, art);
    return failures ? 1 : 0;
}
