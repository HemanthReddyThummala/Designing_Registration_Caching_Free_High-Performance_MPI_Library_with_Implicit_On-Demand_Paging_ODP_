# Job 35313 — start-up check of compute04–07 (approved 2026-12-07)

_Script `cluster_scripts/29_startup_check_n0407.pbs` (commit `8a5a874`), host-pinned to compute04, 05, 06, 07, whole nodes. The cluster had no other running jobs at submission. Raw files: cluster `odp_results/startup0407_35313/`, local `results/startup0407_35313/` (including `pbs_job_output.txt`)._

## Result: **compute07 fails; compute04 and compute06 pass; compute05 not separately tested in this job**

| step | nodes | result |
|---|---|---|
| A node facts via `pbsdsh` | 04, 05, 06 | exit 0, but the remote output was not returned to the script (see limitations) |
| | **07** | **`error 15010 on spawn`**: PBS could not start a task on compute07 |
| B `osu_hello`, 4 ranks | 04–07 | **hung**: no output from any rank, ended by the 180 s timeout (exit 124) |
| C `osu_init`, 64 ranks, Pin-down | 04–07 | **hung**, same |
| D `osu_init`, 64 ranks, environment of job 35312 | 04–07 | **hung**, same |
| E data check, 2 ranks, Optimal (paper settings) | **04 ↔ 06** | **PASS**: started in 2 s, both ranks printed their start-up lines, ZSR enabled, `MPI_ODP_CHECK errors=0 PASS` (1 B – 4 MB) |
| | 05 ↔ **07** | **hung** |
| | 06 ↔ **07** | **hung** |

- **Every stack-capture attempt** (via `pbsdsh` on all four nodes) also printed `error 15010 on spawn` for compute07.
- **In total, compute07 refused task spawns 6 of 6 times** between 22:25 and 22:40 (compute clock).

## Interpretation
- **compute07 is the problem.** The MPI launcher (`mpiexec -launcher pbs`) starts its per-node proxies through the same PBS task-spawn interface (TM) as `pbsdsh`. When the spawn on compute07 fails, mpiexec waits forever for that proxy, and no rank anywhere gets past start-up.
  - This fits every observation: all runs that include compute07 hung, and the one that excludes it passed.
- **Job 35312 is explained the same way.** It ran on compute00/05/06/07, and its runs hung before any rank printed its start-up line.
  - Its failure was caused by **compute07**, not by the "no prefetch" variant.
  - Its question (does removing the prefetch help Optimal?) is still unanswered; job 23b on compute00–03 addresses it.
- **compute06 works.** It started, ran the full data check with Optimal and passed.
- **compute05** was only paired with compute07 here. It ran our MPI successfully before: job 35259 (compute00 + 05) and job 35263 (compute02–05).
- **What error 15010 means internally is not known to us.** It is a PBS-side error, and we have no access to the PBS MOM logs on compute07. PBS still lists compute07 as `free` and schedules jobs onto it.
- **Fixing it is a system/administrator task.** We must not change system configuration, so we report it and work around it.

## Consequences
- **8-node (whole-cluster) jobs cannot run** while compute07 refuses spawns. Plans 24–27 (128 ranks on 8 × 16) are **blocked** in their current form.
- **Possible alternatives (not submitted; each needs approval):**
  - **128 ranks on 7 nodes** (compute00–06), with 18–19 ranks per node (≤ 20 physical cores). That is 2–3 more ranks per node than in our 64-rank runs, a documented difference.
  - **Ask the cluster administrator** to check the PBS MOM on compute07, then repeat this check.
- **Every job that is not host-pinned should exclude compute07**, otherwise PBS may place it there and the job hangs, as 35312 did.

## Limitations of this check
- `pbsdsh -s` did not return the remote tasks' standard output to the job script, even for the local node. So:
  - the planned node facts (kernel, OFED, HCA state, ODP capabilities) were **not captured**;
  - the stack files contain only the compute07 spawn error, and "processes found: 0" in the log is **not** evidence that no processes existed.
- A future check would have to write node facts to files in the results folder from each remote task, instead of to standard output.
