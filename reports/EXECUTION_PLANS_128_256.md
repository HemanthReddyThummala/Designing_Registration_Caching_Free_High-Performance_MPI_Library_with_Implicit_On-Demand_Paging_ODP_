# Execution plans: Graph500 SCALE 26 (128 / 256 processes) and NPB at 128 processes

_Prepared 2026-12-07 for the student's review. **Nothing here is submitted.** Each job needs explicit approval. Background figures: `SCALE_128_FEASIBILITY.md`. Job scripts are prepared under `cluster_scripts/24_…`–`27_…` so they can be reviewed before submission._

## Status 2026-12-08: **superseded by the 7-node plan**
- The 8-node scripts 24–27 must not be submitted (compute07, D-038).
- Their 7-node replacements 24b–27b (128 ranks on compute00–06, 19/19/18/18/18/18/18 per node, start-up/placement gate) are in `EXECUTION_PLAN_2026-12-08.md` §3 (D-040).
- Memory and run-time reasoning below still applies.

## Status 2026-12-07 (job 35313): **8-node plans blocked**
- The start-up check found that PBS cannot spawn tasks on **compute07**. All 8-node jobs below are blocked in their current form (`JOB_35313_STARTUP_CHECK.md`, D-038).
- **Alternative needing approval:** 128 ranks on compute00–06 (7 nodes, 18–19 ranks per node), or wait for an administrator fix and a repeated check.

## Prerequisite added 2026-12-07 (job 35312)
- Job 35312 hung before MPI start-up on compute00/05/06/07 (`JOB_35312_GRAPH500_PF0.md`). compute06 and compute07 had never run our MPI library.
- Every job below uses all 8 nodes, so a **node launch check of compute04–07** comes first:
  - ~3 min, 4 nodes;
  - a 64-rank start-up/finalize test with our library;
  - a 2-rank data check between compute00 and each of compute06/07.
- This check also needs approval. If it fails, the 8-node plans cannot run until the cause is found.

## Common rules for every job below
- **Placement:** whole nodes only (`place=scatter:excl`). 16 ranks per node, the same density as all our 64-rank results.
- **No overlap with our own jobs:** each job runs alone, one at a time.
- **Other users:** other users' jobs (including the second project that shares the student4 account) may run on the remaining nodes. That is recorded in the job log, since jobs on other nodes share the switch. A whole-cluster job waits in the queue until all 8 nodes are free, so it never pre-empts anyone. While it runs, it blocks every other user.
- **Correctness first:** every run is checked by the application's own check (NPB verification; Graph500 validation of all 64 BFS trees). Validation is never skipped (`SKIP_VALIDATION` is not set). A run that fails the check is not used for timing.
- **Variants:** paper-settings schemes (pin, explicit, basic, optimal) and our tuned variants are separate named configurations, reported in separate table columns.
- **Raw data:**
  - all per-run files and the PBS output are kept in `odp_results/<name>_<JOBID>/` and copied to `results/`;
  - runs ended by walltime are kept and marked, not deleted.

---

## Plan 2 — Graph500 SCALE 26 (paper: SCALE 26, edge factor 16, 128 and 256 processes)

### 2.1 Can the cluster run it?

| | 128 processes | 256 processes |
|---|---|---|
| Cores needed (1 rank per core) | 128 → 8 nodes × 16 | 256 → 8 nodes × 32 |
| Physical cores available | 160 | 160 |
| Verdict | **feasible** (whole cluster) | **not feasible faithfully** |

**Why 256 is not feasible.**
- 256 ranks would put 32 ranks on 20 physical cores per node: 1.6× oversubscription, relying on hyper-threads, which PBS shows on only 3 of the 8 nodes.
- Busy-polling MPI ranks sharing cores gives timings that say nothing about registration schemes. The paper ran 256 processes on 16 nodes (16 per node).
- We therefore do **not** propose a 256-process run. Fig. 12b stays **BL** (blocked: 160 cores).

### 2.2 Memory (SCALE 26, edge factor 16)
- **Graph:** 2^26 = 67 M vertices and 16 × 2^26 = 1.07 × 10⁹ edges.
- **Edge list:** at 16 bytes per edge (two 64-bit vertex ids), the generated list is ≈ 17 GB in total.
- **Distributed graph and buffers:** the CSR graph (≈ 2 × 1.07 × 10⁹ adjacency entries × 8 B ≈ 17 GB plus row arrays) and the validation buffers come on top.
- **Upper bound:** ≈ 40–50 GB in total, ≈ 5–6 GB per node on 8 nodes (≈ 0.4 GB per rank). Each node has 125 GB. **Memory is not a constraint.** These figures are estimates; the margin (> 20×) is large enough that no separate measurement is planned.

