// Worker thread that owns all WinRT calls. The game's fibers never wait on Windows: they queue a request and read the
// last state.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <wincodec.h>
#include <shobjidl.h>
#include <shlobj.h>

#include <math.h>

#include "media.h"
#include "../audio/quiet_capture.h"

using namespace winrt::Windows::Media::Control;
using PS = GlobalSystemMediaTransportControlsSessionPlaybackStatus;

namespace media {
namespace {

std::thread*      g_thread = nullptr;
std::atomic<bool> g_stop{false};
std::atomic<int>  g_cmd{0};      // bit mask: 1 play, 2 pause, 4 next, 8 prev
std::atomic<uint32_t> g_pauseDoneSeq{0};
std::atomic<int>  g_source{ANY};
std::mutex        g_lock;
std::mutex        g_shellCoverLock;
State             g_state;
std::wstring      g_localTrack;
std::string       g_localSidecar, g_localArt, g_localBg;
bool              g_localArtPending = false;
std::atomic<int>  g_seekSeconds{0};
std::atomic<int>  g_wantVol{-1};  // a volume change waiting, 0..100
std::wstring      g_lastId;      // the app that was playing most recently (worker thread only)

// Waits for Windows, but not for ever: an app that hangs would keep this thread, and the game waits for it when it stops.
template <class Op> auto finish(Op const& op, int ms) {
    using winrt::Windows::Foundation::AsyncStatus;
    const auto until = GetTickCount64() + static_cast<unsigned long long>(ms);
    while (op.Status() == AsyncStatus::Started) {
        if (g_stop.load() || GetTickCount64() > until) {
            op.Cancel();
            throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_TIMEOUT));
        }
        Sleep(3);
    }
    return op.GetResults();
}

std::wstring lower(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}

// Never control the game itself (any runner, or the Xbox executable it runs), whatever it registers as.
bool ignoreSession(const std::wstring& id) {
    return id.find(L"larp") != std::wstring::npos || id.find(L"game_scarlett") != std::wstring::npos ||
           id.find(L"victory") != std::wstring::npos || id.find(L"darner") != std::wstring::npos ||
           id.find(L"vodka") != std::wstring::npos || id.find(L"shadder") != std::wstring::npos ||
           id.find(L"kelvaroq") != std::wstring::npos || id.find(L"foxhound") != std::wstring::npos ||
           id.find(L"oceandrive") != std::wstring::npos || id.find(L"ocean_drive") != std::wstring::npos ||
           id.find(L"tequila") != std::wstring::npos || id.find(L"xel") != std::wstring::npos ||
           id.find(L"viper") != std::wstring::npos || id.find(L"vise") != std::wstring::npos ||
           id.find(L"applemusic") != std::wstring::npos;
}

int kindOf(const std::wstring& id) {
    if (id.find(L"spotifast") != std::wstring::npos) return SPOTIFAST;
    if (id.find(L"spotify") != std::wstring::npos) return SPOTIFY;
    if (id.find(L"tidal") != std::wstring::npos) return TIDAL;
    return ANY;
}

std::string friendly(const std::wstring& idIn) {
    const std::wstring id = lower(idIn);
    struct { const wchar_t* key; const char* name; } known[] = {
        {L"spotifast", "Spotifast"}, {L"spotify", "Spotify"}, {L"chrome", "Chrome"}, {L"msedge", "Edge"},
        {L"microsoftedge", "Edge"}, {L"firefox", "Firefox"}, {L"brave", "Brave"}, {L"opera", "Opera"},
        {L"vlc", "VLC"}, {L"stremio", "Stremio"}, {L"zunemusic", "Media Player"}, {L"zunevideo", "Movies & TV"},
        {L"mpc-hc", "MPC-HC"}, {L"foobar", "foobar2000"}, {L"youtube", "YouTube"},
        {L"tidal", "TIDAL"}, {L"deezer", "Deezer"}, {L"musicbee", "MusicBee"}, {L"aimp", "AIMP"},
    };
    for (auto& k : known)
        if (id.find(k.key) != std::wstring::npos) return k.name;
    std::wstring s = idIn;
    const size_t cut = s.find_last_of(L"\\!");
    if (cut != std::wstring::npos) s = s.substr(cut + 1);
    if (s.size() > 4 && lower(s.substr(s.size() - 4)) == L".exe") s.resize(s.size() - 4);
    std::string out;
    for (wchar_t c : s) out += (c < 128) ? char(c) : '?';
    if (out.size() > 40) out.resize(40);
    return out.empty() ? "media app" : out;
}

