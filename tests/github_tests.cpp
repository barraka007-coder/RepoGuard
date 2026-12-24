#include "state.hpp"
#include "limits.hpp"
#include <psapi.h>
#include <algorithm>
#include <fstream>
#include <iostream>

using namespace rg;
namespace {
void require(bool result, const char* message) {
    if (!result) throw Failed(message);
}
bool has(const GitHubReport& result, Reason reason) {
    return std::ranges::any_of(result.scan.findings, [&](const auto& item) { return item.reason == reason; });
}
struct Mock {
    std::map<std::string, ApiResponse> routes;
    std::map<std::string, std::string> blobs;
    std::string entries;
    std::string commit = std::string(40, '1'), tree = std::string(40, '2');
    static constexpr std::string_view root = "/repos/test-owner/project";
    unsigned requests = 0;
    bool offline = false;
    bool broken_blob = false;
    void file(std::string_view path, std::string content, std::string_view mode = "100644") {
        const auto sha = inspect_blob(content).blob;
        entries += (entries.empty() ? "" : ",") + std::string("{\"path\":\"") + std::string(path) +
            "\",\"mode\":\"" + std::string(mode) + "\",\"type\":\"blob\",\"size\":" +
            std::to_string(content.size()) + ",\"sha\":\"" + sha + "\"}";
        blobs.emplace("/git/blobs/" + sha, std::move(content));
    }
    void setup(bool private_repo = false) {
        routes[""] = {200, std::string("{\"full_name\":\"Test-Owner/Project\",\"default_branch\":\"main\",\"private\":") +
            (private_repo ? "true}" : "false}")};
        const auto branch = [&](std::string name) {
            return ApiResponse{200, "{\"name\":\"" + name + "\",\"protected\":true,\"commit\":{\"sha\":\"" + commit + "\"}}"};
        };
        routes["/branches/main"] = branch("main");
        routes["/branches/work%2Ftopic"] = branch("work/topic");
        routes["/git/commits/" + commit] = {200, "{\"sha\":\"" + commit + "\",\"tree\":{\"sha\":\"" + tree + "\"}}"};
        routes["/git/trees/" + tree + "?recursive=1"] = {200,
            "{\"sha\":\"" + tree + "\",\"truncated\":false,\"tree\":[" + entries + "]}"};
        for (auto ref : {std::string("main"), std::string("work%2Ftopic")}) {
            routes["/branches/" + ref + "/protection"] = {403, ""};
            routes["/rules/branches/" + ref + "?per_page=100&page=1"] = {200, "[{\"type\":\"pull_request\",\"ruleset_id\":1}]", true};
            routes["/rules/branches/" + ref + "?per_page=100&page=2"] = {200, "[{\"type\":\"required_status_checks\",\"ruleset_id\":2}]"};
        }
    }
    ApiResponse get(std::string_view path, size_t limit, bool raw, std::stop_token stop) {
        checkpoint(stop);
        ++requests;
        require(path.starts_with(root), "unexpected remote host or repository");
        if (offline) throw RemoteFailure{RemoteError::network};
        const auto route = std::string(path.substr(root.size()));
        if (raw) {
            const auto body = blobs.at(route);
            require(body.size() <= limit, "unbounded blob request");
            return {200, broken_blob ? std::string(body.size(), '!') : body};
        }
        require(!route.starts_with("/git/blobs/"), "non-raw blob");
        return routes.at(route);
    }
    GitHubGet transport() {
        return [this](std::string_view path, size_t limit, bool raw, std::stop_token stop) {
            return get(path, limit, raw, stop);
        };
    }
};
ULONGLONG cpu() {
    FILETIME created{}, exited{}, kernel{}, user{};
    require(GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user), "CPU measurement");
    const auto ticks = [](FILETIME value) {
        return (static_cast<ULONGLONG>(value.dwHighDateTime) << 32) + value.dwLowDateTime;
    };
    return ticks(kernel) + ticks(user);
}
void tests(const Rules& rules, const fs::path& data, bool benchmark) {
    constexpr std::string_view slug = "test-owner/project";
    const auto repo = *github_repo(slug);
    require(github_repo("git@github.com:Test-Owner/Project.git") == repo, "SSH remote");
    require(github_repo("https://github.com/Test-Owner/Project/") == repo, "HTTPS remote");
    require(github_repo("test-owner/project.git")->name == "project.git", "literal slug");
    for (auto path : {"http://github.com/test-owner/project", "https://github.com.evil.example/a/b",
                      "https://github.com/a/b/../c", "https://github.com/a/b?secret=x", "https://github.com/a/%2E%2E",
                      "https://a@github.com/a/b", "a/..", "a/b\\x"})
        require(!github_repo(path), "invalid repository accepted");

    if (!benchmark) {
        const auto local = data / L"local";
        fs::create_directories(local / L".git");
        std::ofstream(local / L".git" / L"config") <<
            "[remote \"origin\"]\n url = https://github.com/other/project.git\n"
            "[remote \"upstream\"]\n url = git@github.com:test-owner/project.git\n"
            "[branch \"topic\"]\n remote = upstream\n merge = refs/heads/work/topic\n";
        std::ofstream(local / L".git" / L"HEAD") << "ref: refs/heads/topic\n";
        const auto hint = github_remote(local, {});
        require(hint && hint->repo == repo && hint->branch == "work/topic", "tracking remote and branch selection");
        std::ofstream(local / L".git" / L"HEAD") << std::string(40, '1') << '\n';
        const auto detached = github_remote(local, {});
        require(detached && detached->repo.identity() == "other/project" && detached->branch.empty(), "detached fallback");
        State local_state(data / L"watch-state");
        local_state.save_watched_repositories({local});
        require(local_state.watched_repositories() == std::vector<fs::path>{local}, "restore watched repository");
        const auto dir = open(local);
        std::ofstream(local / L"state-fixture.tsv") << "test state";
        remove_state_file(dir.handle.value, L"state-fixture.tsv");
        require(!fs::exists(local / L"state-fixture.tsv") && fs::exists(local / L".git" / L"HEAD"),
                "targeted state removal by handle");
    }
    Mock mock;
    mock.file(".github/workflows/test.yml", "name: Fixture\non: push\njobs:\n  sample:\n    steps:\n      - uses: example/test@v1\n");
    mock.file("AGENTS.md", "# Fixture\nKeep fixture data local.\n");
    mock.file(".github/CODEOWNERS", "* @example/team\n");
    if (benchmark)
        for (int i = 0; i < 250; ++i)
            mock.file(".codex/" + std::to_string(i) + ".txt", std::to_string(i) + std::string(65536, 'x'));
    mock.setup();
    const auto get = mock.transport();
    const GitHubTarget target{repo, "work/topic"};
    const auto before_cpu = cpu();
    const auto start = std::chrono::steady_clock::now();
    const auto checked = inspect_github(target, rules, get);
    const auto wall = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    const auto cpu_time = static_cast<double>(cpu() - before_cpu) / 10000;
    require(checked.scan.complete && checked.commit == mock.commit && checked.target.branch == "work/topic" &&
            !checked.default_branch && checked.private_repo == false, "pinned branch and files");
    require(has(checked, Reason::unpinned) && has(checked, Reason::owners_present) &&
            has(checked, Reason::rules_available) && has(checked, Reason::protection_unknown), "workflow and prevention");
    if (benchmark) {
        PROCESS_MEMORY_COUNTERS memory{};
        require(GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof memory), "memory measurement");
        std::cout << "Mock, " << mock.requests << " requests, " << checked.scan.snapshot.files.size()
                  << " files, " << checked.scan.bytes << " bytes, " << wall << " ms wall, " << cpu_time << " ms CPU, "
                  << memory.WorkingSetSize / 1024 << " KiB working set, " << memory.PeakWorkingSetSize / 1024
                  << " KiB peak working set (includes mock fixture memory)\n";
        return;
    }

    auto fallback = inspect_github({repo, ""}, rules, get);
    require(fallback.default_branch && fallback.target.branch == "main" && has(fallback, Reason::branch_default), "default branch");
    State state(data / L"state");
    const auto baseline = [&](const GitHubTarget& key) { return state.remote_baseline(key); };
    require(!baseline(target), "automatic baseline");
    state.approve_remote(checked);
    require(baseline(target)->commit == mock.commit && !baseline(fallback.target), "commit and branch scope");
    require(!state.baseline(data / L"other"), "separate local baseline");
    bool stale = false;
    try { state.approve_remote(checked); } catch (const Failed&) { stale = true; }
    require(stale, "stale remote review");
    mock.commit.assign(40, '5');
    mock.setup(true);
    const auto compared = inspect_github(target, rules, get, baseline);
    require(compared.private_repo == true && compared.commit != compared.previous_commit && compared.scan.previous &&
            baseline(target)->commit == compared.previous_commit, "private fixture and explicit trust");

    const auto recursive = "/git/trees/" + mock.tree + "?recursive=1";
    const auto single = "/git/trees/" + mock.tree;
    mock.routes[single] = {200, "{\"sha\":\"" + mock.tree + "\",\"truncated\":false,\"tree\":[]}"};
    mock.routes[recursive] = {200, "{\"sha\":\"" + mock.tree + "\",\"truncated\":true}"};
    auto recovered = inspect_github(target, rules, get);
    require(recovered.scan.complete && has(recovered, Reason::owners_missing), "truncated tree fallback");
    mock.routes[single].body = "{";
    require(!inspect_github(target, rules, get).scan.complete, "truncated tree plus invalid fallback");
    mock.setup();
    mock.routes[""] = {302, ""};
    require(!inspect_github(target, rules, get).scan.complete, "redirect not followed");
    mock.routes[""] = {200, std::string(limits::remote_response_bytes + 1, ' ')};
    require(!inspect_github(target, rules, get).scan.complete, "response bound");
    mock.setup();
    mock.broken_blob = true;
    require(!inspect_github(target, rules, get).scan.complete, "blob hash mismatch");
    mock.broken_blob = false;
    for (auto status : {401u, 403u, 404u}) {
        mock.routes[""] = {status, ""};
        const auto denied = inspect_github(target, rules, get);
        require(!denied.scan.complete && has(denied, Reason::remote_denied), "read access denial");
    }
    mock.routes[""] = {429, "", false, true, 23};
    const auto throttled = inspect_github(target, rules, get);
    require(!throttled.scan.complete && throttled.retry_seconds == 23 && has(throttled, Reason::remote_limit),
            "rate limit");
    mock.offline = true;
    require(has(inspect_github(target, rules, get), Reason::remote_network), "network down");
    std::stop_source canceled;
    canceled.request_stop();
    bool stopped = false;
    try { inspect_github(target, rules, get, {}, canceled.get_token()); } catch (const Canceled&) { stopped = true; }
    require(stopped, "cancellation");
    for (auto bad : {L"ghp_mock", L"github_pat_testInvalid\r\nAuthorization"}) {
        bool rejected = false;
        try { const GitHubToken token(bad); } catch (const Failed&) { rejected = true; }
        require(rejected, "unsafe token");
    }
}
}
void github_checks(const Rules& rules, const fs::path& fixture, bool benchmark) {
    tests(rules, fixture, benchmark);
    if (!benchmark) {
        const std::string source = "# coding: big5\n# " + std::string("\xa4\xa4\xa4\xe5") + "\nvalue=1\n";
        Mock encoded;
        encoded.file(".codex/a.json", source);
        encoded.file(".codex/b.py", source);
        encoded.setup();
        const auto mixed = inspect_github({*github_repo("test-owner/project"), "main"}, rules, encoded.transport());
        require(!mixed.scan.complete && has(mixed, Reason::text_encoding) &&
                !mixed.scan.snapshot.files.at(L".codex\\b.py").shape.empty() &&
                mixed.scan.snapshot.files.at(L".codex\\b.py").hash == sha256(source),
                "remote encoding handling and blob cache separate Python from JSON");
        Mock large;
        for (unsigned i = 0; i < 50000; ++i)
            large.entries += (large.entries.empty() ? "" : ",") + std::string("{\"path\":\"docs/fixture-") +
                std::to_string(i) + ".dat\",\"mode\":\"100644\",\"type\":\"blob\",\"size\":0,\"sha\":\"" +
                std::string(40, '3') + "\"}";
        for (unsigned i = 0; i < 401; ++i)
            large.file(".codex/fixture-" + std::to_string(i) + ".txt", "# Inert fixture " + std::to_string(i));
        large.file(".codex/large.txt", std::string(310000, '#'));
        large.setup();
        const auto start = std::chrono::steady_clock::now();
        const auto report = inspect_github({*github_repo("test-owner/project"), "main"}, rules, large.transport());
        require(report.scan.complete && report.scan.snapshot.files.size() == 402,
                "large REST tree, JSON node count, candidate count and text capacity");
        std::cout << "Mock GitHub capacity: 50402 tree entries, 402 files, " << large.requests << " requests, "
                  << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() << " s\n";
    }
}
