#pragma once
#include "launch.hpp"
#include "github.hpp"
#include <utility>

namespace rg {
enum class GuardAudit { denied, canceled, exception_approved, authorized, started, failed, changed };

struct CatalogEntry {
    fs::path path;
    bool watched = false;
};

struct ReviewRegion {
    uint64_t offset{};
    DWORD size{};
};

struct StagedReview {
    ReviewRegion snapshot;
    std::optional<ReviewRegion> previous;
    ReviewRegion rows;
    bool complete = false;
};

class ReviewSpool {
    friend class State;
    Handle file_;
    uint64_t end_ = 0;

    explicit ReviewSpool(Handle file) : file_(std::move(file)) {}
    ReviewRegion append(std::string_view text);
    std::string read(ReviewRegion region);

public:
    StagedReview stage(const Scan&);
    Scan load(const StagedReview&, bool details);
};

class State {
    fs::path directory_;
    void save_catalog(const std::vector<CatalogEntry>&) const;
    void scope(const fs::path& root) const;
public:
    State();
    explicit State(fs::path directory);
    std::vector<CatalogEntry> catalog() const;
    std::vector<fs::path> repositories() const;
    void save_repositories(const std::vector<fs::path>& paths) const;
    void remove_repositories(const std::vector<fs::path>& paths) const;
    ReviewSpool review_spool() const;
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
