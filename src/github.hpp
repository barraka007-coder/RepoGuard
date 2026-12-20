#pragma once
#include "scanner.hpp"
#include <chrono>

namespace rg {
struct GitHubRepo {
    std::string owner, name;
    std::string identity() const;
    auto operator<=>(const GitHubRepo&) const = default;
};
struct GitHubTarget {
    GitHubRepo repo;
    std::string branch;
};
std::optional<GitHubRepo> github_repo(std::string_view address);
std::optional<GitHubTarget> github_remote(const fs::path& root, const std::set<Approval>&);

class GitHubToken {
    std::wstring value_;
public:
    GitHubToken() = default;
    explicit GitHubToken(std::wstring_view value);
    ~GitHubToken();
    GitHubToken(GitHubToken&& other) noexcept;
    GitHubToken& operator=(GitHubToken&& other) noexcept;
    GitHubToken(const GitHubToken&) = delete;
    std::wstring_view value() const { return value_; }
};
GitHubToken stored_github_token();
void remember_github_token(const GitHubToken&);
void forget_github_token();

enum class RemoteError { network, access, limit, invalid };
struct RemoteFailure {
    RemoteError error;
    unsigned retry_seconds = 0;
};
struct ApiResponse {
    unsigned status = 200;
    std::string body;
    bool next = false;
    bool rate_limited = false;
    unsigned retry_seconds = 0;
};
using GitHubGet = std::function<ApiResponse(std::string_view path, size_t limit, bool raw, std::stop_token)>;
GitHubGet github_transport(GitHubToken token);

struct RemoteSnapshot {
    std::string commit;
    Snapshot snapshot;
};
struct GitHubReport {
    GitHubTarget target;
    std::string commit, previous_commit;
    bool default_branch = false;
    std::optional<bool> private_repo;
    Scan scan;
    unsigned retry_seconds = 0;
    std::optional<RemoteFailure> failure;
};
using RemoteBaselineReader = std::function<std::optional<RemoteSnapshot>(const GitHubTarget&)>;
GitHubReport inspect_github(const GitHubTarget&, const Rules&, const GitHubGet&,
                            const RemoteBaselineReader& baseline = {}, std::stop_token stop = {});
}
