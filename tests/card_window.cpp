// The animated card in a window of its own, without the game: it must show up on screen (card, wheel panel, seek strip and
// Standalone's editor) and never call Present, which ViceHook hooks for the whole process and takes for the game's frame.
//   cl /std:c++17 /EHsc /utf-8 /I..\src /I..\src\library /I..\src\screen card_window.cpp ..\src\screen\vicefx.cpp ...
// card_window.exe [folder for the pictures]
#define NOMINMAX
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include "../src/screen/vicefx.h"
#pragma comment(lib, "d3d11.lib")

using Microsoft::WRL::ComPtr;
static int failures = 0;
static void check(bool ok, const char* what) { printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }

static std::atomic<int> presents{0};
static HRESULT STDMETHODCALLTYPE countPresent(IDXGISwapChain*, UINT, UINT) { ++presents; return S_OK; }
static HRESULT STDMETHODCALLTYPE countPresent1(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*) { ++presents; return S_OK; }
static void slot(void** table, int i, void* to) {
    DWORD old;
    VirtualProtect(table + i, sizeof(void*), PAGE_READWRITE, &old);
    table[i] = to;
    VirtualProtect(table + i, sizeof(void*), old, &old);
}
static void hookPresent() {
    ComPtr<ID3D11Device> device;
    D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, nullptr);
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    if (!device || FAILED(device.As(&dxgi)) || FAILED(dxgi->GetAdapter(&adapter)) || FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return;
    DXGI_SWAP_CHAIN_DESC1 d{};
    d.Width = d.Height = 8; d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; d.SampleDesc.Count = 1; d.BufferCount = 2;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; d.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    ComPtr<IDXGISwapChain1> chain;
    if (FAILED(factory->CreateSwapChainForComposition(device.Get(), &d, nullptr, &chain))) return;
    void** table = *reinterpret_cast<void***>(chain.Get());
    slot(table, 8, reinterpret_cast<void*>(&countPresent));
    slot(table, 22, reinterpret_cast<void*>(&countPresent1));
    chain->Present(0, 0);
    check(presents == 1, "every Present in this process is seen");
    presents = 0;
}

static HWND window;
static void wait(int ms) {
    for (const auto end = GetTickCount64() + ms; GetTickCount64() < end;) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        Sleep(5);
    }
}
// How many pixels of the window are not its own plain background.
static int drawnOn(const char* folder, const char* name) {
    RECT r;
    GetClientRect(window, &r);
    POINT at{};
    ClientToScreen(window, &at);
    HDC screen = GetDC(nullptr), mem = CreateCompatibleDC(screen);
    BITMAPINFO info{{sizeof(BITMAPINFOHEADER), r.right, -r.bottom, 1, 32, BI_RGB}};
    DWORD* px = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&px), nullptr, 0);
    SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, r.right, r.bottom, screen, at.x, at.y, SRCCOPY | CAPTUREBLT);
    int n = 0;
    for (int i = 0; i < r.right * r.bottom; ++i) n += (px[i] & 0xFFFFFF) != 0x406080;
    if (folder) {
        const std::string path = std::string(folder) + "\\card-" + name + ".bmp";
        if (FILE* f = nullptr; !fopen_s(&f, path.c_str(), "wb")) {
            const DWORD size = r.right * r.bottom * 4;
            BITMAPFILEHEADER h{0x4D42, DWORD(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)) + size, 0, 0, sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
            fwrite(&h, sizeof h, 1, f); fwrite(&info.bmiHeader, sizeof(BITMAPINFOHEADER), 1, f); fwrite(px, size, 1, f);
            fclose(f);
        }
    }
    DeleteDC(mem); DeleteObject(bmp); ReleaseDC(nullptr, screen);
    return n;
}

int main(int argc, char** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const char* folder = argc > 1 ? argv[1] : nullptr;
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"sgaWindowClass";
    wc.hbrBackground = CreateSolidBrush(RGB(0x40, 0x60, 0x80));
    RegisterClassW(&wc);
    window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST, wc.lpszClassName, L"ViceWave card test", WS_POPUP, 60, 60, 1280, 720, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(window, SW_SHOWNOACTIVATE);
    wait(300);
    hookPresent();
    check(drawnOn(nullptr, "") == 0, "the window starts empty");

    vicefx::State s;
    s.show = s.playing = s.visualizer = true;
    s.title = L"A song"; s.artist = L"Somebody";
    s.position = 30; s.duration = 200; s.level = .6f;
    s.cardX = 2; s.cardY = 75;
    s.stamp = GetTickCount64();
    check(vicefx::start(), "started");
    vicefx::update(s);
    wait(1500);
    const int card = drawnOn(folder, "card");
    check(card > 10000, "the card is on screen");
    s.size = 140;
    vicefx::update(s);
    wait(800);
    check(drawnOn(folder, "bigger") > card * 3 / 2, "and larger with another Card Size");
    s.showSeek = s.seekMetadata = true;
    s.seekY = 30;
    s.editor.open = true;
    s.editor.tabs = {L"Player", L"Lyrics"};
    s.editor.items = {{L"Volume", L"80%", vicefx::EditorKind::Slider, false, .8f}, {L"Synced Lyrics", L"On", vicefx::EditorKind::Toggle, true, 0}};
    vicefx::update(s);
    wait(1200);
    const int all = drawnOn(folder, "editor");
    check(all > card * 3, "the seek strip and the editor too");
    s.editor.items.clear();
    for (int i = 1; i <= 10; ++i) s.editor.items.push_back({L"Row " + std::to_wstring(i), L"On", vicefx::EditorKind::Toggle, true, 0});
    s.editor.selected = 0; vicefx::update(s); wait(700); drawnOn(folder, "editor-top");
    for (int i = 1; i < 10; ++i) { s.editor.selected = i; vicefx::update(s); wait(60); }
    wait(900); drawnOn(folder, "editor-last");
    s.show = s.showSeek = s.editor.open = false;
    vicefx::update(s);
    wait(2500);
    check(drawnOn(folder, "gone") == 0, "all of it goes away");
    s.show = true;
    vicefx::update(s);
    wait(1200);
    check(drawnOn(folder, "again") > card, "and comes back");
    check(vicefx::running(), "still running");
    check(presents == 0, "Present was never called");
    vicefx::stop();
    for (const auto& line : vicefx::takeLog()) printf("        %s\n", line.c_str());
    wait(200);
    check(drawnOn(nullptr, "") == 0, "nothing stays behind");
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
