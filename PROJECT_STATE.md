# PROJECT STATE

_Last updated: 2026-12-10 (assistant) — **A2 resubmitted as job 35615 on the student's order (once, from `a6de6f9`); queued.** Before: **A2 job 35505 was deleted from the queue by `student3@master.local` (never ran); A4 prepared offline (scripts 36/37, `reports/A4_G500_SCALE26_PLAN.md`, D-051); nothing submitted; waiting for the student's decision on A2.** Before: **Final report second draft and provenance audit written (D-050): `reports/FINAL_TECHNICAL_REPORT.md`, `reports/PROVENANCE_AUDIT.md`, `reports/RESULTS_MANIFEST.sha256`; A2 (job 35505) still queued; A3/A4 pending.** Before: **A2 submitted as job 35505 (queued); A3 prepared, not submitted; A1-bibw and AWP closed as documentation (D-049).** Before: **A2 binding checks revised (D-048: inherited-env guard, physical-core binding/sharing checks, CPU-set facts); A2 still not submitted.** Before: **A2 prepared, not submitted** (`cluster_scripts/34_npb128_startup.pbs`, `reports/A2_NPB128_STARTUP_PLAN.md`, D-047); A1 docs corrected (bidirectional bandwidth open; Git 1.8 provenance explained). Before: **A1 done: job 35390** (final Fig. 11 paper-settings baseline, exit 0, 4/4 data checks PASS, 24/24 runs accepted; `reports/JOB_35390_FIG11_BASELINE.md`, D-046). Waiting for the student's next approval. Before: A1 prepared (`reports/A1_FIG11_BASELINE_PLAN.md`); Git cleanup plan (`reports/GIT_CLEANUP_PLAN.md`, not performed); E1 correctness notes (`reports/E1_CORRECTNESS_NOTES.md`); D-045. Before: completion audit and extension roadmap (D-044)._

## Reproduction objective
Reproduce and evaluate, as faithfully as our cluster allows, the HiPC 2017 paper
**"Designing Registration Caching Free High-Performance MPI Library with Implicit On-Demand Paging (ODP) of InfiniBand"** (M. Li, X. Lu, H. Subramoni, D. K. Panda — OSU, DOI 10.1109/HiPC.2017.00017).

**Scope (updated 2026-12-05):** verbs-level study, a two-process prototype (earlier), and — main path — **our patch of MVAPICH2 2.3.7** implementing the paper's four schemes (D-027), used for OSU micro-benchmarks and the paper's applications (NPB, Graph500, AWP-ODC-OS). Not the authors' (unreleased) MVAPICH2. Goal: maximum faithful reproduction; the paper design is always the baseline, our improvements are separate named variants (D-033).

