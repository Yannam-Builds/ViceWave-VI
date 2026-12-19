// player_test <music folder> <data folder> <out.wav>: runs the player through a script in real time and
// records what it outputs (nothing goes to the speakers).
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <string>
#include <vector>
#include "player.h"
#pragma comment(lib, "winmm.lib")

static void logLine(const char* s) { printf("  %s\n", s); fflush(stdout); }

static void writeWav(const wchar_t* path, const std::vector<short>& pcm) {
    FILE* f = _wfopen(path, L"wb");
    if (!f) return;
    const unsigned data = unsigned(pcm.size() * 2), rate = 44100;
    auto u32 = [&](unsigned v) { fwrite(&v, 4, 1, f); };
    auto u16 = [&](unsigned short v) { fwrite(&v, 2, 1, f); };
    fwrite("RIFF", 1, 4, f); u32(36 + data); fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(rate); u32(rate * 4); u16(4); u16(16);
    fwrite("data", 1, 4, f); u32(data);
    fwrite(pcm.data(), 2, pcm.size(), f);
    fclose(f);
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 4) { puts("player_test <music> <data> <out.wav>"); return 1; }
    player::Settings s;
    s.shuffle = true; s.radioClock = true; s.level = true; s.levelTarget = -14; s.repeatCount = 1; s.rememberPosition = true;
    timeBeginPeriod(1);
    player::start(argv[1], argv[2], s, logLine);
    for (int i = 0; i < 300 && !player::status().ready; ++i) Sleep(20);
    std::vector<short> out;
    out.reserve(44100 * 2 * 40);
    short buf[441 * 2];
    const ULONGLONG t0 = GetTickCount64();
    int lastSec = -1;
    bool away = false;
    struct Step { double at; const char* what; } script[] = {
        {6, "next"}, {9, "seek +10"}, {11, "previous (restart)"}, {11.6, "previous (back a song)"}, {14, "repeat"},
        {16, "pause"}, {18, "play"}, {19, "tune away 8 s"}, {27, "tune back"}, {30, "shuffle off"}, {33, "remove current"}, {36, "end"}};
    size_t nextStep = 0;
    while (true) {
        const double t = (GetTickCount64() - t0) / 1000.0;
        if (nextStep < std::size(script) && t >= script[nextStep].at) {
            const std::string w = script[nextStep].what;
            printf("[%5.1f] >> %s\n", t, w.c_str());
            if (w == "next") player::next();
            else if (w == "seek +10") player::seekBy(10);
            else if (w.rfind("previous", 0) == 0) player::previous();
            else if (w == "repeat") player::repeat();
            else if (w == "pause") player::pause();
            else if (w == "play") player::play();
            else if (w == "tune away 8 s") { away = true; player::heard(false); }
            else if (w == "tune back") { away = false; player::heard(true); }
            else if (w == "shuffle off") player::setShuffle(false);
            else if (w == "remove current") printf("   removed: %d\n", player::removeCurrent() ? 1 : 0);
            else if (w == "end") break;
            ++nextStep;
        }
        if (!away) {
            const size_t n = player::read(buf, 441);
            out.insert(out.end(), buf, buf + n * 2);
            out.insert(out.end(), (441 - n) * 2, short(0));   // what the speakers would get: silence when starved
        }
        if (int(t) != lastSec) {
            lastSec = int(t);
            const auto st = player::status();
            printf("[%5.1f] %s | %s - %s | %.1f / %.1f s | #%d of %d%s%s\n", t, st.playing ? "play " : "pause",
                st.artist.c_str(), st.title.c_str(), st.position, st.length, st.index, st.count,
                st.repeating ? " | repeat" : "", st.shuffle ? " | shuffle" : "");
        }
        Sleep(10);
    }
    player::stop();
    writeWav(argv[3], out);
    printf("wrote %zu frames\n", out.size() / 2);
    return 0;
}
