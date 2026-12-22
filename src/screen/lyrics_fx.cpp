// The lyrics on the game's screen. See lyrics_fx.h.
#define NOMINMAX
#include <windows.h>
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <mutex>
#include <thread>
#include "cover_tone.h"
#include "lyrics_fx.h"
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

using Microsoft::WRL::ComPtr;
using namespace D2D1;

namespace lyrics_fx {
namespace {

struct Face { const wchar_t* family; DWRITE_FONT_WEIGHT weight; float scale; };   // scale: so they all look the same size
constexpr Face kFaces[] = {
    {L"Bahnschrift", DWRITE_FONT_WEIGHT_SEMI_BOLD, 1.f}, {L"Bahnschrift", DWRITE_FONT_WEIGHT_SEMI_BOLD, 1.f},
    {L"Segoe UI", DWRITE_FONT_WEIGHT_SEMI_BOLD, .98f}, {L"Trebuchet MS", DWRITE_FONT_WEIGHT_BOLD, .98f},
    {L"Georgia", DWRITE_FONT_WEIGHT_BOLD, 1.f}, {L"Impact", DWRITE_FONT_WEIGHT_NORMAL, 1.04f},
    {L"Consolas", DWRITE_FONT_WEIGHT_BOLD, .98f}, {L"Segoe Print", DWRITE_FONT_WEIGHT_BOLD, .94f},
    {L"Ink Free", DWRITE_FONT_WEIGHT_BOLD, 1.14f}};
constexpr unsigned kInks[] = {0xF2F2F5, 0xF2F2F5, 0xFFD84D, 0xFF7DB2, 0x7CC4FF, 0x8FE388};
constexpr float kNext = .7f, kNextAlpha = .62f;   // the next line's size and strength
constexpr double kFadeSeconds[] = {.15, .35, .7, 1.2};

float unit(double t) { return float(std::clamp(t, 0.0, 1.0)); }
float eased(float t) { return 1 - (1 - t) * (1 - t) * (1 - t); }
}  // namespace

double fadeSeconds(int fade) { return kFadeSeconds[std::clamp(fade, 0, 3)]; }

struct Painter::Parts {
    ComPtr<ID2D1Factory> factory;
    ComPtr<IDWriteFactory> write;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> canvas;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> ink;
    std::vector<uint32_t> pixels;
    int width = 0, height = 0;
    bool tried = false, ready = false, moving = false;
    std::string error;

    struct Piece { UINT32 at, size; bool space; };
    struct Text {                      // a line laid out, with the letters it is made of
        std::wstring words;
        ComPtr<IDWriteTextLayout> layout, under;
        std::vector<Piece> letters;
        float high = 0, wide = 0, underHigh = 0;
        float from = 0;                // it was the next line: how far down it started
        double shownAt = 0, leftAt = 0;
    } now, old;
    Look look;
    int gameW = 0, gameH = 0;
    std::wstring nextWords, art = L"?";
    unsigned cover = kInks[0];
    double begin = -1;

