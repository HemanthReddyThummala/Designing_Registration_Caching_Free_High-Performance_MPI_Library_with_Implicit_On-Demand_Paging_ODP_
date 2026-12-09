# Job 35390 — A1: final Fig. 11 baseline (paper settings, validated build)

_Written 2026-12-09. Job script `cluster_scripts/33_fig11_baseline.pbs` (D-045, approved D-046), submitted exactly once. Analysis: `analysis/fig11_baseline_stats.py`. Raw results: cluster `/home/student4/.pbs_route/output/odp_results/fig11base_35390/` (35 files), local copy `results/fig11base_35390/` (git-ignored, with `analysis_fig11_baseline.md`). Job log `/home/student4/.pbs_route/output/student4_20261209_163555_546278508.out` (`.err` empty)._

## 1. Job status
| Item | Result |
|---|---|
| Job id | `35390.master.local`, submitted 16:35:55 (login clock) from repo commit `4d2f088` |
| PBS exit status | **0** (`tracejob`: `Exit_status=0`), walltime used 00:05:31 of 00:30:00 |
| Nodes | compute00 + compute01, both exclusive (`node_sharing_check`: only job 35390) |
| Runs | 4 data checks + 24 measurement runs = 28, every one `exit=0`; the job reached `DONE` |
| Data checks | pin, explicit, basic, optimal: all `MPI_ODP_CHECK errors=0 PASS` |
| Acceptance (analysis) | **24 of 24 runs accepted**: 23 sizes each, 2 ranks on compute00 and compute01, mode as expected, Optimal start-up line `prefetch 1, completion local, no FIN (paper), lean 0, timing 0`, `prefetch_failures=0` on every rank |
| Mechanism counters | Pin-down: 9 registrations, ≈ 11.4 MB pinned peak; Explicit-ODP: 9 ODP MRs, ≈ 3 MB; Basic and Optimal: 1 implicit registration, 0 bytes pinned; Optimal: 63 364 prefetches, 63 360 zero-copy receives, 0 failures (bandwidth run) |

## 2. Provenance (requirement 1 of D-046)

**How the repository commit was obtained (Git 1.8 limitation).** The compute nodes run git 1.8.3.1, which has no `git -C <dir>` option (added in git 1.8.5). Every provenance line in the job script that used `git -C` therefore failed: "repo commit used by the job" is empty, the working-tree status printed a git usage message, and "patch 0001 last-changing commit" is empty. The repository commit was obtained **independently of git**: the script reads `.git/HEAD` (`ref: refs/heads/master`) and then the file `.git/refs/heads/master`, which contains `4d2f088158e03b42ce2a22fceb7de80ee2553ece`. That is the commit pulled on the login node (clean working tree) immediately before submission, and the job-script copy in the results has the same md5 as the file at that commit. The patch 0001 commit was then verified afterwards on the laptop: the patch at `3510b11` and at `4d2f088` has the same md5 as the one the job recorded (`52edf434…`), and `git log -1 4d2f088 -- <patch>` gives `3510b11`. Future job scripts use `git --git-dir=<repo>/.git --work-tree=<repo>`, which git 1.8 supports.

| Item | Recorded in `provenance.txt` | Note |
|---|---|---|
| Library | `libmpi.so.12.1.1` md5 `576b17f3411046ad5968bd711d72b941` = expected; built 2026-12-07 22:13:19 | the job would have stopped otherwise |
| Repository commit used by the job | `4d2f088158e03b42ce2a22fceb7de80ee2553ece` (read directly from `.git/refs/heads/master`) | see deviation D1 |
| Patch 0001 | md5 `52edf434fa0e34ce236abfbd27ee6bea`; only 0001 is in the build log ("patches applied: 1") | **post-hoc check:** `git show 3510b11:` and `git show 4d2f088:` of the patch both give this md5; last commit changing it = `3510b11` |
| Build logs | `/home/student4/BT2024105/mpi_work/logs/`: `configure.log` (2026-12-05 03:00, md5 `a7d162a2…`), `make.log` (2026-12-07 22:12, md5 `3f71c747…`), `install.log` (2026-12-07 22:13, md5 `3a1d9864…`) | the 2026-12-07 rebuild is the make/install pair |
| Configure line | `--with-device=ch3:mrail --with-rdma=gen2 --with-pm=hydra --with-pbs=/opt/pbs --disable-mcast --enable-fortran=all CFLAGS=-O2 -g` | from `mpichversion` |
| PBS configuration | job id, queue `workq`, node file (20 × compute00, 20 × compute01), `REPS=3`, timeout 300 s, `mpiexec -launcher pbs -n 2 -ppn 1` | |
| Exact job script | `job_script_33_fig11_baseline.pbs` copied into the results; md5 `d31a1435…` = the committed file at `4d2f088` | the PBS-spooled copy (`$0`, md5 `1d862c4d…`) differs only because the wrapper rewrites the header to `#!/bin/sh` and drops `-N/-o/-e`; copying it into the results failed (permission), see D2 |
| Schemes and settings | `variants.txt`: the four paper schemes and COMMON, exactly as in the approved script | |

