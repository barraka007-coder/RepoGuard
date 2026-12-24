#include "github.hpp"
#include "limits.hpp"
#include "api_json.hpp"
#include <algorithm>
#include <deque>
#include <sstream>

namespace rg {
namespace {
constexpr auto small = limits::remote_response_bytes, tree_limit = limits::remote_tree_bytes,
               max_tree_entries = limits::remote_tree_entries;
constexpr uint64_t max_blob = limits::text_bytes, transfer_limit = limits::remote_transfer_bytes;
bool letter(char ch) { return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z'); }
bool digit(char ch) { return ch >= '0' && ch <= '9'; }
bool alnum(char ch) { return letter(ch) || digit(ch); }
std::string percent(std::string_view text) {
    std::string result;
    for (unsigned char ch : text) {
        if (alnum(static_cast<char>(ch)) || ch == '-' || ch == '_' || ch == '.' || ch == '~')
            result += static_cast<char>(ch);
        else {
            result += '%';
            result += "0123456789ABCDEF"[ch >> 4];
            result += "0123456789ABCDEF"[ch & 15];
        }
    }
    return result;
}
bool branch_valid(std::string_view text) {
    if (text.empty() || text.size() > 255 || text == "@" || text.ends_with('.') ||
        text.find("..") != text.npos || text.find("@{") != text.npos ||
        std::ranges::any_of(text, [](unsigned char ch) {
            return ch < 33 || ch == 127 || std::string_view("~^:?*[\\").find(static_cast<char>(ch)) != std::string_view::npos;
        })) return false;
    for (;;) {
        const auto slash = text.find('/');
        const auto part = text.substr(0, slash);
        if (part.empty() || part.starts_with('.') || part.ends_with(".lock")) return false;
        if (slash == text.npos) return true;
        text.remove_prefix(slash + 1);
    }
}
std::string config_value(std::string_view line) {
    line = trim(line);
    if (line.starts_with('"') && line.ends_with('"') && line.size() >= 2)
        return std::string(line.substr(1, line.size() - 2));
    return std::string(trim(line.substr(0, line.find_first_of("#;"))));
}
std::optional<std::string> read_optional(const fs::path& path) {
    const auto file = open(path);
    if (file.type == Entry::missing) return {};
    if (file.type != Entry::file) throw Failed("local Git metadata");
    auto text = read_small(file.handle.value, limits::text_bytes);
    if (text.find('\0') != text.npos) throw Failed("local Git metadata");
    return text;
}
std::optional<fs::path> pointer_path(const fs::path& base, std::string_view value,
                                    const fs::path& root, const std::set<Approval>& approvals) {
    const fs::path raw(wide(trim(value)));
    if (raw.empty() || ((raw.has_root_name() || raw.has_root_directory()) && !raw.is_absolute())) return {};
    const auto path = local_path(raw.is_absolute() ? raw : base / raw);
    if (!path || (!within(root, *path) && !approvals.contains({*path, true}))) return {};
    return path;
}
std::optional<std::wstring> safe_tree_path(std::string_view name) {
    if (name.empty() || name.size() > 4096 || name.find('\\') != name.npos ||
        name.starts_with('/') || name.ends_with('/') || name.find("//") != name.npos) return {};
    auto value = wide(name);
    fs::path path(value);
    if (path.has_root_path()) return {};
    for (const auto& part : path)
        if (!valid_remote_free_name(part.native()) || lower(utf8(part.native())) == ".git") return {};
    return path.make_preferred().native();
}
RemoteFailure failure_for(const ApiResponse& response) {
    if (response.rate_limited || response.status == 429) return {RemoteError::limit, response.retry_seconds};
    if (response.status == 401 || response.status == 403 || response.status == 404 ||
        response.status == 451) return {RemoteError::access};
    if (response.status >= 500) return {RemoteError::network};
    return {RemoteError::invalid};
}
Reason remote_reason(RemoteError error) {
    switch (error) {
    case RemoteError::network: return Reason::remote_network;
    case RemoteError::access: return Reason::remote_denied;
    case RemoteError::limit: return Reason::remote_limit;
    case RemoteError::invalid: return Reason::remote_invalid;
    }
    return Reason::remote_invalid;
}

struct TreeEntry { std::string sha; uint64_t size{}; std::string mode; };

class Inspection {
    const Rules& rules_;
    const GitHubGet& get_;
    std::stop_token stop_;
    GitHubReport report_;
    std::string api_root_;
    std::map<std::wstring, TreeEntry, std::less<>> catalog_;
    std::vector<Finding> notes_;
    api::Parser json_;
    uint64_t transferred_{};
    size_t blob_requests_{};
    bool tree_complete_ = true, blob_stop_ = false, content_complete_ = true;
    std::string last_blob_;
    std::optional<Content> last_content_;

    void note(Level level, Reason reason, std::wstring path = L".", std::string id = {}) {
        if (notes_.size() < limits::findings)
            notes_.push_back({level, reason, std::move(path), std::move(id), {}, false});
    }
    void failure(RemoteFailure issue, bool content) {
        report_.retry_seconds = std::max(report_.retry_seconds, issue.retry_seconds);
        if (!report_.failure) {
            report_.failure = issue;
            note(Level::unknown, remote_reason(issue.error));
        }
        if (content) content_complete_ = false;
    }
    ApiResponse request(const std::string& route, size_t limit = small, bool raw = false) {
        checkpoint(stop_);
        auto result = get_(api_root_ + route, limit, raw, stop_);
        if (result.status != 200) throw failure_for(result);
        if (result.body.size() > limit) throw RemoteFailure{RemoteError::limit};
        return result;
    }
    api::Json query(const std::string& path, size_t limit = small) {
        return json_.parse(request(path, limit).body, stop_);
    }
    void read_catalog(const std::string& tree) {
        auto parse_tree = [&](const std::string& sha, bool recursive) {
            const auto body = query("/git/trees/" + sha + (recursive ? "?recursive=1" : ""), tree_limit);
            if (body.field("sha").str() != sha) throw RemoteFailure{RemoteError::invalid};
            return body;
        };
        std::deque<std::pair<std::string, std::string>> pending;
        size_t visited = 0;
        auto consume = [&](const api::Json& tree_data, std::string_view prefix, bool descend) {
            for (const auto& item : tree_data.field("tree").array()) {
                checkpoint(stop_);
                if (++visited > max_tree_entries) throw RemoteFailure{RemoteError::limit};
                const auto& original = item.field("path").str();
                if (descend && original.find('/') != original.npos) throw RemoteFailure{RemoteError::invalid};
                const auto path = std::string(prefix) + original;
                const auto valid = safe_tree_path(path);
                if (!valid) { tree_complete_ = false; continue; }
                const auto& type = item.field("type").str();
                const auto& sha = item.field("sha").str();
                const auto& mode = item.field("mode").str();
                if (!hex_digest(sha, 40)) throw RemoteFailure{RemoteError::invalid};
                if (type == "tree" && mode == "040000") {
                    if (descend) pending.emplace_back(sha, path + '/');
                } else if (type == "blob" && (mode == "100644" || mode == "100755" || mode == "120000")) {
                    if (!catalog_.emplace(*valid, TreeEntry{sha, item.field("size").number(), mode}).second)
                        throw RemoteFailure{RemoteError::invalid};
                } else if (type == "commit" && mode == "160000") {
                    if (remote_relevant(*valid, rules_)) {
                        tree_complete_ = false;
                        note(Level::unknown, Reason::incomplete, *valid);
                    }
                } else throw RemoteFailure{RemoteError::invalid};
            }
        };
        try {
            auto result = parse_tree(tree, true);
            if (!result.field("truncated").boolean()) {
                consume(result, "", false);
                return;
            }
        } catch (const RemoteFailure& issue) {
            if (issue.error != RemoteError::limit || issue.retry_seconds) throw;
            catalog_.clear();
            visited = 0;
        }

        pending.emplace_back(tree, "");
        size_t trees = 0;
        while (!pending.empty()) {
            if (++trees > limits::remote_trees) throw RemoteFailure{RemoteError::limit};
            auto [sha, prefix] = std::move(pending.front());
            pending.pop_front();
            const auto result = parse_tree(sha, false);
            if (result.field("truncated").boolean()) throw RemoteFailure{RemoteError::invalid};
            consume(result, prefix, true);
        }
    }

    std::optional<Content> blob(const std::wstring& path) {
        const auto entry = catalog_.find(path);
        if (entry == catalog_.end()) return {};
        const auto& item = entry->second;
        if (item.mode == "120000") {
            content_complete_ = false;
            note(Level::unknown, Reason::unreadable, path);
            return {};
        }
        const bool python = lower(utf8(fs::path(path).extension().native())) == ".py";
        const auto cache_key = item.sha + (python ? ":python" : ":utf8");
        if (last_content_ && last_blob_ == cache_key) return last_content_;
        if (blob_stop_) return {};
        if (item.size > max_blob) {
            content_complete_ = false;
            note(Level::unknown, Reason::incomplete, path);
            return {};
        }
        if (++blob_requests_ > limits::remote_blobs || item.size > transfer_limit - transferred_) {
            blob_stop_ = true;
            failure({RemoteError::limit}, true);
            return {};
        }
        try {
            auto response = request("/git/blobs/" + item.sha, static_cast<size_t>(item.size), true);
            if (response.body.size() != item.size) throw RemoteFailure{RemoteError::invalid};
            transferred_ += item.size;
            auto checked = inspect_blob(std::move(response.body), python);
            if (checked.blob != item.sha) throw RemoteFailure{RemoteError::invalid};
            last_blob_ = cache_key;
            last_content_ = std::move(checked);
            return last_content_;
        } catch (const RemoteFailure& issue) {
            failure(issue, true);
            blob_stop_ = issue.error != RemoteError::invalid;
            return {};
        }
    }

    void protections(const std::string& branch_route, bool protected_branch) {
        note(protected_branch ? Level::change : Level::prevention,
             protected_branch ? Reason::branch_protected : Reason::branch_open);
        if (protected_branch) {
            try {
                const auto data = query(branch_route + "/protection");
                // GitHub returns the categories that are actually configured.
                const auto* object = std::get_if<api::Json::Object>(&data.value);
                if (!object || object->empty()) throw RemoteFailure{RemoteError::invalid};
                const auto enabled = [&](std::string_view key) {
                    const auto found = object->find(key);
                    return found != object->end() && std::holds_alternative<api::Json::Object>(found->second.value);
                };
                if (enabled("required_status_checks")) note(Level::change, Reason::branch_protected, L".", "GH-STATUS");
                if (enabled("required_pull_request_reviews")) note(Level::change, Reason::branch_protected, L".", "GH-REVIEW");
            } catch (const RemoteFailure& issue) {
                if (issue.error == RemoteError::limit)
                    report_.retry_seconds = std::max(report_.retry_seconds, issue.retry_seconds);
                note(Level::unknown, Reason::protection_unknown);
            }
        }
        try {
            size_t count = 0;
            std::set<uint64_t> rulesets;
            for (unsigned page = 1; page <= 10; ++page) {
                const auto response = request("/rules/branches/" + percent(report_.target.branch) +
                                              "?per_page=100&page=" + std::to_string(page));
                const auto data = json_.parse(response.body, stop_);
                const auto& array = data.array();
                if (array.size() > 100 || (array.empty() && response.next))
                    throw RemoteFailure{RemoteError::invalid};
                for (const auto& rule : array) {
                    if (rule.field("type").str().empty()) throw RemoteFailure{RemoteError::invalid};
                    const auto id = rule.field("ruleset_id").number();
                    if (!id) throw RemoteFailure{RemoteError::invalid};
                    rulesets.insert(id);
                }
                count += array.size();
                if (!response.next && array.size() < 100) {
                    note(Level::change, Reason::rules_available, L".",
                         std::to_string(count) + " / " + std::to_string(rulesets.size()));
                    return;
                }
            }
            throw RemoteFailure{RemoteError::limit};
        } catch (const RemoteFailure& issue) {
            report_.retry_seconds = std::max(report_.retry_seconds, issue.retry_seconds);
            note(Level::unknown, Reason::protection_unknown);
        }
    }

public:
    Inspection(const GitHubTarget& target, const Rules& rules, const GitHubGet& get, std::stop_token stop)
        : rules_(rules), get_(get), stop_(stop) {
        report_.target = target;
        if (!github_repo(target.repo.identity()) || (!target.branch.empty() && !branch_valid(target.branch)))
            throw RemoteFailure{RemoteError::invalid};
        api_root_ = "/repos/" + report_.target.repo.identity();
    }
    GitHubReport run(const RemoteBaselineReader& baseline) {
        try {
            const auto repo = query("");
            const auto confirmed = github_repo(repo.field("full_name").str());
            if (!confirmed || confirmed->identity() != report_.target.repo.identity())
                throw RemoteFailure{RemoteError::invalid};
            report_.private_repo = repo.field("private").boolean();
            if (report_.target.branch.empty()) {
                report_.target.branch = repo.field("default_branch").str();
                report_.default_branch = true;
                note(Level::change, Reason::branch_default);
            }
            if (!branch_valid(report_.target.branch)) throw RemoteFailure{RemoteError::invalid};

            const auto branch_route = "/branches/" + percent(report_.target.branch);
            const auto branch = query(branch_route);
            if (branch.field("name").str() != report_.target.branch) throw RemoteFailure{RemoteError::invalid};
            report_.commit = branch.field("commit").field("sha").str();
            if (!hex_digest(report_.commit, 40)) { report_.commit.clear(); throw RemoteFailure{RemoteError::invalid}; }
            const auto commit = query("/git/commits/" + report_.commit);
            const auto tree = commit.field("tree").field("sha").str();
            if (commit.field("sha").str() != report_.commit || !hex_digest(tree, 40))
                throw RemoteFailure{RemoteError::invalid};
            try { read_catalog(tree); }
            catch (const RemoteFailure& issue) { tree_complete_ = false; failure(issue, true); }
            if (!tree_complete_) note(Level::unknown, Reason::incomplete);
            const std::wstring codeowners[] = {L".github\\CODEOWNERS", L"CODEOWNERS", L"docs\\CODEOWNERS"};
            bool found_owners = false;
            for (const auto& location : codeowners) {
                const auto entry = catalog_.find(location);
                if (entry == catalog_.end()) continue;
                if (entry->second.mode == "120000") { note(Level::unknown, Reason::unreadable, location); continue; }
                note(Level::change, Reason::owners_present, location);
                found_owners = true;
                break;
            }
            if (!found_owners && tree_complete_) note(Level::prevention, Reason::owners_missing);
            std::vector<std::wstring> candidates;
            for (const auto& [path, entry] : catalog_) {
                (void)entry;
                if (remote_relevant(path, rules_)) candidates.push_back(path);
            }
            std::stable_partition(candidates.begin(), candidates.end(), [](const auto& path) {
                return path.starts_with(L".") || std::wstring_view(path).find(L'\\') == std::wstring_view::npos;
            });
            if (candidates.size() > limits::remote_blobs) {
                candidates.resize(limits::remote_blobs);
                content_complete_ = false;
                note(Level::unknown, Reason::incomplete);
            }
            report_.scan = scan_remote(candidates, [&](const std::wstring& file) { return blob(file); }, rules_, stop_);
            report_.scan.complete = report_.scan.complete && tree_complete_ && content_complete_;
            if (baseline) {
                try {
                    const auto previous = baseline(report_.target);
                    if (previous) {
                        const bool same_rules = previous->snapshot.scope == report_.scan.snapshot.scope;
                        if (!same_rules) note(Level::unknown, Reason::scope_changed);
                        report_.scan.changes = compare(previous->snapshot, report_.scan.snapshot,
                                                       same_rules && report_.scan.complete);
                        report_.scan.previous = previous->snapshot;
                        report_.previous_commit = previous->commit;
                    } else note(Level::unknown, Reason::no_baseline);
                } catch (const Failed&) {
                    report_.scan.complete = false;
                    note(Level::unknown, Reason::malformed);
                }
            }
            protections(branch_route, branch.field("protected").boolean());
        } catch (const RemoteFailure& issue) {
            failure(issue, true);
            report_.scan.complete = false;
        }
        report_.scan.findings.insert(report_.scan.findings.end(), std::make_move_iterator(notes_.begin()),
                                     std::make_move_iterator(notes_.end()));
        return std::move(report_);
    }
};
}

std::string GitHubRepo::identity() const { return lower(owner) + '/' + lower(name); }

std::optional<GitHubRepo> github_repo(std::string_view address) {
    address = trim(address);
    bool url = false;
    for (auto prefix : {std::string_view("https://github.com/"), std::string_view("git@github.com:"),
                        std::string_view("ssh://git@github.com/")}) {
        if (address.starts_with(prefix)) { address.remove_prefix(prefix.size()); url = true; break; }
    }
    if (address.ends_with('/')) address.remove_suffix(1);
    const auto slash = address.find('/');
    if (slash == address.npos || address.find('/', slash + 1) != address.npos) return {};
    const auto owner = address.substr(0, slash);
    auto repo = address.substr(slash + 1);
    if (url && repo.ends_with(".git")) repo.remove_suffix(4);
    if (owner.empty() || owner.size() > 39 || !alnum(owner.front()) || !alnum(owner.back()) ||
        repo.empty() || repo.size() > 100 || repo == "." || repo == ".." ||
        !std::ranges::all_of(owner, [](char ch) { return alnum(ch) || ch == '-'; }) ||
        !std::ranges::all_of(repo, [](char ch) { return alnum(ch) || ch == '-' || ch == '.' || ch == '_'; }))
        return {};
    return GitHubRepo{lower(owner), lower(repo)};
}

std::optional<GitHubTarget> github_remote(const fs::path& input, const std::set<Approval>& approvals) {
    const auto root = local_path(input);
    if (!root || !root->has_relative_path()) return {};
    auto gitdir = *root / L".git";
    if (open(gitdir).type == Entry::file) {
        const auto pointer = read_optional(gitdir);
        if (!pointer || !pointer->starts_with("gitdir: ")) return {};
        const auto selected = pointer_path(*root, std::string_view(*pointer).substr(8), *root, approvals);
        if (!selected) return {};
        gitdir = *selected;
    } else if (open(gitdir).type != Entry::directory) return {};
    auto common = gitdir;
    if (const auto pointer = read_optional(gitdir / L"commondir")) {
        const auto selected = pointer_path(gitdir, *pointer, *root, approvals);
        if (!selected) return {};
        common = *selected;
    }
    const auto config = read_optional(common / L"config");
    if (!config) return {};
    std::string local_branch;
    if (const auto head = read_optional(gitdir / L"HEAD"); head && head->starts_with("ref: refs/heads/"))
        local_branch = trim(std::string_view(*head).substr(16));
    std::istringstream lines(*config);
    std::string line, section, remote, merge;
    std::map<std::string, std::string> urls;
    while (std::getline(lines, line)) {
        const auto text = trim(line);
        if (text.starts_with('[') && text.ends_with(']')) {
            section = text.substr(1, text.size() - 2);
            continue;
        }
        if (text.empty() || text.starts_with('#') || text.starts_with(';')) continue;
        const auto equals = text.find('=');
        if (equals == text.npos) continue;
        const auto key = lower(trim(text.substr(0, equals)));
        const auto value = config_value(text.substr(equals + 1));
        if (section == "branch \"" + local_branch + "\"") {
            if (key == "remote") remote = value;
            if (key == "merge" && value.starts_with("refs/heads/")) merge = value.substr(11);
        } else if (section.starts_with("remote \"") && section.ends_with('"') && key == "url") {
            urls.try_emplace(section.substr(8, section.size() - 9), value);
        }
    }
    if (remote.empty()) remote = "origin";
    const auto selected = urls.find(remote);
    if (selected == urls.end()) return {};
    const auto repo = github_repo(selected->second);
    if (!repo) return {};
    const auto branch = merge.empty() ? local_branch : merge;
    return GitHubTarget{*repo, branch_valid(branch) ? branch : ""};
}

GitHubReport inspect_github(const GitHubTarget& target, const Rules& rules, const GitHubGet& get,
                            const RemoteBaselineReader& baseline, std::stop_token stop) {
    return Inspection(target, rules, get, stop).run(baseline);
}
}
