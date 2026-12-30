// Offline regression checks. Compile with MSVC /std:c++17 /EHsc /utf-8 /I..\src\screen from tests.
#include "../src/phone/phone_ui.cpp"
#include "../src/library/folders.h"
#include <cstdio>

using namespace phone_ui;
int main() {
    int failed = 0;
    const auto check = [&](bool ok, const char* name) {
        if (!ok) { ++failed; std::printf("FAIL %s\n", name); }
    };
    check(folders::under(L"D:\\", L"D:\\\\Sets\\Summer\\song.mp3") == L"Sets\\Summer", "drive root and duplicate separator");
    check(folders::under(L"C:\\Music", L"C:\\Music\\\\Party\\song.mp3") == L"Party", "scanner added separator to pasted path");
    check(folders::under(L"C:\\Music", L"C:\\Music\\song.mp3").empty(), "song directly under root");
    check(folders::under(L"C:\\Music", L"C:\\MusicExtra\\Funk\\song.mp3") == L"Funk", "shortcut outside root");
    std::vector<std::wstring> paths;
    playlistPaths(L"\\Mix\\\\Night\\", [&](const auto& path) { paths.push_back(path); });
    check(paths == std::vector<std::wstring>{L"Mix", L"Mix\\Night"}, "playlist paths always advance past separators");
    Model m;
    m.local = m.folderSet = true;
    auto songs = std::make_shared<std::vector<Song>>();
    songs->push_back({1, L"Live", L"Singer", L"Album", L"", 120, L"B\\Night", L"B\\Night\\02.mp3"});
    songs->push_back({2, L"Live", L"Singer", L"Album", L"", 120, L"B\\Night", L"B\\Night\\01.mp3"});
    songs->push_back({3, L"Song", L"Guest", L"Else", L"", 120, L"A\\Night", L"A\\Night\\01.mp3"});
    m.songs = songs;
    auto lists = playlistRows(m);
    check(lists->size() == 4 && lists->at(2).songs->size() == 2, "nested playlists and parent scope");
    List all{L"Playlists", lists, 3};
    List selected{L"Night", playlistSongs(m, *lists->at(3).songs), 1};
    check(selected.rows->at(1).id == 2, "playlist follows file order");
    auto more = std::make_shared<std::vector<Song>>(*songs);
    more->push_back({4, L"Live", L"Singer", L"Album", L"", 120, L"B\\Night", L"B\\Night\\00.mp3"});
    more->push_back({5, L"Before", L"Guest", L"Else", L"", 120, L"AB\\Night", L"AB\\Night\\02.mp3"});
    Model added = m;
    added.songs = more;
    replaceRows(all, playlistRows(added));
    check(all.rows->at(all.at).folder == L"B\\Night", "same playlist name in different folders after rescan");
    replaceRows(selected, playlistSongs(added, {1,2,4}));
    check(selected.rows->at(selected.at).id == 2, "keep selected track when same-title song appears");

    Screen s;
    const auto press = [&](Key k) { Action a; s.key(k, false, a, true); return a; };
    s.turnTab(1);
    press(Key::Down);
    s.open();
    m.pages = {L"Music"};
    m.settings = {{42, 0, Setting::Kind::Value, L"Fade", L"3 s"}};
    s.setModel(m);
    s.openTab(Tab::Sources);
    press(Key::Ok); press(Key::Ok);
    s.turnTab(1); s.turnTab(-1);
    check(press(Key::Right).act == Act::Set, "bumper tabs preserve open settings");
    s.openTab(Tab::Library);
    for (int i=0; i<6; ++i) press(Key::Up);
    for (int i=0; i<3; ++i) press(Key::Down);
    press(Key::Ok); press(Key::Down); press(Key::Ok);
    check(press(Key::Ok).scope.size() == 2, "artist group opened");
    s.setModel(added);
    check(press(Key::Ok).scope.size() == 3, "artist group refreshes while open");
    s.openTab(Tab::Library);
    for (int i=0; i<6; ++i) press(Key::Up);
    press(Key::Ok); press(Key::Ok);
    check(s.typing(), "phone keyboard opened");
    s.turnTab(-1);
    s.openTab(Tab::Library);
    press(Key::Ok);
    check(s.typing(), "search box reopened");
    press(Key::Back);
    check(!s.typing(), "reopening phone clears previous on-screen keyboard");
    if (!failed) std::puts("All playlist and navigation checks passed");
    return failed;
}
