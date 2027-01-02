// ViceWave's own music player. See player.h.
#define NOMINMAX
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <propkey.h>
#include <propvarutil.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include "folders.h"
#include <string>
#include <thread>
#include <vector>
#include "player.h"
#include "loudness.h"
#include "song_info.h"
#include "embedded_art.h"
#include "synced_lyrics.h"

#define STB_VORBIS_HEADER_ONLY
#include "third_party/stb_vorbis.c"

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "propsys.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

using Microsoft::WRL::ComPtr;

namespace player {
namespace {

constexpr int kRate = 48000;   // the game mixer's rate, so music reaches it without resampling
constexpr size_t kRingFrames = kRate * 2;   // two seconds decoded ahead

LogFn g_log = nullptr;
void say(const char* fmt, ...) {
    if (!g_log) return;
    char line[512];
    va_list a;
    va_start(a, fmt);
    vsnprintf(line, sizeof line, fmt, a);
    va_end(a);
    std::string s = std::string("vicewave player: ") + line;
    g_log(s.c_str());
}
std::string utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::wstring lower(std::wstring s) { for (auto& c : s) c = wchar_t(towlower(c)); return s; }
std::wstring extOf(const std::wstring& p) {
    const auto dot = p.find_last_of(L'.');
    const auto slash = p.find_last_of(L"\\/");
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) return {};
    return lower(p.substr(dot));
}
bool playable(const std::wstring& ext) {
    static const std::set<std::wstring> kinds = {L".mp3", L".flac", L".wav", L".ogg", L".mp4", L".m4a", L".aac", L".wma"};
    return kinds.count(ext) > 0;
}

// ---- decoding ------------------------------------------------------------------------------------------------------------
// Everything leaves a decoder as 48 kHz stereo shorts; a source at another rate goes through this resampler.
class Resampler {
    double step = 1, phase = 0;
    float hist[4][2]{};
    int filled = 0;
public:
    void setRate(int from) {
        const int clamped = (from >= 8000 && from <= 384000) ? from : kRate;
        step = std::max(double(clamped) / kRate, 1e-4);
        phase = 0;
        filled = 0;
    }
    bool needed() const { return std::abs(step - 1) > 1e-9; }
    // in: stereo frames at the source rate; appends converted frames to out (4-point Catmull-Rom)
    void run(const short* in, size_t frames, std::vector<short>& out) {
        if (!needed()) { out.insert(out.end(), in, in + frames * 2); return; }
        for (size_t i = 0; i < frames; ++i) {
            const float cur[2] = {float(in[2 * i]), float(in[2 * i + 1])};
            if (filled < 4) {
                if (filled == 0) {
                    hist[0][0] = hist[1][0] = cur[0];
                    hist[0][1] = hist[1][1] = cur[1];
                    filled = 2;
                    continue;
                }
                hist[filled][0] = cur[0];
                hist[filled][1] = cur[1];
                ++filled;
                if (filled < 4) continue;
            } else {
                for (int k = 0; k < 3; ++k) { hist[k][0] = hist[k + 1][0]; hist[k][1] = hist[k + 1][1]; }
                hist[3][0] = cur[0]; hist[3][1] = cur[1];
            }
            while (phase < 1.0) {
                const float t = float(phase), t2 = t * t, t3 = t2 * t;
                for (int c = 0; c < 2; ++c) {
                    const float y0 = hist[0][c], y1 = hist[1][c], y2 = hist[2][c], y3 = hist[3][c];
                    const float v = 0.5f * ((2.f * y1) + (-y0 + y2) * t +
                        (2.f * y0 - 5.f * y1 + 4.f * y2 - y3) * t2 +
                        (-y0 + 3.f * y1 - 3.f * y2 + y3) * t3);
                    out.push_back(short(std::clamp(std::lround(v), -32768l, 32767l)));
                }
                phase += step;
            }
            phase -= 1.0;
        }
    }
};

class Decoder {
public:
    unsigned long long bytes = 0;         // of the file this decoder opened
    virtual ~Decoder() = default;
    virtual size_t read(short* out, size_t frames) = 0;   // 48 kHz stereo; 0 at the end
    virtual bool seek(double seconds) = 0;
    virtual double length() const = 0;
};

// Media Foundation: MP3, FLAC, WAV, M4A/AAC, MP4 (audio), WMA.
class MfDecoder : public Decoder {
    ComPtr<IMFSourceReader> reader;
    int channels = 2, rate = kRate;
    double seconds = 0;
    Resampler rs;
    std::vector<short> pending;
    size_t pendingAt = 0;
    bool ended = false;
    bool configure() {
        ComPtr<IMFMediaType> want;
        if (FAILED(MFCreateMediaType(&want))) return false;
        want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        want->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        want->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        want->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kRate);
        want->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        want->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, kRate * 4);
        if (FAILED(reader->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, want.Get()))) {
            // no converter for that: take 16-bit PCM as it comes and convert here
            ComPtr<IMFMediaType> loose;
            if (FAILED(MFCreateMediaType(&loose))) return false;
            loose->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            loose->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
            loose->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            if (FAILED(reader->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, loose.Get()))) return false;
        }
        ComPtr<IMFMediaType> got;
        if (FAILED(reader->GetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &got))) return false;
        UINT32 c = 2, r = kRate;
        got->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &c);
        got->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &r);
        channels = int(std::max<UINT32>(1, c));
        rate = int(r ? r : kRate);
        rs.setRate(rate);
        return true;
    }
public:
    bool open(const std::wstring& path) {
        ComPtr<IMFByteStream> stream;
        if (FAILED(MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE, path.c_str(), &stream)) ||
            FAILED(MFCreateSourceReaderFromByteStream(stream.Get(), nullptr, &reader))) return false;
        stream->GetLength(&bytes);
        reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        reader->SetStreamSelection(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);
        if (!configure()) return false;
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(reader->GetPresentationAttribute(DWORD(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &v)) && v.vt == VT_UI8)
            seconds = double(v.uhVal.QuadPart) / 1e7;
        PropVariantClear(&v);
        return true;
    }
    size_t read(short* out, size_t frames) override {
        size_t done = 0;
        while (done < frames) {
            if (pendingAt < pending.size()) {
                const size_t take = std::min(frames - done, (pending.size() - pendingAt) / 2);
                std::copy_n(pending.data() + pendingAt, take * 2, out + done * 2);
                pendingAt += take * 2;
                done += take;
                continue;
            }
            if (ended) break;
            pending.clear();
            pendingAt = 0;
            DWORD flags = 0;
            ComPtr<IMFSample> sample;
            if (FAILED(reader->ReadSample(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, nullptr, &sample))) { ended = true; break; }
            if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                ComPtr<IMFMediaType> cur;
                if (SUCCEEDED(reader->GetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &cur))) {
                    UINT32 ch = 0, r = 0;
                    cur->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
                    cur->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &r);
                    if (ch >= 1 && ch <= 16) channels = int(ch);
                    if (r >= 8000 && r <= 384000) { rate = int(r); rs.setRate(rate); }
                }
            }
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) ended = true;
            if (!sample) continue;
            ComPtr<IMFMediaBuffer> buf;
            if (FAILED(sample->ConvertToContiguousBuffer(&buf))) continue;
            BYTE* p = nullptr;
            DWORD len = 0;
            if (FAILED(buf->Lock(&p, nullptr, &len))) continue;
            const auto* s = reinterpret_cast<const short*>(p);
            const size_t n = len / 2 / channels;
            if (channels == 2 && !rs.needed()) pending.assign(s, s + n * 2);
            else {
                std::vector<short> st(n * 2);
                for (size_t i = 0; i < n; ++i) {
                    st[2 * i] = s[i * channels];
                    st[2 * i + 1] = channels > 1 ? s[i * channels + 1] : s[i * channels];
                }
                rs.run(st.data(), n, pending);
            }
            buf->Unlock();
        }
        return done;
    }
    bool seek(double t) override {
        PROPVARIANT v;
        PropVariantInit(&v);
        v.vt = VT_I8;
        v.hVal.QuadPart = LONGLONG(std::max(0.0, t) * 1e7);
        const bool ok = SUCCEEDED(reader->SetCurrentPosition(GUID_NULL, v));
        pending.clear(); pendingAt = 0; ended = false;
        rs.setRate(rate);
        return ok;
    }
    double length() const override { return seconds; }
};

// OGG Vorbis (Media Foundation has no Ogg reader): stb_vorbis, from memory so any file name works.
class VorbisDecoder : public Decoder {
    std::vector<unsigned char> data;
    stb_vorbis* v = nullptr;
    int channels = 2, rate = kRate;
    double seconds = 0;
    Resampler rs;
    std::vector<short> pending;
    size_t pendingAt = 0;
public:
    ~VorbisDecoder() override { if (v) stb_vorbis_close(v); }
    bool open(const std::wstring& path) {
        HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER size{};
        GetFileSizeEx(f, &size);
        if (size.QuadPart <= 0 || size.QuadPart > (1ll << 30)) { CloseHandle(f); return false; }
        data.resize(size_t(size.QuadPart));
        DWORD got = 0;
        const bool ok = ReadFile(f, data.data(), DWORD(data.size()), &got, nullptr) && got == data.size();
        CloseHandle(f);
        if (!ok) return false;
        bytes = data.size();
        int err = 0;
        v = stb_vorbis_open_memory(data.data(), int(data.size()), &err, nullptr);
        if (!v) return false;
        const auto info = stb_vorbis_get_info(v);
        if (info.sample_rate < 8000 || info.sample_rate > 384000 || info.channels < 1) {
            stb_vorbis_close(v);
            v = nullptr;
            return false;
        }
        channels = std::max(1, info.channels);
        rate = int(info.sample_rate);
        rs.setRate(rate);
        seconds = stb_vorbis_stream_length_in_seconds(v);
        return true;
    }
    size_t read(short* out, size_t frames) override {
        size_t done = 0;
        while (done < frames) {
            if (pendingAt < pending.size()) {
                const size_t take = std::min(frames - done, (pending.size() - pendingAt) / 2);
                std::copy_n(pending.data() + pendingAt, take * 2, out + done * 2);
                pendingAt += take * 2;
                done += take;
                continue;
            }
            pending.clear(); pendingAt = 0;
            short st[4096 * 2];
            const int n = stb_vorbis_get_samples_short_interleaved(v, 2, st, 4096 * 2);
            if (n <= 0) break;
            rs.run(st, size_t(n), pending);
        }
        return done;
    }
    bool seek(double t) override {
        pending.clear(); pendingAt = 0;
        rs.setRate(rate);
        return stb_vorbis_seek(v, unsigned(std::max(0.0, t) * rate)) != 0;
    }
    double length() const override { return seconds; }
};