// ---- per-app volume (Windows' volume mixer) ----------------------------------------------------------------------------
// The media session names an app ("spotifast.exe", "Chrome", "SpotifyAB.SpotifyMusic_...!Spotify"); the mixer lists
// audio sessions by process. They are matched by the process's file name. The game's processes are never touched.
std::wstring exeKey(const std::wstring& idLower) {
    std::wstring s = idLower;
    const size_t cut = s.find_last_of(L"\\!");
    if (cut != std::wstring::npos) s = s.substr(cut + 1);
    if (s.size() > 4 && s.substr(s.size() - 4) == L".exe") s.resize(s.size() - 4);
    if (idLower.find(L"tidal") != std::wstring::npos) return L"tidal";
    if (s.find(L"spotifast") != std::wstring::npos) return L"spotifast";
    if (s.find(L"spotify") != std::wstring::npos || idLower.find(L"spotify") != std::wstring::npos) return L"spotify";
    return s;
}

std::wstring processName(DWORD pid) {
    std::wstring out;
    if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t buf[MAX_PATH];
        DWORD n = MAX_PATH;
        if (QueryFullProcessImageNameW(h, 0, buf, &n)) {
            out.assign(buf, n);
            const size_t cut = out.find_last_of(L"\\");
            if (cut != std::wstring::npos) out = out.substr(cut + 1);
            out = lower(out);
            if (out.size() > 4 && out.substr(out.size() - 4) == L".exe") out.resize(out.size() - 4);
        }
        CloseHandle(h);
    }
    return out;
}

// Reads (set < 0) or sets the volume of every mixer session of the app. Returns the volume found, or -1.
int appVolume(const std::wstring& key, int set) {
    if (key.empty() || ignoreSession(key)) return -1;
    int found = -1;
    winrt::com_ptr<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), en.put_void()))) return -1;
    // Every active output: an app ViceWave captures plays on a separate one, not on the default speakers.
    winrt::com_ptr<IMMDeviceCollection> devices;
    if (FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, devices.put()))) return -1;
    UINT deviceCount = 0;
    devices->GetCount(&deviceCount);
    for (UINT d = 0; d < deviceCount; ++d) {
    winrt::com_ptr<IMMDevice> dev;
    if (FAILED(devices->Item(d, dev.put()))) continue;
    winrt::com_ptr<IAudioSessionManager2> mgr;
    if (FAILED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, mgr.put_void()))) continue;
    winrt::com_ptr<IAudioSessionEnumerator> list;
    if (FAILED(mgr->GetSessionEnumerator(list.put()))) continue;
    int n = 0;
    list->GetCount(&n);
    for (int i = 0; i < n; ++i) {
        winrt::com_ptr<IAudioSessionControl> c;
        if (FAILED(list->GetSession(i, c.put()))) continue;
        auto c2 = c.try_as<IAudioSessionControl2>();
        if (!c2) continue;
        DWORD pid = 0;
        if (FAILED(c2->GetProcessId(&pid)) || pid == 0 || pid == GetCurrentProcessId()) continue;
        const std::wstring name = processName(pid);
        if (name.empty() || ignoreSession(name) || name.rfind(key, 0) != 0) continue;
        // Turned down by Quiet Capture: the volume you know it by, not the -80 dB in the mixer.
        if (const float yours = quiet::volume(name + L".exe", set >= 0 ? float(set) / 100.f : -1.f); yours >= 0.f) {
            if (found < 0) found = int(yours * 100.f + 0.5f);
            continue;
        }
        auto vol = c.try_as<ISimpleAudioVolume>();
        if (!vol) continue;
        if (set >= 0) vol->SetMasterVolume(float(set) / 100.f, nullptr);
        float v = 0;
        if (SUCCEEDED(vol->GetMasterVolume(&v)) && found < 0) found = int(v * 100.f + 0.5f);
    }
    }
    return found;
}

bool isPlaying(GlobalSystemMediaTransportControlsSession const& s) {
    try { return s.GetPlaybackInfo().PlaybackStatus() == PS::Playing; } catch (...) { return false; }
}

std::mutex g_filterLock;
std::wstring g_appFilterKey;   // empty = follow g_source; else exeKey of specific app (e.g. L"spotify", L"chrome")

// Which session to control. A chosen app (Spotify / Spotifast / specific exe) is used only if it is there. With "any app":
// the one playing now, else the one that played last, else Windows' own current session, else the first one.
GlobalSystemMediaTransportControlsSession pick(GlobalSystemMediaTransportControlsSessionManager const& mgr) {
    const int want = g_source.load();
    std::wstring filter;
    {
        std::lock_guard<std::mutex> g(g_filterLock);
        filter = g_appFilterKey;
    }
    GlobalSystemMediaTransportControlsSession playing{nullptr}, last{nullptr}, first{nullptr};
    for (auto const& s : mgr.GetSessions()) {
        const std::wstring id = lower(std::wstring(s.SourceAppUserModelId()));
        if (ignoreSession(id)) continue;
        if (!filter.empty()) {
            const std::wstring key = exeKey(id);
            if (key != filter && id.find(filter) == std::wstring::npos) continue;
        } else if (want != ANY && kindOf(id) != want) {
            continue;
        }
        if (!first) first = s;
        if (!playing && isPlaying(s)) playing = s;
        if (!last && id == g_lastId) last = s;
    }
    if (playing) return playing;
    if (last) return last;
    if (filter.empty() && want == ANY) {
        try {
            auto cur = mgr.GetCurrentSession();
            if (cur && !ignoreSession(lower(std::wstring(cur.SourceAppUserModelId())))) return cur;
        } catch (...) {}
    }
    return first;
}

