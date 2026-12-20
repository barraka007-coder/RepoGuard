#pragma once
#include "scanner.hpp"
#include "watch.hpp"
#include <memory>

namespace rg {
struct AgentChoice {
    fs::path executable;
    std::string hash;
};
enum class LaunchDecision { allow, review, block };
struct LaunchPolicy {
    LaunchDecision decision = LaunchDecision::allow;
    std::set<std::string> findings;
};

struct WatchFence {
    std::vector<std::pair<std::shared_ptr<DirectoryWatch>, uint64_t>> checkpoints;
    void add(std::shared_ptr<DirectoryWatch> watch);
    bool current() const;
};

struct PreparedAgent {
    fs::path executable, working_directory;
    Opened image, workspace;
};
struct Preflight {
    PreparedAgent agent;
    WatchFence fence;
    Scan report;
};

CodexScope codex_scope();
std::optional<fs::path> discover_codex(const fs::path& repository);
AgentChoice trust_codex(const fs::path& executable, const fs::path& repository, std::stop_token stop = {});
PreparedAgent prepare_agent(const AgentChoice&, const fs::path& repository, std::stop_token stop = {});
LaunchPolicy launch_policy(const Scan&);
std::vector<std::shared_ptr<DirectoryWatch>> guard_watches(
    const fs::path& repo, const CodexScope&, const std::set<Approval>&, HWND, UINT, WPARAM);
Handle launch_guarded(const Preflight&, const std::set<std::string>& approved);

class AgentProcess {
    Handle process_;
    PTP_WAIT wait_ = nullptr;
    HWND window_;
    UINT message_;
    static void CALLBACK exited(PTP_CALLBACK_INSTANCE, PVOID, PTP_WAIT, TP_WAIT_RESULT) noexcept;
public:
    AgentProcess(HWND, UINT);
    ~AgentProcess();
    AgentProcess(const AgentProcess&) = delete;
    void attach(Handle process);
    bool active() const;
};
}
