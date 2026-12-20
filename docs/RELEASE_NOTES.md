# RepoGuard 1.0.4

RepoGuard 1.0.4 is the latest Windows 11 x64 update under the MIT license. It includes the repository management changes from 1.0.1–1.0.3. [Full changelog](../CHANGELOG.md)

- Use **Watch folder** to discover and monitor the repositories already inside a parent folder. Run it again to pick up repositories added later. The previous eight-watch limit has been removed.
- Find and manage repositories in separate **Found repositories** and **Watched repositories** lists. Use Ctrl or Shift to select several entries. **Remove** forgets the entries and preserves their Git folders and baselines.
- Select several watched repositories or press Ctrl+A with the list focused. **Approve baselines** prepares a summary per repository. Open its findings with a double-click or Enter, then use **Confirm baselines** to save the group. Large reviews keep their results in a temporary local file and load details one repository at a time.
- A check mark marks a repository with a saved baseline. The window shows the application version beside the RepoGuard heading.

The update preserves repository entries, watch choices and baselines. The installer and portable application are unsigned. The GitHub release includes SHA-256 checksums for both packages. [Installation guide](../README.md) · [Threat model](THREAT_MODEL.md)

The batch approval was verified with 10,803 findings, including the saved-baseline check marks after restart. All four regression cases passed with fixtures in the system temporary directory. [Test results](TESTING.md) · [Benchmarks](BENCHMARKS.md)