    bool start() {
        if (tried) return ready;
        tried = true;
        const auto fail = [&](const char* what, HRESULT hr) {
            char line[100];
            snprintf(line, sizeof line, "%s (0x%08lX)", what, static_cast<unsigned long>(hr));
            error = line;
            return false;
        };
        HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf());
        if (FAILED(hr)) return fail("Direct2D", hr);
        hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write.GetAddressOf()));
        if (FAILED(hr)) return fail("DirectWrite", hr);
        hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
        if (FAILED(hr)) return fail("the imaging component", hr);
        return ready = true;
    }
    bool surface(int w, int h) {
        if (target && w == width && h == height) return true;
        target.Reset(); canvas.Reset(); ink.Reset();
        HRESULT hr = wic->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &canvas);
        if (SUCCEEDED(hr)) hr = factory->CreateWicBitmapRenderTarget(canvas.Get(), RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), &target);
        if (SUCCEEDED(hr)) hr = target->CreateSolidColorBrush(ColorF(0xffffff), &ink);
        if (FAILED(hr)) { target.Reset(); error = "the canvas"; return false; }
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        width = w;
        height = h;
        pixels.assign(size_t(w) * h, 0);
        return true;
    }
    ComPtr<IDWriteTextLayout> lay(const std::wstring& words, float size, float room, int rows, float& wide, float& high) {
        const Face& face = kFaces[std::clamp(look.font, 0, int(std::size(kFaces)) - 1)];
        ComPtr<IDWriteTextFormat> format;
        ComPtr<IDWriteTextLayout> layout;
        wide = high = 0;
        if (words.empty() || FAILED(write->CreateTextFormat(face.family, nullptr, face.weight, DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, size * face.scale, L"en-us", &format)) ||
            FAILED(write->CreateTextLayout(words.c_str(), UINT32(words.size()), format.Get(), room, 4000, &layout))) return nullptr;
        layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        DWRITE_LINE_METRICS lines[8]{};
        UINT32 count = 0;
        layout->GetLineMetrics(lines, 8, &count);
        if (count > UINT32(rows)) {        // very long: cut
            float room2 = 0;
            for (int i = 0; i < rows; ++i) room2 += lines[i].height;
            layout->SetMaxHeight(room2 + 1);
            const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_WORD, 0, 0};
            ComPtr<IDWriteInlineObject> more;
            write->CreateEllipsisTrimmingSign(format.Get(), &more);
            layout->SetTrimming(&trim, more.Get());
        }
        DWRITE_TEXT_METRICS m{};
        layout->GetMetrics(&m);
        wide = m.width;
        high = std::min(m.height, layout->GetMaxHeight());
        return layout;
    }
    void letters(Text& t) {
        t.letters.clear();
        UINT32 count = 0;
        t.layout->GetClusterMetrics(nullptr, 0, &count);
        std::vector<DWRITE_CLUSTER_METRICS> m(count);
        if (!count || FAILED(t.layout->GetClusterMetrics(m.data(), count, &count))) return;
        UINT32 at = 0;
        for (const auto& c : m) { t.letters.push_back({at, c.length, c.isWhitespace != 0}); at += c.length; }
    }
    float gap() const { return look.backing == 2 ? .42f : .16f; }   // between a line and the next one, in letter sizes
    // How much of each letter shows, 0 to 1; empty: all of it.
    using Amount = std::function<float(size_t)>;
    void paint(IDWriteTextLayout* layout, const Text& t, D2D1_POINT_2F at, unsigned rgb, float alpha, const Amount& amount) {
        if (alpha <= .003f) return;
        const auto put = [&](unsigned colour, float a, const std::vector<D2D1_POINT_2F>& spots) {
            ink->SetColor(ColorF(colour, a));
            std::vector<ComPtr<ID2D1SolidColorBrush>> steps;
            if (amount) {                  // sixteen strengths are enough
                steps.resize(17);
                for (size_t i = 0; i < t.letters.size(); ++i) {
                    if (t.letters[i].space) continue;
                    const int n = std::clamp(int(amount(i) * 16 + .5f), 0, 16);
                    if (!steps[n]) target->CreateSolidColorBrush(ColorF(colour, a * n / 16.f), &steps[n]);
                    layout->SetDrawingEffect(steps[n].Get(), {t.letters[i].at, t.letters[i].size});
                }
            }
            for (const auto& s : spots) target->DrawTextLayout(Point2F(at.x + s.x, at.y + s.y), layout, ink.Get());
            if (amount) layout->SetDrawingEffect(nullptr, {0, UINT32(t.words.size())});
        };
        const float s = gameH / 1080.f, big = std::clamp(look.size / 21.f, .8f, 1.6f) * s;
        if (look.backing == 0) {
            const float d = 1.3f * big;
            put(0, .30f * alpha, {{d, d}, {-d, d}, {0, 2.4f * big}, {d, 0}, {-d, 0}, {0, -d}});
            put(0, .60f * alpha, {{0, 1.4f * big}});
        } else if (look.backing == 1) {
            const float d = 1.7f * big, k = d * .71f;
            put(0, .82f * alpha, {{d, 0}, {-d, 0}, {0, d}, {0, -d}, {k, k}, {-k, k}, {k, -k}, {-k, -k}});
        }
        put(rgb, alpha, {{0, 0}});
    }

    Picture draw(const State& s, int w, int h, double t, double song) {
        moving = false;
        if (!start() || w < 64 || h < 64) return {};
        const bool relaid = !(s.look == look) || w != gameW || h != gameH;
        const float unitPx = std::min(h / 1080.f, w / 960.f);
        const float size = std::max(8.f, s.look.size * unitPx), room = std::min(w * .9f, 1300 * unitPx);
        const double fade = s.look.animation == None ? 0 : fadeSeconds(s.look.fade);
        look = s.look;
        gameW = w;
        gameH = h;
        const auto make = [&](Text& text) {
            float a = 0, b = 0;
            text.layout = lay(text.words, size, room, 2, text.wide, text.high);
            if (text.layout) letters(text);
            text.under = nullptr;
            static_cast<void>(a); static_cast<void>(b);
        };
        if (s.line != now.words || (s.begin != begin && !s.line.empty())) {   // the same words sung again count as a new line
            // The line shown as the next one moves up and grows into place, the way music apps scroll their lyrics.
            const bool climbs = look.animation == Rise && look.next && now.layout && now.under && nextWords == s.line;
            old = std::move(now);
            old.leftAt = t;
            now = {};
            now.words = s.line;
            now.shownAt = t + (old.layout && !climbs ? fade * .3 : 0);
            begin = s.begin;
            make(now);
            if (climbs) now.from = old.high + size * gap() + old.underHigh / 2 - now.high / 2;
            nextWords = L"\x1";
        } else if (relaid) {
            now.from = 0;
            make(now);
            old = {};
            nextWords = L"\x1";
        }
        const float little = size * kNext;
        if (nextWords != (look.next ? s.next : L"")) {
            nextWords = look.next ? s.next : L"";
            float a = 0, b = 0;
            now.under = lay(nextWords, little, room, 1, a, b);
            now.underHigh = b;
        }
        if (look.colour == 1 && s.art != art) { art = s.art; cover = kInks[0]; coverTone(wic.Get(), art, cover); }
        const unsigned rgb = look.colour == 1 ? cover : kInks[std::clamp(look.colour, 0, int(std::size(kInks)) - 1)];

        const double gone = t - old.leftAt, outTime = fade * .45, age = t - now.shownAt;
        const bool leaving = old.layout && gone < outTime;
        if (!leaving) old.layout.Reset();
        if (!now.layout && !leaving) return {};

        const float pad = std::ceil(size * .9f);
        const int cw = int(std::min(float(w), room + 2 * pad)), ch = int(size * 1.6f * 2 + little * 1.8f + 2 * pad);
        if (!surface(cw, ch)) return {};
        // The words stay on the screen; the clear edges of the picture may hang over it.
        const float reach = std::min(w / 2.f, std::max(now.wide, leaving ? old.wide : 0.f) / 2 + size * .8f);
        const float left = std::round(std::clamp(w * look.x / 100, reach, w - reach) - cw / 2.f);
        const float tall = std::max(now.high, leaving ? old.high : 0.f) + (look.next ? little * 1.4f : 0);
        const float top = std::clamp(h * look.y / 100 - pad, -pad, std::max(-pad, h - tall - pad - size * .4f));

        target->BeginDraw();
        target->SetTransform(Matrix3x2F::Identity());
        target->Clear(ColorF(0, 0.f));
        const float x = (cw - room) / 2;
        const auto one = [&](Text& text, float alpha, float lift, float zoom, const Amount& amount, unsigned colour, float plate) {
            if (!text.layout) return;
            const float cy = pad + text.high / 2;
            target->SetTransform(Matrix3x2F::Scale(zoom, zoom, Point2F(cw / 2.f, cy)) * Matrix3x2F::Translation(0, lift));
            if (look.backing == 2) {
                ink->SetColor(ColorF(0x0B0C0E, .66f * plate));
                const float bw = text.wide / 2 + size * .6f;
                target->FillRoundedRectangle(RoundedRect(RectF(cw / 2.f - bw, pad - size * .2f, cw / 2.f + bw,
                    pad + text.high + size * .2f), size * .35f, size * .35f), ink.Get());
            }
            paint(text.layout.Get(), text, Point2F(x, pad), colour, alpha, amount);
            target->SetTransform(Matrix3x2F::Identity());
        };
        if (leaving) {
            const float k = unit(gone / outTime), a = 1 - k;
            one(old, a * a, look.animation == Rise ? -size * (now.from > 0 ? .85f : .55f) * eased(k) : 0,
                look.animation == Zoom ? 1 + .06f * eased(k) : now.from > 0 ? 1 - .1f * eased(k) : 1, {}, rgb, a * a);
            moving = true;
        }
        if (now.layout) {
            const float in = fade > 0 ? unit(age / fade) : 1.f;
            const size_t n = std::max<size_t>(1, now.letters.size());
            const double length = s.length > 0 ? s.length : 4;
            Amount amount;
            float alpha = eased(in), lift = 0, zoom = 1;
            unsigned colour = rgb;
            if (in < 1) moving = true;
            switch (look.animation) {
                case Rise:
                    if (now.from > 0) {
                        const float e = in * in * (3 - 2 * in);   // sets off and settles gently: it is one line moving
                        lift = now.from * (1 - e);
                        zoom = kNext + (1 - kNext) * e;
                        alpha = kNextAlpha + (1 - kNextAlpha) * e;
                        colour = 0;
                        for (int shift = 16; shift >= 0; shift -= 8)
                            colour |= unsigned(float(kInks[0] >> shift & 255) * (1 - e) + float(rgb >> shift & 255) * e + .5f) << shift;
                    } else lift = size * .6f * (1 - eased(in));
                    break;
                case Zoom: zoom = .84f + .16f * eased(in); break;
                case Words: case Letters: case Typewriter: {
                    // Done well before the line is over, however short it is.
                    const double each = std::min(look.animation == Typewriter ? .045 : .03, length * .45 / double(n));
                    const double soft = look.animation == Typewriter ? .001 : fade;
                    alpha = 1;
                    std::vector<double> at(n, 0);
                    double from = 0;
                    for (size_t i = 0; i < now.letters.size(); ++i) {
                        if (look.animation != Words || i == 0 || now.letters[i - 1].space) from = double(i) * each;
                        at[i] = from;
                    }
                    if (age < double(n) * each + soft) {
                        moving = true;
                        amount = [at, age, soft](size_t i) { return eased(unit((age - at[i]) / soft)); };
                    }
                    break;
                }
                case SingAlong: {
                    if (s.words.empty()) break;
                    // Each word fills from its first letter to its last while it is sung, a long one no slower than 1.2 s.
                    std::vector<std::pair<double, double>> when(now.letters.size(), {1e9, 1e9});
                    for (size_t i = 0; i < now.letters.size(); ++i) {
                        size_t w = s.words.size();
                        while (w > 0 && s.words[w - 1].at > now.letters[i].at) --w;
                        if (!w) { when[i] = {0, 0}; continue; }
                        const auto& word = s.words[w - 1];
                        const bool last = w == s.words.size();
                        const double end = std::min(word.time + 1.2, last ? s.begin + std::max(length, .5) : s.words[w].time);
                        const double from = word.at, to = last ? double(now.words.size()) : double(s.words[w].at);
                        const double step = (end - word.time) / std::max(1.0, to - from), at = word.time + (double(now.letters[i].at) - from) * step;
                        when[i] = {at, at + std::max(step, .06)};
                    }
                    const double done = when.empty() ? 0 : when.back().second;
                    if (s.playing && song < done) moving = true;
                    if (song < done) amount = [when, song](size_t i) {
                        return .38f + .62f * unit((song - when[i].first) / std::max(.001, when[i].second - when[i].first));
                    };
                    break;
                }
                default: break;
            }
            one(now, alpha, lift, zoom, amount, colour, eased(in));
            if (now.under) {
                Text plain;
                plain.words = nextWords;
                const auto keep = look.backing;
                if (keep == 2) look.backing = 0;
                paint(now.under.Get(), plain, Point2F(x, pad + now.high + size * (keep == 2 ? .42f : .16f) + (now.from > 0 ? size * .7f * (1 - eased(in)) : 0)),
                    kInks[0], kNextAlpha * (now.from > 0 ? in * in : eased(in)), {});
                look.backing = keep;
            }
        }
        if (FAILED(target->EndDraw())) { target.Reset(); error = "drawing"; return {}; }
        if (FAILED(canvas->CopyPixels(nullptr, UINT(width) * 4, UINT(pixels.size() * 4), reinterpret_cast<BYTE*>(pixels.data())))) return {};
        return {pixels.data(), int(left), int(top), width, height};
    }
};

