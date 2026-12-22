// queue_test <music folder> <data folder>: picking songs, albums and queue places, as the phone app does. No sound.
// cl /std:c++17 /EHsc /MT /utf-8 /I..\..\src /I..\..\src\library /I..\..\src\audio /I..\..\src\screen queue_test.cpp ..\..\src\library\player.cpp ..\..\src\audio\vorbis_impl.c
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include "player.h"

static int failures = 0;
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }
static void settle() {   // let the worker take the command, and pull a little audio so the new song is the one heard
    short buf[480 * 2];
    for (int i = 0; i < 30; ++i) { Sleep(10); player::read(buf, 480); }
}
static int heard() { const auto q = player::queue(); return q.at >= 0 ? q.songs[size_t(q.at)] : -1; }

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
    check(player::library() && player::library()->empty(), "no library before the player starts");
    player::Settings s;
    s.shuffle = false; s.autoplay = false; s.level = false; s.crossfade = 0;
    player::start(argv[1], argv[2], s, nullptr);
    for (int i = 0; i < 300 && !player::status().ready; ++i) Sleep(20);
    const auto songs = player::library();
    check(songs->size() == 5, "all five test songs are listed");
    check(songs == player::library(), "the list is the same until something changes");
    if (songs->size() < 5) { player::stop(); return 1; }
    std::vector<int> album;
    for (const auto& song : *songs) if (song.file.find(L"\\Album\\") != std::wstring::npos) album.push_back(song.id);
    check(album.size() == 2, "two of them are the album");

    player::playSong(songs->back().id);
    settle();
    check(player::status().playing && heard() == songs->back().id, "a song picked from the library plays");
    check(player::queue().songs.size() == 5 && !player::queue().scoped, "with the whole library queued");

    player::playSong(album[1], album);
    settle();
    auto q = player::queue();
    check(heard() == album[1] && q.scoped && q.songs.size() == 2, "a song picked in an album queues only the album");
    player::next();
    settle();
    check(heard() == album[0], "next goes round the album");
    player::setMood(player::Mood::Chase, false);
    settle();
    check(player::queue().songs.size() == 2, "a mood change leaves the pick alone");
    player::setMood(player::Mood::Normal, false);
    player::setShuffle(true);
    settle();
    check(player::queue().songs.size() == 2 && player::status().shuffle, "shuffle stays inside the album");
    player::setShuffle(false);

    player::playSong(-1);
    settle();
    q = player::queue();
    check(q.songs.size() == 5 && !q.scoped && q.at == 0, "play all goes back to the whole library, from the top");
    player::playQueued(q.songs[3]);
    settle();
    check(heard() == q.songs[3], "a queued song is jumped to");
    player::playSong(99999);
    player::playQueued(-7);
    settle();
    check(heard() == q.songs[3], "an unknown song changes nothing");
    player::playSong(-1, {99999});
    settle();
    check(player::queue().songs.size() == 5, "a pick with nothing left in it falls back to the library");
    player::stop();
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
