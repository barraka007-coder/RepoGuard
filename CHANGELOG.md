# Changelog

## 1.0.7 · Python encodings and local test aliases

- Inspect Python source with supported declared encodings, including the Big5 joblib fixture, while retaining hashes of the original bytes.
- Fingerprint ordinary sibling directory symlinks, such as pytest current aliases, after verifying that their real targets were independently inspected. Never traverse the links.
- Keep unsafe links and unsupported encodings incomplete, with a specific encoding explanation in Czech and English.
- Cover alias retargeting in baseline comparison and guarded preflight invalidation, and preserve the higher 1.0.6 capacities.

## 1.0.6 · Large repository capacity

- Share substantially larger capacities across discovery, local and GitHub inspection, baseline storage and review loading.
- Support catalogs of 10,000 repositories, up to 1,000,000 inspected files per repository and text analysis through 16 MiB per file.
- Preserve streamed hashing, cancellable scanning and sequential batch reviews. Reduce intermediate repainting when loading large finding lists.
- Refuse baseline approval when text analysis is incomplete and identify oversized text and file-count limits in details.
- Add capacity regression coverage beyond the previous repository, file, finding, text and baseline byte limits.

## 1.0.5 · Window resizing

- Repaint the toolbar and the surrounding window together after resizing to clear stale button fragments.

## 1.0.4 · Large baseline reviews

- Hold batch reviews in a temporary local file and load details one repository at a time.
- Mark repositories with a saved baseline with a check mark.

## 1.0.3 · Version display

- Show the build version next to the RepoGuard heading.
- Review and approve local baselines for a multi-selection in Watched repositories, with change checks before saving.

## 1.0.2 · Folder monitoring

- Start monitoring all discovered repositories from a parent folder in one action.
- Use the catalog capacity for monitoring and process queued scans without repeating the coalescing delay for each repository.

## 1.0.1 · Repository lists

- Discover projects from a parent folder and manage found and watched repositories separately.
- Select several entries with Ctrl or Shift to watch, stop watching or forget them together.
- Preserve saved watch choices from 1.0.0 and keep baselines when removing catalog entries.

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
