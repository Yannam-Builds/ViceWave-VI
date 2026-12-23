// youtube <words>: the phone's search and a result's sound, for real. Put yt-dlp.exe, ffmpeg.exe and qjs.exe in a
// ViceWaveTools folder beside the folder this runs from. Without words: only what needs no internet.
// cl /std:c++17 /EHsc /utf-8 /I..\src youtube.cpp user32.lib
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include "../src/library/youtube.h"

static int failures = 0;
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }

int wmain(int argc, wchar_t** argv) {
    youtube::Hit h;
    check(youtube::readHit("VW|ZRtdQ81jPUQ\t226.0\tYOASOBI and Echoes\tNeon - Idol (Official Video)", h) && h.title == L"Idol" && h.artist == L"Neon" && h.seconds == 226, "a result");
    check(!youtube::readHit("VW|ZRtdQ81jPUQ\tNA\tA\tLive now", h), "a live stream is left out");
    check(!youtube::readHit("VW|ZRtdQ81jPUQ\t40000\tA\tTen hours", h), "so is ten hours");
    check(!youtube::readHit("VW|..\\evil\t10\tA\tB", h) && !youtube::readHit("WARNING: x", h), "and anything that isn't a video");
    check(youtube::why("ERROR: [youtube] x: Sign in to confirm your age.") == L"Age-restricted, needs a YouTube sign-in", "why it failed");
    net::allow(false);
    youtube::search(L"x");
    check(!youtube::results().searching && !youtube::results().note.empty(), "Offline Mode: nothing is asked");
    {
        const auto v = json::read("{\"a\":[1,-2.5e3,true,null,\"\\u00e9\\ud83c\\udfb5\\n\"],\"b\":{\"a\":\"x\"}}");
        check(v["a"][1].text == "-2.5e3" && !v["a"][3] && v["a"][4].text == "\xC3\xA9\xF0\x9F\x8E\xB5\n" && v["b"]["a"].text == "x" && !v["c"]["d"][7], "JSON");
        bool all = true;
        for (const char* bad : {"", "{", "[1,", "{\"a\" 1}", "\"x", "[1] 2", "{\"a\":\\u12}", "nope"}) all &= !json::read(bad);
        check(all && !json::read(std::string(100000, '[')), "broken JSON is nothing, and doesn't crash");
        const auto song = [](const char* more) { return std::string("{\"musicResponsiveListItemRenderer\":{\"playlistItemData\":{\"videoId\":\"aaaaaaaaaaa\"},") + more +
            "\"flexColumns\":[{\"musicResponsiveListItemFlexColumnRenderer\":{\"text\":{\"runs\":[{\"text\":\"Song\"}]}}},{\"musicResponsiveListItemFlexColumnRenderer\":{\"text\":{\"runs\":["
            "{\"text\":\"One\"},{\"text\":\" & \"},{\"text\":\"Two\"},{\"text\":\" \\u2022 \"},{\"text\":\"Record\",\"navigationEndpoint\":{\"browseEndpoint\":{\"browseId\":\"MPREb_1\"}}},"
            "{\"text\":\" \\u2022 \"},{\"text\":\"1:02:03\"}]}}},{\"musicResponsiveListItemFlexColumnRenderer\":{\"text\":{\"runs\":[{\"text\":\"3M plays\"}]}}}]}}"; };
        const auto items = yt_music::found(json::read("{\"x\":[{\"musicShelfRenderer\":{\"contents\":[" + song("") + "," + song("\"musicItemRendererDisplayPolicy\":\"MUSIC_ITEM_RENDERER_DISPLAY_POLICY_GREY_OUT\",") + "]}}]}"));
        check(items.size() == 1 && items[0].artist == "One & Two" && items[0].album == "Record" && items[0].seconds == 3723, "a song of YouTube Music's, without the greyed-out one");
    }
    if (argc > 1) {
        net::allow(true);
        const auto t0 = GetTickCount64();
        const auto since = [&] { return double(GetTickCount64() - t0) / 1000; };
        youtube::search(L"something else entirely");   // dropped for the next
        Sleep(300);
        youtube::search(argv[1], youtube::Videos);
        check(GetTickCount64() - t0 < 600, "asking doesn't wait");
        while (youtube::results().searching && since() < 40) Sleep(20);
        const auto r = youtube::results();
        printf("  %zu results after %.1f s\n", r.hits ? r.hits->size() : 0, since());
        check(r.hits && r.hits->size() > 5 && r.query == argv[1], "results");
        if (!r.hits || r.hits->size() < 2) { youtube::stop(); return 1; }
        const double t1 = since();
        youtube::sound((*r.hits)[1].id, true);
        Sleep(700);
        youtube::sound((*r.hits)[0].id, true);          // the first is dropped
        youtube::Sound s;
        while (!youtube::take(s) && since() < t1 + 60) Sleep(10);
        printf("  sound after %.1f s: %ls %ls\n", since() - t1, s.file.c_str(), s.error.c_str());
        check(s.id == (*r.hits)[0].id && song_info::exists(s.file), "the sound of the one pressed last");
        while (youtube::cover((*r.hits)[0].art).empty() && since() < t1 + 70) Sleep(20);
        check(song_info::exists(youtube::cover((*r.hits)[0].art)), "and its picture");
        const double t2 = since();
        youtube::sound(s.id, true);
        while (!youtube::take(s) && since() < t2 + 10) Sleep(5);
        check(since() - t2 < .2, "again: from the cache");
        for (int kind : {youtube::Songs, youtube::Albums, youtube::Artists, youtube::Playlists}) {
            const double t = since();
            youtube::search(argv[1], kind);
            while (youtube::results().searching && since() < t + 20) Sleep(5);
            const auto k = youtube::results();
            printf("  kind %d: %zu in %.2f s, first: %ls | %ls | %ls\n", kind, k.hits ? k.hits->size() : 0, since() - t, k.hits && !k.hits->empty() ? (*k.hits)[0].title.c_str() : L"-",
                k.hits && !k.hits->empty() ? (*k.hits)[0].artist.c_str() : L"", k.hits && !k.hits->empty() ? (*k.hits)[0].sub.c_str() : k.note.c_str());
            check(k.hits && !k.hits->empty() && k.kind == kind, "a list of that kind");
            if (!k.hits || k.hits->empty()) continue;
            const auto first = (*k.hits)[0];
            if (kind == youtube::Songs) {
                youtube::mix(first.id);
                youtube::Mix m;
                while (!youtube::takeMix(m) && since() < t + 20) Sleep(5);
                check(m.id == first.id && m.hits.size() > 10 && m.hits[0].id != first.id, "similar songs");
                youtube::sound(first.id, true);
                youtube::Sound sound;
                const double from = since();
                while (!youtube::take(sound) && since() < from + 60) Sleep(10);
                printf("  song after %.1f s, %zu cuts %ls\n", since() - from, sound.cuts.size(), sound.error.c_str());
                check(!sound.file.empty(), "a song of YouTube Music's plays");
                continue;
            }
            youtube::open(first.id);
            youtube::PagePtr p;
            while ((p = youtube::page(first.id)) && p->loading && since() < t + 20) Sleep(5);
            size_t songs = 0;
            for (const auto& x : p->hits) songs += x.what == youtube::What::Song;
            printf("  page: %ls | %ls | %zu songs of %zu | %ls\n", p->title.c_str(), p->sub.c_str(), songs, p->hits.size(), p->playlist.c_str());
            check(songs > 0 && !p->title.empty() && (kind == youtube::Artists || !p->playlist.empty()), "its page");
            while (youtube::cover(p->art).empty() && since() < t + 20) Sleep(5);
            check(!youtube::cover(p->art).empty(), "and the page's picture");
        }
        const auto cut = youtube::detail::talk(L"fJ9rUzIMcZQ");
        check(cut.size() == 2 && cut[0].first < 1 && cut[1].first > 300, "the parts of a video that aren't music");
        youtube::sound((*r.hits)[2].id, true);
        Sleep(500);
    }
    const auto t3 = GetTickCount64();
    youtube::stop();
    printf("  stopped in %llu ms\n", GetTickCount64() - t3);
    check(GetTickCount64() - t3 < 1500, "stopping in the middle is quick");
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
