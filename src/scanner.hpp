#pragma once
#include "files.hpp"
#include <map>
#include <set>

namespace rg {
enum class Level { indicator, suspicious, change, unknown, prevention };
enum class Reason {
    exact_blob, campaign_action, campaign_loader, automatic, unpinned, privileged,
    agent_instruction, risky_command, hooks_path, external, invalid_reference,
    incomplete, unreadable, malformed, no_baseline, scope_changed,
    added, modified, removed, renamed, agent_configuration, unsafe_agent_settings,
    remote_network, remote_denied, remote_limit, remote_invalid, branch_open, branch_protected,
    rules_available, protection_unknown, owners_missing, owners_present, branch_default,
    directory_alias, text_encoding
};
struct Finding {
    Level level;
    Reason reason;
    std::wstring path;
    std::string rule;
    std::optional<fs::path> authorize;
    bool directory = false;
};
struct Stamp { std::string hash, shape; unsigned long long bytes = 0; };
struct Snapshot {
    std::string scope;
    std::map<std::wstring, Stamp> files;
};
struct Difference { Reason reason; std::wstring path, old_path; };
struct Scan {
    Snapshot snapshot;
    std::vector<Finding> findings;
    std::vector<Difference> changes;
    std::optional<Snapshot> previous;
    unsigned long long bytes = 0;
    bool complete = true;
    bool guarded = false;
};

struct Rules {
    std::set<std::string> directories, names, extensions;
    struct Indicator { std::string id, path, digest; };
    std::vector<Indicator> blobs;
    std::map<std::string, std::string> actions;
    std::string fingerprint;
    static Rules load(const fs::path& path);
};
struct Approval {
    fs::path path;
    bool directory;
    auto operator<=>(const Approval&) const = default;
};
struct Discovery { std::vector<fs::path> repositories; bool complete = true; };
struct CodexScope {
    fs::path home, managed, user_agents;
    std::vector<fs::path> inputs() const;
};
bool is_repo(const fs::path& path);
Discovery discover(const fs::path& root, std::stop_token stop = {}, bool nested = true);
Scan scan(const fs::path& root, const Rules& rules, const std::set<Approval>& approvals = {},
          std::optional<Snapshot> previous = {}, std::stop_token stop = {}, const CodexScope* agent = nullptr);
using RemoteReader = std::function<std::optional<Content>(const std::wstring&)>;
Scan scan_remote(const std::vector<std::wstring>& paths, const RemoteReader&, const Rules&, std::stop_token = {});
bool remote_relevant(std::wstring_view path, const Rules&);
std::vector<Difference> compare(const Snapshot& old, const Snapshot& current, bool allow_missing = true);
bool hex_digest(std::string_view text, size_t length);
}
