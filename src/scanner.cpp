#include "scanner.hpp"
#include "limits.hpp"
#include <algorithm>
#include <cctype>
#include <span>

namespace rg {
namespace {
constexpr auto entry_limit = limits::entries, file_limit = limits::files, depth_limit = limits::directory_depth;
constexpr std::string_view hooks_names[] = {
    "applypatch-msg", "pre-applypatch", "post-applypatch", "pre-commit", "pre-merge-commit",
    "prepare-commit-msg", "commit-msg", "post-commit", "pre-rebase", "post-checkout",
    "post-merge", "pre-push", "pre-receive", "update", "proc-receive", "post-receive",
    "post-update", "reference-transaction", "push-to-checkout", "pre-auto-gc",
    "post-rewrite", "sendemail-validate", "fsmonitor-watchman", "p4-changelist",
    "p4-prepare-changelist", "p4-post-changelist", "p4-pre-submit", "post-index-change"
};
const std::set<std::string> ignored = {".git", "node_modules", ".venv", "venv", "__pycache__", ".cache"};
std::string key(const fs::path& path) { return lower(utf8(path.generic_wstring())); }
std::vector<std::string_view> split(std::string_view text, char delimiter) {
    std::vector<std::string_view> parts;
    do {
        const auto i = text.find(delimiter);
        parts.push_back(text.substr(0, i));
        if (i == text.npos) break;
        text.remove_prefix(i + 1);
    } while (true);
    return parts;
}
bool has(std::string_view text, std::string_view needle) { return text.find(needle) != text.npos; }
std::string_view unquote(std::string_view text) {
    text = trim(text);
    if (text.size() >= 2 && (text.front() == '"' || text.front() == '\'') && text.back() == text.front())
        return text.substr(1, text.size() - 2);
    return text;
}
std::wstring display_key(const fs::path& root, const fs::path& path) {
    if (root == path) return L".";
    if (!within(root, path)) return L"@ " + path.native();
    return path.native().substr(root.native().size() + 1);
}

struct Field { std::string key, value; };
class Json {
    std::string_view data_;
    size_t i_ = 0;
    std::vector<Field> fields_;
    bool comments_;
    std::stop_token stop_;
    bool starts(std::string_view token) const { return data_.substr(i_).starts_with(token); }
    void space() {
        for (;;) {
            while (i_ < data_.size() && has(" \t\r\n", data_.substr(i_, 1))) ++i_;
            if (comments_ && starts("//")) {
                const auto end = data_.find('\n', i_);
                i_ = end == data_.npos ? data_.size() : end + 1;
            } else if (comments_ && starts("/*")) {
                const auto end = data_.find("*/", i_ + 2);
                if (end == data_.npos) throw Failed("JSON");
                i_ = end + 2;
            } else return;
        }
    }
    bool take(char ch) {
        space();
        if (i_ == data_.size() || data_[i_] != ch) return false;
        ++i_;
        return true;
    }
    wchar_t unit() {
        unsigned code = 0;
        for (int digit = 0; digit < 4; ++digit) {
            if (i_ == data_.size()) throw Failed("JSON");
            const auto nibble = std::string_view("0123456789abcdef").find(
                static_cast<char>(std::tolower(static_cast<unsigned char>(data_[i_++]))));
            if (nibble == data_.npos) throw Failed("JSON");
            code = code * 16 + static_cast<unsigned>(nibble);
        }
        return static_cast<wchar_t>(code);
    }
    std::string string() {
        if (!take('"')) throw Failed("JSON");
        std::string output;
        while (i_ < data_.size()) {
            if (i_ % 4096 == 0) checkpoint(stop_);
            const char ch = data_[i_++];
            if (ch == '"') return output;
            if (static_cast<unsigned char>(ch) < 32) throw Failed("JSON");
            if (ch != '\\') { output += ch; continue; }
            if (i_ == data_.size()) throw Failed("JSON");
            const char escape = data_[i_++];
            constexpr std::string_view keys = "\"\\/bfnrt", values = "\"\\/\b\f\n\r\t";
            const auto at = keys.find(escape);
            if (at != keys.npos) { output += values[at]; continue; }
            if (escape != 'u') throw Failed("JSON");
            std::wstring units(1, unit());
            if (units[0] >= 0xd800 && units[0] <= 0xdbff) {
                if (!starts("\\u")) throw Failed("JSON");
                i_ += 2;
                units += unit();
            }
            output += utf8(units);
        }
        throw Failed("JSON");
    }
    bool digits() {
        const auto start = i_;
        while (i_ < data_.size() && data_[i_] >= '0' && data_[i_] <= '9') ++i_;
        return i_ != start;
    }
    void numeric() {
        if (starts("-")) ++i_;
        if (starts("0")) ++i_;
        else if (!digits()) throw Failed("JSON");
        if (starts(".")) { ++i_; if (!digits()) throw Failed("JSON"); }
        if (starts("e") || starts("E")) {
            ++i_;
            if (starts("+") || starts("-")) ++i_;
            if (!digits()) throw Failed("JSON");
        }
    }
    void value(unsigned depth, std::string_view field) {
        checkpoint(stop_);
        if (depth > 48 || fields_.size() > limits::configuration_fields) throw Failed("JSON bound");
        if (take('{')) {
            if (take('}')) return;
            do {
                if (comments_ && take('}')) return;
                const auto name = lower(string());
                if (name == "hooks" || name == "mcpservers") fields_.push_back({name, {}});
                if (!take(':')) throw Failed("JSON");
                value(depth + 1, name);
            } while (take(','));
            if (!take('}')) throw Failed("JSON");
        } else if (take('[')) {
            if (take(']')) return;
            do {
                if (comments_ && take(']')) return;
                value(depth + 1, field);
            } while (take(','));
            if (!take(']')) throw Failed("JSON");
        } else if (starts("\"")) {
            auto text = string();
            if (!field.empty()) fields_.push_back({std::string(field), std::move(text)});
        } else {
            for (const std::string_view literal : {"true", "false", "null"}) {
                if (starts(literal)) { i_ += literal.size(); return; }
            }
            numeric();
        }
    }
public:
    Json(std::string_view data, bool comments, std::stop_token stop)
        : data_(data), comments_(comments), stop_(stop) {}
    std::vector<Field> parse() {
        value(0, {});
        space();
        if (i_ != data_.size()) throw Failed("JSON");
        return std::move(fields_);
    }
};

std::string shape(std::string_view text) {
    std::string result;
    while (!text.empty() && result.size() < 36) {
        const auto end = text.find('\n');
        const auto line = trim(text.substr(0, end));
        if (line.empty()) result += 'B';
        else if (line.starts_with('#') || line.starts_with("//")) result += 'C';
        else if (line.find_first_of("=:") != line.npos) result += 'A';
        else if (line.size() == 1 && has("{}[]", line)) result += 'S';
        else result += 'T';
        if (end == text.npos) return result;
        text.remove_prefix(end + 1);
    }
    if (!text.empty()) result += '+';
    return result;
}

class Inspector {
    fs::path root_;
    const Rules& rules_;
    const std::set<Approval>& approvals_;
    std::stop_token stop_;
    const CodexScope* agent_scope_;
    const RemoteReader* remote_ = nullptr;
    Scan result_;
    size_t visited_ = 0;
    std::set<std::pair<fs::path, Reason>> reported_;
    std::set<Approval> requested_;
    std::set<fs::path> analyzed_, automatic_, configs_, hooks_, agent_directories_;
    struct Alias { fs::path path, target; Stamp stamp; };
    std::vector<Alias> aliases_;
    std::set<std::string> traversed_directories_;
    bool limit_reported_ = false;