std::string toUtf8(winrt::hstring const& h) {
    const std::wstring w(h);
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string out(n > 0 ? n : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), out.data(), n, nullptr, nullptr);
    return out;
}

std::atomic<bool> g_playingNow{false};

void publish(const State& s) {
    g_playingNow.store(s.status == PLAYING, std::memory_order_relaxed);
    std::lock_guard<std::mutex> g(g_lock);
    g_state = s;
}

void publishNone(const char* why = "") {
    State s;
    snprintf(s.track, sizeof s.track, "%s", why);
    publish(s);
}

// ---- cover art ---------------------------------------------------------------------------------------------------------
// The session's thumbnail is written once per track to %TEMP%\SpotifyRadio, so ViceHook can load it as a texture.
// The same track always gets the same file; the oldest go once there are kMaxArt.
constexpr size_t kMaxArt = 160;
std::wstring g_artDir;
std::map<std::string, std::string> g_artFiles;  // track key -> file (UTF-8)
int g_artSerial = 0;
std::deque<std::string> g_artOrder;             // track keys, oldest first
void forgetCover(const std::string& file);

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string out(n > 0 ? n : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), out.data(), n, nullptr, nullptr);
    return out;
}

void prepareArtDir() {
    wchar_t tmp[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, tmp)) return;
    g_artDir = std::wstring(tmp) + L"SpotifyRadio\\";
    CreateDirectoryW(g_artDir.c_str(), nullptr);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((g_artDir + L"art-*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do { DeleteFileW((g_artDir + fd.cFileName).c_str()); } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
}

bool makeCover(const std::wstring& in, const std::wstring& out);

std::string artFor(GlobalSystemMediaTransportControlsSessionMediaProperties const& p, const std::string& key) {
    auto hit = g_artFiles.find(key);
    if (hit != g_artFiles.end()) return hit->second;
    if (g_artDir.empty()) return {};
    using namespace winrt::Windows::Storage::Streams;
    auto ref = p.Thumbnail();
    if (!ref) return {};
    auto stream = finish(ref.OpenReadAsync(), 3000);
    const uint64_t size = stream.Size();
    if (size < 16 || size > (8u << 20)) return {};
    DataReader reader(stream);
    finish(reader.LoadAsync(static_cast<uint32_t>(size)), 3000);
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    reader.ReadBytes(bytes);
    const wchar_t* ext = L".img";
    if (bytes[0] == 0x89 && bytes[1] == 'P') ext = L".png";
    else if (bytes[0] == 0xFF && bytes[1] == 0xD8) ext = L".jpg";
    else if (bytes[0] == 'B' && bytes[1] == 'M') ext = L".bmp";
    const std::wstring path = g_artDir + L"art-" + std::to_wstring(++g_artSerial) + ext;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    DWORD wrote = 0;
    const BOOL ok = WriteFile(f, bytes.data(), (DWORD)bytes.size(), &wrote, nullptr);
    CloseHandle(f);
    if (!ok || wrote != bytes.size()) return {};
    std::string out = wideToUtf8(path);
    const std::wstring rounded = g_artDir + L"art-" + std::to_wstring(++g_artSerial) + L"-cover.png";
    if (makeCover(path, rounded)) { out = wideToUtf8(rounded); DeleteFileW(path.c_str()); }
    while (g_artOrder.size() >= kMaxArt) {
        const auto old = g_artFiles.find(g_artOrder.front());
        if (old != g_artFiles.end()) { forgetCover(old->second); g_artFiles.erase(old); }
        g_artOrder.pop_front();
    }
    g_artOrder.push_back(key);
    g_artFiles[key] = out;
    return out;
}

// ---- the card's background: the cover, blurred ------------------------------------------------------------------------
// The middle band of the cover is scaled to the card's shape (kBgW x kBgH, the card is 380 x 112), blurred hard,
// darkened just enough for white text, and given the card's rounded corners in its alpha. Written as a PNG beside the
// cover. Made once per cover.
constexpr int kBgW = 190, kBgH = 56;
std::map<std::string, std::string> g_bgFiles;  // cover file -> background file (UTF-8)

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring out(n > 0 ? n : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), out.data(), n);
    return out;
}

// Box blur, radius r, one pass along rows then one along columns, on float RGB.
void boxBlur(std::vector<float>& img, int w, int h, int r) {
    std::vector<float> tmp(img.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 3; ++c) {
                float sum = 0; int n = 0;
                for (int k = -r; k <= r; ++k) { const int xx = x + k < 0 ? 0 : (x + k >= w ? w - 1 : x + k); sum += img[(y * w + xx) * 3 + c]; ++n; }
                tmp[(y * w + x) * 3 + c] = sum / n;
            }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 3; ++c) {
                float sum = 0; int n = 0;
                for (int k = -r; k <= r; ++k) { const int yy = y + k < 0 ? 0 : (y + k >= h ? h - 1 : y + k); sum += tmp[(yy * w + x) * 3 + c]; ++n; }
                img[(y * w + x) * 3 + c] = sum / n;
            }
}

