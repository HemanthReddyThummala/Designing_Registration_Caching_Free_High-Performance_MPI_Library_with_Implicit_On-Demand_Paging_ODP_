# A3 plan — NPB class B at 128 ranks (prepared, NOT submitted)

_2026-12-09, D-049. Script `cluster_scripts/35_npb128_classB.pbs`. Submit only after A2 (job 35505, deleted from the queue unrun on 2026-12-10; resubmission or waiver is the student's decision) has passed and after the student's separate approval. Supersedes the draft `25b_npb128_n7_classB.pbs` (8 variants, 144 runs, diagnostic variants), which must not be submitted._

## Scope (reduced to the essential)
- **Paper:** Fig. 12a, NPB class B at 128 processes: CG, EP, FT, IS, MG, LU (SP is missing in the paper too, since 128 is not a square). Paper text gives exact values only for LU: Pin-down 12.59 s, Explicit 12.6 s, Basic 87.79 s, Optimal 12.59 s.
- **Schemes:** the four paper schemes, paper settings only. No diagnostic variants: they are already measured at 64 ranks (job 35302) and are not needed to reproduce the figure.
- **Runs:** 6 benchmarks × 4 schemes × 3 repetitions = **72**, scheme order rotated per repetition.
- **Gates:** identical to A2 (commit `a6de6f9`): allocation, libmpi md5, inherited-environment guard, node facts, 128 × hostname, 128 × osu_init, `mpi_rank_map` per scheme (binding, physical-core sharing, library, data). Same environment in every step; default MVAPICH2 binding.
- **Per-run acceptance:** exit 0 within 900 s; `Verification = SUCCESSFUL`; `Total processes = 128`; 128 `MV2_ODP_STATS` lines with the scheme's mode on the expected hosts; no prefetch failures. The first failure stops the job; no retries.

## Resources
```
#PBS -l select=1:ncpus=20:mpiprocs=19:host=compute00+1:ncpus=20:mpiprocs=19:host=compute01+1:ncpus=20:mpiprocs=18:host=compute02+1:ncpus=20:mpiprocs=18:host=compute03+1:ncpus=20:mpiprocs=18:host=compute04+1:ncpus=20:mpiprocs=18:host=compute05+1:ncpus=20:mpiprocs=18:host=compute06
#PBS -l place=scatter:excl
#PBS -l walltime=02:00:00
```
128 ranks = 19+19+18×5; compute07 never.

## Runtime estimate (from job 35302, 64 ranks, class B, same schemes)
- Run time of one repetition: Pin-down 54 s, Explicit 60 s, Basic 262 s (FT alone 166 s), Optimal 127 s → ≈ 503 s; × 3 ≈ 25 min.
- Plus 72 launches at ≈ 8 s ≈ 10 min, plus the gate ≈ 3 min: **≈ 35–45 min**. At 128 ranks CG and LU may be faster, and FT and Basic slower; the 2 h walltime and the 900 s per-run timeout leave a wide margin.
- Queue wait is the real uncertainty: all 7 nodes must be free at once (other users hold nodes; A2 itself is still queued).

## How the results are used
- `analysis/app_analyze.py results/npb128B_<JOBID>` gives mean, min–max and ratio to Pin-down per benchmark and scheme, and summed pinned memory (Fig. 13a). **All three repetitions are shown, not only the mean.**
- Comparison with the paper: LU ratios (Basic 87.79/12.59 = 6.97×, Optimal 1.00×), and the qualitative ordering Optimal < Basic for every benchmark.
- Expected from job 35302 (64 ranks): paper-settings Basic and Optimal are slower than Pin-down for several benchmarks (FT 5×–33×), explained by HCA faults after invalidations; this is reported as measured, not tuned.

## Risks
1. 7-node queue wait (hours are possible).
2. FT under Basic can take minutes per run (166 s at 64 ranks); timeout 900 s.
3. A2 must pass first; if A2 shows core sharing or a foreign library, A3 changes or waits.
