#pragma once
// Names, artists and covers for songs imported from YouTube, whose files end in " [<video id>].mp3". Most carry no tags,
// so the artist and the full title come from YouTube's public oEmbed page and the cover from its thumbnail, once a song;
// both are kept in ViceWave's data folder (covers\<id>.jpg, songs.tsv). The parsing has no game or network in it.
#include <windows.h>
#include <wincodec.h>
#include <winhttp.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <map>
#include <string>
#include <vector>
#include "../net_gate.h"
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace song_info {

inline std::wstring toWide(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
inline std::string toUtf8(const std::wstring& s) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string u(static_cast<size_t>(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), u.data(), n, nullptr, nullptr);
    return u;
}

// "...\Song [K_idN3P5_yk].mp3" or "Song [K_idN3P5_yk]": the id, or empty.
inline std::wstring videoId(std::wstring name) {
    name = name.substr(name.find_last_of(L"\\/") + 1);
    const auto dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos && name.size() - dot <= 6) name.resize(dot);
    if (name.size() < 13 || name.back() != L']' || name[name.size() - 13] != L'[') return {};
    const auto id = name.substr(name.size() - 12, 11);
    for (wchar_t c : id) if (!(c < 128 && (iswalnum(c) || c == L'-' || c == L'_'))) return {};
    return id;
}

inline std::wstring trim(const std::wstring& s) {
    const auto from = s.find_first_not_of(L" \t"), to = s.find_last_not_of(L" \t");
    return from == std::wstring::npos ? std::wstring{} : s.substr(from, to - from + 1);
}
inline std::wstring lowered(std::wstring s) { for (auto& c : s) c = static_cast<wchar_t>(towlower(c)); return s; }

struct Names { std::wstring title, artist, album; };

// A video's title as a song: "Artist - Title (Official Video)" and "(From The Album)" taken apart. author: the channel.
inline Names split(std::wstring raw, const std::wstring& author) {
    if (!videoId(raw + L".mp3").empty()) raw = trim(raw.substr(0, raw.size() - 13));
    for (auto& c : raw) {   // what the downloader writes for characters Windows won't have in a name
        static constexpr struct { wchar_t from, to; } swaps[] = {{0xFF1A, L':'}, {0x29F8, L'/'}, {0xFF02, L'"'}, {0xFF1F, L'?'},
            {0xFF0A, L'*'}, {0xFF1C, L'<'}, {0xFF1E, L'>'}, {0xFF5C, L'|'}, {0x29F9, L'\\'}};
        for (const auto& s : swaps) if (c == s.from) c = s.to;
    }
    const std::wstring whole = trim(raw);   // a title that is nothing but notes stays as it is
    Names n;
    for (size_t at = 0; (at = raw.find_first_of(L"([", at)) != std::wstring::npos;) {   // bracketed notes
        const wchar_t close = raw[at] == L'(' ? L')' : L']';
        size_t end = at + 1;
        for (int deep = 1; end < raw.size(); ++end) {   // "(From X (Deluxe))" is one note
            if (raw[end] == raw[at]) ++deep;
            else if (raw[end] == close && --deep == 0) break;
        }
        if (end >= raw.size()) break;
        const auto inside = trim(raw.substr(at + 1, end - at - 1)), low = lowered(inside);
        bool drop = false;
        for (const wchar_t* noise : {L"official", L"lyric", L"visualizer", L"visualiser", L"music video", L"audio"})
            drop |= low.find(noise) != std::wstring::npos;
        drop |= low == L"hd" || low == L"hq" || low == L"4k" || low == L"video" || low == L"mv";
        if (low.rfind(L"from ", 0) == 0) {
            drop = true;
            auto album = trim(inside.substr(5));
            if (lowered(album).rfind(L"the ", 0) == 0 && album.find(L':') == std::wstring::npos) album = trim(album.substr(4));
            if (n.album.empty()) n.album = album;
        }
        if (drop) raw.erase(at, end - at + 1); else at = end + 1;
    }
    for (size_t two; (two = raw.find(L"  ")) != std::wstring::npos;) raw.erase(two, 1);
    raw = trim(raw);
    if (raw.empty()) raw = whole;
    size_t cut = std::wstring::npos, width = 3;
    for (const wchar_t* dash : {L" - ", L" \u2013 ", L" \u2014 "}) cut = std::min(cut, raw.find(dash));
    if (cut != std::wstring::npos && cut > 0 && !trim(raw.substr(cut + width)).empty()) {
        n.artist = trim(raw.substr(0, cut));
        n.title = trim(raw.substr(cut + width));
    } else {
        n.title = raw;
        n.artist = author;
        const auto topic = n.artist.rfind(L" - Topic");
        if (topic != std::wstring::npos && topic + 8 == n.artist.size()) n.artist.resize(topic);
        else if (n.artist.size() > 4 && n.artist.compare(n.artist.size() - 4, 4, L"VEVO") == 0) {   // BillieEilishVEVO
            n.artist.resize(n.artist.size() - 4);
            for (size_t i = 1; i < n.artist.size(); ++i)
                if (iswupper(n.artist[i]) && iswlower(n.artist[i - 1])) n.artist.insert(i++, 1, L' ');
        }
        n.artist = trim(n.artist);
    }
    if (n.title.size() > 2 && n.title.front() == L'"' && n.title.back() == L'"') n.title = trim(n.title.substr(1, n.title.size() - 2));
    return n;
}

