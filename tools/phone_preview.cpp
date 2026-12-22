// Renders the phone app's screens to PNG files with a made-up library, no game needed:
//   phone_preview.exe <output folder> [cover.png] [program.exe]
// It presses the same buttons the game would send, so it also checks that they lead where they should.
// Build: tools\phone_preview.bat
#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cmath>
#include <cstdio>
#include "../src/phone/phone_ui.h"
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

using namespace phone_ui;
using Microsoft::WRL::ComPtr;

static int failures = 0;
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }

static bool save(const std::wstring& file, const uint32_t* px) {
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

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    const std::wstring out = std::wstring(argv[1]) + L"\\", art = argc > 2 ? argv[2] : L"", exe = argc > 3 ? argv[3] : L"";
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    Screen screen;
    double now = 1, slowest = 0;
    const auto shot = [&](const wchar_t* name) {
        const uint32_t* px = nullptr;
        for (int i = 0; i < 80; ++i) {
            LARGE_INTEGER a, b, f;
            QueryPerformanceFrequency(&f);
            QueryPerformanceCounter(&a);
            px = screen.render(now += .05);
            QueryPerformanceCounter(&b);
            slowest = std::max(slowest, double(b.QuadPart - a.QuadPart) * 1000 / double(f.QuadPart));
            if (!px || !screen.moving()) break;
        }
        check(save(out + name + L".png", px), "rendered");
        if (!px) printf("  %s\n", screen.error().c_str());
    };
    Action act;
    const auto press = [&](Key k, int times = 1, bool held = false) { bool stay = true; while (times--) stay = screen.key(k, held, act); return stay; };

    auto songs = std::make_shared<std::vector<Song>>();
    const struct { const wchar_t* title; const wchar_t* artist; const wchar_t* album; double s; } made[] = {
        {L"Neon Causeway", L"Harbour Lights", L"Night Swim", 214}, {L"Paper Lanterns", L"Harbour Lights", L"Night Swim", 187},
        {L"A Very Long Song Title That Has To Be Cut Somewhere", L"The Unreasonably Long Band Name Orchestra", L"Singles", 305},
        {L"\x6D77\x5CB8\x7DDA", L"\x6708\x591C", L"\x590F", 241}, {L"\x0C28\x0C40 \x0C2A\x0C3E\x0C1F", L"Hyderabad Sessions", L"Live", 268},
        {L"Glass Tide", L"Mira Sol", L"Undertow", 199}, {L"Slow Traffic", L"Mira Sol", L"Undertow", 226}, {L"Last Ferry", L"Mira Sol", L"Undertow", 251},
        {L"Copper Sky", L"Ode & Alder", L"Fields", 178}, {L"Second Exit", L"Ode & Alder", L"Fields", 203}, {L"Untagged recording 04", L"", L"", 0}};
    for (int i = 0; i < 220; ++i) {
        const auto& s = made[i % std::size(made)];
        std::wstring t = s.title;
        if (i >= int(std::size(made))) t += L" " + std::to_wstring(i / std::size(made) + 1);
        songs->push_back({i, t, s.artist, s.album, i % 3 ? L"" : art, s.s});
    }
    auto queue = std::make_shared<std::vector<int>>();
    for (int i = 0; i < 220; ++i) queue->push_back((i * 37) % 220);
    auto words = std::make_shared<std::vector<lyrics::Line>>();
    for (const char* line : {"This is a made-up line", "to show how lyrics sit", "", "a longer one that needs to wrap onto a second row to fit", "short",
        "the line being sung now", "then the next", "and another made-up line", "with one more after", "until the end"})
        words->push_back({double(words->size() * 10), line});

    Model m;
    m.nothing = true;
    m.pages = {L"Music"};
    screen.setModel(m);
    screen.open();
    shot(L"01-nothing");
    press(Key::Right, 2); check(screen.tab() == Tab::Library, "right from the last button opens Library");
    shot(L"02-library-no-folder");
    press(Key::Down); press(Key::Ok); check(act.act == Act::Browse && act.exe == L"PC" && screen.tab() == Tab::Sources, "without a folder, Library leads to picking one");
    screen.openTab(Tab::Library); press(Key::Up);
    check(press(Key::Back) && screen.tab() == Tab::Playing, "Back goes to Playing first");
    check(!press(Key::Back), "Back from Playing leaves the app");

    m.nothing = false; m.local = true; m.playing = false; m.shuffle = true; m.folderSet = true;
    m.source = L"Local Files"; m.output = L"Car radio"; m.title = L"Neon Causeway"; m.artist = L"Harbour Lights"; m.album = L"Night Swim"; m.art = art;
    m.position = 53; m.duration = 214; m.stamp = GetTickCount64(); m.songs = songs; m.queue = queue; m.queueAt = 0; m.songId = 0; m.lyrics = words; m.volume = 60;
    m.apps = {{L"chrome.exe", L"Chrome", exe, true}, {L"Spotify.exe", L"Spotify", L"", false}, {L"Discord.exe", L"Discord", L"", false}, {L"vlc.exe", L"VLC", L"", true}};
    using SK = Setting::Kind;
    m.pages = {L"Music", L"Lyrics", L"Headphones and boombox", L"Player card", L"This app"};
    m.pageNotes = {L"D:\\Music", L"Bahnschrift, Fade", L"Headphones", L"On change", L"Bahnschrift, Cover Color"};
    m.settings = {{1000, 0, SK::Folder, L"Music folder", L"Music", false}, {0, 0, SK::Switch, L"Shuffle", L"", true}, {1, 0, SK::Value, L"Crossfade", L"3 s", true},
        {2, 0, SK::Switch, L"Even out loudness", L"", true}, {3, 0, SK::Switch, L"Mood folders", L"", false}, {10, 1, SK::Switch, L"Show on screen", L"", true},
        {11, 1, SK::Value, L"Font", L"Bahnschrift", true}, {12, 1, SK::Value, L"Animation", L"Sing-Along", true}, {13, 1, SK::Value, L"Behind the text", L"Shadow", true},
        {14, 1, SK::Value, L"A setting with a very long name that must be cut", L"With a value that is long too, far too long", true},
        {15, 1, SK::Switch, L"Show the next line", L"", false}, {16, 1, SK::Value, L"Size", L"24", true}};
    m.folderPath = L"D:\\Music";
    screen.setModel(m);
    screen.open();
    shot(L"03-playing-local");
    press(Key::Ok); check(act.act == Act::Toggle, "A plays or pauses");
    press(Key::Up); press(Key::Ok); check(act.act == Act::Toggle, "without a way to seek, nothing is above the buttons");
    m.seekable = true; screen.setModel(m); press(Key::Up); shot(L"03d-playing-seek");
    press(Key::Right, 3); check(act.act == Act::None && screen.tab() == Tab::Playing, "right on the seek bar only moves the mark");
    check(!screen.settle(GetTickCount64(), act), "nothing jumps while it is being moved");
    check(screen.settle(GetTickCount64() + 400, act) && act.act == Act::Seek && std::abs(act.seconds - 83) < .1, "left alone, the song goes there once");
    check(!screen.settle(GetTickCount64() + 900, act), "and only once");
    screen.setModel(m); press(Key::Left); check(screen.settle(GetTickCount64() + 400, act) && std::abs(act.seconds - 73) < .1, "the next press goes on from there");
    press(Key::Right, 200, true); check(screen.settle(GetTickCount64() + 400, act) && std::abs(act.seconds - 213) < .1, "held, it stops just before the end");
    shot(L"03e-playing-seek-end");
    press(Key::Left); m.title = L"Another"; screen.setModel(m); check(!screen.settle(GetTickCount64() + 400, act), "a new song drops a place picked in the old one"); m.title = L"Neon Causeway"; screen.setModel(m);
    press(Key::Ok); check(act.act == Act::Toggle, "A on the seek bar plays or pauses");
    press(Key::Down); press(Key::Ok); check(act.act == Act::Toggle, "down goes back to play");
    press(Key::Down); shot(L"03a-playing-volume");
    press(Key::Right); check(act.act == Act::Louder && screen.tab() == Tab::Playing, "right on the volume turns it up");
    press(Key::Left, 3, true); check(act.act == Act::Quieter && screen.tab() == Tab::Playing, "held left keeps turning it down");
    press(Key::Ok); check(act.act == Act::Mute, "A on the volume mutes");
    press(Key::Up); press(Key::Left, 2); press(Key::Ok); check(act.act == Act::Shuffle, "shuffle is at the left end");
    press(Key::Right, 4); press(Key::Ok); check(act.act == Act::Repeat, "repeat at the right end"); shot(L"03c-playing-repeat");
    press(Key::Down);
    press(Key::Down); press(Key::Ok); check(act.act == Act::OnPhone, "down again reaches the output in use: the phone");
    m.output = L"Phone"; m.playing = true; screen.setModel(m); shot(L"03b-playing-phone");
    press(Key::Right); press(Key::Ok); check(act.act == Act::OnBoombox, "right of it is the boombox");
    m.boombox = true; m.toPhone = false; m.output = L"Boombox"; screen.setModel(m);
    shot(L"04-playing-boombox");
    press(Key::Right); press(Key::Ok); check(act.act == Act::Boombox, "with one out, Pick up is after it");
    press(Key::Right); check(screen.tab() == Tab::Library, "right from there opens Library");
    m.title = L"Against All Odds (Take a Look at Me Now) [Live from the Serious Tour 1990]"; m.artist = L"Phil Collins"; screen.setModel(m); screen.open(); shot(L"04b-playing-long");
    m.title = L"Neon Causeway"; m.artist = L"Harbour Lights"; screen.setModel(m); screen.openTab(Tab::Library);
    shot(L"05-library");
    press(Key::Ok); check(act.act == Act::None, "Add a link opens"); shot(L"05b-links-empty");
    press(Key::Ok); check(act.act == Act::Paste, "A on Paste link pastes");
    press(Key::Down); press(Key::Ok); check(act.act == Act::PasteList, "below it, Paste playlist takes the whole list"); press(Key::Up);
    using DS = Download::State;
    m.notice = L"Added";
    m.downloads = {{4, L"YouTube playlist", L"", L"", DS::Waiting, -1}, {3, L"A Long Upload Title That Runs Past The Edge (Official Video)", L"", L"3 of 25", DS::Running, 43},
        {2, L"\x6D77\x5CB8\x7DDA", L"24 songs in your library, 1 didn't work", L"", DS::Done, 100}, {1, L"Some Upload", L"That video is unavailable or private.", L"", DS::Failed, 12}};
    screen.setModel(m); press(Key::Down, 3); shot(L"05c-links");
    press(Key::Ok); check(act.act == Act::Download && act.id == 3, "A on a running download asks to stop it");
    m.songs = std::make_shared<std::vector<Song>>(*songs); screen.setModel(m); press(Key::Ok);
    check(act.act == Act::Download && act.id == 3, "a finished download's rescan leaves the list open");
    press(Key::Back); shot(L"05d-library-downloading");
    press(Key::Down); press(Key::Ok); check(act.act == Act::PlaySong && act.id == -1 && act.scope.empty(), "Shuffle all plays the whole library");
    press(Key::Down); press(Key::Ok); shot(L"06-artists");
    check(press(Key::Right) && screen.tab() == Tab::Queue && press(Key::Left) && screen.tab() == Tab::Library, "tabs turn and come back");
    press(Key::Ok); shot(L"07-artist");
    press(Key::Down); press(Key::Ok); check(act.act == Act::PlaySong && act.id >= 0 && !act.scope.empty(), "a song in an artist keeps the queue to that artist");
    press(Key::Back, 2); press(Key::Down); press(Key::Ok); shot(L"08-albums");
    press(Key::Back); press(Key::Down, 14, true); shot(L"09-library-fast");
    press(Key::Ok); check(act.act == Act::PlaySong && act.id >= 0 && act.scope.empty(), "a song in the full list queues the library");
    press(Key::Right); shot(L"10-queue");
    press(Key::Down); press(Key::Ok); check(act.act == Act::PlayQueued && act.id == 37, "a queued song is jumped to");
    press(Key::Right); shot(L"11-lyrics");
    press(Key::Right); shot(L"12-apps");
    press(Key::Ok); check(act.act == Act::None, "Settings opens"); shot(L"12a-settings");
    press(Key::Ok); shot(L"12b-settings-music");
    press(Key::Down); press(Key::Ok); check(act.act == Act::Set && act.id == 0 && act.dir == 0, "A flips a switch");
    press(Key::Down); press(Key::Right); check(act.act == Act::Set && act.id == 1 && act.dir == 1 && screen.tab() == Tab::Sources, "right turns a value up, not the tab");
    press(Key::Left, 2, true); check(act.act == Act::Set && act.dir == -1, "held left keeps turning it down");
    press(Key::Up, 2); press(Key::Right); check(act.act == Act::None, "the folder has nothing left or right");
    press(Key::Ok); check(act.act == Act::Browse && act.exe == L"D:\\Music", "the folder opens where the music is"); shot(L"12c-folder-reading");
    m.folder = std::make_shared<Folder>(Folder{L"D:\\Music", L"D:\\", {L"Albums", L"Anime", L"Party", L"\x6D77\x5CB8"}, 12, true}); screen.setModel(m); shot(L"12d-folder");
    press(Key::Down, 4); press(Key::Ok); check(act.act == Act::Browse && act.exe == L"D:\\Music\\Anime", "a folder opens");
    m.folder = std::make_shared<Folder>(Folder{L"D:\\Music\\Anime", L"D:\\Music", {}, 0, true}); screen.setModel(m); shot(L"12e-folder-empty");
    press(Key::Back); check(act.act == Act::Browse && act.exe == L"D:\\Music", "Back goes to the folder before");
    press(Key::Up, 3); press(Key::Ok); check(act.act == Act::Browse && act.exe == L"D:\\", "Up one level goes to the drive");
    m.folder = std::make_shared<Folder>(Folder{L"D:\\", L"PC", {L"Music"}, 0, true}); screen.setModel(m);
    press(Key::Down, 3); press(Key::Ok); check(act.exe == L"D:\\Music", "no doubled backslash under a drive");
    m.folder = std::make_shared<Folder>(Folder{L"D:\\Music", L"D:\\", {L"Albums"}, 12, true}); screen.setModel(m);
    Action opened; check(screen.showFolder(L"E:\\Gone", opened) && opened.act == Act::Browse, "a pasted path opens");
    m.folder = std::make_shared<Folder>(Folder{L"E:\\Gone", L"E:\\", {}, 0, false}); screen.setModel(m); shot(L"12f-folder-gone");
    press(Key::Back); m.folder = std::make_shared<Folder>(Folder{L"D:\\Music", L"D:\\", {L"Albums"}, 12, true}); screen.setModel(m);
    press(Key::Up, 9); press(Key::Ok); check(act.act == Act::UseFolder && act.exe == L"D:\\Music", "Use this folder uses it"); shot(L"12g-back-on-music");
    press(Key::Back); press(Key::Down); press(Key::Ok); shot(L"12h-settings-lyrics"); press(Key::Down, 4); shot(L"12i-settings-long");
    for (int f = 1; f < 5; ++f) { m.font = f; m.colour = f; screen.setModel(m); shot((L"12j-font-" + std::to_wstring(f)).c_str()); }
    m.font = m.colour = 0; screen.setModel(m);
    press(Key::Back); press(Key::Left); check(screen.tab() == Tab::Lyrics, "left on the list of pages turns the tab"); press(Key::Right);
    press(Key::Down, 3); press(Key::Ok); check(act.act == Act::UseApp && act.exe == L"chrome.exe", "picking Chrome routes Chrome");
    m.volume = -1; m.local = false; m.app = L"chrome.exe"; m.source = L"Chrome"; m.title = L"Some Video, Official Upload"; m.artist = L"A Channel"; m.art = L""; m.lyrics = nullptr;
    screen.setModel(m); shot(L"13-apps-chrome");
    m.apps[0].active = false; screen.setModel(m); press(Key::Ok); check(act.exe == L"chrome.exe", "the pick stays on Chrome when it goes quiet");
    press(Key::Left); shot(L"14-lyrics-none");
    press(Key::Left); shot(L"15-queue-app");
    screen.open(); shot(L"16-playing-app");
    press(Key::Left, 4); check(screen.tab() == Tab::Playing, "nothing left of Playing");
    press(Key::Ok); check(act.act == Act::Previous, "an app has no shuffle to land on");
    screen.open(); press(Key::Down, 2);
    m.onFoot = false; m.output = L"Car radio"; screen.setModel(m); press(Key::Ok); check(act.act == Act::Toggle, "getting into a car takes the output row away");
    shot(L"16b-playing-car");
    m.apps.clear(); screen.setModel(m); screen.openTab(Tab::Sources); shot(L"17-apps-none");
    check(save(out + L"18-name.png", screen.renderName()), "the name pill is rendered");
    printf("slowest frame %.1f ms, %d failure(s)\n", slowest, failures);
    return failures ? 1 : 0;
}
