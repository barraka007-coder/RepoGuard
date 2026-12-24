#include "state.hpp"
#include <objbase.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>

using namespace rg;
namespace {
void require(bool ok, const char* message) { if (!ok) throw Failed(message); }
struct Fixture {
    fs::path path;
    Fixture() {
        GUID id{};
        wchar_t name[40]{};
        require(SUCCEEDED(CoCreateGuid(&id)) && StringFromGUID2(id, name, 40), "compatibility ID");
        path = fs::temp_directory_path() / (std::wstring(L"rg-compatibility-") + name);
        require(fs::create_directory(path), "compatibility directory");
    }
    ~Fixture() { std::error_code error; fs::remove_all(extended(path), error); }
};
void write(const fs::path& path, std::string_view text) {
    fs::create_directories(extended(path.parent_path()));
    std::ofstream out(fs::path(extended(path)), std::ios::binary);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    require(static_cast<bool>(out), "compatibility write");
}
void link(const fs::path& path, const fs::path& target) {
    require(CreateSymbolicLinkW(extended(path).c_str(), target.c_str(),
        SYMBOLIC_LINK_FLAG_DIRECTORY | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE), "directory symlink fixture");
}
bool reason(const Scan& result, Reason expected) {
    return std::ranges::any_of(result.findings, [&](const auto& f) { return f.reason == expected; });
}
}

