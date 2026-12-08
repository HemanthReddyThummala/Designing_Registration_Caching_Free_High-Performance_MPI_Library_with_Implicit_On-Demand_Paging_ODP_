# Job 35312 — Graph500 `optimal_pf0_rnr1_mpl_mma` (approved follow-up): **no result, runs hung before MPI start-up completed**

_Script `cluster_scripts/23_graph500_optpf0.pbs` (commit `31a8e9c`), approved by the student 2026-12-07. Same workload and settings as job 21 (35303): Graph500 3.0.0, SCALE 22 and 24, edge factor 16, 64 ranks = 4 whole nodes × 16, `MV2_USE_SHMEM_COLL=0`, 16 KB eager. 1 repetition, walltime 25 min. Raw files: cluster `odp_results/g500pf0_35312/`, local `results/g500pf0_35312/` (including `pbs_job_output.txt`)._

## What happened
| run | start (compute clock) | outcome |
|---|---|---|
| SCALE 22 | 21:04:40 | no output for 15 min → killed by the runner's timeout (exit 124) |
| SCALE 24 | 21:19:40 | no output → job ended by the 25 min walltime |

- **No performance result exists for `optimal_pf0_rnr1_mpl_mma` on Graph500.** Nothing from this job enters any table.
- The paper-settings and tuned results of job 35303 are unchanged.

## Where the runs stopped (evidence)
- **No rank started up.** In every working implicit-mode run (Basic and Optimal; Pin-down and Explicit-ODP do not print it), each of the 64 ranks prints `MV2_ODP: implicit key on HCA 0 created …` to stderr during `MPI_Init`. stderr is unbuffered and goes into the same per-run file. This happened in all 35303 runs, for example `g500_s22_e16_optimal_pf3_rnr1_mpl_mma_r1.txt`, lines 1–64.
- **Here both per-run files contain only the launcher's messages after the kill**: `HYDU_sock_write … Bad file descriptor`, `unable to send signal downstream`.
- **So no rank reached that point of `MPI_Init`.** The processes hung during launch or early MPI start-up (the PMI exchange, which needs every rank on every node), before any ODP or rendezvous code ran.
- **The variant cannot have caused it.**
  - The only new setting, `MV2_ODP_ZSR_PREFETCH=0`, is read in `mv2_zsr_init()`, later in `MPI_Init` than the line that was never printed.
  - The other settings in the name (`rnr1`, `mpl`, `mma`) were used successfully in job 35303 (`basic_rnr1_mpl_mma`, `optimal_pf3_rnr1_mpl_mma`).
- **What did change: the nodes.**
  - PBS placed the job on **compute00, 05, 06, 07**.
  - compute06 and compute07 had **never** run our MPI library before. Every earlier job of ours used compute00–05 (job logs of 35252–35303).
  - PBS showed nothing abnormal for these nodes (`pbsnodes`: free, 125 GB, no comment).
- **Context:** another project sharing the account had a job ending on compute01–04 when ours started; its queued jobs are host-pinned to other nodes. It does not use our MPI installation.

## Update 2026-12-07: cause found (job 35313)
- The start-up check of compute04–07 showed that **PBS cannot start tasks on compute07** (`error 15010 on spawn`, 6 of 6 attempts).
- Every MPI run that includes compute07 hangs before any rank starts. A run without it (compute04 ↔ compute06) passed.
- Job 35312 ran on compute00/05/06/**07**, so its hang is explained by compute07, not by the variant (`JOB_35313_STARTUP_CHECK.md`).

## Update 2026-12-08: answered by job 35323
- The same script, pinned to compute00–03, ran normally: both runs validated. No-prefetch Optimal was 0.97× (SCALE 22) and 0.94× (SCALE 24) of Pin-down, 1 repetition (`JOB_35323_35324_PF0_LEAN.md`).

## Verdict (written before job 35313)
- **Status: inconclusive (infrastructure).** The run failed before the experiment started, so it says nothing about the prefetch question.
- **Most likely cause:** process launch or MPI start-up across compute06/07. It is **not proven**, because we cannot log into compute nodes, and the job captured no stack traces.
- **Consequence for the 128-process plans:** every 8-node job needs compute06/07. A short launch check of compute04–07 should come before any of them (`EXECUTION_PLANS_128_256.md`).

## Proposed next steps (each needs approval; nothing submitted)
1. **Repeat the approved experiment on known-good nodes.**
   - Same script, pinned to compute00–03 (the nodes of job 35303), ~10 min.
   - This answers the original question (does removing the per-message prefetch help Optimal on Graph500?) under the same node set as the comparison data.
2. **Node launch check of compute04–07**, ~3 min, 4 nodes:
   - a 64-rank `MPI_Init`/`MPI_Finalize` test with our library (Pin-down mode);
   - then a 2-rank `mpi_odp_check` between compute00 and each of 06/07;
   - with `pstack` stacks taken if anything is still running after 60 s, as in diagnosis job 17.