Painter::Painter() : p(std::make_unique<Parts>()) {}
Painter::~Painter() = default;
Painter::Picture Painter::draw(const State& s, int w, int h, double t, double song) { return p->draw(s, w, h, t, song); }
bool Painter::moving() const { return p->moving; }
std::string Painter::error() const { return p->error; }

// ---- the window ----------------------------------------------------------------------------------------------------------
namespace {
std::mutex g_lock;
State g_state;                         // under g_lock, with the next one
std::string g_error;
HANDLE g_wake = nullptr;
std::thread g_thread;
std::atomic<bool> g_quit{false}, g_alive{false};
constexpr wchar_t kClass[] = L"ViceWaveLyrics";

LRESULT CALLBACK windowProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATEANDEAT;
    return DefWindowProcW(w, msg, wp, lp);
}
HINSTANCE self() {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&windowProc), &module);
    return module;
}
HWND findGame() {
    struct Search { HWND best = nullptr; long area = 0; bool sga = false; } s;
    EnumWindows([](HWND h, LPARAM l) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(l);
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid != GetCurrentProcessId() || !IsWindowVisible(h)) return TRUE;
        wchar_t cls[64]{};
        GetClassNameW(h, cls, 64);
        if (!_wcsicmp(cls, kClass) || !_wcsicmp(cls, L"ViceFXCard")) return TRUE;
        RECT r{};
        if (!GetClientRect(h, &r)) return TRUE;
        const long area = r.right * r.bottom;
        const bool sga = !_wcsicmp(cls, L"sgaWindowClass");
        if ((sga && !s.sga) || (sga == s.sga && area > s.area)) { s.best = h; s.area = area; s.sga = sga; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&s));
    return s.area > 0 ? s.best : nullptr;
}
double seconds() {
    LARGE_INTEGER n, f;
    QueryPerformanceCounter(&n);
    QueryPerformanceFrequency(&f);
    return double(n.QuadPart) / double(f.QuadPart);
}