bool makeBackground(const std::wstring& in, const std::wstring& out) {
    winrt::com_ptr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.put_void()))) return false;
    winrt::com_ptr<IWICBitmapDecoder> dec;
    if (FAILED(wic->CreateDecoderFromFilename(in.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, dec.put()))) return false;
    winrt::com_ptr<IWICBitmapFrameDecode> frame;
    if (FAILED(dec->GetFrame(0, frame.put()))) return false;
    // Scale the cover to the card's width; the card shows its middle band.
    constexpr int S = kBgW;
    winrt::com_ptr<IWICBitmapScaler> sc;
    if (FAILED(wic->CreateBitmapScaler(sc.put())) || FAILED(sc->Initialize(frame.get(), S, S, WICBitmapInterpolationModeFant))) return false;
    winrt::com_ptr<IWICFormatConverter> conv;
    if (FAILED(wic->CreateFormatConverter(conv.put())) ||
        FAILED(conv->Initialize(sc.get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
    std::vector<uint8_t> src(S * S * 4);
    if (FAILED(conv->CopyPixels(nullptr, S * 4, (UINT)src.size(), src.data()))) return false;

    std::vector<float> img(kBgW * kBgH * 3);
    const int top = (S - kBgH) / 2;
    for (int y = 0; y < kBgH; ++y)
        for (int x = 0; x < kBgW; ++x)
            for (int c = 0; c < 3; ++c) img[(y * kBgW + x) * 3 + c] = src[((top + y) * S + x) * 4 + c];
    for (int pass = 0; pass < 3; ++pass) boxBlur(img, kBgW, kBgH, 7);  // three box passes: close to a Gaussian

    // Darken so the average brightness sits near 62 of 255 (at most to 55%), then lift the colour a little.
    double lum = 0;
    for (size_t i = 0; i < img.size(); i += 3) lum += 0.114 * img[i] + 0.587 * img[i + 1] + 0.299 * img[i + 2];
    lum /= (img.size() / 3);
    float k = lum > 1 ? static_cast<float>(62.0 / lum) : 1.0f;
    if (k > 0.55f) k = 0.55f;

    std::vector<uint8_t> px(kBgW * kBgH * 4);
    const float r = 4.0f;  // the card's 8 px corner radius at this size
    for (int y = 0; y < kBgH; ++y)
        for (int x = 0; x < kBgW; ++x) {
            const float* p = &img[(y * kBgW + x) * 3];
            const float g = 0.114f * p[0] + 0.587f * p[1] + 0.299f * p[2];
            for (int c = 0; c < 3; ++c) {
                float v = (g + (p[c] - g) * 1.25f) * k;
                px[(y * kBgW + x) * 4 + c] = static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
            }
            // Rounded corners, with a one-pixel soft edge.
            const float cx = x + 0.5f < r ? r : (x + 0.5f > kBgW - r ? kBgW - r : x + 0.5f);
            const float cy = y + 0.5f < r ? r : (y + 0.5f > kBgH - r ? kBgH - r : y + 0.5f);
            const float d = sqrtf((x + 0.5f - cx) * (x + 0.5f - cx) + (y + 0.5f - cy) * (y + 0.5f - cy));
            float a = r + 0.5f - d;
            a = a < 0 ? 0 : (a > 1 ? 1 : a);
            px[(y * kBgW + x) * 4 + 3] = static_cast<uint8_t>(a * 255.0f + 0.5f);
        }

    winrt::com_ptr<IWICStream> stream;
    if (FAILED(wic->CreateStream(stream.put())) || FAILED(stream->InitializeFromFilename(out.c_str(), GENERIC_WRITE))) return false;
    winrt::com_ptr<IWICBitmapEncoder> enc;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, enc.put())) || FAILED(enc->Initialize(stream.get(), WICBitmapEncoderNoCache))) return false;
    winrt::com_ptr<IWICBitmapFrameEncode> fe;
    if (FAILED(enc->CreateNewFrame(fe.put(), nullptr)) || FAILED(fe->Initialize(nullptr))) return false;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(fe->SetSize(kBgW, kBgH)) || FAILED(fe->SetPixelFormat(&fmt)) || fmt != GUID_WICPixelFormat32bppBGRA) return false;
    if (FAILED(fe->WritePixels(kBgH, kBgW * 4, (UINT)px.size(), px.data()))) return false;
    return SUCCEEDED(fe->Commit()) && SUCCEEDED(enc->Commit());
}


