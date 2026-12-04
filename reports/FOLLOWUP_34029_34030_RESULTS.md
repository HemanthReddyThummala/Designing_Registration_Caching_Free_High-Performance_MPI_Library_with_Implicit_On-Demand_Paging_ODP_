# Follow-up experiments (D-025): why does Fig. 11 differ? — jobs 34029 and 34030

_Written 2026-12-01 from the raw files `results/diag_34029/` and `results/ablation_34030/` (uncommitted raw data). Measured values only. Prototype-level results (our two-process messaging layer), not MVAPICH2._

## 1. Execution status
| | (a) Job 34029 — read-only diagnostics + prefetch timing | (b) Job 34030 — corrected prefetch ablation |
|---|---|---|
| Script | `cluster_scripts/05_kernel_prefetch_diag.pbs` | `cluster_scripts/06_prefetch_ablation.pbs` |
| Code | commit `cdfe74f` | commit `cdfe74f` |
| Nodes | compute00 (1 node, `nodes=1:ppn=20`) | compute00 (server) + compute01 (client, pbsdsh index 20) |
| Submitted | once, via student4's qsub wrapper (ran as student3) | once, same |
| Result | completed, `.err` empty, build OK | completed, `.err` empty, 9/9 runs `ok`, **9/9 VALIDATION PASS** (25 165 821 B/side, 0 errors) |
| Results | `/home/student4/.pbs_route/output/odp_results/diag_34029/` | `/home/student4/.pbs_route/output/odp_results/ablation_34030/` |
| System changes | none (settings only read with `cat`) | none (`/proc/vmstat` only read) |

**Code changes behind them (commit `cdfe74f`):** `verbs_pingpong -t prefetch` (times single `ibv_exp_prefetch_mr` calls); `proto_bench -P` now disables only the per-message prefetch and the new `-N` disables only the start-up prefetch of the eager buffers (fixing the confounded ablation of job 34027); `results_init` split out of `lib_pair.sh` for single-node jobs.

## 2. (a) Kernel settings of compute00 (read-only)
| Setting | Value | Relevance |
|---|---|---|
| `kernel/numa_balancing` | **1 (enabled)** | periodically unmaps process pages to sample NUMA access → can invalidate ODP mappings |
| `numa_balancing_scan_period_min/max_ms` | 1 000 / 60 000 | scanning every 1–60 s |
| `numa_balancing_scan_size_mb` | 256 | MB of address space scanned per period |
| `transparent_hugepage/enabled`, `defrag` | **always**, **always** | huge pages and compaction can remap pages |
| `vm/zone_reclaim_mode`, `swappiness` | 0, 60 | — |
`numactl` is not installed. Full file: `figures_followup/kernel_settings_compute00.txt`.

## 3. (a) Cost of one prefetch call (`ibv_exp_prefetch_mr`), median µs
"mapped" = 200 calls on a buffer whose pages the HCA has already mapped (the situation inside the OSU loop); "fresh" = 20 new buffers, one call each.

| Range | explicit, mapped | explicit, fresh | implicit, mapped | implicit, fresh |
|---|---|---|---|---|
| 4 KB | 6.05 | 7.73 | 6.74 | 5.41 |
| 16 KB | 6.76 | 8.04 | 0.62 | 6.27 |
| 64 KB | 0.67 | 13.48 | 8.21 | 7.90 |
| 256 KB | 12.26 | 17.74 | 12.31 | 13.71 |
| 1 MB | 0.58 | 48.66 | 30.61 | 37.52 |
| 4 MB | 159.98 | 197.62 | 0.92 | 157.17 |

