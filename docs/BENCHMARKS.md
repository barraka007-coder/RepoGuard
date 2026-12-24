# Benchmarks

Measured locally on 20 December 2026 using Windows 11 25H2 build 26200, an AMD Ryzen 5 3600 with 12 logical processors, and a local NTFS volume. Both executables were built for x64 with CMake and MSVC 19.44 in Release configuration. The benchmark fixtures were written immediately before scanning, so the results represent warm-cache conditions. No cold-cache or multi-machine measurement was performed.

## 1.0.7 encoding and alias compatibility

The same 402-file synthetic throughput corpus measured 0.1497 s elapsed, 0.1563 CPU seconds and 9,888 KiB peak working set. Version 1.0.6 measured 0.1479 s and 9,820 KiB peak for this corpus. These single warm-cache samples do not establish a performance difference.

Two read-only scans of each user-reported working tree completed: repository A (91 snapshot entries including 37 link metadata fingerprints) took 0.063–0.086 s, and repository B (20,280 inspected files) took 4.324–4.483 s. These real-tree timings include their existing local contents and warm-cache conditions. They are separate from synthetic benchmark results and did not update user baselines.

The fix adds no background thread or polling mechanism. No new long-duration idle measurement was performed for 1.0.7; the 1.0.6 idle figures below remain their original measured samples.

## 1.0.6 large capacity

Measured on 23 December 2026 on the same host class, using Release x64, MSVC 19.44, warm-cache synthetic files under the system temporary directory and isolated native GUI state. Limits are not preallocated. Timings exclude fixture creation and cleanup; native GUI intervals include driver observation latency. These are single samples unless a range is stated.

| Operation | Measured result |
|---|---|
| Discover 2,200 repositories and persist/reload watch choices | 3.719–3.807 s (two runs) |
| Scan 25,003 files with 25,002 findings | 5.341–5.613 s elapsed; 5.344–5.594 CPU seconds (two runs) |
| Stage/detail/save/reload and rescan the large repository | 4.056–4.199 s (two runs) |
| Capacity test process peak working set | 283,540–283,560 KiB, including multiple retained test results, synthetic metadata and text-boundary copies; not scanner-only RAM |
| Mid-scan cancellation, including 20 ms request delay | 22.4 ms |
| Arm 300 watches with discovery and initial scans | 5.945 s elapsed; 3.063 CPU seconds |
| 300 subscriptions idle for 3.000 s | 0.000 measured CPU seconds; 22,508 KiB working set |
| Write to and rescan 300 watched repositories | 5.202 s elapsed; 2.484 CPU seconds |
| Restore 300 subscriptions and inspect after restart | 5.555 s |
| Prepare three GUI baseline reviews with 26,083 findings | 2.069 s elapsed; 2.062 CPU seconds; 22,720 KiB working set before expanding details |
| Mock GitHub: 50,402 tree entries, 402 relevant files, 409 requests | 0.400 s; no real network latency |
| Existing 402-file / 68,747,271-byte local scan corpus | 0.148 s elapsed; 0.141 CPU seconds; 443.2 MiB/s; 9,820 KiB peak working set |
| Existing mock GitHub corpus: 253 files, 260 requests | 59.76 ms elapsed; 62.50 ms CPU; 26,444 KiB peak including mock fixture memory |

For comparison, 1.0.2 measured zero CPU seconds over three idle seconds with 40 watches and 18,928 KiB RAM. M2 measured zero over 15 idle seconds with two watches and 11,252 KiB RAM. The new run has 300 watches, so these are different workloads; it demonstrates event-driven idle behavior without establishing a per-watch scaling law. The older 1.0.4 review used 10,803 findings and measured 0.539 s / 16,688 KiB. The larger 1.0.6 batch has 26,083 findings and includes one repository beyond the old 12,000-file ceiling.

The M1 402-file corpus measured 0.123–0.130 s and 8,460–8,464 KiB peak. In 1.0.6 the same 64 MiB script-shaped file is fully hashed but explicitly leaves text coverage incomplete, because the text ceiling is 16 MiB. The baseline byte-limit test uses generated metadata and is not a disk scan throughput measurement. Maximum ceilings were not benchmarked. Timer resolution and background system activity limit precision.

