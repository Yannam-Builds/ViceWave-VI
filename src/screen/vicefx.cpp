// ViceFX: the animated player card. Built from the ViceFX demo (vicefx-codex), turned into a module the add-on drives.
// One thread owns the card's window and every graphics object. The add-on only hands it a State.
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <d2d1_1.h>
#include <d2d1_1helper.h>
#include <d2d1effects.h>
#include <dwrite.h>
#include <dcomp.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include "vicefx.h"
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")

using Microsoft::WRL::ComPtr;
using namespace D2D1;

namespace vicefx {
namespace {

constexpr float margin = 24, width = 408, height = 160;  // the window, in card units; the card is 360 x 112 inside it
constexpr float editorPad = 20, editorPanelW = 376, editorPanelH = 508;
constexpr float editorWinW = editorPanelW + 2 * editorPad, editorWinH = editorPanelH + 2 * editorPad;
constexpr float pi = 3.14159265359f;
constexpr double never = std::numeric_limits<double>::infinity();

// ---- shared with the add-on's thread ---------------------------------------------------------------------------------
std::mutex g_lock;
State g_pending;
bool g_hasState = false;
HANDLE g_wake = nullptr;
std::thread g_thread;
std::atomic<bool> g_quit{false}, g_alive{false};
std::mutex g_logLock;
std::vector<std::string> g_log;

void say(const char* fmt, ...) {
    char line[300];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    std::lock_guard<std::mutex> guard(g_logLock);
    if (g_log.size() < 64) g_log.emplace_back(std::string("vicewave fx: ") + line);
}

// ---- helpers (from the demo) -----------------------------------------------------------------------------------------
struct GraphicsError : std::runtime_error {
    HRESULT code;
    GraphicsError(HRESULT result, const std::string& message) : std::runtime_error(message), code(result) {}
};
bool lostDevice(HRESULT hr) { return hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == D2DERR_RECREATE_TARGET; }
void check(HRESULT hr, const char* stage) {
    if (SUCCEEDED(hr)) return;
    char code[20]{};
    snprintf(code, sizeof(code), " (0x%08lx)", static_cast<unsigned long>(hr));
    throw GraphicsError(hr, std::string(stage) + code);
}
double clockNow() {
    static const double frequency = [] { LARGE_INTEGER n; QueryPerformanceFrequency(&n); return double(n.QuadPart); }();
    LARGE_INTEGER n;
    QueryPerformanceCounter(&n);
    return n.QuadPart / frequency;
}
float unit(float x) { return std::clamp(x, 0.f, 1.f); }
float mix(float a, float b, float t) { return a + (b - a) * t; }
D2D1_COLOR_F color(unsigned rgb, float a = 1) { return ColorF(rgb, a); }
D2D1_ROUNDED_RECT rounded(D2D1_RECT_F r, float radius) { return RoundedRect(r, radius, radius); }

struct Spring {
    float x = 0, v = 0, target = 0;
    bool active() const { return x != target || v != 0; }
    void reset(float n) { x = target = n; v = 0; }
    void step(double dt, float stiffness = 260, float damping = 29) {
        if (!active()) return;
        int n = (std::max)(1, int(std::ceil(dt * 240)));
        float h = float(dt / n);
        while (n--) { v += (stiffness * (target - x) - damping * v) * h; x += v * h; }
        if (std::abs(target - x) < .0008f && std::abs(v) < .006f) reset(target);
    }
};

struct Track {
    std::wstring key, title, artist, art;
    bool ready = false;
    D2D1_COLOR_F accent{1, 1, 1, 1};
    ComPtr<ID2D1Bitmap1> bitmap, grey, blur;
    ComPtr<ID2D1BitmapBrush1> artBrush, greyBrush, blurBrush;
    ComPtr<IDWriteTextLayout> titleLayout, artistLayout, pillLayout;
    float titleWidth = 0, artistWidth = 0, pillWidth = 0;
    void release() {
        artBrush.Reset(); greyBrush.Reset(); blurBrush.Reset();
        bitmap.Reset(); grey.Reset(); blur.Reset();
    }
};

LRESULT CALLBACK windowProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_NCHITTEST: return HTTRANSPARENT;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATEANDEAT;
        case WM_ERASEBKGND: return 1;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

// This DLL's own instance: the window class must belong to it, so a reloaded add-on never meets a stale class.
HINSTANCE self() {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&windowProc), &module);
    return module;
}

// The game's window: a visible top-level window of this process, its own class first, else the largest.
HWND findGame(HWND own) {
    struct Search { DWORD pid; HWND own, best; long area; bool sga; } s{GetCurrentProcessId(), own, nullptr, 0, false};
    EnumWindows([](HWND h, LPARAM l) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(l);
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid != s.pid || h == s.own || !IsWindowVisible(h)) return TRUE;
        wchar_t cls[64]{};
        GetClassNameW(h, cls, 64);
        if (!_wcsicmp(cls, L"ViceFXCard")) return TRUE;
        RECT r{};
        if (!GetClientRect(h, &r)) return TRUE;
        const long area = (r.right - r.left) * (r.bottom - r.top);
        const bool sga = !_wcsicmp(cls, L"sgaWindowClass");
        if ((sga && !s.sga) || (sga == s.sga && area > s.area)) { s.best = h; s.area = area; s.sga = sga; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&s));
    return s.area > 0 ? s.best : nullptr;
}

class Renderer {
    HWND hwnd = nullptr, game = nullptr, seekWindow = nullptr, editorWindow = nullptr;
    ComPtr<IDXGISwapChain1> seekSwap, editorSwap;
    ComPtr<IDCompositionTarget> seekWindowTarget, editorWindowTarget;
    ComPtr<IDCompositionVisual> seekVisual, editorVisual;
    ComPtr<ID2D1Bitmap1> seekBitmap, editorBitmap;
    bool seekShown = false, editorShown = false;
    float seekScale = 1.f, editorScale = 1.f;
    UINT seekWidth = 0, seekHeight = 0, editorWidth = 0, editorHeight = 0;
    HANDLE timer = nullptr;
    float scale = 1;  // pixels per card unit
    UINT pxW = 0, pxH = 0;
    bool shown = false, rebuilding = false, dirty = true;
    double recoverAt = 0, nextPlace = 0;
    ComPtr<ID3D11Device> d3d;
    ComPtr<ID3D11DeviceContext> immediate;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<IDCompositionDevice> comp;
    ComPtr<IDCompositionTarget> windowTarget;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<ID2D1Factory1> factory;
    ComPtr<ID2D1DeviceContext> dc;
    ComPtr<ID2D1Bitmap1> target;
    std::array<ComPtr<ID2D1Bitmap1>, wheel_panel::iconCount> buttons;
    ComPtr<ID2D1Effect> gaussian;
    ComPtr<ID2D1SolidColorBrush> ink;
    ComPtr<ID2D1PathGeometry> prevGeo, nextGeo;
    ComPtr<ID2D1Layer> wholeLayer, textLayer, artLayer;
    ComPtr<IDWriteFactory> write;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IDWriteTextFormat> titleFont, bodyFont, pillFont, smallFont;
    std::map<int, ComPtr<IDWriteTextLayout>> leftTimes, rightTimes;
    struct Masks { ComPtr<ID2D1LinearGradientBrush> left, right, both; };
    Masks cardMask, pillMask;
    std::array<Track, 2> tracks;
    int current = 0, previous = 1;
    bool hasTrack = false;
    State st;
    Spring morph, entry, trackFx{1, 0, 1}, artPop{1, 0, 1}, buttonPop{1, 0, 1}, pauseFx, viz, volumeFx, volumeFill{1, 0, 1};
    Spring editorEntry, editorRowY, editorTabX, editorTabW{76, 0, 76}, editorTabSlide, editorPulse;
    std::array<Spring, 12> editorItemAnim{};
    std::array<Spring, 16> bars{};
    double lastStep = 0, lastFrame = -never, lastProgress = -never, trackTime = 0, start = 0;

