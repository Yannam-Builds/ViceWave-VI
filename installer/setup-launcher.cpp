#include <windows.h>
#include <shellapi.h>

#include <filesystem>
#include <string>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    std::wstring module(32768, wchar_t{});
    const DWORD length = GetModuleFileNameW(nullptr, module.data(),
        static_cast<DWORD>(module.size()));
    if (!length || length == module.size()) {
        MessageBoxW(nullptr, L"Could not locate the setup folder.",
            L"ViceWave Radio Setup", MB_OK | MB_ICONERROR);
        return 1;
    }
    module.resize(length);

    const auto folder = std::filesystem::path(module).parent_path();
    const auto batch = folder / L"Install-SpotifyRadio.bat";
    if (GetFileAttributesW(batch.c_str()) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(nullptr, L"Extract the entire ZIP and open the launcher from the extracted folder.",
            L"ViceWave Radio Setup", MB_OK | MB_ICONERROR);
        return 1;
    }

    const auto result = ShellExecuteW(nullptr, L"open", batch.c_str(), nullptr,
        folder.c_str(), SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        MessageBoxW(nullptr, L"Windows could not open Install-SpotifyRadio.bat.",
            L"ViceWave Radio Setup", MB_OK | MB_ICONERROR);
        return 1;
    }
    return 0;
}
