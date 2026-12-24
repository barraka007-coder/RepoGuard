#include "files.hpp"
#include "limits.hpp"
#include <bcrypt.h>
#include <winternl.h>
#include <winioctl.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>
#pragma comment(lib, "ntdll.lib")

namespace rg {
namespace {
constexpr NTSTATUS absent_name = static_cast<NTSTATUS>(0xC0000034u);
constexpr NTSTATUS absent_path = static_cast<NTSTATUS>(0xC000003Au);
constexpr NTSTATUS absent_file = static_cast<NTSTATUS>(0xC000000Fu);
constexpr ULONG open_reparse = 0x00200000;
constexpr ULONG synchronous = 0x20;
constexpr ULONG open_existing = 1;
constexpr ULONG directory_only = 0x00000001;
constexpr ULONG file_only = 0x00000040;
constexpr NTSTATUS not_directory = static_cast<NTSTATUS>(0xC0000103u);

Opened checked(Handle handle) {
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle.value, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE |
                                  FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS |
                                  FILE_ATTRIBUTE_RECALL_ON_OPEN))) return {};
    if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        return {Entry::directory, std::move(handle)};
    if (info.nNumberOfLinks != 1 || GetFileType(handle.value) != FILE_TYPE_DISK) return {};
    return {Entry::file, std::move(handle)};
}

size_t length(HANDLE source) {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(source, &size) || size.QuadPart < 0 ||
        static_cast<unsigned long long>(size.QuadPart) > std::numeric_limits<size_t>::max())
        throw Failed("size");
    return static_cast<size_t>(size.QuadPart);
}

class Hash {
    BCRYPT_ALG_HANDLE alg_ = nullptr;
    BCRYPT_HASH_HANDLE hash_ = nullptr;
    std::vector<unsigned char> object_, result_;
public:
    explicit Hash(LPCWSTR algorithm) {
        try {
            if (BCryptOpenAlgorithmProvider(&alg_, algorithm, nullptr, 0) < 0) throw Failed("CNG");
            DWORD size = 0, used = 0;
            if (BCryptGetProperty(alg_, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&size),
                                  sizeof size, &used, 0) < 0) throw Failed("CNG");
            object_.resize(size);
            if (BCryptGetProperty(alg_, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&size),
                                  sizeof size, &used, 0) < 0) throw Failed("CNG");
            result_.resize(size);
            if (BCryptCreateHash(alg_, &hash_, object_.data(), static_cast<ULONG>(object_.size()),
                                 nullptr, 0, 0) < 0) throw Failed("CNG");
        } catch (...) {
            if (alg_) BCryptCloseAlgorithmProvider(alg_, 0);
            throw;
        }
    }
    ~Hash() { BCryptDestroyHash(hash_); BCryptCloseAlgorithmProvider(alg_, 0); }
    Hash(const Hash&) = delete;
    void add(std::string_view data) {
        if (BCryptHashData(hash_, reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())),
                           static_cast<ULONG>(data.size()), 0) < 0) throw Failed("CNG");
    }
    std::string finish() {
        if (BCryptFinishHash(hash_, result_.data(), static_cast<ULONG>(result_.size()), 0) < 0)
            throw Failed("CNG");
        std::string hex;
        for (auto byte : result_) {
            hex += "0123456789abcdef"[byte >> 4];
            hex += "0123456789abcdef"[byte & 15];
        }
        return hex;
    }
};
}

void checkpoint(std::stop_token stop) { if (stop.stop_requested()) throw Canceled{}; }
Handle::~Handle() { if (*this) CloseHandle(value); }
Handle::Handle(Handle&& other) noexcept : value(std::exchange(other.value, INVALID_HANDLE_VALUE)) {}
Handle& Handle::operator=(Handle&& other) noexcept {
    Handle old(std::exchange(value, std::exchange(other.value, INVALID_HANDLE_VALUE)));
    return *this;
}

bool valid_remote_free_name(std::wstring_view name) {
    if (name.empty() || name.size() > 255 || name == L"." || name == L".." ||
        name.back() == L' ' || name.back() == L'.') return false;
    return std::ranges::none_of(name, [](wchar_t c) {
        return c < 32 || std::wstring_view(L"\\/:*?\"<>|").find(c) != std::wstring_view::npos;
    });
}

