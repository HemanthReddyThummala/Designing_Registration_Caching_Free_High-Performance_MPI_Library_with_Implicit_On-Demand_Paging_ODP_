# Job 35302 — NPB class B, 64 ranks (paper Fig. 12a / Fig. 13 analogue)

_Script `cluster_scripts/19_npb_classB.pbs` (commit `148ee65`), 4 whole nodes × 16 ranks (`place=scatter:excl`), 2026-12-06. Library: patched MVAPICH2 2.3.7 with no-FIN Optimal (D-034) and prefetch of the pre-allocated buffers (D-035). Ran alone (no other job of ours on the cluster). Raw files: cluster `odp_results/npbB_35302/`, local `results/npbB_35302/`. Tables: `python -X utf8 analysis/app_analyze.py results/npbB_35302`. Figures: `figures_app/npbB_35302_time.png`, `figures_app/npbB_35302_pinned.png`._

## Correctness
- **126/126 runs verified:** 6 benchmarks × 7 variants × 3 repetitions, NPB verification SUCCESSFUL, exit 0.
- The paper's class-B set is CG, EP, FT, IS, MG, LU (SP missing in the paper's figure). We ran the same set.

## Time (s), mean of 3 (min–max), ratio to Pin-down

| bench | Pin-down | Explicit-ODP | Basic | Optimal | Pin [rnr1_mpl_mma] | Basic [rnr1_mpl_mma] | Optimal [pf3_rnr1_mpl_mma] |
|---|---|---|---|---|---|---|---|
| CG | 26.6 (24.9–28.4) | 25.3 **0.95×** | 35.0 **1.32×** | 38.0 **1.43×** | 25.7 0.97× | 25.1 **0.94×** | 36.8 **1.38×** |
| EP | 1.88 | 1.83 0.97× | 1.91 1.02× | 1.90 1.01× | 1.79 0.95× | 1.77 0.94× | 1.83 0.98× |
| FT | 4.96 | 10.4 **2.09×** | 166 **33.5×** | 26.5 **5.35×** | 4.72 0.95× | 4.90 **0.99×** | 5.55 **1.12×** |
| IS | 1.02 | 2.46 2.41× (0.93–3.71) | 1.01 0.99× | 1.39 1.36× | 1.03 1.01× | 0.86 0.84× | 1.05 1.03× |
| LU | 16.8 | 17.1 1.02× | 48.6 **2.90×** | 50.0 **2.98×** | 16.8 1.00× | 16.8 **1.00×** | 17.4 **1.03×** |
| MG | 3.10 | 2.88 0.93× | 9.38 **3.03×** | 9.25 **2.99×** | 2.97 0.96× | 3.07 0.99× | 3.44 1.11× |

![time](figures_app/npbB_35302_time.png)

## Pinned memory (Fig. 13) and HCA counters
Pinned memory: sum over 64 processes of MPI-pinned peak in MB, with kernel VmPin in brackets. Counters: page faults / invalidations, summed over the 4 nodes, mean of 3 runs.

| bench | Pin-down | Explicit-ODP | Basic | Optimal | Basic [tuned] | Optimal [tuned] |
|---|---|---|---|---|---|---|
| CG | 763 [1491] · 0/0 | 752 · 749/1 177 | **0** [728] · 21 040/7 701 | **0** · 20 121/7 225 | 0 · 89/30 | 0 · 132/19 |
| EP | 715 · 0/0 | 715 · 0/0 | **0** · 48/856 | **0** · 34/617 | 0 · 0/4 | 0 · 0/0 |
| FT | 4 642 [5 370] · 0/0 | 3 454 · 18 867/43 224 | **0** · 665 138/327 353 | **0** · 147 408/158 125 | 0 · 625/7 | 0 · 891/1 |
| IS | 3 668 · 0/0 | 3 452 · 5 906/13 494 | **0** · 195/17 | **0** · 1 392/1 468 | 0 · 0/0 | 0 · 647/2 |
| LU | 771 · 0/0 | 761 · 397/492 | **0** · 42 283/10 874 | **0** · 41 403/12 212 | 0 · 86/9 | 0 · 364/24 |
| MG | 788 · 0/0 | 778 · 417/449 | **0** · 33 586/19 710 | **0** · 33 075/20 362 | 0 · 0/0 | 0 · 227/5 |

![pinned](figures_app/npbB_35302_pinned.png)

## Comparison with the paper (Fig. 12a: 128 processes; Fig. 13)

| Paper claim | Ours (64 processes) | Verdict |
|---|---|---|
| Implicit schemes run NPB correctly with no registration cache | 126/126 verified; 1 registration per process | **R** |
| Implicit pins 0, Pin-down pins GBs (Fig. 13: ~2.3 GB at 128 procs) | Pin-down 715–4 642 MB, Basic/Optimal **0 MB** | **R** |
| Explicit-ODP pins far less than Pin-down (172 MB) | 715–3 454 MB. MVAPICH2's pre-allocated buffer pools dominate and are pinned in Explicit too. | **MM** (explained in the final report, Sec. 7.4) |
| Optimal ≈ Pin-down on NPB | Paper configuration: EP 1.01×, IS 1.36×, CG 1.43×, LU 2.98×, MG 2.99×, FT 5.35× | **MM** |
| Basic slower than Optimal for large-message codes | Paper configuration: FT Basic 33.5× vs Optimal 5.35× (agrees). LU/MG are equal. | partial |
| — (our variants, same algorithms) | Basic tuned 0.84–1.00×; Optimal tuned 0.98–1.12×, except CG 1.38× | close to Pin-down |

## Findings
1. **The paper-configuration gap is caused by HCA page faults after kernel invalidations.**
   - The slow runs have 20 000–665 000 faults and 7 000–327 000 invalidations.
   - With `rnr1_mpl_mma` the invalidations drop to ≤ 30 and the times reach Pin-down level.
   - The tuned variants change no protocol logic. They only shorten the RNR wait, set a local memory policy (NUMA balancing then skips the process) and keep freed malloc memory mapped.
   - This is the same mechanism found in the micro-benchmarks (job 35262).
2. **FT Basic (33.5×)** is the extreme case.
   - FT's all-to-all frees and reallocates large buffers, so each step re-faults them.
   - Basic additionally receives every packet into pre-allocated buffers. Those buffers are grown and freed by MVAPICH2 under load.
3. **With the variants, Basic is the fastest implicit scheme (0.84–1.00×).**
   - Optimal with the asynchronous prefetch thread (`pf3`) is 1.03–1.12×, but **1.38× on CG**.
   - CG sends many medium-size messages, where `pf3` adds ~5 µs per message (job 35262) and the second-QP receive post adds 2–3 µs.
   - A `pf0` Optimal variant was not part of this job. In job 35263 (class A) it was 4.26× on CG, worse than `pf3`.
4. **Explicit-ODP is 2.1–2.4× slower on FT/IS** (IS varies a lot: 0.93–3.71 s).
   - Its ODP-registered user buffers fault and are invalidated: 18 867 faults and 43 224 invalidations on FT.
   - Explicit-ODP was not given the `mpl`/`mma` variant in this job.
5. **Run-to-run spread** is small for the long runs (CG, LU: ±7 %) and large for the 1–2 s runs (EP, IS, MG).

## Classification update
- Fig. 12a (NPB part): **MM** in the paper configuration, explained; near **R** with the named variants (except Optimal on CG).
- Fig. 13: **R** for Pin-down vs implicit; **MM** for Explicit.
- Scale: 64 processes, not the paper's 128. A 128-process run needs all 8 nodes and approval.
