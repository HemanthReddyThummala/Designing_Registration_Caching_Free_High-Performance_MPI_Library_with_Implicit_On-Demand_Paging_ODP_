# CHATGPT / ASSISTANT HANDOVER — NHPC Implicit-ODP project

_Last updated: 2026-12-01. Consolidated context. The main status record is PROJECT_STATE.md; history is PROGRESS_LOG.md; rationale is DECISIONS.md (D-001 … D-021). If this file and PROJECT_STATE.md disagree, PROJECT_STATE.md wins._

## 1. Objective and paper
- Paper: M. Li, X. Lu, H. Subramoni, D. K. Panda, **"Designing Registration Caching Free High-Performance MPI Library with Implicit On-Demand Paging (ODP) of InfiniBand"**, HiPC 2017, pp. 62–71, DOI 10.1109/HiPC.2017.00017. PDF in repo root.
- Paper's idea: register the whole address space once with **implicit ODP** at MPI_Init → no registration cache, nothing pinned. Designs: eager via pre-allocated buffers (Fig. 8); "Basic" packetized rendezvous over send/recv (Fig. 9); "Optimal" zero-copy rendezvous RTS→(receiver posts user buffer on 2nd QP + prefetch)→CTS→send (Fig. 10b). Evaluated at verbs level (Figs. 4–6), OSU latency/bandwidth (Fig. 11), NPB/AWP-ODC/Graph500 (Fig. 12), pinned memory (Fig. 13). Paper hardware: 16 nodes, ConnectX-4 EDR 100 Gb/s, MLNX_OFED 3.4.
- **Our goal:** honest functional reproduction/evaluation on our cluster. **Not** a full MPI library; **not** the authors' MVAPICH2 (not public).

## 2. Repository and paths
- GitHub: https://github.com/HemanthReddyThummala/Designing_Registration_Caching_Free_High-Performance_MPI_Library_with_Implicit_On-Demand_Paging_ODP_.git
- Local (Windows): `C:\Academics\SEM-5\NHPC\Project`
- Cluster work area (only permitted area): `/home/student4/BT2024105/`
- Expected cluster clone: `/home/student4/BT2024105/Designing_Registration_Caching_Free_High-Performance_MPI_Library_with_Implicit_On-Demand_Paging_ODP_` (🔵 to be re-confirmed)

## 3. Git state
- Branch `master`; latest commit **`5303d0f`** "Fix pbsdsh node-index launching and shared-storage test" (local = GitHub as of 2026-12-01).
- Uncommitted locally: doc updates (3 MD files + this file) and `cluster_scripts/04_export_results.pbs` (ON HOLD, D-021).