## 1.0.4 large baseline review

An isolated GUI run with three synthetic repositories and 10,803 findings completed batch review preparation in 0.539 seconds elapsed and 0.516 CPU seconds. Its working set immediately after preparation measured 16,688 KiB. Expanding one repository loaded only that repository's details. This is a single warm-cache run and does not include confirmation or saving the final baselines.

## 1.0.2 parent-folder monitoring

A Win32 smoke run on the same host used a synthetic parent folder with 40 small Git repositories, including a nested repository. Discovery, arming the subscriptions and initial scans took 1.257 seconds elapsed and 0.422 CPU seconds. A three-second idle sample measured 0.000 CPU seconds and a working set of 18,928 KiB. Forty synthetic file writes and their checks took 0.773 seconds elapsed and 0.359 CPU seconds. Restart restored the 40 subscriptions and finished their initial scans in 0.930 seconds. This single run includes the test harness observation time and uses a warm filesystem cache.

## 1.0.1 repository lists

A repeat Win32 smoke run with an isolated catalog and one watched repository measured 0.000 seconds of RepoGuard CPU time over 3.000 idle seconds and a working set of 13,644 KiB. This is a single idle sample on the same host. Watch counts and measurement intervals differ across the samples.

## M4 Windows tray and GitHub Inspector

Measured on the same host and day with a Release Win32 build. The GUI measurements used an isolated catalog, three NTFS fixtures of 40 small text files each and one unavailable saved path. The table shows CPU time for the RepoGuard process and its working set. Elapsed time includes fixture writes, the coalescing interval and observation by the harness. Each row represents one run.

| Scenario | Elapsed | RepoGuard CPU time | Working set |
|---|---:|---:|---:|
| Tray startup with three restored watches | 0.771 s to idle watches | — | 14,728 KiB initially |
| Idle in tray with three watches | 8.000 s | 0.000 s | 15,280 KiB |
| After opening the window | — | — | 15,904 KiB |
| Eight sequential watched writes | 2.208 s | 0.234 s | 17,628 KiB |
| After minimizing an active window | — | — | 17,636 KiB |
| 450 burst writes across three repositories | 0.718 s | 0.141 s | 17,848 KiB |
| Public github/gitignore through WinHTTP, anonymous | 3.551 s | 0.047 s | 63,324 KiB at results |

The tray measured zero CPU ticks during the idle sample, as in the earlier M1–M3 samples. The M4 idle tray working set was around 144 KiB above the recorded M3 GUI idle sample. The M4 GUI used more CPU for the eight writes in this run. The earlier sample and M4 have distinct watch counts and session scopes, so they do not isolate a code-level regression. A repeat with the final watch-setting code measured 0.000 CPU seconds and 15,332 KiB in the tray over 8.001 seconds, 0.250 CPU seconds for eight writes, and 0.172 CPU seconds for the three-repository burst. TLS, Windows network components, the scanned tree and the UI contribute to working set after a live remote check.

Independent harness measurements with a warm filesystem cache:

| Workload | Elapsed | CPU time | Peak working set |
|---|---:|---:|---:|
| Local scan of 402 files and 68,747,271 bytes | 81.33 ms | 78.13 ms | 8,492 KiB |
| GitHub Inspector mock, 260 requests and 253 files totaling 16,384,771 bytes | 59.49 ms | 62.50 ms | 25,132 KiB |
| Guarded Launch preflight in the CTest fixture | 30.00 ms | — | — |
| Guarded Launch process creation and exit-wait setup in the CTest fixture | 67.64 ms | — | — |

The mock working set includes fixture storage. Mock timing measures in-memory REST processing and scanning without real transport latency. The live sample includes actual network time and unknown policy or content coverage. Other M4 guard samples measured 29.65–31.16 ms preflight and 27.99–90.68 ms launch setup. Process creation varied across samples. M3 recorded 35.25 ms preflight and 31.48 ms creation in the same class of fixture. Variability and Windows CPU timer resolution limit the comparisons. The earlier M1 local scan took 123–130 ms and used 8,460–8,464 KiB peak working set.

