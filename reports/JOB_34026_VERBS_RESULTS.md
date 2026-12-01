# Job 34026 — verbs-level results report

_Written 2026-12-01 from the raw files of job 34026 (copied to `results/verbs_34026/`, processed by `analysis/collect.py` and `analysis/plot.py`). All numbers below are measured; nothing is estimated. Scope: verbs-level study of ODP on our cluster plus smoke tests of the four protocol schemes. This is **not** an MPI-library reproduction._

## 1. Execution status
| Item | Value |
|---|---|
| PBS job | 34026 (PBS Pro 14.0.1, submitted with student4's qsub wrapper; ran as student3) |
| Code | commit `686c9e3` |
| Nodes | compute00 (server) + compute01 (client), `nodes=2:ppn=20`, pbsdsh index 20 |
| Runtime | ~2.5 min (job log 20:43:55–20:46:12, compute-node clock) |
| Results | `/home/student4/.pbs_route/output/odp_results/verbs_34026/` (95 files, all readable by student4); copy in `results/verbs_34026/` (local, uncommitted) |
| Errors | `.err` empty; every run `ok` (both sides printed DONE); `errors.csv` empty |
| Build flags | `HAVE_VERBS_EXP HAVE_EXP_QUERY HAVE_EXP_ATTR_RESERVED HAVE_EXP_ODP_IMPLICIT_BIT HAVE_EXP_ODP_MAX_SIZE HAVE_EXP_REG_MR HAVE_EXP_IMPLICIT_MR_SIZE HAVE_EXP_PREFETCH HAVE_IBV_ACCESS_ON_DEMAND` |

## 2. Device / ODP facts (probe, both nodes)
`general_odp_caps = 0x1` (ODP_SUPPORT only, **implicit bit = 0**), `rc_odp_caps = 0xf` (send/recv/write/read), ODP MR max size 256 MB, memlock unlimited. Implicit registration (addr 0, `IBV_EXP_IMPLICIT_MR_SIZE`) **accepted** (errno 0); explicit ODP registration OK.
→ Reported as "implicit registration accepted by the driver and functional (see §5), although not advertised by the device" (D-020, D-024).

## 3. Memory registration cost (node A, mean of 5, µs)
| Buffer | Pinned reg | Pinned dereg | Explicit-ODP reg | Explicit-ODP dereg |
|---|---|---|---|---|
| 4 KB | 29.8 | 15.1 | 546.0 | 75.3 |
| 64 KB | 19.8 | 9.4 | 516.9 | 64.0 |
| 1 MB | 55.5 | 24.7 | 527.3 | 68.7 |
| 4 MB | 187.8 | 134.3 | 531.6 | 83.8 |
| 16 MB | 664.9 | 675.4 | 586.5 | 131.5 |
| 64 MB | 2 145.7 | 2 314.1 | 812.2 | 276.8 |
| 256 MB | 6 671.8 | 7 283.0 | 1 587.1 | 752.0 |
| Implicit, whole address space | — | — | 5.90 (1 sample) | 0.39 |

Job 33090 (same code, 3 days earlier) gave the same shape (e.g. 256 MB: pinned 6 654 µs, ODP 1 342 µs) → repeatable.
**Observation:** pinned registration grows ~linearly with size (page pinning); explicit-ODP registration has a ~0.5 ms floor and grows slowly; crossover between 4 and 16 MB; one implicit registration costs a few µs.

## 4. Verbs ping-pong latency (paper Fig. 4a method: 1000 iterations, no warm-up, one buffer for all sizes)
Mean of the per-run averages over 3 repetitions [min..max of the 3], µs:

| Size | Pin-down | Explicit-ODP | Implicit (accepted) |
|---|---|---|---|
| 1 B | 2.38 [2.37..2.40] | 4.21 [3.78..4.87] | 4.92 [4.85..5.00] |
| 2 B | 2.37 | 2.36 | 2.39 |
| 4 KB | 4.50 | 4.51 | 4.55 |
| 8 KB | 7.88 | 9.47 | 9.58 |
| 16 KB | 10.00 | 11.55 | 11.75 |
| 64 KB | 22.53 | 24.08 | 24.40 |
| 256 KB | 72.04 | 73.73 | 73.69 |
| 1 MB | 270.23 | 272.14 | 272.04 |

**Medians are identical across the three modes at every size** (e.g. 8 KB: 7.80–7.89 µs). The differences in the averages come entirely from the **first iteration**:

| Size | Pin first iter. | Explicit-ODP first iter. (3 reps) | Implicit first iter. (3 reps) |
|---|---|---|---|
| 1 B | 8.6–10.8 µs | 1 395 / 1 640 / 2 501 µs | 2 461 / 2 512 / 2 619 µs |
| 2 B–4 KB | 3.7–6.0 µs | ≈ pin (page already mapped) | ≈ pin |
| 8 KB | 9.3–9.6 µs | 1 580–1 622 µs | 1 591–1 768 µs |
| 64 KB | 23.8–26.7 µs | 1 412–1 937 µs | 1 816–1 878 µs |
| 1 MB | 271–272 µs | 2 160–2 172 µs | 2 080–2 090 µs |

**Paper comparison (qualitative):** the paper reports that Implicit-ODP degrades at its first message size (2 B) and above 8 KB, because of page faults in the first iteration. We see exactly this pattern: a ~1.4–2.6 ms first-iteration cost at the first size and again whenever the message first reaches new pages (≥ 8 KB); afterwards ODP latency equals pinned latency.

**Cross-check (perftest `ib_send_lat`, with warm-up, inline):** pinned and `--odp` give identical latency (2 B 1.06/1.06 µs; 64 KB 19.47/19.46; 1 MB 267.64/267.66 µs). perftest's warm-up hides the first-iteration fault, consistent with our medians. Our harness is ~1.2–3 µs slower in absolute terms (no inline, all sends signalled — D-024); use perftest for absolute small-message latency.

## 5. Page faults per message size (paper Fig. 5 method: fresh buffer per size)
ODP sysfs counters (client node; the server node shows the same):

| Size | Explicit-ODP `num_page_faults` / `num_page_fault_pages` | Implicit `num_page_faults` / `num_page_fault_pages` | Pin |
|---|---|---|---|
| 2 B | 1 / 1 | 1 / 1 | 0 / 0 |
| 4 KB | 1 / 1 | 1 / 1 | 0 / 0 |
| 8 KB | 1 / 2 | 1 / 2 | 0 / 0 |
| 16 KB | 1 / 4 | 1 / 4 | 0 / 0 |
| 64 KB | 1 / 16 | 1 / 16 | 0 / 0 |
| 256 KB | 1 / 64 | 1 / 64 | 0 / 0 |
| 1 MB | 1 / 256 | 1 / 256 | 0 / 0 |

**One fault event per side per message size, loading `size / 4 KB` pages** (minimum 1). Summed over both sides this is 2 pages for 2 B–4 KB and 512 pages at 1 MB, **which matches paper Fig. 5(a)/(b) exactly**. Pinned buffers never fault (control).
Implicit runs also show 2–8 `num_invalidations` with 0 invalidated pages (interpretation: the whole-address-space MR receives invalidation notifications for unrelated memory unmaps — not observed for explicit MRs).
These counters are the **direct evidence that transfers through the accepted implicit key are served by ODP page-faulting.**

## 6. First-iteration cost vs. RNR timer (paper Fig. 6 method: 1 MB, 256 iterations)
| RNR timer code (min. wait) | Pin it.1 | Explicit-ODP it.1 | Implicit it.1 | All modes, it. 2 / median 2..256 |
|---|---|---|---|---|
| 1 (0.01 ms) | 276 µs | 1 090 µs | 1 923 µs | 270.5 / 270.3–270.4 µs |
| 7 (0.12 ms) | 278 | 1 283 | 2 010 | 270.5 |
| 12 (0.64 ms) | 278 | 2 059 | 2 902 | 270.5 |
| 14 (1.28 ms) | 278 | 2 968 | 3 963 | 270.5 |
| 17 (3.84 ms) | 277 | 3 750 | 5 785 | 270.6 |

**Observation:** with ODP, the first 1 MB iteration costs 1.1–5.8 ms and grows monotonically with the RNR NACK timer; from iteration 2 on, all modes are identical (270.5 µs). Pinned memory is insensitive to the timer.
**Paper comparison:** the paper reports ~2 500 µs vs. ~150 µs (first vs. second iteration, 1 MB, EDR) and that a smaller RNR NACK timeout greatly reduces the first-iteration cost. **Same mechanism reproduced**; our second-iteration value is higher (270 µs) because our link is ~3× slower.
Single run per (mode, RNR) point → no spread estimate for this table (limitation).

## 7. Verbs bandwidth (paper Fig. 4b method; window 64, 100 iterations, no warm-up)
Mean [min..max] of 3 repetitions, MB/s:

| Size | Pin-down | Explicit-ODP | Implicit |
|---|---|---|---|
| 4 KB | 3 372 [3 368..3 378] | 3 382 | 3 326 |
| 8 KB | 3 658 [3 657..3 658] | **2 714** [2 659..2 769] | **2 717** [2 683..2 742] |
| 16 KB | 3 810 | 3 203 | 3 204 |
| 64 KB | 3 929 | 3 759 | 3 762 |
| 1 MB | 3 966 | 3 940 | 3 944 |

**Observation:** a bandwidth dip for both ODP modes starting at 8 KB (the first size touching new pages), recovering as the size grows (−0.7 % at 1 MB). The first 64-message window at 8 KB takes ~4.8–5.5 ms with ODP vs. 0.14 ms pinned; with only 100 windows this one-time cost lowers the mean. **The same dip-and-recover shape appears in the paper's Fig. 4(b).** Peak bandwidth 3.97 GB/s (paper: ~11.8 GB/s on EDR).

## 8. Protocol schemes (smoke tests only, quick mode, ≤ 1 MB)
All four schemes **PASS** full-buffer validation (0 errors, 6 291 453 bytes checked per side, both directions):

| Scheme | Key | Registrations | Cache hits | Pinned (our count) | VmPin (kernel) | Copied bytes |
|---|---|---|---|---|---|---|
| Pin-down | — | 14 | 3 936 | 14.66 MB | 16 636 kB | 72.3 MB |
| Explicit-ODP | — | 14 | 3 936 | 10.53 MB (+4.13 MB ODP) | 12 604 kB | 72.3 MB |
| Implicit-ODP-Basic | implicit | 0 | 0 | 0 | 2 324 kB | 1 430.7 MB |
| Implicit-ODP-Optimal | implicit | 0 | 0 | 0 | 2 460 kB | 72.3 MB |

**Observation:** Basic and Optimal need no registration and no registration cache, and pin nothing by our accounting (the ~2.4 MB VmPin is the same for both and is attributed — interpretation — to queue-pair/completion-queue memory pinned by the driver). Basic copies ~20× more data than Optimal (packetized protocol). This matches the paper's Fig. 13 idea at prototype scale. **Latency/bandwidth of the four schemes (paper Fig. 11) has NOT been measured yet** (job 03).

## 9. What is reproduced, what is not
| Paper element | Status |
|---|---|
| Fig. 4(a) verbs latency, first-size and >8 KB degradation | **Reproduced qualitatively** (same mechanism, different absolute values) |
| Fig. 4(b) verbs bandwidth dip and recovery | **Reproduced qualitatively** |
| Fig. 5 pages loaded by page faults per size | **Reproduced** (1 fault, size/4 KB pages per side; 2 → 512 pages total) |
| Fig. 6 first-iteration fault cost and RNR-timer dependence | **Reproduced qualitatively** (1.1–5.8 ms vs 270 µs; monotonic in RNR timer) |
| Registration cost motivation | **Measured** (pinned vs explicit ODP vs one implicit registration) |
| Fig. 11 MPI-level latency/bandwidth of 4 schemes | **Not yet** (job 03, prototype level only) |
| Fig. 13 pinned buffer size | **Partially** (prototype smoke tests; not per application) |
| Fig. 12 applications (NPB, AWP-ODC, Graph500) | **Not reproducible** (no full MPI library; D-008) |

## 10. Figures
Generated by `analysis/plot.py` from the job 34026 CSVs (copies kept in `reports/figures_34026/`). Paper values are drawn only where the paper states a number in its text (× markers).

| Figure | Shows | Section |
|---|---|---|
| ![](figures_34026/reg_cost.png) | Registration time vs. buffer size, pinned vs. explicit ODP | §3 |
| ![](figures_34026/fig4a_verbs_latency.png) | Verbs latency (average of 1000 iterations, no warm-up), band = min..max of 3 repetitions — compare paper Fig. 4(a) | §4 |
| ![](figures_34026/fig5_pages_loaded.png) | Pages loaded by ODP page faults per message size, sender + receiver (implicit and explicit lines coincide) — compare paper Fig. 5 | §5 |
| ![](figures_34026/fig5_first_iteration.png) | First-iteration vs. median latency with a fresh buffer per size | §4/§5 |
| ![](figures_34026/fig6_per_iteration.png) | Per-iteration latency at 1 MB for RNR timer codes 1–17 (line style = memory mode, colour = RNR code) — compare paper Fig. 6 | §6 |
| ![](figures_34026/fig4b_verbs_bandwidth.png) | Verbs bandwidth, window 64 — compare paper Fig. 4(b) | §7 |

## 11. Limitations and anomalies
- Implicit ODP is "accepted by the driver", not advertised by the device (implicit bit 0, FW 10.10.5020; UCX refuses such firmware).
- Different hardware: Connect-IB / 40 Gb/s vs. ConnectX-4 EDR; 2 nodes, 1 process each.
- Our verbs harness: ~1.2–3 µs fixed overhead vs perftest (by design, D-024).
- Explicit-ODP 1 B first iteration varied strongly between repetitions (1.4–2.5 ms); Fig. 6 data are single runs.
- Registration cost measured on one node, 5 repetitions; implicit registration timed once.
- ODP sysfs counters are node-wide (whole nodes were reserved to minimise interference).
- Compute-node clocks ~38 min behind the login node (does not affect measurements).
