# Can the paper's asynchronous prefetch be implemented on our platform? (investigation, 2026-12-08)

_Desk investigation: paper text, our code, and the installed MLNX_OFED headers, man page, kernel-module sources and module symbol table on the cluster's **login node**. All of it was read-only. No job was submitted and nothing on the system was changed. Status: **partly answered; one question needs a short read-only diagnostic job (proposed, not submitted).**_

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
  - the CPU comes from a list (`MV2_ODP_PF_CPUS`, for example the idle physical cores 16–19, or the hyper-thread siblings 20–39 of the node), chosen per socket of the rank;
  - the queue stays bounded; when it is full the request is dropped and counted (a hint, as in the paper).
- **Why it works under both explanations:**
  - Under H1, the blocking system call now blocks the helper on a spare CPU, not the rank.
  - Under H2, `schedule_work()` queues the work on the **helper's** CPU, so the kworker runs there, not on the rank's core.
- **Labelling:**
  - "Optimal, paper prefetch points, asynchronous via a helper thread on a spare CPU (our realisation of the paper's asynchronous call)."
  - It uses CPU capacity the paper's processes may not have had. That is reported, and it is **not** the paper-settings result. `pf1` stays the reproduction baseline.
- **Limit at 128 ranks on 7 nodes:** only 1–2 idle physical cores per node remain, so `pf4` would have to use hyper-thread siblings. Busy-polling ranks plus kernel work on sibling threads is a further confound, recorded if used.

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