From the Release build directory use the existing benchmark entry point for local throughput, or use `--github-benchmark` with the same rules path for the mock transport run.

## M3 Guarded Launch compared with M2

Measured on 20 December 2026 on the host described above. The two Release x64 GUI test builds used isolated catalogs and the same workload. Each monitored repository started with 40 small text fixtures, AGENTS.md and Git configuration. M3 also inspected a small local Codex configuration and monitored a running native test process. CPU and RAM are for the RepoGuard process only.

| Metric | M2 | M3 |
|---|---:|---:|
| CPU time, 3 seconds idle with monitoring enabled | 0.000 s | 0.000 s |
| Idle working set | 12,876 KiB | 15,136 KiB |
| CPU time while processing eight monitored writes | 0.141 s | 0.141 s |
| Elapsed time for the eight writes and resulting checks | 1.689 s | 2.278 s |
| Working set after the monitored writes | 12,916 KiB | 15,176 KiB |
| Native GUI click to synthetic agent marker | Not applicable | 180.79 ms |

The write interval includes the synthetic test's pauses and GUI observation time. In a separate CTest fixture with a smaller repository, checking the executable, starting external watches, loading the baseline and scanning took **35.25 ms**. Creating the native child and arming its exit wait took **31.48 ms**. There is one sample per GUI variant and these timings are specific to the local fixtures, scheduler and antivirus. Real Codex startup, authentication and the agent's own CPU/RAM were outside the benchmark.

## M2 live watching

Measured with the Release x64 GUI and an isolated test catalog, on the same host and volume as above. Two small synthetic repositories had active subscriptions. Each latency trial measured from immediately before writing a new local script fixture. A GUI automation harness sampled the notification label and results list at approximately 3 ms intervals. No polling is used by RepoGuard.

| Trial | Notice in GUI | Scanned change in GUI |
|---|---:|---:|
| 1 | 3.06 ms | 168.25 ms |
| 2 | 1.92 ms | 168.45 ms |
| 3 | 1.96 ms | 179.83 ms |
| 4 | 1.54 ms | 166.32 ms |
| 5 | 2.23 ms | 181.57 ms |

After a two-second settling period, the GUI measured **0.000 seconds of CPU time** over **15.000 seconds** with both subscriptions armed. The idle working set was **11,252 KiB (10.99 MiB)**. The latency figures include write time and observed GUI latency. The scan timings include the 150 ms coalescing interval. Windows can delay notifications for ongoing or cached writes, and larger repositories take longer to scan. The idle CPU reading is subject to OS timer resolution.

## M1 idle native window

An automated Win32 smoke check opened the main window, toggled Czech/English and light/dark mode, then restored the light theme. After a two-second settling period, the application consumed **0.000 seconds of measured CPU time** over **15.000 seconds**. Its process working set measured **12,772 KiB (12.47 MiB)** at the end of the interval. CPU percentage uses one logical processor as the denominator. The result is subject to OS timer resolution and represents a single idle run.

## Scan throughput

The scan corpus contained 402 files totaling 68,747,271 bytes. It consisted of 400 text files of 4 KiB each, a synthetic Git config, and a 64 MiB script-shaped file. All were generated as inert data. The measured interval covered the synchronous scan call. Fixture generation and deletion were outside the interval.

| Run | Wall time | Throughput | Peak process working set |
|---|---:|---:|---:|
| 1 | 0.124 s | 526.8 MiB/s | 8,460 KiB |
| 2 | 0.130 s | 504.0 MiB/s | 8,460 KiB |
| 3 | 0.123 s | 532.3 MiB/s | 8,464 KiB |

Scan memory is from the console harness and idle memory is from the GUI process. GUI working set under a large scan was not measured.

Run from the build directory with an absolute path to the rules.

    .\Release\repog_tests.exe E:\GitHub\RepoGuard\rules\rules.tsv --benchmark
