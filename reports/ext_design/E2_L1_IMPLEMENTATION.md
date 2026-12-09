# E2 (L1) startup calibration — implementation notes (extension branch)

_Status 2026-12-10: implemented and unit-tested offline (4135 checks); not yet compiled in the extension build, not run on the cluster. Results are added to this file only after verified jobs. Nothing here is a performance claim._

## What it is
A start-up self-calibration of the inter-node rendezvous threshold between the **copy path (R3)** and the **zero-copy path (RPUT with ZSR)** of Implicit-ODP-Optimal. MVAPICH2 already has the knob `MV2_INTER_NODE_R3_THRESHOLD` (static tuning = **L0, not our contribution**). Our contribution is to **measure both paths on the running machine, derive the threshold, make all ranks agree, and fall back safely**.

## Files (all in `extension/performance-improvements`; the reproduction files are untouched)
| File | Role |
|---|---|
| `mpi/patches_ext/0011-ext-e2-startup-calibration.patch` | new header `ibv_ext_e2.h` (pure decision/agreement logic), driver `MPIDI_CH3I_ext_e2_startup()` appended to `ibv_rndv.c`, two hook calls in `init.c` and `initthread.c` |
| `mpi/build_mvapich2_ext.sh` | extension build, installs only into `mpi_work_ext/`; `EXT_STAGE=B0` (reproduction patches only) or `B1` (+ extension patches) |
| `mpi/tests/ext/e2_decision_unit.c`, `run_e2_unit.sh` | unit tests (header taken from the patch) |
| `mpi/tests/ext/e2_correctness.c` | data-integrity test around every power-of-two size 4 KB–4 MB |
| `cluster_scripts/40_…j1`, `41_…j2`, `42_…j3`, `lib_ext_gate.sh` | prepared jobs (not submitted) |
| `analysis/ext_e2_tables.py` | tables for J2/J3 |

## Mechanism
1. **Off by default.** `MV2_ODP_EXT_ADAPTIVE` unset or `off`: the hook returns at once; no other code is changed; the per-message path (`MPIDI_CH3I_MRAIL_Prepare_rndv`) is **not modified at all**.
2. `MV2_ODP_EXT_ADAPTIVE=calibrate` (read identically on every rank from the environment passed by `mpiexec`). Applicable only if rank 0 finds ZSR enabled (Optimal), protocol RPUT, and an inter-node peer; otherwise one message "not applicable (reason)" and nothing changes. Rank 0 broadcasts the chosen partner (lowest rank on another node) or −1.
3. **Forcing a path without touching the hot path:** the existing variable `rdma_inter_node_r3_threshold` is set to 2^30 (all rendezvous sizes → R3, copy) or to 0 (none → RPUT/ZSR) **on the two measuring ranks only**, in lockstep: rank 0 sets its value, sends a control message, the partner sets its value after receiving it and before posting the receive of the block; no rendezvous message is in flight while a value changes. Both sides therefore make the same decision at the same Step 1.5 (sender) and in the receiver's re-decision (`MPIDI_CH3_Prepare_rndv_cts`).
4. **Measurement:** ping-pong, sizes 16 KB … 1 MB (7), per size 2 rounds × {copy, zero-copy}, 5 warm-up + `MV2_ODP_EXT_CAL_ITERS` (default 50) timed iterations per block, one-way time = RTT/2, median over the rounds. Wall-clock budget `MV2_ODP_EXT_CAL_TIMEOUT_MS` (3000): on expiry rank 0 sends an abort control message → fallback.
5. **Decision (`e2_decide`):** the copy path wins at a size if `t_copy <= t_zerocopy × (1 + margin)` (margin `MV2_ODP_EXT_CAL_MARGIN` = 3 %). `T` = largest size such that copy wins at it **and at every smaller size** (leading run, so a non-monotone table stops at the first loss), clamped to [16 KB, 4 MB], never extrapolated above 1 MB. Copy losing already at 16 KB → status "copy never competitive": the original threshold stays. Invalid timings (≤ 0, NaN, ∞), non-ascending sizes, bad parameters → failure → original threshold.
6. **Agreement:** rank 0 broadcasts `{T, status, calibration µs}`; every rank forms `{T, −T, −bad}` and runs `MPI_Allreduce(MIN)`. The result is identical on all ranks, so all take the same branch: all `T` equal and no failure → every rank sets `rdma_inter_node_r3_threshold = T`; otherwise **every** rank restores the original value. (`MV2_ODP_EXT_CAL_INJECT_RANK=<r>` is a test hook that makes one rank deviate to prove the fallback.)
7. **Sender/receiver consistency:** after calibration it is the existing static mechanism with one `T` on every rank. Rendezvous is decided by the sender with `size <= T`, carried in the RTS, and re-decided by the receiver with the same test; with identical `T` and size both agree for every message (unit test: sizes 1 … 4 MB around `T`, including `size = T` → copy and `T+1` → zero-copy; different `T` on two ranks disagrees for sizes in between, which is why the agreement step is mandatory).
8. Output (rank 0, only when enabled): `MV2_ODP_EXT_E2: threshold <T> bytes (original …, status …, calibration … ms, …)` and the 7 medians, or `FALLBACK … (reason)`, or `not applicable (reason)`.

## What is deliberately not done (future work)
E1; E2-L2 (online adaptation); a CTS protocol guard; receiver-side adoption rule; per-peer or per-node-class thresholds (one global threshold from one measuring pair, so a heterogeneous or multi-switch topology may deserve different values); intra-node messages, RGET and one-sided are untouched.

## Known limits (to be listed in the final report)
- The threshold is measured with a single pair in an idle network at start-up; contention later can change the best value. The measurement uses ping-pong (latency-like); streaming bandwidth may rank the paths differently.
- Truncated-receive error cases (receive buffer smaller than the message) are **not** tested: they end in `MPI_ERR_TRUNCATE`, behaviour after which is outside this change; "receive buffer larger than the message" is tested.
- The calibration cost is paid at every `MPI_Init`; it is measured and reported in J1.
- The first build and the cluster behaviour of the patch are unverified until B1 and J1.
