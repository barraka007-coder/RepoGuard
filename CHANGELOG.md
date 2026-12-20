# Changelog

## 1.0.0 · First public release

- Inspect GitHub repositories on demand over the REST API. Content findings identify the exact commit and use a separate reviewed baseline.
- Report source indicators, changes, unpinned Actions, CODEOWNERS, branch protection, active rules and unavailable coverage in the existing findings list.
- Support anonymous public checks and fine-grained read-only PATs, with optional Windows Credential Manager storage.
- Resume saved local watches in the Windows notification area. Add optional per-user sign-in startup.
- Package a native per-user x64 installer and portable ZIP with SHA-256 checksums. The files are unsigned.

## 0.3.0 · Guarded Launch

- Inspect the selected repository and Codex files before launching a verified native Codex CLI.
- Apply finding-specific decisions and continue observing session files with native notifications.

## 0.2.x · Monitoring

- Add opt-in ReadDirectoryChangesW monitoring, debounced rescans, overflow recovery and a native directory picker.

## 0.1.0 · Local inspection

- Add read-only repository discovery and scanning, masked previews and explicitly reviewed local baselines.