## 4. Cluster
- Login `master.local` (SSH alias `nhpc` on the student's laptop; IP kept out of the repository). **PBS Professional 14.0.1**; queue `workq`; 8 nodes compute00–07 (2 × Xeon E5-2630 v4 @ 2.2 GHz, 20 cores/40 threads, 125 GB).
- Connect-IB `mlx5_0`, FW 10.10.5020, MLNX_OFED 4.3-1.0.1.0, CentOS 7.4, kernel 3.10.0-693; link 4X 10 Gb/s (SDR, ~1 GB/s — ~12× slower than the paper); ODP caps: `ODP_SUPPORT` only (no IMPLICIT bit), RC send/recv/write/read, ODP MR max 256 MB.
- **student4's `qsub` is a wrapper** (`/home/student4/bin/qsub`): stages the script to `~/.pbs_route/scripts/` with `#!/bin/sh`, drops `#PBS -o/-e/-N`, sends job stdout/stderr to `~/.pbs_route/output/student4_<timestamp>.out/.err` (world-readable), submits via `ssh student3@localhost qsub`. ⇒ **jobs run as `student3`** (HOME `/home/student3`), `PBS_O_WORKDIR=~/.pbs_route/scripts`, **only `qsub <script>` works (no `-v`)**. Jobs cannot write the repo; student4 cannot (and must not) read `/home/student3`.
- Job scripts must be POSIX sh. Remote launch: `pbsdsh -n <index> -s -- prog` (no `-h`). No SSH between nodes.
- Assistant access: `ssh -o BatchMode=yes -i ~/.ssh/nhpc_key nhpc` (student4). Cluster git is 1.8.3.1.

## 5. Implementation architecture
- `src/odp_common.[ch]`: TCP bootstrap, RC QP setup, pinned / explicit-ODP / implicit-ODP registration (MLNX `ibv_exp_*` API, upstream fallback), prefetch, sysfs ODP counters, VmPin.
- `src/verbs_pingpong.c`: `-t probe|reg|lat|bw`, modes `pin|odp|iodp`, `-x` separate buffers, `-I` per-iteration, `-r` RNR code.
- `src/proto_bench.c`: schemes `pin|xodp|basic|optimal`, key `auto|implicit|arena`, OSU-style lat/bw, full-buffer validation, SUMMARY (registrations, cache hits, pinned bytes, VmPin, prefetches, copied bytes).
- `build.sh [OUTDIR]`: header feature detection → gcc.
- `cluster_scripts/lib_pair.sh` (POSIX): repo/results resolution, node A = local node, node B via PBS_NODEFILE index, pbsdsh launch test, `run_pair`, timeouts.
- Jobs: `02_verbs_experiments.pbs` (done), `03_mpi_level_experiments.pbs` (not run), `04_export_results.pbs` (on hold).
- `analysis/collect.py` (py2/3 → CSV), `analysis/plot.py` (matplotlib figures, paper text values only).

## 6. Experiments completed and actual results
- **Job 33090** (2026-11-28 06:34–06:37, compute00 + compute01): all job-02 steps completed. Its PBS output file `/home/student4/.pbs_route/output/student4_20261128_071248_528175897.out` was read (2026-12-01) and gives:
  - probe both nodes: `general=0x1 rc=0xf implicit_bit=0 odp_max_mr=256 MB`, implicit registration accepted (errno 0), explicit OK; memlock unlimited.
  - registration cost (node A, 5 reps): pinned 16 µs (16 KB) → 6 654 µs (256 MB); explicit ODP ~476–530 µs up to 4 MB → 1 342 µs (256 MB); crossover 4–16 MB; implicit registration 8.94 µs (1 sample). Full table in PROGRESS_LOG 2026-12-01.
  - smoke tests PASS ×4 (0 errors / 6.29 MB checked per side); pinned: pin 14.66 MB (VmPin 16.6 MB), xodp 10.53 MB (+4.13 MB ODP), basic/optimal with key=implicit 0 B (VmPin ~2.3–2.5 MB = QP/CQ memory, interpretation).
- **Per-run numbers (latency, bandwidth, separate-buffer, RNR sweep, perftest) are NOT available** — only in `/home/student3/odp_results/verbs_33090`. Do not quote or estimate them.

## 7. Not yet completed
- Analysis of job 33090 data (blocked, D-021).
- Job 03 (Fig. 11/13 protocol-level comparison, 3 reps, + no-prefetch ablation).
- Final report. Fig. 12 (applications) will **not** be reproduced (D-008).

## 8. Known problems / limitations
- Result access blocked by job identity + directory rule (D-021).
- Implicit registration accepted but capability bit not set → report as "accepted by driver", not "hardware supported" (D-020).
- 2 processes only; SDR link; arena substitute if implicit fails (D-006); device-wide ODP counters; verbs bw includes a per-window handshake (D-011).

## 9. Key decisions
D-005 standalone strategy · D-006 arena substitute · D-007 our parameter choices (eager 16 KB, chunk 16 KB, credits 256+128, OSU iterations) · D-008 no applications · D-012/D-017 pbsdsh only, by index · D-015 POSIX scripts · D-016 results outside repo · D-018 jobs run as student3 · D-020 interpretation of implicit probe · D-021 directory rule vs. job identity · D-022 wrapper explained + recommended result route · D-023 sanitise audit file before committing.

## 10. Current phase
**Phase E/F boundary:** implementation built and functionally smoke-tested on the cluster; waiting for access to job 33090 measurements before analysis and before job 03.

## 11. Exact next steps
1. Student approves D-022: jobs write results to `/home/student4/.pbs_route/output/odp_results/<name>_<JOBID>/` (umask 022), student4 copies them into `BT2024105/<repo>/results/`.
2. Then either re-run job 02 once (~2.5 min, 2 nodes) or approve the one-time 33090 copy job.
3. Analyse with collect.py/plot.py → results report → job 03 → final report.

## 12. PBS jobs and logs
| Job | Script | Outcome |
|---|---|---|
| (earlier) | system audit | output `/home/student4/.pbs_route/output/student4_20261125_183319_194567160.out` (not in project) |
| 32978 | 02 | failed: helper not found (working dir) → D-014 |
| 32981 | 02 | failed: process substitution in sh mode → D-015 |
| 32984 | 02 | failed: Permission denied writing repo → D-016 |
| 33086 | 02 | failed: `pbsdsh -h` unsupported → D-017; revealed job identity student3 |
| **33090** | 02 | **completed**; log `/home/student4/.pbs_route/output/student4_20261128_071248_528175897.out`; per-run files `/home/student3/odp_results/verbs_33090` (inaccessible) |

## 13. Do NOT repeat
- Do not re-run job 02 just to see results again (only if D-021 makes 33090 data unobtainable).
- Do not use `pbsdsh -h`, bash-only syntax in job scripts, SSH, chmod/chown/sudo, `qsub -v` (unverified), or writes into the repository from jobs.
- Do not claim full reproduction or label arena/accepted-implicit results as vendor-supported implicit ODP.

## 14. Reproduce the current working state
```
# cluster terminal, inside /home/student4/BT2024105 only
cd /home/student4/BT2024105/Designing_Registration_Caching_Free_High-Performance_MPI_Library_with_Implicit_On-Demand_Paging_ODP_
git pull                      # expect commit 5303d0f or later
qsub cluster_scripts/02_verbs_experiments.pbs     # ~2.5 min observed (job 33090), 2 nodes x 20 cores
```
Output goes to `~/.pbs_route/output/student4_<timestamp>.out` (path printed by the wrapper on stderr).
Job prints `RESULTS FOLDER = …`, node file, `remote launcher : pbsdsh -n …`, then the 8 steps.