### Deviations and failures (none affects the measurements)
- **D1 — git-based provenance fields empty.** The compute nodes' git (1.8.3.1, already noted in the handover) has no `-C` option. So "repo commit (git)", "working-tree status" and "patch 0001 last-changing commit" printed nothing or a usage message. The commit was still recorded by the direct `.git` read added for this purpose, and the patch commit was verified afterwards from the repository (table above). The login-node clone was clean (`git status --porcelain` empty) right after `git pull`, before submission. My fault: I should have used `git --git-dir=… --work-tree=…`.
- **D2 — `job_script_as_run.pbs` not copied** (the PBS spool copy is not readable for the copy step). The repository copy and its md5 are recorded; the spool md5 is in `provenance.txt`.
- **D3 — scope wording.** The completion audit's A1 row mentioned bidirectional bandwidth; the approved plan and script measure latency and bandwidth only, which are Fig. 11a and 11b. Bidirectional bandwidth is not part of Fig. 11 and was not measured.
- No stop, no retry, no resubmission.

## 3. Results: Fig. 11a latency (µs), mean of 3 repetitions, ratio = mean paired ratio to Pin-down
| Size | Pin-down | Explicit-ODP | Basic | Optimal |
|---|---|---|---|---|
| 1 B | 1.63 | 1.64 (1.01×) | 1.72 (1.06×) | 1.77 (1.09×) |
| 1 KB | 2.69 | 2.68 (1.00×) | 2.76 (1.03×) | 2.79 (1.04×) |
| 8 KB | 6.65 | 6.69 (1.01×) | 6.71 (1.01×) | 6.74 (1.01×) |
| 16 KB | 11.20 | 11.16 (1.00×) | 13.96 (1.25×) | 23.63 (2.11×) |
| 64 KB | 23.63 | 23.61 (1.00×) | 28.01 (1.19×) | 41.13 (1.74×) |
| 128 KB | 40.31 | 39.95 (0.99×) | 45.84 (1.14×) | 59.69 (1.48×) |
| **256 KB** | **73.48** | 73.28 (1.00×) | **79.75 (1.09×)** | **97.61 (1.33×)** |
| 512 KB | 139.83 | 139.78 (1.00×) | 189.41 (1.35×)* | 172.05 (1.23×) |
| 1 MB | 272.77 | 272.74 (1.00×) | 280.01 (1.03×) | 329.09 (1.21×) |
| 2 MB | 537.66 | 543.20 (1.01×) | 755.12 (1.40×)* | 672.63 (1.25×) |
| 4 MB | 1066.01 | 1075.28 (1.01×) | 1583.73 (1.49×) | 1435.43 (1.35×) |

## 4. Results: Fig. 11b bandwidth (MB/s), ratio inverted (> 1 = slower than Pin-down)
| Size | Pin-down | Explicit-ODP | Basic | Optimal |
|---|---|---|---|---|
| 1 B | 2.01 | 1.94 (1.04×) | 1.88 (1.07×) | 1.81 (1.11×) |
| 4 KB | 3365.6 | 3355.8 (1.00×) | 3362.4 (1.00×) | 3364.2 (1.00×) |
| 16 KB | 3611.3 | 3610.3 (1.00×) | 3520.1 (1.03×) | 1123.9 (3.22×) |
| 64 KB | 3876.7 | 3882.9 (1.00×) | 3780.2 (1.03×) | 2364.2 (1.64×) |
| 128 KB | 3922.6 | 3925.7 (1.00×) | 3640.6 (1.08×) | 2855.4 (1.37×) |
| **256 KB** | **3945.2** | 3947.5 (1.00×) | **3508.1 (1.12×)** | **3363.3 (1.17×)** |
| 512 KB | 3956.7 | 3904.7 (1.01×) | 1833.8 (2.19×)* | 1842.1 (2.15×) |
| 1 MB | 3962.7 | 3962.9 (1.00×) | 1635.6 (2.49×)* | 2443.9 (1.62×) |
| 2 MB | 3965.5 | 3951.3 (1.00×) | 1752.0 (2.26×) | 2932.7 (1.35×) |
| 4 MB | 3967.0 | 3956.4 (1.00×) | 2296.5 (1.73×) | 3102.0 (1.28×) |

All 23 sizes, with min–max and sd, are in `results/fig11base_35390/analysis_fig11_baseline.md`. `*` = one repetition differs strongly (Sec. 5).