std::optional<fs::path> local_path(const fs::path& input) {
    auto raw = input.native();
    if (raw.size() < 3 || raw.size() > 32000 ||
        !((raw[0] >= L'A' && raw[0] <= L'Z') || (raw[0] >= L'a' && raw[0] <= L'z')) ||
        raw[1] != L':' || (raw[2] != L'\\' && raw[2] != L'/')) return {};
    if (raw[0] >= L'a' && raw[0] <= L'z') raw[0] -= L'a' - L'A';
    fs::path root(raw.substr(0, 3));
    root.make_preferred();
    fs::path result = root;
    for (const auto& part : fs::path(raw).relative_path()) {
        if (part.empty() || part == L".") continue;
        if (part == L"..") {
            if (result == root) return {};
            result = result.parent_path();
            continue;
        }
        if (!valid_remote_free_name(part.native())) return {};
        result /= part;
    }
    return result;
}

bool within(const fs::path& root, const fs::path& path) {
    auto at = path.begin();
    for (const auto& part : root) {
        if (at == path.end() || part.native() != at->native()) return false;
        ++at;
    }
    return true;
}

std::wstring extended(const fs::path& path) { return L"\\\\?\\" + fs::path(path).make_preferred().native(); }

namespace {
Opened open_child(HANDLE parent, std::wstring_view name, bool watch) {
    if (!valid_remote_free_name(name)) return {};
    UNICODE_STRING string{};
    string.Buffer = const_cast<PWSTR>(name.data());
    string.Length = static_cast<USHORT>(name.size() * sizeof(wchar_t));
    string.MaximumLength = string.Length;
    OBJECT_ATTRIBUTES attributes{};
    InitializeObjectAttributes(&attributes, &string, OBJ_CASE_INSENSITIVE, parent, nullptr);
    IO_STATUS_BLOCK io{};
    HANDLE file = INVALID_HANDLE_VALUE;
    const ACCESS_MASK access = watch ? FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES : FILE_GENERIC_READ;
    const ULONG sharing = FILE_SHARE_READ | FILE_SHARE_WRITE | (watch ? FILE_SHARE_DELETE : 0);
    auto status = NtCreateFile(&file, access, &attributes, &io, nullptr, FILE_ATTRIBUTE_NORMAL,
        sharing, open_existing, open_reparse | directory_only | (watch ? 0 : synchronous), nullptr, 0);
    if (status == not_directory && !watch) {
        status = NtCreateFile(&file, FILE_GENERIC_READ, &attributes, &io, nullptr,
            FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, open_existing,
            open_reparse | synchronous | file_only, nullptr, 0);
    }
    if (status == absent_name || status == absent_path || status == absent_file) return {Entry::missing, {}};
    if (status < 0) return {};
    return checked(Handle(file));
}
}

Opened child(HANDLE parent, std::wstring_view name) { return open_child(parent, name, false); }

std::optional<DirectoryAlias> directory_alias(HANDLE parent, std::wstring_view name, const fs::path& directory) {
    if (!valid_remote_free_name(name)) return {};
    UNICODE_STRING string{};
    string.Buffer = const_cast<PWSTR>(name.data());
    string.Length = static_cast<USHORT>(name.size() * sizeof(wchar_t));
    string.MaximumLength = string.Length;
    OBJECT_ATTRIBUTES attributes{};
    InitializeObjectAttributes(&attributes, &string, OBJ_CASE_INSENSITIVE, parent, nullptr);
    IO_STATUS_BLOCK io{};
    HANDLE raw = INVALID_HANDLE_VALUE;
    if (NtCreateFile(&raw, FILE_GENERIC_READ, &attributes, &io, nullptr, FILE_ATTRIBUTE_NORMAL,
        FILE_SHARE_READ, open_existing, open_reparse | synchronous | directory_only, nullptr, 0) < 0) return {};
    Handle link(raw);
    FILE_ATTRIBUTE_TAG_INFO info{};
    if (!GetFileInformationByHandleEx(link.value, FileAttributeTagInfo, &info, sizeof info) ||
        !(info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) || info.ReparseTag != IO_REPARSE_TAG_SYMLINK ||
        GetFileType(link.value) != FILE_TYPE_DISK) return {};
    std::array<unsigned char, MAXIMUM_REPARSE_DATA_BUFFER_SIZE> buffer{};
    DWORD count = 0;
    if (!DeviceIoControl(link.value, FSCTL_GET_REPARSE_POINT, nullptr, 0, buffer.data(),
                        static_cast<DWORD>(buffer.size()), &count, nullptr) || count < 20) return {};
    const auto word = [&](size_t offset) { WORD value{}; std::memcpy(&value, buffer.data() + offset, 2); return value; };
    DWORD tag{}, flags{};
    std::memcpy(&tag, buffer.data(), 4);
    std::memcpy(&flags, buffer.data() + 16, 4);
    const size_t offset = word(8), length = word(10), available = count - 20;
    const size_t print_offset = word(12), print_length = word(14);
    if (tag != IO_REPARSE_TAG_SYMLINK || word(4) + 8u != count || flags > 1 || !length ||
        (offset | length | print_offset | print_length) % 2 || offset > available || length > available - offset ||
        print_offset > available || print_length > available - print_offset) return {};
    std::wstring target(length / 2, L'\0');
    std::memcpy(target.data(), buffer.data() + 20 + offset, length);
    // Validate UTF-16 and accept only ordinary local DOS targets or relative names.
    (void)utf8(target);
    if (!flags && target.starts_with(L"\\??\\")) target.erase(0, 4);
    const fs::path path(target);
    if (flags && (path.has_root_name() || path.has_root_directory())) return {};
    // Do not collapse dot components: a link encountered before ".." could
    // change the OS resolution. Relative sibling aliases must be one basename.
    if (flags && !valid_remote_free_name(target)) return {};
    for (const auto& part : path.relative_path())
        if (part == L"." || part == L".." || part.empty()) return {};
    const auto normalized = local_path(flags ? directory / path : path);
    if (!normalized) return {};
    return DirectoryAlias{*normalized,
        sha256(std::string_view(reinterpret_cast<const char*>(buffer.data()), count)), count};
}

