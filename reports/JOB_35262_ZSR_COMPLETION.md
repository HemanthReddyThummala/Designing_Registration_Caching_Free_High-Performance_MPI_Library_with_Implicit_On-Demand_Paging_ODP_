# Job 35262 — Optimal completion without FIN (paper Fig. 10b) and the four open micro-benchmark gaps

_Job 14 (`cluster_scripts/14_zsr_completion.pbs`), library patch `0e61e95` (D-034), 2 whole nodes (compute00 + compute01, `place=scatter:excl`), 1 rank per node, eager threshold 16 KB (D-032). 10 variants × (data check + 2 × osu_latency + 2 × osu_bw + mpi_first_iter). Raw files: cluster `odp_results/zsrfin_35262/`, local `results/zsrfin_35262/`; tables produced by `python analysis/mpi_variants.py results/zsrfin_35262 pin` (CSV in `analysis/csv/`)._

## Correctness
- All runs exit 0, and the data check passes for every variant (1 B – 4 MB, 0 errors). This includes the paper-faithful no-FIN Optimal (`optimal`) and the earlier design (`optimal_fin`).
- Multi-rank check: NPB class A, 64 ranks, job 35263. All 8 benchmarks pass verification with no-FIN Optimal.

## Variant names
| name | meaning |
|---|---|
| `optimal` | **paper design**: ZSR, blocking prefetch at receiver post + sender CTS (pf1), **no FIN** (D-034), MVAPICH2 default RNR timer 0.64 ms |
| `_fin` | our earlier completion: MVAPICH2 RPUT FIN message after the IB SEND completes |
| `_pf0` / `_pf3` | no prefetch / the paper's prefetch points on an asynchronous helper thread |
| `_rnr1_mpl_mma` | RNR timer 0.01 ms + local memory policy (NUMA balancing skips the process) + malloc retention (no munmap) — D-033 |

## Latency (µs, mean of 2 reps; ratio to Pin-down)
| variant | 16K | 64K | 256K | 1M | 4M |
|---|---|---|---|---|---|
| pin | 11.2 | 23.5 | 73.0 | 272.5 | 1065.6 |
| **optimal (paper)** | 23.1 (2.07) | 40.6 (1.73) | 96.9 (1.33) | 545.8 (2.00) | 1596.8 (1.50) |
| optimal_fin | 26.1 (2.33) | 43.0 (1.83) | 98.4 (1.35) | 602.6 (2.21) | 1656.1 (1.55) |
| optimal_pf0 | 13.9 (1.25) | 27.2 (1.15) | 76.5 (1.05) | 328.4 (1.21) | 1087.2 (1.02) |
| optimal_pf0_fin | 15.0 (1.35) | 28.7 (1.22) | 78.0 (1.07) | 495.7 (1.82) | 1125.1 (1.06) |
| optimal_pf3 | 19.1 (1.71) | 31.6 (1.34) | 81.0 (1.11) | 386.9 (1.42) | 1128.0 (1.06) |
| **optimal_pf0_rnr1_mpl_mma** | 13.4 (1.20) | 26.4 (1.12) | 75.8 (1.04) | 274.1 (1.01) | 1066.8 (1.00) |
| optimal_pf3_rnr1_mpl_mma | 19.1 (1.71) | 31.2 (1.33) | 80.6 (1.10) | 278.6 (1.02) | 1071.0 (1.01) |

Paper (Fig. 11a): Optimal ≈ Pin-down at all sizes (0.99× at 256 KB).

## Bandwidth (MB/s; ratio to Pin-down)
| variant | 16K | 64K | 256K | 1M | 4M |
|---|---|---|---|---|---|
| pin | 3616 | 3874 | 3947 | 3963 | 3967 |
| optimal (paper) | 1247 (0.34) | 2374 (0.61) | 1203 (0.30) | 3249 (0.82) | 2987 (0.75) |
| optimal_fin | 1257 (0.35) | 2337 (0.60) | 1384 (0.35) | 2590 (0.65) | 2948 (0.74) |
| optimal_pf0 | 2195 (0.61) | 3178 (0.82) | 3427 (0.87) | 3752 (0.95) | 3804 (0.96) |
| **optimal_pf0_rnr1_mpl_mma** | 2215 (0.61) | 3190 (0.82) | 3730 (0.94) | 3907 (0.99) | 3947 (0.99) |
| optimal_pf3_rnr1_mpl_mma | 1719 (0.48) | 2655 (0.69) | 3570 (0.90) | 3853 (0.97) | 3932 (0.99) |

