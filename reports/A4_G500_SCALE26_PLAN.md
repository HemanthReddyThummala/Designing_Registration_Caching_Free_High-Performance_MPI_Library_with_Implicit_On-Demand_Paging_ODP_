# A4 plan — Graph500 SCALE 26 at 128 ranks (prepared, NOT submitted)

_2026-12-10, D-051. Scripts `cluster_scripts/36_g500_s26_calib.pbs` (calibration) and `cluster_scripts/37_g500_s26_measure.pbs` (final measurement). Nothing here is submitted; each job needs its own explicit approval. Supersedes the drafts 26/26b/27/27b (marked, do not submit)._

## What the paper measures
Fig. 12 (Graph500, 128 and 256 processes, SCALE 26, edge factor 16) and Fig. 13 (pinned memory). The paper gives no numeric Graph500 times, so the comparison is qualitative (ordering and the pinned-memory pattern). 256 processes is blocked (160 cores). Graph500 at 128 ranks, SCALE 26, is the only size that matches the paper.

## What existing results tell us (verified)
| Job | Setup | Used for |
|---|---|---|
| 35303 | SCALE 22/24, 64 ranks (4×16), 31/31 validated | per-run time: SCALE 24 Pin-down 4.9 min, Explicit 4.9, Basic 5.6, Optimal 6.8 (ratios 1.00 / 0.99 / 1.14 / 1.37); SCALE 22 Pin-down 2.0 min, so 4× the edges cost 2.5× the time |
| 35323, 35357 | same, pf0 variant, 2 + 18 runs, all validated | confirm the per-run time (4.7–5 min Pin-down at SCALE 24) and the launch method |
| 35302 | NPB class B, 64 ranks | allocation, libmpi, launch at scale |
Settings reused unchanged: `MV2_USE_SHMEM_COLL=0` (D-036), eager threshold 16 KB (D-032), `MV2_USE_SRQ=0`, `MV2_USE_RDMA_FAST_PATH=0`, zero-copy collectives off, `MV2_ODP_STATS=1`, default MVAPICH2 binding, Graph500 3.0.0 `graph500_reference_bfs` (md5 `54a8f4da3173246987d160eba79c8993`), 64 BFS roots, built-in validation of every BFS tree. The binary is not OpenMP (no libgomp); the inherited `OMP_NUM_THREADS=20` only triggers MVAPICH2's warning, exactly as in the earlier Graph500 jobs, and is recorded.

## Safeguards reused from A2/A3 (same code, tested)
Allocation 19+19+18×5 on compute00–06 from `PBS_NODEFILE` (compute07 never); `place=scatter:excl`; libmpi md5 `576b17f3…`; patch/commit provenance; inherited-environment guard (stops on MVAPICH2 binding variables and `LD_PRELOAD`); node facts including `Cpus_allowed_list`, `Mems_allowed_list`, cpuset; the Graph500 binary must resolve the validated libmpi on every node; 128 × `hostname`; 128 × `osu_init`; `mpi_rank_map` per scheme (binding, physical-core sharing, library, data). First failure stops the job; no retries; timeouts bound every step; no core files; writes only into its results folder.
**New in A4:** the Graph500 binary md5 is checked; every node must report `MemAvailable` ≥ 100 GB; ≥ 5 GB free disk under the results folder (`/home` is 100 % full with 129 GB free); per-run acceptance (below).

