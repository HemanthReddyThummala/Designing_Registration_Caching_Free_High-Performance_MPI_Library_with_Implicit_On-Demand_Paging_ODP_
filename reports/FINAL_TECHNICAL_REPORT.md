# Reproducing "Designing Registration Caching Free High-Performance MPI Library with Implicit On-Demand Paging (ODP) of InfiniBand" on the NHPC cluster

_Technical report, third draft of 2026-12-10 (first draft 2026-12-06). **Only verified results are reported.** Items marked **PENDING** wait for jobs that have not finished or not been approved: **A2** (128-rank start-up and correctness check, job 35615, queued), **A3** (NPB class B at 128 ranks) and **A4** (Graph500 SCALE 26 at 128 ranks). Every number comes from a job listed in `PROVENANCE_AUDIT.md`, which gives for each job the commit, patch, library state, script, raw folder and report. The per-job reports in `reports/` hold the full tables._

**Freeze status.** The reproduction code and the evidence verified up to 2026-12-10 are frozen as Git tag **`reproduction-baseline-v1`** (commit `43fb29b`; patch 0001 md5 `52edf434…`; library md5 `576b17f3…`). Results that arrive later (A2–A4) are **post-freeze additions**, labelled as such and listed in a separate manifest. The extension (Sec. 11) lives on a separate branch.

**Paper:** M. Li, X. Lu, H. Subramoni, D. K. Panda, HiPC 2017, pp. 62–71, DOI 10.1109/HiPC.2017.00017.

---

## 0. The project in plain words (read this first)

**The problem.** Computers in a cluster talk to each other over a very fast network (InfiniBand). To send data, the network card must be allowed to read the memory that holds it, and the operating system must promise not to move that memory. This promise is called **registration** or **pinning**. Doing it for every message is slow, so MPI libraries (the software parallel programs use to send messages) remember what they already pinned in a **registration cache**. The cache is complicated, and it keeps large amounts of memory locked.

**The idea of the paper.** Newer network cards can handle memory the way the operating system does: the card asks "where is this page?" only when it needs it, like a library asking you to fetch a book only when someone wants to read it. This is **On-Demand Paging (ODP)**. With *implicit* ODP the whole address space is registered once, at program start, so no cache is needed and the library locks no memory.

**What we did.** The authors' code is not public. We changed an open MPI library (MVAPICH2 2.3.7) so that it works in the four ways the paper compares:

| Scheme | In one sentence |
|---|---|
| **Pin-down** | The traditional way: pin memory and keep a registration cache. This is the reference. |
| **Explicit-ODP** | Register each buffer with ODP, one at a time (still needs a cache). |
| **Implicit-ODP-Basic** | Register everything once; large messages are sent in small pieces through ready-made buffers (a copy). |
| **Implicit-ODP-Optimal** | Register everything once; large messages go straight from the sender's memory to the receiver's memory without copies. |

Then we ran the paper's tests on the university cluster (NHPC) and compared with the paper's claims.

**What we found, in short.**
1. The main promise holds: with one implicit registration **MPI pins no memory** and programs run correctly (all results verified).
2. The speed promise (Optimal as fast as the traditional way) **did not hold in the paper's exact configuration on our hardware**: at 256 KB messages Optimal was 1.33× slower in latency. We measured two causes (a blocking prefetch call and the kernel taking pages away). With extra settings that keep the paper's algorithm, it comes close to Pin-down. Those settings are not the paper's.
3. Part of the paper's experiments could not be repeated: the paper's AWP-ODC application is unavailable, 256 processes need more cores than we have, and the 128-process runs are still **pending**.

**Reading guide.** Sec. 1–1b: results at a glance and paper-versus-ours for every figure. Sec. 2–4: background, what we built, hardware. Sec. 5–7: the measurements. Sec. 8–10: what is missing, risks, conclusion. Sec. 11: the extension we added (E2) and its status. Appendices: job list, how to repeat everything.

**Glossary.** *HCA*: the InfiniBand network card. *Rendezvous*: the handshake used for large messages. *R3*: sending in pieces through buffers (copy). *RPUT/ZSR*: sending straight from user memory (zero-copy). *Page fault*: the card or CPU needs a page that is not mapped yet. *RNR NAK*: "receiver not ready, wait", sent while a fault is being served. *Invalidation*: the operating system takes a page away. *Prefetch*: mapping pages before they are needed. *Ratio to Pin-down*: our time divided by Pin-down's time (above 1 means slower); for bandwidth the ratio is inverted so that above 1 still means slower.