std::unique_ptr<Decoder> openDecoder(const std::wstring& path) {
    if (extOf(path) == L".ogg") {
        auto d = std::make_unique<VorbisDecoder>();
        if (d->open(path)) return d;
        return nullptr;
    }
    auto d = std::make_unique<MfDecoder>();
    if (d->open(path)) return d;
    return nullptr;
}

// A song without some of its parts, as if the file never had them.
class CutDecoder : public Decoder {
    std::unique_ptr<Decoder> inner;
    std::vector<std::pair<double, double>> cuts;
    size_t at = 0;
    double pos = 0;               // in the file
public:
    CutDecoder(std::unique_ptr<Decoder> d, const std::vector<std::pair<double, double>>& parts) : inner(std::move(d)) {
        bytes = inner->bytes;
        const double total = inner->length();
        for (auto c : parts) {
            c.first = std::max(c.first, cuts.empty() ? 0.0 : cuts.back().second);
            if (total > 0) c.second = std::min(c.second, total);
            if (c.second - c.first >= .5) cuts.push_back(c);
        }
        double left = total;
        for (const auto& c : cuts) left -= c.second - c.first;
        if (total > 0 && left < 20) cuts.clear();   // that would be most of the song: not believable
    }
    size_t read(short* out, size_t frames) override {
        size_t done = 0;
        while (done < frames) {
            size_t want = frames - done;
            if (at < cuts.size()) {
                const double until = cuts[at].first - pos;
                if (until * kRate < 1) {
                    pos = cuts[at++].second;
                    if ((inner->length() > 0 && pos > inner->length() - .3) || !inner->seek(pos)) return done;   // nothing after it
                    continue;
                }
                want = std::min(want, size_t(until * kRate));
            }
            const size_t got = inner->read(out + done * 2, want);
            if (!got) break;
            done += got;
            pos += double(got) / kRate;
        }
        return done;
    }
    bool seek(double t) override {
        for (at = 0; at < cuts.size() && t >= cuts[at].first; ++at) t += cuts[at].second - cuts[at].first;
        pos = t;
        return inner->seek(t);
    }
    double length() const override {
        double left = inner->length();
        if (left > 0) for (const auto& c : cuts) left -= c.second - c.first;
        return left;
    }
};

// ---- the library -----------------------------------------------------------------------------------------------------------
struct Song {
    std::wstring path, cover, folder;
    std::string title, artist, album;
    std::vector<lyrics::Line> lyrics;
    Mood mood = Mood::Normal;
    double seconds = 0;
    unsigned long long size = 0, modified = 0, lyricsAt = 0;   // of the file and its .lrc when they were read
    bool tagged = false;          // the file names itself
    bool guest = false;           // not in the library: playFile's
    std::vector<std::pair<double, double>> cuts;   // of a guest: left out
};

Mood moodFromPath(const std::wstring& root, const std::wstring& full) {
    const std::wstring lowRoot = lower(root);
    const std::wstring lowFull = lower(full);
    size_t start = 0;
    if (lowFull.size() > lowRoot.size() + 1 && lowFull.compare(0, lowRoot.size(), lowRoot) == 0 &&
        (lowFull[lowRoot.size()] == L'\\' || lowFull[lowRoot.size()] == L'/'))
        start = lowRoot.size() + 1;
    const size_t lastSlash = lowFull.find_last_of(L"\\/");
    if (lastSlash == std::wstring::npos || lastSlash <= start) return Mood::Normal;
    const std::wstring relDir = lowFull.substr(start, lastSlash - start);
    size_t pos = 0;
    while (pos < relDir.size()) {
        size_t next = relDir.find_first_of(L"\\/", pos);
        if (next == std::wstring::npos) next = relDir.size();
        const std::wstring part = relDir.substr(pos, next - pos);
        if (part == L"chase" || part == L"wanted" || part == L"pursuit" || part == L"police" || part == L"action")
            return Mood::Chase;
        if (part == L"fast" || part == L"highspeed" || part == L"high speed" || part == L"speed" || part == L"highway" || part == L"drift" || part == L"race")
            return Mood::HighSpeed;
        if (part == L"rain" || part == L"storm" || part == L"wet")
            return Mood::Rain;
        if (part == L"night" || part == L"midnight" || part == L"synthwave" || part == L"latenight" || part == L"late night")
            return Mood::Night;
        pos = next + 1;
    }
    return Mood::Normal;
}

const char* moodLabel(Mood m) {
    switch (m) {
        case Mood::Chase: return "Chase";
        case Mood::HighSpeed: return "High Speed";
        case Mood::Rain: return "Rain";
        case Mood::Night: return "Night";
        default: return "Normal";
    }
}

// What YouTube says about an imported song, where the file itself has no tags.
void nameFromYouTube(Song& s, const song_info::Known& known) {
    if (s.tagged || known.title.empty()) return;
    const auto n = song_info::split(song_info::toWide(known.title), song_info::toWide(known.author));
    s.title = utf8(n.title);
    s.artist = utf8(n.artist);
    if (s.album.empty()) s.album = utf8(n.album);
}

// "Artist - Title.mp3" when the file has no tags
void nameFromFile(Song& s) {
    s.tagged = !s.title.empty();
    if (!s.tagged && !song_info::videoId(s.path).empty()) {
        std::wstring name = s.path.substr(s.path.find_last_of(L"\\/") + 1);
        const auto n = song_info::split(name.substr(0, name.find_last_of(L'.')), L"");
        s.title = utf8(n.title);
        if (s.artist.empty()) s.artist = utf8(n.artist);
        if (s.album.empty()) s.album = utf8(n.album);
        return;
    }
    std::wstring base = s.path.substr(s.path.find_last_of(L"\\/") + 1);
    const auto dot = base.find_last_of(L'.');
    if (dot != std::wstring::npos) base.resize(dot);
    const auto dash = base.find(L" - ");
    if (dash != std::wstring::npos && s.artist.empty()) { s.artist = utf8(base.substr(0, dash)); base = base.substr(dash + 3); }
    if (s.title.empty()) s.title = utf8(base);
}

void readTags(Song& s) {
    ComPtr<IPropertyStore> store;
    if (SUCCEEDED(SHGetPropertyStoreFromParsingName(s.path.c_str(), nullptr, GPS_BESTEFFORT, IID_PPV_ARGS(&store)))) {
        auto text = [&](const PROPERTYKEY& k) {
            PROPVARIANT v;
            PropVariantInit(&v);
            std::string r;
            if (SUCCEEDED(store->GetValue(k, &v)) && v.vt != VT_EMPTY) {
                PWSTR str = nullptr;
                if (SUCCEEDED(PropVariantToStringAlloc(v, &str)) && str) { r = utf8(str); CoTaskMemFree(str); }
            }
            PropVariantClear(&v);
            return r;
        };
        s.title = text(PKEY_Title);
        s.artist = text(PKEY_Music_Artist);
        if (s.artist.empty()) s.artist = text(PKEY_Music_AlbumArtist);
        s.album = text(PKEY_Music_AlbumTitle);
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(store->GetValue(PKEY_Media_Duration, &v)) && v.vt == VT_UI8) s.seconds = double(v.uhVal.QuadPart) / 1e7;
        PropVariantClear(&v);
    }
    nameFromFile(s);
}

std::wstring resolveShortcut(const std::wstring& lnk) {
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) ||
        FAILED(link.As(&file)) || FAILED(file->Load(lnk.c_str(), STGM_READ))) return {};
    wchar_t target[MAX_PATH * 2]{};
    if (FAILED(link->GetPath(target, MAX_PATH * 2, nullptr, SLGP_RAWPATH))) return {};
    const DWORD attr = GetFileAttributesW(target);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) ? target : L"";
}

