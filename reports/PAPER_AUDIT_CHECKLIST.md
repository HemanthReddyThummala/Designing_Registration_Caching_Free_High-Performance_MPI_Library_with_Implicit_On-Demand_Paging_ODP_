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
| Fig. 9 | Basic: packetized rendezvous over send/recv, chunks into preallocated buffers | **R** (implemented) / **MM** (performance) | MVAPICH2 R3 on the implicit key. 256 KB: paper 1.27× Pin-down latency (text also says "20 %"), ours **1.09×** (final baseline, job 35390; earlier 1.40× in job 35252, other build). |
| Fig. 10a | RDMA-write rendezvous (Pin-down, Explicit-ODP + prefetch) | **R** | MVAPICH2 RPUT; Explicit-ODP = Pin-down 1.00–1.01× (job 35252). |
| Fig. 10b | Optimal: RTS → receiver posts the user buffer on a **second QP set** + prefetch → CTS → sender prefetch + IB send; zero copy; recv completes when the data is in the buffer (no FIN) | **R** (algorithm, incl. completion without FIN since D-034) / **MM** (performance with blocking prefetch) | Job 35262: paper configuration 1.33× at 256 KB (blocking prefetch, platform difference); same mechanism without prefetch + OS variants 1.04×. `reports/JOB_35262_ZSR_COMPLETION.md`. |
| Table II | Legend: Pin-down, Explicit-ODP, Implicit-ODP-Basic, Implicit-ODP-Optimal | **R** | Same four schemes as MVAPICH2 runtime settings (D-027). |
| Fig. 11a | OSU latency: equal below 16 KB; Basic 1.27× (text: "+20 %") at 256 KB; Optimal = Pin-down | **R** ≤ 8 KB (0.97–1.00×); Optimal: **MM** in paper config (1.3–2.1×), **R** with variants from 256 KB (1.00–1.04×), residual 1.12–1.20× at 16–64 KB | **Baseline: job 35390 (A1, D-046)**, 3 reps: Basic 1.09× / Optimal 1.33× at 256 KB (paper 1.27× / 0.99×); Basic bimodal at 512 KB–2 MB. History: jobs 35259, 35262. |
| Fig. 11b | OSU bandwidth: Basic −34 % at 256 KB; Optimal = Pin-down (+30 % vs Basic) | **MM** paper config; **R** ≥ 256 KB with variants | **Baseline: job 35390 (A1)**: at 256 KB Basic 1.12×, Optimal 1.17× slower than Pin-down (paper 1.52× / 1.00×); Optimal slower than Basic at 16–256 KB, a tie at 512 KB, ahead from 1 MB. Job 35262: Optimal paper config 0.30–0.82×; `optimal_pf0_rnr1_mpl_mma` 0.94–0.99× at 256 KB–4 MB. Basic vs Optimal ordering: see job 35259. |
| Fig. 12a | NPB class B (CG, EP, FT, IS, MG, LU; SP missing) + AWP-ODC + Graph500, **128 processes** | NPB and Graph500 at **64 processes**: **MM** paper config (explained), near **R** with variants; **128 processes PENDING** (A2 → A3 → A4); AWP: **BL** (D-049) | NPB class B, 64 ranks, job 35302: 126/126 verified. Paper config 1.0–3.0× Pin-down (FT 5.35×/33.5×), caused by HCA faults after invalidations. Variants: Basic 0.84–1.00×, Optimal 0.98–1.12× (CG 1.38×). `reports/JOB_35302_NPB_CLASS_B.md`. Graph500 job 35303 (SCALE 22/24, 64 ranks, 31 validated runs): Basic 1.21–1.39× (as in the paper), Optimal 1.40–1.51× (**MM**: per-message overhead on 32 KB aggregated messages); tuned Basic 0.98–1.04×, Optimal pf3 1.24–1.27×; Optimal without prefetch 0.94–0.97× (job 35323, 1 rep, variant); `reports/JOB_35303_GRAPH500.md`, `reports/JOB_35323_35324_PF0_LEAN.md`. AWP: original build **unavailable** (documented); AWP-ODC-OS smoke = functional check only; time-boxed AWP-ODC-SGT attempt proposed (`reports/JOB22_AWP_BRIEF.md` §7). 128 processes: 7-node plan prepared (`reports/EXECUTION_PLAN_2026-12-08.md`, D-040), needs approval. |
| Fig. 12b | Same with **256 processes** | **BL** | The cluster has 8 × 20 = 160 cores. At most a reduced-scale analogue is possible. |
| Fig. 13 | Pinned buffer size per job: Pin-down ~2.3 GB (128 procs), Explicit 172 MB, Implicit 0 | **R** Pin-down vs implicit; **MM** Explicit | Class B (35302): Pin-down 715–4 642 MB, Basic/Optimal 0 MB; Explicit 715–3 454 MB, because MVAPICH2's buffer pools are pinned in Explicit too. |