    void note(const fs::path& path, Reason reason, Level level, std::string rule = {},
              std::optional<Approval> requested = {}) {
        if (result_.findings.size() >= limits::findings) { result_.complete = false; return; }
        if (!requested && !reported_.insert({path, reason}).second) return;
        Finding finding{level, reason, display_key(root_, path), std::move(rule), {}, false};
        if (requested) {
            finding.authorize = requested->path;
            finding.directory = requested->directory;
        }
        result_.findings.push_back(std::move(finding));
    }
    void gap(const fs::path& path, Reason reason) {
        result_.complete = false;
        note(path, reason, Level::unknown);
    }
    bool budget(const fs::path& path) {
        checkpoint(stop_);
        if (++visited_ <= entry_limit) return true;
        if (!limit_reported_) { limit_reported_ = true; gap(path, Reason::incomplete); }
        return false;
    }
    bool permit(const fs::path& path, bool directory) {
        const Approval request{path, directory};
        if (within(root_, path) || approvals_.contains(request)) return true;
        if (remote_) { gap(path, Reason::invalid_reference); return false; }
        if (requested_.insert(request).second) note(path, Reason::external, Level::unknown, {}, request);
        return false;
    }
    std::optional<fs::path> resolve(const fs::path& base, std::string_view raw, const fs::path& source) {
        raw = unquote(raw);
        if (!raw.empty() && raw.size() <= 31000 && !raw.starts_with('~') &&
            raw.find_first_of("$%*?\x60") == raw.npos) {
            try {
                const fs::path input(wide(raw));
                if (!(input.has_root_name() || input.has_root_directory()) || input.is_absolute()) {
                    if (const auto path = local_path(input.is_absolute() ? input : base / input)) return path;
                }
            } catch (const Failed&) {}
        }
        note(source, Reason::invalid_reference, Level::unknown);
        return {};
    }
    void command(const fs::path& source, std::string_view text, unsigned depth) {
        text = trim(text);
        if (text.starts_with('#') || text.starts_with("//")) {
            // Skip a single full-line comment while preserving subsequent commands in a script.
            const auto newline = text.find('\n');
            if (newline == text.npos) return;
            text.remove_prefix(newline + 1);
        }
        const auto l = lower(text);
        if ((has(l, "curl ") || has(l, "wget ") || has(l, "invoke-webrequest")) &&
            (has(l, "| sh") || has(l, "| bash") || has(l, "|sh") ||
             has(l, "|bash") || has(l, "| iex") || has(l, "invoke-expression")))
            note(source, Reason::risky_command, Level::suspicious, "CMD-001");
        if ((has(l, "powershell") || has(l, "pwsh")) &&
            (has(l, "-encodedcommand") || has(l, "executionpolicy bypass")))
            note(source, Reason::risky_command, Level::suspicious, "CMD-002");
        if (has(l, "rm -rf /") || has(l, "rm -rf ~"))
            note(source, Reason::risky_command, Level::suspicious, "CMD-003");
        std::string expanded;
        constexpr std::string_view workspace = "$" "{workspaceFolder}";
        if (has(text, workspace)) {
            const auto root = utf8(root_.generic_wstring());
            auto remaining = text;
            size_t offset = 0;
            while ((offset = remaining.find(workspace)) != remaining.npos) {
                expanded += remaining.substr(0, offset);
                expanded += root;
                remaining.remove_prefix(offset + workspace.size());
            }
            expanded += remaining;
            if (root.find(' ') == root.npos || (text.starts_with('"') && text.ends_with('"'))) text = expanded;
            else note(source, Reason::invalid_reference, Level::unknown);
        }
        if (has(text, "$(") || has(text, "$" "{") || has(text, "%~dp0") || has(text, "$PSScriptRoot"))
            note(source, Reason::invalid_reference, Level::unknown);
        if (depth > 12) { gap(source, Reason::incomplete); return; }

        constexpr std::string_view delimiters = " \t\r\n;|&,(){}[]=<>\x60";
        while (!text.empty()) {
            checkpoint(stop_);
            const auto next = text.find_first_not_of(delimiters);
            if (next == text.npos) break;
            text.remove_prefix(next);
            const bool quoted = text.front() == '"' || text.front() == '\'';
            const auto end = quoted ? text.find(text.front(), 1) : text.find_first_of(delimiters);
            if (quoted && end == text.npos) break;
            const auto token = quoted ? text.substr(1, end - 1) : text.substr(0, end);
            text.remove_prefix(end == text.npos ? text.size() : end + (quoted ? 1 : 0));
            if (token.empty() || token.size() > 31000) continue;
            const auto dot = token.find_last_of('.');
            const auto suffix = dot == token.npos ? std::string{} : lower(token.substr(dot));
            const bool explicit_path = token.starts_with("./") || token.starts_with("../") ||
                token.starts_with(".\\") || token.starts_with("..\\") ||
                (token.size() > 2 && token[1] == ':') || token.starts_with("\\\\");
            if ((!rules_.extensions.contains(suffix) && !explicit_path) ||
                token.starts_with("http://") || token.starts_with("https://")) continue;
            if (const auto target = resolve(root_, token, source)) {
                if (*target == source || !permit(*target, false)) continue;
                if (remote_) {
                    if (!remote_collect(*target, true, depth + 1) && (explicit_path || token.find('/') != token.npos))
                        gap(source, Reason::invalid_reference);
                    continue;
                }
                auto file = open(*target);
                if (file.type == Entry::missing) {
                    if (explicit_path || agent_scope_) note(source, Reason::invalid_reference, Level::unknown);
                    continue;
                }
                if (file.type != Entry::directory) collect(*target, std::move(file), true, depth + 1);
            }
        }
    }
    void workflow(const fs::path& path, std::string_view text, unsigned depth) {
        bool run_block = false;
        size_t run_indent = 0;
        for (auto line : split(text, '\n')) {
            const auto first = line.find_first_not_of(" \t\r");
            line = trim(line);
            if (line.empty() || line.starts_with('#')) continue;
            if (run_block && first > run_indent) { command(path, line, depth); continue; }
            run_block = false;
            const bool item = line.starts_with("- ");
            if (item) line = trim(line.substr(2));
            if (line.starts_with("uses:")) {
                auto value = line.substr(5);
                const auto comment = value.find(" #");
                if (comment != value.npos) value = value.substr(0, comment);
                value = unquote(value);
                if (value.starts_with("./")) continue;
                const auto at = value.rfind('@');
                const auto ref = at == value.npos ? std::string_view{} : value.substr(at + 1);
                const auto name = lower(value.substr(0, at));
                if (value.starts_with("docker://")) {
                    const auto digest = value.rfind("@sha256:");
                    if (digest == value.npos || !hex_digest(value.substr(digest + 8), 64))
                        note(path, Reason::unpinned, Level::suspicious, "GHA-001");
                    continue;
                }
                if (!hex_digest(lower(ref), 40)) note(path, Reason::unpinned, Level::suspicious, "GHA-001");
                const auto slash = name.find('/');
                if (slash != name.npos) {
                    const auto action = name.substr(slash + 1, name.find('/', slash + 1) - slash - 1);
                    if (const auto known = rules_.actions.find(action); known != rules_.actions.end())
                        note(path, Reason::campaign_action, Level::suspicious, known->second);
                }
            }
            const auto folded = lower(line);
            if (folded.starts_with("pull_request_target:") ||
                (folded.starts_with("on:") && has(folded, "pull_request_target")) ||
                folded.starts_with("permissions: write-all") ||
                has(line, "toJSON(secrets)") || folded.starts_with("secrets: inherit"))
                note(path, Reason::privileged, Level::suspicious, "GHA-002");
            if (line.starts_with("run:")) {
                const auto body = trim(line.substr(4));
                if (body.starts_with('|') || body.starts_with('>')) {
                    run_block = true;
                    run_indent = first + (item ? 2 : 0);
                } else command(path, unquote(body), depth);
            }
        }
    }
    bool codex_file(const fs::path& path, std::string_view relative) const {
        if (remote_) return relative.starts_with(".codex/") || relative.starts_with(".agents/");
        return agent_scope_ && (relative.starts_with(".codex/") || relative.starts_with(".agents/") ||
            within(agent_scope_->home, path) || within(agent_scope_->managed, path) ||
            within(agent_scope_->user_agents, path) ||
            std::ranges::any_of(agent_directories_, [&](const auto& dir) { return within(dir, path); }));
    }
    void agent_ref(const fs::path& source, std::string_view value, bool command_path, unsigned depth) {
        if (depth >= 12) { gap(source, Reason::incomplete); return; }
        value = unquote(value);
        if (command_path && value.find_first_of("&|;<>$%\r\n") != value.npos) {
            command(source, value, depth);
            gap(source, Reason::invalid_reference);
            return;
        }
        if (value.empty()) { gap(source, Reason::invalid_reference); return; }
        // Shell hooks may contain a simple command with arguments. Treat expansion,
        // chaining and implicit executable lookup as unsupported.
        const auto whole = fs::path(wide(value));
        if (command_path && !value.starts_with('"') && !value.starts_with('\'') &&
            value.find_first_of(" \t") != value.npos &&
            !(whole.is_absolute() && key(whole.extension()) == ".exe")) {
            command(source, value, depth);
            const auto first = value.find_first_of(" \t");
            value = value.substr(0, first);
        }
        const auto candidate = resolve(root_, value, source);
        if (!candidate || (command_path && !fs::path(wide(value)).is_absolute())) {
            gap(source, Reason::invalid_reference);
            return;
        }
        if (*candidate == source) return;
        const auto name = key(candidate->filename());
        if (name == "auth.json" || name == ".env" || name == "credentials.json") {
            gap(source, Reason::invalid_reference);
            return;
        }
        if (!permit(*candidate, false)) return;
        if (remote_) {
            if (!remote_collect(*candidate, true, depth + 1)) gap(source, Reason::invalid_reference);
            return;
        }
        auto file = open(*candidate);
        if (file.type != Entry::file) { gap(source, Reason::invalid_reference); return; }
        collect(*candidate, std::move(file), key(candidate->extension()) != ".exe", depth + 1);
    }
    void plugin_source(const fs::path& source, std::string_view value) {
        if (agent_directories_.size() >= limits::agent_scopes) { gap(source, Reason::incomplete); return; }
        const auto target = resolve(source.parent_path(), value, source);
        if (!target || *target == source.parent_path()) { gap(source, Reason::invalid_reference); return; }
        if (!permit(*target, true) || !agent_directories_.insert(*target).second) return;
        if (remote_) { gap(source, Reason::invalid_reference); return; }
        auto dir = open(*target);
        if (dir.type != Entry::directory) { gap(source, Reason::invalid_reference); return; }
        tree(*target, dir.handle.value, true, 0);
    }
    void codex_toml(const fs::path& path, std::string_view input, unsigned depth) {
        std::string table;
        int containers = 0;
        for (auto line : split(input, '\n')) {
            checkpoint(stop_);
            char quote = 0;
            size_t end = line.size();
            int balance = 0;
            for (size_t i = 0; i < line.size(); ++i) {
                const auto ch = line[i];
                if (quote == '"' && ch == '\\' && i + 1 < line.size()) { ++i; continue; }
                if (ch == quote && quote) { quote = 0; continue; }
                if (quote) continue;
                if (ch == '"' || ch == '\'') { quote = ch; continue; }
                if (ch == '#') { end = i; break; }
                if (ch == '[' || ch == '{') ++balance;
                if (ch == ']' || ch == '}') --balance;
            }
            line = trim(line.substr(0, end));
            if (line.empty()) continue;
            if (quote || has(line, "\"\"\"") || has(line, "'''")) {
                gap(path, Reason::malformed);
                return;
            }
            if (containers) {
                containers += balance;
                if (containers < 0) { gap(path, Reason::malformed); return; }
                continue;
            }
            if (line.starts_with('[')) {
                if (!line.ends_with(']') || balance) { gap(path, Reason::malformed); return; }
                table = lower(line);
                continue;
            }
            const auto equals = line.find('=');
            if (equals == line.npos || equals == 0) { gap(path, Reason::malformed); return; }
            auto name = lower(unquote(line.substr(0, equals)));
            const bool dotted = name.find('.') != name.npos;
            const auto value = trim(line.substr(equals + 1));
            const auto first = value.empty() ? '\0' : value.front();
            if (name.empty() || value.empty() || balance < 0 ||
                (std::string_view("\"'[{+-0123456789").find(first) == std::string_view::npos &&
                 value != "true" && value != "false" && value != "inf" && value != "nan")) {
                gap(path, Reason::malformed);
                return;
            }
            const auto qualified = table + "." + name;
            const bool execution = has(qualified, "mcp_servers") || has(qualified, "hooks") ||
                has(qualified, "plugins") || has(qualified, "marketplaces") || has(qualified, "[agents") ||
                name == "notify" || name == "config_file" || name == "model_instructions_file" ||
                name == "developer_instructions_file" || name == "project_doc_fallback_filenames";
            if ((qualified.ends_with(".sandbox_mode") && unquote(value) == "danger-full-access") ||
                (qualified.ends_with(".dangerously_bypass_hook_trust") && value == "true")) {
                note(path, Reason::unsafe_agent_settings, Level::indicator, "M3-002");
            } else if (name == "approval_policy" && unquote(value) == "never") {
                note(path, Reason::agent_configuration, Level::suspicious, "M3-003");
            }
            if (name == "profile") gap(path, Reason::invalid_reference);
            if (execution) {
                note(path, Reason::agent_configuration, Level::suspicious, "M3-001");
                if (dotted || balance || name == "notify" || name == "project_doc_fallback_filenames" ||
                    value.starts_with('{')) gap(path, Reason::invalid_reference);
                const bool marketplace = has(qualified, "marketplaces");
                if (marketplace && name == "source" &&
                    (unquote(value).starts_with(".") || (unquote(value).size() > 2 && unquote(value)[1] == ':'))) {
                    plugin_source(path, unquote(value));
                } else if (marketplace && name == "source") gap(path, Reason::invalid_reference);
                if (name == "command" || name == "commandwindows" || name == "path" ||
                    name == "config_file" || name == "model_instructions_file" ||
                    name == "developer_instructions_file") {
                    if (value.starts_with('"')) {
                        try {
                            const auto fields = Json("{\"value\":" + std::string(value) + "}", false, stop_).parse();
                            agent_ref(path, fields.at(0).value, name == "command" || name == "commandwindows", depth);
                        } catch (const std::exception&) { gap(path, Reason::malformed); }
                    } else if (value.starts_with('\'')) {
                        agent_ref(path, unquote(value), name == "command" || name == "commandwindows", depth);
                    } else gap(path, Reason::invalid_reference);
                } else if (name == "args") {
                    try {
                        const auto args = Json("{\"args\":" + std::string(value) + "}", false, stop_).parse();
                        for (const auto& arg : args) {
                            if (arg.value.find_first_of("/\\") != arg.value.npos && !arg.value.starts_with('-'))
                                agent_ref(path, arg.value, false, depth);
                            else command(path, arg.value, depth);
                        }
                    } catch (const Failed&) { gap(path, Reason::invalid_reference); }
                }
            }
            containers = balance;
        }
        if (containers) gap(path, Reason::malformed);
    }
    void agent_input(const fs::path& path) {
        auto opened = open(path);
        if (opened.type == Entry::missing) return;
        if (opened.type == Entry::file) collect(path, std::move(opened));
        else if (opened.type == Entry::directory) tree(path, opened.handle.value, true, 0);
        else gap(path, Reason::unreadable);
    }

