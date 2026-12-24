#include "github.hpp"
#include "limits.hpp"
#include <winhttp.h>
#include <wincred.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <ctime>
#include <cstring>
#include <memory>
#include <utility>

namespace rg {
namespace {
constexpr wchar_t target[] = L"RepoGuard/GitHub/fine-grained";
void wipe(std::wstring& text) noexcept { SecureZeroMemory(text.data(), text.size() * sizeof(wchar_t)); }

struct Internet {
    HINTERNET handle{};
    explicit Internet(HINTERNET value) : handle(value) {
        if (!handle) throw RemoteFailure{RemoteError::network};
    }
    ~Internet() { WinHttpCloseHandle(handle); }
    Internet(const Internet&) = delete;
};
void require(BOOL result) { if (!result) throw RemoteFailure{RemoteError::network}; }

std::wstring header(HINTERNET request, const wchar_t* name) {
    std::array<wchar_t, 4096> value{};
    DWORD size = static_cast<DWORD>(sizeof value);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_CUSTOM, name, value.data(), &size, WINHTTP_NO_HEADER_INDEX)) {
        const auto error = GetLastError();
        if (error == ERROR_INSUFFICIENT_BUFFER) throw RemoteFailure{RemoteError::limit};
        if (error != ERROR_WINHTTP_HEADER_NOT_FOUND) throw RemoteFailure{RemoteError::network};
        return {};
    }
    return std::wstring(value.data(), size / sizeof(wchar_t));
}
uint64_t number(std::wstring_view value) {
    if (value.empty() || value.size() > 19) return 0;
    uint64_t parsed = 0;
    for (wchar_t ch : value) {
        if (ch < L'0' || ch > L'9') return 0;
        parsed = parsed * 10 + static_cast<unsigned>(ch - L'0');
    }
    return parsed;
}

