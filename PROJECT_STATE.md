# PROJECT STATE

_Last updated: 2026-12-01 (assistant) — after reading job 33090's PBS output file and investigating the qsub wrapper. Main status record (history: PROGRESS_LOG.md, reasons: DECISIONS.md, consolidated context: CHATGPT_HANDOVER.md)._

## Reproduction objective
Reproduce and evaluate, as faithfully as our cluster allows, the HiPC 2017 paper
**"Designing Registration Caching Free High-Performance MPI Library with Implicit On-Demand Paging (ODP) of InfiniBand"** (M. Li, X. Lu, H. Subramoni, D. K. Panda — OSU, DOI 10.1109/HiPC.2017.00017).

**Scope honesty:** a standalone **verbs-level** study plus a **custom two-process messaging prototype** implementing the paper's four point-to-point schemes. Not the authors' modified MVAPICH2, not a complete MPI library. Application results (paper Fig. 12) are out of scope (D-008).

## Chosen implementation strategy (D-005)
1. `src/verbs_pingpong.c` — verbs-level experiments (paper Figs. 4–6), registration cost, capability probe.
2. `src/proto_bench.c` — Pin-down, Explicit-ODP, Implicit-ODP-Basic, Implicit-ODP-Optimal as a 2-process messaging layer; OSU-style latency/bandwidth (Fig. 11); pinned-memory accounting (Fig. 13).
3. Address-space key for Basic/Optimal: implicit ODP registration when the driver accepts it (it does on our nodes, D-020), otherwise explicit-ODP "arena" (D-006). Output lines state `key=implicit|arena`.

## Existing code discovered (DECISIONS.md D-004)
| Source | Useful for | Implicit ODP? |
|---|---|---|
| Paper's own code | — | not public |
| MVAPICH2-X (`MV2_USE_ODP`) | binary-only | unknown |
| UCX 1.5/1.6 | exact MLNX_OFED exp-verbs ODP calls | refuses FW < 12.21 (our FW 10.10) |
| rdma-core `rc_pingpong.c` | ping-pong structure | upstream API |
| perftest | cross-check (`--odp` works on our cluster, job 33090) | explicit only |

## Cluster capabilities known
Legend: ✅ VERIFIED (raw output read by the assistant from the cluster) · 🟢 OBSERVED (relayed by student) · 🔵 ASSUMED · ❓ NOT TESTED

| Item | Value | Status |
|---|---|---|
| Login node | `master.local` (IP kept out of the repository; SSH alias `nhpc`); assistant access via SSH key `~/.ssh/nhpc_key`, user student4 | ✅ 2026-12-01 |
| Batch system | **PBS Professional 14.0.1** (not Torque); queue `workq` enabled/started | ✅ `qstat -Bf` |
| `qsub` used by student4 | **`/home/student4/bin/qsub` = a bash wrapper** (before `/opt/pbs/bin/qsub`) | ✅ read 2026-12-01 |
| Wrapper behaviour | copies the script to `~/.pbs_route/scripts/student4_<ts>.sh` with `#!/bin/sh`, drops `#PBS -o/-e/-N`, redirects job stdout/stderr to `~/.pbs_route/output/student4_<ts>.out/.err` (made world-readable), submits via `ssh student3@localhost qsub …`, logs to `~/.pbs_route/audit.log` | ✅ |
| Consequences | jobs run as **student3** (HOME `/home/student3`); `PBS_O_WORKDIR=/home/student4/.pbs_route/scripts`; job shell = `/bin/sh`; **only `qsub <script>` is accepted — `qsub -v` never worked** | ✅ |
| `~/.pbs_route/output` | `drwxrwxrwx`, owned by student4; job files appear there owned by student3, readable by student4 | ✅ |
| Repository writable by jobs | no (job 32984) | 🟢 |
| `/home/student3` readable by student4 | no — and must not be accessed (D-021) | 🟢 |
| Direct submission with `/opt/pbs/bin/qsub` as student4 | unknown (queue ACLs not visible to users) | ❓ needs a test job (approval) |
| OS / kernel / OFED | CentOS 7.4.1708 / 3.10.0-693.el7 / MLNX_OFED 4.3-1.0.1.0; libibverbs 41mlnx1-OFED.4.3.0.1.8 | ✅ `system_audit_output.txt` |
| CPU / RAM | 2 × Xeon E5-2630 v4 @ 2.20 GHz, 20 cores / 40 threads, 125 GB | ✅ |
| HCA | Connect-IB MT27600 `mlx5_0`, FW 10.10.5020, port active, 4X 10 Gb/s (SDR), MTU 4096 | ✅ |
| ODP caps | general `ODP_SUPPORT` only (**no IMPLICIT**); RC send/recv/write/read; UD send; **ODP MR max size 256 MB** | ✅ audit + job 33090 probe |
| Implicit ODP registration | accepted on compute00/01 (`PROBE_IMPLICIT_REG=OK`, errno 0) while `implicit_bit=0` | ✅ job 33090 |
| Locked memory | `ulimit -l` unlimited on both nodes | ✅ job 33090 |
| Remote launch | `pbsdsh -n 20 -s --` reached compute01 (nodes=2:ppn=20 → 20 lines per node) | ✅ job 33090 |
| git on cluster | 1.8.3.1 (no `remote get-url`, no `--no-optional-locks`) | ✅ |

