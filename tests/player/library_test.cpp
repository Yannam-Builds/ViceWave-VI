// The library as the add-on uses it: resuming a song with a Japanese name, files edited while it runs, and answers that
// never wait. Makes its own songs in a temporary folder.
//   cl /std:c++17 /EHsc /utf-8 /I..\..\src /I..\..\src\library /I..\..\src\audio /I..\..\src\screen library_test.cpp ..\..\src\library\player.cpp ..\..\src\audio\vorbis_impl.c
#define NOMINMAX
#include <windows.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>
#include "player.h"

static int failures = 0;
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }
static void put(const std::wstring& file, const std::string& bytes) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, file.c_str(), L"wb") || !f) return;
    fwrite(bytes.data(), 1, bytes.size(), f);
    fclose(f);
}
static std::string wave(int seconds) {
    const uint32_t data = uint32_t(seconds) * 48000 * 4, riff = data + 36, rate = 48000, per = 192000, sixteen = 16;
    const uint16_t pcm = 1, two = 2, four = 4, bits = 16;
    std::string s = "RIFF";
    const auto add = [&](const auto& v) { s.append(reinterpret_cast<const char*>(&v), sizeof v); };
    add(riff); s += "WAVEfmt "; add(sixteen); add(pcm); add(two); add(rate); add(per); add(four); add(bits); s += "data"; add(data);
    s.resize(s.size() + data, 1);
    return s;
}
static bool shortcut(const std::wstring& link, const std::wstring& target) {
    Microsoft::WRL::ComPtr<IShellLinkW> shell;
    Microsoft::WRL::ComPtr<IPersistFile> file;
    return SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shell))) &&
        SUCCEEDED(shell->SetPath(target.c_str())) && SUCCEEDED(shell.As(&file)) && SUCCEEDED(file->Save(link.c_str(), TRUE));
}
static void listen(double seconds) {   // like the game: a tick 60 times a second, which must not wait
    static double worst = 0;
static int slow = 0;
    std::vector<short> out(1600);
    LARGE_INTEGER f, a, b;
    QueryPerformanceFrequency(&f);
    for (int i = 0; i < int(seconds * 60); ++i) {
        player::tryRead(out.data(), 800);
        QueryPerformanceCounter(&a);
        player::status(); player::queue(); player::library(); player::setMood(player::Mood::Normal);
        QueryPerformanceCounter(&b);
        const double ms = double(b.QuadPart - a.QuadPart) * 1000 / double(f.QuadPart);
        if (ms > 4) ++slow;
        if (ms > worst) { worst = ms; printf("        slowest answer so far: %.2f ms\n", ms); }
        Sleep(16);
    }
    check(slow <= 3 && worst < 60, "no answer kept the game waiting");   // Windows may pause the test itself now and then
}

