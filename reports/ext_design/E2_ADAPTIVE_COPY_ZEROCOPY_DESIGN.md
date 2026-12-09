# E2 design — copy versus zero-copy rendezvous under implicit ODP

_Offline design, 2026-12-10, **revised 2026-12-10 after the student's review (design direction approved; not approval to implement or to submit jobs).** **Not implemented.** No job was run for it; no reproduction source or result was touched. Tags: **[source]** (read in the MVAPICH2 2.3.7 tree on the login node), **[measured]**, **[paper]**, **[to verify]**, **[prediction]**._

## 0. Attribution and the three separate levels
**The existing MVAPICH2 feature is not our contribution.** MVAPICH2 already contains a static size threshold between its copy path (R3) and its zero-copy path (RPUT): `MV2_INTER_NODE_R3_THRESHOLD`. Using it is a **configuration**, not extension work, and anything E2 reports for it is labelled "existing MVAPICH2 feature, tuned".

E2 is split into three levels that are designed, implemented, measured and reported **separately**:

| Level | What it is | New code? | Our contribution? | Overhead |
|---|---|---|---|---|
| **L0 — static threshold tuning** | choose `MV2_INTER_NODE_R3_THRESHOLD = T` by a sweep and set it in the job environment | **none** (environment variable) | **No** — existing MVAPICH2 feature; we contribute only the measured value of `T` for this platform | none |
| **L1 — start-up calibration** (`MV2_ODP_EXT_ADAPTIVE=calibrate`) | at `MPI_Init`, measure both paths with a short ping-pong and **derive `T` automatically** | yes (≈ 150 lines) | **Yes, modest:** the calibration procedure (sizes, warm-up, margin, bounds, agreement across ranks) and its validation against the L0 sweep | one-off time at start-up (target < 1 s, measured and reported), no per-message cost |
| **L2 — online adaptation** (`MV2_ODP_EXT_ADAPTIVE=online`) | per-size-class feedback: choose the cheaper path from measured costs, with exploration, hysteresis and a fallback to the L0/L1 threshold | yes (≈ 300 lines) | **Yes — the principal algorithmic part:** a cost-feedback selector for copy-vs-zero-copy under implicit ODP, coupled to the state of E1 | per message: two timestamps and an update (≈ 50–150 ns, predicted); exploration regret (Sec. 5.3) |

If L0 captures the benefit (Sec. 9, step 0), the report states that L1/L2 add little; if L1 captures it, L2 is reported as not needed.

## 1. The problem, with our data
The paper offers two fixed schemes: **Basic** (packetized rendezvous: data is copied through pre-registered intermediate buffers) and **Optimal** (zero-copy rendezvous on a second set of QPs, with a prefetch at both ends). It reports Optimal matching Pin-down at 256 KB **[paper: 40.04 µs vs 40.54 µs; 11 782.62 vs 11 782.91 Mbps]**. On this platform, with the final build and paper settings, **neither scheme is best over the whole rendezvous range** **[measured, job 35390, 3 repetitions, ratio to Pin-down]**:

| size | latency Basic | latency Optimal | bandwidth Basic (slowdown) | bandwidth Optimal (slowdown) |
|---|---|---|---|---|
| 16 KB | 1.25× | 2.11× | 1.03× | 3.22× |
| 32 KB | 1.22× | 2.07× | 1.02× | 2.33× |
| 64 KB | 1.19× | 1.74× | 1.03× | 1.64× |
| 128 KB | 1.14× | 1.48× | 1.08× | 1.37× |
| 256 KB | 1.09× | 1.33× | 1.12× | 1.17× |
| 512 KB | 1.35× (146–276 µs, bimodal) | 1.23× | 2.19× (bimodal) | 2.15× |
| 1 MB | 1.03× | 1.21× | 2.49× (bimodal) | 1.62× |
| 2 MB | 1.40× (bimodal) | 1.25× | — | — |
| 4 MB | 1.49× | 1.35× | — | — |
- Basic is ahead in both metrics from 16 KB to 256 KB and stable there (latency SD ≤ 0.2 µs). From 512 KB it is **bimodal** (CV up to 39 %), so a copy path is unreliable for large messages on this platform.
- Graph500 sends 32 KB aggregated messages **[measured/source: job 35303 report]**: SCALE 24 Basic 1.21×, Optimal 1.40–1.51×.
- NPB FT (large all-to-all buffers): in paper settings at 64 ranks Basic is **33.5×** and Optimal **5.35×** slower than Pin-down (LU and MG: Basic ≈ Optimal ≈ 3×) **[measured, job 35302]**. Both are far from Pin-down there, but Optimal is much better than Basic.

