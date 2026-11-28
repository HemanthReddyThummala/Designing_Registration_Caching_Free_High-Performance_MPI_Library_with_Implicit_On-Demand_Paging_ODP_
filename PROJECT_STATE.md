# PROJECT STATE

_Last updated: 2026-11-28 (assistant) — static code review done, 10 fixes applied (see PROGRESS_LOG)_

## Reproduction objective
Reproduce (functionally, and as faithfully as our hardware allows) the HiPC 2017 paper
**"Designing Registration Caching Free High-Performance MPI Library with Implicit On-Demand Paging (ODP) of InfiniBand"** (Li, Lu, Subramoni, Panda — OSU).

## Chosen implementation strategy (D-005)
**Option D — standalone experimental reproduction, built from tested public code patterns:**
1. `src/verbs_pingpong.c` — verbs-level experiments of paper Section III (Figs. 4, 5, 6) + registration cost.
2. `src/proto_bench.c` — the paper's four MPI-level schemes (Pin-down, Explicit-ODP, Implicit-ODP-Basic,
   Implicit-ODP-Optimal) implemented as a small two-process messaging layer, with OSU-style latency/bandwidth
   (Fig. 11) and pinned-memory accounting (Fig. 13).
3. If implicit ODP is unavailable on Connect-IB, the "address-space key" is replaced by a documented
   substitute (one explicit-ODP registration of a large arena at init) — see D-006.

**Not reproducible with this strategy:** application results (NPB, AWP-ODC, Graph500 — Fig. 12) because they
need a full MPI library. Clearly a limitation (D-008).

## Existing code discovered (details in DECISIONS.md D-004)
| Source | Useful for | Implicit ODP? |
|---|---|---|
| Paper's own code | — | **not public** (no repo found) |
| MVAPICH2-X (`MV2_USE_ODP`) | binary-only, closed | unknown (VERIFIED: closed source) |
| UCX 1.5/1.6 `ib_md.c` / `ib_device.c` | exact MLNX_OFED exp-verbs ODP calls (reg, implicit, prefetch, caps) | yes, but **refuses Connect-IB** (needs FW ≥ 12.21) — VERIFIED from source |
| rdma-core `rc_pingpong.c` | verbs ping-pong structure, `-o/-O/-P` ODP options | yes, but upstream API, not MLNX_OFED 4.3 |
| perftest `ib_send_lat --odp` | independent cross-check (explicit ODP only) | no |

## Cluster capabilities known
Legend: ✅ VERIFIED (saved output in project) · 🟡 REPORTED (by student, evidence file not in project) · 🔵 ASSUMED · ❓ NOT TESTED

| Item | Value | Status |
|---|---|---|
| Compute nodes | 8 (compute00 – compute07) | 🟡 REPORTED |
| Batch system | **PBS/Torque**, queue `workq` | 🟡 REPORTED (student, 2026-11-27) |
| Queue limits | — | ❓ (01_odp_audit §9) |
| Working directory | `/home/student4/BT2024105` | 🟡 REPORTED |
| /home shared between login and compute nodes | needed by the jobs | 🔵 ASSUMED |
| Remote start of a process on 2nd node — **`pbsdsh` only, no SSH** | needed by the jobs | ❓ (tested automatically by job 02; job stops if it fails) |
| GitHub repository | https://github.com/HemanthReddyThummala/Designing_Registration_Caching_Free_High-Performance_MPI_Library_with_Implicit_On-Demand_Paging_ODP_.git | 🟡 REPORTED (student, 2026-11-28) |
| Clone location on cluster | `/home/student4/BT2024105/Designing_Registration_Caching_Free_High-Performance_MPI_Library_with_Implicit_On-Demand_Paging_ODP_` | 🔵 ASSUMED (default `git clone` folder name) |
| OS / kernel | CentOS 7.4.1708 / 3.10.0-693.el7.x86_64 | 🟡 REPORTED |
| CPU / RAM | 2 × Xeon E5-2630 v4 (10 cores each) / ~125 GB | 🟡 REPORTED |
| HCA | Connect-IB MT27600, `mlx5_0`, FW 10.10.5020 | 🟡 REPORTED |
| OFED | MLNX_OFED_LINUX-4.3-1.0.1.0 | 🟡 REPORTED |
| Link | 4X 10 Gb/s (SDR, ~1 GB/s) | 🟡 REPORTED |
| Explicit ODP (`ODP_SUPPORT`, RC send/recv/write/read) | present | 🟡 REPORTED |
| **Implicit ODP** (`ODP_SUPPORT_IMPLICIT`) | not listed by ibv_devinfo; UCX code also excludes FW < 12.21 | 🟡 REPORTED + 🔵 **likely unavailable** |
| ODP verbs API in headers / implicit registration works | — | ❓ (01_odp_audit, and job 02 step 1) |
| Locked-memory limit | — | ❓ (job 02 records it) |

