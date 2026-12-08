# Can the paper's asynchronous prefetch be implemented on our platform? (investigation, 2026-12-08)

_Desk investigation: paper text, our code, and the installed MLNX_OFED headers, man page, kernel-module sources and module symbol table on the cluster's **login node**. All of it was read-only. No job was submitted and nothing on the system was changed. Status: **answered by job 35368 (Sec. 10): asynchronous in the 4.3 driver, work runs on the caller's CPU (H2).**_

## 1. What the paper says
- Sec. II-D: "Prefetch operation is an **asynchronous verbs-level call** and it is a **best effort hint**. Pages pre-fetched by this verbs-level call is not guaranteed to remain resident in the memory."
- Sec. IV-E (Optimal): "Once RTS/CTS messages are received, we issue IB verbs pre-fetch operation to warm up the sender and receiver buffer for upcoming data transfers."
- The paper gives no API name, flags or thread model. Its software stack was MLNX_OFED 3.4-2.0.0 on kernel 3.10.0-327 with ConnectX-4 (MT4115).

## 2. What our implementation does (unchanged; paper settings = `pf1`)
- `mv2_odp_prefetch_range()` (`gen2/ibv_priv.c`) calls `ibv_exp_prefetch_mr(mr, {IBV_EXP_PREFETCH_WRITE_ACCESS, addr, len})` from the MPI thread, at the paper's two points: the receiver before the CTS and the sender on the CTS.
- That **is** the verbs-level prefetch call of MLNX_OFED, made at the points the paper names. We add no waiting of our own: the call returns, and the protocol continues.
- **Measured:** the call takes 0.6–200 µs per call (job 34029) and 29–47 µs per posted buffer on average (job 35324). Its cost grows with the size of fresh buffers (≈ 5 µs at 4 KB, ≈ 157–198 µs at 4 MB). So the MPI thread loses the mapping time **as if** the call were synchronous.
- **Variants that exist** (named, never the default):
  - `pf0`: no prefetch;
  - `pf2`: sender prefetch at RTS time;
  - `pf3`: the paper's points, with the call handed to a helper thread.

## 3. What the driver/API actually provides (new evidence)
| Item | Finding | Source |
|---|---|---|
| API | Only `ibv_exp_prefetch_mr()` (experimental verbs). The single flag is `IBV_EXP_PREFETCH_WRITE_ACCESS`. There is **no** flag for synchronous/asynchronous behaviour, and no completion notification. The upstream `ibv_advise_mr()` (with its `IBV_ADVISE_MR_FLAG_FLUSH` = synchronous option) does not exist in MLNX_OFED 4.x. | `/usr/include/infiniband/verbs_exp.h` (lines 1608–1627, 3609–3634) |
| Documented semantics | "requests the driver to prefetch … This function is considered as a **hint** … the driver may decide to ignore the fetch." Nothing about blocking. | `man ibv_exp_prefetch_mr` (libibverbs, 2013) |
| Kernel driver, **MLNX_OFED 4.5** (login node) | `mlx5_ib_prefetch_mr()` allocates a work item, calls **`schedule_work()`** and returns 0 at once. The mapping (`pagefault_single_data_segment(…, IB_ODP_DMA_MAP_FOR_PREFETCH)`) runs later in `prefetch_work()` on a kernel worker. **The driver API is asynchronous.** | `/usr/src/mlnx-ofa_kernel-4.5/drivers/infiniband/hw/mlx5/odp_exp.c` lines 40–89; `core/uverbs_cmd_exp.c` lines 1005–1044 (no waiting in the uverbs layer) |
| Module on the login node | Symbols `prefetch_work`, `mlx5_ib_odp_async_prefetch_init` present | `nm` of `mlx5_ib.ko` (4.5) |
| **Compute nodes** | **MLNX_OFED 4.3-1.0.1.0** (system audit), different from the login node's 4.5. Its sources are not installed on the login node, and we cannot log into compute nodes. | `evidence/system_audit_output.sanitized.txt` |

## 4. Where does the "blocking" come from? Assessment
Three candidate causes were named: our implementation, the driver/API, or the hardware.
- **Our implementation:** it makes the call exactly where the paper does and does not wait for anything, so the call itself is not the cause.
  - **However**, our asynchronous variant `pf3` has a weakness found in this review. In application runs, MVAPICH2 binds each rank to one core (`MV2_ENABLE_AFFINITY` default 1; only the micro-benchmarks set it to 0). A helper thread created by `pthread_create` **inherits that single-core affinity**.
  - So in NPB/Graph500, `pf3`'s helper thread competes with its own busy-polling MPI thread for the same core. This may explain why `pf3` still cost 1.24–1.27× on Graph500 (job 35303). It is a **hypothesis**, not tested.