## 5. Three-repetition variation (requirement 2 of D-046)

**Rule for the final analysis:** every A1 figure and table shows the three individual repetitions (points or r1/r2/r3 values) next to any mean. For Basic at 512 KB–2 MB the mean is never shown alone; the bimodal values are shown and described.

Coefficient of variation (sample sd / mean, n = 3) over the 23 sizes:

| Scheme | Latency: median / max CV | Bandwidth: median / max CV |
|---|---|---|
| Pin-down | 2.4 % / 7.4 % (2 B) | 0.4 % / 2.7 % (1 B) |
| Explicit-ODP | 2.1 % / 7.9 % (1 B) | 0.3 % / 3.4 % (1 B) |
| Basic | 0.4 % / **39.4 % (512 KB)** | 0.9 % / **19.6 % (1 MB)** |
| Optimal | 1.0 % / 7.1 % (4 MB) | 1.5 % / 5.5 % (32 KB) |

- **Small messages (≤ 128 B):** Pin-down and Explicit-ODP latency vary by up to 0.2 µs between repetitions (r1 ≈ 1.49 µs, r2/r3 ≈ 1.70 µs). This is a whole-run offset (same for both schemes), not a scheme effect.
- **Basic, 512 KB–2 MB, is bimodal** — one repetition differs from the other two:
  - latency 512 KB: 146.2 / 146.4 / **275.6** µs (r3); 2 MB: 850.2 / 841.3 / **573.9** µs (r3);
  - bandwidth 512 KB: 1995 / 1978 / **1529** MB/s; 1 MB: 1815 / 1827 / **1265** MB/s (r3).
  - The ratios to Pin-down per repetition show the same (latency 512 KB 1.04 / 1.05 / 1.97). Job 35259 showed the same kind of jump at a different size (Basic latency 1 MB 1.95×/1.97× there, 1.03× here). The mean for these sizes is therefore not a stable summary; the report gives all three values.
- **Optimal** is the only other scheme with visible spread at ≥ 1 MB (latency 4 MB: 1543 / 1339 / 1424 µs).
- Everything else: the three repetitions agree within a few per cent; the paired ratios to Pin-down agree to ±0.03 at almost all sizes.
- The "A1 min–max widened by 3 %" rule (D-045) remains only an **extension regression gate**. With n = 3 and the bimodal Basic sizes above, it is not, and will not be described as, a test of statistical equivalence.

## 6. Comparison with the paper (Sec. V-B text, 256 KB)
| | Paper | A1 (job 35390) | Verdict |
|---|---|---|---|
| Small messages (< 16 KB) | all schemes equal | 0.99–1.10× latency, 1.00–1.13× bandwidth (largest for Optimal at 2–8 B) | **reproduced** (small residual for implicit schemes at tiny sizes) |
| Explicit-ODP vs Pin-down | similar | 0.99–1.01× everywhere | **reproduced** |
| Basic latency 256 KB | 1.27× (≈ +20 % in text) | 1.09× | **qualitatively reproduced** (slower than Pin-down, smaller gap) |
| Basic bandwidth 256 KB | 1.52× (−34 %) | 1.12× (−11 %); 1.7–2.5× at 512 KB–4 MB | **qualitatively reproduced**; the large drop appears from 512 KB here |
| Optimal latency 256 KB | 0.99× | **1.33×** | **not reproduced** in paper settings |
| Optimal bandwidth 256 KB | 1.00× | **1.17×** (1.28–3.22× elsewhere ≥ 16 KB) | **not reproduced** in paper settings |
| Optimal better than Basic | yes, +30 % bandwidth | worse than Basic at 16–256 KB in both metrics; latency better at 512 KB, 2 MB, 4 MB but **worse at 1 MB** (1.21× vs 1.03×); bandwidth a tie at 512 KB, better from 1 MB | **partly** |

These agree with the earlier paper-settings jobs (35259: Optimal latency 1.34–1.35× at 256 KB, Basic 1.08×) and with the known causes of the Optimal gap: blocking prefetch on the caller's CPU in our driver (F1/F2, ≈ 29–58 µs per post), RNR waits after faults and invalidations (F5). The named variants that close the gap (job 35262, 1.00–1.04× from 256 KB) are not part of this baseline and are not re-measured here. Nothing was tuned to match the paper.

## 7. Use as the frozen baseline
- These numbers are the **paper-settings Fig. 11a/b baseline** of the reproduction (A1 in `REPRODUCTION_COMPLETION_AUDIT.md` → done).
- Earlier jobs 35252/35259/35262/35324 stay unchanged as history and diagnosis.
- The freeze tag message will record: job 35390, libmpi md5 `576b17f3…`, patch 0001 `3510b11`, job commit `4d2f088`.
- Any extension is compared against these files, never mixed with them.
