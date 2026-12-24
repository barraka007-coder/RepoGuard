# Inspection capacity in 1.0.6

Capacity is defined in one header, `src/limits.hpp`, and shared by inspection,
baseline persistence, batch review loading, discovery and monitoring. Limits are
ceilings; RepoGuard does not reserve memory for the maximum number of entries.

| Resource | Previous limit | 1.0.6 ceiling |
|---|---:|---:|
| Repository catalog and watch choices | 2,048 | 10,000 |
| Inspected files per local repository | 12,000 | 1,000,000 |
| Findings per scanner result | 10,000 | 1,000,000 |
| Traversal visits per discovery or inspection | 150,000 | 10,000,000 |
| Directory nesting | 80 | 256 |
| Text analysis per file | 256 KiB | 16 MiB |
| Serialized baseline or catalog | 16 MiB | 512 MiB |
| Configuration string fields | 8,000 | 250,000 |
| Global agent directory scopes | 24 | 512 |
| GitHub tree entries | 45,000 | 500,000 |
| GitHub recursive-tree response | 5 MiB | 64 MiB |
| GitHub metadata response | 256 KiB | 4 MiB |
| GitHub candidate blobs per inspection | 320 | 10,000 |
| GitHub individual blob | 8 MiB | 16 MiB |
| GitHub total transferred blob bytes | 64 MiB | 512 MiB |
| GitHub fallback tree requests | 64 | 4,096 |
| REST JSON nodes | 240,000 | 4,000,000 |

The first ceiling reached still stops complete coverage. A file larger than the
text ceiling is hashed in full, but cannot be reported as completely analyzed or
approved in a new baseline. Its details include `LIMIT-TEXT` and the byte ceiling.
File-count overflow includes `LIMIT-FILES`. Access errors, unsupported content and
malformed data remain findings. Changing capacities does not approve any baseline.
Windows path/component restrictions, strict URL validation, parser recursion
bounds, TLS validation and GitHub's own request and rate limits remain in force.

The scanner retains text for the current file, uses 64 KiB hashing blocks and one
cancellable worker. Snapshots and finding metadata grow with the actual number
and length of paths. Batch review uses its existing temporary disk spool and
loads details for one repository. A single very large result can still take
substantial RAM and time to display. The findings list suspends intermediate
repainting while filling and reports native list allocation failures.

Subscriptions are event driven. The ceiling of 10,000 stored watch choices is not
a guarantee that Windows, an antivirus, storage or available memory can sustain
10,000 simultaneously active subscriptions. No such maximum-scale performance
claim is made. Local limits do not remove GitHub API quotas; a remote inspection
can remain incomplete because of permissions, rate limits or unavailable data.
Large remote tree responses are not retained in the ETag cache. Ordinary agent
settings and audit reads keep their separate 16 MiB bound.

The standard excluded directories (`.git`, `node_modules`, `.venv`, `venv`,
`__pycache__`, `.cache`) are unchanged. Custom environment folders such as
`.venv-kraken` are still traversed. Raising capacity does not silently omit them.

See [tests](TESTING.md) and [measured benchmarks](BENCHMARKS.md). Test fixture
creation and deletion are outside scan timing. Synthetic metadata and mock API
measurements are identified separately from real filesystem scanning.
