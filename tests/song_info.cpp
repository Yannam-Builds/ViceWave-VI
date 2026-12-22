// How a video's title becomes a song's: cl /std:c++17 /EHsc /utf-8 tests\song_info.cpp
// With a folder as the argument it also fetches one name and cover into it.
#define NOMINMAX
#include "../src/library/song_info.h"
static int bad = 0;
static void is(const wchar_t* raw, const wchar_t* author, const wchar_t* title, const wchar_t* artist, const wchar_t* album = L"") {
    const auto n = song_info::split(raw, author);
    const bool ok = n.title == title && n.artist == artist && n.album == album;
    printf("  %s  %s | %s | %s\n", ok ? "PASS" : "FAIL", song_info::toUtf8(n.title).c_str(), song_info::toUtf8(n.artist).c_str(), song_info::toUtf8(n.album).c_str());
    bad += !ok;
}
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); bad += !ok; }
int wmain(int argc, wchar_t** argv) {
    is(L"Cheap Thrills [K_idN3P5_yk]", L"", L"Cheap Thrills", L"");
    is(L"Cheap Thrills", L"Sia - Topic", L"Cheap Thrills", L"Sia");
    is(L"Some Band - A Song (Official Music Video) [HD]", L"SomeBandVEVO", L"A Song", L"Some Band");
    is(L"Lunch", L"BillieEilishVEVO", L"Lunch", L"Billie Eilish");
    is(L"The Dare - Interesting [from Big Album\xFF1A The Album (Deluxe Edition)] [Wq-yMoai8MY]", L"", L"Interesting", L"The Dare", L"Big Album: The Album (Deluxe Edition)");
    is(L"A Boogie - Dance With Me (feat. Elkan) [From Big Album]", L"x", L"Dance With Me (feat. Elkan)", L"A Boogie", L"Big Album");
    is(L"Ariana \x2013 Break Free", L"", L"Break Free", L"Ariana");
    is(L"Against All Odds (Live from the Tour 1990) [2019 Remaster]", L"Phil Collins - Topic", L"Against All Odds (Live from the Tour 1990) [2019 Remaster]", L"Phil Collins");
    is(L"Baby, I Love Your Way \x29F8 Freebird", L"", L"Baby, I Love Your Way / Freebird", L"");
    is(L"\x3010" L"Ado\x3011\x3046\x3063", L"Ado", L"\x3010" L"Ado\x3011\x3046\x3063", L"Ado");
    is(L"Broken (never closed", L"A", L"Broken (never closed", L"A");
    is(L"(Official Video)", L"A", L"(Official Video)", L"A");
    check(song_info::videoId(L"C:\\x\\Song [K_idN3P5_yk].mp3") == L"K_idN3P5_yk" && song_info::videoId(L"C:\\x\\Song [Remastered!].mp3").empty(), "ids");
    check(song_info::field("{\"a\": 1, \"title\": \"Dont\\u2019t \\\"x\\\" \\/ y\"}", "title") == "Dont\xE2\x80\x99t \"x\" / y", "JSON text");
    if (argc > 1) {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        song_info::Known k;
        bool saved = false;
        const std::wstring file = std::wstring(argv[1]) + L"\\cover.jpg";
        check(song_info::lookUp(L"K_idN3P5_yk", k), "YouTube reached");
        printf("  title %s, author %s\n", k.title.c_str(), k.author.c_str());
        check(song_info::fetchCover(L"K_idN3P5_yk", file, saved) && saved && song_info::exists(file), "cover saved");
    }
    printf("%d failure(s)\n", bad);
    return bad;
}
