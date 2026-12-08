# Prefetch micro-benchmark plan (job 32): direct call vs helper-thread prefetch

_Prepared 2026-12-08 after the student approved "planning and implementing the prefetch micro-benchmark, but do not submit it yet". **Not submitted.** It needs the student's explicit approval of this plan. Decision record: D-042._

**Labels used everywhere:**

| name | what it is | status |
|---|---|---|
| `optimal` | Implicit-ODP-Optimal, **paper settings**: blocking prefetch call at the paper's two points ("direct call") | reproduction scheme |
| `optimal_pf0` | no per-message prefetch | named variant |
| `optimal_pf3t` | helper thread with the binding inherited from its rank (as in all earlier `pf3` runs), with instrumentation on | named variant |
| `optimal_pf4sib` | helper bound to the other hardware thread of the rank's own core | **new experimental mode** |
| `optimal_pf4spare` | helper bound to its own unused physical core | **new experimental mode** |
| `pin` | Pin-down | reference |

`pf4` is our experimental realisation of the paper's asynchronous prefetch. **It is never presented as the paper's measured result.**

## 1. What was implemented (code only; no job)
- **`mpi/patches/0002-async-prefetch-helper-placement.patch`**, a new patch on top of `0001`, which is unchanged.
  - **`MV2_ODP_ZSR_PREFETCH=4` (`pf4`):** the queue and helper thread of `pf3`, plus explicit placement:
    - `MV2_ODP_PF_PLACE=sibling`: the helper goes to the other hardware thread of the rank's CPU, read from `/sys/devices/system/cpu/cpu<N>/topology/thread_siblings_list`;
    - `MV2_ODP_PF_PLACE=spare` with `MV2_ODP_PF_CPUS=a,b,…`: the helper of local rank *i* (from hydra's `MV2_COMM_WORLD_LOCAL_RANK`) goes to the *i*-th CPU of the list.
  - **Fail-closed:** the run aborts if any of these hold:
    - the rank is not bound to exactly one CPU;
    - a spare CPU is on another socket, or is a hardware thread of the rank's own core;
    - the list has no entry for the rank;
    - the helper's binding, read back after it is set, is not exactly the target.
    - There is no fallback to the blocking call.
  - **Instrumentation** (always for `pf4`; for `pf3` only with `MV2_ODP_PF_TRACE=1`, so earlier `pf3` behaviour is unchanged when the flag is off):
    - per request: call time and enqueue → done latency (sum and max);
    - failed calls, dropped requests, maximum queue depth;
    - the helper's own CPU time;
    - the bindings read back at helper start (`MV2_ODP_PF_BIND`);
    - a stats line at exit (`MV2_ODP_PF_STATS`).
  - **Drain at `MPI_Finalize`:** the MPI thread waits (up to 5 s) until the helper has executed every queued request, before the device is closed. The stats then show `pending`. This also applies to `pf3` in the new build.
  - **`MV2_ODP_BIND` line at exit** (every scheme, with `MV2_ODP_STATS=1`): the CPU binding of every rank's MPI thread.
- **Separate MPI build:** `/home/student4/BT2024105/mpi_work_pf4/install` (patches 0001 + 0002), built on the login node with the project's build script.
  - The validated install `mpi_work/install`, used for all earlier results, was **not rebuilt or changed**. Its library is still dated 2026-12-07 and contains no `pf4` code.
  - All variants of job 32 use the separate build, so they are compared on equal terms.
- **`mpi/tests/mpi_pairs_check.c`:** a data check for 4 simultaneous pairs, 16 KB – 4 MB, fresh buffers and a window of 8, every byte checked.
- **`analysis/pfbench_analyze.py`:** acceptance checks and statistics (Sec. 5). Tested on synthetic files, including a run with 1 unfinished prefetch and a run with a wrong rank binding. Both were rejected.

## 2. Job script, nodes, ranks
- **Script:** `cluster_scripts/32_pf_microbench.pbs`. Nodes compute00 + compute01, whole nodes, exclusive; compute07 is never used. Walltime 1 h.

| configuration | ranks | per node | benchmarks | sizes |
|---|---|---|---|---|
| **C1 "1x1"** | 2 | 1 | `osu_latency` (1000 iterations, 200 warm-up), `osu_bw` (100 / 10) | 1 B – 4 MB |
| **C2 "4x2"** | 8 | 4 (4 pairs across the network) | `osu_mbw_mr` (50 / 10, window 64), `osu_multi_lat` (200 / 20) | 16 KB – 4 MB |

- Both are low-rank-per-node configurations, so that **every `spare` helper has its own unused physical core**.
- **Repetitions:** 3. Within each repetition all 6 variants run in turn (interleaved), so drift affects all variants alike.

## 3. CPU-binding plan (each node; 2 × 10 cores, CPU *c* and *c*+20 are the two hardware threads of one core, verified at run time from sysfs)
| configuration | rank (local) | rank CPU | `pf3` helper (inherited) | `pf4sib` helper | `pf4spare` helper | idle cores on socket 0 |
|---|---|---|---|---|---|---|
| C1 | 0 | 2 | 2 (shares the rank's CPU) | 22 | **4** (core 4; its sibling 24 idle) | 0, 1, 3, 5–9 |
| C2 | 0 | 0 | 0 | 20 | **4** | 8, 9 |
| C2 | 1 | 1 | 1 | 21 | **5** | |
| C2 | 2 | 2 | 2 | 22 | **6** | |
| C2 | 3 | 3 | 3 | 23 | **7** | |

- **Rank binding:** MVAPICH2's own core binding (`MV2_ENABLE_AFFINITY=1`, `MV2_CPU_MAPPING=2` for C1 and `0:1:2:3` for C2), the same for **every** variant in the job.
  - Earlier micro-benchmark jobs ran with binding **off**, so absolute numbers are compared **only inside this job**.
- **Socket choice:** everything stays on socket 0, so every helper is on its rank's socket. The HCA's socket was not determined; it is the same for all variants.
- **Spare cores:** the `pf4spare` helpers' cores (4–7) carry no rank, and their second hardware threads (24–27) are unused. **Each helper has a whole physical core to itself.**
- **Verified per run, not assumed** (Sec. 5 checks 2 and 5): every rank's and every helper's CPU is read back by the library and checked by the analysis against this table and the sysfs topology.

## 4. Order of work inside the job
1. Check the node list is exactly compute00 + compute01, exclusive; MPI is the separate build; hydra has the PBS launcher.
2. Compile the two data-check programs with the separate build.
3. **Per configuration:**
   - **gate:** `hostname` placement (1 or 4 ranks on each node) and, for C1, the CPU topology of both nodes (sysfs, read-only);
   - **data check per variant:** `mpi_odp_check` for C1, `mpi_pairs_check` for C2;
   - **3 repetitions × 6 variants** of the two benchmarks.
4. **Any failure stops the job:** gate, data check, a non-zero exit, or a `pf4` fail-closed abort. Nothing is re-run inside the job.

## 5. Validation: a run is accepted only if all of these hold (`analysis/pfbench_analyze.py`)
1. The output exists and the OSU table has every expected size.
2. **Rank binding:** there is one `MV2_ODP_BIND` line per rank. Each rank ran on the planned node (block placement) and is bound to exactly its planned CPU.
3. **Mode:** `mode=pin` for `pin`; for the others `implicit`, `zsr=1` and the expected prefetch mode (1 / 0 / 3 / 4).
4. **All requested prefetches completed:**
   - **direct call:** `prefetch_failures = 0`, and `prefetches` ≥ ZSR receives posted + ZSR sends on every rank. The call returns only after the mapping (job 35368).
   - **helper modes:** on every rank, requested = enqueued = done = ZSR receives posted + ZSR sends, with failed = 0, dropped = 0 and pending = 0 after the drain.
5. **Helper placement:**
   - `pf4sib`: the helper is the other hardware thread of its rank's CPU;
   - `pf4spare`: the helper is the planned CPU, on the rank's socket, and **not a hardware thread of any rank's core on that node**;
   - `pf3t`: recorded only (expected to inherit the rank's CPU).
6. **Per configuration:** the gate passed and the data check passed for every variant.

A result for a variant and size is reported **only if all 3 repetitions were accepted**. Otherwise it is "n/a", and the rejected runs are listed with their reasons.

## 6. What is reported
- **Communication performance:** mean (min–max) of 3 repetitions per size for latency, bandwidth, multi-pair bandwidth and multi-pair latency.
  - Ratios of means **against the direct call** (paper settings), against Pin-down and against no prefetch.
  - For bandwidth the ratio is inverted, so > 1 means slower.
- **Prefetch cost:**
  - time spent by the MPI thread per prefetch point (`MV2_ODP_ZSR_TIMING`): the blocking call for `optimal`, the enqueue for the helper modes;
  - the helper's call time (mean / max);
  - enqueue → done latency (mean / max);
  - the helper's CPU time;
  - maximum queue depth;
  - drain time at finalize;
  - for `pf3`, the rank → helper CPU pairs actually observed.
- **Raw data** stays on the cluster (`odp_results/pfbench_<JOBID>/`) and is copied to `results/`; it is not committed, per the existing rule.

## 7. Estimated runtime and resources
- **From job 35324 per-run times:**
  - C1: ≈ 25–30 s per variant and repetition (latency + bandwidth) → 6 × 3 × ≈ 28 s ≈ 9 min, plus checks;
  - C2: ≈ 30–40 s (multi-pair bandwidth dominates) → ≈ 10–12 min;
  - start-up of about 90 `mpiexec` launches: ≈ 3 min.
- **Total ≈ 22–30 min**, walltime 1 h.
- 2 nodes, exclusive; memory well under 1 GB per node.

## 8. Known limitations (stated in advance)
- **Per-message timing:** all Optimal variants run with `MV2_ODP_ZSR_TIMING=1`, which adds a few `clock_gettime` calls per message. Pin-down runs without it, the same as in job 35324.
- **Binding on:** earlier micro-benchmarks ran unbound; numbers are compared only within this job.
- **Changes to `pf3` in the new build:** `pf3` now drains its queue at finalize. With trace on it also gets timestamps per request. Earlier `pf3` results came from the old build and are not re-labelled.
- **Low rank counts:** with 1 or 4 ranks per node, spare cores are plentiful. The result says nothing about 16 or more ranks per node, where `spare` is not possible (D-041).
- **Mapping work location:** whether the mapping work actually runs on the helper's CPU (the H2 prediction) is visible only indirectly, through the MPI thread's time and the helper's CPU time. Kernel workers are not inspected.