// ---- smooth images for the card: buttons and the rounded cover -------------------------------------------------------
bool savePng(const std::wstring& out, int w, int h, const std::vector<uint8_t>& px) {
    winrt::com_ptr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.put_void()))) return false;
    winrt::com_ptr<IWICStream> stream;
    if (FAILED(wic->CreateStream(stream.put())) || FAILED(stream->InitializeFromFilename(out.c_str(), GENERIC_WRITE))) return false;
    winrt::com_ptr<IWICBitmapEncoder> enc;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, enc.put())) || FAILED(enc->Initialize(stream.get(), WICBitmapEncoderNoCache))) return false;
    winrt::com_ptr<IWICBitmapFrameEncode> fe;
    if (FAILED(enc->CreateNewFrame(fe.put(), nullptr)) || FAILED(fe->Initialize(nullptr))) return false;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(fe->SetSize(w, h)) || FAILED(fe->SetPixelFormat(&fmt)) || fmt != GUID_WICPixelFormat32bppBGRA) return false;
    if (FAILED(fe->WritePixels(h, w * 4, (UINT)px.size(), const_cast<uint8_t*>(px.data())))) return false;
    return SUCCEEDED(fe->Commit()) && SUCCEEDED(enc->Commit());
}

// Draws a shape into a w x h image with 4 x 4 samples a pixel. paint(u, v) gets the point in the shape's own units
// (size units across) and returns 0 (nothing), 1 (white) or 2 (black).
template <class Paint>
std::vector<uint8_t> renderShape(int w, int h, float size, Paint paint) {
    std::vector<uint8_t> px(w * h * 4);
    const float k = size / w;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float a = 0, white = 0;
            for (int sy = 0; sy < 4; ++sy)
                for (int sx = 0; sx < 4; ++sx) {
                    const int c = paint((x + (sx + 0.5f) / 4) * k, (y + (sy + 0.5f) / 4) * k);
                    if (c) { a += 1; if (c == 1) white += 1; }
                }
            const float v = a > 0 ? 255.0f * white / a : 0;
            uint8_t* o = &px[(y * w + x) * 4];
            o[0] = o[1] = o[2] = static_cast<uint8_t>(v + 0.5f);
            o[3] = static_cast<uint8_t>(255.0f * a / 16 + 0.5f);
        }
    return px;
}

// The play / pause button: a white circle 32 units across with a black glyph. Skip icons: 14 units, white.
int buttonPaint(float u, float v, bool pause) {
    const float dx = u - 16, dy = v - 16;
    if (dx * dx + dy * dy > 16 * 16) return 0;
    if (pause) {
        if (v >= 10 && v <= 22 && ((u >= 11 && u <= 14.5f) || (u >= 17.5f && u <= 21))) return 2;
    } else {
        const float x0 = 12.5f, w = 10, half = 6.5f, ady = fabsf(v - 16);
        if (u >= x0 && ady <= half && u <= x0 + w * (1 - ady / half)) return 2;
    }
    return 1;
}
int nextPaint(float u, float v) {
    const float ady = fabsf(v - 7);
    if (u >= 1 && ady <= 6 && u <= 1 + 9 * (1 - ady / 6)) return 1;
    if (u >= 10.5f && u <= 13 && v >= 1 && v <= 13) return 1;
    return 0;
}

std::string g_icons[5];
std::atomic<bool> g_iconsReady{false};

void makeBrandIcon() {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&makeBrandIcon), &module))
        return;
    const HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(101), MAKEINTRESOURCEW(10));
    if (!resource) return;
    const DWORD size = SizeofResource(module, resource);
    const auto* data = LockResource(LoadResource(module, resource));
    if (!data || !size) return;
    const auto path = g_artDir + L"vicewave-" + std::to_wstring(GetCurrentProcessId()) + L".png";
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
        FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    const bool saved = WriteFile(file, data, size, &written, nullptr) && written == size;
    CloseHandle(file);
    if (saved) g_icons[ICON_BRAND] = wideToUtf8(path);
}

void makeIcons() {
    if (g_artDir.empty()) return;
    const wchar_t* names[4] = {L"icon-play.png", L"icon-pause.png", L"icon-prev.png", L"icon-next.png"};
    for (int i = 0; i < 4; ++i) {
        std::vector<uint8_t> px;
        int w = 128;
        if (i == 0) px = renderShape(w, w, 32, [](float u, float v) { return buttonPaint(u, v, false); });
        else if (i == 1) px = renderShape(w, w, 32, [](float u, float v) { return buttonPaint(u, v, true); });
        else { w = 56; px = renderShape(w, w, 14, [i](float u, float v) { return nextPaint(i == 2 ? 14 - u : u, v); }); }
        const std::wstring path = g_artDir + names[i];
        if (savePng(path, w, w, px)) g_icons[i] = wideToUtf8(path);
    }
    makeBrandIcon();
    g_iconsReady.store(true, std::memory_order_release);
}

