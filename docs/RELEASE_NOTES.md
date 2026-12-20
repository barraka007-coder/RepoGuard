# RepoGuard 1.0.0

RepoGuard checks development environments and Git repositories for integrity changes and security indicators. It provides native, bilingual Windows 11 x64 UI under the MIT license. [Project overview and installation](../README.md)

**GitHub Inspector** inspects an explicitly selected repository and its branch. The results identify the date and exact commit and can be compared with a separately approved remote baseline. Public checks support anonymous access. Use a short-lived repository-scoped read-only token for private projects.

**Local workflows** remain available offline. Watch local repositories from the Windows notification area, or enable tray startup at sign-in for your user account. Guarded Launch supports a verified standalone Windows Codex CLI.

The x64 installer runs as the current user, offers Czech and English, and preserves state across updates. Extract the portable ZIP with its rules file to run without installation. Verify the SHA-256 manifest. The installer and app are unsigned and do not have a publisher identity that Windows can verify. [Security model and limits](THREAT_MODEL.md)

See [test coverage](TESTING.md), [benchmarks](BENCHMARKS.md), and the [release review](RELEASE_SECURITY.md) before publishing.