struct Sheet {                         // the picture as Windows wants it for a see-through window
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ before = nullptr;
    void* bits = nullptr;
    int w = 0, h = 0;
    bool size(int nw, int nh) {
        if (bitmap && nw == w && nh == h) return true;
        clear();
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), nw, -nh, 1, 32, BI_RGB};
        dc = CreateCompatibleDC(nullptr);
        bitmap = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        if (!bitmap) { clear(); return false; }
        before = SelectObject(dc, bitmap);
        w = nw;
        h = nh;
        return true;
    }
    void clear() {
        if (dc && before) SelectObject(dc, before);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        dc = nullptr; bitmap = nullptr; before = nullptr; bits = nullptr; w = h = 0;
    }
    ~Sheet() { clear(); }
};

void loop() {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    WNDCLASSW wc{};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = self();
    wc.lpszClassName = kClass;
    RegisterClassW(&wc);
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, 0x2 /* high resolution */, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    {
        Painter painter;
        Sheet sheet;
        HWND window = nullptr, game = nullptr;
        bool shown = false, moving = false;
        while (!g_quit) {
            HANDLE handles[2] = {g_wake, timer};
            if (moving && timer) {
                LARGE_INTEGER due;
                due.QuadPart = -160000;    // 16 ms
                SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
            }
            // Awake now and then while something shows, to follow the game's window.
            MsgWaitForMultipleObjects(moving && timer ? 2 : 1, handles, FALSE, moving ? 32 : shown ? 250 : INFINITE, QS_ALLINPUT);
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
            if (g_quit) break;
            State s;
            { const std::lock_guard<std::mutex> guard(g_lock); s = g_state; }
            const auto hide = [&] { if (shown) ShowWindow(window, SW_HIDE); shown = moving = false; };
            if (!game || !IsWindow(game)) game = findGame();
            RECT client{};
            POINT origin{};
            if (!game || IsIconic(game) || !GetClientRect(game, &client) || !ClientToScreen(game, &origin)) { hide(); continue; }
            const double song = s.position + (s.playing ? double(GetTickCount64() - s.stamp) / 1000 : 0);
            const auto picture = painter.draw(s, client.right, client.bottom, seconds(), song);
            if (!painter.error().empty()) {
                const std::lock_guard<std::mutex> guard(g_lock);
                g_error = painter.error();
                break;
            }
            if (!picture.pixels) { hide(); continue; }
            moving = painter.moving();
            if (window && !IsWindow(window)) { window = nullptr; shown = false; }
            // Owned by the game's window: above the game, never above other programs, hidden with it.
            if (!window) window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass,
                L"ViceWave lyrics", WS_POPUP, 0, 0, 1, 1, game, nullptr, self(), nullptr);
            if (!window || !sheet.size(picture.width, picture.height)) {
                const std::lock_guard<std::mutex> guard(g_lock);
                g_error = "the window";
                break;
            }
            if (reinterpret_cast<HWND>(GetWindowLongPtrW(window, GWLP_HWNDPARENT)) != game)
                SetWindowLongPtrW(window, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(game));
            GdiFlush();
            memcpy(sheet.bits, picture.pixels, size_t(picture.width) * picture.height * 4);
            POINT to{origin.x + picture.left, origin.y + picture.top}, from{0, 0};
            SIZE size{picture.width, picture.height};
            BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            UpdateLayeredWindow(window, nullptr, &to, &size, sheet.dc, &from, 0, &blend, ULW_ALPHA);
            if (!shown) { ShowWindow(window, SW_SHOWNOACTIVATE); shown = true; }
        }
        if (window) DestroyWindow(window);
    }
    if (timer) CloseHandle(timer);
    UnregisterClassW(kClass, self());
    if (com) CoUninitialize();
    g_alive = false;
}
}  // namespace

bool start() {
    if (g_alive) return true;
    if (g_thread.joinable()) g_thread.join();
    if (!g_wake) g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!g_wake) return false;
    g_quit = false;
    g_alive = true;
    try { g_thread = std::thread(loop); }
    catch (...) { g_alive = false; return false; }
    return true;
}
void stop() {
    g_quit = true;
    if (g_wake) SetEvent(g_wake);
    if (g_thread.joinable()) g_thread.join();
    if (g_wake) { CloseHandle(g_wake); g_wake = nullptr; }
    g_state = {};
    g_alive = false;
}
bool running() { return g_alive; }
void update(const State& state) {
    { const std::lock_guard<std::mutex> guard(g_lock); g_state = state; }
    if (g_wake) SetEvent(g_wake);
}
std::string takeError() {
    const std::lock_guard<std::mutex> guard(g_lock);
    std::string out;
    out.swap(g_error);
    return out;
}

}  // namespace lyrics_fx