- 0 failed calls; fresh calls loaded exactly `size/4 KB` pages per call (`num_prefetch_pages`), mapped calls loaded none.
- **Observation:** a prefetch call is **not free even when nothing needs to be mapped**, and its cost on mapped pages is erratic: either ~0.6–0.9 µs or 6–160 µs, alternating between sizes and between key types without a monotonic pattern. Fresh calls grow with the range (≈ 5 µs at 4 KB → 157–198 µs at 4 MB), i.e. the call does the mapping work synchronously in this driver.
- **Consequence:** at 64 KB with the implicit key (Optimal's case) one call costs 8.2 µs → 2 calls per message ≈ 16 µs, matching the +16.4 µs Optimal penalty measured in job 34027.

## 4. (b) Corrected ablation — Optimal with vs. without per-message prefetch
Means of 3 repetitions [min..max], all three configurations in the same job:

| Size | Pin-down latency µs | Optimal (paper design) | Optimal w/o per-message prefetch |
|---|---|---|---|
| 1 B | 1.78 | 1.79 | 1.79 |
| 4 KB | 4.40 | 4.41 | 4.42 |
| 16 KB | 9.12 | 9.17 | 9.47 |
| 32 KB | 14.68 | 27.47 [24.16..29.18] | 17.45 |
| 64 KB | 23.16 | 39.51 | 25.91 |
| 256 KB | 72.57 | 101.10 | **75.39** (1.04 × pin) |
| 1 MB | 271.54 | 740.14 [707..776] | **273.78** (1.01 × pin) |
| 2 MB | 536.44 | 1 382.03 | 1 646.50 [1 450..1 749] |
| 4 MB | 1 064.98 | 1 963.11 | 1 403.41 [1 341..1 524] |

| Size | Pin-down bandwidth MB/s | Optimal (paper design) | Optimal w/o per-message prefetch |
|---|---|---|---|
| 32 KB | 3 774 | 3 077 | **3 774** |
| 256 KB | 3 944 | 3 369 | **3 943** |
| 1 MB | 3 963 | 3 499 | **3 962** |
| 4 MB | 3 967 | 3 751 | **3 967** |

ODP counters (client, latency test): at 1 MB Optimal *with* prefetch had 126–145 faults and 3 082 invalidated pages per run; *without* prefetch only 2 faults (first touch, 256 pages) and 0 invalidated pages. At 4 MB both variants show ~3 000 invalidated pages (with: 193–194 faults; without: 91–199 faults).

Kernel counters (`/proc/vmstat`, deltas around each run, both nodes): **NUMA-balancing scanning was active during every run** (`numa_pte_updates` 10 841–13 569, `numa_hint_faults` 1 818–2 916 per node per run, for Pin-down as well); `numa_pages_migrated` = 0, `pgmigrate_success` = 0, `thp_split` = 0, `thp_fault_alloc` ≈ 7 per run.

Figure: ![](figures_followup/followup_ablation_ratio.png)  Prefetch cost: ![](figures_followup/followup_prefetch_cost.png)

## 5. Which suspected causes are supported?
| Suspected cause (from job 34027) | Verdict | Evidence |
|---|---|---|
| **Per-message prefetch on the critical path makes Optimal slower than Pin-down (32 KB–1 MB)** | **Supported (strong)** | Removing only the per-message prefetch brings Optimal to Pin-down: bandwidth identical (ratio 0.999–1.000 from 32 KB to 4 MB), latency 1.19 → 1.01 × pin from 32 KB to 1 MB; measured single-call cost 0.6–160 µs on already-mapped pages (8.2 µs at 64 KB implicit ≈ the observed +16 µs for 2 calls). |
| "≈ 7 µs per prefetch call" (earlier inference) | **Partly supported** | True at some sizes (4 KB 6–7 µs, 64 KB implicit 8.2 µs) but the cost is erratic (0.6–160 µs) — no single per-call figure. |
| **Prefetch also causes extra page faults / invalidations at 1 MB** | **Supported (observational)** | 1 MB: with prefetch 126–145 faults + 3 082 invalidated pages; without prefetch 2 faults + 0 invalidated pages, same job, 3 reps each. The mechanism inside the driver is unknown. |
| **Kernel page activity (NUMA balancing) invalidates ODP mappings at ≥ 2 MB** | **Plausible, not proven** | NUMA balancing is enabled and its scanning (≈ 11–13 k PTE updates/run) runs during every run; ~3 000 pages are invalidated at 2–4 MB even without prefetch; no page migrations or THP splits were recorded. Proof would require disabling NUMA balancing — a system change we must not make. |
| Basic ≈ Pin-down up to 1 MB because copies are hidden behind a ~4 GB/s link | **Uncertain (not tested)** | Consistent with all data, but no experiment isolated copy cost (experiment (c) was skipped). |
| Basic's large latency at 2–4 MB comes from receive-side faults + RNR waits | **Uncertain (not tested)** | Faults/invalidations present (job 34027); RNR sweep (experiment (c)) skipped. |

## 6. What this means for the reproduction (interpretation)
- The paper's **design idea** — a registration-cache-free zero-copy rendezvous over send/recv with an implicit key — **does reach Pin-down performance on our system from 32 KB to 1 MB, but only without the per-message prefetch** that the paper adds after RTS/CTS. With the prefetch (the paper's exact design) it does not, because the prefetch call is expensive and erratic in our driver/firmware (MLNX_OFED 4.3, Connect-IB FW 10.10, implicit ODP not advertised).
- The "Optimal without per-message prefetch" variant is **our modification** for diagnosis; it is not the paper's design and must be labelled as such.
- At 2–4 MB neither variant matches Pin-down on our system; the evidence points to ODP invalidations that are present even without prefetch (likely kernel-driven), not proven.

## 7. Limitations
Prefetch timing on one node only; ablation 3 repetitions, one job; NUMA-balancing link inferred from counters (node-wide), not proven; settings read only on compute00 (compute01 assumed identical); experiment (c) (RNR sweep) not run.