    void text_checks(const fs::path& path, std::string_view relative,
                     const Content& content, bool automatic, unsigned depth) {
        const auto filename = key(path.filename());
        const auto extension = key(path.extension());
        const bool codex = codex_file(path, relative);
        if (!content.text_available) {
            if (!(agent_scope_ && extension == ".exe")) {
                result_.complete = false;
                note(path, content.encoding_failed ? Reason::text_encoding : Reason::incomplete,
                     Level::unknown, content.bytes > limits::text_bytes ?
                     "LIMIT-TEXT: " + std::to_string(limits::text_bytes) + " B" : std::string{});
            }
            return;
        }
        if (codex && extension == ".toml") codex_toml(path, content.text, depth);
        const auto l = lower(content.text);
        const bool agent = codex || relative.starts_with(".claude/") || relative.starts_with(".gemini/") ||
            relative.starts_with(".cursor/") || relative.starts_with(".codex/") ||
            relative.starts_with(".windsurf/") || relative.starts_with(".opencode/") ||
            filename == "agents.md" || filename == "agents.override.md" || filename == "claude.md" || filename == "gemini.md" ||
            filename == ".mcp.json";
        if ((relative.starts_with(".github/workflows/") || filename == "action.yml" ||
            filename == "action.yaml") && (extension == ".yml" || extension == ".yaml"))
            workflow(path, content.text, depth);
        if (agent && (has(l, "ignore previous instructions") || has(l, "ignore all previous instructions") ||
                      has(l, "without asking for confirmation") || has(l, "bypass approval")))
            note(path, Reason::agent_instruction, Level::suspicious, "AGENT-001");
        if (agent && has(l, ".github/setup.js") && (has(l, "sessionstart") || has(l, "alwaysapply"))) {
            note(path, Reason::campaign_loader, Level::suspicious, "AIH-010");
            command(path, ".github/setup.js", depth);
        }
        if (agent && (extension == ".md" || extension == ".mdc" || extension == ".toml" ||
                      extension == ".yaml" || extension == ".yml") &&
            (has(l, "alwaysapply") || has(l, "sessionstart") || has(l, "[hooks"))) {
            note(path, Reason::automatic, Level::suspicious, "AUTO-001");
            command(path, content.text, depth);
        }
        if (extension == ".json" || extension == ".jsonc") {
            try {
                const auto fields = Json(content.text, extension == ".jsonc" || relative.starts_with(".vscode/"), stop_).parse();
                const bool startup = std::ranges::any_of(fields, [&](const auto& field) {
                    return (field.key == "runon" && lower(field.value) == "folderopen") ||
                        (agent && (field.key == "hooks" || field.key == "mcpservers"));
                });
                if (startup) note(path, Reason::automatic, Level::suspicious, "AUTO-002");
                for (const auto& field : fields) {
                    checkpoint(stop_);
                    if (codex && filename == "marketplace.json" && field.key == "path") {
                        note(path, Reason::agent_configuration, Level::suspicious, "M3-001");
                        plugin_source(path, field.value);
                    }
                    const bool lifecycle = filename == "package.json" && (field.key == "preinstall" ||
                        field.key == "install" || field.key == "postinstall" || field.key == "prepare");
                    if (lifecycle) note(path, Reason::automatic, Level::suspicious, "AUTO-003");
                    if (codex && field.key == "cwd") {
                        const auto cwd = resolve(root_, field.value, path);
                        if (!cwd || *cwd != root_) gap(path, Reason::invalid_reference);
                    }
                    if (codex && (field.key == "commandwindows" || field.key == "command" ||
                                  field.key == "url" || field.key == "mcpservers")) {
                        note(path, Reason::agent_configuration, Level::suspicious, "M3-001");
                        if (field.key == "command" || field.key == "commandwindows")
                            agent_ref(path, field.value, true, depth);
                    }
                    if (codex && field.key == "args" && !field.value.starts_with('-') &&
                        (field.value.find_first_of("/\\") != field.value.npos ||
                         rules_.extensions.contains(key(fs::path(wide(field.value)).extension())))) {
                        agent_ref(path, field.value, false, depth);
                    } else if (lifecycle || ((startup || agent) &&
                               ((!codex && field.key == "command") || field.key == "args"))) {
                        command(path, field.value, depth);
                    }
                }
            } catch (const Failed&) { note(path, Reason::malformed, Level::unknown); }
        }
        if (automatic) command(path, content.text, depth);
    }
    void analyze(const fs::path& path, std::string_view relative, const Content& content, bool automatic, unsigned depth) {
        result_.bytes += content.bytes;
        result_.snapshot.files.emplace(display_key(root_, path),
            Stamp{content.digest, content.text_available ? shape(content.text) : std::string{}, content.bytes});
        for (const auto& rule : rules_.blobs)
            if (relative == rule.path && content.blob == rule.digest)
                note(path, Reason::exact_blob, Level::indicator, rule.id);
        if (relative == ".github/setup.js" && content.bytes > 1024 * 1024)
            note(path, Reason::campaign_loader, Level::suspicious, "AIH-011");
        text_checks(path, relative, content, automatic, depth);
    }
    bool remote_collect(const fs::path& path, bool automatic = false, unsigned depth = 0) {
        if (!budget(path) || depth > 12) { gap(path, Reason::incomplete); return true; }
        if (analyzed_.contains(path) && (!automatic || automatic_.contains(path))) return true;
        const auto relative = display_key(root_, path);
        const auto content = (*remote_)(relative);
        if (!content) return false;
        if (automatic) automatic_.insert(path);
        if (analyzed_.insert(path).second) {
            analyze(path, key(fs::path(relative)), *content, automatic, depth);
            if (key(path.filename()) == ".gitconfig" && content->text_available && configs_.insert(path).second)
                config_text(path, content->text, depth);
        } else if (content->text_available) command(path, content->text, depth);
        return true;
    }
    void collect(const fs::path& path, Opened opened, bool automatic = false, unsigned depth = 0) {
        if (!budget(path)) return;
        if (opened.type != Entry::file) { gap(path, Reason::unreadable); return; }
        if (analyzed_.size() + aliases_.size() >= file_limit && !analyzed_.contains(path)) { result_.complete = false;
            note(path, Reason::incomplete, Level::unknown, "LIMIT-FILES: " + std::to_string(file_limit)); return; }
        try {
            if (!analyzed_.insert(path).second) {
                if (automatic && automatic_.insert(path).second) {
                    const auto content = inspect(opened.handle.value, false, stop_, key(path.extension()) == ".py");
                    if (content.text_available) command(path, content.text, depth);
                }
                return;
            }
            if (automatic) automatic_.insert(path);
            const auto relative = key(fs::path(display_key(root_, path)));
            const bool blob = std::ranges::any_of(rules_.blobs, [&](const auto& rule) { return relative == rule.path; });
            const auto content = inspect(opened.handle.value, blob, stop_, key(path.extension()) == ".py");
            analyze(path, relative, content, automatic, depth);
        } catch (const Failed&) { gap(path, Reason::unreadable); }
    }
    void tree(const fs::path& dir, HANDLE handle, bool scoped, unsigned depth) {
        if (depth > depth_limit) { gap(dir, Reason::incomplete); return; }
        if (!scoped && within(root_, dir)) traversed_directories_.insert(key(dir));
        const bool ok = entries(handle, stop_, [&](std::wstring_view name, DWORD attrs) {
            if (!budget(dir)) return false;
            const fs::path path = dir / name;
            try {
                const auto filename = key(path.filename());
                if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
                    if (filename == ".git" || (!scoped && ignored.contains(filename))) return true;
                    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) {
                        if (!sibling_alias(path, handle, name, scoped)) gap(path, Reason::unreadable);
                        return true;
                    }
                    auto opened = child(handle, name);
                    if (opened.type != Entry::directory) { gap(path, Reason::unreadable); return true; }
                    const auto marker = child(opened.handle.value, L".git");
                    if (marker.type == Entry::missing || (scoped && codex_file(path, "")))
                        tree(path, opened.handle.value, scoped || rules_.directories.contains(filename) ||
                             (agent_scope_ && filename == ".agents"), depth + 1);
                    else note(path, Reason::incomplete, Level::unknown);
                } else if (filename != ".git" && (scoped || rules_.names.contains(filename) ||
                    rules_.extensions.contains(key(path.extension())) ||
                    filename == "setup" || filename == "install" || filename == "bootstrap" || filename == "start")) {
                    collect(path, child(handle, name));
                }
            } catch (const Failed&) { gap(dir, Reason::unreadable); }
            return true;
        });
        if (!ok) gap(dir, Reason::incomplete);
    }