- **Driver/API:** in MLNX_OFED 4.5 the call is asynchronous by design. Two explanations remain for our measured blocking on the 4.3 compute nodes; both are **unverified**:
  - **H1 — 4.3 maps the pages inside the system call** (synchronous implementation in that older driver). This would be a driver-version property.
  - **H2 — the work runs on the caller's own CPU.**
    - On kernel 3.10, `schedule_work()` queues the item on the **current CPU's** worker (`system_wq` is per-CPU).
    - The woken kworker can pre-empt the calling thread when the system call returns, so the caller waits for the mapping anyway.
    - Under this explanation the API is asynchronous, but the mapping work still lands on the MPI rank's core. That matches the erratic per-call times (0.6 µs when the worker did not run first, 6–160 µs when it did).
- **Hardware:** Connect-IB (FW 10.10) does not advertise implicit ODP, and we use the accepted implicit key (D-020). Nothing points to the HCA making the call block. The page-mapping work is done by the host CPU in the kernel driver; the HCA only receives the updated translations. Hardware is **not** the likely cause, but it is **not excluded**: the paper's ConnectX-4 may resolve faults differently.

**Summary:** the blocking is **not** a deviation in our call site. It lies in how the driver's prefetch work is executed on our software stack. Under H1 it is the older 4.3 driver; under H2 it is the kernel running the worker on the caller's CPU. Either way it is a platform property. Telling H1 from H2 needs one short read-only measurement on a compute node (Sec. 6, step 1).

## 5. Can a faithful asynchronous prefetch be built? Yes, as a named variant
- **The paper's semantics:**
  - call at the paper's two points;
  - do not wait;
  - best-effort (it may be dropped).