struct Found { std::wstring path, folder; unsigned long long size, modified; };
struct Files {
    std::vector<Found> songs;
    std::map<std::wstring, unsigned long long> lyrics;   // lower-case path of a .lrc -> when it last changed
    std::vector<std::wstring> linked;
    std::set<std::wstring> seen;
};
void walk(const std::wstring& dir, Files& files, int depth, const std::wstring& folder = {}) {
    if (depth > 12 || !files.seen.insert(lower(dir)).second) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        const std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        const std::wstring full = dir + L"\\" + name;
        const auto child = [&](const std::wstring& part) { return folder.empty() ? part : folder + L"\\" + part; };
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) walk(full, files, depth + 1, child(name));
        else if (extOf(name) == L".lnk") {
            const auto target = resolveShortcut(full);
            if (!target.empty()) { files.linked.push_back(target); walk(target, files, depth + 1, child(name.substr(0, name.size() - 4))); }
        } else {
            const auto at = (static_cast<unsigned long long>(fd.ftLastWriteTime.dwHighDateTime) << 32) | fd.ftLastWriteTime.dwLowDateTime;
            const auto low = lower(name);   // "song.temp.mp3": left by an import from before 2.0.3
            const bool leftover = low.size() > 9 && low.compare(low.size() - 9, 9, L".temp.mp3") == 0;
            if (playable(extOf(name)) && !leftover) files.songs.push_back({full, folder, (static_cast<unsigned long long>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow, at});
            else if (extOf(name) == L".lrc") files.lyrics[lower(full)] = at;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

std::wstring coverBeside(const std::wstring& song) {
    const std::wstring dir = song.substr(0, song.find_last_of(L"\\/"));
    for (const wchar_t* n : {L"cover.jpg", L"cover.png", L"folder.jpg", L"folder.png", L"front.jpg", L"album.jpg"}) {
        const std::wstring p = dir + L"\\" + n;
        if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) return p;
    }
    return {};
}

// A UTF-8 .lrc beside the track is read on the library worker, once per discovered file.
std::vector<lyrics::Line> readLyrics(const std::wstring& song) {
    const auto path = song.substr(0, song.find_last_of(L'.')) + L".lrc";
    std::unique_ptr<FILE, decltype(&fclose)> file(_wfopen(path.c_str(), L"rb"), fclose);
    if (!file || fseek(file.get(), 0, SEEK_END) != 0) return {};
    const long bytes = ftell(file.get());
    if (bytes <= 0 || bytes > 128 * 1024 || fseek(file.get(), 0, SEEK_SET) != 0) return {};
    std::string contents(bytes, '\0');
    if (fread(contents.data(), 1, bytes, file.get()) != static_cast<size_t>(bytes)) return {};
    return lyrics::parse(std::move(contents));
}

// ---- the player ------------------------------------------------------------------------------------------------------------
struct Segment { unsigned long long start; int song; double offset; float gain; unsigned long long bytes; };   // where in the ring a song begins

class Player {
public:
    std::wstring music, data;
    Settings cfg;
    std::mutex lock;                  // everything below
    std::condition_variable wake;
    std::thread worker, measurer, finder;
    std::vector<std::thread> movers;       // removed songs on their way to another drive
    std::atomic<bool> ended{false};
    bool quit = false;

    std::vector<Song> songs;
    std::map<std::wstring, int> byPath;   // lower-case path -> songs index
    std::vector<int> order;               // play order (song indices)
    int at = -1;                          // place in order of the song being decoded
    std::mt19937 rng{std::random_device{}()};
    bool ready = false, shuffle = true;
    std::atomic<bool> playing{true};
    unsigned long long retryAt = 0, retryNextAt = 0;   // no song would open: not tried again before this
    int emptyReads = 0;
    std::set<int> emptySongs;   // skip until the file changes or the listener picks it again
    bool hold = false, waiting = false;   // for the next searched song
    int repeatLeft = -1;                  // -1 off, 0 forever, n more plays
    std::map<std::wstring, Loudness> loud;   // lower-case path -> measurement
    std::deque<std::wstring> toMeasure;

    // decoding & gapless/crossfade pre-buffer
    std::unique_ptr<Decoder> dec, nextDec;
    int decSong = -1, nextSong = -1, nextPlace = -1;
    double decPos = 0, nextPos = 0;       // seconds decoded into current / pre-opened next song
    float decGain = 1, nextGain = 1;
    bool xfadeActive = false, xfadeSegPushed = false;
    size_t xfadeDone = 0, xfadeTotal = 0;
    Mood requestedMood = Mood::Normal, activeMood = Mood::Normal;
    int moodCounts[5]{};
    std::set<int> scope;                  // when not empty, the queue holds only these songs (an album or artist picked)
    std::shared_ptr<const std::vector<SongInfo>> listed;   // library()'s snapshot, dropped when the songs change
    std::mutex ringLock;                  // held only for the microsecond ring copy, never during decode/disk I/O
    std::vector<short> ring = std::vector<short>(kRingFrames * 2);
    std::atomic<unsigned long long> written{0}, consumed{0};   // frames
    std::deque<Segment> segs;
    std::mutex commandLock;               // only for the next one, so the game never waits for a song being opened
    std::vector<std::function<void()>> commands;

    // radio clock
    std::atomic<unsigned long long> lastRead{0};
    std::atomic<bool> heardFlag{true};
    double away = 0;                      // seconds the music "played on" unheard
    unsigned long long awayFrom = 0;

    unsigned long long lastSave = 0;
    std::wstring removedDir() const { return data + L"\\removed-music"; }

    // ---- queue ----
    void recountMoods() {
        for (int& c : moodCounts) c = 0;
        for (const auto& s : songs) if (!s.path.empty() && !s.guest) ++moodCounts[static_cast<int>(s.mood)];
    }
    bool anyMoodFolders() const {
        return moodCounts[1] > 0 || moodCounts[2] > 0 || moodCounts[3] > 0 || moodCounts[4] > 0;
    }
    Mood effectiveMood() const {
        if (!playlistKey.empty() || !scope.empty()) return Mood::Normal;   // your own pick wins over the mood folders
        if (guest(decSong)) return activeMood;     // and so does a song from the search, until it ends
        if (!cfg.dynamicMood || requestedMood == Mood::Normal) return Mood::Normal;
        return moodCounts[static_cast<int>(requestedMood)] > 0 ? requestedMood : Mood::Normal;
    }
    bool guest(int song) const { return song >= 0 && song < int(songs.size()) && songs[size_t(song)].guest; }
    bool matchesActiveMood(const Song& s) const {
        if (s.path.empty() || s.guest) return false;
        if (!playlistKey.empty() || !scope.empty()) return scope.count(int(&s - songs.data())) > 0;
        return activeMood == Mood::Normal || s.mood == activeMood;
    }
    void clearNext() {
        nextDec.reset();
        nextSong = -1;
        nextPlace = -1;
        nextPos = 0;
        nextGain = 1.f;
        xfadeActive = false;
        xfadeSegPushed = false;
        xfadeDone = 0;
        xfadeTotal = 0;
    }
    void buildOrder(int keepSong) {
        recountMoods();
        activeMood = effectiveMood();
        std::vector<int> behind;                 // searched songs queued behind the one that stays
        if (guest(keepSong) && at >= 0 && at < int(order.size())) behind.assign(order.begin() + at + 1, order.begin() + afterGuests());
        order.clear();
        for (int i = 0; i < int(songs.size()); ++i)
            if (matchesActiveMood(songs[i])) order.push_back(i);
        if (order.empty() && playlistKey.empty()) {   // safety fallback if the mood folder or the picked songs are gone
            scope.clear();
            activeMood = Mood::Normal;
            for (int i = 0; i < int(songs.size()); ++i) if (!songs[i].path.empty() && !songs[i].guest) order.push_back(i);
        }
        if (shuffle) std::shuffle(order.begin(), order.end(), rng);
        else std::sort(order.begin(), order.end(), [&](int a, int b) { return lower(songs[a].path) < lower(songs[b].path); });
        at = -1;
        order.insert(order.begin(), behind.begin(), behind.end());
        if (guest(keepSong)) order.insert(order.begin(), keepSong);   // still playing: the rest comes after it
        if (keepSong >= 0) {
            auto it = std::find(order.begin(), order.end(), keepSong);
            if (it != order.end()) {
                if (shuffle) std::iter_swap(it, order.begin());   // the song playing stays first, the rest is new
                at = shuffle ? 0 : int(it - order.begin());
            }
        }
    }
    void addToOrder(int song) {                 // a new file: joins the part still to come, the rest keeps its order
        if (!matchesActiveMood(songs[song])) return;
        if (!shuffle) {
            const auto name = lower(songs[song].path);
            const int place = int(std::find_if(order.begin(), order.end(),
                [&](int o) { return !songs[o].guest && lower(songs[o].path) > name; }) - order.begin());
            order.insert(order.begin() + place, song);
            if (place <= at) ++at;
            return;
        }
        const int from = afterGuests();
        std::uniform_int_distribution<int> pick(from, int(order.size()));
        order.insert(order.begin() + pick(rng), song);
    }
    int step(int dir) {                         // next/previous place in the order, reshuffling at the end
        if (order.empty()) return -1;
        int n = at + dir;
        if (n >= int(order.size())) {
            if (shuffle) {
                const int last = at >= 0 ? order[at] : -1;
                std::shuffle(order.begin(), order.end(), rng);
                if (order.size() > 1 && order.front() == last) std::swap(order.front(), order.back());
            }
            n = 0;
        }
        if (n < 0) n = 0;
        return n;
    }

    // ---- library ----
    bool inPlaylist(const Song& song, const std::wstring& key) const {
        const auto prefix = L"P:" + lower(music) + L"|";
        return key.size() > prefix.size() && key.compare(0, prefix.size(), prefix) == 0 &&
            (lower(song.folder) + L"\\").find(key.substr(prefix.size()) + L"\\") == 0;
    }
    std::set<int> playlistMembers(const std::wstring& key) const {
        std::set<int> members;
        for (const auto& entry : byPath)
            if (inPlaylist(songs[entry.second], key)) members.insert(entry.second);
        return members;
    }
    void scan() {
        Files files;
        walk(music, files, 0);
        const auto lyricsOf = [&](const std::wstring& song) {
            const auto it = files.lyrics.find(lower(song.substr(0, song.find_last_of(L'.')) + L".lrc"));
            return it == files.lyrics.end() ? 0ull : it->second;
        };
        std::set<std::wstring> present;
        for (auto& f : files.songs) present.insert(lower(f.path));
        struct Seen { unsigned long long size, modified, lyricsAt; std::wstring folder; };
        std::map<std::wstring, Seen> known;
        {
            std::lock_guard<std::mutex> g(lock);
            for (auto& kv : byPath) { const auto& s = songs[kv.second]; known[kv.first] = {s.size, s.modified, s.lyricsAt, s.folder}; }
        }
        std::vector<Song> fresh, edited;
        const auto youtube = song_info::load(data);
        for (auto& f : files.songs) {
            const auto before = known.find(lower(f.path));
            const auto lyricsAt = lyricsOf(f.path);
            if (before != known.end() && before->second.size == f.size && before->second.modified == f.modified &&
                before->second.lyricsAt == lyricsAt && before->second.folder == f.folder) continue;
            Song s;
            s.path = f.path;
            s.folder = f.folder;
            s.size = f.size;
            s.modified = f.modified;
            s.lyricsAt = lyricsAt;
            readTags(s);   // outside the lock: tags can be slow on big folders
            s.cover = embedded_art::extract(s.path, data, s.size, s.modified);
            if (s.cover.empty()) s.cover = coverBeside(s.path);
            if (const auto id = song_info::videoId(s.path); !id.empty()) {
                if (const auto k = youtube.find(id); k != youtube.end()) nameFromYouTube(s, k->second);
                if (const auto file = song_info::coverFile(data, id); s.cover.empty() && song_info::exists(file)) s.cover = file;
            }
            s.lyrics = readLyrics(s.path);
            s.mood = moodFromPath(music, s.path);
            (before == known.end() ? fresh : edited).push_back(std::move(s));
        }
        std::lock_guard<std::mutex> g(lock);
        // Gone: unqueue it. A decoder can finish if there are still songs to play.
        bool removed = false;
        for (int i = 0; i < int(songs.size()); ++i) {
            if (songs[i].path.empty() || songs[i].guest || present.count(lower(songs[i].path))) continue;
            byPath.erase(lower(songs[i].path));
            songs[i].path.clear();
            auto it = std::find(order.begin(), order.end(), i);
            if (it != order.end()) {
                const int idx = int(it - order.begin());
                order.erase(it);
                if (idx == at) repeatLeft = -1;
                if (idx <= at) --at;
            }
            if (nextSong == i && !xfadeActive) clearNext();
            removed = true;
        }
        for (auto& s : edited) {   // new tags, lyrics, or a copy that had not finished: read again, the queue stays
            const auto it = byPath.find(lower(s.path));
            if (it == byPath.end()) continue;
            emptySongs.erase(it->second);
            Song& o = songs[size_t(it->second)];
            if (s.seconds <= 0) s.seconds = o.seconds;
            if (o.size != s.size) {
                loud.erase(it->first);
                if (std::find(toMeasure.begin(), toMeasure.end(), s.path) == toMeasure.end()) toMeasure.push_back(s.path);
            }
            o = std::move(s);
        }
        if (!fresh.empty() || !edited.empty() || removed) listed.reset();
        const bool first = !ready;
        for (auto& s : fresh) {
            const int id = int(songs.size());
            byPath[lower(s.path)] = id;
            if (!loud.count(lower(s.path))) toMeasure.push_back(s.path);
            songs.push_back(std::move(s));
            if (!first && playlistKey.empty()) addToOrder(id);
        }
        if (first) {
            buildOrder(-1);
            ready = true;
            say("%d songs in %s%s", int(songs.size()), utf8(music).c_str(), files.linked.empty() ? "" : " (with linked folders)");
        } else if (!fresh.empty() || !edited.empty() || removed) {
            if (!playlistKey.empty()) {
                // Keep the decoder and hand-queued files in place. A renamed shortcut can change membership too.
                auto members = playlistMembers(playlistKey);
                for (int i = int(order.size()) - 1; i >= 0; --i) {
                    if (guest(order[i]) || members.count(order[i])) continue;
                    order.erase(order.begin() + i);
                    if (i == at) repeatLeft = -1;
                    if (i <= at) --at;
                }
                scope.swap(members);
                for (int id : scope) if (!members.count(id)) addToOrder(id);
                if (!xfadeActive && scope != members) clearNext();
            }
            if (order.empty()) {
                repeatLeft = -1;
                at = -1;
                jump(-1, 0, false);
            }
            recountMoods();
            retryAt = retryNextAt = 0;       // something changed: worth a new try now
            say("library: %d new, now %d songs", int(fresh.size()), alive());
        }
        if (!toMeasure.empty()) wake.notify_all();
    }
    int alive() const { return static_cast<int>(byPath.size()); }

    // ---- loudness cache ----
    std::wstring loudFile() const { return data + L"\\loudness.txt"; }
    void loadLoudness() {
        decltype(loud) loaded;
        FILE* f = _wfopen(loudFile().c_str(), L"rt, ccs=UTF-8");
        if (!f) return;
        wchar_t line[2048];
        while (fgetws(line, 2048, f)) {
            double lufs = 0, peak = 0;
            wchar_t path[1800]{};
            if (swscanf(line, L"%lf\t%lf\t%1799[^\n]", &lufs, &peak, path) == 3) loaded[lower(path)] = {float(lufs), float(peak)};
        }
        fclose(f);
        std::lock_guard<std::mutex> g(lock);
        loud.swap(loaded);
    }
    void saveLoudness(const std::wstring& path, const Loudness& l) {
        FILE* f = _wfopen(loudFile().c_str(), L"at, ccs=UTF-8");
        if (!f) return;
        fwprintf(f, L"%.2f\t%.4f\t%ls\n", l.lufs, l.peak, path.c_str());
        fclose(f);
    }
    float gainFor(int song) {
        if (!cfg.level || song < 0) return 1;
        auto it = loud.find(lower(songs[song].path));
        if (it == loud.end() || it->second.lufs < -70) return 1;
        const float db = std::clamp(cfg.levelTarget - it->second.lufs, -12.f, 12.f);
        return std::pow(10.f, db / 20);
    }

    // ---- decoding ----
    static std::unique_ptr<Decoder> openFile(const Song& s) {
        auto d = openDecoder(s.path);
        if (d && !s.cuts.empty()) d = std::make_unique<CutDecoder>(std::move(d), s.cuts);
        return d;
    }
    // More searched songs are on their way and the last one here is playing: nothing of yours goes in between.
    bool holding(int song, int place) const {
        return hold && repeatLeft < 0 && guest(song) && !(place >= 0 && place + 1 < int(order.size()) && guest(order[size_t(place + 1)]));
    }
    bool holding() const { return holding(decSong, at); }
    int afterGuests() const {   // the first place after the song playing and the searched ones queued behind it
        int i = std::max(at, -1) + 1;
        while (i < int(order.size()) && guest(order[size_t(i)])) ++i;
        return i;
    }
    bool openSong(int place, double offset) {   // at = place; flushes nothing (callers decide)
        for (int tries = 0; tries < int(order.size()) && place >= 0; ++tries) {
            const int song = order[place];
            if (!songs[song].path.empty() && !emptySongs.count(song)) {
                auto d = openFile(songs[song]);
                if (d) {
                    if (d->length() > 0) songs[song].seconds = d->length();
                    if (!std::isfinite(offset) || offset < 0 || (d->length() > 0 && offset >= d->length()) || (offset > 0 && !d->seek(offset))) offset = 0;
                    dec = std::move(d);
                    decSong = song; decPos = offset; at = place;
                    decGain = gainFor(song);
                    // not measured yet: this song and the one after go to the front of the measuring queue
                    if (cfg.level) {
                        for (int k : {song, order[(place + 1) % int(order.size())]}) {
                            const auto& path = songs[k].path;
                            if (path.empty() || loud.count(lower(path))) continue;
                            auto q = std::find(toMeasure.begin(), toMeasure.end(), path);
                            if (q != toMeasure.end()) toMeasure.erase(q);
                            toMeasure.push_front(path);
                        }
                        wake.notify_all();
                    }
                    segs.push_back({written, song, offset, decGain, dec->bytes});
                    while (segs.size() > 8) segs.pop_front();
                    return true;
                }
                say("can't play %s", utf8(songs[song].path).c_str());
            }
            offset = 0;
            at = place;
            if (holding(song, place)) {
                dec.reset();
                decSong = song;
                waiting = true;
                return false;
            }
            place = step(1);
        }
        dec.reset(); decSong = -1;
        retryAt = GetTickCount64() + 5000;
        return false;
    }
    void flush() {
        { std::lock_guard<std::mutex> rg(ringLock); written.store(consumed.load(std::memory_order_relaxed), std::memory_order_relaxed); }
        previousSegmentSong = -1;
        emptyReads = 0;
        segs.clear();
        clearNext();
        waiting = false;
    }
    void jump(int place, double offset, bool remember = true) {
        if (remember) markHeard();
        flush();
        dec.reset();
        decSong = -1;
        decPos = 0;
        if (place >= 0) { emptySongs.erase(order[place]); openSong(place, offset); }
    }
    int currentSegment(unsigned long long c) const {   // the last segment that has started
        int s = -1;
        for (size_t i = 0; i < segs.size(); ++i) if (segs[i].start <= c) s = int(i);
        return s;
    }
    int currentSegment() const { return currentSegment(consumed.load(std::memory_order_relaxed)); }
    static double heardPos(const Segment& g, unsigned long long c) { return g.offset + double(c - g.start) / kRate; }
    double heardPos(const Segment& g) const { return heardPos(g, consumed.load(std::memory_order_relaxed)); }
    static short softLimit(float x) {
        const float ax = std::fabs(x);
        if (ax > .89f) x = std::copysign(.89f + .11f * std::tanh((ax - .89f) / .11f), x);
        return short(std::lround(x * 32767.f));
    }
    bool prepareNext(int forcedPlace = -1) {
        if (nextDec || order.empty()) return nextDec != nullptr;
        if (forcedPlace < 0 && holding()) return false;
        int place = forcedPlace >= 0 ? forcedPlace : (repeatLeft >= 0 ? at : step(1));
        for (int tries = 0; tries < int(order.size()) && place >= 0; ++tries) {
            const int song = order[place];
            if (forcedPlace < 0 && hold && repeatLeft < 0 && guest(decSong) && (!guest(song) || place == at)) break;
            if (!songs[song].path.empty() && !emptySongs.count(song)) {
                auto d = openFile(songs[song]);
                if (d) {
                    if (d->length() > 0) songs[song].seconds = d->length();
                    nextDec = std::move(d);
                    nextSong = song;
                    nextPlace = place;
                    nextPos = 0;
                    nextGain = gainFor(song);
                    if (cfg.level && !loud.count(lower(songs[song].path))) {
                        const auto& path = songs[song].path;
                        auto q = std::find(toMeasure.begin(), toMeasure.end(), path);
                        if (q != toMeasure.end()) toMeasure.erase(q);
                        toMeasure.push_front(path);
                        wake.notify_all();
                    }
                    return true;
                }
                say("can't play %s", utf8(songs[song].path).c_str());
            }
            place = (place + 1) % int(order.size());
        }
        retryNextAt = GetTickCount64() + 1000;
        return false;
    }
    void promoteNext() {
        if (repeatLeft >= 0 && nextSong == decSong) {
            if (repeatLeft == 1) repeatLeft = -1;
            else if (repeatLeft > 1) --repeatLeft;
        }
        dec = std::move(nextDec);
        decSong = nextSong;
        {
            auto it = std::find(order.begin(), order.end(), decSong);
            if (it != order.end()) at = int(it - order.begin());
            else if (nextPlace >= 0 && nextPlace < int(order.size())) at = nextPlace;
            else at = order.empty() ? -1 : 0;
        }
        decPos = nextPos;
        decGain = nextGain;
        if (!xfadeSegPushed && decSong >= 0) {
            segs.push_back({written.load(std::memory_order_relaxed), decSong, decPos, decGain, dec->bytes});
            while (segs.size() > 8) segs.pop_front();
        }
        nextSong = -1;
        nextPlace = -1;
        nextPos = 0;
        nextGain = 1.f;
        xfadeActive = false;
        xfadeSegPushed = false;
        xfadeDone = 0;
        xfadeTotal = 0;
    }
    void applyMood(Mood nextMood, bool crossfadeNow) {
        requestedMood = nextMood;
        const Mood target = effectiveMood();
        if (target == activeMood) return;
        const int prevSong = decSong;
        clearNext();
        buildOrder(-1);
        say("mood -> %s (%d tracks)", moodLabel(activeMood), int(order.size()));
        if (order.empty()) return;
        // Avoid immediately replaying the exact song that was just playing if another track is available.
        int startPlace = 0;
        if (order.size() > 1 && order[0] == prevSong) startPlace = 1;
        if (crossfadeNow && dec && playing.load(std::memory_order_relaxed)) {
            if (prepareNext(startPlace)) {
                xfadeActive = true;
                xfadeSegPushed = false;
                xfadeDone = 0;
                xfadeTotal = size_t(2) * kRate;   // smooth 2 s equal-power transition into the new mood
                return;
            }
        }
        if (dec) jump(startPlace, 0);
        else at = startPlace;
    }
    void fill() {   // decode into the ring while there's room
        if (!playing || order.empty() || (!dec && GetTickCount64() < retryAt)) return;
        if (waiting) {
            if (hold) return;
            waiting = false;                 // none came after all: your own go on
            if (!openSong(step(1), 0)) return;
        }
        if (!dec && !openSong(at >= 0 ? at : step(1), 0)) return;
        short buf[4096 * 2];
        short bufB[4096 * 2];
        while (written.load(std::memory_order_relaxed) - consumed.load(std::memory_order_relaxed) + 4096 <= kRingFrames) {
            const double songLen = decSong >= 0 ? songs[decSong].seconds : 0.0;
            const int xfadeSec = std::clamp(cfg.crossfade, 0, 8);
            const double preOpenWindow = std::max<double>(xfadeSec + 4.0, 5.0);
            if (decPos > 0 && !nextDec && songLen > 0 && (songLen - decPos) <= preOpenWindow && GetTickCount64() >= retryNextAt)
                prepareNext();
            if (!xfadeActive && nextDec && xfadeSec > 0 && songLen > double(xfadeSec * 2 + 4) &&
                (songLen - decPos) <= double(xfadeSec)) {
                xfadeActive = true;
                xfadeSegPushed = false;
                xfadeDone = 0;
                xfadeTotal = size_t(xfadeSec) * kRate;
            }

            if (xfadeActive && nextDec) {
                const size_t remain = xfadeDone < xfadeTotal ? (xfadeTotal - xfadeDone) : 0;
                const size_t chunk = std::min<size_t>(4096, remain ? remain : 4096);
                const size_t nA = dec ? dec->read(buf, chunk) : 0;
                const size_t nB = nextDec->read(bufB, chunk);
                const size_t n = std::max(nA, nB);
                if (n == 0) { promoteNext(); continue; }
                const float wantA = gainFor(decSong);
                const float wantB = gainFor(nextSong);
                const auto baseWritten = written.load(std::memory_order_relaxed);
                constexpr float kHalfPi = 1.57079632679f;
                for (size_t i = 0; i < n; ++i) {
                    decGain += (wantA - decGain) * .00003f;
                    nextGain += (wantB - nextGain) * .00003f;
                    const float t = xfadeTotal ? std::clamp(float(xfadeDone + i) / float(xfadeTotal), 0.f, 1.f) : 1.f;
                    const float wOut = std::cos(t * kHalfPi);
                    const float wIn  = std::sin(t * kHalfPi);
                    const float aL = i < nA ? (buf[2 * i] * decGain / 32768.f) : 0.f;
                    const float aR = i < nA ? (buf[2 * i + 1] * decGain / 32768.f) : 0.f;
                    const float bL = i < nB ? (bufB[2 * i] * nextGain / 32768.f) : 0.f;
                    const float bR = i < nB ? (bufB[2 * i + 1] * nextGain / 32768.f) : 0.f;
                    buf[2 * i]     = softLimit(aL * wOut + bL * wIn);
                    buf[2 * i + 1] = softLimit(aR * wOut + bR * wIn);
                }
                if (!xfadeSegPushed && (xfadeDone + n >= xfadeTotal / 2 || nA == 0)) {
                    const size_t midOff = (xfadeDone < xfadeTotal / 2) ? (xfadeTotal / 2 - xfadeDone) : 0;
                    const double nextAtMid = nextPos + double(std::min(midOff, nB)) / kRate;
                    segs.push_back({baseWritten + std::min(midOff, n), nextSong, nextAtMid, nextGain, nextDec->bytes});
                    while (segs.size() > 8) segs.pop_front();
                    xfadeSegPushed = true;
                }
                {
                    std::lock_guard<std::mutex> rg(ringLock);
                    const auto w = written.load(std::memory_order_relaxed);
                    for (size_t i = 0; i < n; ++i) {
                        const size_t slot = size_t((w + i) % kRingFrames) * 2;
                        ring[slot] = buf[2 * i]; ring[slot + 1] = buf[2 * i + 1];
                    }
                    written.store(w + n, std::memory_order_release);
                }
                decPos += double(nA) / kRate;
                nextPos += double(nB) / kRate;
                xfadeDone += n;
                if (xfadeDone >= xfadeTotal || nA == 0) promoteNext();
                continue;
            }

            size_t n = dec->read(buf, 4096);
            if (!n && decPos == 0) {
                // No first frame. Yield to commands and shutdown before reopening, even on repeat.
                dec.reset();
                clearNext();
                if (!segs.empty() && segs.back().song == decSong && segs.back().start == written) segs.pop_back();
                if (++emptyReads < 3) return;
                say("no audio after 3 tries: %s", utf8(songs[decSong].path).c_str());
                emptySongs.insert(decSong);
                repeatLeft = -1;
                emptyReads = 0;
                if (holding()) {
                    waiting = true;
                    return;
                }
                decSong = -1;
                for (int i = 0; i < int(order.size()); ++i) {
                    at = (at + 1) % int(order.size());
                    if (!songs[order[at]].path.empty() && !emptySongs.count(order[at])) return;
                }
                playing = false;
                at = -1;
                flush();
                return;
            }
            emptyReads = 0;
            if (n == 0) {   // end of song: instant gapless swap if pre-opened, otherwise open directly
                if (nextDec) {
                    promoteNext();
                    continue;
                }
                if (repeatLeft >= 0) {
                    if (repeatLeft == 1) repeatLeft = -1; else if (repeatLeft > 1) --repeatLeft;
                    dec.reset();
                    const int place = at;
                    if (!openSong(place, 0)) return;
                } else if (holding()) {
                    waiting = true;
                    return;
                } else {
                    dec.reset();
                    if (!openSong(step(1), 0)) return;
                }
                continue;
            }
            const float want = gainFor(decSong);   // a measurement that lands mid-song eases in
            for (size_t i = 0; i < n * 2; ++i) {   // gain with a soft limit just under full scale
                if ((i & 1) == 0) decGain += (want - decGain) * .00003f;
                buf[i] = softLimit(buf[i] * decGain / 32768.f);
            }
            {
                std::lock_guard<std::mutex> rg(ringLock);
                const auto w = written.load(std::memory_order_relaxed);
                for (size_t i = 0; i < n; ++i) {
                    const size_t slot = size_t((w + i) % kRingFrames) * 2;
                    ring[slot] = buf[2 * i]; ring[slot + 1] = buf[2 * i + 1];
                }
                written.store(w + n, std::memory_order_release);
            }
            decPos += double(n) / kRate;
        }
    }

    // radio clock: ViceWave unheard (not paused) for a while: skip ahead by that time, across songs
    void clockTick() {
        const unsigned long long now = GetTickCount64();
        const bool heardNow = heardFlag && now - lastRead < 400;
        if (!cfg.radioClock || !playing || order.empty()) { awayFrom = 0; away = 0; return; }
        if (!heardNow) {
            if (!awayFrom) awayFrom = now;
            return;
        }
        if (!awayFrom) return;
        away = double(now - awayFrom) / 1000;
        awayFrom = 0;
        if (away < 2 || guest(decSong)) { away = 0; return; }   // a searched song waits for you: what follows it isn't here yet
        const int si = currentSegment();
        int place = at;
        double pos = si >= 0 ? heardPos(segs[si]) : decPos;
        if (si >= 0) { place = int(std::find(order.begin(), order.end(), segs[si].song) - order.begin()); if (place >= int(order.size())) place = at; }
        if (place < 0 || place >= int(order.size())) place = 0;
        double left = away;
        int guard = 0;
        while (guard++ < 5000) {
            const double len = songs[order[place]].seconds > 0 ? songs[order[place]].seconds : 180;
            if (pos + left < len) { pos += left; break; }
            left -= len - pos;
            pos = 0;
            place = (place + 1) % int(order.size());   // walks the order as it stands (no reshuffle mid-walk)
        }
        say("radio clock: %.0f s away, on to %s", away, songs[order[place]].title.c_str());
        away = 0;
        jump(place, pos);
    }

    // ---- remember position ----
    std::wstring stateFile() const { return data + L"\\player-state.ini"; }
    // Worker only. Stable paths survive changes in scan order and phone row IDs.
    struct Bookmark { std::wstring key, file; unsigned long long bytes; double seconds; };
    std::deque<Bookmark> bookmarks;
    std::wstring playlistKey;
    bool bookmarksDirty = false;
    int previousSegmentSong = -1;
    void trackCompletion() {
        if (!cfg.rememberPosition) return;
        const int si = currentSegment();
        if (si < 0) return;
        const int now = segs[si].song;
        if (now == previousSegmentSong) return;
        const int previous = previousSegmentSong;
        previousSegmentSong = now;
        if (previous < 0 || guest(previous) || songs[previous].seconds < 600) return;
        // A continuous change of segment means we reached the end, including crossfades.
        // Explicit skips flush the segments and leave the interrupted mix bookmarked.
        const auto key = L"M:" + lower(songs[previous].path);
        const auto it = std::find_if(bookmarks.begin(), bookmarks.end(), [&](const Bookmark& b){ return b.key == key; });
        if (it != bookmarks.end()) { bookmarks.erase(it); bookmarksDirty = true; }
    }
    std::wstring bookmarkFile() const { return data + L"\\resume.tsv"; }
    void loadMarks() {
        decltype(bookmarks) loaded;
        FILE* f = _wfopen(bookmarkFile().c_str(), L"rt, ccs=UTF-8");
        if (!f) return;
        wchar_t line[8192], key[4096], path[4096];
        unsigned long long bytes; double seconds;
        for (int i = 0; i < 128 && fgetws(line, 8192, f); ++i)
            if (swscanf(line, L"%llu\t%lf\t%4095[^\t]\t%4095[^\r\n]", &bytes, &seconds, key, path) == 4 &&
                std::isfinite(seconds) && seconds >= 0 && seconds < 604800)
                loaded.push_back({key, path, bytes, seconds});
        fclose(f);
        std::lock_guard<std::mutex> g(lock);
        bookmarks.swap(loaded);
    }
    void markHeard() {
        if (!cfg.rememberPosition) return;
        const auto c = consumed.load(std::memory_order_relaxed);
        const int i = currentSegment(c);
        if (i < 0 || guest(segs[i].song)) return;
        const auto& s = songs[segs[i].song];
        if (s.path.empty() || s.seconds <= 0 || !segs[i].bytes || s.size != segs[i].bytes) return;
        const double t = heardPos(segs[i], c);
        if (!std::isfinite(t) || t < 0) return;
        auto mark = [&](const std::wstring& key, bool mix) {
            auto old = std::find_if(bookmarks.begin(), bookmarks.end(), [&](const Bookmark& b){ return b.key == key; });
            const bool finished = t >= s.seconds - (mix ? 15 : 1);
            if (old != bookmarks.end()) {
                if (!finished && old->file == s.path && old->bytes == s.size && old->seconds == t) return;
                bookmarks.erase(old);
                bookmarksDirty = true;
            }
            if (finished || (mix && t < 5)) return;
            bookmarks.push_front({key, s.path, s.size, t});
            if (bookmarks.size() > 128) bookmarks.pop_back();
            bookmarksDirty = true;
        };
        if (!playlistKey.empty() && scope.count(segs[i].song)) mark(playlistKey, false);
        if (s.seconds >= 600) mark(L"M:" + lower(s.path), true);
    }
    void saveMarks() {
        if (!bookmarksDirty) return;
        const auto temp = bookmarkFile() + L".new";
        FILE* f = _wfopen(temp.c_str(), L"wt, ccs=UTF-8");
        if (!f) return;
        bool ok = true;
        for (const auto& b : bookmarks)
            if (fwprintf(f, L"%llu\t%.3f\t%ls\t%ls\n", b.bytes, b.seconds, b.key.c_str(), b.file.c_str()) < 0) { ok = false; break; }
        if (!fclose(f) && ok && MoveFileExW(temp.c_str(), bookmarkFile().c_str(), MOVEFILE_REPLACE_EXISTING)) bookmarksDirty = false;
    }
    void saveState() {
        if (!cfg.rememberPosition) return;
        markHeard(); saveMarks();
        const auto c = consumed.load(std::memory_order_relaxed);
        const int si = currentSegment(c);
        if (si < 0 || guest(segs[si].song)) return;
        const auto& seg = segs[si];
        const auto& song = songs[seg.song];
        if (song.path.empty() || !seg.bytes || song.size != seg.bytes) return;
        // Written here, as UTF-8: Windows' own .ini calls turn a name in Japanese into question marks.
        FILE* f = nullptr;
        if (_wfopen_s(&f, (stateFile() + L".new").c_str(), L"wb") || !f) return;
        fprintf(f, "\xef\xbb\xbf[Player]\r\nSong=%s\r\nSize=%llu\r\nPosition=%.3f\r\nPlaylist=%s\r\n",
            utf8(song.path).c_str(), seg.bytes, heardPos(seg, c), utf8(playlistKey).c_str());
        if (fclose(f) == 0) MoveFileExW((stateFile() + L".new").c_str(), stateFile().c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    void restoreState() {
        if (!cfg.rememberPosition) return;
        std::wstring savedList;
        std::string size;
        wchar_t song[2048]{}, pos[64]{};
        std::string text;
        if (FILE* f = nullptr; !_wfopen_s(&f, stateFile().c_str(), L"rb") && f) {
            char all[8192];
            text.assign(all, fread(all, 1, sizeof all, f));
            fclose(f);
        }
        if (text.compare(0, 3, "\xef\xbb\xbf") == 0) {
            const auto value = [&](const char* key) {
                const auto at = text.find(std::string("\n") + key + "=");
                if (at == std::string::npos) return std::string{};
                const auto from = at + std::strlen(key) + 2;
                return text.substr(from, text.find_first_of("\r\n", from) - from);
            };
            size = value("Size");
            savedList = song_info::toWide(value("Playlist"));
            wcsncpy_s(song, song_info::toWide(value("Song")).c_str(), _TRUNCATE);
            wcsncpy_s(pos, song_info::toWide(value("Position")).c_str(), _TRUNCATE);
        } else {   // from before 2.0.1
            GetPrivateProfileStringW(L"Player", L"Song", L"", song, 2048, stateFile().c_str());
            GetPrivateProfileStringW(L"Player", L"Position", L"0", pos, 64, stateFile().c_str());
        }
        auto it = byPath.find(lower(song));
        if (it == byPath.end() || (!size.empty() && size != std::to_string(songs[it->second].size))) return;
        const auto prefix = L"P:" + lower(music) + L"|";
        if (savedList.size() > prefix.size() && savedList.compare(0, prefix.size(), prefix) == 0) {
            scope = playlistMembers(savedList);
            if (scope.count(it->second)) { playlistKey = savedList; buildOrder(it->second); }
            else scope.clear();
        }
        auto o = std::find(order.begin(), order.end(), it->second);
        if (o == order.end()) return;
        jump(int(o - order.begin()), _wtof(pos));
        say("resuming %s at %.0f s", songs[it->second].title.c_str(), _wtof(pos));
    }

    void run() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        MFStartup(MF_VERSION, MFSTARTUP_LITE);
        CreateDirectoryW(data.c_str(), nullptr);
        CreateDirectoryW(music.c_str(), nullptr);
        loadLoudness();
        loadMarks();
        scan();
        { std::lock_guard<std::mutex> g(lock); restoreState(); }
        HANDLE change = FindFirstChangeNotificationW(music.c_str(), TRUE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE);
        unsigned long long rescanAt = 0, linkedScan = GetTickCount64() + 15000;
        while (true) {
            {
                std::unique_lock<std::mutex> g(lock);
                if (quit) break;
                std::vector<std::function<void()>> cmds;
                { const std::lock_guard<std::mutex> c(commandLock); cmds.swap(commands); }
                for (auto& c : cmds) c();
                clockTick();
                fill();
                trackCompletion();
                const unsigned long long now = GetTickCount64();
                if (now - lastSave > 10000) { lastSave = now; saveState(); }
                wake.wait_for(g, std::chrono::milliseconds(15));
                if (quit) break;
            }
            const unsigned long long now = GetTickCount64();
            if (change != INVALID_HANDLE_VALUE && WaitForSingleObject(change, 0) == WAIT_OBJECT_0) {
                rescanAt = now + 1500;   // wait for copies to settle
                FindNextChangeNotification(change);
            }
            if ((rescanAt && now >= rescanAt) || now >= linkedScan) { rescanAt = 0; linkedScan = now + 15000; scan(); }
        }
        { std::lock_guard<std::mutex> g(lock); saveState(); clearNext(); dec.reset(); }
        if (change != INVALID_HANDLE_VALUE) FindCloseChangeNotification(change);
        MFShutdown();
        CoUninitialize();
    }

    // background loudness measurement: one song at a time, low priority
    // Third thread: names and covers for songs imported from YouTube, one at a time, each asked for once.
    void lookUp() {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        CreateDirectoryW((data + L"\\covers").c_str(), nullptr);
        std::map<std::wstring, song_info::Known> known = song_info::load(data);
        std::set<std::wstring> done;
        int failures = 0;
        unsigned long long shown = GetTickCount64();
        bool changed = false;
        std::unique_lock<std::mutex> l(lock);
        while (!quit) {
            std::wstring id, path;
            bool needName = false, needCover = false;
            const int count = int(songs.size());
            for (int n = 0; cfg.lookUp && net::allowed() && ready && n < count; ++n) {   // the song playing first
                const auto& s = songs[size_t((n + std::max(decSong, 0)) % count)];
                if (s.path.empty()) continue;
                id = song_info::videoId(s.path);
                if (id.empty() || done.count(id)) { id.clear(); continue; }
                needName = !s.tagged && !known.count(id);
                needCover = s.cover.empty();
                if (needName || needCover) { path = s.path; break; }
                done.insert(id);
                id.clear();
            }
            const auto now = GetTickCount64();
            if (changed && (id.empty() || now - shown > 8000)) { listed.reset(); changed = false; shown = now; }   // lists follow in batches
            if (id.empty()) { wake.wait_for(l, std::chrono::seconds(3)); continue; }
            l.unlock();
            song_info::Known found;
            const auto file = song_info::coverFile(data, id);
            bool saved = song_info::exists(file);
            const bool reached = (!needName || song_info::lookUp(id, found)) && (!needCover || saved || song_info::fetchCover(id, file, saved));
            if (reached && needName) { known[id] = found; song_info::remember(data, id, found); }
            l.lock();
            if (reached) { done.insert(id); failures = 0; } else ++failures;
            const auto it = byPath.find(lower(path));
            if (reached && it != byPath.end()) {
                auto& s = songs[size_t(it->second)];
                if (needName) nameFromYouTube(s, found);
                if (saved && s.cover.empty()) s.cover = file;
                changed = true;
            }
            // Easy on the server; offline, wait longer and longer.
            wake.wait_for(l, reached ? std::chrono::milliseconds(120) : std::chrono::milliseconds(std::min(300, 5 << std::min(failures, 6)) * 1000),
                [&] { return quit; });
        }
        l.unlock();
        if (SUCCEEDED(com)) CoUninitialize();
    }

    void measure() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        MFStartup(MF_VERSION, MFSTARTUP_LITE);
        while (true) {
            std::wstring path;
            {
                std::unique_lock<std::mutex> g(lock);
                wake.wait(g, [&] { return quit || (!toMeasure.empty() && cfg.level); });
                if (quit) break;
                path = toMeasure.front();
                toMeasure.pop_front();
            }
            auto d = openDecoder(path);
            if (!d) continue;
            LoudnessMeter meter(kRate);
            short buf[4096 * 2];
            bool stop = false;
            for (size_t n; !stop && (n = d->read(buf, 4096)) > 0;) {
                meter.add(buf, n);
                std::lock_guard<std::mutex> g(lock);
                stop = quit;
            }
            if (stop) break;
            const Loudness l = meter.result();
            std::lock_guard<std::mutex> g(lock);
            loud[lower(path)] = l;
            if (byPath.count(lower(path))) saveLoudness(path, l);   // not a searched song's: its file goes away
        }
        MFShutdown();
        CoUninitialize();
    }
};

Player* g = nullptr;
unsigned g_run = 0;                       // which player, for the answers kept below
std::mutex readerLock;
Player* audioPlayer = nullptr;
std::atomic<unsigned long long> exclusiveUntil{0};
template <class F> void post(F f) {
    if (!g) return;
    { const std::lock_guard<std::mutex> l(g->commandLock); g->commands.push_back(f); }
    g->wake.notify_all();
}

}  // namespace

