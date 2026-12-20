# RepoGuard 1.0.0 release security review

This release review covers the application and its packaging script. The application inspects selected local files or data received from GitHub and can start the separately selected Codex CLI through M3. The portable ZIP contains the same application binary shipped in Setup. No production signing certificate was available and Authenticode verification reports both PE files unsigned. SHA-256 detects mismatch against a trusted copy of the manifest. Windows security controls and antivirus settings stay in effect.

| Surface reviewed | Controls and remaining limits |
|---|---|
| Local file reads | Handle-relative validation rejects reparse points, alternative streams and multiply-linked files. Hash reads stream from regular files. Scanner text recognition and enumeration have limits. Repositories can change during and after a scan. |
| Remote data | Each content read uses a blob SHA belonging to the catalog associated with a commit SHA. Size and Git object hash are checked before inspection. The virtual scanner holds paths in memory. It never writes, executes or opens a remote path on the local filesystem. Links, unsafe names, unresolved references and omitted relevant files can produce unverified coverage. |
| HTTP trust | WinHTTP uses a fixed HTTPS connection to api.github.com, normal Windows certificate verification, no redirects and only GET. Link response headers indicate pagination. The application constructs the next route itself. Response bytes, JSON depth and nodes, tree size, request count and retry delay are bounded. Enterprise hosts and proxy-only environments are outside supported coverage. |
| Credentials | Fine-grained PAT input is masked. Optional persistence uses one Windows Credential Manager entry. Structured diagnostics omit token text and response bodies. A process already running as the same user may access that user's credentials. WinHTTP holds request headers in memory. |
| Baselines | Explicit review precedes writes. Locally persisted state is independent of working copies. Remote snapshots are keyed by identity and branch, include a SHA and use a stale-review check when saved. User-writable state can be rewritten by a compromised same-user process. |
| Agent launch | Native absolute path, validated executable fingerprint, preflight, read handles and live event checks constrain the launch window. RepoGuard preserves the agent's own security controls. A process outside RepoGuard and changes following the last observation remain outside launch enforcement. |
| Setup and update | Verified Inno Setup 7.1.1 toolchain, least-privilege x64 installer, stable application ID, no network retrieval on installation. State remains outside the program directory. The opt-in uninstall purge is limited to known state files and the credential entry. File removal uses a checked handle inside the state directory. |
| Build integrity | MSVC static runtime, Control Flow Guard, DEP, ASLR, CET compatibility, compiler security checks and deterministic PE linker settings. Same-source artifacts depend on pinned toolchain inputs, rules, documentation and packaging timestamps. Full distribution bit-for-bit reproducibility was not established. No GitHub Actions workflow was present in the checkout. |

The branch and rules endpoints describe the branch around the time of the request. They can change independently of the commit. CODEOWNERS presence alone cannot show whether protection enforces review. Coverage is heuristic and depends on the paths and configuration constructs the scanner understands.

## Build and verify locally

Use MSVC x64 Release and the checked-in CMake configuration. Run CTest before packaging. Use the stable Inno Setup 7.1.1 release. Verify its publisher signature and the checksum corresponding to the chosen installer from the official release. [Inno Setup releases](https://github.com/jrsoftware/issrc/releases)

    .\installer\package.ps1 -ReleaseDirectory build\Release -InnoCompiler C:\path\to\ISCC.exe -OutputDirectory out\1.0.0

Use the Candidate switch and a separate output directory for release candidates. The ZIP has the app, rules, license, third-party notices and both README files. The app EXE version resource determines the distributed artifact version. Confirm file hashes, EXE architecture, signature status and file list before transfer. The verified packaging input carries an MIT project license plus the separate Inno engine and Visual C++ notices. [Third-party notices](../installer/THIRD-PARTY-NOTICES.txt)
