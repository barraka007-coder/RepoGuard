# RepoGuard

RepoGuard checks the integrity and security of Git development environments on Windows 11 x64. Its local scans, monitoring and Guarded Launch work offline. The optional GitHub Inspector reads the repository and branch you select. [Česky](README.cs.md)

AI Hulud showed how source repositories, build automation and AI agent tooling can become part of a supply-chain attack. RepoGuard makes those surfaces easier to review before working or starting an agent. Its indicators, heuristics and baselines help surface risk. Detection coverage is limited. [AIR Research Lab analysis](https://www.air.security/blog-posts/ai-hulud) · [GitGuardian follow-up](https://blog.gitguardian.com/ai-hulud-reused-github-accounts/)

## Install and start

Run the x64 installer as your regular user, or extract the portable package and run **RepoGuard.exe** alongside **rules.tsv**. Compare the package SHA-256 with **SHA256SUMS.txt**. The first packages are unsigned. The portable application shares the current user's local RepoGuard settings and baselines with the installed application. [Published downloads](https://github.com/barraka007-coder/RepoGuard/releases/latest)

## Build from source

Build in a Visual Studio Developer PowerShell with C++ Build Tools, Windows SDK and CMake installed.

    cmake -S . -B build -A x64
    cmake --build build --config Release
    ctest --test-dir build -C Release --output-on-failure

Start build/Release/RepoGuard.exe with the accompanying rules.tsv in the same folder. Use **Browse…** or enter a local repository or its parent folder. **Add repositories** adds the Git repository at the chosen path or finds repositories under the chosen parent. **Find in folder** also searches inside repositories for nested Git repositories. Either button opens the picker when the path field is empty. Select a single repository to scan it. Review findings, authorize external paths individually if appropriate and explicitly approve a baseline. A baseline records observed files. An empty findings list leaves risk unverified.

Select one or more entries in **Found repositories** with Ctrl or Shift and click **Watch** to move them to **Watched repositories**. **Stop watching** returns the selected repositories to the found list. **Remove** forgets the selected entries from either list and preserves the repository folders and their baselines. The active repository shows filesystem notifications immediately and refreshes the scan after a short coalescing interval. Use **Watch folder** to discover and watch all current Git repositories inside a parent folder in one action. Run the action again after adding new repositories to that folder. RepoGuard restores accessible watches when restarted. Without an approved baseline, the watcher can compare against an initial session scan.

To approve baselines together, select several entries in **Watched repositories** or press Ctrl+A with that list focused. Click **Approve baselines** to inspect the group. The list shows a summary for each repository. Double-click a summary or press Enter to open its findings. Click **Confirm baselines** to approve the group. A changed or incomplete inspection requires a fresh review. A check mark beside a repository means it has a saved baseline.

Watching covers the local repository subtree. After moving a repository, add its new path and enable watching there. External locations, including authorized linked-worktree metadata, are checked during scans triggered by the repository or by the user.

Capacity in 1.0.6: **10,000 repositories**, **1,000,000 inspected files per repository**, **1,000,000 findings** and text analysis through **16 MiB per file**. Baseline persistence and batch review use the same capacities. These are ceilings, not measured performance guarantees. [Capacity and resource bounds](docs/CAPACITY.md)

Version 1.0.7 also handles supported Python encoding declarations, including Big5, and fingerprints local pytest-style sibling aliases without following them. Unsupported encodings and unsafe links still leave coverage incomplete. [Compatibility and safety boundaries](docs/COMPATIBILITY.md)

## Guarded Launch for Codex CLI

Select the repository and click **Launch agent**. On the first use, choose a trusted standalone Windows Codex CLI in **Settings → Agent…**. The app searches fixed local installation paths and confirms the selected executable's SHA-256. When the CLI changes, select its updated executable again.

If only the WindowsApps desktop package is installed, download the complete `codex-package-x86_64-pc-windows-msvc.tar.gz` asset. Extract it into a local directory outside Git repositories and select `bin/codex.exe` from that directory in Settings. Preserve the package layout so Codex can find its bundled sandbox helpers. [Official Codex releases](https://github.com/openai/codex/releases/latest)

A complete check with no unresolved issues starts an interactive Codex session automatically. Review the existing findings list when launch is blocked. Approvals for external files grant inspection access. Launch exceptions apply to the displayed suspicious file fingerprints for a single launch. A normal scan is the entry point for baseline approval.

Session monitoring detects changes as files are written. It is a local observation tool. RepoGuard starts a new CLI process and leaves independently opened Codex windows alone. See the [security boundary](docs/THREAT_MODEL.md#guarded-launch).

## Inspect GitHub

Click **Check GitHub** and confirm the suggested repository or enter a GitHub URL or `owner/repository`. RepoGuard reads the selected local project's tracking branch from local Git metadata when available. It reports when it uses the repository's default branch. The results list and details show the scope, date and exact commit SHA. Review the results and use **Approve GitHub state** to establish a separate comparison baseline.

Public repositories work anonymously. For a private repository, create a short-lived fine-grained PAT restricted to the repositories you intend to inspect, with **Contents: read** and the default **Metadata: read** permission. Enter it under **Settings → GitHub token**. Optional persistence uses Windows Credential Manager. The same dialog removes the saved entry. Detailed branch protection is available only when existing permissions allow it. Unavailable data appears as unverified. [GitHub token permissions](https://docs.github.com/en/authentication/keeping-your-account-and-data-secure/managing-your-personal-access-tokens)

## Keep RepoGuard in the notification area

Minimize to continue watching locally. Use **Open RepoGuard** or **Quit** from the tray icon. **Settings → Start at Windows sign-in** enables tray startup for your account. The option starts off. Sign-in restores available saved watches. Remote checks and agent launch still require their own explicit actions.

See [architecture](ARCHITECTURE.md), [threat model](docs/THREAT_MODEL.md) and [rules](docs/DETECTION_RULES.md).

[MIT license](LICENSE) · [Contributing](CONTRIBUTING.md) · [Security reporting](SECURITY.md)