    // ---- window and placement ----
    void makeWindow() {
        WNDCLASSW wc{};
        wc.lpfnWndProc = windowProc;
        wc.hInstance = self();
        wc.lpszClassName = L"ViceFXCard";
        if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) check(HRESULT_FROM_WIN32(GetLastError()), "RegisterClass");
        // Owned by the game window: above the game, never above other apps, hidden with it when it's minimized.
        hwnd = makePopup(L"ViceWave card");
    }
    HWND makePopup(const wchar_t* name) {
        auto window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TRANSPARENT |
            WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"ViceFXCard", name, WS_POPUP, 0, 0, 1, 1, game, nullptr, self(), nullptr);
        if (!window) check(HRESULT_FROM_WIN32(GetLastError()), "Create overlay window");
        SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA);
        return window;
    }

    void seekVisibility(bool show) {
        if (seekShown == show) return;
        seekShown = show;
        if (seekWindow) ShowWindow(seekWindow, show ? SW_SHOWNOACTIVATE : SW_HIDE);
        if (show) dirty = true;
    }

    void placeSeek(bool gameVisible) {
        if (!st.showSeek || !gameVisible) { seekVisibility(false); return; }
        RECT client{};
        POINT origin{};
        if (!GetClientRect(game, &client) || !ClientToScreen(game, &origin)) { seekVisibility(false); return; }
        if (!seekWindow) seekWindow = makePopup(L"ViceWave seek strip");
        if (reinterpret_cast<HWND>(GetWindowLongPtrW(seekWindow, GWLP_HWNDPARENT)) != game)
            SetWindowLongPtrW(seekWindow, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(game));
        const float h = float(client.bottom), w = float(client.right);
        const float s = std::clamp(std::min(h / 1080.f, w / seek_strip::width), .4f, 4.f);
        const auto width = UINT(std::ceil(seek_strip::width * s));
        const auto height = UINT(std::ceil(seek_strip::height * s));
        if (!seekSwap || seekWidth != width || seekHeight != height || std::abs(s - seekScale) > .001f) {
            seekBitmap.Reset();
            if (seekSwap) {
                immediate->ClearState();
                immediate->Flush();
                check(seekSwap->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0), "Resize seek strip");
            } else {
                ComPtr<IDXGIFactory2> factory;
                check(swap->GetParent(IID_PPV_ARGS(&factory)), "Seek strip DXGI factory");
                DXGI_SWAP_CHAIN_DESC1 desc{};
                check(swap->GetDesc1(&desc), "Seek strip swap chain settings");
                desc.Width = width;
                desc.Height = height;
                check(factory->CreateSwapChainForComposition(d3d.Get(), &desc, nullptr, &seekSwap), "Create seek strip swap chain");
                check(comp->CreateTargetForHwnd(seekWindow, TRUE, &seekWindowTarget), "Create seek strip window target");
                check(comp->CreateVisual(&seekVisual), "Create seek strip visual");
                check(seekVisual->SetContent(seekSwap.Get()), "Bind seek strip swap chain");
                check(seekWindowTarget->SetRoot(seekVisual.Get()), "Set seek strip composition root");
                check(comp->Commit(), "Commit seek strip");
            }
            ComPtr<IDXGISurface> surface;
            check(seekSwap->GetBuffer(0, IID_PPV_ARGS(&surface)), "Seek strip back buffer");
            const auto flags = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
            const auto props = bitmapProps(flags, 96 * s);
            check(dc->CreateBitmapFromDxgiSurface(surface.Get(), &props, &seekBitmap), "Bind seek strip bitmap");
            seekWidth = width;
            seekHeight = height;
            seekScale = s;
            dirty = true;
        }
        const int x = origin.x + int((w - width) / 2);
        const int y = origin.y + int(h * st.seekY / 100.f - seek_strip::railY * s);
        RECT current{};
        GetWindowRect(seekWindow, &current);
        if (current.left != x || current.top != y || UINT(current.right - current.left) != width ||
            UINT(current.bottom - current.top) != height)
            SetWindowPos(seekWindow, nullptr, x, y, width, height, SWP_NOACTIVATE | SWP_NOZORDER);
        seekVisibility(true);
    }

    void editorVisibility(bool show) {
        if (editorShown == show) return;
        editorShown = show;
        if (editorWindow) ShowWindow(editorWindow, show ? SW_SHOWNOACTIVATE : SW_HIDE);
        if (show) dirty = true;
    }

    bool editorOnScreen() const {
        return st.editor.open || editorEntry.active() || editorEntry.x > .005f;
    }

    void placeEditor(bool gameVisible) {
        if (!editorOnScreen() || !gameVisible) { editorVisibility(false); return; }
        RECT client{};
        POINT origin{};
        if (!GetClientRect(game, &client) || !ClientToScreen(game, &origin)) { editorVisibility(false); return; }
        if (!editorWindow) editorWindow = makePopup(L"ViceWave live editor");
        if (reinterpret_cast<HWND>(GetWindowLongPtrW(editorWindow, GWLP_HWNDPARENT)) != game)
            SetWindowLongPtrW(editorWindow, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(game));
        const float h = float(client.bottom), w = float(client.right);
        const float s = std::clamp(std::min({h / 1080.f, (w * .46f) / editorWinW, (h * .88f) / editorWinH}), .55f, 2.5f);
        const auto bw = UINT(std::ceil(editorWinW * s));
        const auto bh = UINT(std::ceil(editorWinH * s));
        if (!editorSwap || editorWidth != bw || editorHeight != bh || std::abs(s - editorScale) > .001f) {
            editorBitmap.Reset();
            if (editorSwap) {
                immediate->ClearState();
                immediate->Flush();
                check(editorSwap->ResizeBuffers(0, bw, bh, DXGI_FORMAT_UNKNOWN, 0), "Resize editor swap chain");
            } else {
                ComPtr<IDXGIFactory2> dxFactory;
                check(swap->GetParent(IID_PPV_ARGS(&dxFactory)), "Editor DXGI factory");
                DXGI_SWAP_CHAIN_DESC1 desc{};
                check(swap->GetDesc1(&desc), "Editor swap chain settings");
                desc.Width = bw;
                desc.Height = bh;
                check(dxFactory->CreateSwapChainForComposition(d3d.Get(), &desc, nullptr, &editorSwap), "Create editor swap chain");
                check(comp->CreateTargetForHwnd(editorWindow, TRUE, &editorWindowTarget), "Create editor window target");
                check(comp->CreateVisual(&editorVisual), "Create editor visual");
                check(editorVisual->SetContent(editorSwap.Get()), "Bind editor swap chain");
                check(editorWindowTarget->SetRoot(editorVisual.Get()), "Set editor composition root");
                check(comp->Commit(), "Commit editor");
            }
            ComPtr<IDXGISurface> surface;
            check(editorSwap->GetBuffer(0, IID_PPV_ARGS(&surface)), "Editor back buffer");
            const auto flags = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
            const auto props = bitmapProps(flags, 96 * s);
            check(dc->CreateBitmapFromDxgiSurface(surface.Get(), &props, &editorBitmap), "Bind editor bitmap");
            editorWidth = bw;
            editorHeight = bh;
            editorScale = s;
            dirty = true;
        }
        const int x = origin.x + int(22 * s);
        const int y = origin.y + int(std::max(14.f * s, (h - bh) * .12f));
        RECT cur{};
        GetWindowRect(editorWindow, &cur);
        if (cur.left != x || cur.top != y || UINT(cur.right - cur.left) != bw || UINT(cur.bottom - cur.top) != bh)
            SetWindowPos(editorWindow, nullptr, x, y, bw, bh, SWP_NOACTIVATE | SWP_NOZORDER);
        editorVisibility(true);
    }

    // Same rules as the classic card: scaled by the game's height and Card Size, placed by Card X / Y in the free space.
    bool place() {
        if (!game || !IsWindow(game)) game = findGame(hwnd);
        if (!game || IsIconic(game)) return false;
        if (hwnd && reinterpret_cast<HWND>(GetWindowLongPtrW(hwnd, GWLP_HWNDPARENT)) != game)
            SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(game));
        RECT client{};
        POINT origin{0, 0};
        if (!GetClientRect(game, &client) || !ClientToScreen(game, &origin)) return false;
        const float W = float(client.right), H = float(client.bottom);
        if (W < 200 || H < 150) return false;
        constexpr float wheelMargin = 5.f;
        const float unitsW = st.showWheel ? wheel_panel::width + 2 * wheelMargin : width;
        const float unitsH = st.showWheel ? wheel_panel::height(st.wheel) + 2 * wheelMargin : height;
        const float preferredScale = H / 1080.f * (st.showWheel ? 1.f : st.size / 100.f);
        const float s = std::clamp(std::min({preferredScale, W / unitsW, H / unitsH}), .4f, 4.f);
        const auto w = UINT(std::ceil(unitsW * s)), h = UINT(std::ceil(unitsH * s));
        if (std::abs(s - scale) > .001f || w != pxW || h != pxH) resize(s, w, h);
        const int x = origin.x + int(st.showWheel ? 32 * s : (W - pxW) * unit(st.cardX / 100.f));
        const int y = origin.y + int(st.showWheel ? std::max(0.f, std::min(H * .26f, H - pxH - 12 * s)) :
            (H - pxH) * unit(st.cardY / 100.f));
        RECT now{};
        GetWindowRect(hwnd, &now);
        if (now.left != x || now.top != y || UINT(now.right - now.left) != pxW || UINT(now.bottom - now.top) != pxH)
            SetWindowPos(hwnd, nullptr, x, y, int(pxW), int(pxH), SWP_NOACTIVATE | SWP_NOZORDER);
        return true;
    }
    void resize(float s, UINT w, UINT h) {
        scale = s;
        pxW = w;
        pxH = h;
        if (!swap) return;
        dc->SetTarget(nullptr);
        target.Reset();
        immediate->ClearState();
        immediate->Flush();
        check(swap->ResizeBuffers(0, pxW, pxH, DXGI_FORMAT_UNKNOWN, 0), "Resize swap chain");
        bindTarget();
        dirty = true;
    }
    void setShown(bool on) {
        if (on == shown) return;
        shown = on;
        ShowWindow(hwnd, on ? SW_SHOWNOACTIVATE : SW_HIDE);
        if (on) dirty = true;
    }

    // ---- graphics ----
    D2D1_BITMAP_PROPERTIES1 bitmapProps(D2D1_BITMAP_OPTIONS flags = D2D1_BITMAP_OPTIONS_NONE, float resolution = 96) {
        return BitmapProperties1(flags, PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), resolution, resolution);
    }
    void bindTarget() {
        ComPtr<IDXGISurface> surface;
        check(swap->GetBuffer(0, IID_PPV_ARGS(&surface)), "Get swap-chain surface");
        const auto props = bitmapProps(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, 96 * scale);
        check(dc->CreateBitmapFromDxgiSurface(surface.Get(), &props, &target), "Create Direct2D swap target");
        dc->SetTarget(target.Get());
        dc->SetDpi(96 * scale, 96 * scale);
    }
    ComPtr<ID2D1PathGeometry> triangle(bool leftward) {
        ComPtr<ID2D1PathGeometry> geometry;
        ComPtr<ID2D1GeometrySink> sink;
        check(factory->CreatePathGeometry(&geometry), "Create transport icon");
        check(geometry->Open(&sink), "Open transport geometry");
        const float side = leftward ? 10.f : 0.f;
        sink->BeginFigure(Point2F(side, 0), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(Point2F(side, 12));
        sink->AddLine(Point2F(leftward ? 1.34f : 8.66f, 6));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        check(sink->Close(), "Cache transport geometry");
        return geometry;
    }
    void gpu() {
        const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, &immediate);
        if (FAILED(hr)) check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, &immediate), "Create D3D11 device");
        ComPtr<IDXGIDevice> dxgi;
        check(d3d.As(&dxgi), "Query DXGI device");
        ComPtr<IDXGIAdapter> adapter;
        check(dxgi->GetAdapter(&adapter), "Get adapter");
        ComPtr<IDXGIFactory2> dxFactory;
        check(adapter->GetParent(IID_PPV_ARGS(&dxFactory)), "Get DXGI factory");
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = pxW; desc.Height = pxH; desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM; desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; desc.BufferCount = 2;
        desc.Scaling = DXGI_SCALING_STRETCH; desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        check(dxFactory->CreateSwapChainForComposition(d3d.Get(), &desc, nullptr, &swap), "Create composition swap chain");
        check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "Create D2D factory");
        ComPtr<ID2D1Device> device;
        check(factory->CreateDevice(dxgi.Get(), &device), "Create D2D device");
        check(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc), "Create D2D context");
        bindTarget();
        dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        check(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&comp)), "Create DirectComposition device");
        check(comp->CreateTargetForHwnd(hwnd, TRUE, &windowTarget), "Create DirectComposition window target");
        check(comp->CreateVisual(&visual), "Create DirectComposition visual");
        check(visual->SetContent(swap.Get()), "Set composition content");
        check(windowTarget->SetRoot(visual.Get()), "Set composition root");
        check(comp->Commit(), "Commit DirectComposition");
        check(dc->CreateSolidColorBrush(color(0xffffff), &ink), "Create solid brush");
        prevGeo = triangle(true);
        nextGeo = triangle(false);
        check(dc->CreateLayer(nullptr, &wholeLayer), "Create enter/exit layer");
        check(dc->CreateLayer(nullptr, &textLayer), "Create text mask layer");
        check(dc->CreateLayer(nullptr, &artLayer), "Create art blend layer");
        check(dc->CreateEffect(CLSID_D2D1GaussianBlur, &gaussian), "Create cached blur effect");
        check(gaussian->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, 10.f), "Set blur radius");
        check(gaussian->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD), "Set blur border");
        cardMask = masks(230);
        pillMask = masks(178);
    }
    void releaseGraphics() noexcept {
        setShown(false);
        seekVisibility(false);
        editorVisibility(false);
        nextPlace = 0;
        if (dc) dc->SetTarget(nullptr);
        if (seekVisual) seekVisual->SetContent(nullptr);
        if (seekWindowTarget) seekWindowTarget->SetRoot(nullptr);
        seekBitmap.Reset();
        seekVisual.Reset();
        seekWindowTarget.Reset();
        seekSwap.Reset();
        if (editorVisual) editorVisual->SetContent(nullptr);
        if (editorWindowTarget) editorWindowTarget->SetRoot(nullptr);
        editorBitmap.Reset();
        editorVisual.Reset();
        editorWindowTarget.Reset();
        editorSwap.Reset();
        if (visual) visual->SetContent(nullptr);
        if (windowTarget) windowTarget->SetRoot(nullptr);
        if (comp) comp->Commit();
        if (immediate) { immediate->ClearState(); immediate->Flush(); }
        for (auto& t : tracks) t.release();
        cardMask = {}; pillMask = {};
        wholeLayer.Reset(); textLayer.Reset(); artLayer.Reset();
        for (auto& button : buttons) button.Reset();
        ink.Reset(); prevGeo.Reset(); nextGeo.Reset(); gaussian.Reset();
        target.Reset(); dc.Reset(); factory.Reset();
        visual.Reset(); windowTarget.Reset(); comp.Reset(); swap.Reset();
        immediate.Reset(); d3d.Reset();
    }
    void scheduleRecovery(HRESULT hr, const char* source) noexcept {
        say("graphics device lost in %s (0x%08lx), rebuilding", source, static_cast<unsigned long>(hr));
        releaseGraphics();
        rebuilding = true;
        recoverAt = clockNow();
    }
    void recover() noexcept {
        try {
            gpu();
            if (st.showWheel || st.showSeek) loadButtons();
            for (auto& t : tracks) if (t.ready) prepareArt(t);
            rebuilding = false;
            dirty = true;
            say("graphics rebuilt");
        } catch (const std::exception& e) {
            releaseGraphics();
            recoverAt = clockNow() + 1;
            say("rebuild failed, retrying: %s", e.what());
        }
    }

    // ---- text ----
    ComPtr<IDWriteTextFormat> font(const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight) {
        ComPtr<IDWriteTextFormat> result;
        check(write->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-US", &result), "Create font");
        check(result->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP), "Disable wrapping");
        return result;
    }
    ComPtr<IDWriteTextLayout> layout(const std::wstring& string, IDWriteTextFormat* format, float* natural = nullptr) {
        ComPtr<IDWriteTextLayout> result;
        check(write->CreateTextLayout(string.c_str(), UINT32(string.size()), format, 4096, 28, &result), "Cache text layout");
        if (natural) { DWRITE_TEXT_METRICS m{}; check(result->GetMetrics(&m), "Measure text"); *natural = m.width; }
        return result;
    }
    IDWriteTextLayout* timeLayout(int seconds, bool right) {
        seconds = std::clamp(seconds, 0, 359999);
        auto& cache = right ? rightTimes : leftTimes;
        auto it = cache.find(seconds);
        if (it != cache.end()) return it->second.Get();
        if (cache.size() > 400) cache.clear();
        wchar_t b[16]{};
        if (seconds >= 3600) swprintf_s(b, L"%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
        else swprintf_s(b, L"%d:%02d", seconds / 60, seconds % 60);
        auto l = layout(b, smallFont.Get());
        if (right) { l->SetMaxWidth(25); l->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING); }
        return (cache[seconds] = l).Get();
    }
    Masks masks(float w) {
        Masks m;
        const float edge = 14 / w;
        for (int type = 0; type < 3; ++type) {
            D2D1_GRADIENT_STOP stops[] = {{0, color(0xffffff, type == 1 ? 1.f : 0.f)}, {edge, color(0xffffff)},
                                          {1 - edge, color(0xffffff)}, {1, color(0xffffff, type == 0 ? 1.f : 0.f)}};
            ComPtr<ID2D1GradientStopCollection> collection;
            check(dc->CreateGradientStopCollection(stops, 4, &collection), "Cache text fade stops");
            auto* out = type == 0 ? m.left.GetAddressOf() : type == 1 ? m.right.GetAddressOf() : m.both.GetAddressOf();
            const auto gradient = LinearGradientBrushProperties(Point2F(), Point2F(w, 0));
            check(dc->CreateLinearGradientBrush(&gradient, nullptr, collection.Get(), out), "Cache text fade brush");
        }
        return m;
    }
    void typography() {
        check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write.GetAddressOf())), "Create DirectWrite factory");
        check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)), "Create WIC factory");
        ComPtr<IDWriteFontCollection> fonts;
        BOOL exists = FALSE;
        UINT32 index = 0;
        check(write->GetSystemFontCollection(&fonts), "Get fonts");
        check(fonts->FindFamilyName(L"Segoe UI Variable Display", &index, &exists), "Find display font");
        const auto family = exists ? L"Segoe UI Variable Display" : L"Segoe UI";
        titleFont = font(family, 16, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        bodyFont = font(family, 13.5f, DWRITE_FONT_WEIGHT_NORMAL);
        pillFont = font(family, 13.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        smallFont = font(family, 9.5f, DWRITE_FONT_WEIGHT_MEDIUM);
    }

    // ---- covers ----
    using Pixels = std::vector<uint32_t>;
    static constexpr int artSize = 256;
    Pixels plainArt() {  // a dark gradient: what shows when there's no cover and no logo
        Pixels p(artSize * artSize);
        for (int y = 0; y < artSize; ++y)
            for (int x = 0; x < artSize; ++x) {
                const unsigned r = 40 + (x + y) / 12, g = 24 + y / 10, b = 60 + x / 6;
                p[y * artSize + x] = 0xff000000u | (r << 16) | (g << 8) | b;
            }
        return p;
    }
    Pixels loadArt(const std::wstring& path) {
        ComPtr<IWICBitmapDecoder> decoder;
        check(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder), "Decode cover");
        ComPtr<IWICBitmapFrameDecode> frame;
        check(decoder->GetFrame(0, &frame), "Read cover frame");
        UINT w = 0, h = 0;
        check(frame->GetSize(&w, &h), "Read cover dimensions");
        if (!w || !h || w > 32768 || h > 32768) throw std::runtime_error("Invalid cover dimensions");
        const int edge = int((std::min)(w, h));
        WICRect crop{(int(w) - edge) / 2, (int(h) - edge) / 2, edge, edge};
        ComPtr<IWICBitmapClipper> clip;
        check(wic->CreateBitmapClipper(&clip), "Create cover crop");
        check(clip->Initialize(frame.Get(), &crop), "Crop cover");
        ComPtr<IWICBitmapScaler> scaler;
        check(wic->CreateBitmapScaler(&scaler), "Create cover scaler");
        check(scaler->Initialize(clip.Get(), artSize, artSize, WICBitmapInterpolationModeFant), "Scale cover");
        ComPtr<IWICFormatConverter> convert;
        check(wic->CreateFormatConverter(&convert), "Create cover format converter");
        check(convert->Initialize(scaler.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom), "Convert cover");
        Pixels pixels(artSize * artSize);
        check(convert->CopyPixels(nullptr, artSize * 4, UINT(pixels.size() * 4), reinterpret_cast<BYTE*>(pixels.data())), "Read cover pixels");
        for (auto& p : pixels) p |= 0xff000000;
        return pixels;
    }
    // Vibrant accent extraction: 24-bucket HSV hue histogram weighted by saturation^2 and mid-brightness so
    // album covers yield a rich, legible UI accent instead of washed-out average grey. Monochrome art falls
    // back to ViceWave pink (#FF84BA).
    static D2D1_COLOR_F extractAccent(const Pixels& pixels) {
        constexpr int kBuckets = 24;
        double wSum[kBuckets]{}, rSum[kBuckets]{}, gSum[kBuckets]{}, bSum[kBuckets]{};
        for (int y = 0; y < artSize; y += 2) {
            for (int x = 0; x < artSize; x += 2) {
                const uint32_t p = pixels[size_t(y) * artSize + x];
                const float r = float((p >> 16) & 255) / 255.f;
                const float g = float((p >> 8) & 255) / 255.f;
                const float b = float(p & 255) / 255.f;
                const float mx = (std::max)({r, g, b});
                const float mn = (std::min)({r, g, b});
                const float d = mx - mn;
                if (mx < 0.14f || d < 0.04f) continue;
                const float s = d / mx;
                if (s < 0.16f || (mx > 0.96f && s < 0.25f)) continue;
                float h = 0.f;
                if (mx == r) h = std::fmod((g - b) / d + 6.f, 6.f);
                else if (mx == g) h = (b - r) / d + 2.f;
                else h = (r - g) / d + 4.f;
                const int bucket = std::clamp(int(h * (kBuckets / 6.f)), 0, kBuckets - 1);
                const double weight = double(s) * double(s) * (1.0 - std::fabs(double(mx) - 0.58));
                if (weight <= 0.0) continue;
                wSum[bucket] += weight;
                rSum[bucket] += weight * r;
                gSum[bucket] += weight * g;
                bSum[bucket] += weight * b;
            }
        }
        int best = -1;
        double bestScore = 0.0;
        for (int i = 0; i < kBuckets; ++i) {
            const int prev = (i + kBuckets - 1) % kBuckets, next = (i + 1) % kBuckets;
            const double score = wSum[i] + 0.25 * (wSum[prev] + wSum[next]);
            if (score > bestScore) { bestScore = score; best = i; }
        }
        if (best < 0 || bestScore < 6.0) return color(0xff84ba);
        const int prev = (best + kBuckets - 1) % kBuckets, next = (best + 1) % kBuckets;
        const double tw = wSum[best] + 0.25 * (wSum[prev] + wSum[next]);
        float r = float((rSum[best] + 0.25 * (rSum[prev] + rSum[next])) / tw);
        float g = float((gSum[best] + 0.25 * (gSum[prev] + gSum[next])) / tw);
        float b = float((bSum[best] + 0.25 * (bSum[prev] + bSum[next])) / tw);
        // Normalize into a crisp legible UI-accent HSV sweet spot (S in [0.50, 0.88], V in [0.76, 0.96]).
        const float mx = (std::max)({r, g, b}), mn = (std::min)({r, g, b}), d = mx - mn;
        if (d < 0.01f) return color(0xff84ba);
        float h = (mx == r) ? std::fmod((g - b) / d + 6.f, 6.f) : (mx == g) ? ((b - r) / d + 2.f) : ((r - g) / d + 4.f);
        const float s = std::clamp(d / mx, 0.50f, 0.88f);
        const float v = std::clamp(mx * 1.15f, 0.76f, 0.96f);
        const float c = v * s, x = c * (1.f - std::fabs(std::fmod(h, 2.f) - 1.f)), m = v - c;
        float ro = 0, go = 0, bo = 0;
        if (h < 1.f) { ro = c; go = x; }
        else if (h < 2.f) { ro = x; go = c; }
        else if (h < 3.f) { go = c; bo = x; }
        else if (h < 4.f) { go = x; bo = c; }
        else if (h < 5.f) { ro = x; bo = c; }
        else { ro = c; bo = x; }
        return ColorF(unit(ro + m), unit(go + m), unit(bo + m), 1.f);
    }
    static unsigned rgbOf(D2D1_COLOR_F c) {
        const unsigned r = unsigned(std::clamp(std::lround(c.r * 255.f), 0l, 255l));
        const unsigned g = unsigned(std::clamp(std::lround(c.g * 255.f), 0l, 255l));
        const unsigned b = unsigned(std::clamp(std::lround(c.b * 255.f), 0l, 255l));
        return (r << 16) | (g << 8) | b;
    }
    D2D1_COLOR_F liveAccent(float alpha = 1.f) const {
        if (!st.dynamicTheme || !hasTrack) return color(0xff84ba, alpha);
        const auto& t = tracks[current];
        const auto& old = tracks[previous];
        const float blend = old.ready ? unit(trackFx.x) : 1.f;
        D2D1_COLOR_F c = t.accent;
        if (old.ready && blend < .9999f) {
            c.r = mix(old.accent.r, t.accent.r, blend);
            c.g = mix(old.accent.g, t.accent.g, blend);
            c.b = mix(old.accent.b, t.accent.b, blend);
        }
        c.a = alpha;
        return c;
    }
    void prepareArt(Track& t) {
        Pixels pixels;
        for (const std::wstring* path : {&t.art, &st.fallbackArt}) {
            if (path->empty() || !pixels.empty()) continue;
            try { pixels = loadArt(*path); }
            catch (const GraphicsError& e) { if (lostDevice(e.code)) throw; }
            catch (const std::exception&) {}
        }
        if (pixels.empty()) pixels = plainArt();
        const auto props = bitmapProps();
        check(dc->CreateBitmap(SizeU(artSize, artSize), pixels.data(), artSize * 4, props, &t.bitmap), "Cache cover bitmap");
        t.accent = extractAccent(pixels);
        for (auto& p : pixels) {
            const unsigned red = (p >> 16) & 255, green = (p >> 8) & 255, blue = p & 255;
            const unsigned l = (54 * red + 183 * green + 19 * blue) / 256;
            p = 0xff000000u | (l * 0x010101u);
        }
        check(dc->CreateBitmap(SizeU(artSize, artSize), pixels.data(), artSize * 4, props, &t.grey), "Cache grayscale cover");
        const auto cacheProps = bitmapProps(D2D1_BITMAP_OPTIONS_TARGET);
        ComPtr<ID2D1Bitmap1> input;
        check(dc->CreateBitmap(SizeU(144, 80), nullptr, 0, cacheProps, &input), "Create blur input");
        check(dc->CreateBitmap(SizeU(144, 80), nullptr, 0, cacheProps, &t.blur), "Create blurred cover cache");
        dc->SetDpi(96, 96);
        dc->SetTarget(input.Get());
        dc->BeginDraw();
        dc->Clear(color(0));
        dc->DrawBitmap(t.bitmap.Get(), RectF(0, 0, 144, 80), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        check(dc->EndDraw(), "Draw blur input");
        dc->SetTarget(t.blur.Get());
        gaussian->SetInput(0, input.Get());
        dc->BeginDraw();
        dc->Clear(color(0));
        dc->DrawImage(gaussian.Get());
        check(dc->EndDraw(), "Cache Gaussian blur");
        gaussian->SetInput(0, nullptr);
        dc->SetTarget(target.Get());
        dc->SetDpi(96 * scale, 96 * scale);
        const auto brushProps = BitmapBrushProperties1(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_INTERPOLATION_MODE_LINEAR);
        check(dc->CreateBitmapBrush(t.bitmap.Get(), brushProps, &t.artBrush), "Cache cover brush");
        check(dc->CreateBitmapBrush(t.grey.Get(), brushProps, &t.greyBrush), "Cache grayscale brush");
        check(dc->CreateBitmapBrush(t.blur.Get(), brushProps, &t.blurBrush), "Cache blurred image brush");
        t.ready = true;
    }
    void prepare(Track& t, const State& s) {
        t.release();
        t.title = s.title.empty() ? L"Nothing playing" : s.title;
        t.artist = s.artist;
        t.art = s.art;
        t.key = s.title + L"\x1f" + s.artist + L"\x1f" + s.art;
        t.titleLayout = layout(t.title, titleFont.Get(), &t.titleWidth);
        t.artistLayout = layout(t.artist, bodyFont.Get(), &t.artistWidth);
        t.pillLayout = layout(t.artist.empty() ? t.title : t.title + L" \u00b7 " + t.artist, pillFont.Get(), &t.pillWidth);
        prepareArt(t);
    }

    // ---- state from the add-on ----
    void apply(const State& next) {
        const bool first = !hasTrack;
        const std::wstring key = next.title + L"\x1f" + next.artist + L"\x1f" + next.art;
        if ((next.showWheel || next.showSeek) && !buttons[0]) loadButtons();
        if (next.showVolume && !st.showVolume) volumeFill.reset(next.previousVolume);
        volumeFill.target = next.volume;
        volumeFx.target = next.showVolume ? 1.f : 0.f;
        const bool prevShowWheel = st.showWheel;
        const bool prevEdOpen = st.editor.open;
        const int prevEdTab = st.editor.tab;
        const unsigned int prevEdPulse = st.editor.pulseSeq;
        st = next;
        editorEntry.target = st.editor.open ? 1.f : 0.f;
        if (st.editor.open) {
            const int tabCount = (std::max)(1, static_cast<int>(st.editor.tabs.size()));
            const float tabSpan = (editorPanelW - 32.f) / float(tabCount);
            const float targetTabX = 16.f + tabSpan * float(std::clamp(st.editor.tab, 0, tabCount - 1));
            const float targetTabW = tabSpan;
            const bool snap = !prevEdOpen || st.editor.tab != prevEdTab;
            if (!prevEdOpen) {
                editorTabX.reset(targetTabX);
                editorTabW.reset(targetTabW);
                editorTabSlide.reset(0.f);
            } else {
                editorTabX.target = targetTabX;
                editorTabW.target = targetTabW;
                if (st.editor.tab != prevEdTab) {
                    editorTabSlide.reset(st.editor.tab > prevEdTab ? 14.f : -14.f);
                    editorTabSlide.target = 0.f;
                }
            }
            if (st.editor.selected >= 0) {
                if (snap) editorRowY.reset(float(st.editor.selected));
                else editorRowY.target = float(st.editor.selected);
            }
            const size_t n = (std::min)(st.editor.items.size(), editorItemAnim.size());
            for (size_t i = 0; i < n; ++i) {
                const auto& it = st.editor.items[i];
                const float v = it.kind == EditorKind::Toggle ? (it.on ? 1.f : 0.f) : unit(it.fraction);
                if (snap) editorItemAnim[i].reset(v);
                else editorItemAnim[i].target = v;
            }
            if (prevEdOpen && st.editor.tab == prevEdTab && st.editor.pulseSeq != prevEdPulse && st.editor.pulseDir != 0) {
                editorPulse.reset(float(st.editor.pulseDir) * 3.8f);
                editorPulse.target = 0.f;
            }
        }
        if (first || key != tracks[current].key) {
            if (first) {
                prepare(tracks[current], st);
                tracks[previous] = Track{};
                hasTrack = true;
            } else {
                // A cover that finishes downloading after the title arrives: swap the art without a whole transition.
                const bool sameSong = next.title == tracks[current].title && next.artist == tracks[current].artist;
                if (sameSong) {
                    tracks[current].art = next.art;
                    tracks[current].key = key;
                    tracks[current].release();
                    prepareArt(tracks[current]);
                } else {
                    std::swap(current, previous);
                    prepare(tracks[current], st);
                    trackTime = clockNow();
                    trackFx.reset(0); trackFx.target = 1;
                    artPop.reset(.96f); artPop.v = 1.6f; artPop.target = 1;
                }
            }
        }
        const float pause = st.playing ? 0.f : 1.f;
        if (pauseFx.target != pause) { pauseFx.target = pause; buttonPop.reset(.90f); buttonPop.v = 2.1f; buttonPop.target = 1; }
        if (prevShowWheel && !st.showWheel) entry.reset(0.f);
        entry.target = st.show ? 1.f : 0.f;
        morph.target = st.expanded ? 0.f : 1.f;
        viz.target = st.visualizer ? 1.f : 0.f;
        dirty = true;
    }
    double position() const {
        if (st.position < 0) return -1;
        double p = st.position;
        if (st.playing) p += (GetTickCount64() - st.stamp) / 1000.0;
        return st.duration > 0 ? std::min(p, st.duration) : p;
    }

    // ---- drawing (from the demo) ----
    void fill(D2D1_RECT_F r, float radius, D2D1_COLOR_F c) {
        ink->SetColor(c);
        dc->FillRoundedRectangle(rounded(r, radius), ink.Get());
    }
    void image(ID2D1BitmapBrush1* brush, bool blurred, D2D1_RECT_F r, float radius, float opacity) {
        if (opacity <= .0001f || !brush) return;
        brush->SetTransform(Matrix3x2F::Scale((r.right - r.left) / (blurred ? 144.f : 256.f), (r.bottom - r.top) / (blurred ? 80.f : 256.f)) *
                            Matrix3x2F::Translation(r.left, r.top));
        brush->SetOpacity(opacity);
        dc->FillRoundedRectangle(rounded(r, radius), brush);
    }
    struct Scroll { float offset; bool moving; double wake; };
    static Scroll marquee(float natural, float area, double elapsed) {
        const float span = natural - area;
        if (span <= .5f) return {0, false, never};
        const double rest = 1.1, travel = (std::max)(1.1, double(span) / 48), cycle = (rest + travel) * 2;
        const double phase = std::fmod((std::max)(0., elapsed), cycle);
        if (phase < rest) return {0, false, rest - phase};
        if (phase < rest + travel) return {span * float(.5 - .5 * std::cos(pi * (phase - rest) / travel)), true, 0};
        if (phase < 2 * rest + travel) return {span, false, 2 * rest + travel - phase};
        return {span * float(.5 + .5 * std::cos(pi * (phase - 2 * rest - travel) / travel)), true, 0};
    }
    void text(IDWriteTextLayout* l, float x, float y, float a, unsigned rgb = 0xffffff) {
        if (a <= .0001f || !l) return;
        ink->SetColor(color(rgb, a));
        dc->DrawTextLayout(Point2F(x, y), l, ink.Get(), D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
    }
    void scrolling(IDWriteTextLayout* l, float natural, float x, float y, float area, const Masks& mask, float alpha, double age, D2D1_RECT_F clip) {
        if (alpha <= .0001f || !l) return;
        const auto scroll = marquee(natural, area, age);
        if (natural <= area + .5f) { text(l, x, y, alpha); return; }
        auto* gradient = scroll.offset < .05f ? mask.right.Get() : scroll.offset > natural - area - .05f ? mask.left.Get() : mask.both.Get();
        gradient->SetStartPoint(Point2F(x, y));
        gradient->SetEndPoint(Point2F(x + area, y));
        dc->PushLayer(LayerParameters1(clip, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, Matrix3x2F::Identity(), alpha, gradient), textLayer.Get());
        text(l, x - scroll.offset, y, 1);
        dc->PopLayer();
    }
    void controls(float x, float y, float alpha) {
        if (alpha < .001f) return;
        const auto grey = color(0xffffff, .80f * alpha);
        fill(RectF(x - 49, y - 6, x - 46.5f, y + 6), 1, grey);
        fill(RectF(x + 46.5f, y - 6, x + 49, y + 6), 1, grey);
        Matrix3x2F base;
        dc->GetTransform(&base);
        dc->SetTransform(Matrix3x2F::Translation(x - 46, y - 6) * base);
        dc->FillGeometry(prevGeo.Get(), ink.Get());
        dc->SetTransform(Matrix3x2F::Translation(x + 36, y - 6) * base);
        dc->FillGeometry(nextGeo.Get(), ink.Get());
        dc->SetTransform(base);
        const float p = (std::max)(.8f, buttonPop.x);
        fill(RectF(x - 10 * p, y - 10 * p, x + 10 * p, y + 10 * p), 10 * p, color(0xffffff, .94f * alpha));
        const float pause = unit(pauseFx.x);
        fill(RectF(x - 3.5f * p, y - 4 * p, x - 1.1f * p, y + 4 * p), .7f, color(0x15151d, alpha * (1 - pause)));
        fill(RectF(x + 1.1f * p, y - 4 * p, x + 3.5f * p, y + 4 * p), .7f, color(0x15151d, alpha * (1 - pause)));
        ink->SetColor(color(0x15151d, alpha * pause));
        for (int i = 0; i < 7; ++i) {
            const float dx = (i - 3) * p, h = (1 - float(i) / 7) * 4.3f * p;
            dc->DrawLine(Point2F(x + dx, y - h), Point2F(x + dx, y + h), ink.Get(), 1.25f * p);
        }
    }
    void cover(const Track& t, D2D1_RECT_F art, float radius, float opacity) {
        if (opacity < .001f) return;
        image(t.artBrush.Get(), false, art, radius, opacity);
    }
    void loadButtons() {
        for (size_t i = 0; i < buttons.size(); ++i) {
            const HRSRC resource = FindResourceW(self(), MAKEINTRESOURCEW(wheel_panel::iconResource + i),
                MAKEINTRESOURCEW(10));
            if (!resource) continue;
            const auto buffer = static_cast<BYTE*>(LockResource(LoadResource(self(), resource)));
            const DWORD bytes = SizeofResource(self(), resource);
            ComPtr<IWICStream> stream;
            ComPtr<IWICBitmapDecoder> decoder;
            ComPtr<IWICBitmapFrameDecode> frame;
            ComPtr<IWICFormatConverter> converter;
            if (!buffer || !bytes || FAILED(wic->CreateStream(&stream)) ||
                FAILED(stream->InitializeFromMemory(buffer, bytes)) ||
                FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) ||
                FAILED(decoder->GetFrame(0, &frame)) || FAILED(wic->CreateFormatConverter(&converter)) ||
                FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                    nullptr, 0, WICBitmapPaletteTypeCustom))) continue;
            dc->CreateBitmapFromWicBitmap(converter.Get(), nullptr, &buttons[i]);
        }
    }

    void drawWheel() {
        struct Paint {
            Renderer& renderer;
            void surface(float x, float y, float w, float h, float radius) {
                auto bounds = RectF(x, y, x + w, y + h);
                auto& r = renderer;
                r.fill(bounds, radius, color(0x171323, .97f));
                if (y == 0) r.image(r.tracks[r.current].blurBrush.Get(), true, bounds, radius, .80f);
                r.fill(bounds, radius, color(0x100e19, y == 0 ? .68f : .45f));
                r.ink->SetColor(color(0xffffff, .10f));
                r.dc->DrawRoundedRectangle(rounded(RectF(x + .5f, y + .5f, x + w - .5f, y + h - .5f), radius - .5f),
                    r.ink.Get(), 1);
            }
            void box(float x, float y, float w, float h, float radius, unsigned rgb, float alpha) {
                renderer.fill(RectF(x, y, x + w, y + h), radius, color(rgb, alpha));
            }
            void text(const char* line, float x, float y, wheel_panel::Face face, unsigned rgb, float alpha, int align) {
                wchar_t text[256]{};
                const int size = MultiByteToWideChar(CP_UTF8, 0, line, -1, text, std::size(text));
                if (size <= 1) return;
                auto& r = renderer;
                auto* font = face == wheel_panel::Face::Title ? r.titleFont.Get() :
                    face == wheel_panel::Face::Body ? r.bodyFont.Get() :
                    face == wheel_panel::Face::Strong ? r.pillFont.Get() : r.smallFont.Get();
                font->SetTextAlignment(align == 1 ? DWRITE_TEXT_ALIGNMENT_CENTER :
                    align == 2 ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
                const auto clip = RectF(align == 1 ? x - 37 : align == 2 ? x - 68 : x, y,
                    align == 1 ? x + 37 : align == 2 ? x : wheel_panel::width - 10, y + 24);
                r.ink->SetColor(color(rgb, alpha));
                r.dc->DrawText(text, size - 1, font, clip, r.ink.Get(),
                    D2D1_DRAW_TEXT_OPTIONS_NO_SNAP | D2D1_DRAW_TEXT_OPTIONS_CLIP);
                font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            }
            void icon(wheel_panel::Icon icon, float x, float y, float size, float opacity) {
                auto* bitmap = renderer.buttons[static_cast<size_t>(icon) - 1].Get();
                if (bitmap) renderer.dc->DrawBitmap(bitmap, RectF(x, y, x + size, y + size), opacity,
                    D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
            }
        } paint{*this};
        dc->SetTransform(Matrix3x2F::Translation(5, 5));
        wheel_panel::draw(paint, st.wheel);
        dc->SetTransform(Matrix3x2F::Identity());
    }

    HRESULT drawSeek() {
        struct Paint {
            Renderer& renderer;
            void box(float x, float y, float w, float h, float radius, unsigned rgb, float alpha) {
                renderer.fill(RectF(x, y, x + w, y + h), radius, color(rgb, alpha));
            }
            void icon(wheel_panel::Icon icon, float x, float y, float size, float opacity) {
                auto* bitmap = renderer.buttons[static_cast<size_t>(icon) - 1].Get();
                if (bitmap) renderer.dc->DrawBitmap(bitmap, RectF(x, y, x + size, y + size), opacity,
                    D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
            }
            void text(const char* label, float x, float y, int align) {
                wchar_t line[24]{};
                const int size = MultiByteToWideChar(CP_UTF8, 0, label, -1, line, std::size(line));
                if (size <= 1) return;
                auto& r = renderer;
                auto* font = r.pillFont.Get();
                font->SetTextAlignment(align == 2 ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
                const auto bounds = RectF(align == 2 ? x - 56 : x, y, align == 2 ? x : x + 56, y + 23);
                r.ink->SetColor(color(0x0d0915, .95f));
                r.dc->DrawText(line, size - 1, font, RectF(bounds.left + 1, bounds.top + 1,
                    bounds.right + 1, bounds.bottom + 1), r.ink.Get(), D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
                r.ink->SetColor(color(0xf5f2f7, .97f));
                r.dc->DrawText(line, size - 1, font, bounds, r.ink.Get(), D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
                font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            }
        } paint{*this};
        dc->SetTarget(seekBitmap.Get());
        dc->SetDpi(96 * seekScale, 96 * seekScale);
        dc->BeginDraw();
        dc->SetTransform(Matrix3x2F::Identity());
        dc->Clear(ColorF(0, 0.f));
        {   // A dark glass panel behind the strip, like the player card, so it reads over any scene. It grows to hold
            // the volume bar while that shows.
            const float va = unit(volumeFx.x);
            const float top = st.seekMetadata ? 0.f : seek_strip::timelineY - 2;
            const float bottom = mix(seek_strip::timelineY + 33, seek_strip::volumeY + 9, va);
            const auto panel = RectF(1, top + 1, seek_strip::width - 1, bottom);
            for (int i = 4; i >= 0; --i) {   // a soft shadow under it
                const float e = float(i);
                fill(RectF(panel.left - e, panel.top - e + 2, panel.right + e, panel.bottom + e + 2), 14 + e,
                     color(0x090714, .05f));
            }
            fill(panel, 14, color(0x100e19, .74f));
            const auto stripAccent = liveAccent(1.f);
            ink->SetColor(st.dynamicTheme ? ColorF(mix(1.f, stripAccent.r, .45f), mix(1.f, stripAccent.g, .45f), mix(1.f, stripAccent.b, .45f), .22f) : color(0xffffff, .10f));
            dc->DrawRoundedRectangle(rounded(RectF(panel.left + .5f, panel.top + .5f, panel.right - .5f, panel.bottom - .5f), 13.5f),
                ink.Get(), 1);
        }
        if (st.seekMetadata) {
            const auto label = [&](const std::wstring& text, IDWriteTextFormat* font, float y, unsigned rgb) {
                if (text.empty()) return;
                font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                constexpr auto options = D2D1_DRAW_TEXT_OPTIONS_NO_SNAP | D2D1_DRAW_TEXT_OPTIONS_CLIP;
                ink->SetColor(color(0x0d0915, .95f));
                dc->DrawText(text.data(), UINT32(text.size()), font, RectF(5, y + 1, seek_strip::width - 3, y + 22),
                    ink.Get(), options);
                ink->SetColor(color(rgb, 1));
                dc->DrawText(text.data(), UINT32(text.size()), font, RectF(4, y, seek_strip::width - 4, y + 21),
                    ink.Get(), options);
                font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            };
            label(st.title, titleFont.Get(), 2, 0xf5f2f7);
            label(st.artist, bodyFont.Get(), 23, 0xd4ceda);
        }
        const unsigned stripRgb = rgbOf(liveAccent(1.f));
        dc->SetTransform(Matrix3x2F::Translation(0, seek_strip::timelineY));
        seek_strip::draw(paint, position(), st.duration, st.seekPrompts, st.seekDirection, stripRgb);
        dc->SetTransform(Matrix3x2F::Identity());
        if (const float va = unit(volumeFx.x); va > .001f) {   // the receiver volume, as on the card, while it changes
            constexpr float left = 111, right = 281, y = seek_strip::volumeY;
            const float dot = mix(left, right, unit(volumeFill.x));
            fill(RectF(left, y - 1.5f, right, y + 1.5f), 1.5f, color(0xffffff, .24f * va));
            fill(RectF(left, y - 1.5f, dot, y + 1.5f), 1.5f, color(stripRgb, .95f * va));
            fill(RectF(dot - 3.5f, y - 3.5f, dot + 3.5f, y + 3.5f), 3.5f, color(0xffffff, .95f * va));
        }
        const HRESULT result = dc->EndDraw();
        dc->SetTarget(target.Get());
        dc->SetDpi(96 * scale, 96 * scale);
        return result;
    }

    HRESULT drawEditor() {
        dc->SetTarget(editorBitmap.Get());
        dc->SetDpi(96 * editorScale, 96 * editorScale);
        dc->BeginDraw();
        dc->SetTransform(Matrix3x2F::Identity());
        dc->Clear(ColorF(0, 0.f));

        const float e = unit(editorEntry.x);
        if (e > .005f) {
            const float px = editorPad, py = editorPad, pw = editorPanelW, ph = editorPanelH;
            const float slideX = (1.f - e) * -18.f;
            const float sc = 0.968f + 0.032f * e;
            const auto cx = px + pw * .5f, cy = py + ph * .5f;
            dc->SetTransform(Matrix3x2F::Scale(sc, sc, Point2F(cx, cy)) * Matrix3x2F::Translation(slideX, 0.f));
            dc->PushLayer(LayerParameters1(InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                Matrix3x2F::Identity(), e, nullptr), wholeLayer.Get());

            const auto accentBase = (st.dynamicTheme && hasTrack) ? liveAccent(1.f) : color(0xff2e88, 1.f);
            const auto accentSoft = ColorF(mix(1.f, accentBase.r, .72f), mix(1.f, accentBase.g, .72f),
                mix(1.f, accentBase.b, .72f), 1.f);
            const auto panel = RectF(px, py, px + pw, py + ph);

            // Layered soft shadow matching the animated player card
            for (int i = 5; i >= 0; --i) {
                const float ex = float(i) * 2.2f;
                fill(RectF(panel.left - ex, panel.top - ex + 4.f, panel.right + ex, panel.bottom + ex + 4.f),
                    16.f + ex, color(0x06030d, .06f));
            }
            // Frosted twilight obsidian canvas + whisper of live blurred cover art
            fill(panel, 16.f, color(0x0f0918, .92f));
            if (st.dynamicTheme && hasTrack && tracks[current].blurBrush)
                image(tracks[current].blurBrush.Get(), true, panel, 16.f, .16f);
            fill(panel, 16.f, color(0x0d0815, .72f));

            // Subtle ambient accent wash along the top header
            {
                D2D1_GRADIENT_STOP stops[2] = {
                    {0.f, ColorF(accentBase.r, accentBase.g, accentBase.b, .16f)},
                    {1.f, ColorF(accentBase.r, accentBase.g, accentBase.b, 0.f)}
                };
                ComPtr<ID2D1GradientStopCollection> coll;
                ComPtr<ID2D1LinearGradientBrush> grad;
                if (SUCCEEDED(dc->CreateGradientStopCollection(stops, 2, &coll)) &&
                    SUCCEEDED(dc->CreateLinearGradientBrush(
                        LinearGradientBrushProperties(Point2F(px, py), Point2F(px, py + 86.f)), coll.Get(), &grad))) {
                    dc->FillRoundedRectangle(rounded(panel, 16.f), grad.Get());
                }
            }
            // Crisp hairline border
            ink->SetColor(ColorF(mix(1.f, accentBase.r, .28f), mix(1.f, accentBase.g, .28f),
                mix(1.f, accentBase.b, .28f), .18f));
            dc->DrawRoundedRectangle(rounded(RectF(px + .5f, py + .5f, px + pw - .5f, py + ph - .5f), 15.5f),
                ink.Get(), 1.f);

            // Header: circular mini art / sunset orb + ViceWave title + live status
            const auto orb = RectF(px + 18.f, py + 15.f, px + 44.f, py + 41.f);
            if (hasTrack && tracks[current].artBrush) {
                cover(tracks[current], orb, 13.f, .96f);
            } else {
                fill(orb, 13.f, ColorF(accentBase.r, accentBase.g, accentBase.b, .92f));
                fill(RectF(orb.left + 5.f, orb.top + 5.f, orb.right - 5.f, orb.bottom - 5.f), 8.f, color(0xffb549, .55f));
            }
            ink->SetColor(color(0xffffff, .20f));
            dc->DrawRoundedRectangle(rounded(orb, 13.f), ink.Get(), 1.f);

            ink->SetColor(color(0xf6f2fa, .98f));
            titleFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            dc->DrawText(L"ViceWave", 8, titleFont.Get(), RectF(px + 54.f, py + 17.f, px + 210.f, py + 40.f),
                ink.Get(), D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);

            if (!st.editor.subtitle.empty()) {
                const bool isSaved = st.editor.subtitle == L"Saved";
                ink->SetColor(isSaved ? color(0x4be09a, .95f) : color(0xa899b8, .85f));
                smallFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
                dc->DrawText(st.editor.subtitle.data(), UINT32(st.editor.subtitle.size()), smallFont.Get(),
                    RectF(px + 200.f, py + 20.f, px + pw - 18.f, py + 38.f), ink.Get(), D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
                smallFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            }

            // Tab bar with gliding accent pill (and full capsule highlight when tab bar is focused via D-Pad Up)
            const float tabTop = py + 52.f, tabH = 30.f;
            const int tabCount = (std::max)(1, static_cast<int>(st.editor.tabs.size()));
            const float tabSpan = (pw - 32.f) / float(tabCount);
            const bool tabFocused = st.editor.selected < 0;
            if (tabFocused) {
                const auto tabCap = RectF(px + editorTabX.x + 2.f, tabTop + 1.f,
                    px + editorTabX.x + editorTabW.x - 2.f, tabTop + tabH - 2.f);
                fill(tabCap, 8.f, ColorF(accentBase.r, accentBase.g, accentBase.b, .20f));
                ink->SetColor(ColorF(accentBase.r, accentBase.g, accentBase.b, .48f));
                dc->DrawRoundedRectangle(rounded(RectF(tabCap.left + .5f, tabCap.top + .5f,
                    tabCap.right - .5f, tabCap.bottom - .5f), 7.5f), ink.Get(), 1.f);
            }
            pillFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            for (int t = 0; t < tabCount && t < static_cast<int>(st.editor.tabs.size()); ++t) {
                const float tx = px + 16.f + tabSpan * float(t);
                const bool active = t == st.editor.tab;
                ink->SetColor(active ? color(0xf6f2fa, .98f) : color(0xa899b8, .72f));
                dc->DrawText(st.editor.tabs[t].data(), UINT32(st.editor.tabs[t].size()), pillFont.Get(),
                    RectF(tx, tabTop + 4.f, tx + tabSpan, tabTop + tabH), ink.Get(),
                    D2D1_DRAW_TEXT_OPTIONS_NO_SNAP | D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
            pillFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            // Subtle tab divider + gliding glowing underline
            fill(RectF(px + 16.f, tabTop + tabH, px + pw - 16.f, tabTop + tabH + 1.f), .5f, color(0xffffff, .08f));
            const float indL = px + editorTabX.x + 8.f;
            const float indR = px + editorTabX.x + editorTabW.x - 8.f;
            fill(RectF(indL, tabTop + tabH - 1.5f, indR, tabTop + tabH + 1.5f), 1.5f,
                ColorF(accentBase.r, accentBase.g, accentBase.b, .96f));
            fill(RectF(indL + 4.f, tabTop + tabH - 4.f, indR - 4.f, tabTop + tabH + 4.f), 4.f,
                ColorF(accentBase.r, accentBase.g, accentBase.b, .20f));

            // Rows region (clipped, smoothly slid on tab switch)
            const float listTop = tabTop + tabH + 10.f;
            const float rowH = 40.f;
            const float footerY = py + ph - 36.f;
            dc->PushAxisAlignedClip(RectF(px + 8.f, listTop - 2.f, px + pw - 8.f, footerY - 4.f),
                D2D1_ANTIALIAS_MODE_ALIASED);

            // Gliding selection highlight capsule (hidden while tab bar is focused)
            if (!st.editor.items.empty() && !tabFocused) {
                const float selY = listTop + editorRowY.x * rowH;
                const auto selRect = RectF(px + 12.f, selY + 2.f, px + pw - 12.f, selY + rowH - 2.f);
                fill(selRect, 10.f, ColorF(accentBase.r, accentBase.g, accentBase.b, .14f));
                ink->SetColor(ColorF(accentBase.r, accentBase.g, accentBase.b, .34f));
                dc->DrawRoundedRectangle(rounded(RectF(selRect.left + .5f, selRect.top + .5f,
                    selRect.right - .5f, selRect.bottom - .5f), 9.5f), ink.Get(), 1.f);
                // Crisp 3px left accent indicator bar
                fill(RectF(selRect.left + 4.f, selRect.top + 8.f, selRect.left + 7.f, selRect.bottom - 8.f), 1.5f,
                    ColorF(accentSoft.r, accentSoft.g, accentSoft.b, .96f));
            }

            const float contentShift = editorTabSlide.x;
            const size_t count = (std::min)(st.editor.items.size(), editorItemAnim.size());
            for (size_t i = 0; i < count; ++i) {
                const auto& it = st.editor.items[i];
                const bool sel = static_cast<int>(i) == st.editor.selected;
                const float ry = listTop + float(i) * rowH;
                const float lx = px + 24.f + contentShift;
                const float rx = px + pw - 22.f + contentShift;
                const float anim = unit(editorItemAnim[i].x);

                // Row label
                ink->SetColor(sel ? color(0xf6f2fa, .98f) : color(0xc0b3cf, .86f));
                auto* lblFont = sel ? pillFont.Get() : bodyFont.Get();
                lblFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                dc->DrawText(it.label.data(), UINT32(it.label.size()), lblFont,
                    RectF(lx, ry + 11.f, lx + 168.f, ry + rowH - 6.f), ink.Get(),
                    D2D1_DRAW_TEXT_OPTIONS_NO_SNAP | D2D1_DRAW_TEXT_OPTIONS_CLIP);

                if (it.kind == EditorKind::Toggle) {
                    // Animated capsule switch
                    const float swW = 34.f, swH = 18.f;
                    const float swL = rx - swW, swT = ry + (rowH - swH) * .5f;
                    const auto trackCol = ColorF(
                        mix(.24f, accentBase.r, anim),
                        mix(.20f, accentBase.g, anim),
                        mix(.30f, accentBase.b, anim),
                        mix(.68f, .95f, anim));
                    fill(RectF(swL, swT, swL + swW, swT + swH), swH * .5f, trackCol);
                    const float knobD = 14.f;
                    const float knobX = mix(swL + 2.f, swL + swW - knobD - 2.f, anim);
                    const float knobY = swT + 2.f;
                    fill(RectF(knobX, knobY, knobX + knobD, knobY + knobD), knobD * .5f, color(0xffffff, .97f));
                } else if (it.kind == EditorKind::Slider) {
                    // Sleek inline slider track + glowing thumb + right-aligned tabular readout
                    const float valW = 54.f;
                    const float trW = 86.f;
                    const float trR = rx - valW - 8.f;
                    const float trL = trR - trW;
                    const float trY = ry + rowH * .5f;
                    const float fillX = mix(trL, trR, anim);
                    fill(RectF(trL, trY - 2.f, trR, trY + 2.f), 2.f, color(0xffffff, .16f));
                    if (anim > .005f)
                        fill(RectF(trL, trY - 2.f, fillX, trY + 2.f), 2.f,
                            ColorF(accentBase.r, accentBase.g, accentBase.b, .95f));
                    if (sel)
                        fill(RectF(fillX - 8.f, trY - 8.f, fillX + 8.f, trY + 8.f), 8.f,
                            ColorF(accentBase.r, accentBase.g, accentBase.b, .26f));
                    const float rThumb = sel ? 5.2f : 4.2f;
                    fill(RectF(fillX - rThumb, trY - rThumb, fillX + rThumb, trY + rThumb), rThumb,
                        color(0xffffff, sel ? .98f : .88f));

                    ink->SetColor(sel ? color(0xf6f2fa, .96f) : color(0xb2a3c4, .85f));
                    smallFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
                    dc->DrawText(it.value.data(), UINT32(it.value.size()), smallFont.Get(),
                        RectF(rx - valW, ry + 12.f, rx, ry + rowH - 8.f), ink.Get(),
                        D2D1_DRAW_TEXT_OPTIONS_NO_SNAP | D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    smallFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                } else {
                    // Choice value with subtle accent chevrons when selected
                    const float nudge = sel ? editorPulse.x : 0.f;
                    const std::wstring shownVal = sel ? (L"\u2039  " + it.value + L"  \u203a") : it.value;
                    ink->SetColor(sel ? ColorF(accentSoft.r, accentSoft.g, accentSoft.b, .98f) : color(0xb8a8c8, .85f));
                    auto* valFont = sel ? pillFont.Get() : bodyFont.Get();
                    valFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
                    dc->DrawText(shownVal.data(), UINT32(shownVal.size()), valFont,
                        RectF(px + 165.f + nudge, ry + 11.f, rx + nudge, ry + rowH - 6.f), ink.Get(),
                        D2D1_DRAW_TEXT_OPTIONS_NO_SNAP | D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    valFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                }
            }
            dc->PopAxisAlignedClip();

            // Clean footer divider + single shortcut hint line
            fill(RectF(px + 16.f, footerY, px + pw - 16.f, footerY + 1.f), .5f, color(0xffffff, .08f));
            if (!st.editor.hint.empty()) {
                ink->SetColor(color(0x9a8ab0, .86f));
                smallFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                dc->DrawText(st.editor.hint.data(), UINT32(st.editor.hint.size()), smallFont.Get(),
                    RectF(px + 14.f, footerY + 9.f, px + pw - 14.f, py + ph - 6.f), ink.Get(),
                    D2D1_DRAW_TEXT_OPTIONS_NO_SNAP | D2D1_DRAW_TEXT_OPTIONS_CLIP);
                smallFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            }

            dc->PopLayer();
            dc->SetTransform(Matrix3x2F::Identity());
        }

        const HRESULT hr = dc->EndDraw();
        dc->SetTarget(target.Get());
        dc->SetDpi(96 * scale, 96 * scale);
        return hr;
    }

    HRESULT draw(double now) noexcept {
        dc->BeginDraw();
        dc->Clear(ColorF(0, 0.f));
        if (st.showWheel) {
            drawWheel();
            return dc->EndDraw();
        }
        const float in = unit(entry.x), pill = unit(morph.x);
        if (in > .0001f && hasTrack) {
            const float w = mix(360, 250, pill), h = mix(112, 48, pill), r = mix(16, 24, pill);
            // The pill rests where the card was: centred on it, or on its left or right edge (bottom-aligned).
            const int spot = std::clamp(st.shrink, 0, 8);   // 3 x 3 on the big card: top / middle / bottom, left / centre / right
            const float ax = (spot % 3) * .5f, ay = (spot / 3) * .5f;
            const float x = margin + (360 - w) * ax, y = margin + (112 - h) * ay, base = y + h;
            const auto card = RectF(x, y, x + w, base);
            const float sc = mix(.92f, 1, in);
            const float drift = (ax - .5f) * 12.f;
            dc->SetTransform(Matrix3x2F::Scale(sc, sc, Point2F(x + w * ax, y + h * ay)) * Matrix3x2F::Translation(drift * (1 - in), 15 * (1 - in)));
            const bool fade = in < .999f;
            if (fade) dc->PushLayer(LayerParameters1(InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, Matrix3x2F::Identity(), in), wholeLayer.Get());
            for (int i = 10; i >= 0; --i) {
                const float e = float(i) * 1.3f;
                fill(RectF(x - e, y - e + 3, x + w + e, base + e + 3), r + e, color(0x090714, .017f + float(10 - i) * .002f));
            }
            const auto& t = tracks[current];
            const auto& old = tracks[previous];
            const float blend = old.ready ? unit(trackFx.x) : 1.f;
            const auto accentBase = liveAccent(1.f);
            if (st.dynamicTheme) {
                for (int i = 4; i >= 1; --i) {
                    const float e = float(i) * 1.8f;
                    fill(RectF(x - e, y - e, x + w + e, base + e), r + e,
                        ColorF(accentBase.r, accentBase.g, accentBase.b, .030f * float(5 - i) / 4.f));
                }
            }
            if (blend < .9999f) image(old.blurBrush.Get(), true, card, r, 1);
            image(t.blurBrush.Get(), true, card, r, blend);
            fill(card, r, color(0x100e19, .68f));
            const float vizAlpha = unit(viz.x);
            if (vizAlpha > .001f) {
                D2D1_COLOR_F accent = accentBase;
                accent.a = .30f * vizAlpha;
                const float stride = (w - 39) / 16;
                for (size_t i = 0; i < bars.size(); ++i) {
                    const float bx = x + 20 + float(i) * stride;
                    const float bh = 2 + unit(bars[i].x) * (.40f * h - 2);
                    fill(RectF(bx, base - 10 - bh, bx + stride * .58f, base - 10), 2, accent);
                }
            }
            const float coverSide = mix(88, 36, pill);
            const float pop = (artPop.x - 1) * coverSide * .5f;
            const float artX = x + mix(12, 6, pill), artY = y + mix(12, 6, pill);
            const auto art = RectF(artX - pop, artY - pop, artX + coverSide + pop, artY + coverSide + pop);
            const float artR = mix(8, 18, pill);
            if (blend < .9999f) cover(old, art, artR, 1);
            cover(t, art, artR, blend);
            ink->SetColor(st.dynamicTheme ?
                ColorF(mix(1.f, accentBase.r, .55f), mix(1.f, accentBase.g, .55f), mix(1.f, accentBase.b, .55f), .26f) :
                color(0xffffff, .10f));
            dc->DrawRoundedRectangle(rounded(RectF(x + .5f, y + .5f, x + w - .5f, base - .5f), r - .5f), ink.Get(), 1.f);
            const bool outgoing = blend < .5f;
            const Track& title = outgoing ? old : t;
            const float a = outgoing ? 1 - 2 * blend : 2 * blend - 1;
            const float slide = outgoing ? -15.f * (1 - a) : 15.f * (1 - a);
            const float cardAlpha = unit(1 - pill / .4f), pillAlpha = unit((pill - .45f) / .55f);
            const double age = outgoing ? 0 : (std::max)(0., now - trackTime - .30);
            const double pos = position();
            const bool timeline = st.duration > 0 && pos >= 0;
            if (cardAlpha > .01f) {
                const float tx = x + 116;
                const auto clip = RectF(tx, y + 8, x + w - 12, y + 54);
                dc->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_ALIASED);
                scrolling(title.titleLayout.Get(), title.titleWidth, tx, y + 10 + slide, 230, cardMask, a * cardAlpha, age, clip);
                scrolling(title.artistLayout.Get(), title.artistWidth, tx, y + 32 + slide, 230, cardMask, a * cardAlpha * .70f, age, clip);
                dc->PopAxisAlignedClip();
                const float volume = unit(volumeFx.x);
                const float center = x + (116 + w - 14) / 2, row = y + h * .63f;
                controls(center, row, cardAlpha * unit(1 - 2 * volume));
                const float volumeAlpha = cardAlpha * unit(2 * volume - 1);
                if (volumeAlpha > .001f) {
                    const float left = center - 70, right = center + 70;
                    const float dot = mix(left, right, unit(volumeFill.x));
                    fill(RectF(left, row - 2, right, row + 2), 2, color(0xffffff, .24f * volumeAlpha));
                    fill(RectF(left, row - 2, dot, row + 2), 2, ColorF(accentBase.r, accentBase.g, accentBase.b, .95f * volumeAlpha));
                    fill(RectF(dot - 3.5f, row - 3.5f, dot + 3.5f, row + 3.5f), 3.5f, color(0xffffff, .95f * volumeAlpha));
                }
                if (timeline) {
                    const float trackL = x + 142, trackR = x + w - 37, barY = base - 17;
                    const float fraction = unit(float(pos / st.duration));
                    const float fillEnd = mix(trackL, trackR, fraction);
                    fill(RectF(trackL, barY, trackR, barY + 3), 1.5f, color(0xffffff, .22f * cardAlpha));
                    if (fraction > 0) {
                        fill(RectF(trackL, barY, fillEnd, barY + 3), 1.5f,
                            st.dynamicTheme ? ColorF(accentBase.r, accentBase.g, accentBase.b, .94f * cardAlpha) : color(0xffffff, .87f * cardAlpha));
                        if (st.dynamicTheme)
                            fill(RectF(fillEnd - 2.5f, barY - 1.f, fillEnd + 2.5f, barY + 4.f), 2.5f, color(0xffffff, .96f * cardAlpha));
                    }
                    text(timeLayout(int(pos), false), x + 115, barY - 5, cardAlpha * .68f);
                    text(timeLayout(int(st.duration), true), x + w - 34, barY - 5, cardAlpha * .68f);
                }
            }
            if (pillAlpha > .01f) {
                const float tx = x + mix(116, 51, pill), ty = y + (h - 18) / 2;
                const auto clip = RectF(tx, ty - 3, x + w - 13, ty + 21);
                dc->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_ALIASED);
                scrolling(title.pillLayout.Get(), title.pillWidth, tx, ty + slide, 178, pillMask, a * pillAlpha, age, clip);
                dc->PopAxisAlignedClip();
                if (timeline) {
                    const float left = x + 24, right = x + w - 24, barY = base - 2.5f;
                    fill(RectF(left, barY, right, barY + 1), .5f, color(0xffffff, .20f * pillAlpha));
                    fill(RectF(left, barY, mix(left, right, unit(float(pos / st.duration))), barY + 1), .5f,
                        st.dynamicTheme ? ColorF(accentBase.r, accentBase.g, accentBase.b, .95f * pillAlpha) : color(0xffffff, .9f * pillAlpha));
                }
            }
            if (fade) dc->PopLayer();
            dc->SetTransform(Matrix3x2F::Identity());
        }
        return dc->EndDraw();
    }

    // ---- motion ----
    void update(double now) {
        const double real = (std::max)(0., now - lastStep), dt = real > .1 ? 1. / 60 : (std::min)(.05, real);
        lastStep = now;
        morph.step(dt, 265, 30); entry.step(dt, 255, 27); trackFx.step(dt, 205, 30);
        artPop.step(dt, 310, 16); buttonPop.step(dt, 350, 18); pauseFx.step(dt, 280, 29); viz.step(dt, 225, 30);
        volumeFx.step(dt, 400, 40); volumeFill.step(dt, 300, 30);
        editorEntry.step(dt, 275, 28); editorRowY.step(dt, 430, 33);
        editorTabX.step(dt, 390, 31); editorTabW.step(dt, 390, 31);
        editorTabSlide.step(dt, 340, 30); editorPulse.step(dt, 420, 26);
        for (auto& s : editorItemAnim) s.step(dt, 360, 30);
        if (st.visualizer || viz.active() || viz.x > 0) {
            // The bars follow the music's loudness; each bar sways on its own so they read like a spectrum.
            const double t = now - start;
            for (size_t i = 0; i < bars.size(); ++i) {
                const double k = double(i);
                const float shape = unit(float(.55 + .30 * std::sin(t * (3 + k * .17) + k * 1.17) + .15 * std::sin(t * 12.3 + k * .6)));
                bars[i].target = st.playing ? unit(st.level * 1.6f) * shape * (1 - float(i) / 24) : 0;
                bars[i].step(dt, 380, 23);
            }
        }
    }
    bool editorAnimating() const {
        if (editorEntry.active() || editorRowY.active() || editorTabX.active() || editorTabW.active() ||
            editorTabSlide.active() || editorPulse.active()) return true;
        for (const auto& s : editorItemAnim) if (s.active()) return true;
        return false;
    }
    bool onScreen() const { return st.showWheel || (!st.wheelActive && (st.show || entry.active() || entry.x > 0)); }
    std::pair<bool, double> motion(double now) const {
        if (editorShown && editorAnimating()) return {true, never};
        // The volume bar under the seek strip animates on its own, with the card hidden behind the wheel.
        if (seekShown && (volumeFx.active() || (volumeFx.x > .001f && volumeFill.active()))) return {true, never};
        if (st.showWheel) return {false, never};
        if (entry.active()) return {true, never};
        if (!onScreen() || !hasTrack) return {false, never};
        if (morph.active() || trackFx.active() || artPop.active() || buttonPop.active() || pauseFx.active() || viz.active() || volumeFx.active() ||
            (volumeFx.x > .001f && volumeFill.active()) ||
            (st.visualizer && st.playing)) return {true, never};
        const auto& t = tracks[current];
        const double age = (std::max)(0., now - trackTime - .30);
        const auto a = marquee(morph.x > .5f ? t.pillWidth : t.titleWidth, morph.x > .5f ? 178.f : 230.f, age);
        const auto b = morph.x > .5f ? Scroll{0, false, never} : marquee(t.artistWidth, 230, age);
        return {a.moving || b.moving, (std::min)(a.wake, b.wake)};
    }
    void waitUntil(double wake) {
        const double delay = wake - clockNow();
        if (delay <= 0) return;
        HANDLE handles[2] = {g_wake, timer};
        DWORD count = 1;
        if (timer && delay < 3600) {
            LARGE_INTEGER due{};
            due.QuadPart = -static_cast<LONGLONG>((std::max)(1., delay * 10000000));
            if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) count = 2;
        }
        MsgWaitForMultipleObjectsEx(count, handles, count == 2 ? INFINITE : DWORD(std::min(delay * 1000, 1000.)), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }

public:
    ~Renderer() {
        releaseGraphics();
        if (timer) CloseHandle(timer);
        if (editorWindow) DestroyWindow(editorWindow);
        if (seekWindow) DestroyWindow(seekWindow);
        if (hwnd) DestroyWindow(hwnd);
        UnregisterClassW(L"ViceFXCard", self());
    }
    void run() {
        constexpr double period = 1. / 60;
        timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
        start = lastStep = trackTime = clockNow();
        bool graphicsUp = false;
        while (!g_quit) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
            const double now = clockNow();
            State next;
            bool fresh = false;
            try {
                if (!graphicsUp) {
                    if (!game || !IsWindow(game)) game = findGame(nullptr);
                    if (!game) { waitUntil(now + .5); continue; }
                    if (!hwnd) makeWindow();
                    if (!place()) { waitUntil(now + .5); continue; }
                    gpu();
                    typography();
                    graphicsUp = true;
                    say("animated card ready (%ux%u px)", pxW, pxH);
                }
                if (rebuilding) {
                    if (now >= recoverAt) recover();
                    if (rebuilding) { waitUntil(recoverAt); continue; }
                }
                {   // taken only once the window and graphics exist, so the first state is never lost
                    std::lock_guard<std::mutex> guard(g_lock);
                    if (g_hasState) { next = g_pending; g_hasState = false; fresh = true; }
                }
                if (fresh) apply(next);
                if (now >= nextPlace || fresh || (st.showSeek && !seekSwap) || (editorOnScreen() && !editorSwap)) {
                    nextPlace = now + .1;
                    const bool where = place();
                    setShown(where && onScreen() && hasTrack);
                    placeSeek(where);
                    placeEditor(where);
                }
            } catch (const GraphicsError& e) {
                if (graphicsUp && lostDevice(e.code)) { scheduleRecovery(e.code, e.what()); continue; }
                throw;
            }
            if (!shown && !seekShown && !editorShown) { waitUntil(std::min(nextPlace, now + .25)); continue; }
            const auto state = motion(now);
            const double progressAt = st.playing && st.duration > 0 ? lastProgress + .25 : never;
            const double animationAt = state.first ? now : now + state.second;
            const double renderAt = (std::max)(lastFrame + period, dirty ? now : (std::min)(progressAt, animationAt));
            if (now >= renderAt) {
                update(now);
                const HRESULT drawn = shown ? draw(now) : S_OK;
                if (FAILED(drawn)) {
                    if (lostDevice(drawn)) { scheduleRecovery(drawn, "EndDraw"); continue; }
                    say("drawing stopped (0x%08lx)", static_cast<unsigned long>(drawn));
                    return;
                }
                HRESULT hr = (shown && swap) ? swap->Present(0, DXGI_PRESENT_DO_NOT_WAIT) : S_OK;
                if (seekShown && seekSwap && seekBitmap && (SUCCEEDED(hr) || hr == DXGI_ERROR_WAS_STILL_DRAWING)) {
                    const HRESULT result = drawSeek();
                    if (FAILED(result)) hr = result;
                    else {
                        const HRESULT presented = seekSwap->Present(0, DXGI_PRESENT_DO_NOT_WAIT);
                        if (FAILED(presented)) hr = presented;
                    }
                }
                if (editorShown && editorSwap && editorBitmap && (SUCCEEDED(hr) || hr == DXGI_ERROR_WAS_STILL_DRAWING)) {
                    const HRESULT result = drawEditor();
                    if (FAILED(result)) hr = result;
                    else {
                        const HRESULT presented = editorSwap->Present(0, DXGI_PRESENT_DO_NOT_WAIT);
                        if (FAILED(presented)) hr = presented;
                    }
                }
                if (FAILED(hr) && hr != DXGI_ERROR_WAS_STILL_DRAWING) {
                    if (lostDevice(hr)) { scheduleRecovery(hr, "Present"); continue; }
                    say("present stopped (0x%08lx)", static_cast<unsigned long>(hr));
                    return;
                }
                lastFrame = now;
                lastProgress = now;
                dirty = hr == DXGI_ERROR_WAS_STILL_DRAWING;
                // Fully gone: hide the window so the compositor has nothing to blend.
                if (!st.showWheel && !st.show && !entry.active() && entry.x <= 0) setShown(false);
                if (!st.editor.open && !editorEntry.active() && editorEntry.x <= .005f) editorVisibility(false);
            } else {
                waitUntil((std::min)({renderAt, nextPlace}));
            }
        }
    }
};

void threadMain() {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    try {
        Renderer r;
        r.run();
    } catch (const std::exception& e) {
        say("animated card stopped: %s", e.what());
    } catch (...) {
        say("animated card stopped");
    }
    if (SUCCEEDED(co)) CoUninitialize();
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
    try { g_thread = std::thread(threadMain); }
    catch (...) { g_alive = false; return false; }
    return true;
}

void stop() {
    g_quit = true;
    if (g_wake) SetEvent(g_wake);
    if (g_thread.joinable()) g_thread.join();
    if (g_wake) { CloseHandle(g_wake); g_wake = nullptr; }
    g_alive = false;
}

bool running() { return g_alive; }

void update(const State& state) {
    {
        std::lock_guard<std::mutex> guard(g_lock);
        g_pending = state;
        g_hasState = true;
    }
    if (g_wake) SetEvent(g_wake);
}

std::vector<std::string> takeLog() {
    std::lock_guard<std::mutex> guard(g_logLock);
    std::vector<std::string> out;
    out.swap(g_log);
    return out;
}

}  // namespace vicefx
