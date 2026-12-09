# Reproducing "Designing Registration Caching Free High-Performance MPI Library with Implicit On-Demand Paging (ODP) of InfiniBand" on the NHPC cluster

_Technical report, draft of 2026-12-06. Sections marked **PENDING** wait for jobs that have not finished or not yet been approved. Every number comes from a job listed in Appendix A; the per-job reports in `reports/` hold the full tables._

**Paper:** M. Li, X. Lu, H. Subramoni, D. K. Panda, HiPC 2017, pp. 62–71, DOI 10.1109/HiPC.2017.00017.

---

## 1. Summary

The paper registers the whole address space once with **implicit ODP** at `MPI_Init`. That removes the registration cache, and MPI pins no user memory. It proposes two rendezvous designs on top: **Basic** (packetized copies through pre-allocated buffers) and **Optimal** (zero-copy RTS → receiver posts the user buffer on a second QP and prefetches → CTS → sender IB SEND).

We rebuilt this inside **MVAPICH2 2.3.7** (the authors' build is not public) and ran it on 8 nodes with Connect-IB adapters.

| Result | Status |
|---|---|
| One registration per process, no registration cache, 0 MB pinned by MPI under implicit ODP | **Reproduced** (micro-benchmarks and every application) |
| Verbs-level ODP behaviour: page-fault counts, first-iteration cost, RNR timer effect, bandwidth dip (Figs. 4–6) | **Reproduced** (qualitatively; different hardware) |
| Eager range (≤ 16 KB): implicit schemes as fast as Pin-down (Fig. 11) | **Reproduced** |
| Optimal ≈ Pin-down for large messages (Fig. 11), paper configuration | **Not reproduced**: 1.33–2.07× Pin-down latency. Causes identified and measured (Sec. 6.3) |
| Optimal ≈ Pin-down with our named variants (same algorithm, no blocking prefetch, OS-side settings) | 1.00–1.04× latency from 256 KB, bandwidth 0.94–0.99× |
| Applications (Fig. 12): NPB, Graph500, AWP-ODC run correctly with all four schemes | **Correctness only.** AWP-ODC is a substitute code (AWP-ODC-OS), not the paper's. Performance (Sec. 7): paper configuration 1.0–3.0× Pin-down on NPB class B (FT 5–33×), Graph500 Basic 1.21–1.39× and Optimal 1.40–1.51×. With our named variants: NPB 0.84–1.12× (Optimal on CG 1.38×), Graph500 Basic 0.98–1.04×, Optimal pf3 1.24–1.27× and Optimal without prefetch at Pin-down level within run-to-run variation (same-day confirmation, job 35357, 3 repetitions: mean paired ratio 0.98 / 0.975 vs paper-settings Pin-down and 1.02 / 1.00 vs like-for-like Pin-down). |
| Application pinned memory (Fig. 13): Pin-down GBs vs implicit 0 | **Reproduced** for Pin-down vs implicit; Explicit-ODP differs (Sec. 7.4) |
| 256 processes (Fig. 12b) | **Blocked**: the cluster has 160 cores |

**Paper-faithful vs ours.** The library's defaults implement the paper's design. Every change that goes beyond the paper is a **separately named variant** that is switched on through environment variables, and every table names the variant it reports.

## 2. Background (short)
- **Registration (pinning).** The InfiniBand adapter (HCA) may only touch memory that is registered. Registration pins the pages, which is slow (tens of µs to ms). MPI libraries therefore keep a **registration cache**, which costs memory and complexity and keeps memory pinned.
- **On-Demand Paging (ODP).**
  - With ODP the HCA translates addresses itself and raises a **page fault** when a page is not mapped. The receiver answers the sender with an **RNR NAK** while the fault is served.
  - The kernel can take pages away again (**invalidation**).
  - *Explicit* ODP registers buffers one by one; *implicit* ODP registers the whole address space with one key.
  - A **prefetch** verb maps pages ahead of use.
- **Eager vs rendezvous.** Small messages are copied through pre-allocated buffers (eager). Large messages use a handshake and are sent without copies (rendezvous).

## 3. What we built

### 3.1 Stage 1: verbs-level benchmark and protocol prototype (2026-11/12)
- `src/verbs_pingpong.c`: latency, bandwidth, registration cost and page-fault counts for pinned, explicit-ODP and implicit-ODP memory.
- `src/proto_bench.c`: a two-process prototype of the four schemes (Pin-down, Explicit-ODP, Basic, Optimal), with full data validation.
- Result reports: `JOB_34026_VERBS_RESULTS.md`, `JOB_34027_PROTOCOL_RESULTS.md`, `FOLLOWUP_34029_34030_RESULTS.md`.

### 3.2 Stage 2: patched MVAPICH2 2.3.7 (D-027 onwards)
- **Patch:** `mpi/patches/0001-odp-registration-modes.patch`, 10 files, about 740 lines.
- **Build:** user-space, by `mpi/build_mvapich2.sh`.

| Paper scheme (Table II) | MVAPICH2 settings |
|---|---|
| Pin-down | `MV2_ODP_MODE=pin`, RDMA-write rendezvous (RPUT), registration cache |
| Explicit-ODP | `MV2_ODP_MODE=explicit`, RPUT, buffers ODP-registered through the cache + prefetch |
| Implicit-ODP-Basic | `MV2_ODP_MODE=implicit`, packetized rendezvous R3 over send/recv |
| Implicit-ODP-Optimal | `MV2_ODP_MODE=implicit`, `MV2_ODP_ZSR=1` (zero-copy send/recv rendezvous) |

- **Paper mechanisms implemented:**
  - one implicit registration at `MPI_Init`; the registration cache is bypassed;
  - pre-allocated eager/packet buffers on the implicit key, **prefetched** when allocated (Sec. IV-A/C, D-035);
  - Optimal on a **second set of RC QPs**: receiver posts the user buffer + prefetch → CTS → sender prefetch + one IB SEND;
  - receive completion **without a FIN message** (Fig. 10b, D-034).
- **Statistics:** `MV2_ODP_STATS=1` prints per process the registrations, cache lookups, pinned bytes, VmPin, zero-copy counts and node page-fault/invalidation counters.
- **Settings needed in every scheme** (identical for all, so the comparison stays fair): `MV2_USE_SRQ=0`, `MV2_USE_RDMA_FAST_PATH=0`, zero-copy collectives off, eager threshold 16 KB (D-032).

### 3.3 Named variants (our optimizations, never the default)

| token | setting | purpose |
|---|---|---|
| `pf0` / `pf3` | `MV2_ODP_ZSR_PREFETCH=0` / `3` | no per-message prefetch / the paper's prefetch points moved to an asynchronous helper thread (in application runs the helper inherits, and shares, its rank's core; a variant `pf4` with explicit helper placement is designed but not built, D-041) |
| `rnr1` | `MV2_DEFAULT_MIN_RNR_TIMER=1` | 0.01 ms RNR wait instead of 0.64 ms (paper Fig. 6 "Tuned") |
| `mpl` | `MV2_ODP_MEMPOLICY=local` | an explicit local memory policy; the kernel's NUMA balancing then skips the process (no kernel change) |
| `mma` | `MALLOC_MMAP_MAX_=0 MALLOC_TRIM_THRESHOLD_=-1` | malloc keeps freed memory, so pages are not unmapped and re-faulted |
| `fin` | `MV2_ODP_ZSR_FIN=1` | our earlier Optimal completion with a FIN message (ablation) |
| `nvp` | `MV2_ODP_PREFETCH=0` | no prefetch of the pre-allocated buffers (ablation) |

