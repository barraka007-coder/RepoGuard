# RepoGuard 1.0.7

Windows x64 update under the MIT license. [Changelog](../CHANGELOG.md)

- Read supported Python encoding declarations, including Big5/CP950, while keeping original-byte hashes and sizes.
- Fingerprint local sibling directory aliases such as pytest current links without following them. Their actual targets must have been inspected through ordinary checked traversal.
- Keep unsafe links and unsupported encodings incomplete, with specific Czech and English explanations.
- Preserve the larger 1.0.6 capacities and the 1.0.5 toolbar repaint fix.

Both user-reported working trees completed read-only diagnosis. No user baseline was approved or changed. All six CTest scenarios and an isolated native GUI batch approval test passed. Tests include retarget detection and guarded preflight invalidation, external/cyclic/sensitive link refusal, strict decoding, raw-byte hash preservation and GitHub cache separation. [Testing](TESTING.md) · [Compatibility boundaries](COMPATIBILITY.md)

Upgrade, run **Check** on the affected repositories, review their complete results and approve their baselines explicitly. Repository files are never rewritten to change encoding or links. Other unsupported link types or encodings still remain unverified.

The installer and portable ZIP are unsigned and have SHA-256 checksums. They preserve existing settings and baselines and exclude test programs and fixtures. [Download RepoGuard 1.0.7](https://github.com/barraka007-coder/RepoGuard/releases/tag/v1.0.7).