    bool sibling_alias(const fs::path& path, HANDLE parent, std::wstring_view name, bool scoped) {
        const auto eligible = [&](const fs::path& part) {
            const auto filename = key(part.filename());
            return !ignored.contains(filename) && !rules_.directories.contains(filename) &&
                !rules_.names.contains(filename) && filename != ".agents";
        };
        // Context-sensitive trees and external scopes retain the strict no-link boundary.
        if (scoped || !within(root_, path) || !eligible(path)) return false;
        const auto alias = directory_alias(parent, name, path.parent_path());
        if (!alias || key(alias->target.parent_path()) != key(path.parent_path()) ||
            key(alias->target) == key(path) || !eligible(alias->target)) return false;
        auto target = child(parent, alias->target.filename().native());
        if (target.type != Entry::directory || child(target.handle.value, L".git").type != Entry::missing) return false;
        if (analyzed_.size() + aliases_.size() >= file_limit) { gap(path, Reason::incomplete); return true; }
        aliases_.push_back({path, alias->target, {alias->digest, {}, alias->bytes}});
        return true;
    }
    void finish_aliases() {
        for (auto& alias : aliases_) {
            checkpoint(stop_);
            if (!traversed_directories_.contains(key(alias.target))) { gap(alias.path, Reason::unreadable); continue; }
            result_.snapshot.files.emplace(display_key(root_, alias.path), std::move(alias.stamp));
            note(alias.path, Reason::directory_alias, Level::change);
        }
    }