## 4. Environment vs paper

| | Paper | Ours |
|---|---|---|
| Nodes / cores | 16 nodes, up to 256 processes | 8 nodes × 20 cores (2 × Xeon E5-2630 v4), 125 GB |
| HCA | ConnectX-4 EDR 100 Gb/s | Connect-IB FW 10.10.5020, **3.97 GB/s measured** (≈ 3× slower) |
| Software | MLNX_OFED 3.4, authors' MVAPICH2 | MLNX_OFED 4.3-1.0.1.0, CentOS 7.4, kernel 3.10.0-693, MVAPICH2 2.3.7 + our patch |
| Implicit ODP | supported | **not advertised** by the device, but registration is accepted and works (page-fault counters, all data checks pass) — D-020/D-024 |
| Kernel | — | NUMA balancing on, THP always (shared cluster; we may not change them) |

## 5. Verbs level (Figs. 4–6) — job 34026
- **Fig. 5 (pages per fault): reproduced.** One fault event per side; 2 pages up to 4 KB, then size/4 KB (up to 512 pages at 1 MB).
- **Fig. 4a / Fig. 6 (first-iteration cost): mechanism reproduced.**
  - First ODP iteration: 1.4–2.6 ms.
  - At 1 MB the first iteration takes 1.1–5.8 ms and grows with the RNR timer code (1 → 17), then 270 µs. Paper: 2 500 µs, then 150 µs.
  - Steady-state medians are equal to pinned memory.
