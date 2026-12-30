// queue_test <music folder> <data folder>: picking songs, albums and queue places, as the phone app does. No sound.
// cl /std:c++17 /EHsc /MT /utf-8 /I..\..\src /I..\..\src\library /I..\..\src\audio /I..\..\src\screen queue_test.cpp ..\..\src\library\player.cpp ..\..\src\audio\vorbis_impl.c
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include "player.h"

static int failures = 0;
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }
// Lets the worker take the command, and pulls a little audio so the new song is the one heard. Asks all the time, as the
// game does each frame: while the player opens a song it gives its last answer, which would be an old one here.
static void settle() {
    short buf[480 * 2];
    for (int i = 0; i < 30; ++i) { Sleep(10); player::read(buf, 480); player::status(); player::queue(); player::library(); }
}
static int heard() { const auto q = player::queue(); return q.at >= 0 ? q.songs[size_t(q.at)] : -1; }

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
    check(player::library() && player::library()->empty(), "no library before the player starts");
    player::Settings s;
    s.shuffle = false; s.autoplay = false; s.level = false; s.crossfade = 0;
    player::start(argv[1], argv[2], s, nullptr);
    for (int i = 0; i < 300 && !player::status().ready; ++i) Sleep(20);
    // ready and the first non-busy library snapshot can arrive on different ticks.
    for (int i = 0; i < 250 && player::library()->empty(); ++i) Sleep(20);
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
    if (argc > 3) {   // a song from outside the library, as the phone's search plays them
        const auto before = player::library();
        player::playSong(before->front().id);
        settle();
        player::playFile({argv[3], L"", "Found", "Someone", {}});
        settle();
        auto st = player::status();
        printf("  playing %d, \"%s\", %.1f of %.1f s\n", st.playing, st.title.c_str(), st.position, st.length);
        check(st.playing && st.title == "Found" && st.file == argv[3] && st.length > 0, "a file from outside plays");
        check(player::library() == before, "and stays out of the library");
        q = player::queue();
        const auto size = q.songs.size();
        check(size == before->size() + 1, "it is in the queue after the song before it");
        player::seekTo(st.length / 2);
        settle();
        check(player::status().title == "Found" && player::status().position > st.length / 3, "it can be sought in");
        player::Settings mix = s;
        mix.shuffle = true;
        player::configure(mix);
        settle();
        check(player::status().title == "Found", "shuffle leaves it playing");
        player::playFile({argv[3], L"", "Found", "Someone", {}});
        settle();
        check(player::queue().songs.size() == size, "played again it is there once");
        // The next searched ones: from here on argv[4] and argv[5], short files.
        if (argc > 5) {
            const player::File one{argv[4], L"", "One", "Someone", {}}, two{argv[5], L"", "Two", "Someone", {{0, 5}, {9, 12}}};
            mix.shuffle = false; mix.crossfade = 0;
            player::configure(mix);
            player::playFile(one);
            player::holdFiles(true);
            settle();
            const double length = player::status().length;
            const auto play = [&](double seconds) {   // hear that much
                short buf[4800 * 2];
                for (double left = seconds; left > 0;) { const size_t n = player::read(buf, 4800); left -= double(n) / 48000; if (!n) { Sleep(5); left -= .005; } }
                for (int i = 0; i < 40; ++i) { Sleep(2); player::status(); player::queue(); }
            };
            player::seekTo(length - 2);
            settle();
            play(4);
            check(player::status().title == "One", "at its end it waits for the next, not yours");
            player::queueFile(two);
            play(1);
            st = player::status();
            check(st.title == "Two" && st.playing, "which plays as soon as it is here");
            check(st.length > length - 8.2 && st.length < length - 7.8, "without the parts left out");
            check(st.position < 2, "from the first part that is music");
            player::seekTo(6);
            settle();
            play(1);
            check(player::status().position > 6.5 && player::status().position < 9, "and sought in as what is left");
            player::queueFile(one);
            player::queueFile(one);
            settle();
            check(player::queue().songs.size() == before->size() + 3, "queued twice it is there once, besides the time it was played");
            mix.shuffle = true;
            player::configure(mix);
            settle();
            player::next();
            settle();
            check(player::status().title == "One", "shuffle leaves the searched ones in their place");
            player::holdFiles(false);
            player::seekTo(length - 1);
            settle();
            play(3);
            check(player::status().title != "One" && player::status().title != "Two", "with no more to come your own go on");
            player::playFile(two);
            settle();
        }
        player::next();
        settle();
        check(player::status().title != "Found" && player::status().title != "Two" && player::status().playing, "then your own songs go on");
        check(!player::status().file.empty() && player::library()->size() == before->size(), "with the library as it was");
    }
    player::stop();

    // A folder picked on the phone, with a searched song playing and one queued behind it.
    const std::wstring root = std::wstring(argv[2]) + L"\\rescan-" + std::to_wstring(GetCurrentProcessId()), folder = root + L"\\Sets";
    CreateDirectoryW(root.c_str(), nullptr);
    CreateDirectoryW(folder.c_str(), nullptr);
    const auto copy = [&](const wchar_t* name) {
        const auto& file = songs->front().file;
        const auto path = folder + L"\\" + name + file.substr(file.find_last_of(L'.'));
        check(CopyFileW(file.c_str(), path.c_str(), TRUE) != 0, "copied folder fixture");
        return path;
    };
    const auto original = copy(L"first");
    s.shuffle = true;
    player::start(root, argv[2], s, nullptr);
    for (int i = 0; i < 300 && player::library()->empty(); ++i) Sleep(20);
    player::playSong(0, {0}, L"sets");
    player::playFile({songs->front().file, L"", "Playing", "", {}});
    player::queueFile({songs->back().file, L"", "By hand", "", {}});
    settle();
    const auto prior = player::queue();
    const auto added = copy(L"second");
    for (int i = 0; i < 300 && player::queue().songs.size() != 4; ++i) Sleep(20);
    q = player::queue();
    check(prior.songs.size() == 3 && q.songs.size() == 4 && q.at == prior.at &&
        std::equal(prior.songs.begin(), prior.songs.end(), q.songs.begin()) &&
        player::status().title == "Playing", "shuffle adds after the current and hand-queued songs");
    player::next();
    settle();
    check(player::status().title == "By hand", "the hand-queued song still plays next");
    player::stop();
    DeleteFileW(added.c_str()); DeleteFileW(original.c_str());
    RemoveDirectoryW(folder.c_str()); RemoveDirectoryW(root.c_str());
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