## Calibration (job 36), the smallest valid one
- **One** Pin-down run at the real size (SCALE 26, edge factor 16, 128 ranks, all 64 BFS roots, full validation). A smaller graph cannot establish SCALE 26 memory or run time.
- Per-rank peak resident memory from a `/usr/bin/time` wrapper (GNU time 1.7 checked against a 400 MB allocation: 416 MB reported, no scale error). The wrapper is used only in calibration; the measurement job launches the program directly.
- Outputs: `calib_memory.txt` (per-node sum and per-rank maximum), `calib_time.txt` (run time and the suggested walltime and per-run timeout for job 37), `calib_verdict.txt` (**GO** or **NO_GO**: NO_GO if any node's summed peak RSS exceeds **48 GB**, 38 % of 125 GB).
- Time: gates 3–5 min + run 10–20 min; walltime **1 h**, run timeout 2 400 s. Memory estimate 40–60 GB in total (6–9 GB per node; `SCALE_128_FEASIBILITY.md`), so the limit leaves ≥ 5× headroom.
- **Calibration results are not final results.** They are not entered in the comparison tables; the Pin-down run may be quoted only as a separate consistency check.
- Not calibrated: Basic and Optimal at SCALE 26. Reason: the smallest valid calibration is the baseline scheme; the other schemes are 1.0–1.4× Pin-down at SCALE 24 and use no additional pinned memory. The risk is handled by the measurement job's order (Optimal last), its per-run timeout and its stop rule. Optional extension if you want it: a second calibration run with Optimal (+ 15–25 min).

## Final measurement (job 37)
- The four paper schemes (Pin-down, Explicit-ODP, Implicit-ODP-Basic, Implicit-ODP-Optimal) in paper settings; no diagnostic variants. Order `pin explicit basic optimal`, so a failure in the slowest scheme leaves the others complete.
- **Repetitions: `REPS=1` by default** (speed priority); the script supports `REPS=3` with the A3 scheme rotation. At SCALE 22/24 the spread was ≤ 5 % (job 35303). Decision for you at approval: 1 repetition (~1 h) or 3 (~3–4.5 h).
- Per-run acceptance: exit 0 within `T_G500` (3 600 s, to be set from the calibration); `SCALE: 26`, `edgefactor: 16`, `NBFS: 64`, `num_mpi_processes: 128`; all 64 BFS trees validated (`Validate time for BFS` ×64, no `Validation failed`); 128 `MV2_ODP_STATS` lines with the scheme's mode on the expected hosts; no prefetch failures; pinned memory summed (Fig. 13).
- **The job refuses to start** unless `CALIB_JOB` is set, the calibration folder has verdict GO, and its libmpi and Graph500 md5 equal the current ones. After the calibration I commit `CALIB_JOB` and the walltime in a separate documentation/script commit (no experimental code changes) and ask for approval.
- Walltime: placeholder 3 h; final value = suggested value in `calib_time.txt` = 1.5 × (5 min + 4.55 × calibration run time), rounded up to 15 min. 4.55 is the sum of the SCALE 24 scheme ratios (1 + 1 + 1.15 + 1.4).
- Estimate, 1 repetition: if the Pin-down run takes 10–20 min, the four schemes take 45–90 min (+ 5 min gates); 3 repetitions 2.5–4.5 h.

## Execution sequence and approvals
1. **A2** (resubmit or skip, your decision; job 35505 was deleted from the queue on 2026-12-10 02:20 by `student3@master.local` without running).
2. **A3** — approval 1.
3. **A4 calibration (job 36)** — approval 2: "Submit cluster_scripts/36_g500_s26_calib.pbs exactly once from commit `<hash>`". I report verdict, memory, time.
4. **A4 measurement (job 37)** — approval 3, after I commit `CALIB_JOB`, walltime and REPS: "Submit cluster_scripts/37_g500_s26_measure.pbs exactly once from commit `<hash>` with REPS = 1 (or 3)".
One job at a time; I never submit without the explicit approval for that job.

## Risks
1. **Queue wait:** 7 whole nodes; two more waits (36 and 37) after A2/A3. This is the largest uncertainty.
2. **Memory:** low (estimate 6–9 GB per node of 125 GB); measured by the calibration; NO_GO stops the plan.
3. **Run time:** 10–20 min per Pin-down run is an extrapolation (SCALE 22→24 scaled 2.5× for 4× the edges); the calibration measures it. Optimal/Basic may be 1.4× Pin-down or worse; the per-run timeout bounds this.
4. **Basic/Optimal at SCALE 26 not calibrated** (above). Graph construction with faults/invalidations was 9.8 s vs 3.5 s at SCALE 24 and grows with graph size.
5. **Disk:** `/home` 100 % full; outputs are < 1 MB per run (checked against the 31-run folder); gate ≥ 5 GB free.
6. **Scripts not yet run on the cluster.** The shared gate code is the A3 code; the new parts (Graph500 check, peak-RSS wrapper, resource gates, calibration verdict) were tested offline on the real SCALE 24 outputs and synthetic data. `sh -n` and `bash --posix -n` pass.
7. **Variation:** with 1 repetition the result has no spread; Graph500 spread at SCALE 22/24 was ≤ 5 % (Explicit SCALE 22 up to 14 %).
