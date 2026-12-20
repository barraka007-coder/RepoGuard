#include "watch.hpp"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <utility>

namespace rg {
namespace {
bool directory_metadata(HANDLE root, std::wstring_view name) {
    Opened directory;
    // Notification paths are relative to the already validated watch handle.
    // Open each component without following reparse points.
    for (unsigned depth = 0; depth < 80; ++depth) {
        const auto separator = name.find(L'\\');
        auto next = child(directory.handle ? directory.handle.value : root, name.substr(0, separator));
        if (next.type != Entry::directory) return false;
        if (separator == name.npos) return true;
        name.remove_prefix(separator + 1);
        directory = std::move(next);
    }
    return false;
}
}
DirectoryWatch::DirectoryWatch(const fs::path& path, HWND window, UINT message, WPARAM token,
                               std::vector<std::wstring> filter)
    : window_(window), message_(message), token_(token), filter_(std::move(filter)) {
    directory_ = open_watch_directory(path);
    if (!directory_) throw Failed("watch directory");
    io_ = CreateThreadpoolIo(directory_.value, completed, this, nullptr);
    if (!io_) throw Failed("watch I/O");
    std::lock_guard lock(mutex_);
    if (arm() != ERROR_SUCCESS) {
        CloseThreadpoolIo(io_);
        throw Failed("watch driver");
    }
}

DWORD DirectoryWatch::arm() noexcept {
    operation_ = {};
    StartThreadpoolIo(io_);
    constexpr DWORD filter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                             FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE |
                             FILE_NOTIFY_CHANGE_ATTRIBUTES | FILE_NOTIFY_CHANGE_SECURITY;
    if (ReadDirectoryChangesW(directory_.value, buffer_.data(), static_cast<DWORD>(buffer_.size()),
                              TRUE, filter, nullptr, &operation_, nullptr))
        return ERROR_SUCCESS;
    const auto error = GetLastError();
    if (error == ERROR_IO_PENDING) return ERROR_SUCCESS;
    CancelThreadpoolIo(io_);
    return error;
}

void CALLBACK DirectoryWatch::completed(PTP_CALLBACK_INSTANCE, PVOID context, PVOID,
                                        ULONG status, ULONG_PTR bytes, PTP_IO) noexcept {
    static_cast<DirectoryWatch*>(context)->complete(status, bytes);
}

void DirectoryWatch::complete(DWORD status, ULONG_PTR bytes) noexcept {
    std::lock_guard lock(mutex_);
    if (closing_) return;

    WatchEvent event{WatchNotice::stopped};
    bool relevant = false;
    if (status == ERROR_SUCCESS || status == ERROR_NOTIFY_ENUM_DIR) {
        event.type = WatchNotice::overflow;
        constexpr size_t header_size = offsetof(FILE_NOTIFY_INFORMATION, FileName);
        if (status == ERROR_SUCCESS && bytes >= header_size && bytes <= buffer_.size()) {
            for (size_t offset = 0; offset + header_size <= bytes;) {
                DWORD next{}, action{}, name_bytes{};
                std::memcpy(&next, buffer_.data() + offset, sizeof next);
                std::memcpy(&action, buffer_.data() + offset + offsetof(FILE_NOTIFY_INFORMATION, Action), sizeof action);
                std::memcpy(&name_bytes, buffer_.data() + offset + offsetof(FILE_NOTIFY_INFORMATION, FileNameLength),
                            sizeof name_bytes);
                if (!name_bytes || name_bytes % sizeof(wchar_t) || name_bytes > bytes - offset - header_size ||
                    (next && (next % alignof(DWORD) || next < header_size + name_bytes ||
                              next > bytes - offset - header_size))) {
                    event.type = WatchNotice::overflow;
                    break;
                }
                std::wstring_view name(reinterpret_cast<const wchar_t*>(buffer_.data() + offset + header_size),
                                       name_bytes / sizeof(wchar_t));
                auto related = [&](std::wstring_view value) {
                    const auto length = std::min(value.size(), name.size());
                    if (CompareStringOrdinal(value.data(), static_cast<int>(length), name.data(),
                                             static_cast<int>(length), TRUE) != CSTR_EQUAL) return false;
                    return value.size() == name.size() || (value.size() < name.size() ?
                        name[length] == L'\\' : value[length] == L'\\');
                };
                if ((filter_.empty() || std::ranges::any_of(filter_, related)) &&
                    !(action == FILE_ACTION_MODIFIED && directory_metadata(directory_.value, name))) {
                    relevant = true;
                    event.length = std::min(name.size(), event.name.size());
                    event.truncated = name.size() > event.length;
                    std::copy_n(name.begin(), event.length, event.name.begin());
                }
                event.type = WatchNotice::changed;
                if (!next) break;
                offset += next;
            }
        }
        auto next = arm();
        if (next == ERROR_NOTIFY_ENUM_DIR) {
            event.type = WatchNotice::overflow;
            next = arm();
        }
        if (next != ERROR_SUCCESS) event.type = WatchNotice::stopped;
    }
    if (event.type == WatchNotice::stopped) healthy_ = false;
    settled_.notify_all();
    if (event.type == WatchNotice::changed && !relevant) return;
    ++revision_;
    if (!notice_ || event.type >= notice_->type) notice_ = event;
    if (!posted_) posted_ = PostMessageW(window_, message_, token_, 0) != FALSE;
}

std::optional<WatchEvent> DirectoryWatch::take() {
    std::lock_guard lock(mutex_);
    posted_ = false;
    return std::exchange(notice_, std::nullopt);
}

std::optional<uint64_t> DirectoryWatch::revision() {
    std::unique_lock lock(mutex_);
    // If the kernel has finished a read, let the callback classify the
    // notification before accepting a revision. The wait is event driven.
    const auto classified = [&] { return !healthy_ || !HasOverlappedIoCompleted(&operation_); };
    if (!classified()) settled_.wait_for(lock, std::chrono::milliseconds(12), classified);
    if (!healthy_ || !classified()) return {};
    return revision_;
}

DirectoryWatch::~DirectoryWatch() {
    {
        std::lock_guard lock(mutex_);
        closing_ = true;
        CancelIoEx(directory_.value, &operation_);
    }
    WaitForThreadpoolIoCallbacks(io_, FALSE);
    CloseThreadpoolIo(io_);
}
}