### 2.3 Run time (estimate from job 35303, 64 ranks)
- **Measured at 64 ranks** (Pin-down, wall time per run including generation, construction, 64 BFS and validation):
  - SCALE 22: 2.0 min;
  - SCALE 24: 4.9 min.
- **Extrapolated to SCALE 26:** ≈ 12–20 min per run at 64 ranks. At 128 ranks the per-rank work halves and communication grows; assume **≈ 8–15 min per run**.
- **Implicit schemes:** Basic/Optimal took 1.2–1.5× longer BFS and 2.5× longer construction in job 35303 (paper settings), so ≈ 12–25 min per run.

### 2.4 Jobs

| Job | Content | Runs | Est. time | Walltime | Nodes |
|---|---|---|---|---|---|
| **26** calibration + correctness | SCALE 26, 128 ranks, **pin only**, 1 run; checks validation at this size and records the run time | 1 | 10–20 min | 45 min | 8 (whole cluster) |
| **27** measurement | SCALE 26, 128 ranks: pin, explicit, basic, optimal (paper settings) + basic_rnr1_mpl_mma, optimal_pf0_rnr1_mpl_mma or optimal_pf3_rnr1_mpl_mma (chosen from job 35312's result); **1 repetition** | 6 | 1.3–2 h | 2 h 30 min | 8 (whole cluster) |

- **Total:** 2 jobs, about 1.5–2.5 h of whole-cluster time.
- **Why only 1 repetition:** the spread between repetitions at SCALE 22/24 was ≤ 5 % (job 35303). A second repetition can follow later if the first shows a borderline difference.
- **Order:** job 27 is only proposed for submission after job 26 succeeds, and its walltime will be set from job 26's measured time.
- **Comparability:** this is the paper's workload (SCALE 26, edge factor 16) and process count (128). Hardware and MPI version differ, so only ratios to Pin-down are compared. The paper reports Graph500 only in a figure, without numbers in the text.

---

## Plan 3 — NPB class B at 128 processes (paper Fig. 12a / 13a)

### 3.1 Resource allocation
- **Placement:** `select=8:ncpus=20:mpiprocs=20`, `place=scatter:excl`, `mpiexec -np 128 -ppn 16`. That is 16 ranks on each of compute00–07, with 4 cores per node left idle, exactly as in our 64-rank runs (4 nodes × 16).
- **Benchmarks:** CG, EP, FT, IS, MG, LU, class B, the paper's set at 128. SP is not run, because it needs a square process count and the paper has no SP value at 128 either. BT is not in the paper.
- **Binaries:** the existing `npb/bin/*.B.x` and `*.A.x`; the process count is chosen at run time, so no rebuild.
- **Memory:** class B ≤ ~1 GB per rank. Pin-down pinned memory ≤ ~75 MB per rank (FT, job 35302).
- **Connections:** ≤ 127 MVAPICH2 RC connections plus ≤ 127 Optimal (second-QP) connections per rank, so ≤ ~4 100 QPs per node. That is within Connect-IB limits.

### 3.2 Jobs

| Job | Content | Runs | Est. time | Walltime | Nodes |
|---|---|---|---|---|---|
| **24** smoke / correctness | class A, 128 ranks, CG EP FT IS LU MG × 4 paper schemes, 1 rep; first ever 8-node run, so it also checks every node's HCA | 24 | 8–12 min | 30 min | 8 |
| **25** measurement | class B, 128 ranks, CG EP FT IS MG LU × 7 variants (same set as job 35302) × 3 reps | 126 | 30–50 min | 1 h 30 min | 8 |

- **Basis for the estimate:** job 35302 (64 ranks, identical variant set and run count) took 41 min.
- **Total:** 2 jobs, about 45–60 min of whole-cluster time.
- **Order:** job 25 is only proposed after every run of job 24 verifies.
- **Comparison with the paper:** the paper gives exact 128-process LU times (Pin-down 12.59 s, Explicit 12.6 s, Basic 87.79 s, Optimal 12.59 s), so for LU the ratios are directly comparable (Basic/Pin = 6.97, Optimal/Pin = 1.00). Other benchmarks are compared using ratios to Pin-down only, as the paper gives them only in a figure.

---

## Suggested order (if all approved)
1. **24:** NPB 128 smoke.
2. **25:** NPB 128 class B.
3. **26:** Graph500 SCALE 26 calibration.
4. **27:** Graph500 SCALE 26 measurement.

Total whole-cluster time ≈ 2.5–3.5 h, spread over separate jobs. Each job waits until the cluster is free.