void remove_state_file(HANDLE parent, std::wstring_view name) {
    if (!valid_remote_free_name(name)) throw Failed("state removal name");
    UNICODE_STRING string{};
    string.Buffer = const_cast<PWSTR>(name.data());
    string.Length = static_cast<USHORT>(name.size() * sizeof(wchar_t));
    string.MaximumLength = string.Length;
    OBJECT_ATTRIBUTES attributes{};
    InitializeObjectAttributes(&attributes, &string, OBJ_CASE_INSENSITIVE, parent, nullptr);
    IO_STATUS_BLOCK io{};
    HANDLE file = INVALID_HANDLE_VALUE;
    const auto status = NtCreateFile(&file, DELETE | FILE_READ_ATTRIBUTES | SYNCHRONIZE, &attributes, &io, nullptr,
        FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, open_existing, open_reparse | synchronous | file_only, nullptr, 0);
    if (status == absent_name || status == absent_path || status == absent_file) return;
    if (status < 0) throw Failed("state file removal open");
    auto opened = checked(Handle(file));
    if (opened.type != Entry::file) throw Failed("state file removal boundary");
    FILE_DISPOSITION_INFO remove{TRUE};
    if (!SetFileInformationByHandle(opened.handle.value, FileDispositionInfo, &remove, sizeof remove))
        throw Failed("state file removal");
}

Handle open_watch_directory(const fs::path& path) {
    const auto normalized = local_path(path);
    if (!normalized || !normalized->has_relative_path()) return {};
    const auto parent = open(normalized->parent_path());
    if (parent.type != Entry::directory) return {};
    auto directory = open_child(parent.handle.value, normalized->filename().native(), true);
    if (directory.type != Entry::directory) return {};
    return std::move(directory.handle);
}