## 2. Source verification of the decision point (offline, read-only)
Files are in `mpi_work/src/mvapich2-2.3.7-1/src/mpid/ch3/…` on the login node. Line numbers are approximate.

### 2.1 Where the protocol is chosen and how it travels
| Step | Code | Finding |
|---|---|---|
| 1. Sender picks a first protocol | `channels/mrail/src/rdma/mpid_mrail_rndv.c`, `MPID_MRAIL_RndvSend` (≈ l. 100–106) | falls back to R3 for intra-node or if `rdma_rndv_protocol != RPUT`; with `MV2_RNDV_PROTOCOL=RPUT` (as in Optimal) it stays RPUT |
| 2. Sender prepares the request | `channels/mrail/src/gen2/ibv_rndv.c`, `MPIDI_CH3I_MRAIL_Prepare_rndv` (l. 45–): "if R3 was selected in `MPID_MRAIL_RndvSend` then that decision is respected", else `protocol = rdma_rndv_protocol`; then **"Step 1.5: if `req->mrail.rndv_buf_sz <= MPIDI_CH3_R3_THRESHOLD(vc)` → `protocol = MV2_RNDV_PROTOCOL_R3`"** (≈ l. 118–127) | **this is the decision point**: it flips RPUT to R3 by size, using `rdma_inter_node_r3_threshold` for inter-node peers (`mpidi_ch3_post.h:38`). Default 4096 bytes (`ibv_param.h:363`), below our 16 KB eager limit, so it never fires today |
| 3. RTS carries the choice | `rdma/ch3_istartrndvmsg.c` l. 107: `MPIDI_CH3I_MRAIL_SET_PKT_RNDV(rndv_pkt, sreq)` | the RTS packet holds `rndv.protocol` |
| 4. Receiver adopts it | `src/ch3u_rndv.c` ≈ l. 455: `MPIDI_CH3_RNDV_SET_REQ_INFO(rreq, rts_pkt)` = `rreq->mrail.protocol = rts_pkt->rndv.protocol` (`mpidi_ch3_post.h` ≈ l. 88–90) | receiver starts with the sender's protocol |
| 5. **Receiver may re-decide** | `rdma/ch3_rndvtransfer.c`, `MPIDI_CH3_Prepare_rndv_cts` (≈ l. 100–135): `switch (rreq->mrail.protocol)`; in the **RPUT** case it calls `MPIDI_CH3I_MRAIL_Prepare_rndv(vc, rreq)` — **the same function, including the same size threshold test**, now on the receive request — then `SET_PKT_RNDV(cts_pkt, rreq)` and, if the request is still RPUT, `mv2_zsr_post_recv()` (our patch) | the **receiver can overturn** RPUT → R3 if its own threshold test fires, and it reports its final choice in the CTS |
| 6. Sender processes the CTS | `src/ch3u_rndv.c`, `MPIDI_CH3_PktHandler_RndvClrToSend` (≈ l. 655–730), then `rdma/ch3_rndvtransfer.c`, `MPIDI_CH3_Rndv_transfer` (≈ l. 313): `switch (req->mrail.protocol)` where `req` is the **sender's own request**; the `R3` case does `MPIU_Assert(rndv->protocol == MV2_RNDV_PROTOCOL_R3)` | **the sender does not copy the protocol from the CTS**; it dispatches on the value it chose at step 2. Only a special case (one-sided over shared memory, l. 717–721) rewrites `sreq->mrail.protocol` and `cts_pkt->rndv.protocol` to R3 |