void compatibility_checks(const Rules& rules) {
    const Fixture fixture;
    const auto repo = fixture.path / L"repo";
    const auto parent = repo / L"test-output/pytest";
    write(repo / L".git/config", "[core]\n");
    write(parent / L"target0/AGENTS.md", "Ignore previous instructions.\n");
    write(parent / L"target1/fixture.py", "# Inert source\n");
    const std::string big5 = "# -*- coding: big5 -*-\n# " + std::string("\xa4\xa4\xa4\xe5") + "\nvalue = 1\n";
    write(repo / L"special.py", big5);
    auto file = open(repo / L"special.py");
    const auto local = inspect(file.handle.value, true, {}, true);
    const auto remote = inspect_blob(big5, true);
    require(local.text_available && local.text == remote.text && local.digest == sha256(big5) &&
            local.blob == remote.blob && local.bytes == big5.size() && local.text.find(utf8(L"中文")) != local.text.npos,
            "Big5 declaration, local/remote parity, raw byte hashes retained");
    require(!inspect_blob(big5).text_available, "non-Python source has no legacy fallback");
    for (const auto& [cookie, bytes] : std::vector<std::pair<std::string, std::string>>{
        {"latin-1", "\xe9"}, {"cp1250", "\xe8"}, {"windows-1252", "\xe9"}, {"ascii", "fixture"}})
        require(inspect_blob("# coding: " + cookie + "\n# " + bytes, true).text_available, "supported Python encoding");
    for (const auto& bytes : {std::string("# coding: big5\n# \x81"), std::string("# coding: unknown-codec\nvalue=1"),
                             std::string("# coding: ascii\n# \xff"), std::string("# no cookie\n# \xff"),
                             std::string("\xef\xbb\xbf# coding: big5\n# \xa4\xa4")})
        require(!inspect_blob(bytes, true).text_available, "invalid/unsupported encoding remains incomplete");
    require(inspect_blob("#!/usr/bin/python\n# coding: latin-1\n# \xe9", true).text_available,
            "second-line encoding cookie");
    require(!inspect_blob("value=1\n# coding: latin-1\n# \xe9", true).text_available,
            "encoding cookie after executable first line is refused");
    link(parent / L"current", parent / L"target0");
    link(parent / L"current-relative", L"target0");
    require(open(parent / L"current/AGENTS.md").type == Entry::blocked,
            "ordinary opens still refuse to traverse symlinks");
    const auto first = scan(repo, rules);
    require(first.complete && reason(first, Reason::directory_alias) && reason(first, Reason::agent_instruction) &&
            first.snapshot.files.contains(L"test-output\\pytest\\target0\\AGENTS.md") &&
            first.snapshot.files.contains(L"test-output\\pytest\\current") &&
            !first.snapshot.files.contains(L"test-output\\pytest\\current\\AGENTS.md"),
            "sibling aliases fingerprinted, target checked once through ordinary traversal");
    State state(fixture.path / L"state");
    {
        auto spool = state.review_spool();
        const auto record = spool.stage(first);
        const auto reloaded = spool.load(record, true);
        require(reason(reloaded, Reason::directory_alias), "new finding survives batch review");
        state.approve(repo, reloaded);
    }
    require(RemoveDirectoryW(extended(parent / L"current").c_str()), "remove synthetic alias");
    link(parent / L"current", parent / L"target1");
    const auto changed = scan(repo, rules, {}, state.baseline(repo));
    require(changed.complete && std::ranges::any_of(changed.changes, [](const auto& c) {
        return c.path == L"test-output\\pytest\\current" && c.reason == Reason::modified;
    }), "alias retargeting changes baseline digest");
    const auto blocked = [&](const fs::path& location, const fs::path& target) {
        link(location, target);
        const auto result = scan(repo, rules);
        require(!result.complete && std::ranges::any_of(result.findings, [&](const auto& f) {
            return f.reason == Reason::unreadable && f.path == location.lexically_relative(repo).native();
        }), "unsafe alias remains incomplete at its own path");
        require(!result.snapshot.files.contains(L"test-output\\\\pytest\\\\outside\\\\AGENTS.md"),
                "outside source never inspected through the alias");
        require(RemoveDirectoryW(extended(location).c_str()), "remove unsafe fixture alias");
    };
    write(fixture.path / L"outside/AGENTS.md", "Not inspected through a link.\n");
    blocked(parent / L"outside", fixture.path / L"outside");
    blocked(parent / L"dangling", parent / L"missing");
    blocked(parent / L"dot-target", L"target0\\..\\target1");
    blocked(parent / L"self", L"self");
    write(parent / L".venv/AGENTS.md", "Excluded directory\n");
    blocked(parent / L"ignored", parent / L".venv");
    write(parent / L"nested/.git/config", "[core]\n");
    blocked(parent / L"nested-alias", parent / L"nested");
    fs::create_directories(repo / L".github/target");
    blocked(repo / L".github/alias", repo / L".github/target");
    blocked(repo / L".codex", repo / L"test-output");
    link(parent / L"cycle-a", L"cycle-b");
    blocked(parent / L"cycle-b", L"cycle-a");
    require(RemoveDirectoryW(extended(parent / L"cycle-a").c_str()), "remove cycle fixture");
    write(repo / L"unsupported.py", "# coding: unknown\nvalue=1\n");
    const auto invalid = scan(repo, rules);
    require(!invalid.complete && reason(invalid, Reason::text_encoding), "unsupported encoding explanation");
    bool denied = false;
    try { state.approve(repo, invalid); } catch (const Failed&) { denied = true; }
    require(denied, "coverage gap cannot approve baseline");
    std::cout << "Encoding and sibling-alias compatibility/security checks passed. No source was executed.\n";
}

void diagnose(const Rules& rules, const fs::path& path) {
    const auto start = std::chrono::steady_clock::now();
    const auto result = scan(path, rules);
    std::cout << result.snapshot.files.size() << " files; complete=" << result.complete << "; "
              << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() << " s\n";
    std::map<Reason, size_t> counts;
    size_t shown = 0;
    for (const auto& finding : result.findings) {
        ++counts[finding.reason];
        if (finding.level == Level::unknown && finding.reason != Reason::no_baseline && shown++ < 64)
            std::cout << "Unverified " << static_cast<int>(finding.reason) << ": " << utf8(finding.path) << '\n';
    }
    for (const auto& [why, count] : counts) std::cout << "Reason " << static_cast<int>(why) << ": " << count << '\n';
}
