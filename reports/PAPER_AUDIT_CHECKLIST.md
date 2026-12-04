# Paper audit checklist — Li et al., HiPC 2017, against our reproduction

_Started 2026-12-05 after a full re-read of the paper. Updated as experiments complete. Status legend:_
- **R** fully reproduced
- **IM** implemented, not yet adequately measured
- **MM** measured, not matching the paper
- **NI** not yet implemented
- **BL** blocked by a verified hardware/software limitation (with the evidence)

Evidence: job reports in `reports/`, decisions in `DECISIONS.md`.

## A. Tables and figures

| Item | Paper content | Our status | Evidence / next step |
|---|---|---|---|
| Table I | Implicit-ODP: send/recv yes, RDMA read/write **no**, no pinning, page in/out, prefetch, whole address space | **R** | Implicit key with remote access is rejected; local-only accepted (D-028). Send/recv work at MPI level (jobs 35251/35252). |
| Fig. 1–2 | Pin-down vs ODP memory (concept) | **R** (concept) | Pinned-memory counters: Pin-down peak 100.7 MB/process vs 0 MB implicit (job 35252). |
| Fig. 3 | Page-fault and invalidation flow (HCA → driver → kernel) | **R** (observed) | Driver counters `num_page_faults`, `num_invalidations` change as described (job 34026). At MPI level they are now printed per run (patch `7184d67`, job 09). |
| Fig. 4a | Verbs latency, Pin-down vs Implicit-ODP, 1 000 iterations without warm-up: jumps at 2 B and > 8 KB | **R** (qualitative) | Job 34026: first-iteration fault cost at the first size and ≥ 8 KB; medians equal. |
| Fig. 4b | Verbs bandwidth, same trend | **R** (qualitative) | Job 34026: ODP dip at 8 KB; −0.7 % at 1 MB. |
| Fig. 5 | Pages loaded by faults: 2 for 2 B–4 KB, then size/4 KB | **R** | Job 34026: 2 → 512 pages, one fault event per side. |
| Fig. 6 | 1 MB per-iteration latency: 1st iteration 2 500 µs, then 150 µs; smaller RNR timer ("Tuned") reduces the 1st | **R** (mechanism) | Job 34026: 1.1–5.8 ms, growing with the RNR timer code 1→17; 270 µs afterwards. |
| Fig. 7 | MVAPICH2 structure: eager/rndv over Pin-down/Explicit or Implicit, registration cache | **R** (implemented) | Patched MVAPICH2 2.3.7 (D-027). |
| Fig. 8 | Eager protocol over preallocated buffers registered with the implicit key | **R** | vbuf pools on the implicit key; data check PASS; small-message latency 0.85–1.0× Pin-down (job 35252). |
| Fig. 9 | Basic: packetized rendezvous over send/recv, chunks into preallocated buffers | **R** (implemented) / **MM** (performance) | MVAPICH2 R3 on the implicit key. 256 KB: paper 1.27× Pin-down latency, ours 1.40×. |
| Fig. 10a | RDMA-write rendezvous (Pin-down, Explicit-ODP + prefetch) | **R** | MVAPICH2 RPUT; Explicit-ODP = Pin-down 1.00–1.01× (job 35252). |
| Fig. 10b | Optimal: RTS → receiver posts the user buffer on a **second QP set** + prefetch → CTS → sender prefetch + IB send; zero copy | **R** (implemented) / **MM** (performance) | ZSR (D-027), data check PASS. 256 KB: paper 0.99× Pin-down latency, ours 1.36× (paper prefetch). Under investigation (section C). |
| Table II | Legend: Pin-down, Explicit-ODP, Implicit-ODP-Basic, Implicit-ODP-Optimal | **R** | Same four schemes as MVAPICH2 runtime settings (D-027). |
| Fig. 11a | OSU latency: equal below 16 KB; Basic +20 % at 256 KB; Optimal = Pin-down | **R** below 64 KB; **MM** above | Job 35252. |
| Fig. 11b | OSU bandwidth: Basic −34 % at 256 KB; Optimal = Pin-down (+30 % vs Basic) | **MM** | Job 35252: Basic −1.5 % at 256 KB but −37 % at 1 MB; Optimal −15 % at 256 KB. |
| Fig. 12a | NPB class B (CG, EP, FT, IS, MG, LU; SP missing) + AWP-ODC + Graph500, **128 processes** | **NI** → in progress | NPB 3.4.2 build + smoke job 10 (approved). 128 processes = 8 nodes × 16 (whole cluster), needs approval. |
| Fig. 12b | Same with **256 processes** | **BL** | The cluster has 8 × 20 = 160 cores. At most a reduced-scale analogue is possible. |
| Fig. 13 | Pinned buffer size per job: Pin-down ~2.3 GB (128 procs), Explicit 172 MB, Implicit 0 | **IM** | Per-process counters exist (2-process result **R**); the application-level sum comes with the NPB runs. |

## B. Algorithms and mechanisms

| Mechanism | Status | Evidence / gap |
|---|---|---|
| One implicit registration of the whole address space at MPI_Init | **R** | 1 registration per process (job 35252). |
| Registration cache removed (no dreg lookups) | **R** | 0 cache hits/misses; all rendezvous buffers bypass `dreg`. |
| Preallocated eager buffers, unpinned under implicit ODP | **R** | VmPin 8.1 MB (driver/runtime) vs 108.8 MB Pin-down. |
| Explicit-ODP baseline: only preallocated buffers pinned + prefetch | **R** (approximation) | The SC16 design [7] is not public; ours: user buffers ODP-registered through the cache + prefetch, vbufs pinned (20 MB/process). |
| Second QP set used only for zero-copy rendezvous | **R** | One extra RC QP per remote peer; no preposted buffers on it. |
| Prefetch after RTS/CTS ("asynchronous best-effort hint") | **MM** / platform difference | `ibv_exp_prefetch_mr` **blocks** on our driver (0.6–200 µs per call, job 34029), so the paper's assumption does not hold. Variants: early sender prefetch (mode 2), asynchronous helper thread (mode 3), none (mode 0). Job 09. |
| Page-fault handling via RNR NAK; RNR timer tuning (Fig. 6 "Tuned") | **R** at verbs level; **IM** at MPI level | MVAPICH2 default RNR timer code 12 = 0.64 ms per receiver-side fault. Job 09 compares code 12 vs 1 with fault/invalidation counters. |
| Invalidations (OS reclaims/moves pages) | **IM** | NUMA balancing is on (job 34029). Counters per run in job 09. Kernel settings may not be changed (rule). |
| Fewer page faults with Optimal than Basic (Sec. V-C) | **NI** (measurement) | Counters in job 09 / NPB runs. |

## C. Open gaps being worked on (cycle: identify → classify → fix → check → measure → compare)

1. **Optimal large-message gap** (1.36–2.04× Pin-down latency, job 35252). Hypotheses: (a) blocking prefetch on the critical path; (b) RNR waits of 0.64 ms after receiver-side faults; (c) invalidations (NUMA balancing). Job 09 separates (a) and (b) and records the counters for (c).
2. **1 MB bump for every implicit variant**: (b) or (c) expected. Job 09 counters.
3. **64-buffer round robin slower under ODP** (also Explicit-ODP): (c) expected. Job 09 counters.
4. **Basic large-message performance** (paper: copy overhead; ours: plus RNR?): job 09.
5. **Applications**: NPB (in progress), Graph500 (public reference code, to build), AWP-ODC (AWP-ODC-OS public release to be checked).