## Current implementation status
| Component | File | Status |
|---|---|---|
| Common layer | `src/odp_common.[ch]` | builds + runs on cluster ✅ (job 33090) |
| Verbs experiments | `src/verbs_pingpong.c` | all job-02 steps completed ✅; per-run numbers not yet accessible |
| Four schemes | `src/proto_bench.c` | smoke tests PASS ×4 (quick mode, ≤1 MB) ✅; full runs (job 03) not done |
| Build | `build.sh` | works ✅ (flags: VERBS_EXP, EXP_QUERY, EXP_ATTR_RESERVED, EXP_ODP_IMPLICIT_BIT, EXP_ODP_MAX_SIZE, EXP_REG_MR, EXP_IMPLICIT_MR_SIZE, EXP_PREFETCH, IBV_ACCESS_ON_DEMAND) |
| Job 02 | `cluster_scripts/02_verbs_experiments.pbs` | completed (job 33090, 06:34:45–06:37:07, ~2.5 min) ✅ |
| Job 03 | `cluster_scripts/03_mpi_level_experiments.pbs` | not submitted (needs result-routing fix first) |
| Job 04 export | `cluster_scripts/04_export_results.pbs` | uncommitted, ON HOLD (reads `/home/student3`) |
| Launcher | `cluster_scripts/lib_pair.sh` | works ✅ |
| Analysis | `analysis/collect.py`, `plot.py`, `paper_values.csv` | not yet run on real data |

## Completed experiments
**Job 33090** — data visible in its PBS output file `~/.pbs_route/output/student4_20261128_071248_528175897.out` (13 310 bytes; `.err` empty):
- Registration cost (node A, 5 reps, µs, avg reg / avg dereg): see PROGRESS_LOG 2026-12-01 table. Summary: pinned registration grows with size (16 µs at 16 KB → 6 654 µs at 256 MB); explicit-ODP registration has a ~475–530 µs floor up to 4 MB and grows slowly (1 342 µs at 256 MB); cross-over between 4 MB and 16 MB. One implicit registration: 8.94 µs (single sample).
- Smoke tests (quick mode, sizes ≤ 1 MB, both directions validated): **PASS ×4, 0 errors in 6 291 453 checked bytes per side**. Pinned memory: pin 14.66 MB (accounting) / VmPin 16 636 kB; xodp 10.53 MB pinned + 4.13 MB ODP / VmPin 12 604 kB; basic and optimal (key=implicit) 0 registrations, 0 pinned by our accounting, VmPin 2 324 / 2 460 kB.
- Verbs latency, bandwidth, separate-buffer, RNR sweep, perftest: all runs reported `ok`, **numbers are only in the per-run files** under `/home/student3/odp_results/verbs_33090` (92 files) → not accessible.

## Pending work
1. **Result routing fix** (D-022) — recommended solution awaiting approval.
2. Obtain per-run data (re-run job 02 with new routing, ~2.5 min, or one-time copy of 33090 data — student decision).
3. Analyse (collect.py/plot.py) → results report.
4. Job 03 (Fig. 11/13 protocol comparison) once 02 data is understood.
5. Final report.

## Current blockers
- **B1:** per-run result files live in student3's home. Recommended fix D-022 (results written by the job into the wrapper's own output area `~/.pbs_route/output/odp_results/…`, readable by student4, then copied into BT2024105).
- Sanitisation decision for committing `system_audit_output.txt` and job logs (they contain hostnames, GUIDs, user names).

## Exact next action
Student decides on D-022 (approve the routing change) and on how to get the per-run data (re-run job 02 vs. one-time copy).

## Where results are
- Job 33090 PBS output: `/home/student4/.pbs_route/output/student4_20261128_071248_528175897.out` (readable, outside BT2024105; read once with approval).
- Job 33090 per-run files: `/home/student3/odp_results/verbs_33090/` (not accessible; not to be accessed).
- Future (after D-022): `/home/student4/.pbs_route/output/odp_results/<name>_<JOBID>/` → copied by student4 into `/home/student4/BT2024105/<repo>/results/<name>_<JOBID>/`.