## B. Algorithms and mechanisms

| Mechanism | Status | Evidence / gap |
|---|---|---|
| One implicit registration of the whole address space at MPI_Init | **R** | 1 registration per process (job 35252). |
| Registration cache removed (no dreg lookups) | **R** | 0 cache hits/misses; all rendezvous buffers bypass `dreg`. |
| Preallocated eager buffers, unpinned under implicit ODP | **R** | VmPin 8.1 MB (driver/runtime) vs 108.8 MB Pin-down. |
| Explicit-ODP baseline: only preallocated buffers pinned + prefetch | **R** (approximation) | The SC16 design [7] is not public; ours: user buffers ODP-registered through the cache + prefetch, vbufs pinned (20 MB/process). |
| Second QP set used only for zero-copy rendezvous | **R** | One extra RC QP per remote peer; no preposted buffers on it. |
| Prefetch after RTS/CTS ("asynchronous best-effort hint") | **BL** (exact behaviour) / variants measured | `ibv_exp_prefetch_mr` **blocks** on our driver: +9 to +20 µs per message at 16–256 KB (job 35262). The async helper thread (pf3) keeps the paper's prefetch points: +5 µs at small sizes, 1.01–1.02× at ≥ 1 MB (tuned). |
| Page-fault handling via RNR NAK; RNR timer tuning (Fig. 6 "Tuned") | **R** at verbs and MPI level | MVAPICH2 default RNR timer code 12 = 0.64 ms per receiver-side fault. Job 35253: Optimal 1 MB 2.04× → 1.65× with code 1; Basic 4 MB 1.24× → 1.06×. |
| Invalidations (OS reclaims/moves pages) | **R** (observed, cause found) | NUMA balancing on (job 34029) → ~1 invalidation/s; free()/munmap → tens of thousands in NPB FT. Per-process fixes, no kernel change: `mpl` + `mma` → **0** invalidations in the micro runs (job 35262). |
| Fewer page faults with Optimal than Basic (Sec. V-C) | **R** (micro) | Job 35253 bandwidth run: Basic 6 402 vs Optimal 719 faults. Application level: NPB counters (jobs 35255/35263). |

## B2. Completion criterion (2026-12-09, D-044)
The completion criterion and the list of remaining essential items (A1–A6) are in `reports/REPRODUCTION_COMPLETION_AUDIT.md`. The `pf4` / job 32 work is optional and does not block the freeze. A1 (final Fig. 11 baseline) is **done**: job 35390, `reports/JOB_35390_FIG11_BASELINE.md` (D-046). Fig. 11 in the paper is uni-directional latency (a) and bandwidth (b) only, so bidirectional bandwidth is **not part of the paper and was not measured** (D-049, `reports/A1_BIBW_AND_AWP_DECISIONS.md`); the audit row A1-bibw is closed. Provenance of every job: `reports/PROVENANCE_AUDIT.md`.

## C. Open gaps (cycle: identify → classify → fix → check → measure → compare)

