// Build with vorbis_impl.c only. Pass testmusic\Loud Forty Eight.ogg.
// Use the real open and queue paths, but return no PCM on the first three opens.
// Returning samples after that also bounds the test on the old infinite retry loop.
#define stb_vorbis_get_samples_short_interleaved testRead
#include "../../src/library/player.cpp"
#undef stb_vorbis_get_samples_short_interleaved

static int reads, logs, failures;
int testRead(stb_vorbis*, int channels, short* buffer, int count) {
    if (++reads <= 3) return 0;
    std::fill_n(buffer, count, short(1));
    return count / channels;
}
static void check(bool ok, const char* what) {
    printf("  %s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

int wmain(int argc, wchar_t** argv) {
    using namespace player;
    if (argc != 2) return 2;
    Player p;
    g = &p;
    p.cfg.rememberPosition = true;
    p.songs.resize(1);
    p.songs[0].path = argv[1];
    p.byPath[lower(argv[1])] = 0;
    p.bookmarks.push_back({L"M:" + lower(argv[1]), argv[1], 0, 12});
    check(resumePoint().song == -1, "no bookmark visible before ready");
    p.ready = true;
    check(resumePoint().song == 0, "bookmark visible after publication");
    g = nullptr;

    g_log = [](const char*) { ++logs; };
    for (int count : {1, 2}) {
        Player q;
        q.cfg.level = q.shuffle = false;
        q.repeatLeft = 0;
        q.songs.resize(count);
        for (int i = 0; i < count; ++i) {
            q.songs[i].path = argv[1];
            q.order.push_back(i);
        }
        reads = logs = 0;
        for (int i = 1; i <= 3; ++i) {
            std::lock_guard<std::mutex> guard(q.lock);
            q.fill();
            check(reads == i && !q.dec && !q.written, "one empty decode per worker turn");
        }
        q.fill();
        check(logs == 1 && q.repeatLeft == -1, "one report and repeat cancelled");
        if (count == 1)
            check(!q.playing && q.at == -1 && q.decSong == -1 && q.segs.empty() && reads == 3, "single empty song stops cleanly");
        else
            check(q.playing && q.decSong == 1 && q.written > 0, "next song supplies audio");
    }
    printf("%d failure(s)\n", failures);
    return failures;
}
