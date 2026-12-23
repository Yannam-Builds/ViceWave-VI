// Links and progress lines, no network: cl /std:c++17 /EHsc /utf-8 tests\downloads.cpp user32.lib
#define NOMINMAX
#include "../src/library/downloads.h"
#include <cstdio>
static int bad = 0;
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); bad += !ok; }
int main() {
    net::allow(true);
    using namespace downloads;
    const std::wstring id = L"4uLU6hMCjMI75M1A2tKUQC";
    check(spotifyUri(L"https://open.spotify.com/track/" + id + L"?si=abc") == L"spotify:track:" + id, "track link");
    check(spotifyUri(L"https://open.spotify.com/intl-de/album/" + id) == L"spotify:album:" + id, "link with a language");
    check(spotifyUri(L"spotify:playlist:" + id) == L"spotify:playlist:" + id, "uri");
    check(spotifyUri(L"https://open.spotify.com/track/short").empty(), "bad id refused");
    check(spotifyUri(L"https://open.spotify.com.evil.com/track/" + id).empty(), "look-alike host refused");
    check(spotifyUri(L"https://open.spotify.com/track/" + id.substr(0, 20) + L"\" ").empty(), "quotes refused");
    check(trimmed(L"  https://youtu.be/abc \r\nmore") == L"https://youtu.be/abc", "first word only");
    check(online_import::supportedUrl(L"https://youtu.be/abc") && !online_import::supportedUrl(L"https://youtu.be.evil.com/abc") &&
        !online_import::supportedUrl(L"http://youtu.be/abc"), "hosts");
    check(playlistLink(L"https://www.youtube.com/playlist?list=PL1") && !playlistLink(L"https://www.youtube.com/watch?v=a&list=PL1"), "playlist pages");
    Item i;
    readProgress("[x]\nVW|  3.6%\tNA\tNA\tNA\tOne\nVW| 58.2%\tNA\tNA\tNA\t\xE6\xB5\xB7 | two\nVW| 99.", i);
    check(i.percent == -1, "a line still being written is left");
    readProgress("VW|  3.6%\tNA\tNA\tNA\tOne\nVW| 58.2%\tNA\tNA\tNA\t\xE6\xB5\xB7 | two\n", i);
    check(i.percent == 58 && i.title == L"\x6D77 | two", "percent and title");
    check(add(L"a") && !add(L"a") && add(L"b") && items.size() == 2 && items[0].url == L"b", "no doubles, newest first");
    items[0].state = State::Failed; press(items[0].id); check(items[0].state == State::Waiting, "retry");
    press(items[0].id); check(items.size() == 1, "stop takes it off");
    tick(L"", 25); check(items[0].state == State::Failed && !items[0].note.empty(), "no folder is said");
    Item l; l.playlist = true;
    readProgress("VW| 10.0%\t3\t25\tRoad trip\tThird song\n", l);
    check(l.at == 3 && l.of == 25 && l.list == L"Road trip" && l.title == L"Third song" && l.percent == 10, "place in a playlist");
    check(hasPlaylist(L"https://www.youtube.com/watch?v=a&list=PL1") && hasPlaylist(L"https://youtu.be/a?list=PL1") &&
        !hasPlaylist(L"https://youtu.be/a?si=x") && !hasPlaylist(L"https://youtu.be/a?list="), "a playlist in a song's link");
    items.clear();
    check(add(L"s&list=1") && add(L"s&list=1", true) && !add(L"s&list=1", true) && items[0].playlist && !items[1].playlist, "one song and the whole list side by side");
    online_import::tally("[download] Downloading item 1 of 3\nok\n[download] Downloading item 2 of 3\nERROR: [youtube] gone\n[download] Downloading item 3 of 3\nok\n");
    check(online_import::saved == 2 && online_import::missed == 1, "a gone song is counted apart");
    online_import::tally("[download] a: One has already been recorded in the archive\n[download] Downloading item 2 of 4\nVW| 1%\tERROR:\nok\n"
        "[download] b: Two has already been recorded in the archive\n[download] Downloading item 4 of 4\nERROR: gone\n");
    check(online_import::saved == 3 && online_import::missed == 1, "songs that were there already count");
    check(online_import::idOf(L"A song [dQw4w9WgXcQ].mp3") == L"dQw4w9WgXcQ" && online_import::idOf(L"A song [live].mp3").empty() &&
        online_import::idOf(L"x.mp3").empty(), "video id from a file name");
    check(online_import::refusal("ERROR: [youtube] x: Video unavailable. This content isn't available, try again later. The current session has been rate-limited by YouTube for up to an hour.") &&
        online_import::refusal("ERROR: [youtube] x: Sign in to confirm you\xE2\x80\x99re not a bot.") &&
        !online_import::refusal("ERROR: [youtube] x: Video unavailable. This video is private") &&
        !online_import::refusal("ERROR: [youtube] x: Sign in to confirm your age."), "a refusal is told from a gone song");
    const std::wstring list = L"https://music.youtube.com/playlist?list=PLabcdefghijklmnopqrstuvwxyz0123456";
    check(uncut(list.substr(0, 40), list) == list && uncut(list, list) == list, "a link the menu cut is made whole");
    check(uncut(list.substr(0, 40), L"https://youtu.be/abc") == list.substr(0, 40) && uncut(L"", list).empty() &&
        uncut(L"https://", list) == L"https://", "another copied link is left alone");
    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp);
    const auto root = std::wstring(temp) + L"vicewave-find-test", pack = root + L"\\Gyan.FFmpeg_x", build = pack + L"\\ffmpeg-8-full_build", bin = build + L"\\bin";
    for (const auto& dir : {root, pack, build, bin}) CreateDirectoryW(dir.c_str(), nullptr);
    CloseHandle(CreateFileW((bin + L"\\ffmpeg.exe").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
    const auto deep = root + L"\\Gyan.FFmpeg_x\\ffmpeg-8";
    check(uncutFolder(deep, build) == build && uncutFolder(pack, build) == pack && uncutFolder(deep, build + L"no") == deep, "a folder the menu cut is made whole");
    CloseHandle(CreateFileW((bin + L"\\x [dQw4w9WgXcQ].mp3").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
    check(!online_import::listHave(bin).empty(), "the list of songs you have is written");
    DeleteFileW((bin + L"\\x [dQw4w9WgXcQ].mp3").c_str());
    DeleteFileW((bin + L"\\ffmpeg.exe").c_str());
    for (const auto& dir : {bin, build, pack, root}) RemoveDirectoryW(dir.c_str());
    {
        using namespace downloads;
        items.clear();
        add(L"https://www.youtube.com/watch?v=aaaaaaaaaaa");
        add(L"https://music.youtube.com/playlist?list=OLAK5uy_x", true);
        add(L"https://www.youtube.com/watch?v=bbbbbbbbbbb");
        items[1].state = State::Running;
        items[0].state = State::Done;
        const auto kept = unfinished();
        check(kept == "song https://www.youtube.com/watch?v=aaaaaaaaaaa\nlist https://music.youtube.com/playlist?list=OLAK5uy_x\n", "what isn't finished is kept, the oldest first");
        items.clear();
        restore(kept + "list https://example.com/x\nsong \nrubbish");
        check(items.size() == 2 && unfinished() == kept && items[0].playlist && items[0].state == State::Waiting, "and goes on after a restart, but nothing else does");
        items.clear();
    }
    printf("%d failure(s)\n", bad);
    return bad;
}