- **Fig. 4b (bandwidth dip): reproduced qualitatively.** 8 KB: 2 714 MB/s (ODP) vs 3 658 MB/s (pinned); −0.7 % at 1 MB.
- **Registration cost:** pinned 29.8 µs (4 KB) to 6.7 ms (256 MB); one implicit registration 5.9 µs.

## 6. MPI micro-benchmarks (Fig. 11, Fig. 13 idea)

> **Final Fig. 11 baseline = job 35390 (A1, D-046), `reports/JOB_35390_FIG11_BASELINE.md`.** Paper settings, validated build, 3 repetitions. The final version of this section reports all three repetitions per scheme and size (not only means) and the bimodal Basic behaviour at 512 KB–2 MB (one repetition of three differs, CV up to 39 %). Bidirectional bandwidth was not measured. The numbers below from earlier jobs are history and diagnosis.


### 6.1 Correctness
Every variant passes `mpi_odp_check`: 1 B–4 MB, fresh buffers, windows of 16 messages, unexpected messages, 0 errors (jobs 35252, 35262).

### 6.2 Paper configuration (job 35252, 2 processes)

| size | Explicit / Pin | Basic / Pin | Optimal / Pin | paper Optimal |
|---|---|---|---|---|
| 1 B – 64 KB | 1.00–1.01 | 0.85–0.96 | 0.91–1.01 | ≈ 1 |
| 256 KB | 1.00 | 1.40 | 1.36 | 0.99 |
| 1 MB | 1.00 | 1.94 | 2.04 | ≈ 1 |
| 4 MB | 1.01 | 1.24 | 1.48 | ≈ 1 |

- **Registration cache and pinning: reproduced.**
  - Basic and Optimal: 1 registration per process, 0 cache lookups, 0 MB pinned by MPI.
  - Pin-down: 100.7 MB peak.
  - Explicit-ODP: 20.4 MB (pre-allocated buffers only).

### 6.3 Why Optimal is slower here, and what fixes it (job 35262)
The mandate named four gaps. Each one was traced to a measured cause.

| Gap | Cause (evidence) | Effect | Fix (variant) |
|---|---|---|---|
| Optimal at 1.36–2.04× Pin-down | `ibv_exp_prefetch_mr` returns only after the mapping work, as observed on our compute nodes (MLNX_OFED 4.3). The paper treats prefetch as an asynchronous hint. The 4.3 driver on the compute nodes is asynchronous too: it queues the work with `schedule_work()` (source and module checked, job 35368). But the kernel runs that work on the **caller's own CPU** and pre-empts the caller, so the caller waits for it. At 1 MB the calling thread uses only 6–9 µs of CPU, but waits 49–64 µs runnable, with one involuntary context switch per call (H2 supported, H1 rejected; `JOB_35368_PREFETCH_DIAG.md`, D-039). | +9 µs (16 KB) to +20 µs (256 KB) per message | `pf0` or `pf3` |
| | Extra FIN message (our early design) | +1–3 µs per message | **fixed in the default** (D-034, paper-faithful) |
| | RNR wait 0.64 ms after receiver-side faults | 1 MB: 328 → 274 µs | `rnr1` |
| 1 MB bump | OS invalidations (NUMA balancing scan, free/munmap) → re-fault → RNR NAK; 148–341 invalidations per run | 1.21–2.21× at 1 MB | `mpl` + `mma` → **0** invalidations, 1.01× |
| 64-buffer degradation | Same invalidations; more pages in use, so more are hit | 64 KB: 112 µs vs Pin 24 µs | tuned: 27 µs |
| Prefetch overhead | Blocking prefetch costs more than the faults it saves (5 840 pages prefetched to save ~4 300 faulted pages) | — | `pf3` keeps the paper's prefetch points off the critical path (+5 µs at small sizes, 1.01–1.02× ≥ 1 MB) |