void start(const std::wstring& musicFolder, const std::wstring& dataFolder, const Settings& s, LogFn log) {
    if (g) return;
    g_log = log;
    g = new Player();
    ++g_run;
    g->music = musicFolder;
    g->data = dataFolder;
    g->cfg = s;
    g->shuffle = s.shuffle;
    g->playing = s.autoplay;
    try {
        g->worker = std::thread([] { g->run(); });
        g->measurer = std::thread([] { g->measure(); });
        song_info::begin();
        g->finder = std::thread([] { g->lookUp(); });
    } catch (...) {
        stop();
        throw;
    }
    const std::lock_guard<std::mutex> l(readerLock);
    audioPlayer = g;
}

void stop() {
    if (!g) return;
    { const std::lock_guard<std::mutex> l(readerLock); audioPlayer = nullptr; }
    { std::lock_guard<std::mutex> l(g->lock); g->quit = true; }
    song_info::cancel();
    g->wake.notify_all();
    if (g->finder.joinable()) g->finder.join();
    if (g->worker.joinable()) g->worker.join();
    if (g->measurer.joinable()) g->measurer.join();
    g->ended = true;
    for (auto& mover : g->movers) mover.join();
    delete g;
    g = nullptr;
    song_info::begin();   // the phone's search asks through it too
}

