# Job 35368 (job 31, "2a"): read-only asynchronous-prefetch diagnostic

_Approved by the student on 2026-12-08 ("only the read-only asynchronous-prefetch diagnostic described in D-039"). Submitted once through the approved wrapper; ran on compute00 (exclusive) in 12 s (node clock 16:26:25–16:26:37). Single process, no network traffic, no MPI. **Nothing on the system was changed and no administrator access was needed**: the job only read files and counters, and bound its own test process to a CPU. `pf4` was not implemented; no micro-benchmark, NPB or Graph500 job was run._

**Files:**
- Raw output: cluster `/home/student4/.pbs_route/output/odp_results/pfdiag_35368/`; local copy `results/pfdiag_35368/`.
  - `driver_identity.txt`, `prefetch_diag_cpu2.txt`, `prefetch_diag_cpu12.txt`, `bin/build.log`;
  - `pbs_job_output.txt` = wrapper log `student4_20261208_170427_312408928.out`; `.err` empty.
- Code: `src/prefetch_diag.c`, `cluster_scripts/31_prefetch_async_diag.pbs`.
- Summary script: `analysis/pfdiag_analyze.py`.
- The interpretation table was fixed **before** the run (`ASYNC_PREFETCH_INVESTIGATION.md` Sec. 9, commit `4678294`).

