#include "launch.hpp"
#include "limits.hpp"
#include <shlobj.h>
#include <algorithm>
#include <utility>

namespace rg {
namespace {
fs::path known(REFKNOWNFOLDERID id) {
    PWSTR name = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &name))) throw Failed("known folder");
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owned(name, CoTaskMemFree);
    const auto path = local_path(fs::path(owned.get()));
    if (!path) throw Failed("known folder path");
    return *path;
}
std::optional<std::wstring> environment(const wchar_t* name) {
    const auto size = GetEnvironmentVariableW(name, nullptr, 0);
    if (!size) {
        if (GetLastError() == ERROR_ENVVAR_NOT_FOUND) return {};
        throw Failed("agent environment");
    }
    std::wstring value(size, L'\0');
    const auto count = GetEnvironmentVariableW(name, value.data(), size);
    if (!count || count >= size) throw Failed("agent environment");
    value.resize(count);
    return value;
}
bool equal_component(const fs::path& a, const fs::path& b) {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}
bool inside(const fs::path& parent, const fs::path& file) {
    auto part = file.begin();
    for (const auto& item : parent) {
        if (part == file.end() || !equal_component(item, *part)) return false;
        ++part;
    }
    return true;
}
fs::path verified_name(HANDLE file) {
    std::wstring name(32768, L'\0');
    const auto count = GetFinalPathNameByHandleW(file, name.data(), static_cast<DWORD>(name.size()),
                                                FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (count < 4 || count >= name.size() || !name.starts_with(L"\\\\?\\")) throw Failed("agent identity");
    name.resize(count);
    const auto path = local_path(fs::path(name.substr(4)));
    if (!path) throw Failed("agent identity");
    return *path;
}
bool cli_name(const fs::path& name) {
    return equal_component(name, L"codex.exe") || equal_component(name, L"codex-x86_64-pc-windows-msvc.exe");
}
std::pair<fs::path, Opened> pin_image(const fs::path& input, const fs::path& repository) {
    const auto path = local_path(input);
    if (!path || !cli_name(path->filename()) || inside(repository, *path))
        throw Failed("untrusted executable");
    auto image = open(*path);
    if (image.type != Entry::file) throw Failed("agent executable unavailable");
    auto canonical = verified_name(image.handle.value);
    const auto workspace = open(repository);
    if (workspace.type != Entry::directory || inside(verified_name(workspace.handle.value), canonical) ||
        !cli_name(canonical.filename())) throw Failed("untrusted executable");
    for (auto parent = canonical.parent_path(); parent.has_relative_path(); parent = parent.parent_path()) {
        auto directory = open(parent);
        if (directory.type != Entry::directory || equal_component(parent.filename(), L"WindowsApps"))
            throw Failed("packaged or unverified executable");
        const auto marker = child(directory.handle.value, L".git");
        if (marker.type != Entry::missing) throw Failed("executable in repository");
    }
    DWORD type{};
    if (!GetBinaryTypeW(canonical.c_str(), &type) || type != SCS_64BIT_BINARY)
        throw Failed("native x64 executable required");
    return {std::move(canonical), std::move(image)};
}
}

CodexScope codex_scope() {
    const auto profile = known(FOLDERID_Profile);
    const auto configured = environment(L"CODEX_HOME");
    const auto home = configured ? local_path(fs::path(*configured)) : std::optional(profile / L".codex");
    if (!home || !home->has_relative_path()) throw Failed("invalid Codex home");
    return {*home, known(FOLDERID_ProgramData) / L"OpenAI\\Codex", profile / L".agents"};
}

std::optional<fs::path> discover_codex(const fs::path& repository) {
    const auto profile = known(FOLDERID_Profile);
    const auto appdata = known(FOLDERID_RoamingAppData);
    const auto local = known(FOLDERID_LocalAppData);
    const fs::path vendor = L"vendor\\x86_64-pc-windows-msvc\\codex\\codex.exe";
    const std::array candidates = {
        local / L"Programs\\Codex\\codex.exe", profile / L".local\\bin\\codex.exe",
        appdata / L"npm\\node_modules\\@openai\\codex-win32-x64" / vendor,
        appdata / L"npm\\node_modules\\@openai\\codex\\node_modules\\@openai\\codex-win32-x64" / vendor,
        appdata / L"npm\\node_modules\\@openai\\codex" / vendor
    };
    for (const auto& path : candidates) {
        try { return pin_image(path, repository).first; }
        catch (const Failed&) {}
    }
    return {};
}

AgentChoice trust_codex(const fs::path& executable, const fs::path& repository, std::stop_token stop) {
    auto [name, image] = pin_image(executable, repository);
    return {name, inspect(image.handle.value, false, stop).digest};
}