Opened open(const fs::path& path) {
    const auto normalized = local_path(path);
    if (!normalized) return {};
    const auto root = normalized->root_path();
    if (GetDriveTypeW(root.c_str()) != DRIVE_FIXED && GetDriveTypeW(root.c_str()) != DRIVE_REMOVABLE)
        return {};
    Handle volume(CreateFileW(extended(root).c_str(), FILE_GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!volume) return {};
    // DOS aliases such as SUBST may resolve to an arbitrary directory.
    // Verify that the opened handle represents the actual volume root.
    std::wstring volume_path(32768, L'\0');
    const DWORD count = GetFinalPathNameByHandleW(volume.value, volume_path.data(),
        static_cast<DWORD>(volume_path.size()), FILE_NAME_OPENED | VOLUME_NAME_GUID);
    if (!count || count >= volume_path.size()) return {};
    volume_path.resize(count);
    if (!volume_path.starts_with(L"\\\\?\\Volume{") || !volume_path.ends_with(L"}\\") ||
        volume_path.find(L'\\', 11) != volume_path.size() - 1) return {};
    auto current = checked(std::move(volume));
    for (const auto& part : normalized->relative_path()) {
        if (current.type != Entry::directory) return {};
        auto next = child(current.handle.value, part.native());
        if (next.type == Entry::missing || next.type == Entry::blocked) return next;
        next.ancestors = std::move(current.ancestors);
        next.ancestors.push_back(std::move(current.handle));
        current = std::move(next);
    }
    return current;
}

bool entries(HANDLE directory, std::stop_token stop,
             const std::function<bool(std::wstring_view, DWORD)>& visit) {
    struct alignas(FILE_ID_BOTH_DIR_INFO) DirectoryBuffer { std::array<unsigned char, 16384> bytes; };
    const auto backing = std::make_unique<DirectoryBuffer>();
    auto& buffer = backing->bytes;
    auto mode = FileIdBothDirectoryRestartInfo;
    while (true) {
        checkpoint(stop);
        if (!GetFileInformationByHandleEx(directory, mode, buffer.data(), static_cast<DWORD>(buffer.size())))
            return GetLastError() == ERROR_NO_MORE_FILES;
        mode = FileIdBothDirectoryInfo;
        size_t offset = 0;
        while (true) {
            checkpoint(stop);
            constexpr size_t header = offsetof(FILE_ID_BOTH_DIR_INFO, FileName);
            if (offset > buffer.size() - header) return false;
            const auto* entry = reinterpret_cast<const FILE_ID_BOTH_DIR_INFO*>(buffer.data() + offset);
            if (entry->FileNameLength % sizeof(wchar_t) || entry->FileNameLength > buffer.size() - offset - header)
                return false;
            std::wstring_view name(entry->FileName, entry->FileNameLength / sizeof(wchar_t));
            if (name != L"." && name != L".." && !visit(name, entry->FileAttributes)) return false;
            if (!entry->NextEntryOffset) break;
            if (entry->NextEntryOffset < header + entry->FileNameLength ||
                entry->NextEntryOffset > buffer.size() - offset) return false;
            offset += entry->NextEntryOffset;
        }
    }
}

std::string utf8(std::wstring_view input) {
    if (input.empty()) return {};
    const int size = static_cast<int>(input.size());
    const int needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input.data(), size, nullptr, 0, nullptr, nullptr);
    if (!needed) throw Failed("UTF-16");
    std::string result(static_cast<size_t>(needed), '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input.data(), size, result.data(), needed, nullptr, nullptr))
        throw Failed("UTF-16");
    return result;
}

std::wstring wide(std::string_view input) {
    if (input.empty()) return {};
    const int size = static_cast<int>(input.size());
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(), size, nullptr, 0);
    if (!needed) throw Failed("UTF-8");
    std::wstring result(static_cast<size_t>(needed), L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(), size, result.data(), needed))
        throw Failed("UTF-8");
    return result;
}

std::wstring safe_display(std::wstring_view text) {
    std::wstring result(text);
    for (auto& ch : result) {
        if (ch < 32 || (ch >= 0x7f && ch <= 0x9f) || (ch >= 0x200b && ch <= 0x200f) ||
            (ch >= 0x2028 && ch <= 0x202e) || (ch >= 0x2060 && ch <= 0x206f) || ch == 0xfeff) ch = L'�';
    }
    return result;
}

std::string lower(std::string_view text) {
    std::string output(text);
    for (auto& c : output) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return output;
}
std::string_view trim(std::string_view text) {
    constexpr std::string_view space = " \t\r\n";
    const auto start = text.find_first_not_of(space);
    return start == text.npos ? std::string_view{} : text.substr(start, text.find_last_not_of(space) - start + 1);
}

std::string read_small(HANDLE source, size_t limit) {
    const auto size = length(source);
    if (size > limit) throw Failed("size");
    std::string result(size, '\0');
    DWORD actual{};
    if (size && (!ReadFile(source, result.data(), static_cast<DWORD>(size), &actual, nullptr) || actual != size))
        throw Failed("read");
    return result;
}
std::string sha256(std::string_view text) { Hash hash(BCRYPT_SHA256_ALGORITHM); hash.add(text); return hash.finish(); }