int main() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    const std::wstring root = std::wstring(temp) + L"vw-library-" + std::to_wstring(GetCurrentProcessId()), music = root + L"\\music", data = root + L"\\data";
    CreateDirectoryW(root.c_str(), nullptr); CreateDirectoryW(music.c_str(), nullptr); CreateDirectoryW(data.c_str(), nullptr);
    const std::wstring japanese = music + L"\\\u591c\u306b\u99c6\u3051\u308b.wav";
    put(music + L"\\a first song.wav", wave(40));
    put(japanese, wave(40));
    player::Settings s;
    s.shuffle = false; s.rememberPosition = true; s.level = false; s.lookUp = false; s.radioClock = false;
    const auto start = [&] {
        player::start(music, data, s, nullptr);
        for (int i = 0; i < 300 && !player::status().ready; ++i) Sleep(20);
        for (int i = 0; i < 100 && player::status().file.empty(); ++i) Sleep(20);
    };
    start();
    check(player::status().songs == 2, "both songs are there");
    for (const auto& song : *player::library()) if (song.file == japanese) player::playSong(song.id);
    listen(2);
    check(player::status().file == japanese, "the second one plays");
    const auto lrc = japanese.substr(0, japanese.size() - 4) + L".lrc";
    check(!player::status().hasLyrics, "without lyrics yet");
    put(lrc, "[00:00.50]<00:00.50>one <00:00.80>two\n");
    listen(3.5);
    std::vector<lyrics::Line> lines;
    check(player::status().hasLyrics && player::songLyrics(japanese, lines) && lines.size() == 1 && lines[0].words.size() == 2, "lyrics added while it runs are read");
    check(player::status().songs == 2, "and it isn't in the list twice");
    player::stop();
    start();
    const auto st = player::status();
    check(st.file == japanese && st.position > 3, "the next start resumes it where it was");
    player::stop();
    put(japanese, wave(41));
    start();
    check(player::status().position < 1, "a different size at the same path discards the old time");
    player::stop();
    put(data + L"\\player-state.ini", "\xef\xbb\xbf[Player]\r\nSong=" +
        std::filesystem::path(music).u8string() + "\\a first song.wav\r\nPosition=11.5\r\nPlaylist=\r\n");
    start();
    check(player::status().position >= 11, "2.1.0 UTF-8 state without Size resumes");
    player::stop();
    const auto folder = music + L"\\sets", mix = folder + L"\\long.wav", other = folder + L"\\short.wav";
    CreateDirectoryW(folder.c_str(), nullptr);
    put(mix, wave(610)); put(other, wave(40));
    start();
    // Library/status/queue read non-blocking snapshots. Wait for the worker to
    // publish the requested state, including after a cold Media Foundation start.
    const auto waitFor = [](auto predicate) {
        for (int i = 0; i < 250; ++i) { if (predicate()) return true; Sleep(20); }
        return false;
    };
    int a = -1, b = -1;
    const auto ids = [&] {
        a = b = -1;
        check(waitFor([&] {
        const auto list = player::library();
        for (const auto& x : *list) { if (x.file == mix) a = x.id; if (x.file == other) b = x.id; }
        return a >= 0 && b >= 0;
        }), "test tracks indexed");
    };
    ids();
    player::playSong(a); player::seekTo(121);
    check(waitFor([&]{return player::status().file == mix && player::status().position >= 120;}), "mix seek completed");
    player::playSong(b, {a,b}, L"sets"); player::seekTo(14);
    check(waitFor([&]{return player::status().file == other && player::status().position >= 13;}), "playlist seek completed");
    player::stop(); start(); ids();
    check(waitFor([&]{return player::resumePoint().song == a && player::resumePoint().seconds >= 120;}), "phone suggests the interrupted mix");
    check(waitFor([&]{return player::status().file == other && player::queue().songs.size()==2;}), "restored playlist scope");
    player::playSong(a);
    check(waitFor([&]{return player::resumePoint().song == b && player::resumePoint().folder == L"sets";}), "phone offers a separate folder");
    check(waitFor([&]{return player::status().file == mix && player::status().position >= 120;}), "long mix has a separate bookmark");
    player::playSong(-1,{a,b},L"sets");
    check(waitFor([&]{return player::status().file == other && player::status().position >= 13;}), "play all restores the folder bookmark");
    player::playSong(b,{a,b},L"sets");
    check(waitFor([&]{return player::status().position < 1;}), "explicit short track restarts");
    player::seekTo(8);
    check(waitFor([&]{return player::status().position >= 8;}), "folder position set");
    const auto added = folder + L"\\added.wav";
    put(added, wave(30));
    check(waitFor([&]{return player::queue().songs.size() == 3;}), "folder takes in a new song");
    check(player::status().file == other && player::status().position >= 8, "rescan keeps the current recording and position");
    DeleteFileW(added.c_str());
    check(waitFor([&]{return player::queue().songs.size() == 2 && player::status().songs == 4;}), "removed song leaves the folder queue");
    player::stop();

    for (const std::wstring name : {L"East", L"West"}) {
        const auto target = root + L"\\" + name;
        CreateDirectoryW(target.c_str(), nullptr);
        CreateDirectoryW((target + L"\\Live").c_str(), nullptr);
        put(target + L"\\Live\\one.wav", wave(30));
        check(shortcut(music + L"\\" + name + L".lnk", target), "created folder shortcut");
    }
    start();
    int east = -1, west = -1;
    check(waitFor([&]{
        const auto list = player::library();
        for (const auto& x : *list) {
            if (x.folder == L"East\\Live") east = x.id;
            if (x.folder == L"West\\Live") west = x.id;
        }
        return east >= 0 && west >= 0 && east != west;
    }), "shortcut names separate the two Live folders");
    player::playSong(east, {east}, L"East\\Live");
    player::seekTo(9);
    check(waitFor([&]{return player::status().file == root + L"\\East\\Live\\one.wav" && player::status().position >= 9;}), "linked track playing");
    player::stop(); start();
    check(waitFor([&]{return player::queue().scoped && player::queue().songs.size() == 1 && player::status().position >= 9;}), "only the saved shortcut folder resumes");
    player::playSong(west, {west}, L"West\\Live");
    check(waitFor([&]{return player::resumePoint().folder == L"East\\Live";}), "linked folders have separate bookmarks");
    player::stop();
    for (const std::wstring name : {L"East", L"West"}) {
        const auto target = root + L"\\" + name;
        DeleteFileW((music + L"\\" + name + L".lnk").c_str());
        DeleteFileW((target + L"\\Live\\one.wav").c_str());
        RemoveDirectoryW((target + L"\\Live").c_str());
        RemoveDirectoryW(target.c_str());
    }
    DeleteFileW(mix.c_str()); DeleteFileW(other.c_str()); RemoveDirectoryW(folder.c_str());
    DeleteFileW((data + L"\\resume.tsv").c_str());
    // The file older versions wrote.
    DeleteFileW((data + L"\\player-state.ini").c_str());
    WritePrivateProfileStringW(L"Player", L"Song", (music + L"\\a first song.wav").c_str(), (data + L"\\player-state.ini").c_str());
    WritePrivateProfileStringW(L"Player", L"Position", L"12.5", (data + L"\\player-state.ini").c_str());
    start();
    check(player::status().file == music + L"\\a first song.wav" && player::status().position >= 12, "and one saved by 2.0.0");
    player::stop();
    for (const auto& f : {lrc, japanese, music + L"\\a first song.wav", data + L"\\player-state.ini"}) DeleteFileW(f.c_str());
    RemoveDirectoryW((data + L"\\covers").c_str()); RemoveDirectoryW(data.c_str()); RemoveDirectoryW(music.c_str()); RemoveDirectoryW(root.c_str());
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
