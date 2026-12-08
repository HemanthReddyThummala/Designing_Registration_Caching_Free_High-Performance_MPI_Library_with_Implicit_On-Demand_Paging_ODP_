# A1: final Fig. 11 baseline (plan; not submitted)

_Prepared 2026-12-09 at the student's request (D-045). **Not submitted.** It needs the student's explicit approval. Job script: `cluster_scripts/33_fig11_baseline.pbs`. Analysis: `analysis/fig11_baseline_stats.py`._

## 1. Provenance of the validated MPI install (verified 2026-12-09, read-only on the login node)
| Item | Value | How it was verified |
|---|---|---|
| Install | `/home/student4/BT2024105/mpi_work/install` (not `mpi_work_pf4`) | path in the job script, which is checked again at run time |
| MVAPICH2 | 2.3.7, `ch3:mrail`, gen2, hydra with PBS; configure line in `mpi_work/build_last.log` | `build_last.log` |
| Patches | **only `0001-odp-registration-modes.patch`** ("patches applied: 1", 10 files changed) | `build_last.log` |
| Patch 0001 state | last changed by commit **`3510b11`** (2026-12-07 22:11:40 +0530). Unchanged from then to `HEAD` (`git log`) | `git log -- mpi/patches/0001-…` |
| Source = patch | all **10 patched source files** in `mpi_work/src/mvapich2-2.3.7-1` are byte-identical (md5) to pristine MVAPICH2 2.3.7 + 0001 at `3510b11` | md5 comparison with the local reconstruction |
| Build time | `ibv_priv.c` edited 22:11:49, `make.log` 22:12:44, `libmpi.so.12.1.1` 22:13:19 (2026-12-07) | file times |
| Library | `libmpi.so.12.1.1`, md5 **`576b17f3411046ad5968bd711d72b941`**; contains the `MV2_ODP_ZSR_LEAN` / `TIMING` strings (2 hits) and **no** `pf4` strings (0 hits) | `md5sum`, `strings` |
| Build log | 6 compiler warnings in `make.log`, no errors | `grep` |
| Used since | jobs 35324 (lean/overhead) and 35357 (Graph500 confirmation) | job logs |

The job refuses to run unless libmpi's md5 equals the value above.

## 2. Experiment
- **Schemes: paper settings of all four schemes and nothing else.** No named variants, no extensions.

| Scheme | Settings |
|---|---|
| Pin-down | `MV2_ODP_MODE=pin`, `MV2_RNDV_PROTOCOL=RPUT` |
| Explicit-ODP | `MV2_ODP_MODE=explicit`, `RPUT` |
| Implicit-ODP-Basic | `MV2_ODP_MODE=implicit`, `R3` |
| Implicit-ODP-Optimal | `MV2_ODP_MODE=implicit`, `RPUT`, `MV2_ODP_ZSR=1`. Library defaults are the paper design: prefetch at the paper's two points (mode 1), completion without FIN (D-034), lean and timing off |

- **Common settings:** identical to jobs 35259/35262/35324:
  - 16 KB eager/rendezvous split (D-032): `MV2_IBA_EAGER_THRESHOLD=16384`, `MV2_VBUF_TOTAL_SIZE=16384`;
  - `MV2_USE_RDMA_FAST_PATH=0`, `MV2_USE_SRQ=0`, no zero-copy collectives;
  - binding off (`MV2_ENABLE_AFFINITY=0`), as in every earlier Fig. 11 job;
  - `MV2_ODP_STATS=1`.
- **Benchmarks:** OSU 5.9 from the same install.

  | Program | Sizes | Iterations | Warm-up |
  |---|---|---|---|
  | `osu_latency` | 1 B – 4 MB | 1000 | 200 |
  | `osu_bw` | 1 B – 4 MB | 100 | 10 |

  These are the options of jobs 35259/35262. `-i` applies to large messages too (checked in `osu_util.c`).
- **Nodes:**
  - compute00 + compute01, whole nodes, exclusive, 1 rank per node. This is the pair used in jobs 35252/35262/35324;
  - the job stops unless the node list is exactly these two;
  - `node_sharing_check` records that nothing else runs on them.
