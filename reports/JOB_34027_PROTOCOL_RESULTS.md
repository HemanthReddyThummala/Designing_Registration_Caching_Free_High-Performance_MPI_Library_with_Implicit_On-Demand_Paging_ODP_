# Job 34027 — protocol-level results (paper Fig. 11, Fig. 13 at prototype scale)

_Written 2026-12-01 from the raw files of job 34027 (`results/mpi_34027/`, processed by `analysis/collect.py` / `analysis/plot.py`). Measured values only. These are results of **our two-process messaging prototype** that implements the paper's four schemes — not of the authors' MVAPICH2 and not of an MPI library._

## 1. Execution status
| Item | Value |
|---|---|
| PBS job | 34027, submitted once with student4's qsub wrapper (ran as student3), commit `eb799bf` |
| Nodes | compute00 (server) + compute01 (client, pbsdsh index 20) |
| Runtime | 20:55:33–20:58:49 (compute-node clock), ~3.5 min |
| Runs | 4 schemes × 3 repetitions + 1 ablation run (Optimal without prefetch) — all `ok` |
| Correctness | **VALIDATION PASS in all 13 runs** (25 165 821 bytes checked per side, 0 errors) |
| Errors | `.err` empty; `errors.csv` empty |
| Results | `/home/student4/.pbs_route/output/odp_results/mpi_34027/` (34 files, readable by student4); local copy `results/mpi_34027/` (uncommitted) |
| Implicit key | `key=implicit` for Basic/Optimal (driver accepted implicit registration; device does not advertise it — D-020/D-024) |

Method: OSU defaults (latency 10 000/100 skip ≤ 8 KB, 1 000/10 above; bandwidth window 64, 100/10 ≤ 8 KB, 20/2 above), sizes 1 B–4 MB, eager threshold 16 KB (D-007).

## 2. Latency (µs, mean of 3 repetitions [min..max])
| Size | Pin-down | Explicit-ODP | Implicit-ODP-Basic | Implicit-ODP-Optimal | Optimal w/o prefetch (1 run) |
|---|---|---|---|---|---|
| 1 B | 1.75 [1.72..1.77] | 1.77 | 1.78 | 1.79 | 46.33 † |
| 8 B | 1.63 | 1.62 | 1.65 | 1.64 | 1.60 |
| 8 KB | 5.84 | 5.83 | 5.88 | 5.86 | 6.31 |
| 16 KB | 9.13 | 9.13 | 9.18 | 9.19 | 9.56 |
| 32 KB | 14.70 | 29.00 | 14.08 | 29.11 | 17.54 |
| 64 KB | 23.18 | 37.41 | 23.17 | 39.61 | 25.98 |
| 256 KB | 72.59 | 95.13 | 73.79 | 100.01 | 75.50 |
| 1 MB | 271.76 | 343.93 | 272.60 | 725.87 [664..763] | 837.37 |
| 2 MB | 536.48 | 702.65 | **5 060.49** [5 054..5 065] | 1 425.36 | — |
| 4 MB | 1 064.97 | 1 426.73 | **3 146.85** | 1 981.48 | 1 066.30 |

† the ablation also disables the one-time prefetch of the eager buffers at start-up (see §6).

## 3. Bandwidth (MB/s, mean [min..max])
| Size | Pin-down | Explicit-ODP | Basic | Optimal | Optimal w/o prefetch (1 run) |
|---|---|---|---|---|---|
| 8 KB | 3 744 | 3 746 | 3 737 | 3 755 | 3 757 |
| 16 KB | 3 832 | 3 831 | 3 822 | 3 844 | 3 843 |
| 32 KB | 3 772 | 2 913 [2 444..3 663] | 3 886 | 3 023 | 3 772 |
| 64 KB | 3 870 | 3 003 | 3 918 | 3 291 [2 957..3 553] | **288** |
| 256 KB | 3 944 | 3 399 | 3 941 | 3 338 | 3 942 |
| 1 MB | 3 963 | 3 506 | 3 948 | 3 497 | 3 962 |
| 4 MB | 3 967 | 3 672 | 3 950 | 2 972 [1 648..3 636] | 3 967 |

## 4. Comparison with the paper (256 KB, the size the paper quotes)
Absolute values are not comparable (our link ≈ 3× slower, D-024); the meaningful comparison is **relative to Pin-down**:

| Scheme | Ours latency / Pin | Paper latency / Pin | Ours bandwidth / Pin | Paper bandwidth / Pin |
|---|---|---|---|---|
| Explicit-ODP | 1.310 | 0.999 | 0.862 | 1.001 |
| Implicit-ODP-Basic | 1.016 | 1.267 | 0.999 | 0.660 |
| Implicit-ODP-Optimal | 1.378 | 0.988 | 0.846 | 1.000 |

(From `figures_34027/comparison_256KB.csv`; paper values from its text: 40.54 / 40.49 / 51.36 / 40.04 µs and 11 782.91 / 11 794.57 / 7 773.62 / 11 782.62 MB/s.)

## 5. What agrees with the paper and what does not
**Agrees (confirmed observations):**
- **Below 16 KB all four schemes perform the same** (latency within 0.05 µs, bandwidth within ~2 %) — the paper states exactly this ("same copy and issue overhead").
- **Registration-cache-free operation:** Basic and Optimal performed **0 registrations** and used **no registration cache**, while Pin-down and Explicit-ODP needed 18 registrations and 27 456 cache hits per run.
- **Pinned memory (Fig. 13 idea, per process):** Pin-down 27.2 MB pinned (kernel VmPin 28.9 MB); Explicit-ODP 10.5 MB (pre-allocated buffers) + 16.7 MB ODP-registered (VmPin 12.6 MB); Basic and Optimal **0 B** by our accounting (VmPin 2.3 / 2.5 MB, the same small baseline — interpretation: queue-pair/completion-queue memory).
- **Basic copies far more data:** 29.2 GB copied per run vs 0.50 GB for the other schemes (≈ 58×), the overhead the paper attributes to the packetized design.