## Current implementation status
| Component | File | Status |
|---|---|---|
| Static code review | all files | done 2026-11-28; fixes applied |
| Common verbs/ODP layer | `src/odp_common.[ch]` | written + reviewed, **NOT TESTED** (no compile possible locally) |
| Verbs experiments | `src/verbs_pingpong.c` | written, **NOT TESTED** |
| Four MPI-level schemes + OSU-style tests | `src/proto_bench.c` | written, **NOT TESTED** |
| Build script (auto-detects ODP API) | `build.sh` | written, NOT TESTED |
| Job: implicit-ODP audit | `cluster_scripts/01_odp_audit.pbs` | fixed for Torque; status of earlier submission unknown |
| Job: first experiments (verbs + smoke test) | `cluster_scripts/02_verbs_experiments.pbs` | ready to submit |
| Job: MPI-level experiments | `cluster_scripts/03_mpi_level_experiments.pbs` | ready (run after 02 passes) |
| Launcher helper | `cluster_scripts/lib_pair.sh` | written |
| Result collection | `analysis/collect.py` (py2/py3) | written |
| Figures + paper comparison | `analysis/plot.py`, `analysis/paper_values.csv` | written |

## Completed experiments
None yet. **No measurements exist.**

## Pending work
- [ ] Student: push, pull on cluster, submit job 02, send back `$HOME/odp_results/verbs_<JOBID>/job_log.txt` (or the Torque output file if the job stops early).
- [ ] Fix any compile/runtime problems reported by job 02.
- [ ] Run job 03 (MPI-level schemes).
- [ ] Run collect.py + plot.py, compare with paper, write final report.
- [ ] (optional) copy `system_audit_output.txt` and `odp_audit_<JOBID>.txt` into the project as evidence.

## Current blockers
- Implicit ODP availability on Connect-IB (answer comes from job 02 step 1 or the audit job).
- Code has never been compiled (Windows laptop has no InfiniBand headers; local execution not allowed).

## Exact next action
Student: commit + push the new files, then on the cluster login node:
```
cd /home/student4/BT2024105
git clone https://github.com/HemanthReddyThummala/Designing_Registration_Caching_Free_High-Performance_MPI_Library_with_Implicit_On-Demand_Paging_ODP_.git
cd Designing_Registration_Caching_Free_High-Performance_MPI_Library_with_Implicit_On-Demand_Paging_ODP_
qsub -v REPO_DIR=$PWD cluster_scripts/02_verbs_experiments.pbs
```
(if already cloned: `cd` into that folder, `git pull`, then the `qsub -v ...` line), then send back `$HOME/odp_results/verbs_<JOBID>/job_log.txt`
(if the job stops before creating the results folder, send the Torque output file `odp_verbs.o<JOBID>` instead).
**Job 32978 failed before compilation** (helper script not found — working-directory problem, fixed in D-014; needs re-run)
**Job 32981 failed in lib_pair.sh** (repository found OK; bash-only syntax rejected by the sh-mode job shell — fixed in D-015; needs re-run)
**Job 32984 failed: Permission denied creating `results/` inside the repository** (job started in `/home/student3` — identity/HOME of the job under investigation). Fixed in D-016: **results now go to `$HOME/odp_results/<name>_<JOBID>/`** (exact path printed as `RESULTS FOLDER = ...` in the job output), never into the repository.

### Where results are (from now on)
- Verbs job: `$HOME/odp_results/verbs_<JOBID>/` — contains `job_log.txt`, `bin/` (+ `build.log`), all `*.server.txt` / `*.client.txt`.
- MPI-level job: `$HOME/odp_results/mpi_<JOBID>/`.
- `$HOME` here means the HOME of the PBS job (printed in the job output). **✅ Job 33086 showed jobs run as `student3`, so results are in `/home/student3/odp_results/<name>_<JOBID>/`.** Whether the student4 login can read them is still open (D-018).

**Job 33086 failed at the pbsdsh shared-storage test** (`pbsdsh: invalid option -- 'h'`). Fixed in D-017: node B is now reached with `pbsdsh -n <index> -s -- ...`, index taken from `$PBS_NODEFILE` and verified by the launch test. Needs re-run.
(and `$HOME/odp_results/verbs_<JOBID>/bin/build.log` if the build failed).
Programs are built per job into `$HOME/odp_results/<name>_<JOBID>/bin/` (no shared `bin/`, nothing written into the repository).
