# E2 design — adaptive copy vs zero-copy rendezvous ("Implicit-ODP-Adaptive")

_Offline design, 2026-12-10. **Not implemented.** No job was run for it; no reproduction source or result was touched. Tags as in E1: **[source]**, **[measured]**, **[paper]**, **[to verify]**, **[prediction]**._

## 1. The problem, with our data
The paper offers two fixed schemes: **Basic** (packetized rendezvous: data is copied through pre-registered intermediate buffers) and **Optimal** (zero-copy rendezvous on a second set of QPs, with a prefetch at both ends). It reports Optimal as matching Pin-down at 256 KB **[paper, Sec. V-A: 40.04 µs vs 40.54 µs; bandwidth 11 782.62 vs 11 782.91 Mbps]**. On this platform, with the final build and paper settings, **neither scheme is best over the whole rendezvous range** **[measured, job 35390, 3 repetitions, ratio to Pin-down]**:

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
- Basic is ahead in both metrics from 16 KB to 256 KB, and it is stable there (latency SD ≤ 0.2 µs). From 512 KB it is **bimodal** (CV up to 39 %), so a copy path is unreliable for large messages on this platform **[measured]**.
- Graph500 sends 32 KB aggregated messages (AML buffers) **[measured/source: job 35303 report]**, which falls in the range where Basic wins: SCALE 24 Basic 1.21×, Optimal 1.40–1.51× **[measured]**.
- NPB FT (large all-to-all buffers) goes the other way: in paper settings at 64 ranks Basic is **33.5×** and Optimal **5.35×** slower than Pin-down (LU and MG: Basic ≈ Optimal ≈ 3×) **[measured, job 35302]**. Both are far from Pin-down there, but Optimal is much better than Basic. A single global scheme is therefore not best for both Graph500 and FT.

## 2. A finding that changes the plan: a static size threshold already exists in MVAPICH2
- **[source]** `MPIDI_CH3I_MRAIL_Prepare_rndv()` (`gen2/ibv_rndv.c`) sets `protocol = R3` (the copy path) whenever `rndv_buf_sz <= MPIDI_CH3_R3_THRESHOLD(vc)`, and the receiver's CTS handler dispatches on `rreq->mrail.protocol`, which the receiver takes from the sender's RTS (`ch3_rndvtransfer.c`: `switch (rreq->mrail.protocol) { case R3 … case RPUT … }`; `ibv_rndv.c`: "if R3 was selected in MPID_MRAIL_RndvSend then that decision is respected"). The threshold is the runtime parameter **`MV2_INTER_NODE_R3_THRESHOLD`** (`MV2_R3_THRESHOLD`).
- **Consequence:** the *static* version of E2 — "copy up to T bytes, zero-copy above" — is already available as a **pure configuration** of the validated build: `MV2_ODP_MODE=implicit MV2_RNDV_PROTOCOL=RPUT MV2_ODP_ZSR=1 MV2_INTER_NODE_R3_THRESHOLD=T`. **E2-static is therefore not a code contribution.** Whether the R3 path inside Optimal mode behaves exactly like Basic's path (prefetched vbuf regions, no ZSR post) is **[to verify]**: check the stats line (`zsr_sends`, `prefetches` fall for messages ≤ T) and the data checks.
- **What E2 can genuinely add** (the design below): (a) automatic choice of T per platform instead of a hand-tuned constant; (b) decisions that depend on the *measured* cost of each path on this node/peer and adapt when it changes; (c) a decision that accounts for E1 (see Sec. 6). If the cheap experiment of Sec. 7 step 0 shows that a fixed T already captures the benefit, the report must say that E2's adaptive part adds little.

## 3. Mechanism (decision at the sender, receiver follows)
- **Where:** the sender's `MPIDI_CH3I_MRAIL_Prepare_rndv()` in `ibv_rndv.c`, at the existing R3-threshold test. The RTS carries the chosen protocol; the receiver already follows it. No new handshake, no agreement problem, no change to the receiver, to the second QP set, or to the wire format.
- **Modes (runtime):** `MV2_ODP_EXT_ADAPTIVE=off|static|auto|dynamic` (default `off`).
  - `off`: unchanged reproduction behaviour (the original global protocol, `MV2_R3_THRESHOLD` untouched).
  - `static`: threshold `T` from `MV2_ODP_EXT_ADAPTIVE_T` (initial value `T0`, Sec. 4). Equivalent to the configuration above, plus statistics (path histogram).
  - `auto`: `T` is calibrated once at start-up per node pair class (Sec. 5.1).
  - `dynamic`: `T` per size class is updated from measurements (Sec. 5.2). Always bounded and with a fallback to `static`.
- **Eligibility:** only inter-node, contiguous messages with `size > eager threshold (16 KB)`; intra-node, non-contiguous, and anything that already uses R3 is untouched.