// The cover, scaled to 176 px (88 at 1080p, twice over) with 8 px rounded corners.
bool makeCover(const std::wstring& in, const std::wstring& out) {
    winrt::com_ptr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.put_void()))) return false;
    winrt::com_ptr<IWICBitmapDecoder> dec;
    if (FAILED(wic->CreateDecoderFromFilename(in.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, dec.put()))) return false;
    winrt::com_ptr<IWICBitmapFrameDecode> frame;
    if (FAILED(dec->GetFrame(0, frame.put()))) return false;
    UINT fw = 0, fh = 0;
    frame->GetSize(&fw, &fh);
    if (!fw || !fh) return false;
    // Fill the square: scale the short side to 176, then take the middle.
    constexpr int S = 176;
    const UINT sw = fw <= fh ? S : (UINT)((double)fw * S / fh + 0.5), sh = fw <= fh ? (UINT)((double)fh * S / fw + 0.5) : S;
    winrt::com_ptr<IWICBitmapScaler> sc;
    if (FAILED(wic->CreateBitmapScaler(sc.put())) || FAILED(sc->Initialize(frame.get(), sw, sh, WICBitmapInterpolationModeFant))) return false;
    winrt::com_ptr<IWICFormatConverter> conv;
    if (FAILED(wic->CreateFormatConverter(conv.put())) ||
        FAILED(conv->Initialize(sc.get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
    std::vector<uint8_t> px(S * S * 4);
    WICRect rc{(INT)(sw - S) / 2, (INT)(sh - S) / 2, S, S};
    if (FAILED(conv->CopyPixels(&rc, S * 4, (UINT)px.size(), px.data()))) return false;
    const float r = 8.0f;
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x) {
            const float cx = x + 0.5f < r ? r : (x + 0.5f > S - r ? S - r : x + 0.5f);
            const float cy = y + 0.5f < r ? r : (y + 0.5f > S - r ? S - r : y + 0.5f);
            const float d = sqrtf((x + 0.5f - cx) * (x + 0.5f - cx) + (y + 0.5f - cy) * (y + 0.5f - cy));
            float a = r + 0.5f - d;
            a = a < 0 ? 0 : (a > 1 ? 1 : a);
            px[(y * S + x) * 4 + 3] = static_cast<uint8_t>(a * 255.0f + 0.5f);
        }
    return savePng(out, S, S, px);
}

std::string backgroundFor(const std::string& cover) {
    if (cover.empty()) return {};
    auto hit = g_bgFiles.find(cover);
    if (hit != g_bgFiles.end()) return hit->second;
    const std::wstring outW = g_artDir + L"art-" + std::to_wstring(++g_artSerial) + L"-bg.png";
    std::string out;
    if (makeBackground(utf8ToWide(cover), outW)) out = wideToUtf8(outW);
    g_bgFiles[cover] = out;  // a cover that can't be read is not tried again
    return out;
}

// A cover ViceWave made, and its background.
void forgetCover(const std::string& file) {
    if (file.empty()) return;
    const auto bg = g_bgFiles.find(file);
    if (bg != g_bgFiles.end()) {
        if (!bg->second.empty()) DeleteFileW(utf8ToWide(bg->second).c_str());
        g_bgFiles.erase(bg);
    }
    DeleteFileW(utf8ToWide(file).c_str());
}

std::string shellCover(const std::wstring& path, bool keepForLibrary = false) {
    const std::lock_guard<std::mutex> guard(g_shellCoverLock);
    if (path.empty() || g_artDir.empty()) return {};
    static std::map<std::wstring, std::string> cache;
    static std::map<std::wstring, std::string> libraryCache;
    auto& selectedCache = keepForLibrary ? libraryCache : cache;
    auto cached = selectedCache.find(path);
    if (cached != selectedCache.end()) return cached->second;
    static std::deque<std::wstring> order;
    if (!keepForLibrary) {
        while (order.size() >= kMaxArt) {
            const auto old = cache.find(order.front());
            if (old != cache.end()) { forgetCover(old->second); cache.erase(old); }
            order.pop_front();
        }
        order.push_back(path);
    }
    std::string answer;
    winrt::com_ptr<IShellItemImageFactory> item;
    HBITMAP image = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(item.put()))) &&
        SUCCEEDED(item->GetImage({256, 256}, SIIGBF_THUMBNAILONLY, &image))) {
        BITMAP bitmap{};
        if (GetObjectW(image, sizeof bitmap, &bitmap) && bitmap.bmWidth > 0 && bitmap.bmWidth <= 256 &&
            bitmap.bmHeight > 0 && bitmap.bmHeight <= 256) {
            BITMAPINFO format{};
            format.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            format.bmiHeader.biWidth = bitmap.bmWidth;
            format.bmiHeader.biHeight = -bitmap.bmHeight;
            format.bmiHeader.biPlanes = 1;
            format.bmiHeader.biBitCount = 32;
            format.bmiHeader.biCompression = BI_RGB;
            std::vector<uint8_t> pixels(static_cast<size_t>(bitmap.bmWidth) * bitmap.bmHeight * 4);
            HDC dc = GetDC(nullptr);
            const int copied = dc ? GetDIBits(dc, image, 0, bitmap.bmHeight, pixels.data(), &format, DIB_RGB_COLORS) : 0;
            if (dc) ReleaseDC(nullptr, dc);
            if (copied == bitmap.bmHeight) {
                for (size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
                const auto out = g_artDir + L"art-" + std::to_wstring(++g_artSerial) + L"-local.png";
                if (savePng(out, bitmap.bmWidth, bitmap.bmHeight, pixels)) answer = wideToUtf8(out);
            }
        }
        DeleteObject(image);
    }
    selectedCache.emplace(path, answer);
    return answer;
}

