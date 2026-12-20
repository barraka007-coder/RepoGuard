#include <windows.h>
#include <shellapi.h>
#include <filesystem>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 2;
    const auto path = argc == 3 && std::wstring_view(argv[1]) == L"--cd" ?
        std::filesystem::path(argv[2]) : std::filesystem::path{};
    LocalFree(argv);
    if (!path.is_absolute() || std::filesystem::current_path() == path) return 2;
    HANDLE marker = CreateFileW((path / L"guard-stub-observed.txt").c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                                nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (marker == INVALID_HANDLE_VALUE) return 3;
    constexpr char bytes[] = "Guarded Launch synthetic test fixture\n";
    DWORD count{};
    const auto ok = WriteFile(marker, bytes, sizeof(bytes) - 1, &count, nullptr);
    CloseHandle(marker);
    wchar_t stay[2]{};
    const bool benchmark = GetEnvironmentVariableW(L"REPOGUARD_FIXTURE_STAY", stay, 2) == 1 && stay[0] == L'1';
    Sleep(benchmark ? 12000 : 180);
    return ok && count == sizeof(bytes) - 1 ? 0 : 4;
}