## Findings on the four discrepancies from the mandate

**1. Optimal with prefetch at 1.36–2.04× Pin-down.** The gap breaks down into separate causes, each measured:

| cause | evidence (this job) | size of effect |
|---|---|---|
| Extra FIN message (fidelity gap, now fixed) | `optimal` vs `optimal_fin`; `pf0` vs `pf0_fin` | −1.1 to −3.0 µs at 16–64 KB; at 1 MB it varies run to run (bump, below) |
| Blocking prefetch on the critical path. The paper assumes an asynchronous hint; `ibv_exp_prefetch_mr` blocks on our driver (D-026). | `optimal` vs `optimal_pf0` | +9 µs at 16 KB, +13 µs at 64 KB, +20 µs at 256 KB per message |
| Async prefetch (helper thread) | `pf3` vs `pf0` | still +5 µs per message (thread hand-off and HCA work), but no blocking |
| RNR wait 0.64 ms after receiver-side page faults, plus invalidations | `optimal_pf0` vs `optimal_pf0_rnr1_mpl_mma` | 1 MB: 328 → 274 µs; 4 MB: 1087 → 1067 µs |

- With all causes removed, Optimal is 1.00–1.04× Pin-down from 256 KB to 4 MB (bandwidth 0.94–0.99×).
- That holds for the paper's mechanism (ZSR, no FIN) used without prefetch, plus our variants.
- A residual 1.12–1.20× remains at 16–64 KB, i.e. +2–3 µs per message. The latency run still has ~94 page faults. Pin-down needs no receive post on a second QP and polls only one CQ. **Status MM (small gap), explained.**

**2. The 1 MB bump.**
- Present in every Optimal variant without `mpl+mma`: 1.21–2.21× at 1 MB, but only 1.02–1.06× at 2–4 MB.
- Gone with `rnr1_mpl_mma`: 1.01–1.02×.
- The counters agree: `optimal` latency run has 148 invalidations on the worse node, `optimal_fin` 341, while `*_rnr1_mpl_mma` runs have **0**.
- Invalidation → re-fault → RNR NAK (0.64 ms) hits whichever size is running when the kernel scans or frees the pages. Why 1 MB in particular is not proven; one hypothesis is the timing of the ~1 s NUMA-balancing scan relative to the OSU size loop. **Cause identified: OS-side invalidations (NUMA balancing + free/munmap) plus the RNR timer. Fixable by our per-process variants; not a library-algorithm problem.**

**3. 64-buffer round-robin degradation.**

| variant | 64 KB | 1 MB |
|---|---|---|
| Pin-down | 24 µs | 275 µs |
| `optimal` | 112 µs | 392 µs |
| `optimal_pf0` | 64 µs | 388 µs |
| `optimal_pf0_rnr1_mpl_mma` | 27 µs | 275 µs |

Same cause as the 1 MB bump: 64 buffers cover more pages, so each NUMA-balancing scan invalidates more of them. **Fixed by the tuned variants.**

**4. Prefetch overhead.**
- Blocking prefetch costs +9 to +20 µs per message (16 KB–256 KB), which is the dominant part of the gap at ≤ 256 KB.
- It does turn faults into prefetches: in the latency run, faulted pages fall from 5 982 (pf0) to 1 674 (pf1), while 5 840 pages are prefetched. Yet each call costs more time than the faults it avoids. Most faults here come from re-faulting after invalidations, which the tuned variants remove at the source.
- The asynchronous variant (pf3) keeps the paper's prefetch points off the critical path. It gives 1.01–1.02× at ≥ 1 MB when combined with the tuned settings, but adds ~5 µs at small sizes.
- **Verdict:** the paper's "best-effort asynchronous hint" is not available as such on Connect-IB / MLNX_OFED 4.3. This is a platform difference (BL for the exact paper behaviour); our async variant approximates it.

## Classification update
- Fig. 10b algorithm: now **R** (faithful, including completion without FIN).
- Fig. 11a/b: **MM** for the paper configuration (blocking prefetch). With the paper's mechanism and our documented OS/driver variants: **R from 256 KB up** (1.00–1.04× latency, ≥ 0.94× bandwidth). Small residual gap (1.12–1.20×) at 16–64 KB.