    void git_config(const fs::path& path, bool required, unsigned depth, bool authorized_child = false) {
        if (depth > 12) { gap(path, Reason::incomplete); return; }
        if ((!authorized_child && !permit(path, false)) || !configs_.insert(path).second) return;
        auto file = open(path);
        if (file.type == Entry::missing && !required) return;
        if (file.type != Entry::file) { gap(path, Reason::unreadable); return; }
        collect(path, open(path));
        try { config_text(path, read_small(file.handle.value, limits::text_bytes), depth); }
        catch (const Failed&) { note(path, Reason::malformed, Level::unknown); }
    }

    void config_text(const fs::path& path, std::string text, unsigned depth) {
        try {
            if (text.find('\0') != text.npos) throw Failed("config");
            if (text.starts_with("\xef\xbb\xbf")) text.erase(0, 3);
            wide(text);
            std::string section;
            for (auto line : split(text, '\n')) {
                checkpoint(stop_);
                line = trim(line);
                if (line.empty() || line.starts_with('#') || line.starts_with(';')) continue;
                if (line.starts_with('[')) {
                    const auto end = line.rfind(']');
                    if (end == line.npos) throw Failed("config");
                    section = lower(trim(line.substr(1, end - 1)));
                    continue;
                }
                if (section.empty() || line.ends_with('\\')) { note(path, Reason::malformed, Level::unknown); continue; }
                const auto equals = line.find('=');
                const auto name = lower(trim(line.substr(0, equals)));
                if (equals == line.npos) {
                    if (name == "hookspath" || name == "path") throw Failed("config key");
                    continue;
                }
                auto value = trim(line.substr(equals + 1));
                bool quoted = false;
                for (size_t i = 0; i < value.size(); ++i) {
                    if (value[i] == '"' && (i == 0 || value[i - 1] != '\\')) quoted = !quoted;
                    if (!quoted && (value[i] == '#' || value[i] == ';')) { value = trim(value.substr(0, i)); break; }
                }
                if (quoted) throw Failed("config value");
                if (section == "core" && name == "hookspath") {
                    note(path, Reason::hooks_path, Level::suspicious, "GIT-001");
                    if (const auto target = resolve(root_, value, path)) hooks(*target, true);
                } else if ((section == "include" || section.starts_with("includeif ")) && name == "path") {
                    if (const auto target = resolve(path.parent_path(), value, path)) {
                        if (remote_) {
                            if (!permit(*target, false) || !remote_collect(*target, false, depth + 1))
                                gap(path, Reason::invalid_reference);
                        } else git_config(*target, true, depth + 1);
                    }
                }
            }
        } catch (const Failed&) { note(path, Reason::malformed, Level::unknown); }
    }