**Does NOT agree (confirmed observations):**
- The paper's central Fig. 11 claim — **Optimal ≈ Pin-down, Basic clearly worse** — is **not reproduced** on our system. In the rendezvous range we measure:
  - Optimal **slower** than Pin-down (32 KB–4 MB: +14 µs at 32–64 KB, ×1.38 at 256 KB, ×2.7 at 1 MB) and lower bandwidth (0.75–0.88 of Pin-down);
  - Basic **equal** to Pin-down up to 1 MB (latency and bandwidth), but much worse at 2 MB (×9.4 latency) and 4 MB (×3.0 latency) while its bandwidth stays at Pin-down level;
  - Explicit-ODP slower than Pin-down (+14 µs at 32–64 KB, ×1.31 at 256 KB) — the paper shows it equal to Pin-down.

## 6. Evidence about the causes (observations + interpretation)
1. **Per-message prefetch cost** (observation): at 32–64 KB, where the ODP counters show **no page faults** during the latency runs, Optimal (+14.4 / +16.4 µs) and Explicit-ODP (+14.3 / +14.2 µs) are slower than Pin-down by the same amount, and both issue 2 prefetch calls per rendezvous message (2 020 prefetches per 1 010-iteration latency run). Optimal without prefetch is only +2.8 µs above Pin-down at these sizes. **Interpretation:** each `ibv_exp_prefetch_mr` call costs ≈ 7 µs on the critical path on our system (MLNX_OFED 4.3, Connect-IB), which outweighs its benefit when the pages are already mapped. *Not yet measured directly.*
2. **Repeated page faults after kernel invalidations** (observation): at ≥ 1 MB the ODP schemes show `num_invalidation_pages` ≈ 2 000–3 300 per run and new page faults (e.g. Optimal 1 MB: 98–134 faults, 486–666 pages; Basic 4 MB: 765 faults, 3 063 pages), while Pin-down shows none. The worst values (Optimal 4 MB bandwidth 1 648 MB/s in rep. 3) coincide with the most faults (259). **Interpretation (hypothesis):** the kernel periodically unmaps/migrates pages of the process (candidate: automatic NUMA balancing or transparent-huge-page activity), ODP invalidates the HCA mappings, and the next transfer faults again; receive-side faults cause RNR NACK waits (0.64 ms each at the default RNR timer), which would explain the large, systematic Basic latency at 2–4 MB. *Not verified* — needs the kernel settings of the compute nodes.
3. **Why Basic ≈ Pin-down up to 1 MB here but not in the paper** (interpretation): on our ~4 GB/s link the extra CPU copies (memcpy, ≫ 4 GB/s) are hidden behind the transfer of the next chunk; on the paper's ~12 GB/s link the copies become the bottleneck. *Not verified.*
4. **Ablation design limitation (our mistake, documented):** `-P` disables both the per-message prefetch and the start-up prefetch of the eager bounce buffers. The ablation therefore also shows first-touch faults in the eager range (1 B: 46.3 µs; 2 KB 95.4 µs; 4 KB 122.1 µs) and a bandwidth collapse at 64–128 KB (288 / 175 MB/s, 99 faults at 64 KB), so it does not isolate the per-message prefetch effect cleanly, and it is a single run.

> **Update (follow-up jobs 34029/34030, `FOLLOWUP_34029_34030_RESULTS.md`):** cause 1 is **supported** — with the per-message prefetch removed (start-up prefetch kept), Optimal matches Pin-down from 32 KB to 1 MB (bandwidth ratio 0.999–1.000, latency 1.01–1.19 ×), and one prefetch call measured 0.6–160 µs on already-mapped pages (erratic, not a constant 7 µs). The 1 MB invalidations/faults disappear without prefetch. Cause 2 (kernel invalidations at ≥ 2 MB) remains **plausible but unproven** (NUMA balancing enabled and active; cannot be disabled by us). Causes 3 and the RNR part of 2 remain **untested**. Point 4's confounded ablation has been replaced by the corrected one.

## 7. Figures
| Figure | Shows |
|---|---|
| ![](figures_34027/fig11a_latency.png) | Latency of the four schemes (band = min..max of 3 reps) + ablation (dotted) — compare paper Fig. 11(a) |
| ![](figures_34027/fig11b_bandwidth.png) | Bandwidth, window 64 — compare paper Fig. 11(b) |

## 8. Limitations
- Prototype, 2 processes, not MVAPICH2; different hardware (Connect-IB / 40 Gb/s vs ConnectX-4 EDR); implicit ODP accepted but not advertised by the device.
- Prefetch cost and the source of invalidations are inferred from counters, not measured directly.
- Ablation: one run, confounded (see §6.4).

## 9. Additional experiments that would settle the open questions (not run; need approval)
1. **Read-only diagnostic job** on the compute nodes: record `/proc/sys/kernel/numa_balancing`, transparent-huge-page settings and `ibv_exp_prefetch_mr` call latency (small addition to `verbs_pingpong`). No system changes.
2. **Corrected ablation, 3 repetitions:** separate "no per-message prefetch" from "no start-up prefetch"; optionally a variant that prefetches a buffer only on its first use (our optimisation, clearly labelled).
3. RNR-timer sweep for Basic/Optimal at 1–4 MB to test the RNR explanation.
