#pragma once
#include "files.hpp"

namespace rg {
std::optional<fs::path> choose_local_folder(HWND owner, const fs::path& initial,
                                           const wchar_t* title, const wchar_t* scope_message);
std::optional<fs::path> choose_agent_file(HWND owner, const fs::path& initial,
                                         const wchar_t* title, const wchar_t* scope_message);
}