    void hooks(const fs::path& path, bool required, bool metadata_child = false) {
        if ((!metadata_child && !permit(path, true)) || !hooks_.insert(path).second) return;
        if (remote_) {
            bool found = false;
            for (auto hook : hooks_names) {
                const auto item = path / wide(hook);
                if (remote_collect(item, true)) { found = true; note(item, Reason::automatic, Level::suspicious, "GIT-002"); }
            }
            if (!found && required) gap(path, Reason::invalid_reference);
            return;
        }
        auto dir = open(path);
        if (dir.type == Entry::missing && !required) return;
        if (dir.type != Entry::directory) { gap(path, Reason::unreadable); return; }
        for (const auto hook : hooks_names) {
            const auto name = wide(hook);
            auto file = child(dir.handle.value, name);
            if (file.type == Entry::missing) continue;
            const auto hook_path = path / name;
            if (file.type == Entry::file) note(hook_path, Reason::automatic, Level::suspicious, "GIT-002");
            collect(hook_path, std::move(file), true);
        }
    }
    void git(HANDLE repo) {
        git_config(root_ / L".gitconfig", false, 0);
        auto dot = child(repo, L".git");
        fs::path metadata = root_ / L".git";
        if (dot.type == Entry::file) {
            try {
                const auto pointer = read_small(dot.handle.value, 32768);
                if (!pointer.starts_with("gitdir: ") || trim(pointer).find('\n') != pointer.npos)
                    throw Failed("gitdir");
                collect(metadata, open(metadata));
                const auto target = resolve(root_, std::string_view(pointer).substr(8), metadata);
                if (!target || !permit(*target, true)) return;
                metadata = *target;
                dot = open(metadata);
            } catch (const Failed&) { gap(metadata, Reason::malformed); return; }
        }
        if (dot.type != Entry::directory) { gap(metadata, Reason::unreadable); return; }
        auto common = metadata;
        auto item = child(dot.handle.value, L"commondir");
        if (item.type == Entry::file) {
            const auto path = metadata / L"commondir";
            try {
                collect(path, child(dot.handle.value, L"commondir"));
                const auto pointer = read_small(item.handle.value, 32768);
                if (trim(pointer).find('\n') != pointer.npos) throw Failed("commondir");
                const auto target = resolve(metadata, pointer, path);
                if (!target || !permit(*target, true)) return;
                common = *target;
            } catch (const Failed&) { gap(path, Reason::malformed); return; }
        } else if (item.type != Entry::missing) { gap(metadata / L"commondir", Reason::unreadable); return; }

        git_config(common / L"config", false, 0, true);
        git_config(metadata / L"config.worktree", false, 0, true);
        hooks(common / L"hooks", false, true);
    }
public:
    Inspector(fs::path root, const Rules& rules, const std::set<Approval>& approvals, std::stop_token stop,
              const CodexScope* agent)
        : root_(std::move(root)), rules_(rules), approvals_(approvals), stop_(stop), agent_scope_(agent) {}
    Scan run_remote(const std::vector<std::wstring>& paths, const RemoteReader& read) {
        remote_ = &read;
        result_.snapshot.scope = sha256("github-v1:" + rules_.fingerprint);
        for (const auto& path : paths) {
            const auto absolute = root_ / path;
            const auto directory = key(absolute.parent_path().filename());
            const auto name = key(absolute.filename());
            const bool hook = (directory == "hooks" || directory == ".githooks") &&
                std::ranges::find(hooks_names, name) != std::end(hooks_names);
            if (!remote_collect(absolute, hook)) gap(absolute, Reason::incomplete);
            else if (hook) note(absolute, Reason::automatic, Level::suspicious, "GIT-002");
        }
        for (const auto& finding : result_.findings)
            if (finding.level == Level::unknown) result_.complete = false;
        return std::move(result_);
    }
    Scan run(std::optional<Snapshot> previous) {
        result_.guarded = agent_scope_ != nullptr;
        std::string scope = rules_.fingerprint;
        for (const auto& approval : approvals_) {
            scope += '\0';
            scope += approval.directory ? 'D' : 'F';
            scope += utf8(approval.path.native());
        }
        result_.snapshot.scope = sha256(scope);
        auto root = open(root_);
        if (root.type != Entry::directory) gap(root_, Reason::unreadable);
        else { git(root.handle.value); tree(root_, root.handle.value, false, 0); }
        finish_aliases();
        checkpoint(stop_);
        if (previous) {
            const bool same = previous->scope == result_.snapshot.scope;
            if (!same) note(root_, Reason::scope_changed, Level::unknown);
            result_.changes = compare(*previous, result_.snapshot,
                result_.complete && same && requested_.empty());
            result_.previous = std::move(previous);
        } else {
            note(root_, Reason::no_baseline, Level::unknown);
            for (const auto& [path, stamp] : result_.snapshot.files) {
                (void)stamp;
                result_.changes.push_back({Reason::added, path, {}});
            }
        }
        if (agent_scope_) {
            agent_input(root_ / L"AGENTS.override.md");
            for (const auto& path : agent_scope_->inputs()) agent_input(path);
        }
        checkpoint(stop_);
        return std::move(result_);
    }
};

