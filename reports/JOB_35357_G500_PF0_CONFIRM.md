# Job 35357 (job 30): same-day Graph500 confirmation of Optimal without prefetch

_Approved by the student on 2026-12-08 ("Job 30 only"), submitted once through the approved wrapper and run as documented in `reports/EXECUTION_PLAN_2026-12-08.md` Sec. 1. No other job was submitted. Raw files: cluster `/home/student4/.pbs_route/output/odp_results/g500conf_35357/` (24 files); local copy `results/g500conf_35357/` (same 24 files, md5 checksums identical, plus `pbs_job_output.txt` = the wrapper's job log `student4_20261208_151727_255388185.out`, `.err` empty). Statistics: `analysis/g500_confirm_stats.py results/g500conf_35357 --expect-gate`._

**How the variants are labelled:**
- `pin`: Pin-down, paper settings (reference).
- `pin_rnr1_mpl_mma`: Pin-down with the same 1 ms RNR timer, `MPOL_PREFERRED` and `mallopt` settings as the variant (like-for-like reference).
- `optimal_pf0_rnr1_mpl_mma`: our **named variant** of Implicit-ODP-Optimal **without** the paper's per-message prefetch. It is a deviation from the paper and is never reported as the paper's Optimal. The paper-settings Optimal (1.51× / 1.40× Pin-down, job 35303) remains the reproduction result.

## 1. Execution
- **Queue:** submitted 15:17 (login-node clock). The job waited behind another job on the account that was using compute01–06, and started at 15:40. It finished in ≈ 60 min (18 runs; the node log shows 15:02:18–16:02:36 on compute00's clock).
  - compute00's clock is ≈ 38 min behind the login node. All timings are measured on the compute nodes, so this does not affect any result; it is only noted.
- **Nodes:** PBS gave the job exactly compute00, compute01, compute02 and compute03, each exclusively (`exec_host = compute00/0*20+compute01/0*20+compute02/0*20+compute03/0*20`; job log: "exclusive (jobs: 35357)" for all four). compute04–07 were not used.
- **Settings as documented:** Graph500 3.0.0 reference BFS, SCALE 22 and 24, edge factor 16, 64 ranks (16 per node), `MV2_USE_SHMEM_COLL=0`, 16 KB eager limit. Three repetitions; in each, `pin` → `pin_rnr1_mpl_mma` → `optimal_pf0_rnr1_mpl_mma`, SCALE 22 then 24.

## 2. Checks (all passed)
| check | result |
|---|---|
| placement gate (64 × `hostname`) | **PASS**: `got=[compute00:16 compute01:16 compute02:16 compute03:16]` = expected |
| MPI start-up gate (64 × `osu_init`, Pin-down) | **PASS**: rc 0, start-up 2.45–2.50 s |
| exit status | 18/18 runs exit 0 |
| Graph500 validation (every BFS tree, `SKIP_VALIDATION` not set) | **18/18 `verification=SUCCESSFUL`** |
| ranks per run | 18/18 runs: 64 statistics lines, 16 on each of compute00–03, none elsewhere |
| mode | 12/12 `pin*` runs `mode=pin` on all 64 ranks; 6/6 variant runs `zsr=1`, `zsr_pf_mode=0` on all 64 ranks |
| `.err` file | empty |

No run was rejected, re-run or left out.

## 3. Results: BFS mean time (s)
### SCALE 22
| variant | r1 | r2 | r3 | mean | SD (n−1) | min–max |
|---|---|---|---|---|---|---|
| `pin` (paper settings) | 0.522 | 0.506 | 0.505 | **0.511** | 0.009 | 0.505–0.522 |
| `pin_rnr1_mpl_mma` | 0.510 | 0.505 | 0.466 | **0.494** | 0.024 | 0.466–0.510 |
| `optimal_pf0_rnr1_mpl_mma` (variant) | 0.489 | 0.477 | 0.538 | **0.501** | 0.032 | 0.477–0.538 |

| paired ratio (same repetition) | r1 | r2 | r3 | mean of paired | ratio of means |
|---|---|---|---|---|---|
| variant / `pin` | 0.937 | 0.944 | 1.064 | 0.982 | 0.981 |
| variant / `pin_rnr1_mpl_mma` | 0.959 | 0.946 | 1.154 | 1.019 | 1.016 |
| `pin_rnr1_mpl_mma` / `pin` | 0.977 | 0.999 | 0.922 | 0.966 | 0.966 |

### SCALE 24
| variant | r1 | r2 | r3 | mean | SD (n−1) | min–max |
|---|---|---|---|---|---|---|
| `pin` (paper settings) | 1.208 | 1.186 | 1.137 | **1.177** | 0.036 | 1.137–1.208 |
| `pin_rnr1_mpl_mma` | 1.158 | 1.141 | 1.154 | **1.151** | 0.009 | 1.141–1.158 |
| `optimal_pf0_rnr1_mpl_mma` (variant) | 1.121 | 1.174 | 1.145 | **1.147** | 0.026 | 1.121–1.174 |

| paired ratio (same repetition) | r1 | r2 | r3 | mean of paired | ratio of means |
|---|---|---|---|---|---|
| variant / `pin` | 0.928 | 0.990 | 1.007 | 0.975 | 0.974 |
| variant / `pin_rnr1_mpl_mma` | 0.968 | 1.028 | 0.992 | 0.996 | 0.996 |
| `pin_rnr1_mpl_mma` / `pin` | 0.959 | 0.962 | 1.015 | 0.979 | 0.978 |

With n = 3 the SD is only a rough indicator of spread.

**Other counters:**
- Variant runs: HCA page faults 2 111–3 162 and invalidations 86–162 per run (summed over the 4 nodes); 10.46 M (SCALE 22) and 41.84 M (SCALE 24) zero-copy sends; 0 MB pinned.
- Pin-down runs: 803 MB pinned in total (64 ranks), 0 faults.

## 4. Decision rule (unchanged) and conclusions
**Rule:** the variant is "at Pin-down level" against a reference only if its mean lies inside that reference's min–max range at both SCALEs, with all 3 repetitions accepted (they were).

| reference | SCALE 22 | SCALE 24 | verdict by the rule |
|---|---|---|---|
| `pin_rnr1_mpl_mma` (like-for-like) | 0.501 inside 0.466–0.510 | 1.147 inside 1.141–1.158 | **at Pin-down level** |
| `pin` (paper settings) | 0.501 **below** 0.505–0.522 (faster than every Pin-down run) | 1.147 inside 1.137–1.208 | **not "at Pin-down level" by the rule**, because at SCALE 22 the variant's mean is faster than all three Pin-down runs |

**Conclusions:**
1. **Confirmed:** without the per-message prefetch, Optimal runs Graph500 at Pin-down speed on our platform.
   - Against Pin-down with the same OS/RNR settings it meets the rule at both SCALEs. The mean paired ratios are 1.02 and 1.00.
   - Against paper-settings Pin-down the mean paired ratios are 0.98 and 0.975. The rule is formally not met only because at SCALE 22 the variant is *faster* than every Pin-down run. That is not evidence of a slowdown.
2. **The earlier "0.94–0.97×" from job 35323 is not confirmed as an advantage.** Today the paired ratios against paper-settings Pin-down range from 0.93 to 1.06, and against the like-for-like reference from 0.95 to 1.15 (repetition 3 at SCALE 22 was the slowest variant run and the fastest tuned Pin-down run). With three repetitions, differences of a few per cent cannot be resolved. The supported statement is **parity with Pin-down, within the run-to-run variation**, not "faster than Pin-down".
3. **The tuning itself helps Pin-down a little:** `pin_rnr1_mpl_mma / pin` is 0.966 (SCALE 22) and 0.979 (SCALE 24) on average, with one repetition above 1 at SCALE 24.
4. **Consistent with the previous days:**
   - Today's variant means (0.501 / 1.147 s) agree with job 35323 (0.505 / 1.134 s).
   - Today's paper-settings Pin-down means (0.511 / 1.177 s) are slightly lower than in job 35303 (0.523 / 1.202 s).
5. **Unchanged:** the paper-settings Optimal (with the paper's per-message prefetch) stays the reproduction result: 1.51× / 1.40× Pin-down (job 35303). Almost all of that gap comes from the per-message prefetch, which on our compute nodes returns only after the mapping work (D-039).

## 5. Side observations (no effect on the results)
- **Core binding map, from the start-up check** (`gate_osu_init.txt`, printed for the first node, compute00):
  - MVAPICH2 binding policy "Hybrid / Linear"; ranks 0–15 are bound to CPUs 0–15.
  - So 10 ranks are on socket 0 (CPUs 0–9) and 6 on socket 1 (CPUs 10–15). The unused physical cores 16–19 are **all on socket 1**.
  - Consequence for the `pf4` design (`ASYNC_PREFETCH_INVESTIGATION.md` Sec. 8): at 16 ranks per node, `spare` mode has no unused core on socket 0. Its fail-closed rule would stop those ranks. This adds to the earlier reason not to propose `spare` mode for applications.
  - Only compute00's map is printed. The other nodes are expected to match, but this was not verified.
- **`OMP_NUM_THREADS=20`** is set in the job environment (MVAPICH2 warns about it at start-up). Graph500's reference BFS does not use OpenMP: the binary has no OpenMP symbols and does not link `libgomp` (checked on the login node, read-only), and all variants ran with the same environment, so it has no effect on the comparison.
- **PBS log:** the wrapper's job log could not be added inside the cluster results folder, because that folder is owned by the job account. Nothing was changed there; the log was copied to the laptop only.
