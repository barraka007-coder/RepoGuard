#include "folder_dialog.hpp"
#include "desktop.hpp"
#include "prompt.hpp"
#include "state.hpp"
#include "watch.hpp"
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <algorithm>
#include <memory>
#include <thread>

#ifdef _MSC_VER
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='amd64' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif

namespace {
using namespace rg;
enum Id { input_id = 100, add_id, find_id, run_id, stop_id, approve_id, access_id, theme_id, language_id,
          repo_id, findings_id, watch_id, watch_status_id, browse_id, launch_id, settings_id, github_id, github_token_id, startup_id };
constexpr UINT worker_done = WM_APP + 1;
constexpr UINT watch_notice = WM_APP + 2;
constexpr UINT guard_notice = WM_APP + 3;
constexpr UINT agent_exit = WM_APP + 4;
constexpr UINT tray_notice = WM_APP + 5;
constexpr UINT show_existing = WM_APP + 6;
constexpr UINT watch_delay_ms = 150;
constexpr size_t watch_limit = 8;
enum class Status {
    ready, running, discovered, discovery_partial, scanned, canceled, failed, approved,
    invalid_path, missing_repo, picker_failed, agent_needed, agent_saved, agent_invalid,
    guard_ready, guard_denied, guard_changed, agent_started, agent_busy, session_alert, session_gap,
    remote_ready, remote_saved, token_saved, token_invalid, startup_saved
};
struct Repo {
    fs::path path;
    std::set<Approval> approvals;
    std::optional<SYSTEMTIME> last;
    size_t added = 0, changed = 0, findings = 0;
    bool complete = true;
    std::shared_ptr<DirectoryWatch> watch;
    WPARAM watch_token = 0;
    std::optional<WatchNotice> notice;
    std::wstring noticed_path;
    std::optional<Snapshot> observed;
    bool pending = false, stale = false, manual_watch = false;
    std::set<std::string> notified;

    explicit Repo(fs::path repository) : path(std::move(repository)) {}
};
struct Work {
    Status status = Status::failed;
    Discovery discovery;
    std::optional<Scan> result;
    std::optional<Preflight> preflight;
    std::optional<CodexScope> scope;
    std::vector<std::shared_ptr<DirectoryWatch>> guard_watches;
    bool launching = false, launch_after_settings = false, session_scan = false;
    WPARAM guard_token = 0;
    fs::path scanned_path;
    bool github_prompt = false;
    std::optional<GitHubTarget> hint;
    std::optional<GitHubReport> remote;
    GitHubGet transport;
};
struct Row { Finding finding; std::wstring old_path; };

class Window {
    HWND window_{}, input_{}, list_{}, findings_{}, detail_{}, status_{}, watch_status_{};
    HWND add_{}, find_{}, run_{}, stop_{}, approve_{}, access_{}, language_{}, theme_{}, watch_button_{};
    HWND title_{}, repos_label_{}, findings_label_{}, detail_label_{}, browse_{}, launch_{};
    HWND github_button_{};
    HMENU menu_bar_{}, settings_menu_{};
    Tray tray_;
    UINT taskbar_restart_{};
    bool tray_mode_ = false, startup_registered_ = false;
    bool remote_reviewed_ = false;
    GitHubGet github_transport_;
    std::optional<GitHubToken> github_token_;
    std::wstring github_address_;
    std::optional<GitHubReport> remote_report_;
    SYSTEMTIME remote_checked_{};
    ULONGLONG balloon_at_ = 0;
    std::unique_ptr<AgentProcess> agent_;
    fs::path session_repo_;
    std::optional<CodexScope> session_scope_;
    std::optional<Snapshot> session_snapshot_;
    std::set<std::string> session_seen_;
    std::vector<std::shared_ptr<DirectoryWatch>> session_watches_;
    WPARAM session_token_ = 0;
    bool guard_report_ = false, session_gap_ = false;
    HBRUSH background_{}, panel_{};
    HFONT font_{}, title_font_{};
    UINT dpi_ = 96;
    bool cs_ = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CZECH;
    bool dark_ = false, closing_ = false, reviewing_ = false, observed_comparison_ = false;
    Status status_value_ = Status::ready;
    std::optional<State> store_;
    std::vector<Repo> repos_;
    std::optional<Scan> report_;
    std::vector<Row> rows_;
    std::jthread worker_;
    Work work_;
    int active_ = -1;
    UINT_PTR next_token_ = 0, watch_timer_ = 0;

    Repo* active_repo() { return active_ < 0 ? nullptr : &repos_[static_cast<size_t>(active_)]; }
    const Repo* active_repo() const { return active_ < 0 ? nullptr : &repos_[static_cast<size_t>(active_)]; }
    const wchar_t* t(const wchar_t* en, const wchar_t* cs) const { return cs_ ? cs : en; }

