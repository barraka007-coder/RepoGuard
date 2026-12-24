# Testing

Configure with CMake and run CTest against the Release configuration.

    cmake -S . -B build -A x64
    cmake --build build --config Release
    ctest --test-dir build -C Release --output-on-failure

From 1.0.6, the core and capacity suites generate unique temporary directories under the system temporary directory. Fixtures hold synthetic content. No Git hooks, workflow steps or script fixtures are executed.

| Area | Verified cases |
|---|---|
| Filesystem | Unicode path over 260 characters, NTFS junction and hard-link rejection, rejection of UNC paths, alternate streams and drive-root escape attempts |
| Git | Repository discovery, worktree pointers, common Git metadata, `core.hooksPath`, external hook directory approvals and a referenced extensionless task script |
| Analysis | SHA-256 known vector, synthetic exact Git blob match, unpinned Action, automatic execution markers, malformed JSON and cancellation |
| State | Explicit first baseline, private preview format, stale concurrent review rejection and all four change types |
| GUI smoke check | Native window startup, Czech/English and light/dark toggles, idle resource sample, clean close |

## M2 verification

Both CTest suites passed on Windows 11 25H2 with MSVC Release x64. The watch suite checks native notifications for creation, modification, removal and rename, Unicode and nested paths, concurrent subscriptions, quiet periods, junction boundaries, notification overflow, rearming, cancellation and restart. The junction fixtures require a regular user process outside the Codex sandbox.

A Win32 GUI automation check used a test-build catalog under the build directory. It verified the inactive-repository change marker, the subsequent scan on selection, immediate notifications, refreshed findings, stopping a subscription and closing with another subscription active. See [measurements](BENCHMARKS.md) for runtime conditions.

One earlier test executable was blocked by Kaspersky. The final CTest run passed with Kaspersky enabled. The basis of the earlier detection was not determined.

## M3 Guarded Launch

The guard CTest target uses an inert native executable copied into a temporary test installation outside the repository. It receives the validated `--cd` argument, records its launch by writing a fixed marker in the synthetic workspace and exits. Inspection treats fixture scripts as data.

