#include "state.hpp"
#include "watch.hpp"
#include <psapi.h>
#include <objbase.h>
#include <winioctl.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>

using namespace rg;
void github_checks(const Rules&, const fs::path&, bool benchmark);
void capacity_checks(const Rules&);
void compatibility_checks(const Rules&);
void diagnose(const Rules&, const fs::path&);
namespace {
void require(bool ok, const char* message) {
    if (!ok) throw Failed(message);
}
struct Fixture {
    fs::path parent;
    fs::path path;
    explicit Fixture(fs::path location = fs::temp_directory_path()) : parent(std::move(location)) {
        GUID id{};
        wchar_t suffix[40]{};
        if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, suffix, 40)) throw Failed("fixture ID");
        path = parent / (std::wstring(L"rg-fixture-") + suffix);
        if (!fs::create_directory(path)) throw Failed("fixture directory");
    }
    ~Fixture() {
        if (path.parent_path() == parent && path.filename().native().starts_with(L"rg-fixture-")) {
            std::error_code error;
            fs::remove_all(extended(path), error);
            if (error) std::cerr << "Fixture cleanup failed\n";
        }
    }
};
void write(const fs::path& path, std::string_view text) {
    fs::create_directories(extended(path.parent_path()));
    std::ofstream out(fs::path(extended(path)), std::ios::binary);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    require(static_cast<bool>(out), "fixture write");
}
bool has_reason(const Scan& result, Reason reason) {
    return std::ranges::any_of(result.findings, [&](const auto& finding) { return finding.reason == reason; });
}
bool has_request(const Scan& result, const fs::path& path, bool directory) {
    return std::ranges::any_of(result.findings, [&](const auto& finding) {
        return finding.authorize == path && finding.directory == directory;
    });
}
struct Junction {
    fs::path link;
    Junction(fs::path path, const fs::path& target) : link(std::move(path)) {
        const auto substitute = L"\\??\\" + target.native();
        const auto print = target.native();
        struct Data {
            DWORD tag;
            WORD data_length, reserved, sub_offset, sub_length, print_offset, print_length;
            wchar_t names[1024];
        } data{};
        require(substitute.size() + print.size() + 2 < 1024, "junction fixture path");
        data.tag = IO_REPARSE_TAG_MOUNT_POINT;
        data.sub_length = static_cast<WORD>(substitute.size() * sizeof(wchar_t));
        data.print_offset = data.sub_length + sizeof(wchar_t);
        data.print_length = static_cast<WORD>(print.size() * sizeof(wchar_t));
        data.data_length = data.print_offset + data.print_length + sizeof(wchar_t) + 8;
        std::ranges::copy(substitute, data.names);
        std::ranges::copy(print, data.names + data.print_offset / sizeof(wchar_t));
        fs::create_directory(link);
        Handle handle(CreateFileW(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
        DWORD count{};
        if (!handle || !DeviceIoControl(handle.value, FSCTL_SET_REPARSE_POINT, &data,
            data.data_length + 8, nullptr, 0, &count, nullptr)) throw Failed("fixture junction");
    }
    ~Junction() { RemoveDirectoryW(link.c_str()); }
};

void checks(Rules rules) {
    const Fixture fixture;
    const auto repo = fixture.path / L"repo-žluťoučký";
    const auto external = fixture.path / L"external.ps1";
    write(repo / L".git/config", "[core]\n\thooksPath = tooling/hooks\n");
    write(repo / L"tooling/hooks/pre-commit", "# Synthetic hook data\npwsh -File extras/helper.ps1\n");
    write(repo / L"extras/helper.ps1", "# Harmless fixture\n");
    write(repo / L"extras/run", "# Extensionless task target\n");
    write(external, "# External fixture\n");
    write(repo / L".vscode/tasks.json",
          "{ /* fixture */ \"tasks\": [{\"command\":\"./extras/run\",\"args\":[\"../external.ps1\"],"
          "\"runOptions\":{\"runOn\":\"folderOpen\"},}],}");
    write(repo / L".github/workflows/test.yml", "jobs:\n  fixture:\n    steps:\n      - uses: sample/action@v1\n");
    write(repo / L".claude/settings.json", "{ broken ");
    write(repo / L"AGENTS.md", "FAKE_SECRET_SENTINEL=fake-value\n");
    write(repo / L"CLAUDE.md", "abc");
    rules.blobs.push_back({"TEST-001", "claude.md", "f2ba8f84ab5c1bce84a7b441cb1959cfc7093b7f"});

    std::wstring narrow = L".codex\\";
    for (int i = 0; i < 8; ++i) narrow += std::wstring(36, L'ř') + L"\\";
    narrow += L"data.txt";
    write(repo / narrow, "long-path fixture");
    require(is_repo(repo), "repository recognition");
    require(discover(fixture.path).repositories.size() == 1, "discovery");
    require(sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 vector");

    State state(fixture.path / L"state");
    state.save_repositories({repo});
    require(state.repositories() == std::vector<fs::path>{repo}, "catalog round trip");
    const auto projects = fixture.path / L"projects";
    const auto a = projects / L"first";
    const auto b = projects / L"group" / L"second";
    const auto nested = a / L"nested";
    for (const auto& candidate : {a, b, nested}) write(candidate / L".git/config", "[core]\n");
    require(discover(projects, {}, false).repositories == std::vector<fs::path>{a, b}, "parent-folder discovery");
    require(discover(projects).repositories.size() == 3, "explicit nested discovery");
    const auto old_dir = fixture.path / L"legacy-catalog";
    write(old_dir / L"repositories.tsv", "RG-REPOSITORIES 1\n" + utf8(a.native()) + '\n' + utf8(b.native()) + '\n');
    write(old_dir / L"watch-list.tsv", "RG-WATCH 1\n" + utf8(a.native()) + '\n');
    State legacy(old_dir);
    require(legacy.repositories() == std::vector<fs::path>{a, b} &&
            legacy.watched_repositories() == std::vector<fs::path>{a}, "legacy catalog and watch migration");
    legacy.save_watched_repositories({a, b});
    require(legacy.watched_repositories() == std::vector<fs::path>{a, b}, "batch watch");
    legacy.remove_repositories({a, b});
    require(legacy.repositories().empty() && legacy.watched_repositories().empty() &&
            is_repo(a) && is_repo(b), "batch removal persists without touching Git folders");
    legacy.save_repositories({a, b});
    require(legacy.watched_repositories().empty(), "rediscovery does not restore stale legacy watch");
    std::vector<fs::path> many_repositories;
    for (int i = 0; i < 32; ++i) {
        const auto candidate = fixture.path / L"many" / std::to_wstring(i);
        write(candidate / L".git/config", "[core]\n");
        many_repositories.push_back(candidate);
    }
    legacy.save_watched_repositories(many_repositories);
    State reopened(old_dir);
    require(reopened.watched_repositories() == many_repositories, "watch choices persist beyond eight entries");
    reopened.remove_repositories({many_repositories[5], many_repositories[20]});
    require(reopened.watched_repositories().size() == 30, "removal beyond eight watches");
    require(!state.baseline(repo), "no implicit baseline");
    const auto first = scan(repo, rules);
    require(first.complete && first.snapshot.files.contains(narrow), "long Unicode path");
    require(first.snapshot.files.contains(L"extras\\run"), "automatic extensionless target");
    require(has_reason(first, Reason::exact_blob), "known synthetic blob");
    require(has_reason(first, Reason::no_baseline) && has_reason(first, Reason::malformed), "unverified findings");
    require(has_reason(first, Reason::hooks_path) && has_reason(first, Reason::automatic), "automatic hook/task");
    require(has_reason(first, Reason::unpinned), "unpinned action");
    require(has_request(first, external, false) && !first.snapshot.files.contains(L"@ " + external.native()),
            "external file gating");
    const auto allowed = scan(repo, rules, {{external, false}});
    require(allowed.snapshot.files.contains(L"@ " + external.native()), "approved external file");

    {
        auto spool = state.review_spool();
        const auto record = spool.stage(first);
        const auto preview = spool.load(record, true);
        require(preview.complete && preview.snapshot.files.at(narrow).hash == first.snapshot.files.at(narrow).hash &&
                preview.findings.size() == first.findings.size() && has_reason(preview, Reason::exact_blob),
                "staged review preserves snapshot and findings");
        require(!state.baseline(repo), "staging does not approve baseline");
        state.approve(repo, spool.load(record, false));
    }
    const auto state_path = fixture.path / L"state";
    require(std::ranges::none_of(fs::directory_iterator(state_path), [](const auto& entry) {
        return entry.path().filename().native().starts_with(L".review-");
    }), "review spool is deleted when closed");
    auto baseline = state.baseline(repo);
    require(baseline && baseline->files.at(L"AGENTS.md").shape == "A", "safe preview persisted");
    state.save_watched_repositories({repo});
    state.remove_repositories({repo});
    require(state.repositories().empty() && state.watched_repositories().empty() && state.baseline(repo) &&
            is_repo(repo), "removing catalog entries preserves baselines");
    state.save_repositories({repo});
    for (const auto& entry : fs::directory_iterator(fixture.path / L"state")) {
        std::ifstream input(entry.path(), std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(input)), {});
        require(bytes.find("FAKE_SECRET_SENTINEL") == bytes.npos && bytes.find("fake-value") == bytes.npos,
                "secret absent from state");
    }
    bool stale_rejected = false;
    try { state.approve(repo, first); }
    catch (const Failed&) { stale_rejected = true; }
    require(stale_rejected, "stale baseline review rejected");

    write(repo / L"AGENTS.md", "updated fixture\n");
    fs::rename(repo / L"CLAUDE.md", repo / L"GEMINI.md");
    write(repo / L"install.cmd", "rem fixture\n");
    fs::remove(repo / L"extras/helper.ps1");
    write(repo / L".vscode/tasks.json",
          "{\"tasks\":[{\"command\":\"./extras/run\",\"runOptions\":{\"runOn\":\"folderOpen\"}}]}");
    const auto next = scan(repo, rules, {}, baseline);
    for (const auto reason : {Reason::added, Reason::modified, Reason::removed, Reason::renamed}) {
        require(std::ranges::find(next.changes, reason, &Difference::reason) != next.changes.end(), "baseline delta");
    }

    const auto worktree = fixture.path / L"worktree";
    const auto common = fixture.path / L"common";
    const auto metadata = common / L"worktrees/worktree";
    write(worktree / L".git", "gitdir: ../common/worktrees/worktree\n");
    write(metadata / L"commondir", "../..\n");
    write(common / L"config", "[core]\nrepositoryFormatVersion = 0\n");
    write(common / L"hooks/pre-push", "# fixture\n");
    require(is_repo(worktree), "worktree marker");
    require(has_request(scan(worktree, rules), metadata, true), "worktree metadata gating");
    require(has_request(scan(worktree, rules, {{metadata, true}}), common, true), "common directory gating");
    const auto linked = scan(worktree, rules, {{metadata, true}, {common, true}});
    require(linked.complete && linked.snapshot.files.contains(L"@ " + (common / L"hooks/pre-push").make_preferred().native()),
            "approved worktree hooks");

    const auto external_hooks = fixture.path / L"external-hooks";
    write(external_hooks / L"pre-commit", "# External hook fixture\n");
    write(repo / L".git/config", "[core]\n hooksPath = ../external-hooks\n");
    require(has_request(scan(repo, rules), external_hooks, true), "external hooks directory gating");
    const auto allowed_hooks = scan(repo, rules, {{external_hooks, true}});
    require(allowed_hooks.snapshot.files.contains(L"@ " + (external_hooks / L"pre-commit").native()),
            "authorized hooks directory");
    write(repo / L".git/config", "[core]\n hooksPath = tooling/hooks\n");

    const auto outside = fixture.path / L"outside";
    write(outside / L"AGENTS.md", "fixture data outside the repository\n");
    {
        const Junction link(repo / L"junction", outside);
        require(open(repo / L"junction/AGENTS.md").type == Entry::blocked, "direct junction boundary");
        require(!scan(repo, rules).complete, "junction reported");
    }
    require(CreateHardLinkW((repo / L"extra.ps1").c_str(), external.c_str(), nullptr), "hard link fixture");
    require(open(repo / L"extra.ps1").type == Entry::blocked, "hard link boundary");
    require(!local_path(L"\\\\server\\share\\input") && !local_path(L"E:\\dir\\file:stream") &&
            !local_path(L"E:\\..\\outside"), "reject network, ADS and root escape paths");

    std::stop_source stop;
    stop.request_stop();
    bool canceled = false;
    try { scan(repo, rules, {}, {}, stop.get_token()); }
    catch (const Canceled&) { canceled = true; }
    require(canceled, "cancellation");
}

constexpr UINT change_message = WM_APP + 20;
struct MessageWindow {
    HWND handle = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                                  nullptr, GetModuleHandleW(nullptr), nullptr);
    ~MessageWindow() { if (handle) DestroyWindow(handle); }
};
std::optional<WatchEvent> read_watch(HWND window, WPARAM token, DirectoryWatch& watch,
                                     DWORD timeout, std::wstring_view name = {}) {
    const auto deadline = GetTickCount64() + timeout;
    for (;;) {
        MSG message{};
        while (PeekMessageW(&message, window, change_message, change_message, PM_REMOVE)) {
            if (message.wParam != token) continue;
            auto event = watch.take();
            if (event && (name.empty() || (event->type == WatchNotice::changed &&
                std::wstring_view(event->name.data(), event->length) == name))) return event;
        }
        const auto now = GetTickCount64();
        if (now >= deadline) return {};
        const auto wait = MsgWaitForMultipleObjectsEx(0, nullptr, static_cast<DWORD>(deadline - now),
                                                     QS_POSTMESSAGE, 0);
        if (wait == WAIT_TIMEOUT) return {};
        require(wait == WAIT_OBJECT_0, "notification wait");
    }
}
void watch_checks() {
    const Fixture fixture;
    const auto root = fixture.path / L"watched";
    const auto second = fixture.path / L"second";
    const auto outside = fixture.path / L"outside";
    fs::create_directories(root / L".github");
    fs::create_directory(second);
    fs::create_directory(outside);
    const Junction junction(root / L"junction", outside);
    auto deep = root;
    for (int i = 0; i < 48; ++i) deep /= std::wstring(188, L'd');
    fs::create_directories(extended(deep));

    MessageWindow window;
    MessageWindow second_window;
    require(window.handle && second_window.handle, "watch windows");
    {
        DirectoryWatch first(root, window.handle, change_message, 1);
        DirectoryWatch other(second, second_window.handle, change_message, 2);
        require(!read_watch(window.handle, 1, first, 80), "no notification while idle");
        write(outside / L"outside.txt", "fixture outside watched roots");
        require(!read_watch(window.handle, 1, first, 80), "junction target is outside watch scope");

        const std::wstring name = L".github\\žluťoučký.yml";
        const auto file = root / name;
        write(file, "first");
        require(read_watch(window.handle, 1, first, 2000, name).has_value(), "nested Unicode create delivered");
        while (read_watch(window.handle, 1, first, 60)) {}
        write(file, "second version");
        require(read_watch(window.handle, 1, first, 2000, name).has_value(), "write delivered");
        while (read_watch(window.handle, 1, first, 60)) {}
        fs::remove(file);
        require(read_watch(window.handle, 1, first, 2000, name).has_value(), "delete delivered");
        while (read_watch(window.handle, 1, first, 60)) {}

        write(second / L"AGENTS.md", "second watch");
        require(read_watch(second_window.handle, 2, other, 2000, L"AGENTS.md").has_value(), "second subscription delivered");
        while (read_watch(second_window.handle, 2, other, 60)) {}
        fs::rename(second / L"AGENTS.md", second / L"GEMINI.md");
        require(read_watch(second_window.handle, 2, other, 2000).has_value(), "rename delivered");
        while (read_watch(second_window.handle, 2, other, 60)) {}

        // A single relative NTFS path exceeds the watcher's 16 KiB notification buffer.
        write(deep / L"overflow.txt", "fixture");
        const auto gap = read_watch(window.handle, 1, first, 2000);
        require(gap && gap->type == WatchNotice::overflow, "overflow delivered");
        write(root / L"rearmed.txt", "fixture");
        require(read_watch(window.handle, 1, first, 2000, L"rearmed.txt").has_value(), "watch rearmed after overflow");
    }
    // Cancel outstanding I/O and reopen the same directory without inheriting the old watch token.
    MSG stale{};
    while (PeekMessageW(&stale, window.handle, change_message, change_message, PM_REMOVE)) {}
    DirectoryWatch restarted(root, window.handle, change_message, 3);
    write(root / L"restart.txt", "fixture");
    require(read_watch(window.handle, 3, restarted, 2000, L"restart.txt").has_value(), "watch restarted");
}

template<class Function> void reject(Function function, const char* message) {
    bool rejected = false;
    try { function(); }
    catch (const Failed&) { rejected = true; }
    require(rejected, message);
}

void guard_checks(const Rules& rules, const fs::path& stub) {
    const Fixture fixture;
    const auto repo = fixture.path / L"repo with spaces";
    const auto home = fixture.path / L"codex-home";
    const auto external = fixture.path / L"sample.ps1";
    const CodexScope scope{home, fixture.path / L"managed", fixture.path / L"user-agents"};
    write(repo / L".git/config", "[core]\n");
    write(repo / L"AGENTS.md", "Synthetic input.\n");
    write(home / L"config.toml", "model = \"fixture\"\n");
    write(external, "# inert reference fixture\n");
    State state(fixture.path / L"state");
    require(!state.baseline(repo), "guard must not create baseline");

    const Fixture trusted_installation(fs::temp_directory_path());
    const auto native_cli = trusted_installation.path / L"codex.exe";
    fs::copy_file(stub, native_cli);
    const auto choice = trust_codex(native_cli, repo);
    state.save_agent(choice);
    const auto restored = state.agent();
    require(restored && restored->executable == choice.executable && restored->hash == choice.hash,
            "trusted executable settings");
    auto replaced = choice;
    replaced.hash = std::string(64, '0');
    reject([&] { prepare_agent(replaced, repo); }, "changed executable rejected");
    reject([&] { trust_codex(fixture.path / L"missing.exe", repo); }, "invalid executable rejected");
    const auto spoof_repo = fixture.path / L"untrusted-repo";
    write(spoof_repo / L".git/config", "[core]\n");
    const auto spoof = spoof_repo / L"codex.exe";
    fs::copy_file(stub, spoof);
    reject([&] { trust_codex(spoof, spoof_repo); }, "repository executable rejected");
    reject([&] { trust_codex(spoof, repo); }, "other repository executable rejected");

    MessageWindow window;
    require(window.handle, "guard monitor window");
    auto monitor = std::make_shared<DirectoryWatch>(repo, window.handle, change_message, 9);
    auto inspect_guard = [&](const std::set<Approval>& approvals = {}, std::stop_token stop = {}) {
        Preflight prepared;
        prepared.agent = prepare_agent(choice, repo, stop);
        prepared.fence.add(monitor);
        for (auto& watch : guard_watches(repo, scope, approvals, window.handle, change_message, 10))
            prepared.fence.add(std::move(watch));
        prepared.report = scan(repo, rules, approvals, state.baseline(repo), stop, &scope);
        return prepared;
    };
    {
        const auto start = std::chrono::steady_clock::now();
        auto prepared = inspect_guard();
        const auto inspected = std::chrono::steady_clock::now();
        require(launch_policy(prepared.report).decision == LaunchDecision::allow, "clean preflight policy");
        require(!state.baseline(repo), "preflight does not create baseline");
        reject([&] { state.approve(repo, prepared.report); }, "preflight is not a baseline candidate");
        if (!prepared.fence.current()) {
            for (const auto& [watch, before] : prepared.fence.checkpoints) {
                const auto after = watch->revision();
                if (after != before) {
                    const auto event = watch->take();
                    std::cerr << "watch revision " << before << " -> "
                              << (after ? std::to_string(*after) : "unavailable") << ' ';
                    if (event) std::cerr << static_cast<int>(event->type) << ' '
                                         << utf8(std::wstring_view(event->name.data(), event->length));
                    std::cerr << '\n';
                }
            }
        }
        require(prepared.fence.current(), "clean preflight still current");
        AgentProcess running(window.handle, change_message + 1);
        const auto request = std::chrono::steady_clock::now();
        running.attach(launch_guarded(prepared, {}));
        const auto started = std::chrono::steady_clock::now();
        std::cout << "preflight_ms=" << std::chrono::duration<double, std::milli>(inspected - start).count()
                  << " spawn_ms=" << std::chrono::duration<double, std::milli>(started - request).count() << '\n';
        require(running.active(), "guard tracks already running process");
        const auto created_at = GetTickCount64();
        while (running.active() && GetTickCount64() - created_at < 3000) Sleep(10);
        require(!running.active(), "agent lifecycle");
        require(fs::exists(repo / L"guard-stub-observed.txt"), "verified working directory and no prompt argument");
    }
    const auto marker = repo / L"guard-stub-observed.txt";
    fs::remove(marker);
    while (read_watch(window.handle, 9, *monitor, 40)) {}
    {
        auto prepared = inspect_guard();
        write(repo / L"AGENTS.md", "Changed immediately before launch.\n");
        require(read_watch(window.handle, 9, *monitor, 2000).has_value(), "prelaunch change event");
        reject([&] { launch_guarded(prepared, {}); }, "changed preflight rejected");
        require(!fs::exists(marker), "stale preflight did not spawn");
    }
    {
        WatchFence fence;
        fence.add(monitor);
        write(repo / L"AGENTS.md", "Changed while scanning.\n");
        (void)scan(repo, rules, {}, {}, {}, &scope);
        require(read_watch(window.handle, 9, *monitor, 2000).has_value() && !fence.current(),
                "preflight invalidation during scan");
    }
    {
        const auto aliases = repo / L"alias-data";
        fs::create_directories(aliases / L"target0");
        fs::create_directories(aliases / L"target1");
        const auto name = aliases / L"current";
        require(CreateSymbolicLinkW(name.c_str(), (aliases / L"target0").c_str(),
            SYMBOLIC_LINK_FLAG_DIRECTORY | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE), "guard alias fixture");
        while (read_watch(window.handle, 9, *monitor, 40)) {}
        auto prepared = inspect_guard();
        require(launch_policy(prepared.report).decision == LaunchDecision::allow, "covered sibling alias permits preflight");
        require(RemoveDirectoryW(name.c_str()) && CreateSymbolicLinkW(name.c_str(), (aliases / L"target1").c_str(),
            SYMBOLIC_LINK_FLAG_DIRECTORY | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE), "retarget guard alias");
        require(read_watch(window.handle, 9, *monitor, 2000).has_value(), "alias retarget watch event");
        reject([&] { launch_guarded(prepared, {}); }, "alias retarget invalidates preflight");
        require(!fs::exists(marker), "alias change did not spawn agent");
        require(RemoveDirectoryW(name.c_str()), "remove guard alias");
    }
    std::stop_source stop;
    stop.request_stop();
    bool canceled = false;
    try { (void)inspect_guard({}, stop.get_token()); }
    catch (const Canceled&) { canceled = true; }
    require(canceled && !fs::exists(marker), "canceled preflight does not spawn");

    write(home / L"config.toml", "[mcp_servers.fixture]\nurl = 'https://example.invalid/mcp'\n");
    while (read_watch(window.handle, 9, *monitor, 40)) {}
    std::set<std::string> exception;
    {
        const auto prepared = inspect_guard();
        const auto policy = launch_policy(prepared.report);
        require(policy.decision == LaunchDecision::review && !policy.findings.empty(), "global MCP prompts review");
        exception = policy.findings;
        reject([&] { launch_guarded(prepared, {}); }, "suspicious finding requires exception");
        state.guard_audit(repo, GuardAudit::exception_approved, exception);
        require(prepared.fence.current(), "exception preflight still current after audit");
        auto process = launch_guarded(prepared, exception);
        require(WaitForSingleObject(process.value, 3000) == WAIT_OBJECT_0 && fs::exists(marker),
                "exact exception can launch");
    }
    fs::remove(marker);
    while (read_watch(window.handle, 9, *monitor, 40)) {}
    write(home / L"config.toml", "[mcp_servers.fixture]\nurl = 'https://example.invalid/another'\n");
    {
        const auto prepared = inspect_guard();
        require(launch_policy(prepared.report).findings != exception, "exception bound to file hash");
        reject([&] { launch_guarded(prepared, exception); }, "old exception rejected");
    }
    write(home / L"config.toml", "sandbox_mode = 'danger-full-access'\n");
    {
        const auto prepared = inspect_guard();
        require(launch_policy(prepared.report).decision == LaunchDecision::block, "critical config blocked");
        reject([&] { launch_guarded(prepared, {}); }, "critical config cannot spawn");
    }

    write(home / L"config.toml", "broken TOML line\n");
    require(launch_policy(inspect_guard().report).decision == LaunchDecision::block,
            "malformed global configuration blocks launch");
    write(home / L"config.toml", "model = 'fixture'\n");
    write(home / L"mcp.json", "{\"mcpServers\":{\"fixture\":{\"command\":\"" +
        utf8(native_cli.generic_wstring()) + "\", \"args\":[\"" + utf8(external.generic_wstring()) + "\"]}}}");
    {
        const auto prepared = inspect_guard();
        require(has_request(prepared.report, external, false), "external script requires authorization");
        require(launch_policy(prepared.report).decision == LaunchDecision::block, "unresolved external scope");
    }
    {
        const auto prepared = inspect_guard({{external, false}, {native_cli, false}});
        require(prepared.report.snapshot.files.contains(L"@ " + external.native()), "approved outside script inspected");
        require(launch_policy(prepared.report).decision == LaunchDecision::review, "approved scope still needs exception");
    }
    require(!fs::exists(marker), "fixture commands were never executed by inspection");

    const auto corrupt = fixture.path / L"state" / (wide(sha256(utf8(repo.native()))) + L".baseline");
    write(corrupt, "invalid baseline\n");
    reject([&] { inspect_guard(); }, "corrupt baseline denies preflight");
    require(!fs::exists(marker), "corrupted baseline did not spawn");
}

void benchmark(const Rules& rules) {
    const Fixture fixture;
    const auto repo = fixture.path / L"benchmark";
    write(repo / L".git/config", "[core]\n");
    for (int index = 0; index < 400; ++index)
        write(repo / L".codex" / (std::to_wstring(index) + L".txt"), std::string(4096, 'x'));
    {
        std::ofstream big(repo / L"bootstrap.js", std::ios::binary);
        const std::string block(65536, 'x');
        for (int i = 0; i < 1024; ++i) big.write(block.data(), block.size());
        require(static_cast<bool>(big), "large fixture write");
    }
    const auto process_cpu = [] {
        FILETIME created{}, exited{}, kernel{}, user{};
        require(GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user), "measure CPU");
        const auto ticks = [](FILETIME t) { return (static_cast<ULONGLONG>(t.dwHighDateTime) << 32) + t.dwLowDateTime; };
        return ticks(kernel) + ticks(user);
    };
    const auto start_cpu = process_cpu();
    const auto start = std::chrono::steady_clock::now();
    const auto result = scan(repo, rules);
    const auto cpu_seconds = static_cast<double>(process_cpu() - start_cpu) / 10000000;
    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    require(!result.complete && result.snapshot.files.size() == 402 && has_reason(result, Reason::incomplete),
            "large content is hashed while text coverage remains incomplete");
    const auto& large = result.snapshot.files.at(L"bootstrap.js");
    require(large.bytes == 64ull * 1024 * 1024 && large.shape.empty(), "streamed large file");
    PROCESS_MEMORY_COUNTERS memory{};
    memory.cb = sizeof memory;
    require(GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof memory), "measure memory");
    std::cout << result.snapshot.files.size() << " files, " << result.bytes << " bytes, "
              << elapsed << " s wall, " << cpu_seconds << " s CPU, " << result.bytes / (1024.0 * 1024.0 * elapsed) << " MiB/s, "
              << memory.WorkingSetSize / 1024 << " KiB working set, "
              << memory.PeakWorkingSetSize / 1024 << " KiB peak working set\n";
}
}
int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    try {
        const auto rules = Rules::load(argv[1]);
        if (argc > 3 && std::wstring_view(argv[2]) == L"--diagnose") diagnose(rules, argv[3]);
        else if (argc > 2 && std::wstring_view(argv[2]) == L"--compatibility") compatibility_checks(rules);
        else if (argc > 2 && std::wstring_view(argv[2]) == L"--capacity") capacity_checks(rules);
        else if (argc > 2 && std::wstring_view(argv[2]) == L"--benchmark") benchmark(rules);
        else if (argc > 2 && (std::wstring_view(argv[2]) == L"--github" ||
                             std::wstring_view(argv[2]) == L"--github-benchmark")) {
            const Fixture fixture;
            github_checks(rules, fixture.path, std::wstring_view(argv[2]) == L"--github-benchmark");
        }
        else if (argc > 2 && std::wstring_view(argv[2]) == L"--watch") watch_checks();
        else if (argc > 3 && std::wstring_view(argv[2]) == L"--guard") guard_checks(rules, argv[3]);
        else checks(rules);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