void configure(const Settings& s) {
    post([s] {
        const bool shuffleChanged = s.shuffle != g->shuffle;
        const bool moodChanged = s.dynamicMood != g->cfg.dynamicMood;
        g->cfg = s;
        if (shuffleChanged) { g->shuffle = s.shuffle; g->clearNext(); g->buildOrder(g->decSong); }
        if (moodChanged) g->applyMood(s.dynamicMood ? g->requestedMood : Mood::Normal, false);
        if (!s.radioClock) g->awayFrom = 0;
    });
}

void play() { post([] { if (g->at < 0) g->emptySongs.clear(); g->playing = true; }); }
void pause() { post([] { g->playing = false; }); }
void toggle() { post([] { if (g->at < 0) g->emptySongs.clear(); g->playing = !g->playing; }); }
void next() { post([] { g->repeatLeft = -1; g->jump(g->step(1), 0); }); }
void previous() {
    post([] {
        g->repeatLeft = -1;
        const int si = g->currentSegment();
        const double pos = si >= 0 ? g->heardPos(g->segs[si]) : 0;
        int place = g->at;
        if (si >= 0) { auto it = std::find(g->order.begin(), g->order.end(), g->segs[si].song); if (it != g->order.end()) place = int(it - g->order.begin()); }
        if (pos > 3 || place <= 0) g->jump(place, 0);
        else g->jump(place - 1, 0);
    });
}
void seekBy(double d) {
    post([d] {
        const int si = g->currentSegment();
        if (si < 0) return;
        const auto seg = g->segs[si];
        const double len = g->songs[seg.song].seconds;
        double to = std::max(0.0, g->heardPos(seg) + d);
        if (len > 0 && to >= len - .5) to = std::max(0.0, len - .5);
        auto it = std::find(g->order.begin(), g->order.end(), seg.song);
        g->jump(it != g->order.end() ? int(it - g->order.begin()) : g->at, to);
    });
}
void seekTo(double t) {
    post([t] {
        const int si = g->currentSegment();
        if (si < 0) return;
        auto it = std::find(g->order.begin(), g->order.end(), g->segs[si].song);
        g->jump(it != g->order.end() ? int(it - g->order.begin()) : g->at, std::max(0.0, t));
    });
}
void playSong(int id, std::vector<int> scope, std::wstring playlist) {
    post([id, scope = std::move(scope), playlist = std::move(playlist)]() mutable {
        const auto alive = [](int song) { return song >= 0 && song < int(g->songs.size()) && !g->songs[song].path.empty(); };
        if (id >= 0 && !alive(id)) return;
        g->markHeard();
        g->playlistKey = playlist.empty() ? L"" : L"P:" + lower(g->music) + L"|" + lower(playlist);
        if (!g->playlistKey.empty()) {
            g->scope = g->playlistMembers(g->playlistKey);
            if (!g->scope.count(id)) id = -1;
        } else {
            g->scope.clear();
            for (int song : scope) if (alive(song)) g->scope.insert(song);
        }
        double offset = 0;
        if (g->cfg.rememberPosition) {
            const auto key = id < 0 ? g->playlistKey : L"M:" + lower(g->songs[id].path);
            for (const auto& b : g->bookmarks) if (b.key == key) {
                const auto it = g->byPath.find(lower(b.file));
                if (it == g->byPath.end() || (id < 0 ? !g->scope.count(it->second) : id != it->second)) break;
                const Song& s = g->songs[it->second];
                if (s.size != b.bytes || (s.seconds > 0 && b.seconds >= s.seconds - 1)) break;
                id = it->second;
                offset = b.seconds;
                break;
            }
        }
        g->repeatLeft = -1;
        g->clearNext();
        g->buildOrder(id);
        if (g->order.empty()) { g->jump(-1, 0, false); return; }
        if (id >= 0 && g->at < 0) {   // outside the mood folder playing now: put it at the front
            g->order.insert(g->order.begin(), id);
            g->at = 0;
        }
        g->playing = true;
        g->jump(std::max(g->at, 0), offset, false);
    });
}
void playQueued(int id) {
    post([id] {
        const auto it = std::find(g->order.begin(), g->order.end(), id);
        if (it == g->order.end()) return;
        g->repeatLeft = -1;
        g->playing = true;
        g->jump(int(it - g->order.begin()), 0);
    });
}
static int guestOf(const File& f) {   // its place among the songs; made when it is new. On the worker, under the lock.
    int id = -1;
    for (int i = 0; i < int(g->songs.size()); ++i) if (g->guest(i) && !_wcsicmp(g->songs[i].path.c_str(), f.path.c_str())) id = i;
    if (id < 0) {
        Song s;
        s.path = f.path;
        s.guest = true;
        id = int(g->songs.size());
        g->songs.push_back(std::move(s));
    }
    auto& s = g->songs[size_t(id)];
    s.title = f.title;
    s.artist = f.artist;
    s.cover = f.cover;
    s.cuts = f.cuts;
    return id;
}
void playFile(const File& f) {
    post([f] {
        const int id = guestOf(f);
        g->clearNext();
        // In after the song heard now; the ones played like this before leave the queue.
        for (int i = int(g->order.size()) - 1; i >= 0; --i)
            if (g->guest(g->order[i])) { g->order.erase(g->order.begin() + i); if (i <= g->at) --g->at; }
        const int place = std::clamp(g->at + 1, 0, int(g->order.size()));
        g->order.insert(g->order.begin() + place, id);
        g->repeatLeft = -1;
        g->playing = true;
        g->jump(place, 0);
    });
}
void queueFile(const File& f) {
    post([f] {
        const int id = guestOf(f);
        if (g->at < 0 || g->at >= int(g->order.size()) || !g->guest(g->order[size_t(g->at)])) return;   // something else plays by now
        const int place = g->afterGuests();
        if (std::find(g->order.begin() + g->at, g->order.begin() + place, id) != g->order.begin() + place) return;
        g->order.insert(g->order.begin() + place, id);
        if (!g->xfadeActive && !(g->nextDec && g->guest(g->nextSong))) g->clearNext();   // the song after was one of yours
        if (g->waiting) g->jump(g->at + 1, 0);
    });
}
void holdFiles(bool on) { post([on] { g->hold = on; }); }
ResumePoint resumePoint() {
    // At most one suggestion. Never wait for decoding on the game's phone tick.
    static unsigned run = 0;
    static ResumePoint last;
    if (!g) return {};
    if (run != g_run) { run = g_run; last = {}; }
    std::unique_lock<std::mutex> l(g->lock, std::try_to_lock);
    if (!l) return last;
    last = {};
    if (!g->ready || !g->cfg.rememberPosition || g->bookmarks.empty()) return last;
    const auto prefix = L"P:" + lower(g->music) + L"|";
    const int seg = g->currentSegment();
    const int current = seg < 0 ? -1 : g->segs[seg].song;
    for (const auto& b : g->bookmarks) {
        if (b.seconds < 5 || b.key == g->playlistKey) continue;
        const auto it = g->byPath.find(lower(b.file));
        if (it == g->byPath.end() || it->second == current) continue;
        const auto& song = g->songs[it->second];
        if (song.size != b.bytes || (song.seconds > 0 && b.seconds >= song.seconds - 1)) continue;
        if (b.key.compare(0, prefix.size(), prefix) == 0) {
            const auto& dir = song.folder;
            const auto name = b.key.substr(prefix.size());
            if (name.empty() || (lower(dir) + L"\\").find(name + L"\\") != 0) continue;
            last.folder = dir.substr(0, name.size());
        } else if (b.key != L"M:" + lower(song.path)) continue;
        last.song = it->second;
        last.seconds = b.seconds;
        break;
    }
    return last;
}