    const Scan* displayed_scan() const {
        return remote_report_ ? &remote_report_->scan : report_ ? &*report_ : nullptr;
    }
    const wchar_t* reason(Reason value) const {
        switch (value) {
        case Reason::remote_network: return t(L"GitHub request failed or timed out.", L"Požadavek na GitHub selhal nebo vypršel.");
        case Reason::remote_denied: return t(L"Repository or information unavailable. Check identity and read permissions.", L"Repozitář nebo údaje nejsou dostupné. Zkontrolujte adresu a oprávnění ke čtení.");
        case Reason::remote_limit: return t(L"GitHub rate limit or a bounded inspection limit was reached.", L"Byl dosažen limit GitHubu nebo limit rozsahu kontroly.");
        case Reason::remote_invalid: return t(L"GitHub returned an incomplete or inconsistent response.", L"GitHub vrátil neúplnou nebo rozpornou odpověď.");
        case Reason::branch_open: return t(L"GitHub reports this branch is unprotected.", L"GitHub uvádí, že tato větev není chráněná.");
        case Reason::branch_protected: return t(L"GitHub reports branch protection. The listed rule identifies any available detail.", L"GitHub hlásí ochranu větve. Uvedené pravidlo označuje dostupnou podrobnost.");
        case Reason::rules_available: return t(L"Active rules / distinct rulesets applying to this branch.", L"Aktivní pravidla / samostatné sady pravidel platné pro tuto větev.");
        case Reason::protection_unknown: return t(L"Detailed protection or rulesets are unavailable with the current permissions.", L"Podrobná ochrana nebo pravidla nejsou s nynějším oprávněním dostupné.");
        case Reason::owners_missing: return t(L"CODEOWNERS is missing from the standard locations.", L"CODEOWNERS na obvyklých místech chybí.");
        case Reason::owners_present: return t(L"CODEOWNERS is present in the commit. Its enforcement depends on branch settings.", L"Commit obsahuje CODEOWNERS. Vynucení závisí na nastavení větve.");
        case Reason::branch_default: return t(L"The repository default branch was selected.", L"Byla vybrána výchozí větev repozitáře.");
        case Reason::exact_blob: return t(L"Exact Git blob fingerprint published for AI Hulud.", L"Přesná shoda s publikovaným otiskem objektu Git kampaně AI Hulud.");
        case Reason::campaign_action: return t(L"Action name matches a name reported in the AI Hulud campaign.", L"Název Action odpovídá názvu zaznamenanému u kampaně AI Hulud.");
        case Reason::campaign_loader: return t(L"Path and configuration or file size match an AI Hulud pattern.", L"Cesta a konfigurace nebo velikost souboru odpovídají vzoru kampaně AI Hulud.");
        case Reason::automatic: return t(L"This hook, task or lifecycle command can run automatically.", L"Tento hook, úloha nebo příkaz životního cyklu se může spustit automaticky.");
        case Reason::unpinned: return t(L"Remote Action uses a mutable reference. Review the resolved version.", L"Vzdálená Action používá měnitelný odkaz. Ověřte použitou verzi.");
        case Reason::privileged: return t(L"Workflow can have elevated access or expose secrets across jobs.", L"Workflow může mít zvýšená oprávnění nebo zpřístupnit tajné hodnoty úlohám.");
        case Reason::agent_configuration: return t(L"Codex configuration enables hooks, plugins, MCP, or another execution-sensitive setting.",
            L"Konfigurace Codexu obsahuje hook, plugin, MCP nebo jiné nastavení ovlivňující spouštění.");
        case Reason::unsafe_agent_settings: return t(L"Codex configuration requests full access or bypasses hook trust.",
            L"Konfigurace Codexu požaduje plný přístup nebo obejití důvěryhodnosti hooků.");
        case Reason::agent_instruction: return t(L"Agent text asks to override earlier instructions or approvals.", L"Text vyzývá agenta k obejití dřívějších pokynů nebo schvalování.");
        case Reason::risky_command: return t(L"Command resembles remote execution, encoded execution or broad deletion.", L"Příkaz připomíná spuštění vzdáleného či zakódovaného kódu nebo rozsáhlé mazání.");
        case Reason::hooks_path: return t(L"Git configuration points to a different hooks directory.", L"Konfigurace Gitu odkazuje na jinou složku s hooky.");
        case Reason::external: return t(L"External path requires authorization before it can be inspected.", L"Kontrola externí cesty vyžaduje předchozí povolení.");
        case Reason::invalid_reference: return t(L"Reference requires expansion or could not be resolved locally.", L"Odkaz vyžaduje expanzi nebo jej nelze vyhodnotit místně.");
        case Reason::incomplete: return t(L"Content or traversal falls outside the available analysis.", L"Obsah nebo průchod složkou překračuje dostupný rozsah analýzy.");
        case Reason::unreadable: return t(L"Read blocked by permissions, sharing, link policy or file type.", L"Čtení brání oprávnění, sdílení, pravidla pro odkazy nebo typ souboru.");
        case Reason::malformed: return t(L"Configuration could not be parsed within the scan limits.", L"Konfiguraci se nepodařilo rozebrat v mezích kontroly.");
        case Reason::no_baseline: return t(L"No approved baseline. File trust remains unverified.", L"Chybí schválený výchozí stav. Důvěryhodnost souborů zůstává neověřená.");
        case Reason::scope_changed: return t(L"Rules or authorized scope differ from the approved baseline.", L"Pravidla nebo povolený rozsah se liší od výchozího stavu.");
        case Reason::added: return t(L"Newly observed file.", L"Nově pozorovaný soubor.");
        case Reason::modified: return t(L"SHA-256 differs from the reference fingerprint.", L"SHA-256 se liší od referenčního otisku.");
        case Reason::removed: return t(L"Previously observed file is missing.", L"Dříve pozorovaný soubor chybí.");
        case Reason::renamed: return t(L"One old and one new path share the same SHA-256.", L"Jedna stará a jedna nová cesta mají shodný SHA-256.");
        }
        return L"";
    }
    const wchar_t* level(Level value) const {
        switch (value) {
        case Level::prevention: return t(L"Prevention gap", L"Mezera v ochraně");
        case Level::indicator: return t(L"High · indicator", L"Vysoká · indikátor");
        case Level::suspicious: return t(L"Review · suspicious", L"Ke kontrole · podezření");
        case Level::change: return t(L"Info · change", L"Info · změna");
        case Level::unknown: return t(L"Unknown", L"Neověřeno");
        }
        return L"";
    }
    int px(int logical) const { return MulDiv(logical, static_cast<int>(dpi_), 96); }
    HWND control(const wchar_t* cls, DWORD style, Id id = static_cast<Id>(0), DWORD ex = 0) {
        auto hwnd = CreateWindowExW(ex, cls, L"", WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0,
            window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        SendMessageW(hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        return hwnd;
    }
    void create() {
        dpi_ = GetDpiForWindow(window_);
        font_ = CreateFontW(-px(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        title_font_ = CreateFontW(-px(28), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        title_ = control(L"STATIC", SS_LEFT);
        SendMessageW(title_, WM_SETFONT, reinterpret_cast<WPARAM>(title_font_), TRUE);
        SetWindowTextW(title_, L"RepoGuard");
        theme_ = control(L"BUTTON", WS_TABSTOP, theme_id);
        language_ = control(L"BUTTON", WS_TABSTOP, language_id);
        input_ = control(L"EDIT", WS_TABSTOP | ES_AUTOHSCROLL, input_id, WS_EX_CLIENTEDGE);
        SendMessageW(input_, EM_SETLIMITTEXT, 32000, 0);
        browse_ = control(L"BUTTON", WS_TABSTOP, browse_id);
        add_ = control(L"BUTTON", WS_TABSTOP, add_id);
        find_ = control(L"BUTTON", WS_TABSTOP, find_id);
        repos_label_ = control(L"STATIC", SS_LEFT);
        list_ = control(L"LISTBOX", LBS_NOTIFY | WS_TABSTOP | WS_VSCROLL | WS_HSCROLL | LBS_NOINTEGRALHEIGHT,
                        repo_id, WS_EX_CLIENTEDGE);
        findings_label_ = control(L"STATIC", SS_LEFT);
        findings_ = control(L"LISTBOX", LBS_NOTIFY | WS_TABSTOP | WS_VSCROLL | WS_HSCROLL | LBS_NOINTEGRALHEIGHT,
                            findings_id, WS_EX_CLIENTEDGE);
        detail_label_ = control(L"STATIC", SS_LEFT);
        detail_ = control(L"EDIT", WS_TABSTOP | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL,
                          static_cast<Id>(0), WS_EX_CLIENTEDGE);
        run_ = control(L"BUTTON", WS_TABSTOP, run_id);
        stop_ = control(L"BUTTON", WS_TABSTOP, stop_id);
        access_ = control(L"BUTTON", WS_TABSTOP, access_id);
        approve_ = control(L"BUTTON", WS_TABSTOP, approve_id);
        status_ = control(L"STATIC", SS_LEFT);
        watch_button_ = control(L"BUTTON", WS_TABSTOP, watch_id);
        watch_status_ = control(L"STATIC", SS_LEFT, watch_status_id);
        launch_ = control(L"BUTTON", WS_TABSTOP, launch_id);
        github_button_ = control(L"BUTTON", WS_TABSTOP, github_id);
        tray_.configure(window_, tray_notice);
        taskbar_restart_ = RegisterWindowMessageW(L"TaskbarCreated");
        menu_bar_ = CreateMenu();
        settings_menu_ = CreatePopupMenu();
        if (menu_bar_ && settings_menu_) {
            AppendMenuW(settings_menu_, MF_STRING, settings_id, L"Agent");
            AppendMenuW(settings_menu_, MF_STRING, github_token_id, L"GitHub token");
            AppendMenuW(settings_menu_, MF_STRING, startup_id, L"Startup");
            AppendMenuW(menu_bar_, MF_POPUP, reinterpret_cast<UINT_PTR>(settings_menu_), L"Settings");
            SetMenu(window_, menu_bar_);
        }
        try { startup_registered_ = login_startup(); }
        catch (const Failed&) {}
        try {
            store_.emplace();
            for (const auto& path : store_->repositories()) repos_.emplace_back(path);
        } catch (const Failed&) { status_value_ = Status::failed; }
        captions();
        repository_list();
        palette();
    }
    void captions() {
        SetWindowTextW(browse_, t(L"Browse…", L"Procházet…"));
        SetWindowTextW(launch_, t(L"Launch agent", L"Spustit agenta"));
        SetWindowTextW(github_button_, t(L"Check GitHub", L"Zkontrolovat GitHub"));
        if (menu_bar_ && settings_menu_) {
            ModifyMenuW(menu_bar_, 0, MF_BYPOSITION | MF_POPUP, reinterpret_cast<UINT_PTR>(settings_menu_),
                        t(L"Settings", L"Nastavení"));
            ModifyMenuW(settings_menu_, settings_id, MF_BYCOMMAND | MF_STRING, settings_id,
                        t(L"Agent…", L"Agent…"));
            ModifyMenuW(settings_menu_, github_token_id, MF_BYCOMMAND | MF_STRING, github_token_id,
                        t(L"GitHub token…", L"Token GitHubu…"));
            ModifyMenuW(settings_menu_, startup_id, MF_BYCOMMAND | MF_STRING |
                        (startup_registered_ ? MF_CHECKED : MF_UNCHECKED), startup_id,
                        t(L"Start at Windows sign-in", L"Spouštět při přihlášení do Windows"));
            DrawMenuBar(window_);
        }
        SetWindowTextW(add_, t(L"Add repository", L"Přidat repozitář"));
        SetWindowTextW(find_, t(L"Find in folder", L"Hledat ve složce"));
        SetWindowTextW(run_, t(L"Scan", L"Zkontrolovat"));
        SetWindowTextW(stop_, t(L"Cancel", L"Přerušit"));
        SetWindowTextW(approve_, t(L"Approve baseline", L"Schválit výchozí stav"));
        SetWindowTextW(access_, t(L"Authorize path", L"Povolit cestu"));
        SetWindowTextW(repos_label_, t(L"Repositories", L"Repozitáře"));
        if (!remote_report_) SetWindowTextW(findings_label_, t(L"Local findings and changes", L"Místní nálezy a změny"));
        SetWindowTextW(detail_label_, t(L"Details and masked preview", L"Podrobnosti a maskovaný náhled"));
        SetWindowTextW(language_, t(L"Čeština", L"English"));
        SetWindowTextW(theme_, dark_ ? t(L"Light mode", L"Světlý režim") : t(L"Dark mode", L"Tmavý režim"));
        SendMessageW(input_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(
            t(L"Enter a local folder or browse", L"Zadejte cestu nebo vyberte místní složku")));
        update();
    }
    void palette() {
        if (background_) DeleteObject(background_);
        if (panel_) DeleteObject(panel_);
        background_ = CreateSolidBrush(dark_ ? RGB(24, 28, 35) : RGB(242, 245, 249));
        panel_ = CreateSolidBrush(dark_ ? RGB(38, 44, 54) : RGB(255, 255, 255));
        const BOOL active = dark_;
        DwmSetWindowAttribute(window_, 20, &active, sizeof active);
        for (auto hwnd : {add_, find_, run_, stop_, approve_, access_, watch_button_, launch_, github_button_, theme_, language_, input_, browse_, list_, findings_, detail_})
            SetWindowTheme(hwnd, dark_ ? L"DarkMode_Explorer" : nullptr, nullptr);
        RedrawWindow(window_, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
    void layout(int width, int height) {
        const int edge = px(16), gap = px(8), button = px(144), row = px(31);
        auto move = [](HWND hwnd, int x, int y, int w, int h) { MoveWindow(hwnd, x, y, w, h, TRUE); };
        const int right = width - edge, usable = right - edge;
        const int repo_w = std::clamp(usable / 3, px(205), px(380));
        const int split_x = edge + repo_w + gap * 2;
        const int right_w = right - split_x;
        const int content = px(118), bottom = height - px(105);
        const int middle = content + (bottom - content) * 47 / 100;
        move(title_, edge, px(12), px(175), px(38));
        const int tool = px(125);
        move(github_button_, right - 4 * tool - 3 * gap, edge, tool, row);
        move(launch_, right - 3 * tool - 2 * gap, edge, tool, row);
        move(theme_, right - 2 * tool - gap, edge, tool, row);
        move(language_, right - tool, edge, tool, row);
        const int browse_left = right - 2 * (button + gap) - px(102);
        move(input_, edge, px(60), browse_left - edge - gap, row);
        move(browse_, browse_left, px(60), px(102), row);
        move(add_, right - 2 * button - gap, px(60), button, row);
        move(find_, right - button, px(60), button, row);
        move(repos_label_, edge, px(97), repo_w, px(20));
        move(findings_label_, split_x, px(97), right_w, px(20));
        move(list_, edge, content, repo_w, bottom - content);
        move(findings_, split_x, content, right_w, middle - content);
        move(detail_label_, split_x, middle + gap, right_w, px(20));
        move(detail_, split_x, middle + gap + px(21), right_w, bottom - middle - gap - px(21));
        move(run_, edge, bottom + gap, px(108), row);
        move(stop_, edge + px(108) + gap, bottom + gap, px(90), row);
        move(watch_button_, edge + px(198) + 2 * gap, bottom + gap, px(132), row);
        move(approve_, right - px(166), bottom + gap, px(166), row);
        move(access_, right - px(166) - button - gap, bottom + gap, button, row);
        move(status_, edge, height - px(54), usable, px(24));
        move(watch_status_, edge, height - px(30), usable, px(24));
    }
    void repository_list() {
        SendMessageW(list_, LB_RESETCONTENT, 0, 0);
        for (const auto& repo : repos_) {
            const auto label = repository_label(repo);
            SendMessageW(list_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        }
        SendMessageW(list_, LB_SETHORIZONTALEXTENT, px(2400), 0);
        if (active_ >= 0) SendMessageW(list_, LB_SETCURSEL, active_, 0);
        update();
    }
    std::wstring repository_label(const Repo& repo) const {
        std::wstring label;
        if (repo.watch && repo.stale) label = t(L"[Change] ", L"[Změna] ");
        else if (repo.watch) label = t(L"[Watching] ", L"[Sledováno] ");
        else if (repo.notice == WatchNotice::stopped) label = t(L"[Watch stopped] ", L"[Sledování ukončeno] ");
        return label + safe_display(repo.path.native());
    }
    void refresh_repo(size_t index) {
        const auto top = SendMessageW(list_, LB_GETTOPINDEX, 0, 0);
        const auto label = repository_label(repos_[index]);
        SendMessageW(list_, LB_DELETESTRING, index, 0);
        SendMessageW(list_, LB_INSERTSTRING, index, reinterpret_cast<LPARAM>(label.c_str()));
        if (active_ >= 0) SendMessageW(list_, LB_SETCURSEL, active_, 0);
        SendMessageW(list_, LB_SETTOPINDEX, static_cast<WPARAM>(top), 0);
    }
    const Row* selected_row() const {
        const auto i = SendMessageW(findings_, LB_GETCURSEL, 0, 0);
        return i >= 0 && static_cast<size_t>(i) < rows_.size() ? &rows_[static_cast<size_t>(i)] : nullptr;
    }
    void preview(std::wstring& text, const Stamp* stamp, const wchar_t* label) const {
        if (!stamp) return;
        text += L"\r\n";
        text += label;
        text += L" · SHA-256 " + wide(stamp->hash) + L" · " + std::to_wstring(stamp->bytes) + L" B\r\n";
        for (char token : stamp->shape) {
            switch (token) {
            case 'B': text += t(L"[blank]", L"[prázdný řádek]"); break;
            case 'C': text += t(L"[masked comment]", L"[maskovaný komentář]"); break;
            case 'A': text += t(L"[masked assignment]", L"[maskované přiřazení]"); break;
            case 'S': text += t(L"[delimiter]", L"[oddělovač]"); break;
            case '+': text += t(L"[preview truncated]", L"[zkrácený náhled]"); break;
            default: text += t(L"[masked text]", L"[maskovaný text]"); break;
            }
            text += L"\r\n";
        }
    }
    std::wstring remote_summary(bool full) const {
        if (!remote_report_) return {};
        const auto& remote = *remote_report_;
        wchar_t date[32]{}, time[32]{};
        const auto locale = cs_ ? L"cs-CZ" : L"en-US";
        GetDateFormatEx(locale, DATE_SHORTDATE, &remote_checked_, nullptr, date, 32, nullptr);
        GetTimeFormatEx(locale, TIME_NOSECONDS, &remote_checked_, nullptr, time, 32);
        return L"GitHub · " + wide(remote.target.repo.identity()) + L" · " + safe_display(wide(remote.target.branch)) +
            (remote.default_branch ? t(L" (default branch)", L" (výchozí větev)") : L"") + L" · " +
            (remote.commit.empty() ? t(L"SHA unverified", L"SHA neověřeno") : wide(remote.commit.substr(0, full ? 40 : 10))) +
            L" · " + date + L" " + time +
            (remote.scan.complete ? L"" : t(L" · incomplete scan", L" · neúplná kontrola")) +
            (remote.retry_seconds ? std::wstring(t(L" · retry in ", L" · opakujte za ")) +
                std::to_wstring(remote.retry_seconds) + L" s" : L"");
    }
    void show_detail() {
        std::wstring text;
        if (remote_report_) text = remote_summary(true) + L"\r\n\r\n";
        if (const auto* row = selected_row()) {
            const auto& item = row->finding;
            text += safe_display(item.path) + L"\r\n" + level(item.level) + L"\r\n" + reason(item.reason) + L"\r\n";
            if (!item.rule.empty()) text += safe_display(wide(item.rule)) + L"\r\n";
            if (!row->old_path.empty())
                text += std::wstring(t(L"Previous path · ", L"Dřívější cesta · ")) + safe_display(row->old_path) + L"\r\n";
            const auto lookup = [](const Snapshot& snapshot, const std::wstring& path) -> const Stamp* {
                const auto it = snapshot.files.find(path);
                return it == snapshot.files.end() ? nullptr : &it->second;
            };
            if (const auto* scan = displayed_scan()) {
                const auto& previous_path = row->old_path.empty() ? item.path : row->old_path;
                if (scan->previous) {
                    preview(text, lookup(*scan->previous, previous_path),
                            t(L"Approved baseline", L"Schválený výchozí stav"));
                } else if (const auto* repo = active_repo(); !remote_report_ && observed_comparison_ && repo &&
                           repo->observed && repo->observed->scope == scan->snapshot.scope) {
                    preview(text, lookup(*repo->observed, previous_path),
                            t(L"Session observation", L"Pozorování z této relace"));
                }
                preview(text, lookup(scan->snapshot, item.path), t(L"Current scan", L"Aktuální kontrola"));
            }
        }
        SetWindowTextW(detail_, text.c_str());
        update();
    }
    void render() {
        rows_.clear();
        SendMessageW(findings_, LB_RESETCONTENT, 0, 0);
        SetWindowTextW(findings_label_, remote_report_ ?
            t(L"GitHub findings and changes", L"Nálezy a změny z GitHubu") :
            t(L"Local findings and changes", L"Místní nálezy a změny"));
        if (const auto* scan = displayed_scan()) {
            for (const auto& finding : scan->findings) rows_.push_back({finding, {}});
            std::ranges::stable_sort(rows_, {}, [](const Row& row) { return row.finding.level; });
            for (const auto& item : scan->changes)
                rows_.push_back({{Level::change, item.reason, item.path, {}, {}, false}, item.old_path});
            for (const auto& row : rows_) {
                const auto& item = row.finding;
                auto label = std::wstring(level(item.level)) + L"  |  " + safe_display(item.path);
                if (item.level == Level::change) label += L"  |  " + std::wstring(reason(item.reason));
                SendMessageW(findings_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
            }
        }
        SendMessageW(findings_, LB_SETHORIZONTALEXTENT, px(2400), 0);
        if (!rows_.empty()) SendMessageW(findings_, LB_SETCURSEL, 0, 0);
        show_detail();
    }
    std::wstring status_text() const {
        switch (status_value_) {
        case Status::remote_ready: return remote_summary(false);
        case Status::remote_saved: return remote_summary(false) + t(L" · baseline saved", L" · výchozí stav uložen");
        case Status::token_saved: return t(L"GitHub token settings updated.", L"Nastavení tokenu GitHubu bylo uloženo.");
        case Status::token_invalid: return t(L"Token could not be accepted or saved. Use a fine-grained GitHub PAT.", L"Token se nepodařilo přijmout nebo uložit. Použijte fine-grained PAT GitHubu.");
        case Status::startup_saved: return t(L"Windows sign-in setting updated.", L"Nastavení spuštění při přihlášení bylo uloženo.");
        case Status::running: return t(L"Working…", L"Probíhá kontrola…");
        case Status::canceled: return t(L"Operation canceled.", L"Operace byla přerušena.");
        case Status::failed: return t(L"Operation failed. Check path, available rules and local state.", L"Operace selhala. Zkontrolujte cestu, pravidla a místní úložiště.");
        case Status::invalid_path: return t(L"Choose an existing local folder below the drive root.", L"Vyberte existující místní složku pod kořenem disku.");
        case Status::missing_repo: return t(L"Git repository not found. Use Find in folder to search subfolders.", L"Repozitář Gitu nebyl nalezen. Podadresáře prověříte tlačítkem Hledat ve složce.");
        case Status::picker_failed: return t(L"The folder dialog could not open. You can enter the full path.", L"Výběr složky se nepodařilo otevřít. Úplnou cestu můžete zadat ručně.");
        case Status::discovered: return t(L"Discovery complete. Select a repository.", L"Hledání dokončeno. Vyberte repozitář.");
        case Status::discovery_partial: return t(L"Discovery reached a limit or skipped an inaccessible folder.", L"Hledání dosáhlo limitu nebo přeskočilo nepřístupnou složku.");
        case Status::agent_needed: return t(L"Choose a standalone Codex CLI in Settings.", L"V Nastavení vyberte samostatné CLI Codex.");
        case Status::agent_saved: return t(L"Codex CLI path and fingerprint saved.", L"Cesta a otisk CLI Codex byly uloženy.");
        case Status::agent_invalid: return t(L"Codex CLI could not be verified. Check Settings.", L"CLI Codex se nepodařilo ověřit. Zkontrolujte Nastavení.");
        case Status::guard_denied: return t(L"Launch blocked. Review the findings and inspection coverage.", L"Spuštění zamítnuto. Zkontrolujte nálezy a rozsah kontroly.");
        case Status::guard_changed: return t(L"Files changed during review. Start a new preflight.", L"Během kontroly se změnily soubory. Spusťte novou kontrolu před spuštěním.");
        case Status::agent_started: return t(L"Codex CLI started. Session monitoring is active.", L"CLI Codex bylo spuštěno. Sledování relace je aktivní.");
        case Status::agent_busy: return t(L"A Codex CLI session started by RepoGuard is already running.", L"CLI Codex spuštěné přes RepoGuard už běží.");
        case Status::session_alert: return t(L"Session changes detected. Review the findings.", L"Zjištěny změny během relace. Zkontrolujte nálezy.");
        case Status::session_gap: return t(L"Session monitoring lost coverage. Review the repository manually.", L"Sledování relace ztratilo pokrytí. Zkontrolujte repozitář ručně.");
        case Status::approved: return t(L"Baseline saved. It describes the reviewed scan.", L"Výchozí stav byl uložen podle přezkoumané kontroly.");
        default: break;
        }
        if (active_ < 0) return t(L"Choose a local path to get started.", L"Začněte zadáním místní cesty.");
        const auto& repo = repos_[static_cast<size_t>(active_)];
        if (!repo.last) return t(L"No scan in this session.", L"V této relaci zatím neproběhla kontrola.");
        wchar_t time[32]{};
        GetTimeFormatEx(cs_ ? L"cs-CZ" : L"en-US", 0, &*repo.last, nullptr, time, 32);
        return std::wstring(time) + L"   ·   " + std::to_wstring(repo.added) + t(L" new", L" nových") +
            L"   ·   " + std::to_wstring(repo.changed) + t(L" changed", L" změněných") +
            L"   ·   " + std::to_wstring(repo.findings) + t(L" findings", L" nálezů") +
            (repo.complete ? t(L"   ·   Trust unverified", L"   ·   Důvěryhodnost neověřena") :
                             t(L"   ·   Incomplete scan", L"   ·   Neúplná kontrola"));
    }
    void update() const {
        const bool busy = worker_.joinable();
        for (auto hwnd : {add_, find_, list_, input_, browse_}) EnableWindow(hwnd, !busy);
        EnableWindow(run_, !busy && active_ >= 0);
        EnableWindow(stop_, busy && !worker_.get_stop_token().stop_requested());
        const auto* repo = active_repo();
        const bool remote_approval = remote_report_ && remote_report_->scan.complete && !remote_report_->commit.empty() &&
            !remote_reviewed_ && remote_report_->previous_commit != remote_report_->commit;
        EnableWindow(approve_, !busy && (remote_report_ ? remote_approval :
            repo && !repo->stale && report_ && report_->complete && !guard_report_));
        SetWindowTextW(approve_, remote_report_ ? t(L"Approve GitHub state", L"Schválit stav GitHubu") :
            t(L"Approve baseline", L"Schválit výchozí stav"));
        EnableWindow(github_button_, !busy && !reviewing_ && store_.has_value());
        const bool watching = repo && (repo->watch || repo->manual_watch);
        EnableWindow(watch_button_, repo && (!busy || watching) && repo->path != session_repo_);
        EnableWindow(launch_, repo && !busy && !reviewing_);
        SetWindowTextW(watch_button_, watching ? t(L"Stop watching", L"Ukončit sledování") :
            t(L"Watch", L"Sledovat"));
        const auto* row = selected_row();
        EnableWindow(access_, !busy && !remote_report_ && repo && repo->path != session_repo_ && row && row->finding.authorize.has_value());
        const auto status = status_text();
        SetWindowTextW(status_, status.c_str());
        const auto live = watch_status(repo);
        SetWindowTextW(watch_status_, live.c_str());
    }
    std::wstring watch_status(const Repo* repo) const {
        if (!repo) return L"";
        if (repo->path == session_repo_) {
            if (session_gap_) return t(L"Guarded session · monitoring gap", L"Chráněná relace · mezera ve sledování");
            if (repo->pending) return t(L"Guarded session · change awaiting review", L"Chráněná relace · změna čeká na kontrolu");
            return t(L"Guarded session · changes are detected locally", L"Chráněná relace · změny se zjišťují místně");
        }
        if (repo->manual_watch && !repo->watch)
            return t(L"Saved watch unavailable. Stop watching to remove it.", L"Uložené sledování není dostupné. Zrušíte ho tlačítkem Ukončit sledování.");
        if (repo->notice == WatchNotice::stopped)
            return t(L"Watching stopped. Check the directory and enable watching again.",
                     L"Sledování skončilo. Ověřte složku a zapněte ho znovu.");
        if (!repo->watch) return L"";
        if (repo->notice == WatchNotice::overflow) {
            if (repo->stale || worker_.joinable())
                return t(L"Notification gap · full scan required", L"Mezera v oznámeních · nutná úplná kontrola");
            return t(L"Watching · rescanned after a notification gap", L"Sledování · po mezeře proběhla úplná kontrola");
        }
        if (repo->pending || (repo->stale && worker_.joinable())) {
            if (repo->notice)
                return t(L"Filesystem change detected · ", L"Zjištěna změna souborů · ") + repo->noticed_path;
            return t(L"Watching · initial scan pending", L"Sledování · čeká na první kontrolu");
        }
        if (!repo->noticed_path.empty())
            return t(L"Watching · last notification · ", L"Sledování · poslední oznámení · ") + repo->noticed_path;
        return t(L"Watching", L"Sledování je zapnuté");
    }
    std::wstring entered() const {
        const int size = GetWindowTextLengthW(input_);
        std::wstring text(static_cast<size_t>(size) + 1, L'\0');
        GetWindowTextW(input_, text.data(), size + 1);
        text.resize(static_cast<size_t>(size));
        const auto first = text.find_first_not_of(L" \t");
        if (first == text.npos) return {};
        text = text.substr(first, text.find_last_not_of(L" \t") - first + 1);
        if (text.size() >= 2 && text.front() == L'"' && text.back() == L'"') text = text.substr(1, text.size() - 2);
        return text;
    }
    std::optional<fs::path> browse(const wchar_t* title) {
        const auto typed = local_path(fs::path(entered()));
        const auto* repo = active_repo();
        const auto initial = typed ? *typed : repo ? repo->path : executable_directory().root_path();
        reviewing_ = true;
        std::optional<fs::path> selected;
        try {
            selected = choose_local_folder(window_, initial, title,
                t(L"Choose an existing folder on a local disk below the drive root.",
                  L"Vyberte existující složku pod kořenem místního disku."));
        } catch (...) {
            status_value_ = Status::picker_failed;
        }
        reviewing_ = false;
        if (selected) {
            SetWindowTextW(input_, selected->c_str());
            status_value_ = Status::ready;
        }
        schedule_watch_scan();
        update();
        return selected;
    }
    template<class Task> void start(Task task) {
        work_ = {};
        status_value_ = Status::running;
        worker_ = std::jthread([this, task = std::move(task)](std::stop_token stop) mutable {
            try { task(stop, work_); checkpoint(stop); }
            catch (const Canceled&) { work_.status = Status::canceled; }
            catch (...) { work_.status = Status::failed; }
            PostMessageW(window_, worker_done, 0, 0);
        });
        update();
    }
    void cancel_watch_timer() {
        if (watch_timer_) {
            KillTimer(window_, watch_timer_);
            watch_timer_ = 0;
        }
    }
    Repo* pending_repo() {
        auto* repo = active_repo();
        if (repo && repo->watch && repo->pending) return repo;
        const auto found = std::ranges::find_if(repos_, [](const Repo& item) { return item.watch && item.pending; });
        return found == repos_.end() ? nullptr : &*found;
    }
    void save_watches() const {
        if (!store_) return;
        std::vector<fs::path> paths;
        for (const auto& repo : repos_) if (repo.manual_watch) paths.push_back(repo.path);
        store_->save_watched_repositories(paths);
    }
    void restore_watches() {
        if (!store_) return;
        try {
            for (const auto& path : store_->watched_repositories()) {
                auto repo = std::ranges::find(repos_, path, &Repo::path);
                if (repo == repos_.end()) continue;
                repo->manual_watch = true;
                try {
                    if (!is_repo(path)) continue;
                    repo->watch_token = ++next_token_;
                    repo->watch = std::make_shared<DirectoryWatch>(path, window_, watch_notice, repo->watch_token);
                    repo->pending = repo->stale = true;
                } catch (const Failed&) { repo->notice = WatchNotice::stopped; }
            }
        } catch (const Failed&) { status_value_ = Status::failed; }
        repository_list();
        schedule_watch_scan();
        update();
    }
    void watch_alert(Repo& repo, const Scan& result) {
        if (!tray_mode_) return;
        size_t fresh = 0;
        for (const auto& finding : result.findings) {
            if (finding.level != Level::indicator && finding.level != Level::suspicious) continue;
            if (repo.notified.size() >= 2048) break;
            if (repo.notified.insert(session_id(finding, result.snapshot)).second) ++fresh;
        }
        const auto now = GetTickCount64();
        if (fresh && (!balloon_at_ || now - balloon_at_ >= 30000)) {
            tray_.alert(L"RepoGuard", t(L"New security findings. Open RepoGuard to view them.",
                                         L"Nové bezpečnostní nálezy. Podrobnosti najdete v RepoGuardu."));
            balloon_at_ = now;
        }
    }
    void schedule_watch_scan() {
        auto* repo = pending_repo();
        if (closing_ || reviewing_ || worker_.joinable() || watch_timer_ ||
            !repo || !repo->watch || !repo->pending) return;
        watch_timer_ = SetTimer(window_, ++next_token_, watch_delay_ms, nullptr);
        if (!watch_timer_) scan_now(true, repo);
    }
    void watch_timer(UINT_PTR token) {
        if (!watch_timer_ || token != watch_timer_) return;
        cancel_watch_timer();
        if (auto* repo = pending_repo(); !closing_ && !reviewing_ && !worker_.joinable() && repo)
            scan_now(true, repo);
    }
    void toggle_watch() {
        auto* repo = active_repo();
        if (!repo || repo->path == session_repo_) return;
        if (repo->watch || repo->manual_watch) {
            const bool saved = repo->manual_watch;
            repo->manual_watch = false;
            try {
                if (saved) save_watches();
            } catch (...) {
                repo->manual_watch = saved;
                throw;
            }
            cancel_watch_timer();
            repo->watch.reset();
            repo->pending = false;
            repo->notice.reset();
        } else {
            if (worker_.joinable()) return;
            if (std::ranges::count_if(repos_, [](const Repo& item) { return item.watch || item.manual_watch; }) >=
                static_cast<ptrdiff_t>(watch_limit)) {
                MessageBoxW(window_, t(L"You can watch up to eight repositories per session.",
                                      L"V jedné relaci lze sledovat nejvýše osm repozitářů."),
                            L"RepoGuard", MB_OK | MB_ICONINFORMATION);
                return;
            }
            try {
                repo->watch_token = ++next_token_;
                auto watch = std::make_shared<DirectoryWatch>(repo->path, window_, watch_notice, repo->watch_token);
                repo->manual_watch = true;
                save_watches();
                repo->watch = std::move(watch);
                repo->notice.reset();
                repo->noticed_path.clear();
                repo->observed.reset();
                observed_comparison_ = false;
                repo->pending = repo->stale = true;
            } catch (const Failed&) {
                repo->manual_watch = false;
                status_value_ = Status::failed;
                repo->notice = WatchNotice::stopped;
            }
        }
        schedule_watch_scan();
        refresh_repo(static_cast<size_t>(active_));
        update();
    }
    void changed(WPARAM token) {
        if (closing_) return;
        const auto item = std::ranges::find(repos_, token, &Repo::watch_token);
        if (item == repos_.end() || !item->watch) return;
        const auto notice = item->watch->take();
        if (!notice) return;
        const bool update_list = !item->stale || notice->type == WatchNotice::stopped;
        item->stale = true;
        if (notice->type == WatchNotice::stopped) {
            item->watch.reset();
            if (item->path == session_repo_) session_gap_ = true;
            item->notice = notice->type;
            item->pending = false;
        } else {
            if (!item->pending || item->notice != WatchNotice::overflow) {
                item->notice = notice->type;
                item->noticed_path = notice->type == WatchNotice::changed ?
                    safe_display(std::wstring_view(notice->name.data(), notice->length)) : std::wstring{};
                if (notice->type == WatchNotice::changed && notice->truncated) item->noticed_path += L"…";
            }
            item->pending = true;
        }
        if (update_list) refresh_repo(static_cast<size_t>(item - repos_.begin()));
        schedule_watch_scan();
        update();
    }
    void scan_now(bool automatic = false, Repo* requested = nullptr) {
        auto* repo = requested ? requested : active_repo();
        if (!store_ || !repo) return;
        cancel_watch_timer();
        repo->pending = false;
        if (!automatic) {
            remote_report_.reset();
            report_.reset();
            observed_comparison_ = false;
            guard_report_ = false;
            render();
        }
        const auto scope = automatic && repo->path == session_repo_ ? session_scope_ : std::nullopt;
        start([state = *store_, path = repo->path, approvals = repo->approvals, scope](std::stop_token stop, Work& work) {
            work.scanned_path = path;
            auto previous = scope ? std::optional<Snapshot>{} : state.baseline(path);
            const auto rules = Rules::load(executable_directory() / L"rules.tsv");
            work.session_scan = scope.has_value();
            work.result = scan(path, rules, approvals, std::move(previous), stop, scope ? &*scope : nullptr);
            work.status = Status::scanned;
        });
    }
    void settings(bool for_launch = false) {
        if (!store_ || reviewing_) return;
        const auto repo = active_repo() ? active_repo()->path : executable_directory();
        fs::path initial = executable_directory().root_path();
        try {
            if (const auto saved = store_->agent()) initial = saved->executable;
            else if (const auto detected = discover_codex(repo)) initial = *detected;
        } catch (const Failed&) {}
        reviewing_ = true;
        std::optional<fs::path> selected;
        try {
            selected = choose_agent_file(window_, initial,
                t(L"Settings · select the standalone Codex CLI", L"Nastavení · vyberte samostatné CLI Codex"),
                t(L"Choose a native Codex CLI executable from a trusted local installation.",
                  L"Vyberte nativní CLI Codex z důvěryhodné místní instalace."));
        } catch (...) { status_value_ = Status::agent_invalid; }
        reviewing_ = false;
        if (selected && !closing_) {
            start([state = *store_, repo, path = *selected, for_launch](std::stop_token stop, Work& work) {
                try {
                    const auto choice = trust_codex(path, repo, stop);
                    checkpoint(stop);
                    state.save_agent(choice);
                    work.launch_after_settings = for_launch;
                    work.status = Status::agent_saved;
                } catch (const Failed&) { work.status = Status::agent_invalid; }
            });
        }
        schedule_watch_scan();
        update();
    }
    void begin_guard() {
        auto* repo = active_repo();
        if (!repo || !store_ || closing_ || reviewing_ || worker_.joinable()) return;
        if (agent_ && agent_->active()) {
            status_value_ = Status::agent_busy;
            update();
            return;
        }
        if (agent_) end_session();
        remote_report_.reset();
        render();
        cancel_watch_timer();
        if (!repo->watch) {
            repo->watch_token = ++next_token_;
            try {
                repo->watch = std::make_shared<DirectoryWatch>(repo->path, window_, watch_notice, repo->watch_token);
                repo->notice.reset();
                refresh_repo(static_cast<size_t>(active_));
            } catch (const Failed&) {
                status_value_ = Status::guard_denied;
                store_->guard_audit(repo->path, GuardAudit::denied);
                update();
                return;
            }
        }
        repo->pending = false;
        const auto owner = window_;
        const auto token = ++next_token_;
        start([state = *store_, path = repo->path, approvals = repo->approvals, watch = repo->watch,
               owner, token](std::stop_token stop, Work& work) {
            work.launching = true;
            work.guard_token = token;
            const auto choice = state.agent();
            if (!choice) { work.status = Status::agent_needed; return; }
            Preflight prepared;
            try { prepared.agent = prepare_agent(*choice, path, stop); }
            catch (const Failed&) { work.status = Status::agent_invalid; return; }
            work.scope = codex_scope();
            if (within(path, work.scope->home) || within(work.scope->home, path))
                throw Failed("overlapping Codex home");
            auto watched = approvals;
            watched.insert({executable_directory() / L"rules.tsv", false});
            work.guard_watches = guard_watches(path, *work.scope, watched, owner, guard_notice, token);
            prepared.fence.add(watch);
            for (const auto& extra : work.guard_watches) prepared.fence.add(extra);
            const auto previous = state.baseline(path);
            const auto rules = Rules::load(executable_directory() / L"rules.tsv");
            prepared.report = scan(path, rules, approvals, previous, stop, &*work.scope);
            work.preflight = std::move(prepared);
            work.status = work.preflight->fence.current() ? Status::guard_ready : Status::guard_changed;
        });
    }
    std::wstring review_text(const Scan& result) const {
        std::wstring text = t(L"Allow these findings once for these exact file fingerprints?",
                              L"Povolit tyto nálezy jednou pro uvedené otisky souborů?");
        for (const auto& item : result.findings) {
            if (item.level != Level::suspicious) continue;
            const auto stamp = result.snapshot.files.find(item.path);
            if (stamp == result.snapshot.files.end()) continue;
            text += L"\r\n\r\n" + safe_display(item.path).substr(0, 360) + L"\r\n" + reason(item.reason) +
                    L"\r\nSHA-256 " + wide(stamp->second.hash);
        }
        return text;
    }
    std::string session_id(const Finding& finding, const Snapshot& snapshot) const {
        const auto file = snapshot.files.find(finding.path);
        return sha256(utf8(finding.path) + '\n' + std::to_string(static_cast<int>(finding.reason)) +
                      '\n' + finding.rule + '\n' + (file == snapshot.files.end() ? "" : file->second.hash));
    }
    void finish_guard() {
        auto& repo = *active_repo();
        auto audit = [&](GuardAudit event, const std::set<std::string>& ids = {}) {
            store_->guard_audit(repo.path, event, ids);
        };
        if (work_.status == Status::agent_needed) return;
        if (work_.status == Status::canceled) { audit(GuardAudit::canceled); return; }
        if (!work_.preflight) {
            audit(GuardAudit::denied);
            if (status_value_ == Status::failed) status_value_ = Status::guard_denied;
            return;
        }
        auto& prepared = *work_.preflight;
        const auto policy = launch_policy(prepared.report);
        guard_report_ = true;
        observed_comparison_ = false;
        report_ = prepared.report;
        render();
        if (!prepared.fence.current()) {
            status_value_ = Status::guard_changed;
            audit(GuardAudit::changed);
            return;
        }
        if (policy.decision == LaunchDecision::block) {
            status_value_ = Status::guard_denied;
            if (auto blocked = std::ranges::find_if(rows_, [](const Row& row) {
                return row.finding.level == Level::indicator || (row.finding.level == Level::unknown &&
                    row.finding.reason != Reason::no_baseline && row.finding.reason != Reason::scope_changed);
            }); blocked != rows_.end()) {
                SendMessageW(findings_, LB_SETCURSEL, static_cast<WPARAM>(blocked - rows_.begin()), 0);
                show_detail();
            }
            audit(GuardAudit::denied);
            return;
        }
        std::set<std::string> approved;
        if (policy.decision == LaunchDecision::review) {
            if (!confirm(review_text(prepared.report), MB_ICONWARNING) || closing_) {
                status_value_ = Status::canceled;
                audit(GuardAudit::canceled);
                return;
            }
            approved = policy.findings;
            audit(GuardAudit::exception_approved, approved);
        }
        if (!prepared.fence.current()) {
            status_value_ = Status::guard_changed;
            audit(GuardAudit::changed);
            return;
        }
        // Allocate the exit wait and session metadata before creating the child.
        auto process = std::make_unique<AgentProcess>(window_, agent_exit);
        auto session_snapshot = prepared.report.snapshot;
        std::set<std::string> seen;
        for (const auto& finding : prepared.report.findings)
            seen.insert(session_id(finding, session_snapshot));
        auto monitored_repo = repo.path;
        audit(GuardAudit::authorized, approved);
        try {
            process->attach(launch_guarded(prepared, approved));
        } catch (const Failed&) {
            const bool stable = prepared.fence.current();
            status_value_ = stable ? Status::agent_invalid : Status::guard_changed;
            audit(stable ? GuardAudit::failed : GuardAudit::changed);
            return;
        }
        agent_ = std::move(process);
        session_scope_ = std::move(work_.scope);
        session_watches_ = std::move(work_.guard_watches);
        session_snapshot_ = std::move(session_snapshot);
        session_seen_ = std::move(seen);
        session_repo_ = std::move(monitored_repo);
        session_token_ = work_.guard_token;
        session_gap_ = false;
        status_value_ = Status::agent_started;
        try { audit(GuardAudit::started); }
        catch (const Failed&) { status_value_ = Status::session_gap; }
    }
    void end_session() {
        if (agent_ && agent_->active()) return;
        agent_.reset();
        session_watches_.clear();
        session_scope_.reset();
        session_snapshot_.reset();
        session_seen_.clear();
        session_repo_.clear();
        session_gap_ = false;
        if (status_value_ == Status::agent_started || status_value_ == Status::agent_busy)
            status_value_ = Status::ready;
        update();
    }
    void external_notice(WPARAM token) {
        if (token != session_token_ || session_repo_.empty() || closing_) return;
        auto repo = std::ranges::find(repos_, session_repo_, &Repo::path);
        if (repo == repos_.end()) return;
        bool dirty = false;
        for (auto& watch : session_watches_) {
            const auto notice = watch->take();
            if (!notice) continue;
            dirty = true;
            session_gap_ = session_gap_ || notice->type == WatchNotice::stopped;
        }
        if (dirty) {
            repo->pending = repo->stale = true;
            refresh_repo(static_cast<size_t>(repo - repos_.begin()));
            schedule_watch_scan();
            update();
        }
    }
    bool accept_session_scan(Scan& result) {
        if (!session_snapshot_) return false;
        const bool complete = result.complete && std::ranges::none_of(result.findings, [](const auto& finding) {
            return finding.level == Level::unknown && finding.reason != Reason::no_baseline;
        });
        result.changes = compare(*session_snapshot_, result.snapshot, complete);
        std::erase_if(result.changes, [&](const auto& change) {
            Finding item{Level::change, change.reason, change.path, utf8(change.old_path), {}, false};
            return !session_seen_.insert(session_id(item, result.snapshot)).second;
        });
        std::erase_if(result.findings, [&](const auto& finding) {
            return finding.reason == Reason::no_baseline ||
                   !session_seen_.insert(session_id(finding, result.snapshot)).second;
        });
        if (complete) session_snapshot_ = result.snapshot;
        if (session_gap_) status_value_ = Status::session_gap;
        else if (!result.findings.empty() || !result.changes.empty()) status_value_ = Status::session_alert;
        else return false;
        return true;
    }

    void add_or_find(bool find) {
        if (!store_) throw Failed("state");
        const auto text = entered();
        const auto path = text.empty() ?
            browse(find ? t(L"Choose a folder to search", L"Vyberte složku pro hledání") :
                          t(L"Choose a Git repository folder", L"Vyberte složku repozitáře Gitu")) :
            local_path(fs::path(text));
        if (!path || !path->has_relative_path()) {
            if (!text.empty()) {
                status_value_ = Status::invalid_path;
                update();
            }
            return;
        }
        start([path = *path, find, state = *store_](std::stop_token stop, Work& work) {
            checkpoint(stop);
            if (open(path).type != Entry::directory) {
                work.status = Status::invalid_path;
                return;
            }
            if (find) work.discovery = discover(path, stop);
            else {
                if (!is_repo(path)) {
                    work.status = Status::missing_repo;
                    return;
                }
                work.discovery.repositories.push_back(path);
            }
            checkpoint(stop);
            if (!work.discovery.repositories.empty()) state.save_repositories(work.discovery.repositories);
            work.status = work.discovery.complete ? Status::discovered : Status::discovery_partial;
        });
    }
    void check_github() {
        if (!store_) return;
        if (const auto* repo = active_repo()) {
            start([path = repo->path, approvals = repo->approvals](std::stop_token stop, Work& work) {
                try { work.hint = github_remote(path, approvals); }
                catch (const Failed&) {}
                checkpoint(stop);
                work.github_prompt = true;
                work.status = Status::ready;
            });
        } else prompt_github({});
    }
    void prompt_github(std::optional<GitHubTarget> hint) {
        reviewing_ = true;
        const auto initial = hint ? wide(hint->repo.identity()) : github_address_;
        const auto answer = text_prompt(window_, t(L"Check GitHub", L"Zkontrolovat GitHub"),
            t(L"Enter a GitHub repository URL or owner/repository.", L"Zadejte adresu GitHubu nebo vlastník/repozitář."),
            t(L"Check", L"Zkontrolovat"), t(L"Cancel", L"Zrušit"), initial);
        reviewing_ = false;
        if (!answer) return;
        const auto repo = github_repo(utf8(answer->value));
        if (!repo) {
            MessageBoxW(window_, t(L"Enter a valid github.com repository address.", L"Zadejte platnou adresu repozitáře na github.com."),
                        L"RepoGuard", MB_OK | MB_ICONWARNING);
            return;
        }
        github_address_ = answer->value;
        const auto branch = hint && hint->repo == *repo ? hint->branch : std::string{};
        auto token = github_token_ ? std::optional<GitHubToken>(std::in_place, github_token_->value()) : std::nullopt;
        start([state = *store_, target = GitHubTarget{*repo, branch}, transport = github_transport_,
               token = std::move(token)](std::stop_token stop, Work& work) mutable {
            try {
                if (!transport) transport = rg::github_transport(token ? std::move(*token) : stored_github_token());
                const auto rules = Rules::load(executable_directory() / L"rules.tsv");
                work.remote = inspect_github(target, rules, transport, [&](const GitHubTarget& selected) {
                    return state.remote_baseline(selected);
                }, stop);
            } catch (const RemoteFailure& failure) {
                work.remote.emplace();
                work.remote->target = target;
                work.remote->scan.complete = false;
                work.remote->scan.findings.push_back({Level::unknown, Reason::remote_network, L"GitHub", {}, {}, false});
                work.remote->failure = failure;
            }
            work.transport = std::move(transport);
            work.status = Status::remote_ready;
        });
    }
    void configure_github_token() {
        reviewing_ = true;
        const auto answer = text_prompt(window_, t(L"GitHub token", L"Token GitHubu"),
            t(L"Use a fine-grained PAT for selected repositories (Contents: read). Empty uses public access.",
              L"Použijte fine-grained PAT pro vybrané repozitáře (Contents: read). Prázdné pole znamená veřejný přístup."),
            t(L"Save", L"Uložit"), t(L"Cancel", L"Zrušit"), {}, true,
            t(L"Remember in Windows Credential Manager", L"Uložit ve Správci přihlašovacích údajů Windows"),
            t(L"Remove stored token", L"Odstranit uložený token"));
        reviewing_ = false;
        if (answer) {
            try {
                if (answer->remove) {
                    forget_github_token();
                    github_token_.reset();
                } else {
                    GitHubToken token(answer->value);
                    if (answer->checked && !token.value().empty()) remember_github_token(token);
                    github_token_ = std::move(token);
                }
                github_transport_ = {};
                status_value_ = Status::token_saved;
            } catch (const Failed&) { status_value_ = Status::token_invalid; }
        }
        schedule_watch_scan();
        update();
    }
    void done() {
        worker_.join();
        if (closing_) { DestroyWindow(window_); return; }
        if (work_.transport) github_transport_ = std::move(work_.transport);
        if (work_.github_prompt && work_.status == Status::ready) {
            auto hint = std::move(work_.hint);
            work_ = {};
            prompt_github(std::move(hint));
            schedule_watch_scan();
            update();
            return;
        }
        const auto scanned = std::ranges::find(repos_, work_.scanned_path, &Repo::path);
        const bool background = scanned != repos_.end() && (&*scanned != active_repo() || remote_report_);
        status_value_ = background && remote_report_ ?
            (remote_reviewed_ ? Status::remote_saved : Status::remote_ready) : work_.status;
        if (work_.remote && status_value_ == Status::remote_ready) {
            remote_report_ = std::move(work_.remote);
            remote_reviewed_ = false;
            GetLocalTime(&remote_checked_);
            render();
        }
        if (work_.launching) {
            finish_guard();
            const bool choose = status_value_ == Status::agent_needed;
            work_ = {};
            if (choose) settings(true);
            schedule_watch_scan();
            update();
            return;
        }
        if (work_.status == Status::agent_saved && work_.launch_after_settings) {
            work_ = {};
            begin_guard();
            return;
        }
        if (work_.status == Status::discovered || work_.status == Status::discovery_partial) {
            for (const auto& path : work_.discovery.repositories) {
                if (std::ranges::find(repos_, path, &Repo::path) == repos_.end())
                    repos_.emplace_back(path);
            }
            if (active_ < 0 && !repos_.empty()) active_ = 0;
            repository_list();
        }
        if (work_.result && work_.status == Status::scanned && scanned != repos_.end()) {
            auto& repo = *scanned;
            watch_alert(repo, *work_.result);
            if (&repo != active_repo()) {
                repo.stale = repo.pending;
                repo.last.emplace();
                GetLocalTime(&*repo.last);
                repo.findings = work_.result->findings.size();
                repo.complete = work_.result->complete;
                if (!work_.result->previous && work_.result->complete && !repo.observed)
                    repo.observed = std::move(work_.result->snapshot);
                refresh_repo(static_cast<size_t>(scanned - repos_.begin()));
                work_ = {};
                status_value_ = remote_report_ ? Status::remote_ready : Status::ready;
                schedule_watch_scan();
                update();
                return;
            }
            if (work_.session_scan && !accept_session_scan(*work_.result)) {
                repo.stale = repo.pending;
                refresh_repo(static_cast<size_t>(active_));
                work_ = {};
                status_value_ = remote_report_ ? Status::remote_ready : Status::agent_started;
                schedule_watch_scan();
                update();
                return;
            }
            guard_report_ = work_.session_scan;
            report_ = std::move(work_.result);
            observed_comparison_ = false;
            if (!work_.session_scan && repo.watch && !report_->previous) {
                if (repo.observed && repo.observed->scope == report_->snapshot.scope) {
                    const bool allow_missing = report_->complete && std::ranges::none_of(report_->findings,
                        [](const auto& finding) { return finding.authorize.has_value(); });
                    report_->changes = compare(*repo.observed, report_->snapshot, allow_missing);
                    observed_comparison_ = true;
                } else if (report_->complete) {
                    repo.observed = report_->snapshot;
                }
            }
            repo.stale = repo.pending;
            repo.last.emplace();
            GetLocalTime(&*repo.last);
            repo.added = static_cast<size_t>(std::ranges::count(report_->changes, Reason::added, &Difference::reason));
            repo.changed = static_cast<size_t>(std::ranges::count(report_->changes, Reason::modified, &Difference::reason));
            repo.findings = report_->findings.size();
            repo.complete = report_->complete;
            if (remote_report_) status_value_ = remote_reviewed_ ? Status::remote_saved : Status::remote_ready;
            refresh_repo(static_cast<size_t>(active_));
            render();
        }
        work_ = {};
        schedule_watch_scan();
        update();
    }
    bool confirm(const std::wstring& text, UINT icon) {
        reviewing_ = true;
        const bool accepted = MessageBoxW(window_, text.c_str(), L"RepoGuard",
            MB_YESNO | MB_DEFBUTTON2 | icon) == IDYES;
        reviewing_ = false;
        return accepted;
    }
    void authorize() {
        const auto* row = selected_row();
        if (remote_report_ || !row || !row->finding.authorize || active_ < 0 || active_repo()->path == session_repo_) return;
        const auto path = *row->finding.authorize;
        const auto directory = row->finding.directory;
        const auto text = std::wstring(directory ?
            t(L"Allow RepoGuard to read relevant entries in this directory for this session?",
              L"Povolit RepoGuardu pro tuto relaci čtení relevantních položek v této složce?") :
            t(L"Allow RepoGuard to read this file for this session?", L"Povolit RepoGuardu pro tuto relaci čtení tohoto souboru?")) +
            L"\r\n\r\n" + safe_display(path.native());
        if (confirm(text, MB_ICONQUESTION)) {
            active_repo()->approvals.insert({path, directory});
            if (!guard_report_) scan_now();
            else { status_value_ = Status::guard_changed; update(); }
        }
        schedule_watch_scan();
    }
    void approve() {
        if (remote_report_) {
            auto& report = *remote_report_;
            if (!store_ || !report.scan.complete || report.commit.empty() || remote_reviewed_ ||
                report.previous_commit == report.commit) return;
            if (confirm(std::wstring(t(L"Save this reviewed commit as the GitHub comparison baseline?",
                                       L"Uložit tento přezkoumaný commit jako výchozí stav GitHubu?")) +
                        L"\r\n\r\n" + remote_summary(true), MB_ICONWARNING)) {
                store_->approve_remote(report);
                remote_reviewed_ = true;
                status_value_ = Status::remote_saved;
            }
            schedule_watch_scan();
            update();
            return;
        }
        auto* repo = active_repo();
        if (!report_ || !report_->complete || !store_ || !repo || repo->stale || guard_report_) return;
        const auto text = std::to_wstring(report_->snapshot.files.size()) +
            std::wstring(t(L" files were fingerprinted. Approve this reviewed snapshot as the baseline? Findings and unverified items may remain.",
                L" souborů bylo opatřeno otiskem. Schválit tuto přezkoumanou kontrolu jako výchozí stav? Nálezy a neověřené položky mohou zůstat."));
        if (confirm(text, MB_ICONWARNING) && !repo->stale) {
            store_->approve(repo->path, *report_);
            repo->observed.reset();
            status_value_ = Status::approved;
            report_.reset();
            render();
        }
        schedule_watch_scan();
    }
    void command(Id id, WORD notification) {
        if (reviewing_ || closing_) return;
        if (id == theme_id) { dark_ = !dark_; palette(); captions(); return; }
        if (id == language_id) { cs_ = !cs_; captions(); repository_list(); render(); return; }
        if (id == findings_id && notification == LBN_SELCHANGE) { show_detail(); return; }
        if (id == stop_id && worker_.joinable()) {
            if (auto* repo = active_repo()) repo->pending = false;
            worker_.request_stop();
            update();
            return;
        }
        if (id == watch_id) { toggle_watch(); return; }
        if (worker_.joinable()) return;
        switch (id) {
        case launch_id: begin_guard(); break;
        case settings_id: settings(); break;
        case github_id: check_github(); break;
        case github_token_id: configure_github_token(); break;
        case startup_id:
            set_login_startup(!startup_registered_);
            startup_registered_ = login_startup();
            status_value_ = Status::startup_saved;
            captions();
            break;
        case add_id: add_or_find(false); break;
        case find_id: add_or_find(true); break;
        case browse_id: browse(t(L"Choose a local folder", L"Vyberte místní složku")); break;
        case run_id: scan_now(); break;
        case access_id: authorize(); break;
        case approve_id: approve(); break;
        case repo_id:
            if (notification == LBN_SELCHANGE) {
                cancel_watch_timer();
                active_ = static_cast<int>(SendMessageW(list_, LB_GETCURSEL, 0, 0));
                remote_report_.reset();
                report_.reset();
                observed_comparison_ = false;
                guard_report_ = false;
                status_value_ = Status::ready;
                if (auto* repo = active_repo(); repo && repo->watch) repo->pending = true;
                render();
                schedule_watch_scan();
            }
            break;
        default: break;
        }
    }
    bool hide_to_tray() {
        if (!tray_.show()) return false;
        tray_mode_ = true;
        ShowWindow(window_, SW_HIDE);
        return true;
    }
    void show_from_tray() {
        tray_mode_ = false;
        tray_.hide();
        ShowWindow(window_, SW_RESTORE);
        SetForegroundWindow(window_);
    }
    void on_tray(UINT event) {
        if (event == NIN_SELECT || event == NIN_KEYSELECT || event == NIN_BALLOONUSERCLICK) show_from_tray();
        else if (event == WM_CONTEXTMENU) {
            const auto action = tray_.menu(t(L"Open RepoGuard", L"Otevřít RepoGuard"), t(L"Quit", L"Ukončit"));
            if (action == static_cast<UINT>(TrayAction::open)) show_from_tray();
            else if (action == static_cast<UINT>(TrayAction::quit)) PostMessageW(window_, WM_CLOSE, 0, 0);
        }
    }
public:
    void start_window(int show, bool hidden) {
        if (!hidden || !hide_to_tray()) ShowWindow(window_, show);
        restore_watches();
    }
    ~Window() {
        if (font_) DeleteObject(font_);
        if (title_font_) DeleteObject(title_font_);
        if (panel_) DeleteObject(panel_);
        if (background_) DeleteObject(background_);
    }
    static LRESULT CALLBACK procedure(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_NCCREATE) {
            auto* self = static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            self->window_ = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, w, l);
        try {
            if (self->taskbar_restart_ && msg == self->taskbar_restart_) {
                if (self->tray_mode_) self->tray_.explorer_restarted();
                return 0;
            }
            switch (msg) {
            case WM_CREATE: self->create(); return 0;
            case WM_SIZE:
                if (w == SIZE_MINIMIZED) self->hide_to_tray();
                else self->layout(LOWORD(l), HIWORD(l));
                return 0;
            case tray_notice: self->on_tray(LOWORD(l)); return 0;
            case show_existing: self->show_from_tray(); return 0;
            case WM_GETMINMAXINFO: {
                auto* size = reinterpret_cast<MINMAXINFO*>(l);
                size->ptMinTrackSize = {self->px(760), self->px(510)};
                return 0;
            }
            case WM_COMMAND: self->command(static_cast<Id>(LOWORD(w)), HIWORD(w)); return 0;
            case worker_done: self->done(); return 0;
            case watch_notice: self->changed(w); return 0;
            case guard_notice: self->external_notice(w); return 0;
            case agent_exit: self->end_session(); return 0;
            case WM_TIMER: self->watch_timer(w); return 0;
            case WM_ERASEBKGND: {
                RECT rect{};
                GetClientRect(hwnd, &rect);
                FillRect(reinterpret_cast<HDC>(w), &rect, self->background_);
                return 1;
            }
            case WM_CTLCOLORSTATIC:
            case WM_CTLCOLOREDIT:
            case WM_CTLCOLORLISTBOX: {
                const auto dc = reinterpret_cast<HDC>(w);
                const bool panel = msg != WM_CTLCOLORSTATIC || reinterpret_cast<HWND>(l) == self->detail_;
                SetTextColor(dc, self->dark_ ? RGB(235, 239, 247) : RGB(22, 30, 43));
                SetBkColor(dc, panel ? (self->dark_ ? RGB(38, 44, 54) : RGB(255, 255, 255)) :
                    (self->dark_ ? RGB(24, 28, 35) : RGB(242, 245, 249)));
                return reinterpret_cast<LRESULT>(panel ? self->panel_ : self->background_);
            }
            case WM_CLOSE:
                self->closing_ = true;
                self->tray_.hide();
                self->cancel_watch_timer();
                self->agent_.reset();
                self->session_watches_.clear();
                for (auto& repo : self->repos_) repo.watch.reset();
                if (self->worker_.joinable()) {
                    self->worker_.request_stop();
                    self->update();
                } else DestroyWindow(hwnd);
                return 0;
            case WM_DESTROY: PostQuitMessage(0); return 0;
            default: break;
            }
        } catch (...) {
            if (msg == WM_CREATE) return -1;
            self->status_value_ = Status::failed;
            self->update();
            return 0;
        }
        return DefWindowProcW(hwnd, msg, w, l);
    }
};
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR arguments, int show) {
    const std::wstring_view command(arguments);
    const bool hidden = command == L"--tray";
    const bool purge = command == L"--remove-data";
    HANDLE single = CreateMutexW(nullptr, FALSE, L"Local\\RepoGuard.Application");
    const auto exists = GetLastError() == ERROR_ALREADY_EXISTS;
    if (!single) return 1;
    const auto close = [](void* handle) { CloseHandle(handle); };
    const std::unique_ptr<void, decltype(close)> instance_lock(single, close);
    if (exists) {
        if (!hidden && !purge)
            if (const auto existing = FindWindowW(L"RepoGuardMain", nullptr))
                PostMessageW(existing, show_existing, 0, 0);
        return purge ? 1 : 0;
    }
    if (purge) {
        try { remove_user_data(); return 0; }
        catch (...) { return 1; }
    }
    SetProcessDPIAware();
    INITCOMMONCONTROLSEX init{sizeof init, ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&init);
    Window window;
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpszClassName = L"RepoGuardMain";
    cls.lpfnWndProc = Window::procedure;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    if (!RegisterClassW(&cls)) return 1;
    const auto hwnd = CreateWindowExW(WS_EX_CONTROLPARENT, cls.lpszClassName, L"RepoGuard",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1100, 740, nullptr, nullptr, instance, &window);
    if (!hwnd) return 1;
    window.start_window(show, hidden);
    MSG message{};
    BOOL result;
    while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0) {
        if (!IsDialogMessageW(hwnd, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    return result < 0 ? 1 : static_cast<int>(message.wParam);
}
