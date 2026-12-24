# Source encodings and directory aliases in 1.0.7

## Python source

Python inspection accepts UTF-8 by default and a supported encoding declaration
in a comment on the first or second line. Declared Big5/CP950, Windows-1250,
Windows-1252, Latin-1 and ASCII are also supported. Conversion uses explicit
Windows code pages with invalid-character rejection, never the machine's default
ANSI page. UTF-8 BOM conflicts and unsupported or invalid encodings leave text
coverage incomplete. This is a supported subset of Python codecs, not a Python
interpreter. Source is never imported or executed.

Only the bounded in-memory text is converted. Raw-byte size, SHA-256 and Git blob
hashes remain unchanged. The same Python decoding applies to local and GitHub
inspection. The remote single-blob cache distinguishes Python decoding from
ordinary UTF-8 decoding. Raw and decoded text remain bounded by the text ceiling.

See [Python encoding declarations](https://peps.python.org/pep-0263/) and
[Windows strict character conversion](https://learn.microsoft.com/en-us/windows/win32/api/stringapiset/nf-stringapiset-multibytetowidechar).

## Local sibling directory aliases

Pytest can create a `...current` directory symlink beside its actual output
directory. RepoGuard can fingerprint such an alias without traversing it when:

- The link object is a directory symbolic link, not a junction or another
  reparse type, and its bounded metadata is structurally valid.
- The target is a different ordinary sibling directory inside the same repository.
  Relative targets contain a single basename. Absolute targets contain no dot
  components, device or network paths.
- Neither the alias nor its target is an excluded directory, a known sensitive
  directory/name or a nested Git repository. The containing traversal is outside
  a sensitive tree and outside external approvals.
- The target directory was actually visited through ordinary checked traversal
  during this scan. Relevant files there receive the existing detection checks.

The result is informational. A snapshot records the link metadata's hash and
byte count at the alias path, and ordinary file hashes at the target's real path.
Retargeting changes the alias fingerprint. No source lines or raw link metadata
are persisted. A target coverage gap still makes the scan incomplete.

Ordinary file opens, script-reference resolution, executable verification,
watch roots and state paths continue to reject reparse traversal. External,
dangling, cyclic, ignored-target, nested-repository and sensitive-tree aliases
remain unverified. This change does not add general symlink following or an
automatic approval exception. Existing limitations concerning concurrent changes
and non-atomic snapshots still apply. Guarded Launch watches retargeting through
the existing filesystem event fence.
