#pragma once
#include <windows.h>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <vector>

namespace rg {
namespace fs = std::filesystem;
struct Failed : std::runtime_error { using runtime_error::runtime_error; };
struct Canceled {};
void checkpoint(std::stop_token stop);

struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    Handle() = default;
    explicit Handle(HANDLE handle) : value(handle) {}
    ~Handle();
    Handle(Handle&& other) noexcept;
    Handle& operator=(Handle&& other) noexcept;
    explicit operator bool() const { return value != INVALID_HANDLE_VALUE; }
};

enum class Entry { file, directory, missing, blocked };
struct Opened {
    Entry type = Entry::blocked;
    Handle handle;
    std::vector<Handle> ancestors;
};

std::optional<fs::path> local_path(const fs::path& path);
bool within(const fs::path& root, const fs::path& path);
std::wstring extended(const fs::path& path);
Opened open(const fs::path& path);
Handle open_watch_directory(const fs::path& path);
Opened child(HANDLE parent, std::wstring_view name);
struct DirectoryAlias { fs::path target; std::string digest; unsigned long long bytes; };
// Read the symlink object itself; never open its target through the link.
std::optional<DirectoryAlias> directory_alias(HANDLE parent, std::wstring_view name, const fs::path& directory);
void remove_state_file(HANDLE parent, std::wstring_view name);
bool entries(HANDLE directory, std::stop_token stop,
             const std::function<bool(std::wstring_view, DWORD)>& visit);
bool valid_remote_free_name(std::wstring_view name);

std::string utf8(std::wstring_view text);
std::wstring wide(std::string_view text);
std::wstring safe_display(std::wstring_view text);
std::string lower(std::string_view text);
std::string_view trim(std::string_view text);
std::string read_small(HANDLE source, size_t limit);
std::string sha256(std::string_view text);
struct Content {
    std::string digest, blob, text;
    unsigned long long bytes = 0;
    bool text_available = false;
    bool encoding_failed = false;
};
Content inspect(HANDLE source, bool git_blob, std::stop_token stop, bool python = false);
Content inspect_blob(std::string bytes, bool python = false);
fs::path executable_directory();
}