// One string value of a flat JSON object.
inline std::string field(const std::string& json, const char* name) {
    auto at = json.find("\"" + std::string(name) + "\"");
    if (at == std::string::npos || (at = json.find(':', at)) == std::string::npos || (at = json.find('"', at)) == std::string::npos) return {};
    std::wstring wide;
    std::string plain;
    const auto flush = [&] { if (!wide.empty()) { plain += toUtf8(wide); wide.clear(); } };
    for (++at; at < json.size() && json[at] != '"'; ++at) {
        if (json[at] != '\\' || at + 1 >= json.size()) { flush(); plain += json[at]; continue; }
        const char c = json[++at];
        if (c == 'u' && at + 4 < json.size()) { wide += static_cast<wchar_t>(strtoul(json.substr(at + 1, 4).c_str(), nullptr, 16)); at += 4; }
        else { flush(); plain += c == 'n' || c == 't' || c == 'r' ? ' ' : c; }
    }
    flush();
    return plain;
}

// ---- the network, on the caller's thread; cancel() from another ends it at once ----
inline std::atomic<HINTERNET> session{nullptr};
inline std::atomic<bool> stopping{false};
inline void begin() { stopping = false; }
inline void cancel() {
    stopping = true;
    if (HINTERNET s = session.exchange(nullptr)) WinHttpCloseHandle(s);
}
// The body on 200. status: the HTTP code, 0 when the server wasn't reached. post: JSON to send, or null to only ask.
inline std::string get(const wchar_t* server, const std::wstring& path, DWORD& status, const std::string* post = nullptr) {
    status = 0;
    struct Handle { HINTERNET h; ~Handle() { if (h) WinHttpCloseHandle(h); } };
    if (stopping || !net::allowed()) return {};
    if (!session) {
        HINTERNET s = WinHttpOpen(L"ViceWave", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!s) return {};
        WinHttpSetTimeouts(s, 4000, 4000, 4000, 4000);
        HINTERNET none = nullptr;
        if (!session.compare_exchange_strong(none, s)) WinHttpCloseHandle(s);   // two threads may ask at once
        if (stopping) { cancel(); return {}; }
    }
    const Handle host{WinHttpConnect(session, server, INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!host.h) return {};
    const Handle request{WinHttpOpenRequest(host.h, post ? L"POST" : L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    if (!request.h) return {};
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER, size = sizeof status;
    WinHttpSetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
    const DWORD length = post ? static_cast<DWORD>(post->size()) : 0;
    if (!WinHttpSendRequest(request.h, post ? L"Content-Type: application/json\r\nOrigin: https://music.youtube.com" : WINHTTP_NO_ADDITIONAL_HEADERS,
            post ? static_cast<DWORD>(-1) : 0, post ? const_cast<char*>(post->data()) : WINHTTP_NO_REQUEST_DATA, length, length, 0) ||
        !WinHttpReceiveResponse(request.h, nullptr) ||
        !WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr)) { status = 0; return {}; }
    std::string body;
    char chunk[16384];
    for (DWORD got = 0; !stopping && net::allowed() && status == 200;) {
        if (!WinHttpReadData(request.h, chunk, sizeof chunk, &got)) { status = 0; return {}; }
        if (!got) return body;
        body.append(chunk, got);
        if (body.size() > 4 * 1024 * 1024) return {};
    }
    return {};
}

// The middle square of a thumbnail, as a 544 px JPEG. A 4:3 one has black bars above and below its 16:9 picture.
inline bool saveSquare(const std::string& image, const std::wstring& file) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> f;
    ComPtr<IWICStream> in, out;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapClipper> clip;
    ComPtr<IWICBitmapScaler> scale;
    ComPtr<IWICFormatConverter> convert;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> page;
    UINT w = 0, h = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) || FAILED(f->CreateStream(&in)) ||
        FAILED(in->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<char*>(image.data())), static_cast<DWORD>(image.size()))) ||
        FAILED(f->CreateDecoderFromStream(in.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) || FAILED(decoder->GetFrame(0, &frame)) ||
        FAILED(frame->GetSize(&w, &h)) || w < 100 || h < 90) return false;
    const UINT edge = w * 3 == h * 4 ? h * 3 / 4 : (w < h ? w : h), side = 544;
    const WICRect middle{static_cast<INT>(w - edge) / 2, static_cast<INT>(h - edge) / 2, static_cast<INT>(edge), static_cast<INT>(edge)};
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    const std::wstring part = file + L".part";
    if (FAILED(f->CreateBitmapClipper(&clip)) || FAILED(clip->Initialize(frame.Get(), &middle)) || FAILED(f->CreateBitmapScaler(&scale)) ||
        FAILED(scale->Initialize(clip.Get(), side, side, WICBitmapInterpolationModeFant)) || FAILED(f->CreateFormatConverter(&convert)) ||
        FAILED(convert->Initialize(scale.Get(), format, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(f->CreateStream(&out)) || FAILED(out->InitializeFromFilename(part.c_str(), GENERIC_WRITE)) ||
        FAILED(f->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder)) || FAILED(encoder->Initialize(out.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&page, nullptr)) || FAILED(page->Initialize(nullptr)) || FAILED(page->SetSize(side, side)) ||
        FAILED(page->SetPixelFormat(&format)) || FAILED(page->WriteSource(convert.Get(), nullptr)) || FAILED(page->Commit()) || FAILED(encoder->Commit()))
        return false;
    page.Reset(); encoder.Reset(); out.Reset();
    return MoveFileExW(part.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
}

// ---- what is known already ----
struct Known { std::string title, author; };
inline std::wstring coverFile(const std::wstring& data, const std::wstring& id) { return data + L"\\covers\\" + id + L".jpg"; }
inline bool exists(const std::wstring& file) { return GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES; }
inline std::map<std::wstring, Known> load(const std::wstring& data) {
    std::map<std::wstring, Known> out;
    FILE* f = nullptr;
    if (_wfopen_s(&f, (data + L"\\songs.tsv").c_str(), L"rb") || !f) return out;
    char line[2048];
    while (fgets(line, sizeof line, f)) {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        const auto a = s.find('\t'), b = a == std::string::npos ? a : s.find('\t', a + 1);
        if (a == 11 && b != std::string::npos) out[toWide(s.substr(0, a))] = {s.substr(b + 1), s.substr(a + 1, b - a - 1)};
    }
    fclose(f);
    return out;
}
inline void remember(const std::wstring& data, const std::wstring& id, const Known& k) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, (data + L"\\songs.tsv").c_str(), L"ab") || !f) return;
    const auto clean = [](std::string s) { for (auto& c : s) if (c == '\t' || c == '\n' || c == '\r') c = ' '; return s; };
    fprintf(f, "%s\t%s\t%s\n", toUtf8(id).c_str(), clean(k.author).c_str(), clean(k.title).c_str());
    fclose(f);
}
// False only when the server wasn't reached: worth another try later.
inline bool lookUp(const std::wstring& id, Known& out) {
    DWORD status = 0;
    const auto body = get(L"www.youtube.com", L"/oembed?format=json&url=https%3A%2F%2Fwww.youtube.com%2Fwatch%3Fv%3D" + id, status);
    if (status == 200) out = {field(body, "title"), field(body, "author_name")};
    return status != 0 && status != 429;
}
inline bool fetchCover(const std::wstring& id, const std::wstring& file, bool& saved) {
    saved = false;
    for (const wchar_t* size : {L"maxresdefault", L"hqdefault"}) {
        DWORD status = 0;
        const auto image = get(L"i.ytimg.com", L"/vi/" + id + L"/" + size + L".jpg", status);
        if (!status || status == 429) return false;
        if (status == 200 && saveSquare(image, file)) { saved = true; return true; }
    }
    return true;
}

}  // namespace song_info
