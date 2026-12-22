// Offline Mode: with the gate closed nothing may go online, and it starts closed. Needs Windows; uses no network itself:
// every online path here has to come back at once and empty-handed.
//   cl /std:c++17 /EHsc /utf-8 /I..\src /I..\src\library /I..\src\screen offline.cpp ..\src\screen\synced_lyrics.cpp
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "../src/library/downloads.h"
#include "../src/library/song_info.h"
#include "../src/screen/synced_lyrics.h"
#include "../src/update_check.h"

static int failures = 0;
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }

int main() {
    check(!net::allowed(), "the gate starts closed");
    const auto begin = GetTickCount64();

    update_check::start();
    update_check::stop();
    check(!update_check::detail::hasUpdate(), "no update check");

    DWORD status = 1;
    song_info::begin();
    check(song_info::get(L"www.youtube.com", L"/", status).empty() && status == 0 && !song_info::session, "names and covers open no connection");

    wchar_t folder[MAX_PATH];
    GetTempPathW(MAX_PATH, folder);
    online_import::start(L"https://www.youtube.com/watch?v=dQw4w9WgXcQ", folder);
    check(!online_import::process && std::strstr(online_import::status(), "Offline Mode"), "a download doesn't start, and says why");
    online_import::startServer(L"plex", folder, folder);
    check(!online_import::process && std::strstr(online_import::status(), "Offline Mode"), "nor does the server sync");

    downloads::add(L"https://www.youtube.com/watch?v=dQw4w9WgXcQ", false);
    downloads::tick(folder, 10);
    check(downloads::items.size() == 1 && downloads::items[0].state == downloads::State::Waiting, "a queued download waits, it doesn't fail");

    lyrics::request(folder, "A song nobody wrote", "Nobody", "", 200);
    for (int i = 0; i < 100 && lyrics::status().empty(); ++i) Sleep(10);
    check(lyrics::status().find("Offline Mode") != std::string::npos, "lyrics aren't looked up");
    std::vector<lyrics::Line> lines(1);
    unsigned seen = 0;
    check(lyrics::changedSince(seen, lines) && lines.empty() && !lyrics::changedSince(seen, lines), "no lines, and that is told once");
    lyrics::stop();

    check(GetTickCount64() - begin < 2000, "nothing waited for a server");
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}