**How the experiments were run (method).** Every job (i) checks that it runs on the intended nodes and the validated library (md5 recorded), (ii) runs a **data check** per scheme before any timing, (iii) repeats each measurement (3 times for the final baseline and for NPB class B / Graph500) with the order of schemes rotated, (iv) accepts a run only if its output is complete and its own verification passed (NPB "SUCCESSFUL", Graph500 validation of all BFS trees), and (v) keeps the raw files, whose SHA-256 checksums are in `RESULTS_MANIFEST.sha256`. Ranges and all repetitions are shown where the variation is large.

## 1. Summary

The paper registers the whole address space once with **implicit ODP** at `MPI_Init`. That removes the registration cache, and MPI pins no user memory. It proposes two rendezvous designs on top: **Basic** (packetized copies through pre-allocated buffers) and **Optimal** (zero-copy RTS → receiver posts the user buffer on a second QP and prefetches → CTS → sender IB SEND).

We rebuilt this inside **MVAPICH2 2.3.7** (the authors' build is not public) and ran it on a cluster with Connect-IB adapters: 8 nodes, of which **7 are usable** for MPI jobs (compute07 cannot start PBS tasks, Sec. 4).

| Result | Status |
|---|---|
| One registration per process, no registration cache, 0 MB pinned by MPI under implicit ODP | **Reproduced** (micro-benchmarks and every application) |
| Verbs-level ODP behaviour: page-fault counts, first-iteration cost, RNR timer effect, bandwidth dip (Figs. 4–6) | **Reproduced** (qualitatively; different hardware) |
| Eager range (≤ 16 KB): implicit schemes as fast as Pin-down (Fig. 11) | **Reproduced** |
| Optimal ≈ Pin-down for large messages (Fig. 11), paper configuration | **Not reproduced** (final baseline, job 35390, 3 repetitions): Optimal latency 1.33× Pin-down at 256 KB (paper 0.99×) and 1.21–2.11× over 16 KB–4 MB; Basic 1.09× at 256 KB (paper 1.27×). Causes identified and measured (Sec. 6.3) |
| Optimal ≈ Pin-down with our named variants (same algorithm, no blocking prefetch, OS-side settings) | 1.00–1.04× latency from 256 KB, bandwidth 0.94–0.99× |
| Applications (Fig. 12): NPB, Graph500, AWP-ODC run correctly with all four schemes | **Correctness only.** AWP-ODC is a substitute code (AWP-ODC-OS), not the paper's. Performance (Sec. 7): paper configuration 1.0–3.0× Pin-down on NPB class B (FT 5–33×), Graph500 Basic 1.21–1.39× and Optimal 1.40–1.51×. With our named variants: NPB 0.84–1.12× (Optimal on CG 1.38×), Graph500 Basic 0.98–1.04×, Optimal pf3 1.24–1.27× and Optimal without prefetch at Pin-down level within run-to-run variation (same-day confirmation, job 35357, 3 repetitions: mean paired ratio 0.98 / 0.975 vs paper-settings Pin-down and 1.02 / 1.00 vs like-for-like Pin-down). |
| Application pinned memory (Fig. 13): Pin-down GBs vs implicit 0 | **Reproduced** for Pin-down vs implicit; Explicit-ODP differs (Sec. 7.4) |
| Applications at the paper's scale: 128 processes (Fig. 12a), Graph500 SCALE 26 | **PENDING** (A2 → A3 → A4). The 64-process results above stand in the meantime and are labelled as such |
| AWP-ODC (Fig. 12) | **Blocked**: the paper's version and source are not available (D-049); not substituted |
| 256 processes (Fig. 12b) | **Blocked**: the cluster has 160 cores |

**Paper-faithful vs ours.** The library's defaults implement the paper's design. Every change that goes beyond the paper is a **separately named variant** that is switched on through environment variables, and every table names the variant it reports.

## 1b. Paper versus reproduction: every figure and table
Status legend: **R** reproduced · **R-q** reproduced qualitatively (mechanism and trend, different absolute numbers) · **MM** measured, does not match the paper (cause given) · **PENDING** · **BL** blocked. Evidence: job IDs as in `PROVENANCE_AUDIT.md`; details in `PAPER_AUDIT_CHECKLIST.md`.

| Paper item | Paper claim | Our result | Status |
|---|---|---|---|
| Table I | Implicit ODP: send/recv yes, RDMA read/write no, no pinning, whole address space | Implicit key with remote access rejected, local-only accepted (D-028); send/recv work at MPI level | **R** |
| Table II | Four schemes | The same four, as MVAPICH2 runtime settings (Sec. 3.2) | **R** |
| Fig. 1–3 | Pin-down vs ODP memory; page-fault/invalidation flow | Pinned memory 100.7 MB/process (Pin-down) vs 0 (implicit), job 35252; driver counters observed (34026) | **R** (concept, observed) |
| Fig. 4a/b | Verbs latency/bandwidth, first-iteration fault cost | First ODP iteration 1.4–2.6 ms; steady state equal to pinned; ODP bandwidth dip at 8 KB (2 714 vs 3 658 MB/s), −0.7 % at 1 MB (34026) | **R-q** |
| Fig. 5 | Pages per fault: 2 up to 4 KB, then size/4 KB | 2 → 512 pages, one fault event per side (34026) | **R** |
| Fig. 6 | 1 MB: first iteration 2 500 µs then 150 µs; smaller RNR timer helps | 1.1–5.8 ms growing with the RNR timer code, then 270 µs (34026) | **R-q** |
| Fig. 7–8 | MVAPICH2 structure; eager over pre-allocated buffers on the implicit key | Implemented; below 16 KB latency 0.99–1.10× and bandwidth 1.00–1.13× of Pin-down in the final baseline (35390) | **R** |
| Fig. 9 | Basic: packetized rendezvous | R3 on the implicit key. 256 KB: latency **1.09×** (paper 1.27×; the paper text also says "20 %"), bandwidth **1.12×** (paper 1.52×) — smaller gap on our ≈ 3× slower link; large drop starts at 512 KB (35390) | **R-q** |
| Fig. 10a | RDMA-write rendezvous (Pin-down, Explicit-ODP) | Explicit-ODP 0.99–1.01× Pin-down at every size and metric (35390) | **R** |
| Fig. 10b | Optimal: second QP set, receiver prefetch, zero copy, no FIN | Implemented including no-FIN completion (D-034); **performance not matched**: latency 1.33× and bandwidth 1.17× slower than Pin-down at 256 KB (paper 0.99× / 1.00×) | algorithm **R**, performance **MM** |
| Fig. 11a | Latency: all equal < 16 KB; Basic +20 % at 256 KB; Optimal = Pin-down | < 16 KB: 0.99–1.10×. 256 KB: Basic 1.09×, Optimal 1.33×. Optimal is slower than Basic from 16 KB to 256 KB, faster at 512 KB, 2 MB and 4 MB, and slower again at 1 MB (job 35390, 3 repetitions) | **MM** for Optimal; Basic **R-q** |
| Fig. 11b | Bandwidth: Basic −34 % at 256 KB; Optimal = Pin-down (+30 % over Basic) | Basic 1.12× slower, Optimal 1.17× slower at 256 KB; Optimal slower than Basic from 16 KB to 256 KB, a tie at 512 KB (within Basic's variation), clearly ahead from 1 MB (35390) | **MM** |
| Fig. 11 (variants) | — | Named diagnostic variants (not the paper's settings): Optimal 1.00–1.04× latency from 256 KB, bandwidth 0.94–0.99× (35262) | diagnostic only |
| Fig. 12a, NPB class B | CG, EP, FT, IS, MG, LU at **128** processes; LU: Pin-down 12.59 s, Basic 87.79 s, Optimal 12.59 s | **64 processes** (35302, 126/126 verified): paper settings 1.0–3.0× Pin-down (FT 5.35× Optimal, 33.5× Basic); 128 processes **PENDING** (A2 → A3) | **MM** at 64; **PENDING** at 128 |
| Fig. 12a, Graph500 | SCALE 26, 128 processes | SCALE 22/24 at 64 processes (35303, 31/31 validated): Basic 1.21–1.39×, Optimal 1.40–1.51×; SCALE 26 at 128 **PENDING** (A4) | **MM** at 64; **PENDING** |
| Fig. 12a, AWP-ODC | AWP-ODC at 128 processes | Original version/source unavailable; AWP-ODC-OS ran as a functional check only | **BL** (D-049) |
| Fig. 12b | Same at 256 processes | The cluster has 160 cores | **BL** |
| Fig. 13 | Pinned memory: Pin-down ≈ 2.3 GB, Explicit 172 MB, Implicit 0 (128 processes) | Pin-down 715–4 642 MB, implicit **0** at 64 processes (35263, 35302); Explicit pins its pre-allocated pools like Pin-down (explained, Sec. 7.4) | **R** (Pin-down vs implicit); Explicit **MM** |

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
- **Patch:** `mpi/patches/0001-odp-registration-modes.patch`, 10 files, 823 insertions and 2 deletions (checked against the extension build, 2026-12-10).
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
| `pf0` / `pf3` | `MV2_ODP_ZSR_PREFETCH=0` / `3` | no per-message prefetch / the paper's prefetch points moved to an asynchronous helper thread (in application runs the helper inherits, and shares, its rank's core; an experimental variant `pf4` with explicit helper placement was implemented as patch 0002 and built into a **separate** install; **no reported result uses it**; it was removed from the reproduction tree at the freeze (D-041/D-042/D-056) and is recoverable from tag `pf4-snapshot-2026-12-08`) |
| `rnr1` | `MV2_DEFAULT_MIN_RNR_TIMER=1` | 0.01 ms RNR wait instead of 0.64 ms (paper Fig. 6 "Tuned") |
| `mpl` | `MV2_ODP_MEMPOLICY=local` | an explicit local memory policy; the kernel's NUMA balancing then skips the process (no kernel change) |
| `mma` | `MALLOC_MMAP_MAX_=0 MALLOC_TRIM_THRESHOLD_=-1` | malloc keeps freed memory, so pages are not unmapped and re-faulted |
| `fin` | `MV2_ODP_ZSR_FIN=1` | our earlier Optimal completion with a FIN message (ablation) |
| `nvp` | `MV2_ODP_PREFETCH=0` | no prefetch of the pre-allocated buffers (ablation) |

## 4. Environment vs paper (hardware and software differences)

| | Paper | Ours |
|---|---|---|
| Nodes / cores | 16 nodes, up to 256 processes | 8 nodes × 2 × Xeon E5-2630 v4 (10 cores each, 2.2 GHz), 125 GB; **7 usable** (compute07 fails PBS task spawn, error 15010, job 35313, D-038); 160 cores in total |
| Hyper-threading | — | PBS reports 40 CPUs on compute00 and compute05 (SMT siblings c / c+20, measured on compute00); the other nodes 20 CPUs, no SMT. Jobs use whole nodes with `ncpus=20`; `ncpus` does not pin CPUs, binding is MVAPICH2's default and is verified per rank in the 128-rank gates (A2) |
| HCA | ConnectX-4 EDR 100 Gb/s | Connect-IB FW 10.10.5020, **3.97 GB/s measured** (≈ 3× slower) |
| Software | MLNX_OFED 3.4, authors' MVAPICH2 | MLNX_OFED 4.3-1.0.1.0, CentOS 7.4, kernel 3.10.0-693, MVAPICH2 2.3.7 + our patch 0001 (final build `3510b11`, libmpi md5 `576b17f3…`) |
| Implicit ODP | supported | **not advertised** by the device, but registration is accepted and works (page-fault counters, all data checks pass) — D-020/D-024 |
| Prefetch verb | asynchronous hint | `ibv_exp_prefetch_mr` returns after the mapping work; the driver queues the work asynchronously but the kernel runs it on the caller's CPU (jobs 34029, 35368) |
| Kernel | — | NUMA balancing on, THP always (shared cluster; we may not change them) |
| Rank density at "128 processes" | 8 nodes × 16 | 7 nodes × 18–19 (19+19+18×5) — a documented difference (D-040) |
| Job system | — | PBS Professional 14.0.1; jobs run through a wrapper as another account; compute-node clocks are 34–38 min behind the login node; git on compute nodes is 1.8 |

## 5. Verbs level (Figs. 4–6) — job 34026
- **Fig. 5 (pages per fault): reproduced.** One fault event per side; 2 pages up to 4 KB, then size/4 KB (up to 512 pages at 1 MB).
- **Fig. 4a / Fig. 6 (first-iteration cost): mechanism reproduced.**
  - First ODP iteration: 1.4–2.6 ms.
  - At 1 MB the first iteration takes 1.1–5.8 ms and grows with the RNR timer code (1 → 17), then 270 µs. Paper: 2 500 µs, then 150 µs.
  - Steady-state medians are equal to pinned memory.
- **Fig. 4b (bandwidth dip): reproduced qualitatively.** 8 KB: 2 714 MB/s (ODP) vs 3 658 MB/s (pinned); −0.7 % at 1 MB.
- **Registration cost:** pinned 29.8 µs (4 KB) to 6.7 ms (256 MB); one implicit registration 5.9 µs.

## 6. MPI micro-benchmarks (Fig. 11, Fig. 13 idea)

### 6.0 Final Fig. 11 baseline — job 35390 (A1), paper settings, 3 repetitions
Build `3510b11` (libmpi md5 `576b17f3…`), the four paper schemes in paper settings only, compute00 + compute01, 1 rank per node, `osu_latency` / `osu_bw` 1 B – 4 MB, 3 repetitions in rotated scheme order, 4 data checks PASS, 24/24 runs accepted (`JOB_35390_FIG11_BASELINE.md`, `JOB_35390_FIG11_TABLES.md`). **All three repetitions are shown, not only means.**

**Latency (µs): repetitions r1 / r2 / r3** (rotated scheme order, same job; full 23-size tables: `JOB_35390_FIG11_TABLES.md`)

| size | Pin-down | Explicit-ODP | Basic | Optimal |
|---|---|---|---|---|
| 1 B | 1.49 / 1.69 / 1.70 | 1.49 / 1.73 / 1.69 | 1.74 / 1.71 / 1.72 | 1.77 / 1.78 / 1.75 |
| 4 KB | 4.76 / 4.85 / 4.86 | 4.76 / 4.88 / 4.82 | 4.92 / 4.89 / 4.89 | 4.95 / 4.93 / 4.92 |
| 16 KB | 11.16 / 11.25 / 11.19 | 11.19 / 11.15 / 11.14 | 13.91 / 14.01 / 13.97 | 22.80 / 24.11 / 23.97 |
| 64 KB | 23.77 / 23.62 / 23.51 | 23.67 / 23.57 / 23.59 | 27.93 / 28.10 / 27.99 | 40.94 / 41.32 / 41.13 |
| **256 KB** | 74.07 / 73.22 / 73.14 | 73.72 / 73.21 / 72.91 | 79.55 / 79.88 / 79.83 | 96.30 / 98.45 / 98.07 |
| 512 KB | 140.26 / 139.62 / 139.62 | 140.26 / 139.63 / 139.44 | 146.17 / 146.44 / 275.61 | 174.21 / 170.89 / 171.06 |
| 1 MB | 273.23 / 272.55 / 272.52 | 273.20 / 272.50 / 272.52 | 280.65 / 279.77 / 279.62 | 344.14 / 321.94 / 321.19 |
| 2 MB | 538.53 / 537.24 / 537.21 | 546.56 / 541.68 / 541.36 | 850.17 / 841.29 / 573.89 | 704.56 / 649.79 / 663.54 |
| 4 MB | 1066.63 / 1065.74 / 1065.67 | 1079.66 / 1072.74 / 1073.44 | 1582.68 / 1591.64 / 1576.87 | 1543.28 / 1339.25 / 1423.77 |

**Bandwidth (MB/s): repetitions r1 / r2 / r3** (rotated scheme order, same job; full 23-size tables: `JOB_35390_FIG11_TABLES.md`)

| size | Pin-down | Explicit-ODP | Basic | Optimal |
|---|---|---|---|---|
| 1 B | 2.07 / 1.98 / 1.97 | 1.86 / 1.97 / 1.98 | 1.85 / 1.93 / 1.86 | 1.79 / 1.82 / 1.83 |
| 4 KB | 3382.38 / 3361.80 / 3352.58 | 3356.26 / 3356.16 / 3354.83 | 3359.44 / 3366.13 / 3361.60 | 3366.13 / 3365.20 / 3361.29 |
| 16 KB | 3614.8 / 3608.3 / 3610.9 | 3610.0 / 3614.8 / 3606.0 | 3518.8 / 3521.7 / 3519.7 | 1180.6 / 1084.6 / 1106.5 |
| 64 KB | 3866.3 / 3882.0 / 3881.6 | 3880.4 / 3884.9 / 3883.4 | 3788.5 / 3781.0 / 3771.0 | 2376.1 / 2336.5 / 2380.1 |
| **256 KB** | 3941.4 / 3947.6 / 3946.6 | 3947.2 / 3947.8 / 3947.3 | 3513.4 / 3513.9 / 3497.1 | 3290.8 / 3414.1 / 3384.9 |
| 512 KB | 3954.5 / 3958.2 / 3957.3 | 3906.9 / 3927.0 / 3880.3 | 1994.8 / 1977.9 / 1528.8 | 1825.5 / 1903.4 / 1797.5 |
| 1 MB | 3962.3 / 3963.0 / 3962.8 | 3962.8 / 3962.8 / 3963.1 | 1814.7 / 1826.5 / 1265.5 | 2504.4 / 2481.6 / 2345.7 |
| 2 MB | 3965.2 / 3965.7 / 3965.5 | 3946.7 / 3957.2 / 3949.8 | 1780.0 / 1783.4 / 1692.6 | 3010.7 / 2893.4 / 2893.8 |
| 4 MB | 3966.7 / 3967.2 / 3967.1 | 3958.0 / 3955.4 / 3955.7 | 2299.4 / 2296.4 / 2293.7 | 3135.4 / 3097.9 / 3072.9 |

**Ratios to Pin-down** (mean of the three paired repetitions; bandwidth inverted so > 1 means slower), 256 KB: latency Explicit 1.00×, Basic 1.09×, Optimal 1.33×; bandwidth Explicit 1.00×, Basic 1.12×, Optimal 1.17×. Over 16 KB–4 MB every single repetition gives Optimal latency 1.18–2.14× and Basic 1.03–1.97×.

**Variation.** Pin-down, Explicit-ODP and Optimal repeat within a few per cent (median CV 0.3–2.4 %). **Basic is bimodal at 512 KB–2 MB**: one repetition of three differs strongly (latency 512 KB: 146.2 / 146.4 / **275.6** µs; 2 MB: 850.2 / 841.3 / **573.9** µs; bandwidth 1 MB: 1 815 / 1 827 / **1 265** MB/s; CV up to 39 %), so the mean is not a stable summary there and the three values are given. Small-message latency shifts by ≈ 0.2 µs between repetitions for every scheme together (r1 ≈ 1.49 µs, r2/r3 ≈ 1.70 µs at 1 B). Bidirectional bandwidth is not part of the paper's Fig. 11 and was not measured.

The sections below are the earlier diagnosis (jobs 35252–35262, partly other build states); they explain the gap and define the named variants, and they are not the baseline.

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
- Paper (Sec. V-B text): 51.36 µs vs 40.54 µs = **1.27×** at 256 KB (the text also says "20 %"), bandwidth 1.52× slower. Ours (final baseline, job 35390): **1.09×** latency and **1.12×** bandwidth at 256 KB; at 1 MB 1.03× latency but 2.49× bandwidth (bimodal, see 6.0); 1.03× with the tuned variant (job 35259).
- Basic copies through buffers. On our ≈ 3× slower link the copy cost is hidden better than in the paper.

## 7. Applications (Fig. 12, Fig. 13)

### 7.1 Set-up
- **Applications:**
  - NPB 3.4.2 (MPI);
  - Graph500 3.0.0 reference BFS;
  - AWP-ODC-OS (open successor of AWP-ODC, develop `436cc94`). We do **not** claim it is identical to the paper's AWP-ODC.
- **Shared runner:** `cluster_scripts/lib_npb_run.sh`.
- **Analysis:** `analysis/app_analyze.py`.
- **Placement:** whole nodes (`place=scatter:excl`). All application results in 7.2–7.6 are at **64 ranks (4 nodes × 16)**, not the paper's 128; the 128-rank runs (7 nodes, 19+19+18×5) are **PENDING** (A2 → A3 → A4).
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

### 7.6 AWP-ODC — **blocked, not reproduced** (D-049)
The paper does not state the version or input of its AWP-ODC build, and neither that build nor the authors' MVAPICH2 is available. We therefore do **not** report an AWP-ODC result as a reproduction of the paper's bar, and we run no substitute for the comparison.

For completeness, AWP-ODC-OS (open successor, develop `436cc94`, CPU) ran once as a **functional check** only (job 35274, 240³, 36 ranks × 2 threads, 100 steps): all four schemes produce the identical receiver record (md5, 95 non-zero steps), and implicit schemes pin 0 MB (Pin-down 423 MB, Explicit 370 MB). The step times (0.267 / 0.249 / 0.289 / 0.250 s) are one repetition and are not a performance result. Job 22 and the AWP-ODC-SGT attempt are dropped (`A1_BIBW_AND_AWP_DECISIONS.md`).

## 8. Not reproduced, limitations, and why

| Item | Reason | Class |
|---|---|---|
| Optimal ≈ Pin-down in the paper configuration (Fig. 11a/b) | prefetch verb effectively blocking on Connect-IB/MLNX_OFED 4.3 (call site faithful; driver-side cause open, D-039); OS invalidations on a cluster with NUMA balancing on. Our variants close the gap; the algorithm is unchanged. Residual 1.12–1.20× at 16–64 KB with variants is unexplained | MM (explained) |
| Applications at 128 processes (Fig. 12a), Graph500 SCALE 26 | compute07 cannot start PBS tasks (D-038), so a 7-node layout (18–19 ranks per node) is used. A2 (start-up check) queued; A3/A4 not run yet | **PENDING** |
| Fig. 12b, 256 processes | cluster has 160 cores | BL |
| AWP-ODC (Fig. 12) | the paper's version and source are unavailable; no substitute is reported | BL (D-049) |
| Explicit-ODP pinned memory (Fig. 13) | MVAPICH2 2.3.7 pins its buffer pools; the SC16 design is not public | MM (explained) |
| Bidirectional bandwidth | not part of the paper's Fig. 11 | not applicable |
| Absolute numbers | different HCA (≈ 3× slower link), CPUs, OFED | — |
| Vendor-supported implicit ODP | capability bit not set; it works, but undocumented | BL (documented) |

**Limitations.** (1) One cluster, one run per point for the application results except NPB class B and Graph500 (3 repetitions). (2) The Optimal protocol and the Explicit-ODP baseline are our reconstruction from the paper's text. (3) Library provenance before job 35390 rests on output fingerprints, not recorded checksums (`PROVENANCE_AUDIT.md`). (4) Timings of jobs that shared a node with another of our jobs are invalid and are not cited (35256).

## 9. Threats to validity
- Node-wide fault counters include other processes on the node (the jobs used whole nodes, so this is mostly our own ranks).
- Class-A runs are short and were partly measured while other jobs of ours ran on other nodes.
- Few repetitions in the smoke runs.
- The Optimal protocol is our reconstruction from the paper's text.
- AWP-ODC-OS is not the paper's code; it is used as a functional check only.
- Basic's large-message latency and bandwidth are bimodal between repetitions (Sec. 6.0); n = 3 cannot estimate that distribution, so means for those sizes are not used on their own.
- Library checksums were not recorded before job 35390 (`PROVENANCE_AUDIT.md`, Sec. 6).

## 10. Conclusion — interim (final after A2–A4)
The core claim, **registration-cache-free MPI with zero MPI-pinned memory through one implicit ODP registration**, holds on our hardware, from two-process micro-benchmarks up to NPB and Graph500 at 64 processes, with every result verified (Sec. 1, 7.4).

The performance claim (Optimal ≈ Pin-down) does not hold in the paper's exact configuration on this platform. The final baseline (job 35390) gives Optimal 1.33× slower latency and 1.17× slower bandwidth than Pin-down at 256 KB. Two measured reasons:
1. the prefetch verb blocks;
2. the kernel invalidates ODP pages.

With named per-process variants that keep the paper's algorithm, it does hold from 256 KB up in micro-benchmarks, and it nearly holds for the class-A applications; those are diagnostic variants, not the paper's settings.

**Still to do for the final version:** A2 → A3 → A4 at 128 processes (Sec. 7), then update Sec. 1b, 7 and 8 with the measured numbers. If they cannot be run in the available time they remain **PENDING** and are reported as not run; no claim is made about 128 or 256 processes.

## 11. Extension E2 (separate branch `extension/performance-improvements`) — status

**Not part of the frozen reproduction.** It is built from the tag `reproduction-baseline-v1` into a separate patch (`mpi/patches_ext/0011-…`), a separate install (`mpi_work_ext/`) and a separate clone, so nothing above depends on it.

**Motivation (from our measurements).** The paper fixes one rule for large messages. On our platform the copy path (Basic) is faster than the zero-copy path (Optimal) from 16 KB to 256 KB, and Optimal is faster at some larger sizes (Sec. 6.0). MVAPICH2 already has a static size threshold between the two (`MV2_INTER_NODE_R3_THRESHOLD`); setting it by hand is existing tuning, **not** our contribution.

**What E2 (level L1) adds.** At program start the library **measures both paths on the running machine**, picks the threshold, makes **all ranks agree** on it (otherwise sender and receiver could choose different protocols), and **falls back to the original threshold** on any failure. Off by default (`MV2_ODP_EXT_ADAPTIVE=calibrate` turns it on).

| Item | Status |
|---|---|
| Design, implementation (patch 0011), unit tests (4135 checks) | **Done** |
| Build on the cluster and binary comparison with the frozen build (only 2 new exported symbols, 8 existing functions changed: 2 start-up hooks and 6 `__LINE__` constants) | **Done** (`reports/ext_design/E2_L1_BUILD_VERIFICATION.md`) |
| J1: correctness and calibration smoke test on 2 nodes (job 35911) | **Done**: 13/13 runs pass; chosen threshold 1 MB is the top of the probe range (`reports/ext_design/E2_J1B_RESULTS.md`) |
| J2: extension-off regression against the baseline, threshold sweep | **PENDING** (not submitted) |
| J3: applications (Graph500 SCALE 22, NPB class B FT/IS/CG at 32 ranks) | **PENDING** (not submitted) |
| Any performance improvement | **No claim.** None has been measured |

**Known limits.** Hang inside a measurement block; fatal MPI errors; inconsistent environment settings across ranks; truncated-receive errors untested; the calibration uses one process pair in an idle network. Not done: E1 (prefetch elision), online adaptation (L2).

### 11.1 E2 performance results (jobs 35935 and 35936) - this supersedes the PENDING rows above
Medians of 3, `calibrate` against Optimal with E2 off: latency 18-38 % lower and bandwidth 20-167 % higher at 16-128 KB; at 1 MB latency 66 % higher and bandwidth 43 % lower. NPB class B at 32 ranks: FT 65.62 s vs 11.14 s (5.9x), IS 19.54 s vs 3.20 s (6.1x). **E2 L1 as implemented should not be enabled.** Details: `ext_design/E2_J2_PLAN.md` and the two-page paper (`paper/`). J1 35665 and A2 35615 were cancelled (four-node limit); A2-A4 are not run.

## 12. Pending-results register
| Item | Planned evidence | State |
|---|---|---|
| A2 128-rank start-up and correctness check | job 35615 | queued |
| A3 NPB class B, 128 ranks | job from `35_npb128_classB.pbs` | not submitted |
| A4 Graph500 SCALE 26, 128 ranks | jobs from `36_…`, `37_…` | not submitted |
| E2 J2 / J3 | jobs - / - | not submitted (J1 done: job 35911) |
No row of this table is a result.

## Appendix A — Jobs and provenance
The complete job-by-job table (script version, library state, result folder, report, raw-file checks, provenance grade) is in **`reports/PROVENANCE_AUDIT.md`**. Main data jobs:
- verbs level: 34026; prototype: 34027, 34029, 34030;
- MPI micro-benchmarks: 35252, 35253, 35259, 35262 (diagnosis), **35390 (final Fig. 11 baseline)**;
- NPB: 35255, 35263, 35271 (class A), 35302 (class B);
- Graph500: 35269 (smoke), 35303, 35357; no-prefetch variant 35323, overhead 35324;
- AWP: 35274 (functional check);
- platform: 35313 (compute07), 35368 (prefetch diagnostic), 35379 (stopped, no measurement);
- **pending:** A2 (job 35505 was deleted from the queue on 2026-12-10 without running; resubmitted once as **job 35615**, queued), A3, A4 (calibration job 36, measurement job 37). Whatever they produce is labelled post-freeze.
All raw files are fixed by `reports/RESULTS_MANIFEST.sha256`.

## Appendix B — Reproduce
**Prerequisites:** a cluster account with PBS, InfiniBand HCAs with ODP support, and the paper's four schemes. Work only in your own project directory. Commands below are those used here; paths are ours.

1. **Get the code:** `git clone <repository>` and `git checkout reproduction-baseline-v1` (the frozen reproduction; `master` may later gain documents and post-freeze results); the patch is `mpi/patches/0001-odp-registration-modes.patch`. *Note:* `mpi/build_mvapich2.sh` applies **every** patch in `mpi/patches/`. The validated build uses patch 0001 only, as of commit `3510b11`; the experimental `0002` patch (pf4) was removed from the tree at the freeze and is recoverable from tag `pf4-snapshot-2026-12-08`.
2. **Build MVAPICH2 2.3.7 + patch** (user space, login node, in a session that stays open ≈ 25 min on a shared login node (an incremental rebuild takes minutes)): `mpi/build_mvapich2.sh` → `<project>/mpi_work/install`. Configure line: `--with-device=ch3:mrail --with-rdma=gen2 --with-pm=hydra --with-pbs=/opt/pbs --disable-mcast --enable-fortran=all`.
3. **Check the build:** `md5sum mpi_work/install/lib/libmpi.so.12.1.1` — ours: `576b17f3411046ad5968bd711d72b941`. A different compiler or time gives a different checksum; then record yours. Jobs 33 onward stop if it differs from the value in the script.
4. **Run a job:** `qsub cluster_scripts/<NN>_*.pbs` from the repository root (POSIX `sh` scripts; our site's wrapper runs them as another account and writes to `~/.pbs_route/output/`). Results go to `odp_results/<name>_<JOBID>/`.
   - **Final Fig. 11 baseline:** `cluster_scripts/33_fig11_baseline.pbs` (compute00 + compute01, ≈ 6–12 min).
   - **128-rank gate and correctness check (A2):** `cluster_scripts/34_npb128_startup.pbs`.
   - **NPB class B at 128 ranks (A3, pending):** `cluster_scripts/35_npb128_classB.pbs`.
   - **Graph500 SCALE 26 (A4, pending).**
5. **Analyse:**
   - Fig. 11: `python analysis/fig11_baseline_stats.py results/fig11base_<JOBID> --md out.md` (accepts a run only if all sizes, hosts, modes and the data check are right; prints every repetition and the variation);
   - applications: `python -X utf8 analysis/app_analyze.py results/<folder> --title "..."`;
   - provenance and raw counts: `python -X utf8 analysis/provenance_audit.py`; raw-file integrity: `sha256sum -c reports/RESULTS_MANIFEST.sha256`.
6. **Pitfalls we hit:** compute07 cannot start PBS tasks (error 15010) — exclude it; the login node's `LD_LIBRARY_PATH` points to Intel MPI, so a job must put its own `lib` first (the gates check which `libmpi` every rank loads); git on the compute nodes is 1.8 (no `-C`); compute-node clocks differ from the login node; do not run two of your jobs on one node when timing.
7. **Expected outcome:** the numbers in Sec. 6.0 within the stated repetition variation, all data checks and verifications passing, and the Optimal gap of Sec. 6.3. A reproduction that matches the paper's Optimal ≈ Pin-down needs a platform where the prefetch verb is asynchronous.