## MPI-level implementation (D-027, since 2026-12-05) — CURRENT FOCUS
- **MVAPICH2 2.3.7 + our patch** (`mpi/patches/0001-odp-registration-modes.patch`, built by `mpi/build_mvapich2.sh` into `/home/student4/BT2024105/mpi_work/install`, hydra with PBS-TM launcher). **Final build** (2026-12-07 22:13): patch `3510b11`, `libmpi.so.12.1.1` md5 `576b17f3411046ad5968bd711d72b941`, used by jobs 35313 onward. Earlier jobs ran on earlier builds; each job's library state is in `reports/PROVENANCE_AUDIT.md` (fingerprinted from its own output, md5 not recorded before job 35390).
- Schemes (runtime settings): Pin-down (`MV2_ODP_MODE=pin`, RPUT), Explicit-ODP (`explicit`, RPUT), Implicit-ODP-Basic (`implicit`, R3), Implicit-ODP-Optimal (`implicit`, RPUT, `MV2_ODP_ZSR=1`). Common: `MV2_USE_RDMA_FAST_PATH=0 MV2_USE_SRQ=0 MV2_USE_ZCOPY_BCAST=0 MV2_USE_ZCOPY_REDUCE=0`, and since D-032 `MV2_IBA_EAGER_THRESHOLD=16384 MV2_VBUF_TOTAL_SIZE=16384` (paper's 16 KB protocol split).
- **Optimal completion (D-034):** default = paper Fig. 10b, no FIN message (receiver completes on its IB RECV completion, sender on its IB SEND completion); `MV2_ODP_ZSR_FIN=1` (variant `fin`) = our earlier FIN design. Jobs 35252/35253/35259 measured the FIN design.
- **Variants (D-033):** `pfN` prefetch policy (0 none, 1 paper, 2 sender at RTS, 3 async thread), `rnrN` RNR timer, `mpl` local mempolicy (NUMA balancing skips the process), `mma` malloc retention, `fin`.
- **Status:** all four schemes and all variants pass the MPI data check (1 B–4 MB) in every job; NPB class A 64 ranks all verification SUCCESSFUL (job 35255).
- **Key results so far** (details: `reports/JOB_35252_MPI_RESULTS.md`, PROGRESS_LOG): registration cache eliminated and pinned memory 0 for implicit schemes **reproduced**; ≤ 16 KB latency equal **reproduced**; large-message Optimal (paper design incl. blocking prefetch) 1.4–2.3× Pin-down (job 35259) — causes found: blocking `ibv_exp_prefetch_mr` (~14 µs/message), the extra FIN (fixed, D-034), RNR timer 0.64 ms after faults, NUMA-balancing and free()-driven invalidations; with our variants Optimal reaches 1.00–1.07× at 256 KB–4 MB.
- Hardware constraints (D-028): implicit key has no remote access (matches paper Table I); no ODP on SRQ receives; zero-copy collectives need RDMA.
- **Applications:** NPB 3.4.2 (D-030), Graph500 3.0.0 reference BFS, AWP-ODC-OS CPU (develop branch) built with our MVAPICH2; run through `cluster_scripts/lib_npb_run.sh` (KIND = npb / graph500 / awp).

## Chosen implementation strategy (D-005)
1. `src/verbs_pingpong.c` — verbs-level experiments (paper Figs. 4–6), registration cost, capability probe.
2. `src/proto_bench.c` — Pin-down, Explicit-ODP, Implicit-ODP-Basic, Implicit-ODP-Optimal as a 2-process messaging layer; OSU-style latency/bandwidth (Fig. 11); pinned-memory accounting (Fig. 13).
3. Address-space key for Basic/Optimal: implicit ODP registration when the driver accepts it (it does on our nodes, D-020), otherwise explicit-ODP "arena" (D-006). Output lines state `key=implicit|arena`.

## Existing code discovered (DECISIONS.md D-004)
| Source | Useful for | Implicit ODP? |
|---|---|---|
| Paper's own code | — | not public |
| MVAPICH2-X (`MV2_USE_ODP`) | binary-only | unknown |
| UCX 1.5/1.6 | exact MLNX_OFED exp-verbs ODP calls | refuses FW < 12.21 (our FW 10.10) |
| rdma-core `rc_pingpong.c` | ping-pong structure | upstream API |
| perftest | cross-check (`--odp` works on our cluster, job 33090) | explicit only |

## Cluster capabilities known
Legend: ✅ VERIFIED (raw output read by the assistant from the cluster) · 🟢 OBSERVED (relayed by student) · 🔵 ASSUMED · ❓ NOT TESTED

| Item | Value | Status |
|---|---|---|
| Login node | `master.local` (IP kept out of the repository; SSH alias `nhpc`); assistant access via SSH key `~/.ssh/nhpc_key`, user student4 | ✅ 2026-12-01 |
| Batch system | **PBS Professional 14.0.1** (not Torque); queue `workq` enabled/started | ✅ `qstat -Bf` |
| `qsub` used by student4 | **`/home/student4/bin/qsub` = a bash wrapper** (before `/opt/pbs/bin/qsub`) | ✅ read 2026-12-01 |
| Wrapper behaviour | copies the script to `~/.pbs_route/scripts/student4_<ts>.sh` with `#!/bin/sh`, drops `#PBS -o/-e/-N`, redirects job stdout/stderr to `~/.pbs_route/output/student4_<ts>.out/.err` (made world-readable), submits via `ssh student3@localhost qsub …`, logs to `~/.pbs_route/audit.log` | ✅ |
| Consequences | jobs run as **student3** (HOME `/home/student3`); `PBS_O_WORKDIR=/home/student4/.pbs_route/scripts`; job shell = `/bin/sh`; **only `qsub <script>` is accepted — `qsub -v` never worked** | ✅ |
| `~/.pbs_route/output` | `drwxrwxrwx`, owned by student4; job files appear there owned by student3, readable by student4 | ✅ |
| Repository writable by jobs | no (job 32984) | 🟢 |
| `/home/student3` readable by student4 | no — and must not be accessed (D-021) | 🟢 |
| Direct submission with `/opt/pbs/bin/qsub` as student4 | unknown (queue ACLs not visible to users) | ❓ needs a test job (approval) |
| OS / kernel / OFED | CentOS 7.4.1708 / 3.10.0-693.el7 / MLNX_OFED 4.3-1.0.1.0; libibverbs 41mlnx1-OFED.4.3.0.1.8 | ✅ `system_audit_output.txt` |
| CPU / RAM | 2 × Xeon E5-2630 v4 @ 2.20 GHz, 20 cores / 40 threads, 125 GB | ✅ |
| HCA | Connect-IB MT27600 `mlx5_0`, FW 10.10.5020, port active, 4X × 10 Gb/s per lane, MTU 4096; **measured verbs peak 3 966 MB/s** (job 34026; earlier "SDR ~1 GB/s" was wrong) | ✅ |
| Results area for jobs (D-022) | `/home/student4/.pbs_route/output/odp_results/` — created by job 34026 as student3, `drwxr-xr-x`, files `-rw-r--r--`, readable by student4 | ✅ |
| `/home` filesystem | 14 TB, **99 % full** (188 GB free on 2026-12-01) — our results are a few MB | ✅ |
| ODP caps | general `ODP_SUPPORT` only (**no IMPLICIT**); RC send/recv/write/read; UD send; **ODP MR max size 256 MB** | ✅ audit + job 33090 probe |
| Implicit ODP registration | accepted on compute00/01 (`PROBE_IMPLICIT_REG=OK`, errno 0) while `implicit_bit=0` | ✅ job 33090 |
| Locked memory | `ulimit -l` unlimited on both nodes | ✅ job 33090 |
| Remote launch | `pbsdsh -n 20 -s --` reached compute01 (nodes=2:ppn=20 → 20 lines per node) | ✅ job 33090 |
| git on cluster | 1.8.3.1 (no `remote get-url`, no `--no-optional-locks`) | ✅ |

## Current implementation status
| Component | File | Status |
|---|---|---|
| Common layer | `src/odp_common.[ch]` | builds + runs on cluster ✅ (job 33090) |
| Verbs experiments | `src/verbs_pingpong.c` | all job-02 steps completed and **analysed (job 34026)** ✅ |
| Four schemes | `src/proto_bench.c` | full runs done (job 34027): 13/13 validation PASS ✅; performance differs from the paper (see below) |
| Build | `build.sh` | works ✅ (flags: VERBS_EXP, EXP_QUERY, EXP_ATTR_RESERVED, EXP_ODP_IMPLICIT_BIT, EXP_ODP_MAX_SIZE, EXP_REG_MR, EXP_IMPLICIT_MR_SIZE, EXP_PREFETCH, IBV_ACCESS_ON_DEMAND) |
| Job 02 | `cluster_scripts/02_verbs_experiments.pbs` | completed twice: job 33090 (old result location) and **job 34026 (D-022 location, analysed)** ✅ |
| Job 03 | `cluster_scripts/03_mpi_level_experiments.pbs` | **completed once (job 34027)**, all 13 runs validated, analysed ✅ |
| Job 04 export | `cluster_scripts/04_export_results.pbs` | uncommitted; **no longer needed** (34026 replaces 33090's inaccessible data) |
| Job 05 diagnostics | `cluster_scripts/05_kernel_prefetch_diag.pbs` | completed once (job 34029) ✅ |
| Job 06 ablation | `cluster_scripts/06_prefetch_ablation.pbs` | completed once (job 34030), 9/9 validated ✅ |
| Follow-up plots | `analysis/plot_followup.py` | written, run on 34029/34030 ✅ (uncommitted) |
| Launcher | `cluster_scripts/lib_pair.sh` | works ✅; writes to the wrapper output area with umask 022 (D-022) |
| Analysis | `analysis/collect.py`, `plot.py`, `paper_values.csv` | **run on job 34026** ✅ (CSV in `analysis/csv/`, figures in `analysis/figures/`, local, uncommitted) |
| Results reports | `reports/JOB_34026_VERBS_RESULTS.md` (+ `reports/figures_34026/`), `reports/JOB_34027_PROTOCOL_RESULTS.md` (+ `reports/figures_34027/`) | written ✅ (local; commit awaiting the student's OK on the file list) |
| Sanitised audit | `evidence/system_audit_output.sanitized.txt` | committed (`686c9e3`) ✅ |

## Completed experiments
**Job 33090** — data visible in its PBS output file `~/.pbs_route/output/student4_20261128_071248_528175897.out` (13 310 bytes; `.err` empty):
- Registration cost (node A, 5 reps, µs, avg reg / avg dereg): see PROGRESS_LOG 2026-12-01 table. Summary: pinned registration grows with size (16 µs at 16 KB → 6 654 µs at 256 MB); explicit-ODP registration has a ~475–530 µs floor up to 4 MB and grows slowly (1 342 µs at 256 MB); cross-over between 4 MB and 16 MB. One implicit registration: 8.94 µs (single sample).
- Smoke tests (quick mode, sizes ≤ 1 MB, both directions validated): **PASS ×4, 0 errors in 6 291 453 checked bytes per side**. Pinned memory: pin 14.66 MB (accounting) / VmPin 16 636 kB; xodp 10.53 MB pinned + 4.13 MB ODP / VmPin 12 604 kB; basic and optimal (key=implicit) 0 registrations, 0 pinned by our accounting, VmPin 2 324 / 2 460 kB.
- Verbs latency, bandwidth, separate-buffer, RNR sweep, perftest: all runs reported `ok`, **numbers are only in the per-run files** under `/home/student3/odp_results/verbs_33090` (92 files) → not accessible.

**Job 34026** (2026-12-01, commit `686c9e3`, compute00 + compute01, ~2.5 min; full report `reports/JOB_34026_VERBS_RESULTS.md`):
- Probe identical to 33090 (implicit bit 0, implicit registration accepted). Registration cost repeated 33090's shape (256 MB: pinned 6 672 µs, explicit ODP 1 587 µs; implicit 5.9 µs once).
- **Fig. 5 reproduced:** 1 page-fault event per side per size, `size/4 KB` pages (1 → 256 per side; 2 → 512 total) for explicit and implicit; 0 for pinned.
- **Fig. 4a/6 mechanism reproduced:** ODP first-iteration cost 1.4–2.6 ms at the first size and at ≥ 8 KB; at 1 MB it.1 = 1.1–5.8 ms growing with the RNR timer code (1→17), it.2+ = 270.5 µs for all modes. Medians identical across modes.
- **Fig. 4b dip reproduced:** ODP bandwidth 2 714 vs 3 658 MB/s pinned at 8 KB, recovering to −0.7 % at 1 MB; peak 3 966 MB/s.
- Smoke tests PASS ×4 again; Basic/Optimal: 0 registrations, 0 pinned; Basic copies ~20× more.
- perftest cross-check: pinned = `--odp` latency (warm-up hides faults); our harness ~1.2–3 µs slower in absolute terms (D-024).

**Job 34027** (2026-12-01, commit `eb799bf`, ~3.5 min; report `reports/JOB_34027_PROTOCOL_RESULTS.md`):
- 4 schemes × 3 reps + 1 ablation; **13/13 VALIDATION PASS** (25.2 MB checked per side).
- ≤ 16 KB: all four schemes equal (**agrees with the paper**).
- Basic/Optimal: 0 registrations, no cache, 0 B pinned (VmPin baseline ~2.4 MB) vs Pin-down 27.2 MB pinned, Explicit-ODP 10.5 MB pinned (**Fig. 13 idea agrees**); Basic copies ~58× more bytes.
- Rendezvous range: **paper's Fig. 11 result NOT reproduced** — 256 KB latency relative to Pin-down: Explicit-ODP 1.31 (paper 1.00), Basic 1.02 (paper 1.27), Optimal 1.38 (paper 0.99); bandwidth: 0.86 / 1.00 / 0.85 (paper 1.00 / 0.66 / 1.00). Basic latency ×9.4 at 2 MB and ×3.0 at 4 MB.
- Evidence: ~+14 µs per rendezvous message for both prefetching schemes where no faults occur (2 prefetch calls/message → ≈ 7 µs per call, inferred); ~2 000–3 300 invalidated pages and repeated faults per run at ≥ 1 MB for ODP schemes only (cause unverified; hypothesis: kernel page migration such as NUMA balancing).
- Ablation (Optimal without prefetch, 1 run) is confounded: it also disables the start-up prefetch of eager buffers (D-025).

**Follow-ups 34029 (a) + 34030 (b)** (commit `cdfe74f`; report `reports/FOLLOWUP_34029_34030_RESULTS.md`):
- compute00 kernel: NUMA balancing **on**, THP **always**; NUMA scanning active during every run (≈ 11–13 k PTE updates/run/node), no page migrations.
- one prefetch call costs 0.6–160 µs on already-mapped pages (erratic), 5–198 µs on fresh pages (grows with size).
- **Corrected ablation (3 reps, 9/9 validated):** Optimal *without* per-message prefetch ≈ Pin-down from 32 KB to 1 MB (bandwidth 0.999–1.000×, latency 1.01–1.19×); *with* prefetch (paper design) 1.3–2.7× latency. ≥ 2 MB: both variants slower than Pin-down, ~3 000 invalidated pages even without prefetch.
- Verdicts (D-026): prefetch cost = main cause in 32 KB–1 MB **supported**; NUMA-balancing invalidations at ≥ 2 MB **plausible, unproven**; Basic copy-hiding and RNR explanations **untested**.

## Pending work (essential path to the frozen baseline, D-049/D-050)
1. **A2** — job 35505 was submitted once and **deleted from the queue on 2026-12-10 02:20:51 by `student3@master.local`** (PBS trace; never started, no results, not by us; the other project and administrators use the same wrapper account). **Resubmitted by the student's decision as job `35615.master.local` (2026-12-10 02:32, log `student4_20261210_023231_079751963.out`), once, from `a6de6f9`; no retry if it fails.**
2. **A3** — NPB class B, 128 ranks, four paper schemes, 72 runs: `cluster_scripts/35_npb128_classB.pbs`, plan `reports/A3_NPB128_CLASSB_PLAN.md`. **Prepared, not submitted**; separate approval, only after A2 passes.
3. **A4** — prepared, not submitted: `cluster_scripts/36_g500_s26_calib.pbs` (one Pin-down SCALE 26 run, memory and time, verdict GO/NO_GO) then `37_g500_s26_measure.pbs` (four paper schemes, 1 repetition default; refuses to start without a GO calibration); plan `reports/A4_G500_SCALE26_PLAN.md`. Each needs separate approval.
4. **Final report** — `reports/FINAL_TECHNICAL_REPORT.md` second draft written; Sec. 1b, 7, 8, 10 get the A2–A4 numbers when they exist.
5. **Freeze** (after A2–A4): provenance audit refresh, regenerate `reports/RESULTS_MANIFEST.sha256`, remove the pf4/job-32 files by a normal commit (safety tag first, `reports/GIT_CLEANUP_PLAN.md`), tag `reproduction-baseline-v1`. No history rewrite.
6. **Then extensions** (designs ready for approval: `reports/ext_design/`, D-053; not implemented) (branch `extension/performance-improvements` from the tag): check that all extensions off reproduce A1, then E1, then E2.
- **Closed:** A1 (job 35390); A1-bibw (not in the paper); AWP-ODC (blocked, D-049); job 32/pf4 optional and not on the path.

## Documentation status (2026-12-10)
`README.md` added; `reports/FINAL_TECHNICAL_REPORT.md` is the third draft (results unchanged, A2–A4 still PENDING); `reports/SUBMISSION_AUDIT.md` lists findings and the final checklist (D-060).

## Current blockers
- **7-node queue wait** for A2/A3/A4 (other users' jobs).
- **compute07: PBS task spawn fails (error 15010, job 35313)**: excluded from our jobs (D-038); 7 usable nodes, hence 18–19 ranks per node at 128 ranks (D-040).
- PBS: only compute00/05/07 report 40 CPUs, so jobs use `select=N:ncpus=20 + place=scatter:excl` (D-034).
- Fig. 12b (256 processes): blocked, cluster has 160 cores.
- AWP-ODC (Fig. 12): blocked, original version/source unavailable.

## Extension status (branch `extension/performance-improvements`, D-055–D-059)
- **Frozen:** tag `reproduction-baseline-v1` = `43fb29b`; safety tag `pf4-snapshot-2026-12-08` = `08fafad`. Master clone, A2 job 35615 (queued) and `mpi_work/install` (libmpi md5 `576b17f3…`) untouched.
- **E2 L1 (startup calibration)** implemented in `mpi/patches_ext/0011-ext-e2-startup-calibration.patch` (md5 `4febc0e0…`, commit `edd28fc`); unit test 4135 checks pass on the cluster. **B0** (patch 0001 only) and **B1** (+0011) built on the cluster in `mpi_work_ext/`; B0 matches the frozen sources/symbols, B1 adds exactly two exported symbols and changes 8 existing functions (2 init hooks, 6 `__LINE__` immediates). Details: `reports/ext_design/E2_L1_BUILD_VERIFICATION.md`.
- **J1 done** as J1b, job 35911 (compute01+03): 13/13 runs pass; chosen threshold 1 MB = top of the probe range (`reports/ext_design/E2_J1B_RESULTS.md`). **Not yet done:** J2 (E2-off regression vs A1 + threshold sweep), J3 (apps, 32 ranks; needs `L0_BEST`) are prepared and NOT submitted (J2: selectable node pair, `reports/ext_design/E2_J2_PLAN.md`, D-063; J3: pinned to compute00+01); each needs approval. No performance claim exists. J1 35665 remains queued.
- **Residual risks (documented):** hang inside a measurement block; fatal MPI errors; inconsistent environment across ranks. Truncated-receive behaviour untested.
- **Rule:** all project code executes on the cluster only.
- **Time ledger:** about 6 h of the 12-14 h budget used (estimate; queue waiting counted only when worked).

## Exact next action
Student reviews the J1b result, decides on 35665 and whether to approve J2 submission. Workstream A: job 35615 (A2) still queued; A3/A4 only after A2 passes and with separate approvals.

## Where results are
- **Job 34026:** cluster `/home/student4/.pbs_route/output/odp_results/verbs_34026/` (95 files); laptop copy `results/verbs_34026/` (92 entries, executables excluded; uncommitted); job log `/home/student4/.pbs_route/output/student4_20261201_212155_807324595.out/.err`.
- Job 33090: log `/home/student4/.pbs_route/output/student4_20261128_071248_528175897.out`; per-run files in `/home/student3/odp_results/verbs_33090/` (not accessed, superseded by 34026).
- **Job 34027:** cluster `/home/student4/.pbs_route/output/odp_results/mpi_34027/` (34 files); laptop copy `results/mpi_34027/` (uncommitted); job log `/home/student4/.pbs_route/output/student4_20261201_213334_629711408.out/.err`.
- **Job 34029 (a):** `/home/student4/.pbs_route/output/odp_results/diag_34029/`; local `results/diag_34029/`; log `…/output/student4_20261201_221154_529585924.out`.
- **Job 34030 (b):** `/home/student4/.pbs_route/output/odp_results/ablation_34030/`; local `results/ablation_34030/`; log `…/output/student4_20261201_221154_834082890.out`.
- **Job 35251 (MPI smoke, 4 schemes):** `/home/student4/.pbs_route/output/odp_results/mpismoke_35251/`; log `…/output/student4_20261205_045812_081127018.out`.
- **Job 35252 (MPI experiments):** `/home/student4/.pbs_route/output/odp_results/mpiexp_35252/` (51 files); laptop copy `results/mpiexp_35252/` (uncommitted); log `…/output/student4_20261205_050327_077808158.out`.
- Jobs 35253 (`mpirnr_`), 35255 (`npbsmoke_`), 35258 (`zsrdiag_`), 35259 (`mpivar_`): `/home/student4/.pbs_route/output/odp_results/<name>_<JOBID>/`; local copies of the micro jobs in `results/`.
- Jobs 35262 `zsrfin_`, 35263 `npbvarA_`, 35264 `g500smoke_`, 35265 `awpsmoke_` (running/queued 2026-12-05).
- Future jobs: `/home/student4/.pbs_route/output/odp_results/<name>_<JOBID>/`.
- **Jobs 35262–35302 (MPI variants, NPB, Graph500, AWP):** cluster `/home/student4/.pbs_route/output/odp_results/<name>_<JOBID>/` with names `zsrfin_35262`, `npbvarA_35263`, `g500smoke_35269`, `npbvbufA_35271`, `awpsmoke_35274`, `npbB_35302`, `g500_35303`; local copies under `results/` (uncommitted); reports `reports/JOB_35262_ZSR_COMPLETION.md`, `reports/JOB_35302_NPB_CLASS_B.md`, `reports/JOB_35303_GRAPH500.md`; figures `reports/figures_app/`.

**2026-12-10 15:20:** 4 h remaining. Ready, not submitted: J2 (script 41), small J3 (script 44). A2 35615 and J1 35665 queued; A3/A4 left out.

**2026-12-10 15:50 (D-065):** 4-node limit. 35665 and 35615 cancelled. J2/J3 approved, waiting for compute01+03 and compute02+04.

**15:51 (D-066):** J2 35935 and J3 35936 queued. Do not resubmit; do not pull `ext_clone` until both finish.

**17:45 (D-067):** all planned experiments done. Remaining: the student records the video and submits.
