#pragma once
#include "files.hpp"

namespace rg {
struct PromptResult {
    std::wstring value;
    bool checked = false;
    bool remove = false;
    ~PromptResult();
    PromptResult() = default;
    PromptResult(PromptResult&&) noexcept;
    PromptResult& operator=(PromptResult&&) noexcept;
    PromptResult(const PromptResult&) = delete;
};
std::optional<PromptResult> text_prompt(HWND owner, const wchar_t* title, const wchar_t* explanation,
                                       const wchar_t* accept, const wchar_t* cancel, std::wstring initial,
                                       bool password = false, const wchar_t* remember = nullptr,
                                       const wchar_t* erase = nullptr);
}
