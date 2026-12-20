#pragma once
#include "launch.hpp"
#include "github.hpp"

namespace rg {
enum class GuardAudit { denied, canceled, exception_approved, authorized, started, failed, changed };

class State {
    fs::path directory_;
    void scope(const fs::path& root) const;
public:
    State();
    explicit State(fs::path directory);
    std::vector<fs::path> repositories() const;
    void save_repositories(const std::vector<fs::path>& paths) const;
    std::optional<Snapshot> baseline(const fs::path& root) const;
    void approve(const fs::path& root, const Scan& reviewed) const;
    std::optional<AgentChoice> agent() const;
    void save_agent(const AgentChoice&) const;
    void guard_audit(const fs::path& root, GuardAudit event, const std::set<std::string>& findings = {}) const;
    std::vector<fs::path> watched_repositories() const;
    void save_watched_repositories(const std::vector<fs::path>& paths) const;
    std::optional<RemoteSnapshot> remote_baseline(const GitHubTarget&) const;
    void approve_remote(const GitHubReport&) const;
};
}
