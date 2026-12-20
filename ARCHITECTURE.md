# Architecture

The C++20 core exposes synchronous discovery, inspection, and persistence operations. The Win32 front end runs discovery and inspection on one cancellable worker and publishes completed results through a window message. The message loop blocks when idle.

- **Filesystem boundary.** Use handle-relative NT opens, one path component at a time, starting from a local drive root. Refuse reparse points, alternate streams, device paths and multiply linked files. Hold directory handles during traversal. Enumerate directories by handle.
- **Repository model.** Recognize .git directories and worktree pointer files. The Win32 folder picker accepts existing local filesystem folders and feeds their paths into the same validated scanner as manual entry. Inspect worktree-specific and common Git configuration. Treat Git pointers, include paths, hook directories and referenced scripts outside the selected root as separate approvals.
- **Scanner.** Traverse relevant paths, deduplicate targets, stream SHA-256 through CNG and retain only bounded text for in-memory checks. Resolve literal script references against a repository or script directory. Report references that require expansion.
- **Rules.** Ship versioned rules next to the executable. Report exact campaign hashes separately from contextual heuristics. Record bounded-analysis and access gaps in the scan.
- **Baseline.** Compare relative names and SHA-256 digests. Pair unique identical digests for rename detection. Save only after review and explicit confirmation of a completed scan. Use a same-directory atomic replacement in LocalAppData.
- **Preview.** Compare bounded text shapes and digest metadata. Persist fixed-vocabulary line classifications so a later run can show changes without storing source lines.
- **Watch.** Each explicitly selected repository has one asynchronous directory read with a 16 KiB buffer. Win32 I/O completion callbacks rearm the request and coalesce window notifications. The UI shows a filesystem notification immediately and batches events in a 150 ms window. The selected repository has priority and the worker drains other pending watched repositories serially. Overflow triggers the same full scan path.
- **Watch state.** The app holds up to eight subscriptions per session. Scope is the local repository subtree. Approved worktree metadata or scripts outside it remain part of a scan's authorized scope. Without an approved baseline, a complete initial scan can serve as an in-memory reference for subsequent comparisons in that session. Minimizing hides the window. Quitting cancels outstanding directory I/O.

## Guarded Launch

- The Codex adapter locates the effective local user and managed configuration and checks installed CLI candidates in fixed directories. Settings records an explicitly selected absolute executable path and SHA-256. The executable and working directory handles remain pinned through preflight and process creation.
- The scanner reuses repository rules, baseline parsing and file fingerprints. It extends inspection with local Codex configuration, hooks, plugin trees, MCP and recognized script references. It captures the ordinary repository comparison before adding user and managed inputs. Guard reports stay outside the baseline approval flow.
- The window uses the existing cancellable worker. M2 subscriptions, plus filtered subscriptions for approved external and known global inputs, capture revisions before scanning. The revisions are compared after review and just before CreateProcessW. A pending completion gets one bounded event wait. On failure, the result must be discarded and a fresh preflight is required.
- The launch policy treats a critical indicator, incomplete or unresolved inspection as a denial. The user can authorize the listed suspicious findings for one launch. Each authorization identity binds file path, reason, rule and SHA-256. Local history stores timestamps, outcome categories, a repository digest and finding digests.
- The native launcher uses a verified absolute application path, an installation working directory for the process loader, and the documented Codex `--cd` argument for the target repository. It starts an interactive console with handle inheritance disabled. Session monitoring uses the same M2 watcher and an event-driven process exit wait.

See [the threat model](docs/THREAT_MODEL.md) and [Codex CLI options](https://learn.chatgpt.com/docs/cli/reference).

## GitHub Inspector

The explicit GitHub action resolves a local tracking remote from bounded .git metadata, asks the user to confirm the repository, then runs on the existing worker. WinHTTP issues GET requests over HTTPS to api.github.com. The worker resolves the branch head and addresses its commit, tree and candidate blobs by immutable IDs. Blobs are size- and hash-checked and inspected in a virtual repository with no disk materialization. Link headers indicate continuation of effective branch rules and the worker constructs its own page routes. A truncated recursive tree falls back to bounded GET requests for individual tree objects.

Memory and traffic are bounded by response, object, tree, request and total blob sizes. The JSON parser limits depth and node count. A small ETag cache and rate-limit cooldown live in memory. An ETag hit uses the previous response that belongs to the same transport and token. Cancellation is checked between requests and within parsing and processing. A synchronous WinHTTP operation may finish or time out before the request can observe cancellation.

The existing findings list displays remote identity, branch, exact SHA, date, findings and coverage. Remote baselines use their own files in LocalAppData with explicit, stale-checked approval. Content completeness governs that approval. Optional missing branch policy and ruleset details are displayed as unverified. Local monitoring and preflight are independent of GitHub. [Branch rules API](https://docs.github.com/en/rest/repos/rules#get-rules-for-a-branch)

## Tray and per-user installation

The same Win32 window owns the notification icon. A per-session mutex selects one instance and a message opens it when another invocation requests the window. The app persists explicitly enabled watches and restores available repositories on startup. Significant tray notifications are deduplicated and rate-limited. The user can opt in to an HKCU Run entry for startup in tray mode. The installation and state directories are independent so an upgrade leaves catalogs, baselines and credentials in place.