Tests cover clean automatic authorization, critical rejection, exact single-launch exceptions and hash invalidation, a startup cancellation, changed input during inspection and immediately before start, repository-provided fake executables, altered executable identity, damaged baseline, malformed global configuration, external script authorization and lifecycle tracking. M1 and M2 use the existing core and watch suites. Native UI checks used an isolated catalog and synthetic Codex paths. The check verified clean automatic launch, handling a second launch request while the first process was running, and displaying a new suspicious finding during monitoring. All three CTest suites passed with Kaspersky active. No antivirus detection blocked the final build or measured test runs. Real Codex CLI startup was outside these tests. See [measurements](BENCHMARKS.md#m3-guarded-launch-compared-with-m2).

## Folder picker verification

The 0.2.1 GUI check used a test-build catalog under the build directory. It opened the native folder picker from **Browse…**, **Add repository** and **Find in folder**, canceled without adding entries, added a repository with a Unicode name and found a nested Git repository through the picker. Both CTest suites also passed.

## Encoding and directory alias compatibility in 1.0.7

All six Release CTest scenarios passed in the final run (101.67 s total): core, compatibility, capacity, watch, GitHub and Guarded Launch.

The compatibility scenario covers declared Big5, Latin-1, Windows-1250/1252 and ASCII; second-line cookies; absent or unsupported declarations; invalid byte sequences; and conflicting UTF-8 BOMs. Local and virtual content retain identical original-byte hashes. The mock GitHub suite also verifies that a JSON blob and Python blob sharing the same raw hash do not share the wrong decoding result.

Absolute and relative sibling directory links are fingerprinted without traversal, and detection still finds suspicious instructions in the ordinary target. Tests verify direct link traversal remains blocked, metadata survives batch staging, and retargeting changes the baseline digest. External, dangling, self/cyclic, dot-component, ignored-target, nested-Git and sensitive-tree aliases remain incomplete. The existing junction/hard-link regression remains in the core suite. Guarded Launch tests reject a preflight after an alias is retargeted and verify that no child was started by that rejected launch.

An isolated native GUI test completed both synthetic cases, opened batch details in English and Czech, switched to dark mode and explicitly approved both fixture baselines. Both check marks appeared and the temporary review file was removed. It used a separate catalog and mutex.

Read-only diagnosis of the two user-reported working trees also completed: repository A contained 91 snapshot entries including 37 link fingerprints (0.086 s), and repository B contained 20,280 inspected files (4.324 s). Only the no-approved-baseline information remained. These are actual local read-only scans, not synthetic tests; they did not save or approve user baselines or execute repository code. Timings are single warm-cache observations.

For a manual check, install 1.0.7, select each previously failing repository and click **Check**. Pytest aliases should be informational with an explanation, and the declared Big5 fixture should no longer be an encoding gap. Review the completed results before explicitly approving the baseline.

## Large capacity in 1.0.6

All five Release CTest scenarios passed: core, capacity, watch, GitHub and Guarded Launch (100.14 s total in the final run). The capacity scenario uses real temporary filesystem fixtures to discover 2,200 repositories, persist and reload their watch choices, scan 25,003 files with 25,002 findings, stage and reopen the detailed review, explicitly approve the baseline, reload it and rescan without changes. A custom virtual environment contains a 310,000-byte inert Python fixture. A 25,000-field configuration also parses without an incomplete-analysis finding.

Separate synthetic snapshot metadata exercises a 23,238,969-byte baseline with 30,000 long keys, including reload and stale-checked replacement. These keys are metadata, not 30,000 long filesystem paths. Both local and virtual content paths analyze exactly 16 MiB of text; a file one byte larger remains incomplete and cannot be approved. A cancellation request made during a large scan was observed after 22.4 ms in one run. The existing suites retain malformed state, reparse/hardlink boundaries, preflight invalidation, denied launches, rate limits, offline behavior and token validation checks.

Mock GitHub coverage additionally parses 50,402 tree entries and analyzes 402 relevant files, crossing the previous response, entry, node, candidate and text limits. No network request or real token is used in this capacity scenario.

An isolated copy of the native GUI, with its own mutex and temporary catalog, discovered and armed 300 subscriptions, drained writes across all 300 roots, restored them after restart, and picked up one added repository without duplicating watches. Another GUI run prepared three repositories with 26,083 findings; one contained 13,000 workflow files. Opening that repository's detailed review verified the exact row count before confirming all three baselines. Temporary review cleanup, check marks alongside a later change and check marks after restart all passed. The driver sampled the large list less frequently to avoid starving low-priority window timer messages with synchronous inspection messages.

User repositories, installed settings and baseline approvals were untouched. A transient MSBuild tracking-file sharing error was resolved by retrying the build. No antivirus detection dialog was observed during this run; its cause was not attributed to an antivirus, and no security settings were changed. Capacity testing does not establish performance at one million files or 10,000 simultaneous subscriptions. [Measurements](BENCHMARKS.md#106-large-capacity) · [Ceilings](CAPACITY.md)

Manual check: upgrade with the local 1.0.6 installer, verify the heading version, select the repositories that previously hit the limit and run **Check**. Inspect the results, then explicitly prepare and confirm their baselines. Restart and check the approval marks. Resize the window and switch both themes/languages to check the inherited toolbar repaint fix.

## Window resizing in 1.0.5

An isolated Win32 check exercised 24 size changes across Czech and English and both themes. All eight toolbar buttons were scheduled for repaint after each resize, including disabled buttons, and their rectangles stayed separate. A second check compared the toolbar immediately after resizing with an explicit full repaint. The two uncovered on-screen samples matched. Overlapped samples were excluded. All four regression scenarios passed with fixtures in the system temporary directory.

## Large baseline reviews in 1.0.4

The isolated Win32 test prepared a batch with 10,803 findings, loaded one repository's details, confirmed all three baselines in one action and verified deletion of the temporary review file. It checked the saved-baseline check mark immediately after approval, alongside a new change and after restart. The 1.0.3 stale-review and partial-save scenarios were repeated. The core suite checks that staging preserves fingerprints and findings and does not write a baseline before approval. All four regression cases passed with fixtures in the system temporary directory. The watch and guard cases also reproduced fixture I/O failures on the E: build volume with the previous release, so the final suite used the temporary directory. [Measured results](BENCHMARKS.md#104-large-baseline-review)

## Version display and batch baseline review in 1.0.3

The isolated Win32 check verifies that the version uses the smaller UI font beside the title and fits at the minimum window width. It also checks that batch inspection writes no baseline before confirmation, detects a repository change during review, and saves one baseline per repository after confirmation. A competing edit to the last baseline verifies that the existing stale-baseline check preserves that file and the interface reports the number of baselines already saved. The existing two-list regression and all four CTest suites passed.

## Parent-folder monitoring in 1.0.2

The core suite persists, reopens and edits a set of 32 watch choices. The isolated Win32 check starts monitoring 40 repositories with one parent-folder action, processes a burst of writes, shows the change in a nested repository and restores all watches after restart. Running the parent-folder action again after adding a repository detects it without duplicating existing subscriptions. The 1.0.1 two-list regression passed on the same build. [Measured results](BENCHMARKS.md#102-parent-folder-monitoring)

## Repository management in 1.0.1

The core suite verifies discovery from a parent folder, explicit nested discovery, loading the 1.0.0 catalog and watches, batch updates, and retaining baselines and Git folders after removal. A Win32 smoke check with an isolated catalog verifies the two list boxes, extended selection, moving multiple entries in both directions, removing watched and found entries, restart persistence, rediscovery and selecting one repository for a scan. The first catalog edit upgrades the catalog format. Use 1.0.1 to read that updated catalog.

## M4 release checks

The Release x64 run passed all four CTest suites (core, watch, guard and github). The GitHub suite uses synthetic API fixtures for branch and SHA selection, branch rules pagination, commit isolation, baseline separation and approval, anonymous and private response shapes, invalid credentials and insufficient permissions, inconsistent blobs, oversized or malformed responses, truncated tree fallback, redirect refusal, rate limits, offline behavior and cancellation. It also checks local tracking branch discovery and detached HEAD fallback, watch persistence, and checked-handle removal of a single synthetic state file.

The Win32 smoke check used an isolated catalog and no stored token. It verified hidden startup, restoring active watches, duplicate-instance handoff, minimizing to the tray, watch processing under a burst, Czech and English labels, theme switching and both GitHub dialogs. A separate anonymous HTTPS check of the public github/gitignore repository reached the commit-scoped results and reported unverified coverage where appropriate. No account or real token was used.

The production installer candidate ran a per-user English installation, Czech reinstall and silent uninstall in an isolated path. Verification checked the installed executable hash, application removal, preservation of a synthetic user file, unchanged existing RepoGuard data and no change to the Windows Run value. The final 1.0.0 installer passed the same EN installation, CS reinstall and uninstall path. Package checks covered AMD64 machine type and version, archive contents, checksums and Authenticode status. A final Win32 smoke run also verified removal and reactivation of a saved subscription through the watch button.

Real private GitHub access, Credential Manager persistence, interactive data purge against actual RepoGuard state, real Windows sign-in autostart and a reboot were outside the authorized test setup. The switch-driven tray launch and fixtures exercise the startup and restart path without making system autostart changes. Complete those integration checks on a test account or VM before declaring their environment verified. No antivirus alert blocked the final regression or packaging runs. [Measured results](BENCHMARKS.md#m4-windows-tray-and-github-inspector)

### Manual acceptance check

1. Verify the SHA-256 manifest, then install for the current user or extract the portable package. Leave startup unchecked for the initial test.
2. Add and watch a disposable local repository. Save a harmless change to AGENTS.md and check that the findings update. Minimize to the tray, reopen it from the icon or launch the EXE again, and confirm the same instance and restored watch.
3. Click Check GitHub and enter github/gitignore or use the suggested remote. Confirm the branch, date and full commit in the details. Review any unknown policy data. If the content scan completes, explicitly approve that GitHub state and repeat against the same commit.
4. In a separate authorized test account, exercise the limited private-read PAT and its removal. If you choose to verify sign-in startup, enable it explicitly and sign out and back in. Check that the icon returns and the watch resumes.
5. Quit from the tray, reinstall and then uninstall. Leave the user-data option off unless the test account's state is disposable.

Coverage remains bounded. The test run excluded live malware, high-DPI and visual accessibility review, and cross-version Windows testing. Shell and YAML checks recognize selected static constructs. Network shares are outside the supported scope.