Latency, ratio to Pin-down (job 35262):

| variant | 16 KB | 64 KB | 256 KB | 1 MB | 4 MB |
|---|---|---|---|---|---|
| **optimal (paper)** | 2.07 | 1.73 | 1.33 | 2.00 | 1.50 |
| optimal_fin (ablation) | 2.33 | 1.83 | 1.35 | 2.21 | 1.55 |
| optimal_pf0 | 1.25 | 1.15 | 1.05 | 1.21 | 1.02 |
| optimal_pf3_rnr1_mpl_mma | 1.71 | 1.33 | 1.10 | 1.02 | 1.01 |
| **optimal_pf0_rnr1_mpl_mma** | 1.20 | 1.12 | 1.04 | 1.01 | 1.00 |

- Bandwidth of the best variant: 0.94–0.99× Pin-down at 256 KB–4 MB. The paper configuration reaches 0.30–0.82×.
- **Remaining gap:** 1.12–1.20× (+2–3 µs) at 16–64 KB. ~~This is the cost of the extra receive post on the second QP and polling a second CQ.~~ Corrected 2026-12-08 (job 35324): our timed software steps (receive post, send post, completion) take < 0.5 µs per message in total, so most of the gap lies outside them, in the extra handshake, the second QP or the HCA's ODP path. That split was **not measured**; the cause stays **unexplained**.
- **Lean implementation (`zl`, faithful, job 35324):** saves ≈ 20 ns per post and does not change the picture. The paper settings with lean are 2.15× at 16 KB (2.18× without). Kept off (D-037). `JOB_35323_35324_PF0_LEAN.md`.

### 6.4 Basic
- Paper: 1.20× Pin-down at 256 KB (Fig. 11a). Ours: 1.08× at 256 KB, 1.49× at 1 MB, and 1.03× with the tuned variant (job 35259).
- Basic copies through buffers. On our ≈ 3× slower link the copy cost is hidden better than in the paper.

## 7. Applications (Fig. 12, Fig. 13)

### 7.1 Set-up
- **Applications:**
  - NPB 3.4.2 (MPI);
  - Graph500 3.0.0 reference BFS;
  - AWP-ODC-OS (open successor of AWP-ODC, develop `436cc94`). We do **not** claim it is identical to the paper's AWP-ODC.
- **Shared runner:** `cluster_scripts/lib_npb_run.sh`.
- **Analysis:** `analysis/app_analyze.py`.
- **Placement:** whole nodes (`place=scatter:excl`).
- **Correctness criteria:**
  - NPB: built-in verification;
  - Graph500: built-in BFS validation of all 64 roots;
  - AWP: a non-zero receiver record, md5-identical to Pin-down.
- **Application-specific settings (D-036), the same for every scheme:**
  - Graph500: `MV2_USE_SHMEM_COLL=0`. MVAPICH2's lazy two-level communicator setup deadlocks inside Graph500's nonblocking barrier.
  - AWP: 36 ranks × 2 OpenMP threads, a 6 × 6 decomposition, `MV2_ENABLE_AFFINITY=0`, and a homogeneous medium from placeholder files.

### 7.2 NPB class A, 64 ranks (jobs 35263 and 35271) — all 152 runs verified
Time ratio to Pin-down. Job 35271 includes the vbuf-prefetch fix D-035; job 35263 predates it.

| bench | Basic (35263) | Optimal (35263) | Basic (35271) | Optimal (35271) | Basic rnr1_mpl_mma (35271) | Optimal pf3_rnr1_mpl_mma (35271) |
|---|---|---|---|---|---|---|
| BT | 1.99 | 2.82 | 1.89 | 2.46 | 0.82 | 1.12 |
| CG | 8.35 | 1.93 | 1.55 | 1.42 | 1.01 | 0.85 |
| EP | 0.93 | 0.88 | 1.58 | 0.92 | 1.45 | 1.06 |
| FT | 450 | 48.3 | **0.96** | **1.10** | 0.82 | 1.33 |
| IS | 89.6 | 108 | **0.48** | **0.48** | 0.37 | 0.41 |
| LU | 4.54 | 4.68 | 3.65 | 3.72 | 0.92 | 1.15 |
| MG | 19.3 | 17.7 | 2.90 | 3.51 | 0.67 | 1.53 |
| SP | 2.17 | 3.63 | 2.37 | 2.44 | 1.05 | 1.44 |