- **Repetitions:** 3.
  - All 4 schemes run in every repetition, in the same job, on the same nodes, with the same settings.
  - The order is rotated per repetition (`pin explicit basic optimal`, `explicit basic optimal pin`, `basic optimal pin explicit`), so no scheme always runs first or last.
- **Order of work:**
  1. node, provenance and launcher checks;
  2. compile `mpi_odp_check`;
  3. one data check per scheme;
  4. 3 × 4 × (latency, bandwidth) = 24 measurement runs.

## 3. Correctness and validation
**In the job (stops at the first failure; nothing is retried):**
- wrong nodes;
- wrong libmpi md5;
- no PBS launcher;
- compile failure;
- a data check without the line `MPI_ODP_CHECK errors=0 PASS`. This is the program's actual format; job 35379 used a wrong pattern;
- any non-zero exit;
- any run longer than 300 s.

**In the analysis (`analysis/fig11_baseline_stats.py`), a run is accepted only if:**
1. all 23 sizes from 1 B to 4 MB are present, each once;
2. there are exactly 2 `MV2_ODP_STATS` lines, on compute00 and compute01;
3. the mode matches the scheme:
   - Pin-down `mode=pin`, Explicit `mode=explicit`;
   - Basic `mode=implicit` and `zsr=0`;
   - Optimal `mode=implicit`, `zsr=1`, `zsr_pf_mode=1`, and the start-up line must read "prefetch 1 … no FIN (paper), lean 0, timing 0";
4. `prefetch_failures=0` on both ranks;
5. the scheme's data check passed.

**Reporting rule:** a scheme and size is reported only if all 3 repetitions are accepted; otherwise it is n/a and the rejected runs are listed.

**Reported values:**
- mean, min–max and standard deviation;
- the mean of the 3 paired ratios to Pin-down of the same repetition (bandwidth inverted);
- the paper's 256 KB values (Sec. V-B) as ratios.

**Analysis tested** on copies of job 35259's files in a local scratch folder (not committed):
- with the hosts and start-up line edited to the expected form, 24/24 accepted;
- injected faults: a missing size, `zsr_pf_mode=0`, a timing-on start-up line, wrong mode. Each was rejected, and the affected cells became n/a;
- the paper-ratio table gives Basic 1.27× latency and 1.52× bandwidth, Optimal 0.99× / 1.00× at 256 KB, matching the paper's text.

## 4. Runtime, resources, output
- **Estimate:** ≈ 8–12 min, based on job 35259: ≈ 6 s per latency run and ≈ 15 s per bandwidth run at Pin-down speed, slower for Optimal.
  - 24 runs plus 4 checks plus start-up.
  - Walltime 30 min. Two nodes, exclusive.
- **Output:** `/home/student4/.pbs_route/output/odp_results/fig11base_<JOBID>/`:
  - `provenance.txt` (libmpi md5 and time, repository commit, patch md5);
  - `hydra_info.txt`, `variants.txt`, `job_log.txt`;
  - `check_<scheme>.txt`;
  - `latency_<scheme>_r<k>.txt`, `bw_<scheme>_r<k>.txt`;
  - `bin/`;
  - PBS log `student4_<ts>.out/.err`.
- **Afterwards:** copied to `results/fig11base_<JOBID>/` (not committed).

## 5. How A1 becomes the frozen Fig. 11 baseline
1. **Report:** `reports/JOB_<ID>_FIG11_BASELINE.md`, with the analysis output, every rejected run, and the paper comparison.
2. **Final report and checklist:**
   - Fig. 11a/b paper-settings rows cite **A1 as the primary numbers**. They are produced by the build that will be tagged.
   - Earlier jobs (35252, 35259, 35262) **stay as they are**. They are the history and the diagnosis: the FIN design, variants, and the explanation of the gap. They are not overwritten or re-labelled.
   - Named-variant rows keep citing 35262, with their build state stated.
3. **Freeze (Phase B):** the tag `reproduction-baseline-v1` message records:
   - the A1 job id;
   - libmpi md5 `576b17f3…`;
   - patch 0001 at `3510b11`;
   - the repository commit.
4. **Phase C regression gate:**
   - The extension build, with every extension off, runs the same script on the same nodes.
   - It passes only if every size's mean lies within the A1 min–max range widened by 3 %, and all data checks pass.
   - Only then can extension numbers be compared with A1.