### 2.2 What this means for E2
1. **The decision point is correct for the sender**: step 2 controls whether the sender uses the copy path (R3) or the RPUT/ZSR path, and the RTS tells the receiver. For `off` and for L0 nothing changes in the code.
2. **Consistency is not automatic.** The receiver can re-decide at step 5, and the sender does not read the CTS protocol at step 6. Consistency today holds only because both sides evaluate the **same static threshold on the same size** (`rndv_buf_sz` is the message size on both: the sender's iov length, the receiver's `recv_data_sz`) with the same environment (the launcher passes the same variables to every rank).
3. **Dangerous mismatch:** sender RPUT, receiver R3 (receiver's test fires, CTS says R3) → the sender runs the RPUT/ZSR path (`mv2_zsr_try_send`) while the receiver posted **no ZSR receive** and expects packetized data → RNR on the second QP (infinite retry) or data on the wrong QP: **a hang or corruption**. The reverse (sender R3, receiver RPUT) cannot occur because the receiver starts from the RTS value and only moves RPUT → R3.
4. **Consequences for the design:**
   - **L0** (identical threshold on all ranks, same size on both sides) is consistent by construction, but E2 adds a **start-up agreement check** that every rank has the same threshold value (reduce and compare; abort/fallback to `off` on mismatch), because a rank with a different environment would break the argument.
   - **L1** (calibrated `T`) is consistent only if every rank uses the **same** `T`: rank 0's result is broadcast before the first message; no rank uses a local value.
   - **L2** (decisions depend on sender-local state) requires making the **sender authoritative**: in `online` mode the receiver's `Prepare_rndv` skips its own threshold test for requests created from an RTS (`rreq` type), i.e. adopts the RTS protocol unchanged; and the sender's CTS handler gets a **consistency guard**: if `cts_pkt->rndv.protocol != sreq->mrail.protocol`, either convert an RPUT sender to R3 when the CTS says R3 (the existing SMP branch already does exactly this conversion, l. 717–721: `sreq->mrail.protocol = R3; MPIDI_CH3I_MRAIL_FREE_RNDV_BUFFER(sreq)`) or abort loudly with both values — never continue silently.
5. **Where the E2 code would run:** `Prepare_rndv` executes on **both** sides (steps 2 and 5), so the new decision function must know whether it was called for a send or a receive request (`MPIDI_Request_get_type(req)`), or be passed that as an argument.
6. **Scope restriction:** only inter-node, contiguous or packed point-to-point rendezvous. Intra-node (`IS_VC_SMP`), one-sided RMA rendezvous (`MPIDI_CH3_PKT_RMA_RNDV_*`, which also use this function) and RGET are untouched.
7. **`MV2_R3_THRESHOLD` alone does not control inter-node messages**: the macro `MPIDI_CH3_R3_THRESHOLD(vc)` reads `rdma_inter_node_r3_threshold` for inter-node peers, which only `MV2_INTER_NODE_R3_THRESHOLD` sets (`ibv_param.c` ≈ l. 2302–2306; values ≤ 0 are replaced by 4096). The sweep must use `MV2_INTER_NODE_R3_THRESHOLD`.
8. **Still to verify at run time (zero-code job):** that in Optimal mode a message ≤ T takes the same packetized path as Basic (vbuf regions prefetched at pool creation, no ZSR post): the stats line (`zsr_sends`, `prefetches`) must drop to the vbuf-only values for messages ≤ T, and the data checks must pass.

## 3. Initial threshold `T0` — from existing data, not claimed optimal
- **Candidate `T0 = 256 KB`.** Job 35390 (paper settings): 256 KB is the **largest measured size at which the copy path is ahead of zero-copy in both latency (1.09× vs 1.33×) and bandwidth (1.12× vs 1.17×) and is still stable**; from 512 KB Basic is bimodal and its advantage disappears (latency 1.35× vs 1.23×, bandwidth tie).
- The bandwidth margin at 256 KB is small, and earlier tuned-variant data (job 35259) put the crossover between 128 KB and 256 KB **[measured, roadmap F4]**. `T0` is a hypothesis; the sweep `T ∈ {64 KB, 128 KB, 256 KB, 512 KB}` decides, and the result is reported as "the best of the tested values", not as an optimum.

## 4. Modes (runtime; default `off`)
`MV2_ODP_EXT_ADAPTIVE=off|static|calibrate|online`
- `off` — reproduction behaviour; no E2 code path executed beyond one branch.
- `static` — equivalent to L0 plus statistics (path histogram) and the agreement check; `T` from `MV2_ODP_EXT_ADAPTIVE_T`.
- `calibrate` — L1.
- `online` — L2.
All modes keep the eligibility rule: inter-node point-to-point, size above the eager threshold (16 KB), not RMA, not RGET.

## 5. The levels in detail
### 5.1 L0 — static tuning (not ours)
Sweep `MV2_INTER_NODE_R3_THRESHOLD` over the values above on the frozen install; select by the criteria of Sec. 9; record in the report as a tuned configuration of MVAPICH2.

### 5.2 L1 — start-up calibration (ours, modest)
```
calibrate():                                  # once, after connection set-up, before user code
    for size s in {16K, 32K, 64K, 128K, 256K, 512K, 1M}:
        warm both paths (touch buffers, first iterations discarded)
        t_copy[s] = median latency of a ping-pong forced to R3       # between ranks 0 and 1 of a node pair
        t_zc[s]   = median latency of a ping-pong forced to RPUT/ZSR
    T = largest s such that for all s' <= s : t_copy[s'] <= t_zc[s'] * (1 + margin)   # margin default 3 %
    T = clamp(T, 16 KB, 4 MB)
    broadcast T from rank 0; every rank asserts equality (Sec. 2.2 item 4)
    on any timeout or inconsistency: T = T_static (from MV2_ODP_EXT_ADAPTIVE_T) or protocol off
```
- **Overhead:** 7 sizes × 2 paths × ≈ 200 iterations; predicted 0.2–1 s once per run on this platform **[prediction; measured and reported]**. Needs a way to force a protocol per message (an internal flag on the request); this is inside the extension patch.
- **Weakness:** one node pair is assumed representative; on a heterogeneous network it is not. Documented.

### 5.3 L2 — online adaptation (ours, the algorithmic part)
```
size_class(n) = floor(log2(n))                   # 15..22 for 32 KB .. 4 MB
state[class]  = { ewma_copy, ewma_zc, n_copy, n_zc, choice }
choose(n):                                       # sender only
    k = size_class(n)
    if n outside [T_MIN, T_MAX]:       return static_choice(n)
    if n_copy[k] < WARM or n_zc[k] < WARM:  return the path with fewer samples      # initial exploration
    if every EXPLORE-th message of class k:  return the other path than choice[k]   # keep measuring
    return choice[k]
on local completion of a send of class k on path p, with d = t_done - t_rts:
    d_f = min over the last M samples of (class k, path p)                          # robust to a late receiver
    ewma[p][k] = (1-a) * ewma[p][k] + a * d_f
    if ewma_copy < ewma_zc * (1-h): choice[k] = COPY
    elif ewma_zc < ewma_copy * (1-h): choice[k] = ZEROCOPY                          # hysteresis h = 5 %
guard: if choice flips > F times per 1000 messages for a class, or the samples' spread is large,
       freeze that class at static_choice for the rest of the run
```
- **Cost signal is imperfect:** the sender-side duration `RTS → local completion` includes the time a late receiver takes and application skew; the min-filter reduces but does not remove this, and for overlapped non-blocking patterns the measure is not the communication cost. This is why L2 is bounded by the L0/L1 choice and why the guard exists.
- **Overhead (predicted, to be measured):** per message two timestamps (`rdtsc`-class reads, tens of ns) and one table update, ≈ 50–150 ns; memory ≈ 8 classes × < 100 bytes.
- **Exploration regret:** with exploration rate `ε = 1/EXPLORE` (default 1/64) and the slower path costing `ρ` times the faster one, the expected extra time is about `ε·(ρ−1)` of the class's communication time: for `ρ = 1.7` (Optimal vs Basic at 16 KB) ≈ 1.1 %, for `ρ = 1.1` ≈ 0.2 %. This is a real cost of L2 and is reported with the result.
- **Rashti–Afsahi comparison (read in full text):** they adapt a speculative RDMA-Read/Write rendezvous for overlap, per message envelope, with a usage-factor threshold (80 % in their evaluation) and a decision flag piggy-backed on the RTS. L2 reuses the architecture (statistics per key, threshold with hysteresis, sender decision signalled in the RTS) for a different decision (copy vs zero-copy), a different metric (measured cost) and a different platform (InfiniBand, implicit ODP).

## 6. Interaction with E1
Zero-copy's cost is dominated by the per-message prefetch (29–47 µs). With E1 on and reused buffers the zero-copy path becomes cheaper and the best `T` moves down. Therefore `T` is determined **with and without E1**, E1 is implemented first, and L1/L2 observe the state they run in (with E1 on, they measure the cheaper zero-copy path).

## 7. Unit tests and failure cases (prepared; not yet written as code)
### 7.1 Unit tests (pure C, no MPI, run on the login node)
| # | Test | Expected |
|---|---|---|
| U1 | decision function at `T−1`, `T`, `T+1`, `0`, `16 KB`, `4 MB`, `> 4 MB`, bound edges | `size <= T` → COPY, else ZEROCOPY (`<=` as in the existing test), bounds respected |
| U2 | L1 selection from synthetic latency tables: copy always faster; zero-copy always faster; one crossover; two crossovers (non-monotone); noise within the margin | `T` = largest size of the leading copy-faster run; monotone rule (Sec. 5.2); clamp applied |
| U3 | L2 state machine with scripted costs: stable winner, winner change, equal costs, alternating costs | converges within a bounded number of messages; no flip inside the hysteresis band; guard freezes on flipping |
| U4 | exploration schedule with a fixed seed | exactly `⌊N/EXPLORE⌋` explorations; never explores outside bounds |
| U5 | min-filter and EWMA arithmetic, overflow of timestamps, a clock that goes backwards | no negative durations, no overflow, sample discarded |
| U6 | **sender/receiver agreement harness:** simulate 10^6 random (size, state, T) tuples through the sender decision and the receiver's adopt-the-RTS rule (`online`), and through the symmetric static test (`static`, `calibrate`) | the CTS protocol always equals the RTS protocol |
| U7 | agreement check on `T`: ranks with different values | detected, falls back to `off` with a message |
| U8 | CTS guard: (sreq RPUT, CTS R3) → conversion path; (sreq R3, CTS RPUT) and any other pair → abort with both values | as specified |

### 7.2 Failure cases for the MPI-level tests (extension build, jobs need approval)
- Messages of `T−1`, `T`, `T+1` bytes and 4 KB-unaligned sizes; zero-length and `eager ± 1` sizes.
- **Truncated receive** (receive buffer smaller than the message), receive buffer **larger** than the message, **non-contiguous** datatypes (vector, indexed) on the send side, the receive side and both.
- `MPI_ANY_SOURCE`, `MPI_ANY_TAG`, unexpected-message path (RTS before the receive is posted) and expected path.
- `MPI_Isend`/`MPI_Irecv` windows of many outstanding messages of mixed classes; persistent requests; `MPI_Sendrecv` between two ranks (symmetric traffic).
- Different `T` on one rank (injected through the environment of one rank): must be detected at start-up.
- Calibration failures: a timeout, a rank that does not answer, a flat or noisy latency table (no crossover), `T` at a bound.
- Clock failures: a timestamp source that stalls or goes backwards (L2).
- One-sided put/get with rendezvous sizes and intra-node messages around `T` (must behave as without E2).
- Fault injection: force a (sender RPUT, receiver R3) mismatch in a debug build and confirm the guard aborts or converts rather than hanging.
- Each test verifies the **received data** (pattern check), not only completion.

## 8. All-extensions-disabled mode
- Every new setting defaults to off; with `off` no new branch changes protocol selection, and the extra statistics line is printed only when an extension is enabled, so the reproduction stats output is byte-identical.
- **Two safeguards:** (1) a compile-out build (`-DMV2_ODP_EXT=0`) whose preprocessed `ibv_priv.c` and `ibv_rndv.c` can be diffed against the reproduction's, which proves equivalence by construction; (2) a runtime regression gate on the extension build with everything off: the A1 job (Fig. 11, four schemes, 3 repetitions) inside the A1 min–max (the ±3 % widened rule is a validation gate, not statistical equivalence), data checks pass, NPB class A verifies at small scale.

## 9. Evaluation (an experimental target, not a guarantee)
- **Target, to be tested and reported either way:** for each workload, E2's result is **within run-to-run variation of the better of Basic and Optimal, or better**. This is a hypothesis. It is **not** guaranteed by the design: the decision uses imperfect information (sizes only for L0/L1, a noisy sender-side cost for L2), the copy path is bimodal above 512 KB, and a threshold chosen on micro-benchmarks need not suit an application.
- **Step 0 — zero code, frozen build (needs approval; 2 nodes, ≈ 25 min):** the A1 job pattern with Optimal and `MV2_INTER_NODE_R3_THRESHOLD ∈ {64K, 128K, 256K, 512K}`, paper settings otherwise, 3 repetitions, 16 KB–4 MB. This is L0, labelled as a tuned MVAPICH2 configuration, and verifies Sec. 2.2 items 7–8.
- Then L1 and L2 on the extension build: micro (OSU latency/bandwidth, multi-pair, mixed-size loop) and applications (Graph500, NPB class B) — see `EXTENSION_IMPLEMENTATION_AND_EVALUATION_PLAN.md` for the hypotheses and criteria per experiment.
- **Baselines in every table:** Pin-down, paper-settings Basic and Optimal, the best diagnostic variant per workload, L0 at the best tested `T`, then L1 and L2 (so the gain attributable to our code is separated from the gain of the existing knob).

## 10. Affected files (extension branch only)
- `src/mpid/ch3/channels/mrail/src/gen2/ibv_rndv.c` — the decision in `MPIDI_CH3I_MRAIL_Prepare_rndv()` (Step 1.5), plus the send/receive distinction and the receiver's adoption rule for `online`.
- `src/mpid/ch3/channels/mrail/src/gen2/ibv_priv.c` — settings, path histogram, calibration, state table, statistics.
- `src/mpid/ch3/src/ch3u_rndv.c` — the CTS consistency guard in `MPIDI_CH3_PktHandler_RndvClrToSend` (needed only for `online`).
- `online` only: `…/rdma/ch3_istartrndvmsg.c` (RTS timestamp) and the send-completion paths for R3 and for the ZSR FIN-less completion (`mv2_zsr_progress`) to record `t_done`.
- Delivered as `mpi/patches_ext/0011-ext-e2-adaptive-rndv.patch` (after `0010` if both are applied); new tests `mpi/tests/ext/e2_decision_unit.c`, `mixed_size_bench.c`, `e2_failure_cases.c`; `cluster_scripts/ext_*.pbs`; `analysis/ext_*.py`.
- Settings: `MV2_ODP_EXT_ADAPTIVE`, `MV2_ODP_EXT_ADAPTIVE_T`, `MV2_ODP_EXT_ADAPTIVE_MARGIN=3`, `MV2_ODP_EXT_ADAPTIVE_EXPLORE=64`, `MV2_ODP_EXT_ADAPTIVE_BOUNDS=16K:4M`.

## 11. Complexity, dependencies, risks
- **Complexity:** L0 none; L1 ≈ 150 lines + a forced-protocol flag; L2 ≈ 300 lines + timing hooks + the CTS guard. About 1 week for L1, 1 week for L2.
- **Depends on:** the freeze/tag/branch (code), the zero-code L0 job, E1 for the combined study.
- **Risks:** (1) L0 may capture all the benefit, leaving little for L1/L2; (2) the sender/receiver consistency (Sec. 2.2) is the main correctness risk, mitigated by the agreement check, the receiver adoption rule and the guard; (3) the copy path is bimodal at ≥ 512 KB; (4) the sender-side duration is a poor cost signal under overlap; (5) Graph500's gain is bounded by Basic (≈ 1.2× in paper settings), below `pf0`; (6) `T` depends on the platform and, through E1, on the configuration.