- **Prefetching the pre-allocated buffers (paper IV-A, D-035) was the largest single fix.**
  - Without it, every first touch of a freshly grown buffer pool page-faults on the receiver.
  - FT Basic: 88.1 s → 0.49 s. IS: 17.5 s → 0.49 s.
- **With the paper configuration, LU/SP/BT/MG are still 2.4–3.7× Pin-down.**
  - The counters show tens of thousands of HCA faults and 7 000–22 000 invalidations per run.
  - With `rnr1_mpl_mma`, invalidations drop to tens and times come close to Pin-down (0.67–1.53×).
  - The application gap therefore has the same OS-side cause as the micro-benchmark gap.
- **Caveat:** the class-A runs take 0.2–30 s, so short runs (EP, IS, MG) vary run to run. Job 35271's Pin-down times were higher than job 35263's (other jobs of ours ran on the remaining nodes). The class-B measurement (Sec. 7.3) uses 3 repetitions and runs alone.

### 7.3 NPB class B, 64 ranks (job 35302) — 126/126 verified
- Benchmarks: the paper's class-B set (CG, EP, FT, IS, MG, LU).
- 3 repetitions; the job ran alone on the cluster.
- Full tables: `JOB_35302_NPB_CLASS_B.md`.

Time ratio to Pin-down (mean of 3):

| bench | Pin-down (s) | Explicit | Basic | Optimal | Basic rnr1_mpl_mma | Optimal pf3_rnr1_mpl_mma |
|---|---|---|---|---|---|---|
| CG | 26.6 | 0.95 | 1.32 | 1.43 | 0.94 | 1.38 |
| EP | 1.88 | 0.97 | 1.02 | 1.01 | 0.94 | 0.98 |
| FT | 4.96 | 2.09 | 33.5 | 5.35 | 0.99 | 1.12 |
| IS | 1.02 | 2.41 | 0.99 | 1.36 | 0.84 | 1.03 |
| LU | 16.8 | 1.02 | 2.90 | 2.98 | 1.00 | 1.03 |
| MG | 3.10 | 0.93 | 3.03 | 2.99 | 0.99 | 1.11 |

**Paper configuration.**
- Basic and Optimal are 1.0–3.0× Pin-down, except FT: 5.35× for Optimal and 33.5× for Basic.
- These runs show 20 000–665 000 HCA page faults and up to 327 000 invalidations.

**Named variants.**
- With the variants, invalidations drop to ≤ 30 and the schemes reach Pin-down level:
  - Basic: 0.84–1.00×;
  - Optimal: 0.98–1.12×, except CG at 1.38×. CG sends many medium-size messages, which pay the per-message overhead of the async prefetch thread and of the second QP (Sec. 6.3).
- So with tuning, Basic beats Optimal here, the opposite of the paper's ranking. The likely reason is our ≈ 3× slower link, which hides Basic's copy cost.

![NPB class B](figures_app/npbB_35302_time.png)

### 7.4 Pinned memory per job (Fig. 13)
Sum over 64 processes of MPI-pinned memory, class A (job 35263):

| bench | Pin-down | Explicit-ODP | Basic / Optimal |
|---|---|---|---|
| EP | 715 MB | 715 MB | **0** |
| CG | 752 MB | 752 MB | **0** |
| LU | 758 MB | 755 MB | **0** |
| FT | 3 783 MB | 3 469 MB | **0** |
| IS | 3 476 MB | 3 477 MB | **0** |
| FT class B (job 35302) | 4 642 MB | 3 454 MB | **0** |

- **Pin-down vs implicit: reproduced.** Gigabytes vs zero. The kernel's VmPin of ~11 MB per process under implicit ODP comes from the driver and queues, not from MPI registrations.
- **Explicit-ODP vs Pin-down: not reproduced.** Paper: Explicit 172 MB vs Pin-down 2.3 GB.
  - In MVAPICH2 2.3.7 the pinned total is dominated by the **pre-allocated buffer pools**: about 11 MB per process at start, growing to about 54 MB per process in all-to-all codes (FT, IS). The registration cache adds only up to ~5 MB per process.
  - Explicit-ODP pins those pools exactly as Pin-down does. That matches the paper's own definition (Sec. V-D: "For the Explicit-ODP scheme, only the preallocated buffers are pinned in memory").
  - The difference is therefore the **size of the pre-allocated pools**: about 11–54 MB per process in MVAPICH2 2.3.7 here, against ≈ 1.3 MB per process implied by the paper's 172 MB / 128 processes. The pool size is a property of the library version and its defaults, not of the ODP design. The paper's Explicit-ODP implementation (SC16, [7]) is not public, so this cannot be checked further.