PreparedAgent prepare_agent(const AgentChoice& choice, const fs::path& repository, std::stop_token stop) {
    auto [name, image] = pin_image(choice.executable, repository);
    if (!hex_digest(choice.hash, 64) || inspect(image.handle.value, false, stop).digest != choice.hash)
        throw Failed("agent fingerprint changed");
    auto root = open(repository);
    if (root.type != Entry::directory) throw Failed("working directory unavailable");
    const auto verified = verified_name(root.handle.value);
    if (!equal_component(verified, repository)) throw Failed("working directory alias");
    return {std::move(name), verified, std::move(image), std::move(root)};
}

LaunchPolicy launch_policy(const Scan& scan) {
    LaunchPolicy result;
    if (!scan.complete || !scan.guarded) result.decision = LaunchDecision::block;
    for (const auto& item : scan.findings) {
        if (item.level == Level::indicator ||
            (item.level == Level::unknown && item.reason != Reason::no_baseline && item.reason != Reason::scope_changed)) {
            result.decision = LaunchDecision::block;
            continue;
        }
        if (item.level != Level::suspicious) continue;
        const auto file = scan.snapshot.files.find(item.path);
        if (file == scan.snapshot.files.end()) { result.decision = LaunchDecision::block; continue; }
        result.findings.insert(sha256(utf8(item.path) + '\n' + item.rule + '\n' +
            std::to_string(static_cast<int>(item.reason)) + '\n' + file->second.hash));
        if (result.decision != LaunchDecision::block) result.decision = LaunchDecision::review;
    }
    return result;
}

void WatchFence::add(std::shared_ptr<DirectoryWatch> watch) {
    const auto revision = watch->revision();
    if (!revision) throw Failed("notification coverage");
    checkpoints.emplace_back(std::move(watch), *revision);
}
bool WatchFence::current() const {
    return !checkpoints.empty() && std::ranges::all_of(checkpoints, [](const auto& entry) {
        return entry.first->revision() == entry.second;
    });
}

std::vector<std::shared_ptr<DirectoryWatch>> guard_watches(const fs::path& repo, const CodexScope& scope,
        const std::set<Approval>& approvals, HWND owner, UINT message, WPARAM token) {
    auto sources = scope.inputs();
    for (const auto& approved : approvals) sources.push_back(approved.path);
    std::map<fs::path, std::vector<std::wstring>> groups;
    for (const auto& path : sources) {
        if (inside(repo, path)) continue;
        auto parent = path.parent_path();
        while (parent.has_relative_path()) {
            const auto directory = open(parent);
            if (directory.type == Entry::directory) break;
            if (directory.type != Entry::missing) throw Failed("external watch path");
            parent = parent.parent_path();
        }
        if (!parent.has_relative_path()) throw Failed("external watch root");
        groups[parent].push_back(path.lexically_relative(parent).native());
    }
    if (groups.size() > limits::agent_scopes) throw Failed("watch scope limit");
    std::vector<std::shared_ptr<DirectoryWatch>> result;
    for (auto& [root, filter] : groups)
        result.push_back(std::make_shared<DirectoryWatch>(root, owner, message, token, std::move(filter)));
    return result;
}

Handle launch_guarded(const Preflight& prepared, const std::set<std::string>& approved) {
    const auto policy = launch_policy(prepared.report);
    if (policy.decision == LaunchDecision::block || approved != policy.findings)
        throw Failed("guarded launch policy");
    if (!prepared.agent.image.handle || !prepared.agent.workspace.handle)
        throw Failed("unguarded executable or working directory");
    const auto executable = prepared.agent.executable.native();
    // Keep the OS loader's current directory in the installation. Codex
    // switches to the pinned workspace using its documented --cd option.
    auto arguments = L"\"" + executable + L"\" --cd \"" + prepared.agent.working_directory.native() + L"\"";
    const auto installation = prepared.agent.executable.parent_path();
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process{};
    if (!prepared.fence.current()) throw Failed("preflight changed");
    if (!CreateProcessW(executable.c_str(), arguments.data(), nullptr, nullptr, FALSE,
                        CREATE_NEW_CONSOLE, nullptr, installation.c_str(), &startup, &process))
        throw Failed("create agent process");
    Handle thread(process.hThread);
    return Handle(process.hProcess);
}

AgentProcess::AgentProcess(HWND window, UINT message) : window_(window), message_(message) {
    wait_ = CreateThreadpoolWait(exited, this, nullptr);
    if (!wait_) throw Failed("agent exit wait");
}
void CALLBACK AgentProcess::exited(PTP_CALLBACK_INSTANCE, PVOID context, PTP_WAIT, TP_WAIT_RESULT) noexcept {
    const auto& session = *static_cast<AgentProcess*>(context);
    PostMessageW(session.window_, session.message_, 0, 0);
}
void AgentProcess::attach(Handle process) {
    process_ = std::move(process);
    SetThreadpoolWait(wait_, process_.value, nullptr);
}
bool AgentProcess::active() const {
    return process_ && WaitForSingleObject(process_.value, 0) != WAIT_OBJECT_0;
}
AgentProcess::~AgentProcess() {
    SetThreadpoolWait(wait_, nullptr, nullptr);
    WaitForThreadpoolWaitCallbacks(wait_, TRUE);
    CloseThreadpoolWait(wait_);
}
}
