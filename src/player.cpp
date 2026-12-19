// ViceWave's own music player. See player.h.
#define NOMINMAX
#define _CRT_SECURE_NO_WARNINGS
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
#include <string>
#include <thread>
#include <vector>
#include "player.h"
#include "loudness.h"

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

constexpr int kRate = 44100;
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
// Everything leaves a decoder as 44.1 kHz stereo shorts; a source at another rate goes through this resampler.
class Resampler {
    double step = 1, phase = 0;
    short prev[2] = {0, 0};
    bool primed = false;
public:
    void setRate(int from) { step = double(from) / kRate; phase = 0; primed = false; }
    bool needed() const { return std::abs(step - 1) > 1e-9; }
    // in: stereo frames at the source rate; appends converted frames to out
    void run(const short* in, size_t frames, std::vector<short>& out) {
        if (!needed()) { out.insert(out.end(), in, in + frames * 2); return; }
        for (size_t i = 0; i < frames; ++i) {
            const short cur[2] = {in[2 * i], in[2 * i + 1]};
            if (!primed) { prev[0] = cur[0]; prev[1] = cur[1]; primed = true; continue; }
            while (phase < 1) {   // linear between the previous and this frame
                for (int c = 0; c < 2; ++c) out.push_back(short(prev[c] + (cur[c] - prev[c]) * phase));
                phase += step;
            }
            phase -= 1;
            prev[0] = cur[0]; prev[1] = cur[1];
        }
    }
};

class Decoder {
public:
    virtual ~Decoder() = default;
    virtual size_t read(short* out, size_t frames) = 0;   // 44.1 kHz stereo; 0 at the end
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
        if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader))) return false;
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
        int err = 0;
        v = stb_vorbis_open_memory(data.data(), int(data.size()), &err, nullptr);
        if (!v) return false;
        const auto info = stb_vorbis_get_info(v);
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

// ---- the library -----------------------------------------------------------------------------------------------------------
struct Song {
    std::wstring path;
    std::string title, artist, album;
    double seconds = 0;
    unsigned long long size = 0, modified = 0;
};