## 4. Initial threshold `T0` — from existing data, not claimed optimal
- **Candidate `T0 = 256 KB`.** Reason (job 35390, paper settings): 256 KB is the **largest measured size at which the copy path is ahead of zero-copy in both latency (1.09× vs 1.33×) and bandwidth (1.12× vs 1.17×) and is still stable**; from 512 KB Basic becomes bimodal and its advantage disappears (latency 1.35× vs 1.23×, bandwidth tie). Zero-copy wins at 4 MB (1.35× vs 1.49×).
- **The bandwidth margin at 256 KB is small (1.12× vs 1.17×)**, and earlier variant data (job 35259, tuned variants) put the crossover between 128 KB and 256 KB **[measured, roadmap F4]**. So `T0` is a hypothesis: the sweep `T ∈ {64 KB, 128 KB, 256 KB, 512 KB}` is part of the evaluation, and the final value is whatever the experiment supports.
- **Predicted effect (not measured):** Graph500 (32 KB messages) takes the copy path, so it should behave like Basic (1.21× SCALE 24, paper settings; ≈ 1.04× with `rnr1_mpl_mma`), i.e. better than Optimal's 1.40–1.51× but **not better than `pf0`** (≈ Pin-down level, job 35357). NPB FT, with messages far above 256 KB (to be confirmed from the message-size histogram), keeps Optimal's behaviour (5.35× Pin-down in paper settings; E2 does not fix that, E1 or the diagnostic variants address it). The honest claim to test is **"never worse than the better of Basic and Optimal per workload"**, not "better than both".

## 5. Adaptive variants
### 5.1 `auto`: start-up calibration
- At `MPI_Init`, after connection setup, ranks 0 and 1 of each node pair class (same-switch partners; on this cluster a single class) run a short ping-pong at sizes `{16 K, 32 K, 64 K, 128 K, 256 K, 512 K, 1 M}` on both paths and fix `T` at the largest size where copy is not slower than zero-copy by more than a margin `m` (default 3 %), broadcast to all ranks.
- Cost: ≈ 7 sizes × 2 paths × ≈ 200 iterations ≈ 0.2–1 s once per run **[prediction]**; must be reported, and can be disabled. Risk: the calibration itself runs with cold pages and may favour copy; it warms the buffers first and discards the first iterations.

### 5.2 `dynamic`: online feedback (Rashti–Afsahi pattern, adapted)
```
size_class(n) = floor(log2(n))                      # 15..22 for 32 KB .. 4 MB
state[class] = { ewma_copy, ewma_zc, n_copy, n_zc, choice }
choose(n):
    k = size_class(n)
    if n <= T_MIN or n > T_MAX:  return static_choice(n)         # bounds [16 KB, 4 MB]
    if n_copy[k] < WARM or n_zc[k] < WARM:  return the path with fewer samples   # exploration
    if rand() < 1/EXPLORE:  return the other path than choice[k]                  # keep measuring
    return choice[k]
on completion of a send of class k on path p, with duration d = t_done - t_rts:
    d_f = min-filter over the last M samples                                      # robust to late receivers
    ewma[p][k] = (1-a) * ewma[p][k] + a * d_f
    if ewma_copy < ewma_zc * (1 - h): choice[k] = COPY
    elif ewma_zc < ewma_copy * (1 - h): choice[k] = ZEROCOPY                      # hysteresis h = 5 %
    else keep choice[k]
guard: if the choice flips more than F times per 1000 messages, or variance is high,
       freeze at static_choice for this class.
```
- **Signal caveat:** the sender-side duration `RTS → local completion` includes waiting for a late receiver and application skew. The min-filter reduces this, but for non-blocking overlap patterns the measure is not the communication cost. That is why `dynamic` is a stretch goal behind `static`/`auto`, and is bounded by the static choice.
- **Rashti–Afsahi comparison (read in full):** they adapt a *speculative* RDMA-Read/Write rendezvous for overlap and stop speculating for a message envelope when the percentage of used RTR messages falls under a threshold (80 % in their evaluation), with the decision flag piggy-backed on the RTS. E2 uses the same architecture (statistics per key, threshold, decision by the sender, signalled in the RTS) but decides between *copy and zero-copy* by measured cost, on InfiniBand with implicit ODP.

## 6. Interaction with E1
Zero-copy's cost is dominated by the per-message prefetch (29–47 µs, F1). E1 removes most of it for reused buffers, so with E1 on the zero-copy path becomes cheaper and the best `T` moves **down**. Consequently: calibrate and report `T` **with and without E1**; implement E1 first; evaluate E2 alone, E1 alone and E1 + E2.