## 1. Directly observed facts
### 1.1 Driver on the compute node (Step 1)
| item | observed |
|---|---|
| kernel | `3.10.0-693.el7.x86_64` |
| OFED | `MLNX_OFED_LINUX-4.3-1.0.1.0` |
| loaded module | `/lib/modules/3.10.0-693.el7.x86_64/extra/mlnx-ofa_kernel/drivers/infiniband/hw/mlx5/mlx5_ib.ko` (srcversion `BD28F4EB3462AC1AA8A9C06`) |
| module symbols (`nm`) | `mlx5_ib_prefetch_mr` (T), `prefetch_work` (t), `pagefault_single_data_segment` (T). There is **no** `mlx5_ib_odp_async_prefetch_init` (that symbol exists only in the login node's 4.5 module). |
| loaded kernel (`/proc/kallsyms`) | `prefetch_work [mlx5_ib]`, `mlx5_ib_prefetch_mr [mlx5_ib]`, `ib_uverbs_exp_prefetch_mr [ib_uverbs]` |
| installed source | `/usr/src/mlnx-ofa_kernel-4.3/drivers/infiniband/hw/mlx5/odp_exp.c` (from `mlnx-ofa_kernel-devel-4.3-OFED.4.3.1.0.1.1.g8509e41`, the same build tag as the installed kernel-module package `kmod-mlnx-ofa_kernel-4.3-OFED.4.3.1.0.1.1.g8509e41`) |

**The 4.3 source of `mlx5_ib_prefetch_mr` on the compute node, printed by the job:**
```c
pwork = kmalloc(sizeof(*pwork), GFP_KERNEL);
...
atomic_inc(&dev->num_prefetch);
INIT_WORK(&pwork->work, prefetch_work);
schedule_work(&pwork->work);
return 0;
```
The mapping itself (`pagefault_single_data_segment`) is called only in `prefetch_work`, the work-queue function. **So the 4.3 driver is asynchronous by design, the same as 4.5.**
- Caveat: we did not rebuild the module from this source. The match between source and loaded module rests on the identical package build tag and the matching symbols.

### 1.2 Per-call measurements (Step 2)
- 720 of 720 calls returned 0: 2 caller CPUs × 2 key types × 3 sizes × (50 fresh + 10 mapped).
- The caller never changed CPU during a call (0 of 720).
- Medians, with the maximum in brackets:

| caller CPU | key | state | size | wall µs | thread CPU µs | run-queue wait µs | CPU ÷ wall | involuntary switches per call | calls with ≥ 1 | prefetched pages counted at return / +1 ms / +10 ms |
|---|---|---|---|---|---|---|---|---|---|---|
| 2 | explicit | fresh | 4 K | 16.1 (26.8) | 6.8 | 14.6 | 0.42 | 1.38 | 50/50 | 1 / 1 / 1 |
| 2 | explicit | fresh | 64 K | 20.1 (32.9) | 7.1 | 18.2 | 0.36 | 1.40 | 50/50 | 16 / 16 / 16 |
| 2 | explicit | fresh | 1 M | **66.3** (98.2) | **7.7** | **64.2** | **0.12** | 1.00 | 50/50 | 256 / 256 / 256 |
| 2 | implicit | fresh | 1 M | **63.3** (69.5) | **8.7** | **60.2** | **0.14** | 1.00 | 50/50 | 256 / 256 / 256 |
| 2 | implicit | mapped | 1 M | 54.6 (55.3) | 8.4 | 52.0 | 0.15 | 1.10 | 10/10 | 0 / 0 / 0 |
| 12 | explicit | fresh | 1 M | **54.5** (67.2) | **5.9** | **49.8** | **0.11** | 1.00 | 50/50 | 256 / 256 / 256 |
| 12 | implicit | fresh | 1 M | **54.8** (68.9) | **7.1** | **49.0** | **0.13** | 1.00 | 50/50 | 256 / 256 / 256 |
| 12 | implicit | mapped | 1 M | 48.1 (64.0) | 7.6 | 42.1 | 0.16 | 1.00 | 10/10 | 0 / 0 / 0 |

- All 24 groups are in `analysis/pfdiag_analyze.py` output, reproduced in Appendix A.
- In **every** group:
  - CPU ÷ wall is 0.11–0.48 (0.68 in one 10-call group);
  - **720 of 720 calls had at least one involuntary context switch**;
  - the run-queue wait accounts for most of the wall time.
- **Prefetched pages:** for fresh buffers the driver counter had already increased by the full page count when the call returned (4 KB → 1, 64 KB → 16, 1 MB → 256 pages). It did not change afterwards. Already-mapped buffers added 0 pages, but the call still took 42–58 µs at 1 MB.
- **One-off:** the first call on the implicit key took ≈ 1.5 ms, with 4 voluntary switches, on both CPUs. This is first-use cost of the implicit key; afterwards calls are as in the table.
- **Kernel time per caller CPU:** 3–8 jiffies per block of 50 fresh calls.
  - Unexpected: the other 39 CPUs together showed ≈ 2 300–2 600 jiffies of kernel time per block (≈ 1 s), i.e. heavy kernel activity elsewhere on the node, although the job had the node exclusively.
  - Its source was not investigated (that would mean inspecting system processes). It does not touch the caller's CPU and does not change the conclusion. It is noted as an open observation.

## 2. Interpretation against the signatures fixed before the run
| criterion | H1 expected | H2 expected | observed (1 MB, fresh) | matches |
|---|---|---|---|---|
| source / symbols | mapping inside the call | `schedule_work`, worker function | `schedule_work` + `prefetch_work` in the 4.3 source and module | **H2** (direct) |
| CPU ÷ wall | ≥ 0.8 | ≤ 0.3 | 0.11–0.14 | **H2** |
| run-queue wait | ≈ 0 | ≈ wall − CPU | 49–64 µs, ≈ wall − CPU | **H2** |
| involuntary switches | ≈ 0 | ≥ 1 per call | 1.00 per call, 100 % of calls | **H2** |
| pages at return | full | full | full (256) | both (does not discriminate) |
| asynchronous on another CPU | — | — | would need small wall and pages after return: not seen | rejected |

**Result:**
- **H1 is rejected.** The 4.3 driver does not map the pages inside the system call. Its source queues the work, and the calling thread uses only 6–9 µs of CPU per call, even for 1 MB.
- **H2 is supported by every criterion.** At 1 MB the calling thread spends ≈ 50–64 µs **runnable but not running**, with one involuntary context switch per call. Meanwhile the mapping is done: the page counter is complete when the call returns.

**What is inference, not observation:**
- We did not observe *which* task ran on the caller's CPU during that wait. Identifying it would require inspecting kernel threads, which we did not do.
- That it is the per-CPU kernel worker executing `prefetch_work` is the explanation consistent with three things: the source (`schedule_work` queues on the current CPU's worker in kernel 3.10), the timing, and the counter.

**Why the call therefore *appears* blocking:**
- the worker is woken on the caller's CPU and pre-empts the caller when the system call returns;
- the caller only continues after the worker has finished the mapping.

So the API and the driver are asynchronous. The blocking effect comes from **where** the kernel runs the work: the caller's own CPU. It is neither our call site nor the hardware.
- **Not excluded:** the HCA's part (receiving the new translations) is included in the worker's time and was not separated.

## 3. Consequences (no action taken; each needs the student's decision)
- **Reports:** the wording "returns only after the mapping work, as observed; cause open (H1/H2)" becomes "asynchronous in the 4.3 driver, but the kernel runs the work on the caller's CPU and pre-empts the caller, so the caller waits (H2; job 35368)". No measured number changes.
- **`pf3` (existing variant):** in application runs, its helper thread inherits its rank's core. Under H2 the worker then runs on that same core. This is consistent with `pf3` hiding only part of the cost (1.24–1.27× on Graph500); it remains a hypothesis for `pf3` specifically, because `pf3`'s affinity was not logged.
- **`pf4` (designed, not implemented):** H2 is the case the `pf4` design addresses. A helper bound to another CPU calls `schedule_work()` there, so the worker should run on the helper's CPU, not the rank's. This is a prediction and is not tested.
  - The diagnostic does not make `pf4 spare` usable at 16 ranks per node (the capacity limit in Sec. 8 still applies).
  - There is no user-space way to direct the worker to another CPU without a helper thread. Changing work-queue CPU masks is a system setting and is not allowed.
- **Already-mapped buffers still cost ≈ 40–55 µs at 1 MB.** Every prefetch, even of resident pages, makes the worker walk the range. This matters for Optimal, which prefetches every message buffer, including reused ones.

## 4. Deviations from the pre-registered method
- **Sizes:** Sec. 9 listed 4 KB, 64 KB, 1 MB and 4 MB. The program's size loop multiplies by 16, so it measured **4 KB, 64 KB and 1 MB only; 4 MB was not measured.** The decision rests on 1 MB, which Sec. 9 named together with 4 MB. The signatures are the same at all three sizes. No re-run was made.
- No other deviation. All other items were run as listed.

## Appendix A: all groups (`python -X utf8 analysis/pfdiag_analyze.py results/pfdiag_35368`)
| CPU | key | state | size | calls | rc≠0 | wall µs med (max) | cpu µs med (max) | wait µs med (max) | cpu/wall med | nivcsw/call | calls with nivcsw ≥ 1 | nvcsw/call | CPU changed | pages ret / +1 ms / +10 ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 12 | explicit | fresh | 4 K | 50 | 0 | 15.4 (33.0) | 6.2 (17.6) | 11.1 (21.4) | 0.41 | 1.00 | 50/50 | 0.00 | 0 | 1 / 1 / 1 |
| 12 | explicit | fresh | 64 K | 50 | 0 | 17.2 (27.0) | 6.0 (8.9) | 13.8 (20.7) | 0.35 | 1.00 | 50/50 | 0.00 | 0 | 16 / 16 / 16 |
| 12 | explicit | fresh | 1 M | 50 | 0 | 54.5 (67.2) | 5.9 (10.5) | 49.8 (61.8) | 0.11 | 1.00 | 50/50 | 0.00 | 0 | 256 / 256 / 256 |
| 12 | explicit | mapped | 4 K | 10 | 0 | 16.8 (18.6) | 7.2 (8.2) | 10.9 (12.1) | 0.44 | 1.00 | 10/10 | 0.00 | 0 | 0 / 0 / 0 |
| 12 | explicit | mapped | 64 K | 10 | 0 | 18.1 (19.0) | 7.1 (18.4) | 12.5 (13.2) | 0.39 | 1.00 | 10/10 | 0.00 | 0 | 0 / 0 / 0 |
| 12 | explicit | mapped | 1 M | 10 | 0 | 44.2 (62.0) | 7.0 (11.6) | 38.7 (55.5) | 0.15 | 1.00 | 10/10 | 0.00 | 0 | 0 / 0 / 0 |
| 12 | implicit | fresh | 4 K | 50 | 0 | 15.9 (1491.5) | 6.9 (580.8) | 10.5 (19.2) | 0.43 | 1.00 | 50/50 | 0.08 | 0 | 1 / 1 / 1 |
| 12 | implicit | fresh | 64 K | 50 | 0 | 18.6 (33.6) | 7.0 (23.7) | 13.0 (13.8) | 0.37 | 1.00 | 50/50 | 0.00 | 0 | 16 / 16 / 16 |
| 12 | implicit | fresh | 1 M | 50 | 0 | 54.8 (68.9) | 7.1 (8.8) | 49.0 (61.8) | 0.13 | 1.00 | 50/50 | 0.00 | 0 | 256 / 256 / 256 |
| 12 | implicit | mapped | 4 K | 10 | 0 | 17.4 (18.6) | 7.3 (7.9) | 11.4 (12.2) | 0.42 | 1.00 | 10/10 | 0.00 | 0 | 0 / 0 / 0 |
| 12 | implicit | mapped | 64 K | 10 | 0 | 18.0 (19.1) | 6.8 (7.6) | 12.4 (13.4) | 0.37 | 1.00 | 10/10 | 0.00 | 0 | 0 / 0 / 0 |
| 12 | implicit | mapped | 1 M | 10 | 0 | 48.1 (64.0) | 7.6 (8.1) | 42.1 (57.7) | 0.16 | 1.00 | 10/10 | 0.00 | 0 | 0 / 0 / 0 |
| 2 | explicit | fresh | 4 K | 50 | 0 | 16.1 (26.8) | 6.8 (8.0) | 14.6 (25.8) | 0.42 | 1.38 | 50/50 | 0.00 | 0 | 1 / 1 / 1 |
| 2 | explicit | fresh | 64 K | 50 | 0 | 20.1 (32.9) | 7.1 (19.0) | 18.2 (32.3) | 0.36 | 1.40 | 50/50 | 0.00 | 0 | 16 / 16 / 16 |
| 2 | explicit | fresh | 1 M | 50 | 0 | 66.3 (98.2) | 7.7 (8.8) | 64.2 (96.6) | 0.12 | 1.00 | 50/50 | 0.00 | 0 | 256 / 256 / 256 |
| 2 | explicit | mapped | 4 K | 10 | 0 | 19.1 (31.4) | 8.5 (15.9) | 16.7 (17.6) | 0.45 | 2.00 | 10/10 | 0.00 | 0 | 0 / 0 / 0 |
| 2 | explicit | mapped | 64 K | 10 | 0 | 20.4 (34.5) | 8.7 (15.5) | 18.2 (31.4) | 0.41 | 1.90 | 10/10 | 0.00 | 0 | 0 / 0 / 0 |
| 2 | explicit | mapped | 1 M | 10 | 0 | 58.1 (73.6) | 9.1 (9.5) | 55.8 (71.4) | 0.16 | 1.60 | 10/10 | 0.00 | 0 | 0 / 0 / 0 |
| 2 | implicit | fresh | 4 K | 50 | 0 | 17.6 (1469.1) | 8.4 (746.1) | 14.7 (16.0) | 0.48 | 1.38 | 50/50 | 0.08 | 0 | 1 / 1 / 1 |
| 2 | implicit | fresh | 64 K | 50 | 0 | 20.9 (41.9) | 8.5 (13.5) | 17.9 (39.3) | 0.41 | 1.56 | 50/50 | 0.00 | 0 | 16 / 16 / 16 |
| 2 | implicit | fresh | 1 M | 50 | 0 | 63.3 (69.5) | 8.7 (9.3) | 60.2 (66.3) | 0.14 | 1.00 | 50/50 | 0.00 | 0 | 256 / 256 / 256 |
| 2 | implicit | mapped | 4 K | 10 | 0 | 19.9 (32.1) | 16.1 (17.6) | 17.2 (17.9) | 0.68 | 2.00 | 10/10 | 0.00 | 0 | 0 / 0 / 0 |
| 2 | implicit | mapped | 64 K | 10 | 0 | 21.1 (21.7) | 8.4 (13.8) | 18.4 (19.7) | 0.40 | 1.90 | 10/10 | 0.00 | 0 | 0 / 0 / 0 |
| 2 | implicit | mapped | 1 M | 10 | 0 | 54.6 (55.3) | 8.4 (8.7) | 52.0 (53.1) | 0.15 | 1.10 | 10/10 | 0.00 | 0 | 0 / 0 / 0 |

The wait can slightly exceed wall − CPU, because the scheduler statistics are read just outside the timed window. These reads are also system calls.