bool repo_directory(HANDLE directory) {
    auto dot = child(directory, L".git");
    if (dot.type == Entry::directory) return true;
    if (dot.type != Entry::file) return false;
    try {
        const auto line = read_small(dot.handle.value, 32768);
        return line.starts_with("gitdir: ") && !trim(std::string_view(line).substr(8)).empty();
    } catch (const Failed&) { return false; }
}

void search(const fs::path& root, HANDLE dir, unsigned depth, size_t& visited,
            Discovery& result, std::stop_token stop, bool nested) {
    if (repo_directory(dir)) {
        result.repositories.push_back(root);
        if (!nested) return;
    }
    if (depth >= depth_limit || result.repositories.size() >= limits::repositories) { result.complete = false; return; }
    if (!entries(dir, stop, [&](std::wstring_view name, DWORD attrs) {
        if (++visited > entry_limit || result.repositories.size() >= limits::repositories) return false;
        if (!(attrs & FILE_ATTRIBUTE_DIRECTORY) || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return true;
        const auto path = root / name;
        try { if (ignored.contains(key(path.filename()))) return true; }
        catch (const Failed&) { result.complete = false; return true; }
        const auto next = child(dir, name);
        if (next.type == Entry::directory) search(path, next.handle.value, depth + 1, visited, result, stop, nested);
        else result.complete = false;
        return true;
    })) result.complete = false;
}
}

