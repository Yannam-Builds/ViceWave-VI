#pragma once
// What YouTube Music's own pages say, as lists of songs, albums, artists and playlists: search results, an album's, an
// artist's or a playlist's page, and the mix that goes on from a song. Only reading; youtube.h does the asking.
#include <cstdlib>
#include <string>
#include <vector>
#include "json.h"

namespace yt_music {

enum class What { Song, Album, Artist, Playlist, Header };
struct Item {
    What what = What::Song;
    std::string id;                        // the video, or the page
    std::string title, artist, album, sub; // sub: a page's second line
    std::string image;                     // its address ("" if none)
    double seconds = 0;
};
struct Page {
    std::string title, sub, image, playlist;   // playlist: the id its songs can be saved by
    std::vector<Item> items;
};

inline constexpr char kDot[] = " \xE2\x80\xA2 ";   // between the parts of a line

inline std::string words(const json::Value& t) {
    std::string out;
    for (const auto& run : t["runs"].list) out += run["text"].text;
    return out;
}
// "3:46" or "1:02:03" in seconds, 0 for anything else.
inline double clock(const std::string& s) {
    int total = 0, part = 0, digits = 0, colons = 0;
    for (const char c : s) {
        if (c >= '0' && c <= '9' && digits < 3) { part = part * 10 + (c - '0'); ++digits; }
        else if (c == ':' && digits) { total = (total + part) * 60; part = digits = 0; ++colons; }
        else return 0;
    }
    return colons && digits == 2 ? total + part : 0;
}
inline bool ends(const std::string& s, const char* with) {
    const std::string w = with;
    return s.size() >= w.size() && s.compare(s.size() - w.size(), w.size(), w) == 0;
}
inline bool starts(const std::string& s, const char* with) { return s.compare(0, std::char_traits<char>::length(with), with) == 0; }
inline bool counted(const std::string& s) { return ends(s, " plays") || ends(s, " play") || ends(s, " views") || ends(s, " view") || ends(s, " likes"); }

// A picture's address in the size ViceWave keeps. Only from the servers YouTube's pictures are on.
inline std::string image(const json::Value& thumbnail) {
    auto url = thumbnail.first("thumbnails").back()["url"].text;
    if (starts(url, "https://yt3.googleusercontent.com/") || starts(url, "https://lh3.googleusercontent.com/")) {
        const auto size = url.rfind('=');
        if (size != std::string::npos) url.resize(size);
        return url + "=w544-h544-l90-rj";
    }
    return starts(url, "https://i.ytimg.com/") ? url : std::string{};
}
inline bool page(const std::string& id, What& what) {
    if (starts(id, "UC")) what = What::Artist;
    else if (starts(id, "MPREb_")) what = What::Album;
    else if (starts(id, "VL")) what = What::Playlist;
    else return false;
    return true;
}
// "Album • Daft Punk • 2013" without the kind in front: the list says that.
inline std::string second(std::string s) {
    for (const char* kind : {"Album", "Artist", "Playlist", "Single", "EP"})
        if (const std::string front = std::string(kind) + kDot; starts(s, front.c_str())) return s.substr(front.size());
    return s == "Album" || s == "Artist" || s == "Playlist" ? std::string{} : s;
}
// The parts of a song's second line: who, the album, how long.
inline void line(const json::Value& text, Item& i) {
    std::string part;
    bool album = false;
    const auto done = [&] {
        const auto t = clock(part);
        if (t > 0) i.seconds = t;
        else if (part.empty() || counted(part) || part == "Song" || part == "Video") {}
        else if (album) { if (i.album.empty()) i.album = part; }
        else if (i.artist.empty()) i.artist = part;
        part.clear();
        album = false;
    };
    for (const auto& run : text["runs"].list) {
        const auto& t = run["text"].text;
        if (t == kDot) { done(); continue; }
        part += t;
        album = album || starts(run["navigationEndpoint"]["browseEndpoint"]["browseId"].text, "MPREb_");
    }
    done();
}

inline bool row(const json::Value& r, Item& out) {   // one line of a list
    if (r["musicItemRendererDisplayPolicy"].text == "MUSIC_ITEM_RENDERER_DISPLAY_POLICY_GREY_OUT") return false;
    const auto column = [&](size_t n) -> const json::Value& { return r["flexColumns"][n]["musicResponsiveListItemFlexColumnRenderer"]["text"]; };
    Item i;
    i.title = words(column(0));
    i.image = image(r["thumbnail"]);
    i.id = r["playlistItemData"]["videoId"].text;
    if (i.id.empty()) i.id = column(0)["runs"][0]["navigationEndpoint"]["watchEndpoint"]["videoId"].text;
    if (!i.id.empty()) {
        for (size_t n = 1; n < r["flexColumns"].list.size(); ++n) {
            // An artist's page and an album's keep the album in a column of its own, linked or not.
            const bool third = n == 3 || (n == 2 && i.album.empty() && !counted(words(column(n))));
            if (third && !i.artist.empty()) { if (i.album.empty()) i.album = words(column(n)); }
            else line(column(n), i);
        }
        if (const auto t = clock(words(r["fixedColumns"][0]["musicResponsiveListItemFixedColumnRenderer"]["text"])); t > 0) i.seconds = t;
    } else {
        i.id = r["navigationEndpoint"]["browseEndpoint"]["browseId"].text;
        if (!page(i.id, i.what)) return false;
        i.sub = second(words(column(1)));
    }
    if (i.title.empty()) return false;
    out = std::move(i);
    return true;
}
inline bool tile(const json::Value& r, Item& out) {  // one of a page's side-by-side pictures
    Item i;
    i.id = r["navigationEndpoint"]["browseEndpoint"]["browseId"].text;
    if (!page(i.id, i.what)) return false;
    i.title = words(r["title"]);
    i.sub = second(words(r["subtitle"]));
    i.image = image(r["thumbnailRenderer"]);
    if (i.title.empty()) return false;
    out = std::move(i);
    return true;
}
inline void rows(const json::Value& shelf, std::vector<Item>& out) {
    Item i;
    for (const auto& c : shelf["contents"].list) if (row(c["musicResponsiveListItemRenderer"], i)) out.push_back(i);
}

inline std::vector<Item> found(const json::Value& answer) {
    std::vector<Item> out;
    answer.each("musicShelfRenderer", [&](const json::Value& shelf) { rows(shelf, out); return true; });
    return out;
}
inline Page browsed(const json::Value& answer) {
    Page p;
    for (const char* kind : {"musicResponsiveHeaderRenderer", "musicImmersiveHeaderRenderer", "musicVisualHeaderRenderer"}) {
        const auto& h = answer.first(kind);
        if (!h) continue;
        p.title = words(h["title"]);
        p.sub = words(h["straplineTextOne"]);
        if (const auto more = second(words(h["subtitle"])); !more.empty()) p.sub += (p.sub.empty() ? "" : "  ") + more;
        p.image = image(h["thumbnail"]);
        break;
    }
    const auto artist = words(answer.first("musicResponsiveHeaderRenderer")["straplineTextOne"]);
    const auto& address = answer["microformat"].first("urlCanonical").text;
    const bool list = address.find("playlist?list=") != std::string::npos;
    if (list) p.playlist = address.substr(address.find("list=") + 5);
    const auto& body = answer["contents"];
    // The parts of a page in their order: lists of songs, and rows of albums and artists.
    struct Walk {
        Page& p;
        bool list;
        void part(const json::Value& shelf, const std::string& title, bool songs) {
            std::vector<Item> items;
            if (songs) rows(shelf, items);
            else {
                if (list || (title != "Albums" && title != "Singles & EPs" && title != "Singles" && title != "Fans might also like")) return;
                Item i;
                for (const auto& c : shelf["contents"].list) if (tile(c["musicTwoRowItemRenderer"], i)) items.push_back(i);
            }
            if (items.empty()) return;
            if (!title.empty()) { Item h; h.what = What::Header; h.title = title; p.items.push_back(h); }
            p.items.insert(p.items.end(), items.begin(), items.end());
        }
        void in(const json::Value& v) {
            for (size_t i = 0; i < v.list.size(); ++i) {
                const auto* name = i < v.names.size() ? &v.names[i] : nullptr;
                const auto& each = v.list[i];
                if (name && (*name == "musicShelfRenderer" || *name == "musicPlaylistShelfRenderer")) part(each, words(each["title"]), true);
                else if (name && *name == "musicCarouselShelfRenderer")
                    part(each, words(each["header"]["musicCarouselShelfBasicHeaderRenderer"]["title"]), false);
                else in(each);
            }
        }
    };
    Walk{p, list}.in(body);
    for (auto& i : p.items) if (list && i.what == What::Song && i.image.empty()) {   // an album's songs
        if (i.artist.empty()) i.artist = artist;
        i.album = p.title;
    }
    return p;
}
inline std::vector<Item> mixed(const json::Value& answer) {
    std::vector<Item> out;
    answer.each("playlistPanelVideoRenderer", [&](const json::Value& r) {
        Item i;
        i.id = r["videoId"].text;
        i.title = words(r["title"]);
        i.seconds = clock(words(r["lengthText"]));
        line(r["longBylineText"], i);
        i.image = image(r["thumbnail"]);
        if (!i.id.empty() && !i.title.empty() && !r["unplayableText"]) out.push_back(std::move(i));
        return true;
    });
    return out;
}

}  // namespace yt_music
