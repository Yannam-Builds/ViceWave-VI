// Word-timed lyrics, and folders copied with spaces in them. No game, no network.
//   cl /std:c++17 /EHsc /utf-8 /I..\src /I..\src\library /I..\src\screen lyrics_and_paths.cpp
#define NOMINMAX
#include <windows.h>
#include <cmath>
#include <cstdio>
#include "../src/library/downloads.h"
#include "../src/screen/synced_lyrics.h"

static int failures = 0;
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }
static bool near_(double a, double b) { return std::abs(a - b) < .001; }

int main() {
    auto l = lyrics::parse("[00:49.42] <00:49.42> \xE5\xA4\x9C <00:49.52> into <00:49.82> the night\n[00:52.18]a plain line\n[ar:Somebody]\n");
    check(l.size() == 2 && l[0].text == "\xE5\xA4\x9C into the night" && l[1].text == "a plain line" && l[1].words.empty(), "the stamps leave the text, plain lines stay");
    check(l[0].words.size() == 3 && near_(l[0].words[1].time, 49.52) && l[0].text.substr(l[0].words[1].at, 4) == "into" &&
        l[0].text.substr(l[0].words[2].at) == "the night", "each word knows its place");
    l = lyrics::parse("[00:10.00][01:10.00]<00:10.00>Oh <00:10.50>yeah<00:11.00>\n");
    check(l.size() == 2 && near_(l[1].words[1].time, 70.5) && l[0].text == "Oh yeah" && l[0].words.size() == 3 && l[0].words[2].at == 7, "a repeated line has its words later; the end stamp counts");
    l = lyrics::parse("[00:01.00]I <3 you\n[00:02.00]a < b <1:x>\n");
    check(l[0].text == "I <3 you" && l[0].words.empty() && l[1].text == "a < b <1:x>", "a heart isn't a time stamp");

    using downloads::copiedPath;
    check(copiedPath(L"C:\\Users\\me\\My Music\\Rock") == L"C:\\Users\\me\\My Music\\Rock", "spaces stay");
    check(copiedPath(L"  \"D:\\Road Trip\"\r\n") == L"D:\\Road Trip", "\"Copy as path\" quotes go");
    check(copiedPath(L"D:\\One\r\nD:\\Two") == L"D:\\One" && copiedPath(L" \r\n").empty(), "one line only");
    check(downloads::trimmed(L" https://youtu.be/abc hello") == L"https://youtu.be/abc", "links still end at a space");
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