## 7. Evaluation plan
0. **Step 0 — zero code, frozen build (needs approval; 2 nodes, ≈ 25 min):** the A1 job pattern with Optimal + `MV2_INTER_NODE_R3_THRESHOLD ∈ {64 K, 128 K, 256 K, 512 K}` (paper settings otherwise), 3 repetitions, 16 KB–4 MB. It yields the data-driven `T`, shows what E2-static achieves with no code, and verifies Sec. 2. **It does not depend on the freeze of the extension branch** (no code change) but it must run on the frozen install and be labelled as a diagnostic variant.
1. Correctness: the unchanged data checks and verifications (`mpi_rank_map`, OSU data check, NPB class A/B verification, Graph500 validation) with messages at `T−1`, `T`, `T+1` bytes and 4 KB-unaligned sizes; both ranks must take the same path (path histogram on both sides equal to the RTS decisions).
2. Micro: OSU latency/bandwidth 16 KB–4 MB, multi-pair bandwidth, a 3-size mixed-message loop (to show per-message switching).
3. Applications: Graph500 SCALE 22/24 (64 ranks) and 26 (128 ranks), NPB class B (CG, FT, IS, LU, MG; 64 and 128 ranks), 3 repetitions, min–max.
4. Baselines: Pin-down, paper-settings Basic and Optimal, best diagnostic variant (`optimal_pf0_rnr1_mpl_mma`, `basic_rnr1_mpl_mma`), E2 alone, E1 alone, E1 + E2.
5. Metrics: time/TEPS, per-size path histogram (copy vs zero-copy counts and bytes), prefetch calls, page faults/invalidations, RNR retries, CPU time in copies (from the Basic path counters), calibration time (`auto`), flips per 1000 messages (`dynamic`).
- **Acceptance:** E2 is accepted only if (i) all correctness checks pass, (ii) for every workload it is within run-to-run variation of the better of Basic/Optimal (or better), and (iii) with `off` it reproduces the A1 baseline (below).

## 8. All-extensions-disabled mode
- Every new setting defaults to off; with `MV2_ODP_EXT_ADAPTIVE=off` no new branch changes protocol selection, and the new statistics line is printed only when an extension is enabled, so the reproduction stats output is byte-identical.
- **Two independent safeguards:** (1) a **compile-out** build (`-DMV2_ODP_EXT=0`) whose preprocessed `ibv_priv.c` / `ibv_rndv.c` can be diffed against the reproduction's, which proves equivalence by construction; (2) a **runtime regression gate** on the extension build with everything off: the A1 job (Fig. 11, four schemes, 3 repetitions) must fall within the A1 min–max (the ±3 % widened rule is a validation gate, not statistical equivalence), the data checks must pass, and the A3 NPB check at small scale must verify.

## 9. Affected files (extension branch only)
- `src/mpid/ch3/channels/mrail/src/gen2/ibv_rndv.c` — the decision at the existing R3-threshold test in `MPIDI_CH3I_MRAIL_Prepare_rndv()`.
- `src/mpid/ch3/channels/mrail/src/gen2/ibv_priv.c` — settings parsing, path histogram, `auto` calibration hook, statistics line.
- `dynamic` only: `ibv_send.c` / `ch3_istartrndvmsg.c` (RTS timestamp) and the send-completion handlers for R3 and for the ZSR FIN-less completion (`mv2_zsr_progress`) to record `t_done`.
- Delivered as `mpi/patches_ext/0011-ext-e2-adaptive-rndv.patch` (after 0010 if both are applied). New (not in the reproduction build): `mpi/tests/ext/mixed_size_bench.c`, `cluster_scripts/ext_*.pbs`, `analysis/ext_*.py`.
- **Runtime settings:** `MV2_ODP_EXT_ADAPTIVE=off|static|auto|dynamic`, `MV2_ODP_EXT_ADAPTIVE_T=<bytes>` (default `T0`), `MV2_ODP_EXT_ADAPTIVE_MARGIN=3`, `MV2_ODP_EXT_ADAPTIVE_EXPLORE=64`, `MV2_ODP_EXT_ADAPTIVE_BOUNDS=16K:4M`.

## 10. Complexity, dependencies, risks
- **Complexity:** `static` ≈ 0–80 lines (statistics only); `auto` ≈ 150 lines; `dynamic` ≈ 300 lines plus timing hooks. About 1 week for static + auto, plus 1 week for dynamic, as in the roadmap.
- **Depends on:** freeze/tag/branch (for code), the verification of Sec. 2 (a zero-code job), E1 for the combined study.
- **Risks:** (1) the benefit of E2-static is already available through an existing knob, which weakens the contribution (Sec. 2); (2) the copy path is bimodal at ≥ 512 KB, so `T` must not be pushed up; (3) the sender-side duration is a poor cost signal under overlap (`dynamic`); (4) Graph500's gain is bounded by Basic (≈ 1.2× paper settings), below `pf0`; (5) `T` depends on the platform and, through E1, on the configuration.