// "Artist - Title.mp3" when the file has no tags
void nameFromFile(Song& s) {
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

void walk(const std::wstring& dir, std::vector<std::wstring>& files, std::vector<std::wstring>& linked, std::set<std::wstring>& seen, int depth) {
    if (depth > 12 || !seen.insert(lower(dir)).second) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        const std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        const std::wstring full = dir + L"\\" + name;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) walk(full, files, linked, seen, depth + 1);
        else if (extOf(name) == L".lnk") {
            const auto target = resolveShortcut(full);
            if (!target.empty()) { linked.push_back(target); walk(target, files, linked, seen, depth + 1); }
        } else if (playable(extOf(name))) files.push_back(full);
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

// ---- the player ------------------------------------------------------------------------------------------------------------
struct Segment { unsigned long long start; int song; double offset; float gain; };   // where in the ring a song begins

class Player {
public:
    std::wstring music, data;
    Settings cfg;
    std::mutex lock;                  // everything below
    std::condition_variable wake;
    std::thread worker, measurer;
    bool quit = false;

    std::vector<Song> songs;
    std::map<std::wstring, int> byPath;   // lower-case path -> songs index
    std::vector<int> order;               // play order (song indices)
    int at = -1;                          // place in order of the song being decoded
    std::vector<int> played;              // history for previous across reshuffles
    std::mt19937 rng{std::random_device{}()};
    bool ready = false, playing = true, shuffle = true;
    int repeatLeft = -1;                  // -1 off, 0 forever, n more plays
    std::map<std::wstring, Loudness> loud;   // lower-case path -> measurement
    std::deque<std::wstring> toMeasure;

    // decoding
    std::unique_ptr<Decoder> dec;
    int decSong = -1;
    double decPos = 0;                    // seconds decoded into the current song
    float decGain = 1;
    std::vector<short> ring = std::vector<short>(kRingFrames * 2);
    unsigned long long written = 0, consumed = 0;   // frames
    std::deque<Segment> segs;
    std::vector<std::function<void()>> commands;

    // radio clock
    std::atomic<unsigned long long> lastRead{0};
    std::atomic<bool> heardFlag{true};
    double away = 0;                      // seconds the music "played on" unheard
    unsigned long long awayFrom = 0;

    unsigned long long lastSave = 0;
    std::wstring removedDir() const { return data + L"\\removed-music"; }

    // ---- queue ----
    void buildOrder(int keepSong) {
        order.clear();
        for (int i = 0; i < int(songs.size()); ++i) order.push_back(i);
        if (shuffle) std::shuffle(order.begin(), order.end(), rng);
        else std::sort(order.begin(), order.end(), [&](int a, int b) { return lower(songs[a].path) < lower(songs[b].path); });
        at = -1;
        if (keepSong >= 0) {
            auto it = std::find(order.begin(), order.end(), keepSong);
            if (it != order.end()) {
                if (shuffle) std::iter_swap(it, order.begin());   // the song playing stays first, the rest is new
                at = shuffle ? 0 : int(it - order.begin());
            }
        }
    }
    void addToOrder(int song) {                 // a new file: joins the part still to come, the rest keeps its order
        if (!shuffle) {
            order.push_back(song);
            const int cur = at >= 0 && at < int(order.size()) ? order[at] : -1;
            std::sort(order.begin(), order.end(), [&](int a, int b) { return lower(songs[a].path) < lower(songs[b].path); });
            at = cur >= 0 ? int(std::find(order.begin(), order.end(), cur) - order.begin()) : -1;
            return;
        }
        const int from = std::max(0, at + 1);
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
    void scan() {
        std::vector<std::wstring> files, linked;
        std::set<std::wstring> seen;
        walk(music, files, linked, seen, 0);
        std::set<std::wstring> present;
        for (auto& f : files) present.insert(lower(f));
        std::set<std::wstring> known;
        { std::lock_guard<std::mutex> g(lock); for (auto& kv : byPath) known.insert(kv.first); }
        std::vector<Song> fresh;
        for (auto& f : files) {
            if (known.count(lower(f))) continue;
            Song s;
            s.path = f;
            WIN32_FILE_ATTRIBUTE_DATA a{};
            if (GetFileAttributesExW(f.c_str(), GetFileExInfoStandard, &a)) {
                s.size = (unsigned long long(a.nFileSizeHigh) << 32) | a.nFileSizeLow;
                s.modified = (unsigned long long(a.ftLastWriteTime.dwHighDateTime) << 32) | a.ftLastWriteTime.dwLowDateTime;
            }
            readTags(s);   // outside the lock: tags can be slow on big folders
            fresh.push_back(std::move(s));
        }
        std::lock_guard<std::mutex> g(lock);
        // gone: drop from the queue (the song decoding finishes)
        bool removed = false;
        for (int i = 0; i < int(songs.size()); ++i) {
            if (songs[i].path.empty() || present.count(lower(songs[i].path))) continue;
            byPath.erase(lower(songs[i].path));
            songs[i].path.clear();
            auto it = std::find(order.begin(), order.end(), i);
            if (it != order.end()) {
                const int idx = int(it - order.begin());
                if (idx != at) { order.erase(it); if (idx < at) --at; }
            }
            removed = true;
        }
        const bool first = !ready;
        for (auto& s : fresh) {
            const int id = int(songs.size());
            byPath[lower(s.path)] = id;
            if (!loud.count(lower(s.path))) toMeasure.push_back(s.path);
            songs.push_back(std::move(s));
            if (!first) addToOrder(id);
        }
        if (first) {
            buildOrder(-1);
            ready = true;
            say("%d songs in %s%s", int(songs.size()), utf8(music).c_str(), linked.empty() ? "" : " (with linked folders)");
        } else if (!fresh.empty() || removed) {
            say("library: %d new, now %d songs", int(fresh.size()), alive());
        }
        if (!toMeasure.empty()) wake.notify_all();
    }
    int alive() const { int n = 0; for (auto& s : songs) n += !s.path.empty(); return n; }

    // ---- loudness cache ----
    std::wstring loudFile() const { return data + L"\\loudness.txt"; }
    void loadLoudness() {
        FILE* f = _wfopen(loudFile().c_str(), L"rt, ccs=UTF-8");
        if (!f) return;
        wchar_t line[2048];
        while (fgetws(line, 2048, f)) {
            double lufs = 0, peak = 0;
            wchar_t path[1800]{};
            if (swscanf(line, L"%lf\t%lf\t%1799[^\n]", &lufs, &peak, path) == 3) loud[lower(path)] = {float(lufs), float(peak)};
        }
        fclose(f);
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
    bool openSong(int place, double offset) {   // at = place; flushes nothing (callers decide)
        for (int tries = 0; tries < int(order.size()) && place >= 0; ++tries) {
            const int song = order[place];
            if (!songs[song].path.empty()) {
                auto d = openDecoder(songs[song].path);
                if (d) {
                    if (d->length() > 0) songs[song].seconds = d->length();
                    if (offset > 0) d->seek(offset);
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
                    segs.push_back({written, song, offset, decGain});
                    while (segs.size() > 8) segs.pop_front();
                    return true;
                }
                say("can't play %s", utf8(songs[song].path).c_str());
            }
            at = place;
            place = step(1);
        }
        dec.reset(); decSong = -1;
        return false;
    }
    void flush() { written = consumed; segs.clear(); }
    void jump(int place, double offset) { flush(); dec.reset(); if (place >= 0) openSong(place, offset); }
    int currentSegment() const {   // the song being heard: the last segment that has started
        int s = -1;
        for (size_t i = 0; i < segs.size(); ++i) if (segs[i].start <= consumed) s = int(i);
        return s;
    }
    double heardPos(const Segment& g) const { return g.offset + double(consumed - g.start) / kRate; }
    void fill() {   // decode into the ring while there's room
        if (!playing || order.empty()) return;
        if (!dec && !openSong(at >= 0 ? at : step(1), 0)) return;
        short buf[4096 * 2];
        while (written - consumed + 4096 <= kRingFrames) {
            size_t n = dec->read(buf, 4096);
            if (n == 0) {   // end of song: repeat, or the next one straight after (no gap)
                const int done = decSong;
                if (repeatLeft >= 0) {
                    if (repeatLeft == 1) repeatLeft = -1; else if (repeatLeft > 1) --repeatLeft;
                    dec.reset();
                    const int place = at;
                    if (!openSong(place, 0)) return;
                } else {
                    played.push_back(done);
                    dec.reset();
                    if (!openSong(step(1), 0)) return;
                }
                continue;
            }
            const float want = gainFor(decSong);   // a measurement that lands mid-song eases in
            for (size_t i = 0; i < n * 2; ++i) {   // gain with a soft limit just under full scale
                if ((i & 1) == 0) decGain += (want - decGain) * .00003f;
                float x = buf[i] * decGain / 32768.f;
                const float ax = std::fabs(x);
                if (ax > .89f) x = std::copysign(.89f + .11f * std::tanh((ax - .89f) / .11f), x);
                buf[i] = short(std::lround(x * 32767));
            }
            for (size_t i = 0; i < n; ++i) {
                const size_t slot = size_t((written + i) % kRingFrames) * 2;
                ring[slot] = buf[2 * i]; ring[slot + 1] = buf[2 * i + 1];
            }
            written += n;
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
        if (away < 2) { away = 0; return; }
        const int si = currentSegment();
        int place = at;
        double pos = si >= 0 ? heardPos(segs[si]) : decPos;
        if (si >= 0) { place = int(std::find(order.begin(), order.end(), segs[si].song) - order.begin()); if (place >= int(order.size())) place = at; }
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
    void saveState() {
        if (!cfg.rememberPosition) return;
        const int si = currentSegment();
        if (si < 0) return;
        WritePrivateProfileStringW(L"Player", L"Song", songs[segs[si].song].path.c_str(), stateFile().c_str());
        WritePrivateProfileStringW(L"Player", L"Position", std::to_wstring(heardPos(segs[si])).c_str(), stateFile().c_str());
    }
    void restoreState() {
        if (!cfg.rememberPosition) return;
        wchar_t song[2048]{}, pos[64]{};
        GetPrivateProfileStringW(L"Player", L"Song", L"", song, 2048, stateFile().c_str());
        GetPrivateProfileStringW(L"Player", L"Position", L"0", pos, 64, stateFile().c_str());
        auto it = byPath.find(lower(song));
        if (it == byPath.end()) return;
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
        scan();
        { std::lock_guard<std::mutex> g(lock); restoreState(); }
        HANDLE change = FindFirstChangeNotificationW(music.c_str(), TRUE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE);
        unsigned long long rescanAt = 0, linkedScan = GetTickCount64() + 15000;
        while (true) {
            {
                std::unique_lock<std::mutex> g(lock);
                if (quit) break;
                auto cmds = std::move(commands);
                commands.clear();
                for (auto& c : cmds) c();
                clockTick();
                fill();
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
        { std::lock_guard<std::mutex> g(lock); saveState(); dec.reset(); }
        if (change != INVALID_HANDLE_VALUE) FindCloseChangeNotification(change);
        MFShutdown();
        CoUninitialize();
    }

    // background loudness measurement: one song at a time, low priority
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
            saveLoudness(path, l);
        }
        MFShutdown();
        CoUninitialize();
    }
};

Player* g = nullptr;
template <class F> void post(F f) {
    if (!g) return;
    std::lock_guard<std::mutex> l(g->lock);
    g->commands.push_back(f);
    g->wake.notify_all();
}

}  // namespace

void start(const std::wstring& musicFolder, const std::wstring& dataFolder, const Settings& s, LogFn log) {
    if (g) return;
    g_log = log;
    g = new Player();
    g->music = musicFolder;
    g->data = dataFolder;
    g->cfg = s;
    g->shuffle = s.shuffle;
    g->worker = std::thread([] { g->run(); });
    g->measurer = std::thread([] { g->measure(); });
}

void stop() {
    if (!g) return;
    { std::lock_guard<std::mutex> l(g->lock); g->quit = true; }
    g->wake.notify_all();
    if (g->worker.joinable()) g->worker.join();
    if (g->measurer.joinable()) g->measurer.join();
    delete g;
    g = nullptr;
}

void configure(const Settings& s) {
    post([s] {
        const bool shuffleChanged = s.shuffle != g->shuffle;
        g->cfg = s;
        if (shuffleChanged) { g->shuffle = s.shuffle; g->buildOrder(g->decSong); }
        if (!s.radioClock) g->awayFrom = 0;
    });
}

void play() { post([] { g->playing = true; }); }
void pause() { post([] { g->playing = false; }); }
void toggle() { post([] { g->playing = !g->playing; }); }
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
void setShuffle(bool on) { post([on] { if (on != g->shuffle) { g->shuffle = on; g->buildOrder(g->decSong); } }); }
void heard(bool on) { if (g) g->heardFlag = on; }

bool removeCurrent() {
    if (!g) return false;
    std::lock_guard<std::mutex> l(g->lock);
    const int si = g->currentSegment();
    if (si < 0) return false;
    const int song = g->segs[si].song;
    const std::wstring from = g->songs[song].path;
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
    g->dec.reset();   // let go of the file first
    g->repeatLeft = -1;
    if (!MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_COPY_ALLOWED)) {
        say("couldn't move %s (error %lu)", utf8(from).c_str(), GetLastError());
        g->jump(g->at, g->heardPos(g->segs[si]));
        return false;
    }
    say("removed %s -> removed-music", utf8(rel).c_str());
    g->byPath.erase(lower(from));
    g->songs[song].path.clear();
    auto it = std::find(g->order.begin(), g->order.end(), song);
    int place = g->at;
    if (it != g->order.end()) { place = int(it - g->order.begin()); g->order.erase(it); }
    if (g->order.empty()) { g->flush(); g->at = -1; return true; }
    g->jump(std::min(place, int(g->order.size()) - 1), 0);
    return true;
}

size_t read(short* out, size_t frames) {
    if (!g) return 0;
    std::lock_guard<std::mutex> l(g->lock);
    g->lastRead = GetTickCount64();
    if (!g->playing) return 0;
    const size_t have = size_t(g->written - g->consumed);
    const size_t n = std::min(frames, have);
    for (size_t i = 0; i < n; ++i) {
        const size_t slot = size_t((g->consumed + i) % kRingFrames) * 2;
        out[2 * i] = g->ring[slot]; out[2 * i + 1] = g->ring[slot + 1];
    }
    g->consumed += n;
    if (have - n < kRingFrames / 2) g->wake.notify_all();
    return n;
}

Status status() {
    Status s;
    if (!g) return s;
    std::lock_guard<std::mutex> l(g->lock);
    s.ready = g->ready;
    s.songs = g->alive();
    s.playing = g->playing && !g->order.empty();
    s.repeating = g->repeatLeft >= 0;
    s.shuffle = g->shuffle;
    s.count = int(g->order.size());
    const int si = g->currentSegment();
    const int song = si >= 0 ? g->segs[si].song : g->decSong;
    if (song >= 0) {
        const auto& sg = g->songs[song];
        s.title = sg.title; s.artist = sg.artist; s.album = sg.album;
        s.file = sg.path; s.art = sg.path.empty() ? L"" : coverBeside(sg.path);
        s.length = sg.seconds;
        s.position = si >= 0 ? g->heardPos(g->segs[si]) : g->decPos;
        auto it = std::find(g->order.begin(), g->order.end(), song);
        s.index = it != g->order.end() ? int(it - g->order.begin()) : -1;
    }
    s.stamp = GetTickCount64();
    return s;
}

std::wstring musicFolder() { return g ? g->music : L""; }

}  // namespace player
