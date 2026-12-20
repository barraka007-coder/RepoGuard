#pragma once
#include "files.hpp"
#include <array>
#include <mutex>
#include <condition_variable>

namespace rg {
enum class WatchNotice { changed, overflow, stopped };
struct WatchEvent {
    WatchNotice type = WatchNotice::changed;
    std::array<wchar_t, 240> name{};
    size_t length = 0;
    bool truncated = false;
};

// One asynchronous directory request, with at most one unread window notification.
class DirectoryWatch {
    HWND window_;
    UINT message_;
    WPARAM token_;
    Handle directory_;
    PTP_IO io_ = nullptr;
    OVERLAPPED operation_{};
    alignas(DWORD) std::array<unsigned char, 16 * 1024> buffer_{};
    std::mutex mutex_;
    std::condition_variable settled_;
    std::optional<WatchEvent> notice_;
    std::vector<std::wstring> filter_;
    uint64_t revision_ = 0;
    bool posted_ = false, closing_ = false, healthy_ = true;

    DWORD arm() noexcept;
    void complete(DWORD status, ULONG_PTR bytes) noexcept;
    static void CALLBACK completed(PTP_CALLBACK_INSTANCE, PVOID context, PVOID,
                                   ULONG status, ULONG_PTR bytes, PTP_IO) noexcept;
public:
    DirectoryWatch(const fs::path& path, HWND window, UINT message, WPARAM token,
                   std::vector<std::wstring> filter = {});
    ~DirectoryWatch();
    DirectoryWatch(const DirectoryWatch&) = delete;
    DirectoryWatch& operator=(const DirectoryWatch&) = delete;
    std::optional<WatchEvent> take();
    std::optional<uint64_t> revision();
};
}
