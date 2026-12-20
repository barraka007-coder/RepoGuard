#include "prompt.hpp"
#include <array>
#include <cstring>
#include <utility>

namespace rg {
namespace {
constexpr int input_id = 700, remember_id = 701, erase_id = 702;
struct Prompt {
    const wchar_t* title;
    const wchar_t* explanation;
    const wchar_t* accept;
    const wchar_t* cancel;
    const wchar_t* remember;
    const wchar_t* erase;
    std::wstring initial;
    bool password;
    PromptResult result;
    bool accepted = false;
};
INT_PTR CALLBACK dialog(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_INITDIALOG) {
        auto* options = reinterpret_cast<Prompt*>(l);
        SetWindowLongPtrW(hwnd, DWLP_USER, reinterpret_cast<LONG_PTR>(options));
        SetWindowTextW(hwnd, options->title);
        const auto dpi = GetDpiForWindow(hwnd);
        const auto px = [&](int n) { return MulDiv(n, static_cast<int>(dpi), 96); };
        const auto font = SendMessageW(hwnd, WM_GETFONT, 0, 0);
        const auto control = [&](const wchar_t* cls, const wchar_t* caption, int id, DWORD style,
                                 int x, int y, int width, int height, DWORD edge = 0) {
            const auto child = CreateWindowExW(edge, cls, caption, WS_CHILD | WS_VISIBLE | style,
                px(x), px(y), px(width), px(height), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                GetModuleHandleW(nullptr), nullptr);
            SendMessageW(child, WM_SETFONT, font, TRUE);
            return child;
        };
        control(L"STATIC", options->explanation, -1, SS_LEFT, 16, 15, 456, 56);
        auto input = control(L"EDIT", options->initial.c_str(), input_id, WS_TABSTOP | ES_AUTOHSCROLL |
            (options->password ? ES_PASSWORD : 0), 16, 73, 456, 28, WS_EX_CLIENTEDGE);
        SendMessageW(input, EM_SETLIMITTEXT, 512, 0);
        if (options->remember) control(L"BUTTON", options->remember, remember_id, BS_AUTOCHECKBOX | WS_TABSTOP,
                                        16, 112, 440, 26);
        if (options->erase) control(L"BUTTON", options->erase, erase_id, WS_TABSTOP, 16, 151, 185, 30);
        control(L"BUTTON", options->accept, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, 264, 151, 102, 30);
        control(L"BUTTON", options->cancel, IDCANCEL, WS_TABSTOP, 370, 151, 102, 30);
        SendMessageW(hwnd, DM_SETDEFID, IDOK, 0);
        RECT client{0, 0, px(490), px(198)};
        AdjustWindowRectExForDpi(&client, WS_CAPTION | WS_SYSMENU | WS_POPUP, FALSE, WS_EX_DLGMODALFRAME, dpi);
        RECT parent{};
        GetWindowRect(GetParent(hwnd), &parent);
        const auto width = client.right - client.left, height = client.bottom - client.top;
        SetWindowPos(hwnd, nullptr, (parent.right + parent.left - width) / 2, (parent.bottom + parent.top - height) / 2,
                     width, height, SWP_NOZORDER);
        SetFocus(input);
        return FALSE;
    }
    auto* options = reinterpret_cast<Prompt*>(GetWindowLongPtrW(hwnd, DWLP_USER));
    if (msg == WM_COMMAND && options && HIWORD(w) == BN_CLICKED) {
        if (LOWORD(w) == IDCANCEL) {
            SetDlgItemTextW(hwnd, input_id, L"");
            EndDialog(hwnd, IDCANCEL);
            return TRUE;
        }
        if (LOWORD(w) == erase_id) {
            options->accepted = true;
            options->result.remove = true;
            SetDlgItemTextW(hwnd, input_id, L"");
            EndDialog(hwnd, IDOK);
            return TRUE;
        }
        if (LOWORD(w) == IDOK) {
            std::array<wchar_t, 513> value{};
            const auto length = GetDlgItemTextW(hwnd, input_id, value.data(), static_cast<int>(value.size()));
            try {
                options->result.value.assign(value.data(), length);
                options->result.checked = IsDlgButtonChecked(hwnd, remember_id) == BST_CHECKED;
                options->accepted = true;
            } catch (...) {}
            SecureZeroMemory(value.data(), sizeof value);
            SetDlgItemTextW(hwnd, input_id, L"");
            EndDialog(hwnd, IDOK);
            return TRUE;
        }
    }
    return FALSE;
}
}
PromptResult::~PromptResult() { SecureZeroMemory(value.data(), value.size() * sizeof(wchar_t)); }
PromptResult::PromptResult(PromptResult&& other) noexcept
    : value(std::move(other.value)), checked(other.checked), remove(other.remove) {}
PromptResult& PromptResult::operator=(PromptResult&& other) noexcept {
    SecureZeroMemory(value.data(), value.size() * sizeof(wchar_t));
    value = std::move(other.value);
    checked = other.checked;
    remove = other.remove;
    return *this;
}

std::optional<PromptResult> text_prompt(HWND owner, const wchar_t* title, const wchar_t* explanation,
                                       const wchar_t* accept, const wchar_t* cancel, std::wstring initial,
                                       bool password, const wchar_t* remember, const wchar_t* erase) {
    alignas(DWORD) std::array<WORD, 32> data{};
    DLGTEMPLATE layout{};
    layout.style = DS_MODALFRAME | DS_SETFONT | WS_POPUP | WS_CAPTION | WS_SYSMENU;
    layout.cx = 264;
    layout.cy = 116;
    std::memcpy(data.data(), &layout, sizeof layout);
    // Packed DLGTEMPLATE is followed by menu, class, title and font fields.
    constexpr size_t tail = sizeof(DLGTEMPLATE) / sizeof(WORD);
    data[tail + 3] = 9;
    constexpr wchar_t face[] = L"Segoe UI";
    std::memcpy(data.data() + tail + 4, face, sizeof face);
    Prompt config{title, explanation, accept, cancel, remember, erase, std::move(initial), password, {}, false};
    const auto answer = DialogBoxIndirectParamW(GetModuleHandleW(nullptr),
        reinterpret_cast<const DLGTEMPLATE*>(data.data()), owner, dialog, reinterpret_cast<LPARAM>(&config));
    if (answer == -1) throw Failed("settings dialog");
    if (!config.accepted) return {};
    return std::move(config.result);
}
}
