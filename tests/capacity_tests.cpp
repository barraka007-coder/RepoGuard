#include "state.hpp"
#include "limits.hpp"
#include <psapi.h>
#include <objbase.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>

using namespace rg;
namespace {
void require(bool ok, const char* message) { if (!ok) throw Failed(message); }
struct Fixture {
    fs::path path;
    Fixture() {
        GUID id{};
        wchar_t name[40]{};
        require(SUCCEEDED(CoCreateGuid(&id)) && StringFromGUID2(id, name, 40), "capacity fixture ID");
        path = fs::temp_directory_path() / (std::wstring(L"rg-capacity-") + name);
        require(fs::create_directory(path), "capacity fixture directory");
    }
    ~Fixture() {
        std::error_code error;
        fs::remove_all(extended(path), error);
        if (error) std::cerr << "Capacity fixture cleanup failed\n";
    }
};
void write(const fs::path& path, std::string_view text) {
    fs::create_directories(extended(path.parent_path()));
    std::ofstream out(fs::path(extended(path)), std::ios::binary);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    require(static_cast<bool>(out), "capacity fixture write");
}
double elapsed(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}
ULONGLONG cpu() {
    FILETIME created{}, exited{}, kernel{}, user{};
    require(GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user), "capacity CPU measurement");
    return (static_cast<ULONGLONG>(kernel.dwHighDateTime) << 32) + kernel.dwLowDateTime +
           (static_cast<ULONGLONG>(user.dwHighDateTime) << 32) + user.dwLowDateTime;
}
}

void capacity_checks(const Rules& rules) {
    const Fixture fixture;
    State state(fixture.path / L"state");
    const auto projects = fixture.path / L"projects";
    for (unsigned i = 0; i < 2200; ++i)
        write(projects / std::to_wstring(i) / L".git/config", "[core]\n");
    const auto catalog_start = std::chrono::steady_clock::now();
    const auto discovered = discover(projects, {}, false);
    require(discovered.complete && discovered.repositories.size() == 2200, "discovery beyond 2048 repositories");
    state.save_watched_repositories(discovered.repositories);
    require(state.watched_repositories() == discovered.repositories, "large watched catalog round trip");
    std::cout << "2200 repositories discovered and watch choices persisted: " << elapsed(catalog_start) << " s\n";

    const auto repo = fixture.path / L"large";
    write(repo / L".git/config", "[core]\n");
    for (unsigned i = 0; i < 25000; ++i)
        write(repo / L".github/workflows" / (std::to_wstring(i) + L".yml"),
              "jobs:\n  fixture:\n    steps:\n      - uses: sample/action@v1\n");
    write(repo / L".venv-custom/Lib/site-packages/fixture.py", std::string(310000, '#'));
    std::string config = "{\"tasks\":[{";
    for (unsigned i = 0; i < 25000; ++i) config += "\"field" + std::to_string(i) + "\":\"value\",";
    config += "\"runOn\":\"folderOpen\"}]}";
    write(repo / L".vscode/tasks.json", config);
    const auto start = std::chrono::steady_clock::now();
    const auto start_cpu = cpu();
    auto reviewed = scan(repo, rules);
    const auto scan_time = elapsed(start);
    const auto scan_cpu = static_cast<double>(cpu() - start_cpu) / 10000000;
    require(reviewed.complete && reviewed.snapshot.files.size() == 25003, "scan beyond 12000 files");
    require(reviewed.findings.size() > 25000, "scan beyond 10000 findings");
    require(std::ranges::none_of(reviewed.findings, [](const auto& item) {
        return item.reason == Reason::incomplete || item.reason == Reason::malformed;
    }), "large text and configuration parsed without a coverage gap");
    const auto save_start = std::chrono::steady_clock::now();
    {
        auto spool = state.review_spool();
        const auto record = spool.stage(reviewed);
        const auto detail = spool.load(record, true);
        require(detail.findings.size() == reviewed.findings.size() &&
                detail.changes.size() == reviewed.changes.size() && detail.snapshot.files.size() == 25003,
                "large review details round trip");
        require(!state.baseline(repo), "large review never implicitly approved");
        state.approve(repo, spool.load(record, false));
    }
    auto baseline = state.baseline(repo);
    require(baseline && baseline->files.size() == 25003, "large baseline round trip");
    const auto unchanged = scan(repo, rules, {}, std::move(baseline));
    require(unchanged.complete && unchanged.changes.empty(), "large unchanged baseline comparison");
    std::cout << reviewed.snapshot.files.size() << " files, " << reviewed.findings.size() << " findings: "
              << scan_time << " s scan, " << scan_cpu << " s CPU, " << elapsed(save_start)
              << " s review/save/reload/rescan\n";

    // Exercise the old 16 MiB persistence boundary without creating long paths on disk.
    Scan metadata;
    metadata.snapshot.scope = reviewed.snapshot.scope;
    const std::wstring prefix(700, L'x');
    for (unsigned i = 0; i < 30000; ++i)
        metadata.snapshot.files.emplace(prefix + std::to_wstring(i), Stamp{sha256("fixture"), "C", 8});
    const auto large_state_root = fixture.path / L"metadata-only";
    state.approve(large_state_root, metadata);
    const auto saved = fixture.path / L"state" / (wide(sha256(utf8(large_state_root.native()))) + L".baseline");
    require(fs::file_size(saved) > 16 * 1024 * 1024, "baseline exceeds old byte cap");
    const auto restored = state.baseline(large_state_root);
    require(restored && restored->files.size() == 30000, "baseline above 16 MiB loads completely");
    metadata.previous = restored;
    state.approve(large_state_root, metadata);
    std::cout << "Large metadata baseline: " << fs::file_size(saved) << " bytes; stale-checked replacement passed\n";

    // Inclusive text boundary, local/remote parity, stream cancellation, fail-closed overflow.
    const auto text_path = fixture.path / L"boundary.txt";
    {
        std::string text(limits::text_bytes, '#');
        write(text_path, text);
        auto file = open(text_path);
        const auto local = inspect(file.handle.value, false, {});
        const auto remote = inspect_blob(std::move(text));
        require(local.text_available && remote.text_available && local.digest == remote.digest,
                "16 MiB local and remote text boundary");
    }
    write(repo / L"boundary.py", std::string(limits::text_bytes + 1, '#'));
    const auto overflow = scan(repo, rules);
    require(!overflow.complete && std::ranges::any_of(overflow.findings, [](const auto& item) {
        return item.reason == Reason::incomplete && item.rule.starts_with("LIMIT-TEXT:");
    }), "oversized text remains explicitly unverified");
    bool denied = false;
    try { State(fixture.path / L"denied-state").approve(repo, overflow); } catch (const Failed&) { denied = true; }
    require(denied, "incomplete or stale result cannot replace baseline");
    std::stop_source stop;
    std::jthread canceler([&] { Sleep(20); stop.request_stop(); });
    const auto cancel_start = std::chrono::steady_clock::now();
    bool canceled = false;
    try { (void)scan(repo, rules, {}, {}, stop.get_token()); } catch (const Canceled&) { canceled = true; }
    require(canceled, "large repository scan cancellation");
    std::cout << "Active large scan cancellation: " << elapsed(cancel_start) << " s\n";
    PROCESS_MEMORY_COUNTERS memory{sizeof memory};
    require(GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof memory), "capacity memory measurement");
    std::cout << "Capacity test process peak working set (includes fixtures and test copies): "
              << memory.PeakWorkingSetSize / 1024 << " KiB\n";
}