### 7.5 Graph500 (job 35303; smoke 35269)
- **Configuration:** Graph500 3.0.0 reference BFS, SCALE 22 and 24, edge factor 16, 64 ranks, 7 variants.
- **Completeness:** 31 of 42 planned runs. The 2 h walltime ended the job in repetition 3. All 31 completed runs passed the built-in validation of all 64 BFS trees.
- Full report: `JOB_35303_GRAPH500.md`.

Mean BFS time, ratio to Pin-down:

| SCALE | Explicit | Basic | Optimal | Basic rnr1_mpl_mma | Optimal pf3_rnr1_mpl_mma |
|---|---|---|---|---|---|
| 22 | 0.98 | 1.39 | 1.51 | 0.98 | 1.24 |
| 24 | 0.99 | 1.21 | 1.40 | 1.04 | 1.27 |

- **Pinned memory:** Pin-down 803 MB, Explicit 778 MB, implicit 0 MB.
- **Basic is slower than Pin-down, as in the paper**, and with tuning it reaches Pin-down speed.
- **Optimal does not reach Pin-down, and is slower than Basic** (the paper says it is comparable to Pin-down).
  - Graph500 aggregates its messages into 32 KB buffers, so Optimal sends ~666 000 zero-copy messages per process per SCALE-24 run.
  - Each one pays the per-message overhead measured in Sec. 6.3: the prefetch call, and the receive post on the second QP.
