#include "desktop.hpp"
#include "github.hpp"
#include <shlobj.h>
#include <algorithm>
#include <memory>

namespace rg {
namespace {
constexpr wchar_t run_key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t run_name[] = L"RepoGuard";
constexpr DWORD tray_version = NOTIFYICON_VERSION_4;

std::wstring own_startup() {
    std::wstring path(32768, L'\0');
    const auto size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!size || size >= path.size()) throw Failed("startup path");
    path.resize(size);
    return L"\"" + path + L"\" --tray";
}
}

bool login_startup() {
    std::wstring value(32768, L'\0');
    DWORD size = static_cast<DWORD>(value.size() * sizeof(wchar_t));
    const auto result = RegGetValueW(HKEY_CURRENT_USER, run_key, run_name, RRF_RT_REG_SZ,
                                     nullptr, value.data(), &size);
    if (result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND) return false;
    if (result != ERROR_SUCCESS) throw Failed("startup read");
    value.resize(size / sizeof(wchar_t));
    if (!value.empty() && value.back() == L'\0') value.pop_back();
    return CompareStringOrdinal(value.c_str(), -1, own_startup().c_str(), -1, TRUE) == CSTR_EQUAL;
}
void set_login_startup(bool enabled) {
    if (!enabled) {
        if (login_startup() && RegDeleteKeyValueW(HKEY_CURRENT_USER, run_key, run_name) != ERROR_SUCCESS)
            throw Failed("startup remove");
        return;
    }
    const auto value = own_startup();
    if (RegSetKeyValueW(HKEY_CURRENT_USER, run_key, run_name, REG_SZ, value.c_str(),
                       static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) != ERROR_SUCCESS)
        throw Failed("startup write");
}

void remove_user_data() {
    PWSTR local = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DONT_VERIFY, nullptr, &local)))
        throw Failed("data folder");
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owned(local, CoTaskMemFree);
    const auto path = local_path(fs::path(owned.get()) / L"RepoGuard");
    if (!path) throw Failed("data folder");
    auto dir = open(*path);
    if (dir.type == Entry::directory) {
        std::vector<std::wstring> known;
        const auto ok = entries(dir.handle.value, {}, [&](std::wstring_view name, DWORD attrs) {
            if (attrs & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) return true;
            if (name == L"agent.tsv" || name == L"guard-history.tsv" || name == L"repositories.tsv" ||
                name == L"watch-list.tsv" ||
                (name.size() == 73 && name.ends_with(L".baseline") && hex_digest(utf8(name.substr(0, 64)), 64)) ||
                (name.size() == 80 && name.ends_with(L".remote-baseline") && hex_digest(utf8(name.substr(0, 64)), 64)))
                known.emplace_back(name);
            return known.size() < 15000;
        });
        if (!ok) throw Failed("data enumeration");
        // Remove only recognized regular files inside the pinned application directory.
        for (const auto& name : known) remove_state_file(dir.handle.value, name);
    } else if (dir.type != Entry::missing) throw Failed("data folder boundary");
    forget_github_token();
}

Tray::~Tray() { hide(); }
void Tray::configure(HWND hwnd, UINT message) {
    data_.cbSize = sizeof data_;
    data_.hWnd = hwnd;
    data_.uID = 1;
    data_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data_.uCallbackMessage = message;
    data_.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(data_.szTip, L"RepoGuard");
}
bool Tray::show() {
    if (visible_) return true;
    if (!Shell_NotifyIconW(NIM_ADD, &data_)) return false;
    data_.uVersion = tray_version;
    Shell_NotifyIconW(NIM_SETVERSION, &data_);
    visible_ = true;
    return true;
}
void Tray::explorer_restarted() {
    if (!visible_) return;
    visible_ = false;
    show();
}
void Tray::hide() {
    if (visible_) Shell_NotifyIconW(NIM_DELETE, &data_);
    visible_ = false;
}
void Tray::alert(std::wstring_view caption, std::wstring_view body) {
    if (!visible_) return;
    auto notice = data_;
    notice.uFlags = NIF_INFO;
    notice.dwInfoFlags = NIIF_WARNING | NIIF_RESPECT_QUIET_TIME;
    wcsncpy_s(notice.szInfoTitle, caption.data(), std::min(caption.size(), std::size(notice.szInfoTitle) - 1));
    wcsncpy_s(notice.szInfo, body.data(), std::min(body.size(), std::size(notice.szInfo) - 1));
    Shell_NotifyIconW(NIM_MODIFY, &notice);
}
UINT Tray::menu(const wchar_t* open, const wchar_t* quit) {
    auto menu = CreatePopupMenu();
    if (!menu) return 0;
    AppendMenuW(menu, MF_STRING, static_cast<UINT>(TrayAction::open), open);
    AppendMenuW(menu, MF_STRING, static_cast<UINT>(TrayAction::quit), quit);
    SetMenuDefaultItem(menu, static_cast<UINT>(TrayAction::open), FALSE);
    POINT cursor{};
    GetCursorPos(&cursor);
    SetForegroundWindow(data_.hWnd);
    const auto chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, cursor.x, cursor.y, 0,
                                       data_.hWnd, nullptr);
    PostMessageW(data_.hWnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
    return static_cast<UINT>(chosen);
}
}