std::shared_ptr<const std::vector<SongInfo>> library() {
    // The player holds its lock while it opens or decodes a song. The game asks from its own thread, so while it is
    // held these three give their last answer instead of waiting.
    static const auto none = std::make_shared<const std::vector<SongInfo>>();
    static std::shared_ptr<const std::vector<SongInfo>> last = none;
    static unsigned run = 0;
    if (!g) return none;
    if (run != g_run) { run = g_run; last = none; }
    std::unique_lock<std::mutex> l(g->lock, std::try_to_lock);
    if (!l) return last;
    if (!g->ready) return none;
    if (!g->listed) {
        auto list = std::make_shared<std::vector<SongInfo>>();
        list->reserve(g->songs.size());
        for (int i = 0; i < int(g->songs.size()); ++i) {
            const auto& s = g->songs[i];
            if (!s.path.empty() && !s.guest) list->push_back({i, s.title, s.artist, s.album, s.path, s.cover, s.seconds, s.folder});
        }
        g->listed = std::move(list);
    }
    last = g->listed;
    return last;
}
Queue queue() {
    static Queue last;
    static unsigned run = 0;
    Queue q;
    if (!g) return q;
    if (run != g_run) { run = g_run; last = {}; }
    std::unique_lock<std::mutex> l(g->lock, std::try_to_lock);
    if (!l) return last;
    q.songs = g->order;
    q.scoped = !g->playlistKey.empty() || !g->scope.empty();
    const int si = g->currentSegment();
    const int song = si >= 0 ? g->segs[si].song : g->decSong;
    const auto it = std::find(g->order.begin(), g->order.end(), song);
    q.at = song >= 0 && it != g->order.end() ? int(it - g->order.begin()) : -1;
    last = q;
    return q;
}
bool songLyrics(const std::wstring& file, std::vector<lyrics::Line>& out) {
    out.clear();
    if (!g || file.empty()) return true;
    std::unique_lock<std::mutex> l(g->lock, std::try_to_lock);
    if (!l) return false;
    const auto it = g->byPath.find(lower(file));
    if (it != g->byPath.end()) out = g->songs[it->second].lyrics;
    return true;
}
void repeat() {
    post([] {
        // the song heard may still be the one before the decoder's: repeat what you hear
        if (g->repeatLeft >= 0) { g->repeatLeft = -1; say("repeat off"); return; }
        const int si = g->currentSegment();
        if (si >= 0 && g->segs[si].song != g->decSong) {
            auto it = std::find(g->order.begin(), g->order.end(), g->segs[si].song);
            if (it != g->order.end()) g->jump(int(it - g->order.begin()), g->heardPos(g->segs[si]));
        }
        g->repeatLeft = g->cfg.repeatCount <= 0 ? 0 : g->cfg.repeatCount;
        say("repeat on (%s)", g->repeatLeft ? std::to_string(g->repeatLeft).c_str() : "until stopped");
    });
}
void setShuffle(bool on) { post([on] { if (on != g->shuffle) { g->shuffle = on; g->clearNext(); g->buildOrder(g->decSong); } }); }
void setMood(Mood mood, bool crossfadeNow) { post([mood, crossfadeNow] { g->applyMood(mood, crossfadeNow); }); }
void heard(bool on) { if (g) g->heardFlag = on; }