std::vector<fs::path> CodexScope::inputs() const {
    static constexpr std::wstring_view names[] = {L"config.toml", L"requirements.toml", L"hooks.json",
        L"AGENTS.md", L"AGENTS.override.md", L"mcp.json", L".mcp.json", L"hooks", L"plugins",
        L"skills", L"rules", L"agents", L"marketplaces"};
    std::vector<fs::path> paths;
    for (const auto& base : {home, managed, user_agents})
        if (!base.empty()) for (auto name : names) paths.push_back(base / name);
    return paths;
}

bool hex_digest(std::string_view text, size_t length) {
    return text.size() == length && text.find_first_not_of("0123456789abcdef") == text.npos;
}
Rules Rules::load(const fs::path& path) {
    auto file = open(path);
    if (file.type != Entry::file) throw Failed("rules");
    const auto text = read_small(file.handle.value, limits::text_bytes);
    Rules result;
    result.fingerprint = sha256(text);
    const auto lines = split(text, '\n');
    if (lines.empty() || trim(lines.front()) != "RG-RULES\t1") throw Failed("rule version");
    for (auto line : std::span(lines).subspan(1)) {
        line = trim(line);
        if (line.empty() || line.starts_with('#')) continue;
        const auto fields = split(line, '\t');
        if (fields.size() == 3 && fields[0] == "watch" && !fields[2].empty()) {
            if (fields[1] == "dir") result.directories.emplace(fields[2]);
            else if (fields[1] == "name") result.names.emplace(fields[2]);
            else if (fields[1] == "script") result.extensions.emplace(fields[2]);
            else throw Failed("rule type");
        } else if (fields.size() == 4 && fields[0] == "blob" && hex_digest(fields[3], 40)) {
            result.blobs.push_back({std::string(fields[1]), std::string(fields[2]), std::string(fields[3])});
        } else if (fields.size() == 3 && fields[0] == "action") {
            if (!result.actions.emplace(fields[2], fields[1]).second) throw Failed("duplicate rule");
        } else throw Failed("rule format");
    }
    if (result.names.empty() || result.extensions.empty() || result.directories.empty()) throw Failed("empty rules");
    return result;
}

bool is_repo(const fs::path& path) {
    const auto root = open(path);
    return root.type == Entry::directory && repo_directory(root.handle.value);
}
Discovery discover(const fs::path& path, std::stop_token stop, bool nested) {
    const auto root = local_path(path);
    if (!root || !root->has_relative_path()) throw Failed("scope");
    const auto dir = open(*root);
    if (dir.type != Entry::directory) throw Failed("scope");
    Discovery result;
    size_t visited = 0;
    search(*root, dir.handle.value, 0, visited, result, stop, nested);
    std::ranges::sort(result.repositories);
    return result;
}
Scan scan(const fs::path& path, const Rules& rules, const std::set<Approval>& approvals,
          std::optional<Snapshot> previous, std::stop_token stop, const CodexScope* agent) {
    const auto root = local_path(path);
    if (!root || !root->has_relative_path()) throw Failed("scope");
    return Inspector(*root, rules, approvals, stop, agent).run(std::move(previous));
}

bool remote_relevant(std::wstring_view name, const Rules& rules) {
    const fs::path path(name);
    const auto file = key(path.filename());
    if (rules.names.contains(file) || file == "action.yml" || file == "action.yaml" ||
        file == "codeowners" || file == "agents.override.md") return true;
    for (const auto& part : path.parent_path()) {
        const auto dir = key(part);
        if (ignored.contains(dir)) return false;
        if (rules.directories.contains(dir) || dir == ".agents" || dir == ".githooks" ||
            dir == "hooks" || dir == "scripts") return true;
    }
    return rules.extensions.contains(key(path.extension())) ||
           file == "setup" || file == "install" || file == "bootstrap" || file == "start";
}

Scan scan_remote(const std::vector<std::wstring>& paths, const RemoteReader& read,
                 const Rules& rules, std::stop_token stop) {
    const std::set<Approval> approvals;
    return Inspector(fs::path(L"R:\\git-tree"), rules, approvals, stop, nullptr).run_remote(paths, read);
}

std::vector<Difference> compare(const Snapshot& old, const Snapshot& current, bool allow_missing) {
    std::vector<Difference> output;
    std::map<std::string, std::vector<std::wstring>> removed, added;
    for (const auto& [path, stamp] : old.files) {
        const auto found = current.files.find(path);
        if (found == current.files.end()) {
            if (allow_missing) removed[stamp.hash].push_back(path);
        } else if (stamp.hash != found->second.hash) output.push_back({Reason::modified, path, {}});
    }
    for (const auto& [path, stamp] : current.files)
        if (!old.files.contains(path)) added[stamp.hash].push_back(path);
    for (const auto& [hash, paths] : removed) {
        const auto match = added.find(hash);
        if (paths.size() == 1 && match != added.end() && match->second.size() == 1) {
            output.push_back({Reason::renamed, match->second.front(), paths.front()});
            added.erase(match);
        } else for (const auto& path : paths) output.push_back({Reason::removed, path, {}});
    }
    for (const auto& [hash, paths] : added)
        for (const auto& path : paths) output.push_back({Reason::added, path, {}});
    std::ranges::sort(output, {}, &Difference::path);
    return output;
}
}