namespace {
std::string python_encoding(std::string_view text) {
    // PEP 263 cookie on the first or second comment line. No locale fallback.
    for (unsigned line = 0; line < 2; ++line) {
        const auto end = text.find('\n');
        const auto part = trim(text.substr(0, end));
        if (!part.empty() && !part.starts_with('#')) break;
        auto at = part.find("coding");
        while (at != part.npos) {
            auto value = part.substr(at + 6);
            if (value.starts_with(':') || value.starts_with('=')) {
                value = trim(value.substr(1));
                const auto size = value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.");
                auto name = lower(value.substr(0, size));
                std::ranges::replace(name, '_', '-');
                return name;
            }
            at = part.find("coding", at + 6);
        }
        if (end == text.npos) break;
        text.remove_prefix(end + 1);
    }
    return {};
}
void recognize_text(Content& result, bool python) {
    result.text_available = result.bytes <= limits::text_bytes && result.text.find('\0') == result.text.npos;
    if (result.text_available) {
        const bool bom = result.text.starts_with("\xef\xbb\xbf");
        if (bom) result.text.erase(0, 3);
        const auto encoding = python ? python_encoding(result.text) : std::string{};
        try {
            if (encoding.empty() || encoding == "utf-8" || encoding == "utf8") (void)wide(result.text);
            else {
                if (bom) throw Failed("encoding conflict");
                UINT page = 0;
                if (encoding == "big5" || encoding == "big5-tw" || encoding == "cp950" || encoding == "950") page = 950;
                else if (encoding == "cp1250" || encoding == "windows-1250") page = 1250;
                else if (encoding == "cp1252" || encoding == "windows-1252") page = 1252;
                else if (encoding == "latin-1" || encoding == "latin1" || encoding == "iso-8859-1" ||
                         encoding == "iso8859-1") page = 28591;
                else if (encoding == "ascii" || encoding == "us-ascii") {
                    if (std::ranges::any_of(result.text, [](unsigned char ch) { return ch > 127; }))
                        throw Failed("ASCII source");
                    page = CP_UTF8;
                }
                else throw Failed("unsupported encoding");
                const auto size = static_cast<int>(result.text.size());
                const auto count = MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, result.text.data(), size, nullptr, 0);
                if (!count) throw Failed("source encoding");
                std::wstring decoded(static_cast<size_t>(count), L'\0');
                if (!MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, result.text.data(), size, decoded.data(), count))
                    throw Failed("source encoding");
                auto converted = utf8(decoded);
                if (converted.size() > limits::text_bytes || converted.find('\0') != converted.npos)
                    throw Failed("decoded text bound");
                result.text = std::move(converted);
            }
        } catch (const Failed&) { result.text_available = false; result.encoding_failed = true; }
    }
    if (!result.text_available) result.text.clear();
}
}
Content inspect_blob(std::string bytes, bool python) {
    Content result;
    result.bytes = bytes.size();
    result.digest = sha256(bytes);
    Hash hash(BCRYPT_SHA1_ALGORITHM);
    hash.add("blob " + std::to_string(result.bytes) + '\0');
    hash.add(bytes);
    result.blob = hash.finish();
    if (result.bytes <= limits::text_bytes) result.text = std::move(bytes);
    recognize_text(result, python);
    return result;
}

Content inspect(HANDLE source, bool git_blob, std::stop_token stop, bool python) {
    constexpr size_t text_limit = limits::text_bytes;
    Content result;
    result.bytes = length(source);
    Hash hash(BCRYPT_SHA256_ALGORITHM);
    std::optional<Hash> blob;
    if (git_blob) {
        blob.emplace(BCRYPT_SHA1_ALGORITHM);
        const auto header = "blob " + std::to_string(result.bytes) + '\0';
        blob->add(header);
    }
    if (result.bytes <= text_limit) result.text.reserve(static_cast<size_t>(result.bytes));
    std::array<char, 65536> block{};
    unsigned long long seen = 0;
    for (;;) {
        checkpoint(stop);
        DWORD count = 0;
        if (!ReadFile(source, block.data(), static_cast<DWORD>(block.size()), &count, nullptr))
            throw Failed("read");
        if (!count) break;
        const std::string_view part(block.data(), count);
        hash.add(part);
        if (blob) blob->add(part);
        seen += count;
        if (seen > result.bytes) throw Failed("unstable file");
        if (result.bytes <= text_limit) result.text.append(part);
    }
    if (seen != result.bytes || length(source) != result.bytes) throw Failed("unstable file");
    result.digest = hash.finish();
    if (blob) result.blob = blob->finish();
    recognize_text(result, python);
    return result;
}

fs::path executable_directory() {
    std::wstring path(32768, L'\0');
    const auto size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!size || size >= path.size()) throw Failed("executable path");
    path.resize(size);
    if (path.starts_with(L"\\\\?\\")) path.erase(0, 4);
    return fs::path(path).parent_path();
}
}