- **Proposed variant `pf4` (new, not the default, not replacing `pf1`):**
  - like `pf3` (the paper's points; the MPI thread only enqueues), but the helper thread is **bound to a CPU that no MPI rank uses**;
  - where the helper runs is defined in Sec. 8 (revised placement design: one helper per rank, two explicit modes, capacity check);
  - the queue stays bounded; when it is full the request is dropped and counted (a hint, as in the paper).
- **Why it works under both explanations:**
  - Under H1, the blocking system call now blocks the helper on a spare CPU, not the rank.
  - Under H2, `schedule_work()` queues the work on the **helper's** CPU, so the kworker runs there, not on the rank's core.
- **Labelling:**
  - "Optimal, paper prefetch points, asynchronous via a helper thread on a spare CPU (our realisation of the paper's asynchronous call)."
  - It uses CPU capacity the paper's processes may not have had. That is reported, and it is **not** the paper-settings result. `pf1` stays the reproduction baseline.
- **Limit at 128 ranks on 7 nodes:** only 1–2 idle physical cores per node remain. Sec. 8 shows this is far too little, and `pf4` is not proposed there.

## 6. Proposed steps (each needs approval; nothing submitted)
1. **Read-only diagnostic job (≈ 5 min, compute00/01, 2 nodes):**
   - (a) `ofed_info -s` and `nm` of the compute node's `mlx5_ib.ko`: is `prefetch_work` / `mlx5_ib_odp_async_prefetch_init` present in 4.3?
   - (b) Extend `verbs_pingpong -t prefetch` to record, per call:
     - the wall time;
     - the calling thread's CPU time (`CLOCK_THREAD_CPUTIME_ID`);
     - the involuntary context switches (`getrusage(RUSAGE_THREAD)`);
     - the HCA counter `num_prefetch_pages`, right after return and again after 1 ms.
   - (c) Run it with the caller alone on a core, and with a busy-polling thread on the same core.
   - **How to read the outcome:**
     - CPU time ≈ wall time and pages mapped on return → **H1** (synchronous 4.3 driver);
     - CPU time ≪ wall time, a context switch per call, pages appearing after return → **H2** (asynchronous driver; the kworker runs on the caller's CPU).
   - Nothing on the system is changed; sysfs counters are only read.
2. **Code (no job):** implement `pf4` in the patch (default off), and log the helper thread's CPU binding at start-up. Also record `pf3`'s actual affinity, so earlier `pf3` results can be interpreted.
3. **Micro-benchmark job (≈ 12 min, compute00/01):**
   - variants `pin`, `optimal` (paper, `pf1`), `optimal_pf3`, `optimal_pf4`, `optimal_pf0`, each with timing `zt`, 2 repetitions, with the data check first;
   - the same set with `_rnr1_mpl_mma`.
4. **Only if `pf4` helps:** Graph500 SCALE 22/24 with `optimal_pf4_rnr1_mpl_mma` on compute00–03, in the same job as Pin-down (as in the job 30 plan).

## 7. What this changes in the existing reports
- "`ibv_exp_prefetch_mr` blocks on our driver" is refined to: "**the call returns only after the mapping work, as observed.** The 4.5 driver queues it asynchronously. On our 4.3 compute nodes it is either done in the call (H1) or on the caller's CPU (H2); this is not yet determined."
- No measured number changes. Paper-settings Optimal (`pf1`) stays the reproduction result.

## 8. `pf4` placement design (revised 2026-12-08, after the student's review; NOT implemented)
_Status: design only. No code written, no job. Implementation waits for approval of this section._

### 8.1 One helper thread per MPI rank, not one per node
- `ibv_exp_prefetch_mr()` takes a memory-registration handle. That handle exists only in the verbs context (the open device file) of the process that registered it, and the kernel resolves the pages in **that process's** address space.
- A thread in a different process can therefore not prefetch a rank's buffer. A per-node helper would need a cross-process prefetch path, which MLNX_OFED 4.x does not offer for MRs, and a kernel or driver change is not allowed.
- So `pf4` keeps `pf3`'s structure: **one helper thread inside each MPI process**, created at the first prefetch.
  - It sleeps on a condition variable when the queue is empty.
  - It costs CPU only while there are prefetches to do.

### 8.2 How much CPU the helpers need (estimate from measured data)
- In jobs 35303/35323 (64 ranks, 16 per node), the per-message prefetch cost each rank:
  - SCALE 22: 0.792 − 0.505 = 0.287 s per BFS, against a BFS time of 0.505 s without prefetch;
  - SCALE 24: 1.680 − 1.134 = 0.546 s, against 1.134 s.
- So a helper that does this work for its rank would be busy about **0.5–0.6 of a core** during BFS.
- Job 35324 supports reading this difference as prefetch work: more than 99 % of the per-message post time was the prefetch call.
- In the `pf3` runs of job 35303 the queue never overflowed: 0 dropped, all 20.9 M (SCALE 22) and 83.7 M (SCALE 24) prefetches done.
- **This is an estimate.** Under H2 part of the work is done by a kernel worker rather than the calling thread, but it is CPU work on the same CPU either way.

| layout | ranks per node | unused physical cores | helper demand per node (≈ 0.5–0.6 × ranks) | unused physical cores enough? |
|---|---|---|---|---|
| micro-benchmarks (compute00/01) | 1 | 19 | ≈ 0.6 | **yes** |
| Graph500 / NPB at 64 ranks (4 × 16) | 16 | 4 | ≈ 8–9 | **no** (2× short) |
| 128 ranks on 7 nodes | 18–19 | 1–2 | ≈ 9–11 | **no** (5–10× short) |

Node: 2 sockets × 10 physical cores, each with 2 hardware threads (40 logical CPUs). The audit shows NUMA0 = CPUs 0–9 and 20–29, so the second thread of core *c* is expected to be CPU *c* + 20. The code will **read this from `/sys/devices/system/cpu/cpu<N>/topology/thread_siblings_list`**, not assume it.

### 8.3 Two explicit placement modes (chosen per variant, never automatic)
**Mode `spare`: unused physical cores, shared by the helpers of a socket**
- The job script writes `MV2_ODP_PF_CPUS` = the unused physical cores per socket, one list per socket. It derives them from the **measured** core map, which the gate prints with `MV2_SHOW_CPU_BINDING=1`.
  - The 16-per-node map comes from job 30's gate at no extra cost.
  - Our multi-rank runs have never recorded this map, so it is not assumed.
- Each helper's CPU mask = the unused physical cores **of its rank's socket**. That keeps it next to the rank's memory, and the kernel balances the helpers of that socket across those cores.
- If the rank's socket has no unused core, the run **aborts**; no cross-socket fallback. At 19 ranks per node one socket is full, so this mode cannot run there by construction.
- **Sound only where the capacity is enough:** the 1-rank-per-node micro-benchmarks. At 16 per node, four helpers per spare core would queue up. The result would show CPU starvation, not asynchronous prefetch. So it is not proposed for applications.

**Mode `sibling`: the unused second hardware thread of the rank's own core**
- Each helper is bound to the sibling hardware thread of the single CPU its rank is bound to. That is one helper per sibling, with no sharing between helpers.
- There is enough capacity in every layout. The node has 40 logical CPUs and the ranks use 16–19 of them; each sibling would carry one helper's ≈ 0.5–0.6 of a thread.
- **Confound:** the sibling shares the physical core's execution units and caches with the busy-polling rank. The rank may therefore slow down while its helper works. It is **not** an unused core, and is labelled "helper on the SMT sibling of the rank's core".
- Under H2 the kernel worker runs on the helper's CPU (`schedule_work` queues on the current CPU), so it lands on the sibling too, not on the rank's own hardware thread.

### 8.4 Checks built into `pf4` (fail-closed)
- At helper start, the code reads the rank's own CPU mask (`sched_getaffinity`). It **aborts** (`MPI_Abort` with a message) if any of these hold:
  - the rank is not bound to exactly one CPU;
  - the target set is empty or contains the rank's own CPU;
  - `pthread_setaffinity_np` fails;
  - the read-back mask differs from the intended one.
- There is **no fallback** to the blocking call or to `pf3` behaviour. (`pf3` falls back to the blocking call if `pthread_create` fails; `pf4` will not.)
- **Logged per rank at start:** host, rank, rank CPU, helper mask (read back), mode.
- **Logged at exit:** the helper's CPU time (`CLOCK_THREAD_CPUTIME_ID`), prefetches done, dropped, and the maximum queue depth.
  - Helper CPU time divided by run time tests the 0.5–0.6 estimate.
  - Queue depth shows whether the helpers keep up.
- **Analysis check per run:**
  - no helper CPU equals any rank CPU on the same node;
  - `sibling`: each helper's CPU is the sibling of its own rank's CPU;
  - `spare`: each helper's CPUs lie on its rank's socket and are not used by any rank.
- **`pf3` gets the same start-up log line, read-only.** It still inherits the rank's affinity, as before; the line only records which CPU its helper actually had. Its behaviour does not change, and this tests the hypothesis of Sec. 4.

### 8.5 What would be run (each step separately approved)
1. 2a diagnostic (H1 vs H2), as planned.
2. Implement `pf4` with both modes, default off, and compile.
3. 2b micro-benchmarks on compute00/01 (1 rank per node), comparing `pf1`, `pf3`, `pf4 spare`, `pf4 sibling` and `pf0`. Here `spare` is sound, and `spare` vs `sibling` measures the cost of core sharing in isolation.
4. Only if 2b shows a clear gain: Graph500 SCALE 22/24 at 64 ranks with `pf4 sibling`, in the same job as Pin-down and `pf0`.
5. **Not proposed:**
   - `pf4` at 128 ranks;
   - `pf4 spare` with 16 or more ranks per node;
   - reducing ranks per node to free physical cores, for example 8 ranks plus 8 helper cores per node. That would change the process layout against every other scheme and the paper. It is possible only as a separately labelled experiment, if asked.

## 9. Diagnostic job 31 ("2a"): method and interpretation fixed before the run (2026-12-08)
_Approved by the student on 2026-12-08: this read-only diagnostic only. No `pf4`, no micro-benchmark, no NPB/Graph500._

**Script and program:**
- `cluster_scripts/31_prefetch_async_diag.pbs` runs on compute00 (exclusive), single process, with no network traffic and no MPI.
- `src/prefetch_diag.c` is a new program; existing tests are unchanged. `build.sh` now also builds it.
- **Nothing on the system is changed.** The only binding is our own test process's.

**Step 1: driver identity on the compute node (read-only):**
- `uname -r`, `ofed_info -s`, `modinfo mlx5_ib`;
- the module's symbol table (`nm`): are `prefetch_work` / `mlx5_ib_odp_async_prefetch_init` present in 4.3?
- names in `/proc/kallsyms`;
- installed OFED kernel sources, if any: the prefetch code path is printed, not built.

**Step 2: per prefetch call** (explicit-ODP and implicit keys; 4 KB, 64 KB, 1 MB, 4 MB; 50 fresh buffers and 10 calls on already-mapped buffers per size), with the caller bound to CPU 2 and then CPU 12. The program records:
- `wall_us`: elapsed time of the call;
- `cpu_us`: CPU time of the calling thread, including its time inside the system call;
- `wait_us`: time the calling thread was runnable but another task ran on its CPU (scheduler statistics);
- the involuntary and voluntary context switches of the calling thread;
- the CPU before and after the call;
- the increase of the driver counter `num_prefetch_pages` right after return, after a further 1 ms busy wait, and after a further 10 ms sleep;
- per size, the kernel time (jiffies, coarse) of the caller's CPU and of all other CPUs.

**Signatures fixed before the run** (judged mainly on fresh 1 MB and 4 MB calls, where the call takes tens to hundreds of µs):

| outcome | `cpu_us` vs `wall_us` | `wait_us` | involuntary switches | `num_prefetch_pages` | module symbols / source |
|---|---|---|---|---|---|
| **H1** (4.3 maps inside the call) | ≈ equal (≥ 0.8) | ≈ 0 | ≈ 0 | full count at return | no async symbols, or source calls the mapping directly |
| **H2** (async, worker on caller's CPU) | `cpu_us` ≪ `wall_us` (≤ 0.3) | ≈ `wall_us − cpu_us` | ≥ 1 per call | full at return (the worker ran before the caller resumed) | async symbols / `schedule_work` present |
| asynchronous on another CPU (neither) | `wall_us` small | ≈ 0 | ≈ 0 | grows after return | async symbols present |

- Anything else is reported as **inconclusive**, with the data.
- **Facts vs hypotheses:** the symbol and source findings are direct observations. The timing signatures are indirect evidence and are labelled as such.
- **Limits:**
  - `num_prefetch_pages` is device-wide and is read via sysfs, which takes some µs after return;
  - jiffies are 10 ms granularity;
  - if the kernel lacks per-thread scheduler statistics, `wait_us` is −1 and the decision rests on CPU time vs wall time and on context switches.

## 10. Result of job 35368 (2026-12-08) — details in `reports/JOB_35368_PREFETCH_DIAG.md`
**Directly observed:**
- The compute node runs MLNX_OFED 4.3-1.0.1.0 on kernel 3.10.0-693.
- Its `mlx5_ib` module contains `prefetch_work`, and its installed 4.3 source (same package build tag as the module) implements `mlx5_ib_prefetch_mr` as `kmalloc` + `schedule_work` + `return 0`.
- Per call:
  - at 1 MB, the calling thread uses 6–9 µs of CPU but takes 54–66 µs (median);
  - it spends 49–64 µs runnable-but-waiting, with ≥ 1 involuntary context switch in 720 of 720 calls;
  - the prefetched-page counter is complete at return.

**Conclusion against Sec. 9:** H1 is rejected; H2 is supported by every criterion.

**Inference, not observed:** that the task running on the caller's CPU during the wait is the kernel worker executing `prefetch_work`.

**Deviation:** 4 MB was not measured (the size loop steps ×16); 1 MB decides.

**Sec. 4 is answered:**
- the blocking effect is **not** our call site and **not** a synchronous driver;
- it is where the kernel runs the asynchronous work: on the caller's CPU.
- The `pf4` design (Sec. 8) targets exactly this; whether it moves the work is a prediction, not tested.

## 11. `pf4` implemented; micro-benchmark job 32 prepared, not submitted (2026-12-08, D-042)
- **Patch `mpi/patches/0002-async-prefetch-helper-placement.patch`** (0001 unchanged) implements Sec. 8:
  - `MV2_ODP_ZSR_PREFETCH=4` with `MV2_ODP_PF_PLACE=sibling|spare` and `MV2_ODP_PF_CPUS`;
  - placement read from sysfs topology, fail-closed (abort, no fallback);
  - per-request instrumentation (`MV2_ODP_PF_STATS`, `MV2_ODP_PF_BIND`) and the per-rank `MV2_ODP_BIND` line;
  - queue drain at `MPI_Finalize`.
- **pf3 in the new build:** `pf3` is instrumented only with `MV2_ODP_PF_TRACE=1`. It now also drains at finalize and counts completions under the queue mutex.
- **Separate install** `/home/student4/BT2024105/mpi_work_pf4/install`; the validated `mpi_work/install` is unchanged.
- **Plan, binding table, validation and estimate:** `reports/PF_MICROBENCH_PLAN.md`. Job script `cluster_scripts/32_pf_microbench.pbs`, analysis `analysis/pfbench_analyze.py`.
- **What H2 predicts for job 32:**
  - with `spare` (and probably `sibling`), the MPI thread's cost per prefetch point falls to roughly the enqueue cost;
  - the helper's CPU time absorbs the call;
  - `pf3` (helper on the rank's own CPU) does not improve on the direct call.
  - This is a prediction, not a result.

## 12. Job 35379 (job 32): stopped before any measurement (2026-12-08, D-043)
- **The stop:** the C1 data-check pattern in the script was wrong; the Pin-down data check itself passed, with both ranks bound to CPU 2 as planned.
- **Topology:** compute01 shows 20 logical CPUs with one hardware thread per core, while compute00 shows 40 with two. `sibling` placement is therefore impossible on compute01, and the plan's "c+20 on every node" assumption was wrong.
- **No `pf4` code path ran, and the H2 prediction of Sec. 11 remains untested.** Details: `reports/JOB_35379_PF_MICROBENCH_STOPPED.md`.