bool removeCurrent(const std::wstring& expected) {
    if (!g) return false;
    std::lock_guard<std::mutex> l(g->lock);
    const int si = g->currentSegment();
    if (si < 0) return false;
    const int song = g->segs[si].song;
    if (g->guest(song)) return false;
    const std::wstring from = g->songs[song].path;
    if (from.empty() || (!expected.empty() && _wcsicmp(from.c_str(), expected.c_str()) != 0)) return false;
    std::wstring rel = from.size() > g->music.size() && !_wcsnicmp(from.c_str(), g->music.c_str(), g->music.size())
        ? from.substr(g->music.size() + 1) : from.substr(from.find_last_of(L"\\/") + 1);
    std::wstring to = g->removedDir() + L"\\" + rel;
    SHCreateDirectoryExW(nullptr, to.substr(0, to.find_last_of(L"\\")).c_str(), nullptr);
    if (GetFileAttributesW(to.c_str()) != INVALID_FILE_ATTRIBUTES) {   // never overwrite: number it
        const auto dot = to.find_last_of(L'.');
        for (int i = 2; i < 1000; ++i) {
            std::wstring alt = to.substr(0, dot) + L" (" + std::to_wstring(i) + L")" + to.substr(dot);
            if (GetFileAttributesW(alt.c_str()) == INVALID_FILE_ATTRIBUTES) { to = alt; break; }
        }
    }
    g->clearNext();
    g->dec.reset();   // let go of the file first
    g->repeatLeft = -1;
    // To another drive it is a copy, which can take seconds: renamed first, so the list has let go of it, then moved in the background.
    bool moved = MoveFileExW(from.c_str(), to.c_str(), 0) != FALSE;
    if (!moved && GetLastError() == ERROR_NOT_SAME_DEVICE) {
        const std::wstring aside = from + L".removing";
        moved = MoveFileExW(from.c_str(), aside.c_str(), 0) != FALSE;
        if (moved) g->movers.emplace_back([from, aside, to, ended = &g->ended] {
            const auto step = [](LARGE_INTEGER, LARGE_INTEGER, LARGE_INTEGER, LARGE_INTEGER, DWORD, DWORD, HANDLE, HANDLE, void* e) -> DWORD {
                return *static_cast<std::atomic<bool>*>(e) ? PROGRESS_CANCEL : PROGRESS_CONTINUE;   // the game is closing: don't hold it up
            };
            if (!MoveFileWithProgressW(aside.c_str(), to.c_str(), step, ended, MOVEFILE_COPY_ALLOWED))
                MoveFileExW(aside.c_str(), from.c_str(), 0);   // back where it was
        });
    }
    if (!moved) {
        say("couldn't move %s (error %lu)", utf8(from).c_str(), GetLastError());
        g->jump(g->at, g->heardPos(g->segs[si]));
        return false;
    }
    say("removed %s -> removed-music", utf8(rel).c_str());
    g->byPath.erase(lower(from));
    g->songs[song].path.clear();
    g->listed.reset();
    auto it = std::find(g->order.begin(), g->order.end(), song);
    int place = g->at;
    if (it != g->order.end()) { place = int(it - g->order.begin()); g->order.erase(it); }
    if (g->order.empty()) { g->jump(-1, 0, false); g->at = -1; return true; }
    g->jump(std::min(place, int(g->order.size()) - 1), 0);
    return true;
}