void prepareLocalCover() {
    std::wstring track;
    std::string sidecar;
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        if (!g_localArtPending) return;
        g_localArtPending = false;
        track = g_localTrack;
        sidecar = g_localSidecar;
    }
    const auto art = sidecar.empty() ? shellCover(track) : sidecar;
    const auto background = backgroundFor(art);
    const std::lock_guard<std::mutex> guard(g_lock);
    if (g_localTrack == track && g_localSidecar == sidecar) {
        g_localArt = art;
        g_localBg = background;
    }
}

void run() {
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    } catch (...) {
        publishNone("media session unavailable");
        return;
    }
    prepareArtDir();
    try { makeIcons(); } catch (...) {}
    GlobalSystemMediaTransportControlsSessionManager mgr{nullptr};
    std::string lastTrack, lastTitle, lastArtist, lastArt, lastBg, artKey;
    int artTries = 0;
    std::wstring trackOf;  // the app lastTrack belongs to
    std::wstring volOf;    // the app lastVol belongs to
    int lastVol = -1;
    int tick = 0;
    while (!g_stop.load()) {
        try { prepareLocalCover(); } catch (...) {}
        try {
            if (!mgr) mgr = finish(GlobalSystemMediaTransportControlsSessionManager::RequestAsync(), 4000);
            auto s = pick(mgr);
            if (!s) {
                publishNone();
                g_cmd.store(0);
                g_seekSeconds.store(0);
            } else {
                const std::wstring idRaw(s.SourceAppUserModelId());
                const std::wstring id = lower(idRaw);
                auto awaitBool = [](auto const& op) {
                    if (op.wait_for(std::chrono::milliseconds(500)) == winrt::Windows::Foundation::AsyncStatus::Completed)
                        return op.GetResults();
                    op.Cancel();
                    return false;
                };
                const int cmd = g_cmd.exchange(0);
                if (cmd & 1) awaitBool(s.TryPlayAsync());
                if (cmd & 2) { awaitBool(s.TryPauseAsync()); g_pauseDoneSeq.fetch_add(1, std::memory_order_release); }
                if (cmd & 4) awaitBool(s.TrySkipNextAsync());
                if (cmd & 8) awaitBool(s.TrySkipPreviousAsync());
                int st = STOPPED;
                const auto playbackInfo = s.GetPlaybackInfo();
                switch (playbackInfo.PlaybackStatus()) {
                    case PS::Playing: st = PLAYING; g_lastId = id; break;
                    case PS::Paused:  st = PAUSED;  break;
                    default: st = STOPPED; break;
                }
                // The title is read about every second at most, and right after a command or an app change.
                if ((tick % 2) == 0 || cmd || id != trackOf) {
                    GlobalSystemMediaTransportControlsSessionMediaProperties p{nullptr};
                    try { p = finish(s.TryGetMediaPropertiesAsync(), 1500); }
                    catch (winrt::hresult_error const& e) { if (e.code() != HRESULT_FROM_WIN32(ERROR_TIMEOUT)) throw; }
                    if (p) {   // else the app is busy: what was read last stays
                    lastTitle = toUtf8(p.Title());
                    lastArtist = toUtf8(p.Artist());
                    lastTrack = lastArtist.empty() ? lastTitle : lastArtist + " - " + lastTitle;
                    trackOf = id;
                    const std::string key = wideToUtf8(id) + "\n" + lastTrack;
                    if (key != artKey) { artKey = key; artTries = 0; lastArt.clear(); lastBg.clear(); }
                    // Apps change the title before the cover, so the cover is read from the second look on.
                    if (lastArt.empty() && artTries++ >= 1 && artTries <= 6) {
                        try { lastArt = artFor(p, key); } catch (...) { lastArt.clear(); }
                        if (!lastArt.empty()) lastBg = backgroundFor(lastArt);
                    }
                    }
                }
                // The app's mixer volume: set when asked, read about every 2 s (and right after a change).
                const int setTo = g_wantVol.exchange(-1);
                if (setTo >= 0 || (tick % 4) == 0 || id != volOf) {
                    lastVol = appVolume(exeKey(id), setTo);
                    volOf = id;
                }
                State out;
                out.status = st;
                out.volume = lastVol;
                snprintf(out.app, sizeof out.app, "%s", friendly(idRaw).c_str());
                snprintf(out.track, sizeof out.track, "%s", lastTrack.c_str());
                snprintf(out.title, sizeof out.title, "%s", lastTitle.c_str());
                snprintf(out.artist, sizeof out.artist, "%s", lastArtist.c_str());
                snprintf(out.art, sizeof out.art, "%s", lastArt.c_str());
                snprintf(out.bg, sizeof out.bg, "%s", lastBg.c_str());
                // Where the track is. Apps update the timeline only now and then, so it is moved on by the time
                // since the app last updated it.
                try {
                    using namespace std::chrono;
                    auto tl = s.GetTimelineProperties();
                    const long long dur = duration_cast<milliseconds>(tl.EndTime() - tl.StartTime()).count();
                    const auto delta = g_seekSeconds.exchange(0);
                    out.seekable = dur > 0 && playbackInfo.Controls().IsPlaybackPositionEnabled();
                    long long pos = duration_cast<milliseconds>(tl.Position() - tl.StartTime()).count();
                    if (st == PLAYING) {
                        const long long since = duration_cast<milliseconds>(winrt::clock::now() - tl.LastUpdatedTime()).count();
                        if (since > 0 && since < dur) pos += since;
                    }
                    if (out.seekable && delta) {
                        const auto to = std::clamp(pos + 1000ll * delta, 0ll, dur);
                        if (finish(s.TryChangePlaybackPositionAsync(tl.StartTime().count() + to * 10000), 1000)) pos = to;
                    }
                    if (dur > 0) {
                        out.durMs = dur;
                        out.posMs = pos < 0 ? 0 : (pos > dur ? dur : pos);
                    }
                } catch (...) {}
                out.stamp = GetTickCount64();
                publish(out);
            }
        } catch (...) {
            // A session went away while it was being read, or the manager was reset: start again.
            mgr = nullptr;
            publishNone();
        }
        ++tick;
        for (int i = 0; i < 40 && !g_stop.load() && g_cmd.load() == 0 && g_wantVol.load() < 0 && g_seekSeconds.load() == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    try { winrt::uninit_apartment(); } catch (...) {}
}

}  // namespace