| # | Gap | Status (2026-12-05 night) |
|---|---|---|
| 1 | Optimal large-message gap (1.36–2.04× in job 35252) | **Explained** (job 35262): blocking prefetch +9–20 µs/msg, FIN message (fixed, D-034), RNR 0.64 ms waits, OS invalidations. With variants 1.00–1.04× from 256 KB. Residual 1.12–1.20× at 16–64 KB (+2–3 µs): job 35324 shows it is **not** in our timed software steps (< 0.5 µs); cause unexplained. |
| 2 | 1 MB bump | **Explained**: invalidations (148–341 per run) + RNR; 0 invalidations and 1.01× with `mpl+mma+rnr1`. |
| 3 | 64-buffer degradation | **Explained / fixed by variants**: 64 KB 112 µs → 27 µs (Pin-down 24 µs). |
| 4 | Prefetch overhead | **Measured**: platform difference (blocking verb); async variant pf3. Graph500 (35303): 32 KB aggregated messages, so Optimal pays the per-message cost ~666 k times per process. Follow-up without prefetch: 35312 hung (compute07); same-day confirmation **35357** (3 reps, 18/18 validated): parity with Pin-down within run-to-run variation (mean paired ratio 0.98 / 0.975 vs paper-settings Pin-down, 1.02 / 1.00 vs like-for-like; rule met vs like-for-like, `JOB_35357_G500_PF0_CONFIRM.md`). Earlier: repeated as **35323** on compute00–03: validated, 0.97× / 0.94× Pin-down (named variant, 1 rep). Lean implementation (`zl`, D-037) measured in **35324**: ≈ 20 ns per post, negligible; prefetch is > 99 % of the paper-settings post cost (29–47 µs). `reports/JOB_35323_35324_PF0_LEAN.md`. Asynchronous prefetch: 4.5 driver queues prefetch asynchronously; 4.3 compute nodes behave as blocking (H1/H2 open); `pf3` helper inherits the rank's core in application runs; read-only diagnostic **job 35368**: the 4.3 driver is asynchronous too (`schedule_work`), but the work runs on the caller's CPU and pre-empts it (H2 supported, H1 rejected; `reports/JOB_35368_PREFETCH_DIAG.md`, D-039). `pf4` placement designed, not implemented: one helper per rank; `spare` mode only for 1-rank-per-node micro-benchmarks, `sibling` mode for applications; no `pf4` at 128 ranks (Sec. 8, D-041). **`pf4` implemented** (patch 0002, separate build `mpi_work_pf4`). Micro-benchmark job 32 (`reports/PF_MICROBENCH_PLAN.md`, D-042) ran as **35379** and stopped at the first data check (script pattern defect). compute01 has no SMT. **No measurements** (D-043). `pf4` is experimental, never the paper's result. |
| 5 | Basic large messages | Final baseline (job 35390): 1.09× latency and 1.12× bandwidth at 256 KB (paper: 51.36/40.54 µs = 1.27×, bandwidth 1.52×), bimodal at 512 KB–2 MB; tuned 1.03× (job 35259). Remaining: copy cost (expected by the paper). |
| 6 | Applications | NPB A and B verified (152 + 126 runs). Class-B gap explained (invalidations); variants close it, except Optimal on CG. Graph500 measured (35303, MM for Optimal, explained). AWP-ODC is **blocked** (original version/source unavailable; no substitute, D-049). 128-process feasibility: `reports/SCALE_128_FEASIBILITY.md`. **compute07 cannot start PBS tasks** (job 35313, D-038), so 8-node runs are blocked; the 7-node plan uses scripts 34 (A2, job 35505 queued), 35 (A3) and 26b/27b revised for A4 (24b–27b superseded or to be revised, D-047/D-049). Graph500 no-prefetch same-day confirmation **done (job 35357)**: 18/18 validated, parity with Pin-down within run-to-run variation (`reports/JOB_35357_G500_PF0_CONFIRM.md`). Fig. 12b (256 processes) **BL**: cluster has 160 cores. |
| 7 | Fig. 13 application pinned memory | **Done** (job 35302): implicit 0 MB vs Pin-down up to 4.6 GB. Explicit-ODP pins its buffer pools (MM, explained). |
