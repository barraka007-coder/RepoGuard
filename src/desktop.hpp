#pragma once
#include "files.hpp"
#include <shellapi.h>

namespace rg {
bool login_startup();
void set_login_startup(bool enabled);
void remove_user_data();

enum class TrayAction { open = 410, quit };
class Tray {
    NOTIFYICONDATAW data_{};
    bool visible_ = false;
public:
    Tray() = default;
    ~Tray();
    Tray(const Tray&) = delete;
    void configure(HWND, UINT);
    bool show();
    void explorer_restarted();
    void hide();
    void alert(std::wstring_view caption, std::wstring_view body);
    UINT menu(const wchar_t* open, const wchar_t* quit);
};
}
