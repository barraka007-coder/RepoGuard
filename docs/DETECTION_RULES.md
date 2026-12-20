# Detection rules

The local UTF-8 tab-separated rule database is labelled `RG-RULES 1`. Its SHA-256 fingerprint is incorporated into baseline scope. Rules ship with the application and are loaded from its directory. Treat extensions to it as trusted local configuration.

| Record | Tab-separated fields |
|---|---|
| Watch a name | `watch`, `name`, lowercase filename |
| Watch a directory subtree | `watch`, `dir`, lowercase directory name |
| Watch a script extension | `watch`, `script`, lowercase extension including its dot |
| Match an exact fingerprint | `blob`, rule ID, lowercase repository-relative path with forward slashes, lowercase Git blob SHA-1 |
| Review an Action name | `action`, rule ID, lowercase Action repository name |

Exact AI Hulud matches compare published Git blob SHA-1 fingerprints for specific relative paths. Baseline fingerprints use SHA-256. Contextual workflow and agent checks are separate heuristics. Review their reasons and surrounding configuration before accepting a change. [AIR Research Lab, AI Hulud](https://www.air.security/blog-posts/ai-hulud)

- Git checks review local hook names, custom hooks directories, configuration includes and worktree metadata. Conditional includes are considered conservatively. Global or system Git configuration and environment-supplied overrides are outside the repository scope.
- Workflow checks inspect common block YAML spellings of `uses`, `run` and selected privileged constructs. A full GitHub Actions interpreter is outside the static scanner scope.
- Command checks review recognizable patterns and literal paths. Shell expansion, process-specific working directories, dynamically assembled commands and runtime variables can leave references unverified.
- Standard scripts and security configuration are fingerprinted. Files over 256 KiB and binary or unsupported text encodings can be fingerprinted even when content checks are unavailable.
- The scanner skips common dependency and cache directories, as well as nested repositories that can be added independently. An unreachable or unreadable path cannot establish removal against a baseline.
- GitHub scans reuse these content checks on commit-addressed blobs. They add separate branch, rules and CODEOWNERS findings. Unreadable, omitted or unsupported remote content remains unverified.

A known indicator identifies a published fingerprint. Suspicious findings give a reason to review. A change records a difference from the approved snapshot. An unverified finding describes an inspection gap or missing trust context.
