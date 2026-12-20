# Security

Run RepoGuard as your normal Windows user. Use a trusted installation directory. Review each external path before authorizing access and verify baseline changes against your own trusted history.

Guarded Launch applies to the Codex CLI started through RepoGuard. Treat an unverified setup as a reason to inspect the listed files or paths. Choose the native CLI from a trusted source and reselect it in Settings after an intentional update changes its fingerprint. Leave the agent's own sandbox, approval and hook-trust policies in force.

A launch exception authorizes the displayed finding fingerprints once. The baseline has its own approval workflow. The session monitor reports changes after they reach the filesystem. Its coverage follows the selected repository and the local inputs that were inspected at launch. Review runtime limitations in the [threat model](docs/THREAT_MODEL.md).

GitHub inspection is a request-driven read-only operation. The only network destination is the official API. Use a short-lived repository-scoped fine-grained token with read permission. Optional token storage uses Windows Credential Manager. The GitHub findings can show unverified coverage even when local functions remain available. The remote baseline records a reviewed commit and its collected file fingerprints. [Release security review](docs/RELEASE_SECURITY.md)

For a suspected vulnerability, prepare a minimal synthetic example and include the version and Windows build. Submit it via private vulnerability reporting. Keep tokens, personal paths and live payloads out of reports. [Report a vulnerability privately](https://github.com/barraka007-coder/RepoGuard/security/advisories/new)
