# Job 35252 — MPI-level results (ODP-patched MVAPICH2 2.3.7)

**Job:** 35252 (`cluster_scripts/08_mpi_odp_experiments.pbs`, commit `3c200e7`), 2026-12-05, compute00 + compute01, 1 rank per node, ~8 min.
**Library:** MVAPICH2 2.3.7 + `mpi/patches/0001-odp-registration-modes.patch` (state `5e474fc`), launched with `mpiexec -launcher pbs`.
**Results:** cluster `/home/student4/.pbs_route/output/odp_results/mpiexp_35252/`; laptop copy `results/mpiexp_35252/` (not committed).
**Analysis:** `python analysis/mpi_analyze.py results/mpiexp_35252` → `analysis/csv/mpi_*.csv`, figures copied to `reports/figures_mpi_35252/`.

## 1. What was run
| Variant | MVAPICH2 settings | Paper scheme |
|---|---|---|
| pin | `MV2_ODP_MODE=pin MV2_RNDV_PROTOCOL=RPUT` | Pin-down (registration cache + RDMA write) |
| explicit | `MV2_ODP_MODE=explicit MV2_RNDV_PROTOCOL=RPUT` | Explicit-ODP (+ prefetch) |
| explicit_nopf | as explicit + `MV2_ODP_PREFETCH=0` | ablation (ours) |
| basic | `MV2_ODP_MODE=implicit MV2_RNDV_PROTOCOL=R3` | Implicit-ODP-Basic |
| optimal | `MV2_ODP_MODE=implicit MV2_RNDV_PROTOCOL=RPUT MV2_ODP_ZSR=1` | Implicit-ODP-Optimal (+ prefetch, paper design) |
| optimal_nopf | as optimal + `MV2_ODP_ZSR_PREFETCH=0` | ablation (ours, **not** the paper's design) |

All variants have `MV2_USE_RDMA_FAST_PATH=0 MV2_USE_SRQ=0 MV2_USE_ZCOPY_BCAST=0 MV2_USE_ZCOPY_REDUCE=0` (D-027/D-028).
For each variant: `mpi_odp_check` (correctness), `osu_latency -m 1:4194304 -i 1000 -x 200` ×3, `osu_bw -m 1:4194304 -i 100 -x 10` ×3, and `mpi_first_iter` (fresh-buffer first vs. steady iteration, 5 rounds per size; 64 buffers used round-robin).

**Validity:** 48/48 runs exit 0; `MPI_ODP_CHECK errors=0 PASS` for all 6 variants (1 B–4 MB, fresh buffers, 16-message windows, unexpected messages). Repetitions agree within ~2 %.

## 2. Latency (µs, mean of 3 runs; ratio to Pin-down of the same job)
| size | Pin-down | Explicit-ODP | Explicit no-pf | Basic | Optimal | Optimal no-pf |
|---|---|---|---|---|---|---|
| 1 B | 1.71 | 1.72 (1.01×) | 1.71 (1.00×) | 1.45 (0.85×) | 1.55 (0.91×) | 1.52 (0.89×) |
| 1 KB | 2.72 | 2.75 (1.01×) | 2.73 (1.00×) | 2.56 (0.94×) | 2.67 (0.98×) | 2.64 (0.97×) |
| 8 KB | 6.70 | 6.72 (1.00×) | 6.70 (1.00×) | 6.41 (0.96×) | 6.70 (1.00×) | 6.62 (0.99×) |
| 64 KB | 32.15 | 32.26 (1.00×) | 32.05 (1.00×) | 30.87 (0.96×) | 32.34 (1.01×) | 31.63 (0.98×) |
| 256 KB | 73.40 | 73.35 (1.00×) | 73.36 (1.00×) | 102.74 (1.40×) | 100.16 (1.36×) | 78.14 (1.06×) |
| 1 MB | 272.57 | 272.55 (1.00×) | 272.52 (1.00×) | 529.92 (1.94×) | 555.57 (2.04×) | 465.41 (1.71×) |
| 4 MB | 1065.83 | 1073.43 (1.01×) | 1075.16 (1.01×) | 1316.53 (1.24×) | 1574.09 (1.48×) | 1108.81 (1.04×) |

![latency](figures_mpi_35252/mpi_latency.png)
![ratio](figures_mpi_35252/mpi_ratio.png)

## 3. Bandwidth (MB/s, mean of 3 runs)
| size | Pin-down | Explicit-ODP | Explicit no-pf | Basic | Optimal | Optimal no-pf |
|---|---|---|---|---|---|---|
| 8 KB | 3648 | 3648 | 3644 | 3669 | 3672 | 3660 |
| 64 KB | 3889 | 3889 | 3889 | 3892 | 3895 | 3893 |
| 256 KB | 3945 | 3945 | 3945 | 3886 | 3339 | 2970 |
| 1 MB | 3962 | 3963 | 3963 | 2500 | 2662 | 3039 |
| 4 MB | 3967 | 3960 | 3958 | 2610 | 3110 | 3557 |

![bandwidth](figures_mpi_35252/mpi_bw.png)

## 4. Registration, cache and pinned memory (`MV2_ODP_STATS`, max of the 2 processes)
| Variant | run | real registrations | cache hits | cache misses | dreg bypassed | prefetches | peak MPI-pinned | peak VmPin |
|---|---|---|---|---|---|---|---|---|
| Pin-down | first_iter | 114 | 16 002 | 114 | 0 | 0 | **100.7 MB** | 108.8 MB |
| Explicit-ODP | first_iter | 114 | 16 002 | 114 | 0 | 114 | 20.4 MB (vbufs) | 28.5 MB |
| Basic | first_iter | **1** (implicit key) | 0 | 0 | 0 | 0 | **0** | 8.1 MB |
| Optimal | first_iter | **1** (implicit key) | 0 | 0 | 16 116 | 16 116 | **0** | 8.1 MB |
| Pin-down | latency r1 | 12 | 14 388 | 12 | 0 | 0 | 36.2 MB | 44.2 MB |
| Optimal | latency r1 | 1 | 0 | 0 | 14 400 | 14 400 | 0 | 8.1 MB |

(VmPin is the kernel's pinned-page count for the process; the remaining ~8 MB under implicit ODP is pinned by the driver/runtime, not by MPI registrations. Optimal's ZSR counters: 7 200 sends / 7 200 receives per process in one latency run.)

![pinned](figures_mpi_35252/mpi_pinned.png)

## 5. First iteration on fresh memory and 64-buffer round robin (median µs, one-way)
| Variant | 4 KB first/steady | 64 KB | 1 MB | 4 MB |
|---|---|---|---|---|
| Pin-down | 6 / 5 | 35 / 32 | 278 / 272 | 1070 / 1067 |
| Explicit-ODP | 6 / 5 | 33 / 32 | 275 / 272 | 1068 / 1067 |
| Basic | 10 / 5 | 37 / 29 | 314 / 304 | 1106 / 1099 |
| Optimal | 5 / 5 | 32 / 31 | 346 / 332 | 1256 / 1259 |
| Optimal no-pf | 5 / 5 | 31 / 30 | 279 / 277 | 1076 / 1069 |

64 distinct buffers, round robin (avg one-way µs): Pin-down 4.8 / 32.5 / 75.5 / 274.5 at 4 KB / 64 KB / 256 KB / 1 MB; Explicit-ODP 4.8 / 32.4 / 108.3 / 310.3; Basic 4.9 / 67.0 / 141.5 / 394.4; Optimal 5.1 / 103.5 / 99.0 / 396.1; Optimal no-pf 4.9 / 105.6 / 79.3 / 381.2.

![first iteration](figures_mpi_35252/mpi_firstiter.png)

## 6. Comparison with the paper and classification
| Paper claim | Our MPI-level result | Verdict |
|---|---|---|
| Implicit ODP removes the registration cache (no registrations/cache lookups on the critical path) | 1 registration per process (the implicit key), 0 cache hits/misses, all 16 116 rendezvous buffers bypass `dreg` | **Reproduced** |
| Implicit ODP pins (almost) no memory; Pin-down pins memory that grows with buffers used (Fig. 13) | Pin-down 100.7 MB peak MPI-pinned (grows with distinct buffers: 36 MB in OSU latency, 101 MB with 64 buffers), Explicit 20 MB (vbufs only), Basic/Optimal 0 | **Reproduced** (2 processes; qualitative, not the paper's application sizes) |
| Small/medium messages: implicit schemes comparable to Pin-down (Fig. 11) | ≤ 64 KB: Basic 0.85–0.96×, Optimal 0.91–1.01× of Pin-down latency; bandwidth equal | **Reproduced** |
| Large messages: Optimal ≈ Pin-down, better than Basic (Fig. 11) | Paper design (with prefetch): 1.36–2.04× Pin-down latency, 0.67–0.85× bandwidth at 256 KB–4 MB; worse than Basic in latency at ≥ 1 MB, better in bandwidth at 1–4 MB | **Measured but not reproduced** (same as the verbs/prototype level, D-026) |
| — (our ablation) | Optimal without per-message prefetch: 1.04–1.06× at 256 KB and 4 MB, but 1.71× at 1 MB; bandwidth 0.75–0.90× | diagnostic only, not the paper's design |
| Basic vs Optimal: Optimal wins for large messages | Latency: Basic better at 1–4 MB; bandwidth: Optimal better at 1–4 MB; Optimal no-pf better than Basic in both | **Partially reproduced** |
| Explicit-ODP behaves like Pin-down once pages are mapped | 1.00–1.01× at every size; prefetch on/off no difference in steady state | **Reproduced** |
| First-iteration cost of ODP page faults (Fig. 6, MPI level) | Basic 2× at 4 KB, ≤ 1.3× above; Pin-down's registration cost is small here (≤ 6 µs at 1 MB) | **Partially reproduced** (small effect; THP and fast pinning on this system) |

## 7. Observations and open questions (not proven)
- **Prefetch cost again dominates the gap for Optimal** at 256 KB and 4 MB (removing it brings Optimal to 1.04–1.06× of Pin-down), consistent with the verbs-level timing (job 34029: one `ibv_exp_prefetch_mr` per message is expensive).
- **The 1 MB point is an outlier for every implicit variant** (1.71–2.04×) and the 64-buffer test is 2–3× slower than Pin-down for implicit schemes at 64 KB. Both point to repeated ODP page faults or invalidations; the NUMA-balancing hypothesis (D-026) fits but is still **unproven**, because we may not change kernel settings.
- **Explicit-ODP with 64 buffers is 1.13–1.43× slower than Pin-down at 256 KB–1 MB**, although single-buffer runs are identical. This fits the same invalidation explanation (it only shows when many ODP pages are in use).
- **RNR effects were not measured separately at MPI level.** OSU's very first 1-byte value in the short smoke job (1.4 ms with only 10 warm-up iterations) disappears with 200 warm-up iterations here, which fits first-touch faults of the pre-registered vbuf pools.

## 8. Limitations
- 2 processes, point-to-point only; ~4 GB/s Connect-IB link instead of EDR; MVAPICH2 2.3.7 instead of the authors' unreleased 2017 build.
- The Optimal protocol (ZSR) is our reconstruction from the paper's text: an extra RC QP per remote peer, receiver posts the user buffer + prefetch before the CTS, sender does one IB SEND from the user buffer.
- The implicit key is accepted by the driver but not advertised by the device (D-020/D-024); it works (data checks pass) but this is not vendor-documented implicit ODP support.