void start() {
    if (g_thread) return;
    g_stop = false;
    g_cmd = 0;
    g_thread = new std::thread(run);
}

void stop() {
    if (!g_thread) return;
    g_stop = true;
    if (g_thread->joinable()) g_thread->join();
    delete g_thread;
    g_thread = nullptr;
}

void setSource(int s) { g_seekSeconds.store(0); g_source = (s == SPOTIFY || s == SPOTIFAST || s == TIDAL) ? s : ANY; }
void setAppFilter(const std::wstring& exe) {
    g_seekSeconds.store(0);
    std::wstring key = exe.empty() ? std::wstring{} : exeKey(lower(exe));
    std::lock_guard<std::mutex> g(g_filterLock);
    g_appFilterKey = std::move(key);
}
void play()  { g_cmd |= 1; }
void pause() { g_cmd |= 2; }
void pauseIfPlayingSync() {
    if (!g_thread || g_stop.load(std::memory_order_relaxed)) return;
    if (!g_playingNow.exchange(false, std::memory_order_relaxed)) return;
    const uint32_t before = g_pauseDoneSeq.load(std::memory_order_acquire);
    g_cmd |= 2;
    // Wait briefly (max ~220 ms) for the live media worker thread to finish TryPauseAsync().
    const auto deadline = GetTickCount64() + 220;
    while (g_pauseDoneSeq.load(std::memory_order_acquire) == before &&
           !g_stop.load(std::memory_order_relaxed) && GetTickCount64() < deadline)
        Sleep(10);
    Sleep(40);
}
void next()  { g_cmd |= 4; }
void prev()  { g_cmd |= 8; }
void seekBy(int seconds) { g_seekSeconds.fetch_add(seconds); }
void setVolume(int pct) { g_wantVol = pct < 0 ? 0 : (pct > 100 ? 100 : pct); }

const char* icon(int i) {
    if (i < 0 || i > ICON_BRAND || !g_iconsReady.load(std::memory_order_acquire)) return "";
    return g_icons[i].c_str();
}

void localCover(const std::wstring& track, const char* sidecar, State& out) {
    const std::lock_guard<std::mutex> guard(g_lock);
    if (g_localTrack != track || g_localSidecar != sidecar) {
        g_localTrack = track;
        g_localSidecar = sidecar;
        g_localArt.clear();
        g_localBg.clear();
        g_localArtPending = !track.empty();
    }
    if (!g_localArt.empty()) snprintf(out.art, sizeof out.art, "%s", g_localArt.c_str());
    snprintf(out.bg, sizeof out.bg, "%s", g_localBg.c_str());
}

std::string embeddedCover(const std::wstring& track) { return shellCover(track, true); }

State get() {
    std::lock_guard<std::mutex> g(g_lock);
    return g_state;
}

}  // namespace media
