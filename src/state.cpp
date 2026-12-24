#include "state.hpp"
#include "limits.hpp"
#include <bcrypt.h>
#include <shlobj.h>
#include <algorithm>
#include <charconv>
#include <iomanip>
#include <limits>
#include <sstream>

namespace rg {
namespace {
constexpr auto state_limit = limits::state_bytes;
constexpr auto catalog_limit = limits::repositories;

fs::path app_directory() {
    PWSTR local = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DONT_VERIFY, nullptr, &local)))
        throw Failed("local state");
    const fs::path path(local);
    CoTaskMemFree(local);
    return path / L"RepoGuard";
}
Opened state_directory(const fs::path& path) {
    auto parent = open(path.parent_path());
    if (parent.type != Entry::directory) throw Failed("state parent");
    auto dir = child(parent.handle.value, path.filename().native());
    if (dir.type == Entry::missing) {
        if (!CreateDirectoryW(extended(path).c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
            throw Failed("create state");
        dir = child(parent.handle.value, path.filename().native());
    }
    if (dir.type != Entry::directory) throw Failed("state directory");
    return open(path);
}
std::optional<std::string> load(HANDLE dir, std::wstring_view name, size_t limit = 16 * 1024 * 1024) {
    auto file = child(dir, name);
    if (file.type == Entry::missing) return {};
    if (file.type != Entry::file) throw Failed("state read");
    return read_small(file.handle.value, limit);
}
std::wstring temporary_name(std::wstring_view prefix) {
    unsigned char random[16]{};
    if (BCryptGenRandom(nullptr, random, sizeof random, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        throw Failed("state random");
    std::wstring filename(prefix);
    for (auto byte : random) {
        filename += L"0123456789abcdef"[byte >> 4];
        filename += L"0123456789abcdef"[byte & 15];
    }
    return filename;
}
void save(const fs::path& dir, std::wstring_view name, std::string_view text) {
    if (text.size() > state_limit) throw Failed("state size");
    const auto temp = extended(dir / temporary_name(L".pending-"));
    const auto destination = extended(dir / name);
    Handle file(CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!file) throw Failed("state temp");
    DWORD wrote = 0;
    const bool ready = WriteFile(file.value, text.data(), static_cast<DWORD>(text.size()), &wrote, nullptr) &&
        wrote == text.size() && FlushFileBuffers(file.value);
    const auto write_error = ready ? 0ul : GetLastError();
    file = {};
    if (ready && MoveFileExW(temp.c_str(), destination.c_str(),
                             MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return;
    const auto error = ready ? GetLastError() : write_error;
    DeleteFileW(temp.c_str());
    throw Failed(std::string(ready ? "state replace: " : "state flush: ") + std::to_string(error));
}
class Lock {
    Handle mutex_;
public:
    explicit Lock(const fs::path& directory) : mutex_(CreateMutexW(nullptr, FALSE,
        (L"Local\\RepoGuard-" + wide(sha256(utf8(directory.native())))).c_str())) {
        if (!mutex_) throw Failed("state lock");
        const auto result = WaitForSingleObject(mutex_.value, 1000);
        if (result != WAIT_OBJECT_0 && result != WAIT_ABANDONED) throw Failed("state busy");
    }
    ~Lock() { ReleaseMutex(mutex_.value); }
};
std::wstring baseline_name(const fs::path& path) { return wide(sha256(utf8(path.native()))) + L".baseline"; }
std::string serialize(const Snapshot& snapshot) {
    if (snapshot.files.size() > limits::files) throw Failed("state entry count");
    std::string text = "RG-BASELINE 1\n" + snapshot.scope + '\n';
    for (const auto& [path, stamp] : snapshot.files) {
        text += stamp.hash + '\t' + std::to_string(stamp.bytes) + '\t' + stamp.shape + '\t' + utf8(path) + '\n';
        if (text.size() > state_limit) throw Failed("state size");
    }
    return text;
}
Snapshot parse(const std::string& text) {
    Snapshot snapshot;
    std::istringstream input(text);
    std::string line;
    if (!std::getline(input, line) || line != "RG-BASELINE 1" ||
        !std::getline(input, snapshot.scope) || !hex_digest(snapshot.scope, 64)) throw Failed("state format");
    while (std::getline(input, line)) {
        const auto first = line.find('\t');
        const auto second = line.find('\t', first == line.npos ? first : first + 1);
        const auto third = line.find('\t', second == line.npos ? second : second + 1);
        if (first != 64 || second == line.npos || third == line.npos || third + 1 >= line.size() ||
            snapshot.files.size() >= limits::files || !hex_digest(std::string_view(line).substr(0, first), 64))
            throw Failed("state entry");
        unsigned long long bytes{};
        const auto parsed = std::from_chars(line.data() + first + 1, line.data() + second, bytes);
        const auto shape = line.substr(second + 1, third - second - 1);
        const auto path = wide(std::string_view(line).substr(third + 1));
        if (parsed.ec != std::errc{} || parsed.ptr != line.data() + second || shape.size() > 37 ||
            shape.find_first_not_of("BCAST+") != shape.npos ||
            std::ranges::any_of(path, [](wchar_t ch) { return ch < 32; }) ||
            !snapshot.files.emplace(path, Stamp{line.substr(0, first), shape, bytes}).second)
            throw Failed("state entry");
    }
    return snapshot;
}
}

ReviewRegion ReviewSpool::append(std::string_view text) {
    if (text.size() > std::numeric_limits<DWORD>::max() ||
        text.size() > static_cast<uint64_t>(std::numeric_limits<LONGLONG>::max()) - end_)
        throw Failed("review record size");
    const ReviewRegion region{end_, static_cast<DWORD>(text.size())};
    LARGE_INTEGER offset{};
    offset.QuadPart = static_cast<LONGLONG>(region.offset);
    DWORD written = 0;
    if (!SetFilePointerEx(file_.value, offset, nullptr, FILE_BEGIN) ||
        !WriteFile(file_.value, text.data(), region.size, &written, nullptr) || written != region.size)
        throw Failed("review write");
    end_ += region.size;
    return region;
}

std::string ReviewSpool::read(ReviewRegion region) {
    if (region.offset > end_ || region.size > end_ - region.offset) throw Failed("review record");
    LARGE_INTEGER offset{};
    offset.QuadPart = static_cast<LONGLONG>(region.offset);
    std::string text(region.size, '\0');
    DWORD count = 0;
    if (!SetFilePointerEx(file_.value, offset, nullptr, FILE_BEGIN) ||
        !ReadFile(file_.value, text.data(), region.size, &count, nullptr) || count != region.size)
        throw Failed("review read");
    return text;
}

StagedReview ReviewSpool::stage(const Scan& reviewed) {
    if (reviewed.guarded || !hex_digest(reviewed.snapshot.scope, 64)) throw Failed("review scope");
    StagedReview entry;
    entry.complete = reviewed.complete;
    entry.snapshot = append(serialize(reviewed.snapshot));
    if (reviewed.previous) entry.previous = append(serialize(*reviewed.previous));

    std::ostringstream rows;
    rows << reviewed.findings.size() << '\n';
    for (const auto& finding : reviewed.findings)
        rows << static_cast<unsigned>(finding.level) << ' ' << static_cast<unsigned>(finding.reason)
             << ' ' << std::quoted(utf8(finding.path)) << ' ' << std::quoted(finding.rule) << '\n';
    rows << reviewed.changes.size() << '\n';
    for (const auto& change : reviewed.changes)
        rows << static_cast<unsigned>(change.reason) << ' ' << std::quoted(utf8(change.path))
             << ' ' << std::quoted(utf8(change.old_path)) << '\n';
    if (!rows) throw Failed("review rows");
    entry.rows = append(std::move(rows).str());
    return entry;
}

Scan ReviewSpool::load(const StagedReview& entry, bool details) {
    Scan reviewed;
    reviewed.complete = entry.complete;
    reviewed.snapshot = parse(read(entry.snapshot));
    if (entry.previous) reviewed.previous = parse(read(*entry.previous));
    if (!details) return reviewed;

    std::istringstream rows(read(entry.rows));
    size_t count = 0;
    if (!(rows >> count) || count > limits::findings) throw Failed("review findings");
    reviewed.findings.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        unsigned level = 0, reason = 0;
        std::string path, rule;
        if (!(rows >> level >> reason >> std::quoted(path) >> std::quoted(rule)) ||
            level > static_cast<unsigned>(Level::prevention) || reason > static_cast<unsigned>(Reason::text_encoding))
            throw Failed("review finding");
        reviewed.findings.push_back({static_cast<Level>(level), static_cast<Reason>(reason), wide(path),
                                     std::move(rule), {}, false});
    }
    if (!(rows >> count) || count > reviewed.snapshot.files.size() +
        (reviewed.previous ? reviewed.previous->files.size() : 0)) throw Failed("review changes");
    reviewed.changes.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        unsigned reason = 0;
        std::string path, old;
        if (!(rows >> reason >> std::quoted(path) >> std::quoted(old)) ||
            reason < static_cast<unsigned>(Reason::added) || reason > static_cast<unsigned>(Reason::renamed))
            throw Failed("review change");
        reviewed.changes.push_back({static_cast<Reason>(reason), wide(path), wide(old)});
    }
    return reviewed;
}

State::State() : State(app_directory()) {}
State::State(fs::path directory) {
    const auto path = local_path(directory);
    if (!path || !path->has_relative_path()) throw Failed("state path");
    directory_ = *path;
}
void State::scope(const fs::path& root) const {
    // Compare using Windows ordinal case-insensitive semantics even on case-sensitive directories.
    const auto overlaps = [](const fs::path& parent, const fs::path& path) {
        auto at = path.begin();
        for (const auto& part : parent) {
            if (at == path.end() || CompareStringOrdinal(part.c_str(), -1, at->c_str(), -1, TRUE) != CSTR_EQUAL)
                return false;
            ++at;
        }
        return true;
    };
    if (overlaps(root, directory_) || overlaps(directory_, root)) throw Failed("state overlaps scan");

    auto normalized = [](const fs::path& path) -> std::optional<fs::path> {
        const auto opened = open(path);
        if (opened.type != Entry::directory) return {};
        std::wstring name(32768, L'\0');
        const auto count = GetFinalPathNameByHandleW(opened.handle.value, name.data(),
            static_cast<DWORD>(name.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_GUID);
        if (!count || count >= name.size()) throw Failed("state path identity");
        name.resize(count);
        return fs::path(name);
    };
    const auto real_root = normalized(root);
    const auto real_parent = normalized(directory_.parent_path());
    if (real_root && real_parent) {
        const auto real_state = *real_parent / directory_.filename();
        if (overlaps(*real_root, real_state) || overlaps(real_state, *real_root))
            throw Failed("state overlaps scan");
    }
}
std::vector<CatalogEntry> State::catalog() const {
    const auto dir = state_directory(directory_);
    const auto text = load(dir.handle.value, L"repositories.tsv", state_limit);
    if (!text) return {};
    std::istringstream input(*text);
    std::string line;
    if (!std::getline(input, line)) throw Failed("catalog format");
    const bool legacy = line == "RG-REPOSITORIES 1";
    if (!legacy && line != "RG-REPOSITORIES 2") throw Failed("catalog format");
    std::vector<CatalogEntry> entries;
    while (std::getline(input, line)) {
        bool watched = false;
        std::string_view value(line);
        if (!legacy) {
            if (!value.starts_with("W\t") && !value.starts_with("R\t")) throw Failed("catalog entry");
            watched = value.front() == 'W';
            value.remove_prefix(2);
        }
        auto path = local_path(fs::path(wide(value)));
        if (!path || !path->has_relative_path() || entries.size() >= catalog_limit) throw Failed("catalog entry");
        scope(*path);
        entries.push_back({std::move(*path), watched});
    }
    if (legacy) {
        if (const auto saved = load(dir.handle.value, L"watch-list.tsv", state_limit)) {
            std::istringstream old(*saved);
            if (!std::getline(old, line) || line != "RG-WATCH 1") throw Failed("watch list");
            size_t watches = 0;
            while (std::getline(old, line)) {
                const auto path = local_path(fs::path(wide(line)));
                if (!path || !path->has_relative_path() || ++watches > catalog_limit) throw Failed("watch list entry");
                const auto entry = std::ranges::find(entries, *path, &CatalogEntry::path);
                if (entry != entries.end()) entry->watched = true;
            }
        }
    }
    return entries;
}
void State::save_catalog(const std::vector<CatalogEntry>& entries) const {
    if (entries.size() > catalog_limit) throw Failed("catalog limit");
    const auto dir = state_directory(directory_);
    std::string text = "RG-REPOSITORIES 2\n";
    for (const auto& entry : entries) {
        text += entry.watched ? "W\t" : "R\t";
        text += utf8(entry.path.native()) + '\n';
    }
    save(directory_, L"repositories.tsv", text);
}
std::vector<fs::path> State::repositories() const {
    std::vector<fs::path> paths;
    for (auto& entry : catalog()) paths.push_back(std::move(entry.path));
    return paths;
}
void State::save_repositories(const std::vector<fs::path>& paths) const {
    Lock lock(directory_);
    auto entries = catalog();
    for (const auto& path : paths) {
        auto normalized = local_path(path);
        if (!normalized || !normalized->has_relative_path()) throw Failed("catalog entry");
        if (std::ranges::find(entries, *normalized, &CatalogEntry::path) != entries.end()) continue;
        scope(*normalized);
        entries.push_back({std::move(*normalized), false});
    }
    save_catalog(entries);
}
void State::remove_repositories(const std::vector<fs::path>& paths) const {
    Lock lock(directory_);
    auto entries = catalog();
    std::erase_if(entries, [&](const CatalogEntry& entry) {
        return std::ranges::find(paths, entry.path) != paths.end();
    });
    save_catalog(entries);
}
ReviewSpool State::review_spool() const {
    // Match the state files' validated parent boundary. The kernel deletes the scratch file on close.
    const auto dir = state_directory(directory_);
    const auto path = extended(directory_ / temporary_name(L".review-"));
    Handle file(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!file) throw Failed("review open");
    return ReviewSpool(std::move(file));
}

std::optional<Snapshot> State::baseline(const fs::path& root) const {
    scope(root);
    const auto dir = state_directory(directory_);
    if (dir.type != Entry::directory) throw Failed("state path");
    const auto text = load(dir.handle.value, baseline_name(root), state_limit);
    return text ? std::optional(parse(*text)) : std::nullopt;
}
std::optional<AgentChoice> State::agent() const {
    const auto dir = state_directory(directory_);
    const auto data = load(dir.handle.value, L"agent.tsv");
    if (!data) return {};
    std::istringstream input(*data);
    std::string version, hash, path, extra;
    if (!std::getline(input, version) || version != "RG-AGENT 1" ||
        !std::getline(input, hash) || !hex_digest(hash, 64) ||
        !std::getline(input, path) || std::getline(input, extra)) throw Failed("agent settings");
    const auto normalized = local_path(fs::path(wide(path)));
    if (!normalized || !normalized->has_relative_path()) throw Failed("agent settings path");
    return AgentChoice{*normalized, std::move(hash)};
}

void State::save_agent(const AgentChoice& choice) const {
    if (!local_path(choice.executable) || !hex_digest(choice.hash, 64)) throw Failed("agent settings");
    Lock lock(directory_);
    const auto dir = state_directory(directory_);
    if (dir.type != Entry::directory) throw Failed("state directory");
    save(directory_, L"agent.tsv", "RG-AGENT 1\n" + choice.hash + '\n' + utf8(choice.executable.native()) + '\n');
}

void State::guard_audit(const fs::path& root, GuardAudit event, const std::set<std::string>& findings) const {
    Lock lock(directory_);
    const auto dir = state_directory(directory_);
    if (dir.type != Entry::directory) throw Failed("state directory");
    constexpr std::string_view header = "RG-GUARD 1\n";
    constexpr size_t limit = 512 * 1024;
    auto text = load(dir.handle.value, L"guard-history.tsv").value_or(std::string(header));
    if (!text.starts_with(header)) throw Failed("guard history format");
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    const auto time = (static_cast<uint64_t>(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    constexpr std::string_view labels[] = {"denied", "canceled", "exception-approved", "authorized", "started",
                                          "failed", "changed"};
    const auto prefix = std::to_string(time) + '\t' + sha256(utf8(root.native())) + '\t' +
                        std::string(labels[static_cast<size_t>(event)]);
    if (findings.empty()) text += prefix + '\n';
    for (const auto& id : findings) {
        if (!hex_digest(id, 64)) throw Failed("guard history finding");
        text += prefix + '\t' + id + '\n';
    }
    if (text.size() > limit) {
        const auto boundary = text.find('\n', text.size() - limit + header.size());
        text.erase(header.size(), boundary - header.size() + 1);
    }
    save(directory_, L"guard-history.tsv", text);
}

namespace {
std::wstring remote_name(const GitHubTarget& target) {
    if (!github_repo(target.repo.identity()) || target.branch.empty()) throw Failed("remote baseline identity");
    return wide(sha256(target.repo.identity() + '\n' + target.branch)) + L".remote-baseline";
}
std::string serialize_remote(std::string_view commit, const Snapshot& snapshot) {
    if (!hex_digest(commit, 40)) throw Failed("remote baseline commit");
    return std::string(commit) + '\n' + serialize(snapshot);
}
}
std::optional<RemoteSnapshot> State::remote_baseline(const GitHubTarget& target) const {
    const auto dir = state_directory(directory_);
    const auto text = load(dir.handle.value, remote_name(target), state_limit);
    if (!text) return {};
    if (text->size() < 42 || (*text)[40] != '\n' || !hex_digest(std::string_view(*text).substr(0, 40), 40))
        throw Failed("remote baseline format");
    return RemoteSnapshot{text->substr(0, 40), parse(text->substr(41))};
}
void State::approve_remote(const GitHubReport& report) const {
    if (!report.scan.complete || !hex_digest(report.commit, 40) || !hex_digest(report.scan.snapshot.scope, 64))
        throw Failed("incomplete remote scan");
    Lock lock(directory_);
    const auto dir = state_directory(directory_);
    const auto name = remote_name(report.target);
    const auto actual = load(dir.handle.value, name, state_limit);
    const auto expected = report.scan.previous ?
        std::optional(serialize_remote(report.previous_commit, *report.scan.previous)) : std::nullopt;
    if (actual != expected) throw Failed("remote baseline changed");
    save(directory_, name, serialize_remote(report.commit, report.scan.snapshot));
}

std::vector<fs::path> State::watched_repositories() const {
    std::vector<fs::path> paths;
    for (auto& entry : catalog()) if (entry.watched) paths.push_back(std::move(entry.path));
    return paths;
}
void State::save_watched_repositories(const std::vector<fs::path>& paths) const {
    if (paths.size() > catalog_limit) throw Failed("catalog limit");
    Lock lock(directory_);
    auto entries = catalog();
    for (auto& entry : entries) entry.watched = false;
    for (const auto& path : paths) {
        auto normalized = local_path(path);
        if (!normalized || !normalized->has_relative_path()) throw Failed("watch path");
        const auto entry = std::ranges::find(entries, *normalized, &CatalogEntry::path);
        if (entry != entries.end()) entry->watched = true;
        else {
            scope(*normalized);
            entries.push_back({std::move(*normalized), true});
        }
    }
    save_catalog(entries);
}

void State::approve(const fs::path& root, const Scan& reviewed) const {
    scope(root);
    if (reviewed.guarded || !reviewed.complete || !hex_digest(reviewed.snapshot.scope, 64))
        throw Failed("baseline requires a complete repository scan");
    Lock lock(directory_);
    const auto dir = state_directory(directory_);
    if (dir.type != Entry::directory) throw Failed("state path");
    const auto name = baseline_name(root);
    const auto actual = load(dir.handle.value, name, state_limit);
    const auto expected = reviewed.previous ? std::optional(serialize(*reviewed.previous)) : std::nullopt;
    if (actual != expected) throw Failed("baseline changed");
    save(directory_, name, serialize(reviewed.snapshot));
}
}