class Transport {
    Internet session_{WinHttpOpen(L"RepoGuard/" RG_VERSION, WINHTTP_ACCESS_TYPE_NO_PROXY,
                                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    Internet connection_{WinHttpConnect(session_.handle, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0)};
    GitHubToken token_;
    struct CacheEntry { std::wstring tag; ApiResponse response; };
    std::map<std::string, CacheEntry, std::less<>> metadata_;
    std::chrono::steady_clock::time_point retry_at_{};

public:
    explicit Transport(GitHubToken token) : token_(std::move(token)) {
        require(WinHttpSetTimeouts(session_.handle, 5000, 8000, 8000, 8000));
    }
    ApiResponse get(std::string_view path, size_t limit, bool raw, std::stop_token stop) {
        checkpoint(stop);
        const auto now = std::chrono::steady_clock::now();
        if (now < retry_at_) {
            ApiResponse halted;
            halted.status = 429;
            halted.rate_limited = true;
            halted.retry_seconds = static_cast<unsigned>(
                std::chrono::ceil<std::chrono::seconds>(retry_at_ - now).count());
            return halted;
        }
        if (!path.starts_with("/repos/") || path.size() > 4096 ||
            std::ranges::any_of(path, [](unsigned char ch) {
                return ch <= 32 || ch >= 127 || ch == '\\' || ch == '#';
            })) throw RemoteFailure{RemoteError::invalid};
        const auto url = wide(path);
        Internet request(WinHttpOpenRequest(connection_.handle, L"GET", url.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
        DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
        require(WinHttpSetOption(request.handle, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof disabled));
        const auto accept = raw ? L"Accept: application/vnd.github.raw+json\r\n" :
                                  L"Accept: application/vnd.github+json\r\n";
        std::wstring headers = std::wstring(accept) + L"X-GitHub-Api-Version: 2026-03-10\r\n";
        const bool cacheable = !raw && limit <= limits::remote_response_bytes;
        const auto cached = cacheable ? metadata_.find(path) : metadata_.end();
        if (cached != metadata_.end()) headers += L"If-None-Match: " + cached->second.tag + L"\r\n";
        require(WinHttpAddRequestHeaders(request.handle, headers.c_str(), static_cast<DWORD>(headers.size()),
                                         WINHTTP_ADDREQ_FLAG_ADD));
        if (!token_.value().empty()) {
            std::wstring authorization(L"Authorization: Bearer ");
            authorization.append(token_.value());
            const auto added = WinHttpAddRequestHeaders(request.handle, authorization.c_str(),
                static_cast<DWORD>(authorization.size()), WINHTTP_ADDREQ_FLAG_ADD);
            wipe(authorization);
            require(added);
        }
        require(WinHttpSendRequest(request.handle, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                  WINHTTP_NO_REQUEST_DATA, 0, 0, 0));
        checkpoint(stop);
        require(WinHttpReceiveResponse(request.handle, nullptr));
        checkpoint(stop);
        ApiResponse result;
        DWORD status = 0, length = sizeof status;
        require(WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                   WINHTTP_HEADER_NAME_BY_INDEX, &status, &length, WINHTTP_NO_HEADER_INDEX));
        result.status = status;
        if (status == 304 && cached != metadata_.end()) return cached->second.response;
        result.next = header(request.handle, L"Link").find(L"rel=\"next\"") != std::wstring::npos;
        const auto retry = number(header(request.handle, L"Retry-After"));
        const bool exhausted = header(request.handle, L"X-RateLimit-Remaining") == L"0";
        result.rate_limited = status == 429 || (status == 403 && (exhausted || retry));
        if (result.rate_limited) {
            const auto reset = number(header(request.handle, L"X-RateLimit-Reset"));
            const auto utc = static_cast<uint64_t>(std::time(nullptr));
            const auto seconds = std::max(retry, reset > utc && exhausted ? reset - utc : uint64_t{0});
            result.retry_seconds = static_cast<unsigned>(std::clamp<uint64_t>(seconds ? seconds : 60, 1, 86400));
            retry_at_ = std::chrono::steady_clock::now() + std::chrono::seconds(result.retry_seconds);
        }
        if (status != 200) return result;
        const auto declared = number(header(request.handle, L"Content-Length"));
        if (declared > limit) throw RemoteFailure{RemoteError::limit};
        result.body.reserve(static_cast<size_t>(declared));
        std::array<char, 32768> buffer{};
        for (;;) {
            checkpoint(stop);
            DWORD count{};
            require(WinHttpReadData(request.handle, buffer.data(), static_cast<DWORD>(buffer.size()), &count));
            if (!count) break;
            if (count > limit - result.body.size()) throw RemoteFailure{RemoteError::limit};
            result.body.append(buffer.data(), count);
        }
        if (declared && result.body.size() != declared) throw RemoteFailure{RemoteError::invalid};
        if (cacheable) {
            const auto tag = header(request.handle, L"ETag");
            if (!tag.empty() && tag.size() < 512 && tag.find_first_of(L"\r\n") == tag.npos) {
                if (metadata_.size() >= 12) metadata_.erase(metadata_.begin());
                metadata_.insert_or_assign(std::string(path), CacheEntry{tag, result});
            }
        }
        return result;
    }
};
}

GitHubToken::GitHubToken(std::wstring_view value) {
    if (!value.empty() && (!value.starts_with(L"github_pat_") || value.size() < 20 || value.size() > 512 ||
        std::ranges::any_of(value, [](wchar_t ch) {
            return !(ch >= L'a' && ch <= L'z') && !(ch >= L'A' && ch <= L'Z') &&
                   !(ch >= L'0' && ch <= L'9') && ch != L'_';
        }))) throw Failed("fine-grained GitHub token required");
    value_.assign(value);
}
GitHubToken::~GitHubToken() { wipe(value_); }
GitHubToken::GitHubToken(GitHubToken&& other) noexcept : value_(std::move(other.value_)) {}
GitHubToken& GitHubToken::operator=(GitHubToken&& other) noexcept {
    wipe(value_);
    value_ = std::move(other.value_);
    return *this;
}

GitHubToken stored_github_token() {
    PCREDENTIALW raw = nullptr;
    if (!CredReadW(target, CRED_TYPE_GENERIC, 0, &raw)) {
        if (GetLastError() == ERROR_NOT_FOUND) return {};
        throw Failed("credential manager read");
    }
    const auto release = [](CREDENTIALW* credential) {
        if (credential->CredentialBlob)
            SecureZeroMemory(credential->CredentialBlob, credential->CredentialBlobSize);
        CredFree(credential);
    };
    const std::unique_ptr<CREDENTIALW, decltype(release)> credential(raw, release);
    const auto size = raw->CredentialBlobSize;
    if (!size || size > 1024 || size % sizeof(wchar_t) || !raw->CredentialBlob)
        throw Failed("credential manager data");
    std::wstring token(size / sizeof(wchar_t), L'\0');
    std::memcpy(token.data(), raw->CredentialBlob, size);
    try {
        GitHubToken result(token);
        wipe(token);
        return result;
    } catch (...) { wipe(token); throw; }
}

void remember_github_token(const GitHubToken& token) {
    if (token.value().empty()) throw Failed("empty token");
    CREDENTIALW item{};
    item.Type = CRED_TYPE_GENERIC;
    item.TargetName = const_cast<LPWSTR>(target);
    item.CredentialBlobSize = static_cast<DWORD>(token.value().size() * sizeof(wchar_t));
    item.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<wchar_t*>(token.value().data()));
    item.Persist = CRED_PERSIST_LOCAL_MACHINE;
    if (!CredWriteW(&item, 0)) throw Failed("credential manager write");
}

void forget_github_token() {
    if (!CredDeleteW(target, CRED_TYPE_GENERIC, 0) && GetLastError() != ERROR_NOT_FOUND)
        throw Failed("credential manager remove");
}

GitHubGet github_transport(GitHubToken token) {
    const auto transport = std::make_shared<Transport>(std::move(token));
    return [transport](std::string_view path, size_t limit, bool raw, std::stop_token stop) {
        return transport->get(path, limit, raw, stop);
    };
}
}
