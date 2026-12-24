# Threat model

Repositories can contain malicious file content, names, configuration, links, or concurrent mutations. Treat data read from a repository as inert. Assets include repository integrity, user credentials, and the correctness of the review and baseline.

| Threat | Control |
|---|---|
| Git hooks, filters, diff helpers or agent instructions run during inspection | RepoGuard reads repository content as data. The only configured child in M3 is the fingerprinted Codex CLI |
| Reparse point, device namespace, UNC or alternate data stream redirects a read | Validate path components, open relative to a pinned directory handle, refuse reparse points and remote drives |
| Hard link aliases a file outside the selected scope | Reject multiply linked files |
| Indirect external access via Git metadata, config includes or scripts | Require explicit approval for each external file or directory; approvals last for the current process |
| Oversized content or expensive traversal | Stream hashing, bound parser input and traversal, use one cancellable worker |
| Secrets escape through UI or state | Use fixed diagnostic text and a masked structural preview. State stores paths, hashes and fixed labels, so use care with secrets embedded in filenames |
| A poisoned baseline is mistaken for proof of safety | Inspect first, display findings and gaps and require explicit confirmation |
| File changes during inspection | Read through the inspected handle with restrictive sharing. Baselines describe bytes observed over the scan interval |
| Forged notification name or burst of filesystem events | Watch handles use the same local, handle-relative boundary. Names are bounded and displayed as inert text. Scans open only independently validated paths. A single worker handles scans, with coalesced notices and a full scan after notification overflow |

## Guarded Launch

| Threat | Control |
|---|---|
| A project supplies a fake agent executable or a PATH entry | Fixed-location discovery and an explicit path selection. Reject executables under Git working trees, WindowsApps, remote drives, reparse points and hard links. Rehash and pin the image at each launch |
| Contents change during the check or review | Capture directory notification revisions before scanning, then compare them after review and immediately before spawning. Notification errors and incompatible configurations fail closed |
| A decision applies to a changed finding | Bind an in-memory exception to the finding rule, reason, path and SHA-256. Record a digest of that identity in local history |
| Loader resolves an adjacent repository file | Start the process with the CLI installation as its initial directory and pass the target repository through the Codex CLI's `--cd` flag. Inherit no handles and use no command shell |
| A monitored file changes during use | Compare streamed snapshots, surface new findings and suppress duplicate notices. The agent's own runtime policies govern access and execution |

The filesystem watch reports observations asynchronously. A write can race with the final revision check or with the agent's first file access. User-mode tracking does not bind the agent to an immutable snapshot. The user can launch other Codex sessions separately. RepoGuard tracks its own child and cannot attest to an existing desktop or external CLI session. Runtime downloads by the agent, cloud or MDM policy material, remote MCP implementation, complex local expression evaluation, and later executable/DLL dependencies are outside the local static preflight. Unsupported local references that are detected are treated as unresolved. Directly controlled by the local user account, scan rules, agent settings and audit storage are inside the trust boundary.

LocalAppData, the executable directory and the Windows user account form the trusted installation boundary. A process running as the same user can alter that user's files and cannot be contained by RepoGuard. A scan is not an atomic repository snapshot. Dynamic shell commands, includes, environment-derived paths and parser limits can leave unresolved coverage. Any intentional external scope increases what the scanner may read.

## GitHub, credentials and distribution

| Threat | Control |
|---|---|
| A remote address or redirect forwards a token | Validate the repository identity, connect to the fixed API host using Windows certificate verification, and disable automatic redirects, proxy and cookies |
| Remote content references a local path | Resolve references in a virtual Git tree. Indirect dynamic, outside-tree and unavailable references remain unverified |
| Response is incomplete, inconsistent or too large | Require the intended identity, commit and tree IDs. Verify blob size and Git SHA-1, retain SHA-256 for baseline comparison, and report unknown coverage when bounds, access or parsing fail |
| A branch changes after selection | Address all content by the resolved SHA. Branch controls describe the branch at the time GitHub returned them |
| Settings leak credentials | Ask for a restricted read-only fine-grained PAT. Mask input and keep it in memory or Windows Credential Manager. Diagnostics omit authentication and server response bodies |
| Setup or user-data cleanup targets a repository | Install only fixed files, leave existing state on updates and require an explicit uninstall option for state cleanup. Recognized state files are deleted via checked handles and cleanup never traverses Git folders |

Directory symlinks are never traversed. Version 1.0.7 may read and fingerprint a bounded link object outside sensitive trees only when it names an ordinary sibling that was actually inspected through checked traversal. Dot components, external targets, excluded targets, cycles, nested repositories and junctions are refused. Retargeting changes the saved link digest and invalidates a guarded preflight when observed by the existing watch fence. Python encoding declarations select a small explicit codec set for strict in-memory conversion; raw hashes remain authoritative. Unsupported text stays incomplete. [Compatibility boundary](COMPATIBILITY.md)

The higher 1.0.6 capacities are finite ceilings, not resource reservations. Actual snapshots and finding lists still scale with input paths; large scans can consume substantial memory and time. Text above 16 MiB remains unverified despite a complete streamed hash, and baseline approval is denied. Filesystem, URL, TLS and parser recursion boundaries remain enforced. [Capacity limits](CAPACITY.md)

Detection remains limited by supported formats, static heuristics, scope and permissions. Inspection does not cover a workflow's remote dependency tree or runtime execution. Windows permissions protect current-user settings from other ordinary users. A same-user compromise can tamper with credentials, baselines, rules or the binary. Unsigned distributions lack publisher authentication. Check sums against an independently trusted manifest. [Release security review](RELEASE_SECURITY.md)