size_t readFrames(short* out, size_t frames, bool nonblocking) {
    std::unique_lock<std::mutex> reader(readerLock, std::defer_lock);
    if (nonblocking) { if (!reader.try_lock()) return 0; }
    else reader.lock();
    auto* player = audioPlayer;
    if (!player) return 0;
    player->lastRead = GetTickCount64();
    if (!player->playing.load(std::memory_order_relaxed)) return 0;
    size_t n = 0, remaining = 0;
    {
        std::unique_lock<std::mutex> guard(player->ringLock, std::defer_lock);
        if (nonblocking) { if (!guard.try_lock()) return 0; }
        else guard.lock();
        const auto w = player->written.load(std::memory_order_acquire);
        const auto c = player->consumed.load(std::memory_order_relaxed);
        const size_t have = size_t(w - c);
        n = std::min(frames, have);
        for (size_t i = 0; i < n; ++i) {
            const size_t slot = size_t((c + i) % kRingFrames) * 2;
            out[2 * i] = player->ring[slot];
            out[2 * i + 1] = player->ring[slot + 1];
        }
        player->consumed.store(c + n, std::memory_order_release);
        remaining = have - n;
    }
    if (remaining < kRingFrames / 2) player->wake.notify_all();
    return n;
}

void preferGameOutput(bool active) { exclusiveUntil = active ? GetTickCount64() + 900 : 0; }

size_t read(short* out, size_t frames) {
    if (GetTickCount64() < exclusiveUntil.load(std::memory_order_relaxed)) return 0;
    return readFrames(out, frames, false);
}
size_t tryRead(short* out, size_t frames) { return readFrames(out, frames, true); }

Status status() {
    static Status last;
    static unsigned run = 0;
    Status s;
    if (!g) return s;
    if (run != g_run) { run = g_run; last = {}; }
    std::unique_lock<std::mutex> l(g->lock, std::try_to_lock);
    if (!l) return last;
    s.ready = g->ready;
    s.songs = g->alive();
    s.playing = g->playing && !g->order.empty();
    s.repeating = g->repeatLeft >= 0;
    s.shuffle = g->shuffle;
    s.activeMood = g->activeMood;
    s.hasMoodFolders = g->anyMoodFolders();
    s.count = int(g->order.size());
    const int si = g->currentSegment();
    const int song = si >= 0 ? g->segs[si].song : g->decSong;
    if (song >= 0) {
        const auto& sg = g->songs[song];
        s.title = sg.title; s.artist = sg.artist; s.album = sg.album;
        s.file = sg.path; s.art = sg.path.empty() ? L"" : sg.cover;
        s.length = sg.seconds;
        s.position = si >= 0 ? g->heardPos(g->segs[si]) : g->decPos;
        s.hasLyrics = !sg.lyrics.empty();
        const auto lyric = std::upper_bound(sg.lyrics.begin(), sg.lyrics.end(), s.position,
            [](double time, const lyrics::Line& line) { return time < line.time; });
        if (lyric != sg.lyrics.begin()) s.lyric = std::prev(lyric)->text;
        auto it = std::find(g->order.begin(), g->order.end(), song);
        s.index = it != g->order.end() ? int(it - g->order.begin()) : -1;
    }
    s.stamp = GetTickCount64();
    last = s;
    return s;
}

std::wstring musicFolder() { return g ? g->music : L""; }

}  // namespace player