- **Comparability:** the paper used SCALE 26 at 128/256 processes, so only the ranking of the schemes is compared; absolute times are not.
- **Follow-up without prefetch (job 35312 hung on compute07; repeated as job 35323 on compute00–03):** both runs validated. `optimal_pf0_rnr1_mpl_mma` (named variant, **not** the paper's design) took 0.505 s and 1.134 s, i.e. **0.97× / 0.94×** Pin-down (paper settings, job 35303) and 1.06× / 0.98× of Pin-down with the same rnr1/mpl/mma settings. Only 1 repetition, and the reference is from the previous day on the same nodes.
  - So almost all of Optimal's Graph500 gap comes from the per-message prefetch.
  - The paper-settings result (1.51× / 1.40×) remains the reproduction result.
  - Figure `figures_app/g500_cmp_35303_35323_time.png`; report `JOB_35323_35324_PF0_LEAN.md`.
- **Same-day confirmation (job 35357, approved job 30, compute00–03, 3 interleaved repetitions):** start-up/placement gate passed; 18/18 runs validated; 16 ranks on each node in every run.
  - BFS mean (s), mean ± SD (min–max):
    - SCALE 22: `pin` 0.511 ± 0.009 (0.505–0.522), `pin_rnr1_mpl_mma` 0.494 ± 0.024 (0.466–0.510), variant 0.501 ± 0.032 (0.477–0.538);
    - SCALE 24: `pin` 1.177 ± 0.036 (1.137–1.208), `pin_rnr1_mpl_mma` 1.151 ± 0.009 (1.141–1.158), variant 1.147 ± 0.026 (1.121–1.174).
  - Mean of paired per-repetition ratios: variant / `pin` 0.98 and 0.975 (single repetitions 0.93–1.06); variant / `pin_rnr1_mpl_mma` 1.02 and 1.00 (0.95–1.15).
  - By the pre-set rule (mean inside the reference's min–max at both SCALEs) the variant is **at Pin-down level against the like-for-like reference**. Against paper-settings Pin-down the rule is formally not met because at SCALE 22 the variant is faster than every Pin-down run.
  - **Conclusion:** parity with Pin-down within the run-to-run variation is confirmed. The earlier "0.94–0.97×" (1 repetition) is **not** confirmed as an advantage.
  - Report `JOB_35357_G500_PF0_CONFIRM.md`.
- **Overhead investigation:** see `OPTIMAL_OVERHEAD_INVESTIGATION.md`. Most of Optimal's per-message cost here is the blocking prefetch verb (29–47 µs per posted buffer, > 99 % of the post cost, job 35324), which is a platform property. The faithful lean implementation (`zl`) was measured: ≈ 20 ns per post, negligible.

### 7.6 AWP-ODC-OS (job 35274 smoke; measurement job 22 **awaiting approval**)
240³ grid, 36 ranks × 2 threads, 100 steps. All four schemes produce the identical receiver record (md5), with 95 non-zero steps.

| | Pin-down | Explicit | Basic | Optimal |
|---|---|---|---|---|
| s / step | 0.267 | 0.249 (0.93×) | 0.289 (1.08×) | 0.250 (0.94×) |
| pinned (sum) | 423 MB | 370 MB | **0** | **0** |

The paper also reports AWP-ODC at close to Pin-down. One repetition, so this is an indication only; job 22 repeats it 3 times at 360³.

## 8. Not reproduced, and why

| Item | Reason | Class |
|---|---|---|
| Optimal ≈ Pin-down in the paper configuration (Fig. 11) | prefetch verb effectively blocking on Connect-IB/MLNX_OFED 4.3 (call site faithful; driver-side cause open, D-039); OS invalidations on a cluster with NUMA balancing on. Our variants close the gap; the algorithm is unchanged. | MM (explained) |
| Fig. 12b, 256 processes | cluster has 160 cores | BL |
| 128 processes (Fig. 12a scale) | compute07 cannot start PBS tasks (D-038); 7-node plan (18–19 ranks per node) prepared, needs approval (`EXECUTION_PLAN_2026-12-08.md`, D-040) | IM |
| AWP-ODC (Fig. 12) | the paper's build is unavailable (no version or source); AWP-ODC-OS is a 2-D substitute (functional check only); time-boxed SCEC AWP-ODC-SGT attempt proposed (`JOB22_AWP_BRIEF.md` §7) | BL (documented) |
| Explicit-ODP pinned memory (Fig. 13) | MVAPICH2 2.3.7 pins its buffer pools; the SC16 design is not public | MM (explained) |
| Absolute numbers | different HCA (≈ 3× slower link), CPUs, OFED | — |
| Vendor-supported implicit ODP | capability bit not set; it works, but undocumented | BL (documented) |

## 9. Threats to validity
- Node-wide fault counters include other processes on the node (the jobs used whole nodes, so this is mostly our own ranks).
- Class-A runs are short and were partly measured while other jobs of ours ran on other nodes.
- Few repetitions in the smoke runs.
- The Optimal protocol is our reconstruction from the paper's text.
- AWP-ODC-OS is not the paper's exact code version.

## 10. Conclusion — **to be finalised after Sec. 7.6 (AWP, awaiting approval)**
The core claim, **registration-cache-free MPI with zero MPI-pinned memory through one implicit ODP registration**, holds on our hardware, from two-process micro-benchmarks up to three applications at 64 processes, with every result verified.

The performance claim (Optimal ≈ Pin-down) does not hold in the paper's exact configuration on this platform, for two measured reasons:
1. the prefetch verb blocks;
2. the kernel invalidates ODP pages.

With named per-process variants that keep the paper's algorithm, it does hold from 256 KB up in micro-benchmarks, and it nearly holds for the class-A applications.

## Appendix A — Jobs
See `CHATGPT_HANDOVER.md` §12 for the full table. Main data jobs:
- verbs level: 34026;
- prototype: 34027, 34029, 34030;
- MPI micro-benchmarks: 35252, 35253, 35259, 35262;
- NPB: 35255, 35263, 35271, 35302;
- Graph500: 35269;
- AWP: 35274.

## Appendix B — Reproduce
1. **Build:** `mpi/build_mvapich2.sh` builds the patched library into `/home/student4/BT2024105/mpi_work/install`.
2. **Submit:** run `qsub cluster_scripts/<NN>_*.pbs`. Results go to `/home/student4/.pbs_route/output/odp_results/<name>_<JOBID>/`.
3. **Analyse:**
   - micro-benchmarks: `python analysis/mpi_variants.py results/<folder> pin`;
   - applications: `python -X utf8 analysis/app_analyze.py results/<folder> --title "..."`.
