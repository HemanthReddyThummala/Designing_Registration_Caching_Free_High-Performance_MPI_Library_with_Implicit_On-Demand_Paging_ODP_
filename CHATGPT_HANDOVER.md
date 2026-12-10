# CHATGPT / ASSISTANT HANDOVER — NHPC Implicit-ODP project

_Last updated: 2026-12-10 — **A2 resubmitted as job 35615 (once, `a6de6f9`), queued.** Before:  **A2 job 35505 deleted from the queue by `student3@master.local` (never ran); A4 prepared offline (D-051); awaiting the student's decision.** Before:  **final report second draft, provenance audit (`reports/PROVENANCE_AUDIT.md`) and raw-file manifest done (D-050); A2 job 35505 queued.** Earlier:  **A2 submitted (job 35505, queued); A3 prepared; A1-bibw/AWP closed (D-049).** Before: **A2 (128-rank start-up/correctness smoke) prepared and binding checks revised (D-047, D-048), not submitted**; bidirectional bandwidth not measured (open). **A1 final Fig. 11 baseline done (job 35390, `reports/JOB_35390_FIG11_BASELINE.md`, D-046)**; Git cleanup planned not performed; extensions not started. Earlier header: 2026-12-06 (MPI improvements D-034/D-035, application runs NPB/Graph500/AWP-ODC-OS, NPB class-B job 35302 running). Consolidated context. Main status record: PROJECT_STATE.md; history: PROGRESS_LOG.md; rationale: DECISIONS.md (D-001 … D-050); per-item audit: `reports/PAPER_AUDIT_CHECKLIST.md`. If this file and PROJECT_STATE.md disagree, PROJECT_STATE.md wins._

## 1. Objective and paper
- Paper: M. Li, X. Lu, H. Subramoni, D. K. Panda, **"Designing Registration Caching Free High-Performance MPI Library with Implicit On-Demand Paging (ODP) of InfiniBand"**, HiPC 2017, pp. 62–71, DOI 10.1109/HiPC.2017.00017. PDF in repo root.
- Idea: register the whole address space once with **implicit ODP** at MPI_Init → no registration cache, nothing pinned. Designs: eager via pre-allocated buffers (Fig. 8); "Basic" packetized rendezvous over send/recv (Fig. 9); "Optimal" zero-copy rendezvous RTS → receiver posts user buffer on a 2nd QP + prefetch → CTS → send (Fig. 10b). Evaluated: verbs level (Figs. 4–6), OSU latency/bandwidth (Fig. 11), NPB/AWP-ODC/Graph500 (Fig. 12), pinned memory (Fig. 13). Paper hardware: 16 nodes, ConnectX-4 EDR 100 Gb/s, MLNX_OFED 3.4.
- **Our goal:** honest functional reproduction/evaluation. **Not** a full MPI library; **not** the authors' MVAPICH2 (not public).

## 2. Repository and paths
- GitHub: https://github.com/HemanthReddyThummala/Designing_Registration_Caching_Free_High-Performance_MPI_Library_with_Implicit_On-Demand_Paging_ODP_.git
- Local (Windows): `C:\Academics\SEM-5\NHPC\Project`
- Cluster work area (only permitted project area): `/home/student4/BT2024105/`; repo clone: `/home/student4/BT2024105/Designing_Registration_Caching_Free_High-Performance_MPI_Library_with_Implicit_On-Demand_Paging_ODP_` ✅
- Job results (D-022): `/home/student4/.pbs_route/output/odp_results/<name>_<JOBID>/`; job logs: `/home/student4/.pbs_route/output/student4_<timestamp>.out/.err`.
- Local result copies (uncommitted, git-ignored): `results/<name>_<JOBID>/`; CSV `analysis/csv/`; scratch figures `analysis/figures/`.
- Reports (with their own figure copies): `reports/JOB_34026_VERBS_RESULTS.md` + `reports/figures_34026/`; `reports/JOB_34027_PROTOCOL_RESULTS.md` + `reports/figures_34027/`; `reports/FOLLOWUP_34029_34030_RESULTS.md` + `reports/figures_followup/`; `reports/JOB_35252_MPI_RESULTS.md` + `reports/figures_mpi_35252/`; `reports/JOB_35262_ZSR_COMPLETION.md`; application figures `reports/figures_app/`; `reports/PAPER_AUDIT_CHECKLIST.md`; `reports/FINAL_REPORT_OUTLINE.md`.
- Applications (built in user space, cluster): NPB 3.4.2 `mpi_work/npb/bin`, Graph500 3.0.0 `mpi_work/graph500/bin/graph500_reference_bfs`, AWP-ODC-OS (develop 436cc94) `mpi_work/awp/bin/pmcl3d`, all under `/home/student4/BT2024105/`.

## 3. Git state
- Branch `master`. Latest pushed before the D-050 documentation commit: `f3cb7dd` (A2 submitted, A3 prepared). Full history: `git log`, PROGRESS_LOG.md.
- Cluster clone is updated with `git pull -q --ff-only` (git 1.8: no `-C`).
- Commits use the student's own git identity; **never** add AI/co-author trailers. The student wants to see the exact file list before each commit of reports/figures.
- Uncommitted on purpose: `cluster_scripts/04_export_results.pbs` (no longer needed), `results/`, `analysis/csv/`, `analysis/figures/` (git-ignored), original `system_audit_output.txt` (cluster only).

## 4. Cluster
- Login `master.local` (SSH alias `nhpc` on the laptop; assistant uses `ssh -o BatchMode=yes -i ~/.ssh/nhpc_key nhpc`; IP not stored in the repo). **PBS Professional 14.0.1**, queue `workq`, 8 nodes compute00–07 (2 × Xeon E5-2630 v4 @ 2.2 GHz, 20 cores / 40 threads, 125 GB). Cluster git 1.8.3.1. `/home` 99 % full.
- Connect-IB `mlx5_0`, FW 10.10.5020, MLNX_OFED 4.3-1.0.1.0, CentOS 7.4, kernel 3.10.0-693; link 4X × 10 Gb/s per lane, **measured 3.97 GB/s** (≈ 3× slower than the paper). ODP caps: `ODP_SUPPORT` only (**no IMPLICIT bit**), RC send/recv/write/read, ODP MR max 256 MB; implicit registration nevertheless **accepted** by the driver.
- **student4's `qsub` = wrapper `/home/student4/bin/qsub`:** stages the script into `~/.pbs_route/scripts/` with `#!/bin/sh`, drops `#PBS -o/-e/-N`, redirects job output to `~/.pbs_route/output/student4_<ts>.out/.err`, submits via `ssh student3@localhost qsub` ⇒ jobs run as **student3**, `PBS_O_WORKDIR=~/.pbs_route/scripts`, only `qsub <script>` works (no `-v`). Never use the student3 SSH trust directly; never access `/home/student3`.
- Job scripts must be POSIX sh. Second node via `pbsdsh -n <index> -s -- prog` (no `-h`, no SSH). `nodes=2:ppn=20` → index 20 = second node.

## 5. Implementation architecture
- `src/odp_common.[ch]`: TCP bootstrap, RC QPs, pinned / explicit-ODP / implicit-ODP registration (MLNX `ibv_exp_*`, upstream fallback), prefetch, sysfs ODP counters, VmPin.
- `src/verbs_pingpong.c`: `-t probe|reg|lat|bw`, modes `pin|odp|iodp`, `-x` separate buffers, `-I` per-iteration, `-r` RNR code.
- `src/proto_bench.c`: schemes `pin|xodp|basic|optimal`, key `auto|implicit|arena`, OSU-style lat/bw, full-buffer validation, SUMMARY evidence line.
- `build.sh [OUTDIR]`; `cluster_scripts/lib_pair.sh` (POSIX; repo resolution, results area D-022, node B by PBS_NODEFILE index, pbsdsh launch/shared-storage test, `run_pair`); jobs `02_verbs_experiments.pbs` (done), `03_mpi_level_experiments.pbs` (next), `01_odp_audit.pbs` (superseded).
- `analysis/collect.py` (py2/3, raw → CSV), `analysis/plot.py` (figures; paper values only where stated in the text).

## 5b. MPI-level implementation (2026-12-05, D-027/D-028)
- MVAPICH2 2.3.7 patched (`mpi/patches/0001-odp-registration-modes.patch`), built in user space by `mpi/build_mvapich2.sh` (run on the login node inside a held-open SSH session; ~15 min full, ~2 min incremental) into `/home/student4/BT2024105/mpi_work/install`; `mpiexec -launcher pbs`.
- Switches: `MV2_ODP_MODE=pin|explicit|implicit`, `MV2_ODP_ZSR=1` (Optimal), `MV2_ODP_PREFETCH`, `MV2_ODP_ZSR_PREFETCH`, `MV2_ODP_STATS=1`. Required in implicit modes: `MV2_USE_SRQ=0`, `MV2_USE_RDMA_FAST_PATH=0`, `MV2_USE_ZCOPY_BCAST=0`, `MV2_USE_ZCOPY_REDUCE=0` (we set them for all schemes).
- Tests: `mpi/tests/mpi_odp_check.c`, `mpi/tests/mpi_first_iter.c`; jobs `cluster_scripts/07_mpi_odp_smoke.pbs` (smoke) and `08_mpi_odp_experiments.pbs` (measurements). Smoke 35251: **all four schemes PASS** (Optimal fixed in `5e474fc`).
- **MPI-level results (job 35252, `reports/JOB_35252_MPI_RESULTS.md`):** 48/48 runs OK, data check PASS for all 6 variants. Registration cache eliminated (1 registration/process, 0 cache lookups) **reproduced**; pinned memory Pin-down 100.7 MB vs implicit 0 MB (Fig. 13 style) **reproduced**; ≤ 64 KB implicit schemes 0.85–1.01× Pin-down latency **reproduced**; ≥ 256 KB Optimal (paper design, with prefetch) 1.36–2.04× latency **measured but not reproduced** (without prefetch 1.04–1.06× at 256 KB/4 MB, 1.71× at 1 MB); Basic vs Optimal **partially reproduced**; Explicit-ODP = Pin-down in steady state **reproduced**; first-iteration cost **partially reproduced**.
- **Later library changes (2026-12-05/06), paper-faithful defaults kept:**
  - D-034: Optimal completes **without a FIN message** (paper Fig. 10b; the earlier FIN path is variant `fin`, `MV2_ODP_ZSR_FIN=1`). Job 35262: no-FIN lowers latency 2–10 % and invalidations 341 → 148.
  - D-035: pre-allocated vbuf regions are **prefetched** under implicit ODP (paper IV-A/C); `MV2_ODP_PREFETCH=0` = variant `nvp`. Job 35271: Basic FT class A 88.1 → 0.49 s, IS 17.5 → 0.49 s; Optimal FT 29.1 → 0.56 s.
  - Named **variants** (never replace the baseline): `pfN` = `MV2_ODP_ZSR_PREFETCH` (0 none, 1 paper blocking, 2 sender at RTS, 3 async helper thread), `rnrN` = `MV2_DEFAULT_MIN_RNR_TIMER`, `mpl` = `MV2_ODP_MEMPOLICY=local`, `mma` = `MALLOC_MMAP_MAX_=0 MALLOC_TRIM_THRESHOLD_=-1`, `fin`, `nvp`. Best tuned (`optimal_pf0_rnr1_mpl_mma`, job 35262): latency 1.00–1.20× Pin-down, bandwidth 0.94–0.99×, 0 invalidations, 64-buffer test 27 µs vs Pin 24 µs (paper config 112 µs).
  - Job placement: `#PBS -l select=N:ncpus=20:mpiprocs=20` + `place=scatter:excl` (only 3 nodes report 40 cpus; `nodes=N:ppn=40` never starts).

## 6. Experiments completed and actual results
- **Job 33090** (2026-11-28): all steps ran; only its log was read (per-run files in `/home/student3`, not accessed; superseded).
- **Job 34026** (2026-12-01, commit 686c9e3, compute00+01) — analysed, see `reports/JOB_34026_VERBS_RESULTS.md`:
  - registration: pinned 29.8 µs (4 KB) → 6 672 µs (256 MB); explicit ODP ~0.5 ms floor → 1 587 µs (256 MB); implicit 5.9 µs (1 sample).
  - **Fig. 5 reproduced:** 1 fault event and size/4 KB pages per side (2 → 512 pages total), explicit and implicit; pinned 0.
  - **Fig. 4a/6 mechanism reproduced:** ODP first iteration 1.4–2.6 ms (first size, ≥ 8 KB); 1 MB it.1 1.1–5.8 ms growing with RNR timer code 1→17, it.2+ 270.5 µs for all modes; medians identical.
  - **Fig. 4b dip reproduced:** 8 KB 2 714 (ODP) vs 3 658 MB/s (pin), −0.7 % at 1 MB, peak 3 966 MB/s.
  - smoke tests PASS ×4; Basic/Optimal 0 registrations, 0 pinned (VmPin ~2.4 MB queue memory); Basic copies ~20× more.
  - perftest: 2 B 1.06 µs, pinned = `--odp`; our harness has ~1.2–3 µs fixed overhead (D-024).

- **Job 34027** (job 03, commit eb799bf) — analysed, see `reports/JOB_34027_PROTOCOL_RESULTS.md`:
  - 13/13 validation PASS. ≤ 16 KB all four schemes equal (**agrees with paper**). Basic/Optimal: 0 registrations, no cache, 0 B pinned; Pin-down 27.2 MB pinned, Explicit-ODP 10.5 MB pinned (**Fig. 13 idea agrees**).
  - **Fig. 11 ordering NOT reproduced:** 256 KB latency / Pin-down — Explicit 1.31, Basic 1.02, Optimal 1.38 (paper 1.00 / 1.27 / 0.99); bandwidth 0.86 / 1.00 / 0.85 (paper 1.00 / 0.66 / 1.00). Basic ×9.4 latency at 2 MB, ×3.0 at 4 MB.
  - Evidence: +14 µs/message for prefetching schemes with 0 faults (≈ 7 µs per prefetch call, inferred); ~2–3 k invalidated pages + re-faults at ≥ 1 MB for ODP schemes (cause unverified). Ablation run confounded (D-025).

- **Jobs 34029 (diagnostics) + 34030 (corrected ablation, 3 reps, 9/9 validated)** — see `reports/FOLLOWUP_34029_34030_RESULTS.md`:
  - compute00: NUMA balancing ON (scanning active every run, ~11–13 k PTE updates), THP always; no page migrations.
  - one `ibv_exp_prefetch_mr` call: 0.6–160 µs on mapped pages (erratic), 5–198 µs on fresh pages.
  - Optimal **without per-message prefetch** (our diagnostic modification) ≈ Pin-down 32 KB–1 MB (bw 0.999–1.000×, lat 1.01–1.19×); with prefetch 1.3–2.7× latency. ≥ 2 MB still slower than Pin-down in both variants (~3 000 invalidated pages).
  - Verdicts (D-026): prefetch cost = main cause 32 KB–1 MB **supported**; NUMA-balancing invalidations ≥ 2 MB **plausible, unproven**; Basic copy-hiding / RNR **untested**.

- **Applications (Fig. 12/13), runner `cluster_scripts/lib_npb_run.sh`, analysis `analysis/app_analyze.py`:**
  - NPB 3.4.2 smoke 35255, class-A variants 35263 (80/80 verified) and vbuf-prefetch comparison 35271 (72/72 verified). Pinned memory: Pin-down 715–3 783 MB summed, Basic/Optimal 0 MB (**Fig. 13 reproduced**). Paper-config Optimal still ~3× Pin-down on LU/SP/BT (invalidations); tuned variants near Pin-down.
  - Graph500 smoke 35269 (needs `MV2_USE_SHMEM_COLL=0`, D-036): 8/8 validated; SCALE 22 BFS mean Pin 0.52 s, Explicit 0.53, Basic 0.72, Optimal 0.80 s.
  - AWP-ODC-OS smoke 35274 (36 ranks × 2 threads, 6×6, 240³, D-036): 4/4 correct (checkpoint md5 identical to Pin-down); s/step Pin 0.267, Explicit 0.249, Basic 0.289, Optimal 0.250. AWP-ODC-OS is the open successor of the paper's AWP-ODC, not proven identical.
  - **Job 35302** (script 19, NPB class B, 64 ranks, 3 reps, 7 variants): 126/126 verified. Paper config 1.0–3.0× Pin-down (FT 5.35×/33.5×); variants: Basic 0.84–1.00×, Optimal 0.98–1.12× (CG 1.38×). `reports/JOB_35302_NPB_CLASS_B.md`.

## 7. Not yet completed
- Job 22 (AWP measurement, 360³, ~35 min, 4 nodes): **not approved yet**; the student asked for a technical brief first → `reports/JOB22_AWP_BRIEF.md`. AWP-ODC-OS is a substitute code, not the paper's AWP-ODC.
- 128-process runs: feasibility in `reports/SCALE_128_FEASIBILITY.md` (NPB feasible, whole cluster; AWP not feasible; Graph500 SCALE 26 ≈ 1–1.5 h for 4 schemes × 1 rep). Need approval.
- Optional: refresh micro-benchmark numbers (jobs 11/14) with the vbuf-prefetch library; 128-process run (approval).
- Final technical report (paper-faithful vs our variants), comparison tables and plots for every figure, slides for a 10th-standard audience.

## 8. Known problems / limitations
- Implicit ODP: accepted + functional (page-fault counters) but not advertised by the device (D-020/D-024).
- 2 processes; ~3× slower link; harness overhead vs perftest; single runs for the RNR sweep; node-wide ODP counters; compute-node clocks ~38 min behind the login node.
- Jobs run as student3 through the wrapper (D-022).

## 9. Key decisions
D-005 standalone strategy · D-006 arena substitute · D-007 parameters (eager 16 KB, chunk 16 KB, credits 256+128, OSU iterations) · D-008 no applications · D-012/D-017 pbsdsh only, by index · D-015 POSIX scripts · D-016/D-022 results outside the repo, in the wrapper output area · D-018 jobs run as student3 · D-020/D-024 interpretation rules · D-021 directory rule · D-023 sanitised audit · D-027/D-028 patched MVAPICH2 · D-034 no-FIN Optimal + select/excl placement · D-035 vbuf-region prefetch · D-036 application settings (Graph500 shmem collectives off; AWP media placeholders, 2 OpenMP threads, affinity off, square decomposition).

## 10. Current phase
**Update 2026-12-10 (D-055):** time budget 12–14 h; revised plan v2 `reports/REVISED_EXECUTION_PLAN_12H.md` proposes parallel workstreams — A: reproduction in the background (job 35615 queued, untouched; A3/A4 prepared; A5 documentation; results after the freeze are labelled post-freeze); B: extension E2 startup calibration (L1) only (E1 and L2 deferred). Awaiting the student's approval, the go-ahead for tag/branch steps F1–F5, and a decision on waiving "one job at a time" for two-node extension jobs. Nothing implemented or submitted.
**Update 2026-12-10 (D-056–D-059):** reproduction frozen (tag `reproduction-baseline-v1` = `43fb29b`, safety tag `pf4-snapshot-2026-12-08`); branch `extension/performance-improvements`; cluster clone `ext_clone`, install `mpi_work_ext/`. E2 L1 startup calibration implemented (patch `mpi/patches_ext/0011-…`, commit `edd28fc`), B0 and B1 built and verified on the cluster (`reports/ext_design/E2_L1_BUILD_VERIFICATION.md`). J1/J2/J3 prepared, NOT submitted; each needs approval. Rule: all project code runs on the cluster only. Residual risks: measurement-block hang, fatal MPI errors, inconsistent environment across ranks; truncated-receive untested. A2 (35615) still queued, master clone untouched.
**Documentation (D-060):** `README.md`, final report third draft (Sec. 0 plain-language overview, 11 extension status, 12 pending register), `reports/SUBMISSION_AUDIT.md`, `reports/PRESENTATION.md` (extension branch). J1 (35665) and A2 (35615) still queued at 06:50; nothing pending was claimed as done.
**Completing the reproduction as fast as reasonable, then freezing (`reproduction-baseline-v1`) and starting the extensions** (student's priority, 2026-12-09). Done: A1 (final Fig. 11 baseline, job 35390). A2: job 35505 was deleted from the queue (2026-12-10 02:20, not by us, never ran): the student decides resubmit or skip. Prepared, not submitted: A3 (script 35), A4 (scripts 36 calibration, 37 measurement; `reports/A4_G500_SCALE26_PLAN.md`). Closed as documentation: A1-bibw (not in the paper), AWP-ODC (blocked). Final report: second draft written, A2–A4 numbers pending.

## 11. Exact next steps
1. Wait for A2 = job 35615 (resubmitted on the student's order after 35505 was deleted); report; then A3, A4 calibration (36) and A4 measurement (37) each need separate approval. One job at a time; never submit without the student's explicit approval.
2. Final report: fill in A2–A4 results; keep `reports/PROVENANCE_AUDIT.md` and `reports/RESULTS_MANIFEST.sha256` current.
3. Freeze: remove pf4/job-32 files (normal commit, safety tag first), tag `reproduction-baseline-v1`; no history rewrite.
4. Extension designs are written and await the student's approval (`reports/ext_design/`, D-053; nothing implemented). Then the extension branch from the tag: verify extensions-off = A1 baseline, E1, E2.
- Another project (`BT2024001`) uses the same student4 wrapper; its jobs are not ours, never touch them.

## 12. PBS jobs and logs
| Job | Script | Outcome |
|---|---|---|
| 32978 | 02 | failed: helper not found (working dir) → D-014 |
| 32981 | 02 | failed: process substitution in sh → D-015 |
| 32984 | 02 | failed: Permission denied writing repo → D-016 |
| 33086 | 02 | failed: `pbsdsh -h` unsupported → D-017 |
| 33090 | 02 | completed; log `…/output/student4_20261128_071248_528175897.out`; per-run files inaccessible (student3 home) |
| **34026** | 02 | **completed + analysed**; log `…/output/student4_20261201_212155_807324595.out`; results `…/output/odp_results/verbs_34026/` |
| **34027** | 03 | **completed + analysed**; log `…/output/student4_20261201_213334_629711408.out`; results `…/output/odp_results/mpi_34027/` |
| **34029** | 05 | **completed + analysed** (kernel settings, prefetch timing); log `…/output/student4_20261201_221154_529585924.out`; results `…/output/odp_results/diag_34029/` |
| **34030** | 06 | **completed + analysed** (corrected ablation); log `…/output/student4_20261201_221154_834082890.out`; results `…/output/odp_results/ablation_34030/` |
| 35248–35250 | 07 | MPI smoke; bugs found and fixed (SRQ, zero-copy collectives, ZSR hang, duplicate FIN) |
| **35251** | 07 | MPI smoke, all 4 schemes PASS; `…/output/odp_results/mpismoke_35251/` |
| **35252** | 08 | **completed + analysed** (MPI-level Fig. 11/13); log `…/output/student4_20261205_050327_077808158.out`; results `…/output/odp_results/mpiexp_35252/` |
| 35255 | 09/10 | NPB smoke class A, all verified; `npbsmoke_35255` |
| 35260 | — | never started (ppn=40 placement); deleted by us → select/excl |
| **35262** | 14 | FIN vs no-FIN + tuned variants; `zsrfin_35262`; `reports/JOB_35262_ZSR_COMPLETION.md` |
| **35263** | 12 | NPB class A, 10 variants, 80/80 verified; `npbvarA_35263` |
| 35266 | 98 | one-off cleanup of AWP core dumps |
| **35269** | 15 | Graph500 smoke, 8/8 validated; `g500smoke_35269` |
| 35253, 35256–35259 | 09/11–13 | micro RNR × prefetch, mempolicy/malloc variants, ZSR multi-rank diagnosis, 16 KB eager (see PROGRESS_LOG.md) |
| 35264/35267 | 15/17 | Graph500 hang on ≥ 2 nodes; pstack diagnosis → D-036 |
| 35265/35268/35270/35272/35273 | 16/20 | AWP smoke attempts and diagnosis (media files, 1 thread, 8x4/2x1 crash) → D-036 |
| **35271** | 18 | NPB class A vbuf prefetch vs `nvp`, 72/72 verified; `npbvbufA_35271` |
| **35274** | 16 | AWP smoke 6x6 240³, 4/4 correct; `awpsmoke_35274` |
| **35324** | 28 | Optimal overhead + lean, compute00/01: 5/5 data checks PASS; prefetch > 99 % of paper-settings post cost; lean ≈ 20 ns/post (negligible); `zsrlean_35324`; `reports/JOB_35323_35324_PF0_LEAN.md` |
| **35368** | 31 | read-only async-prefetch diagnostic, compute00: 4.3 source/module = `schedule_work` (asynchronous); at 1 MB caller CPU 6–9 µs of 54–66 µs, waits 49–64 µs, 1 involuntary switch per call (720/720): **H2 supported, H1 rejected**; `pfdiag_35368`; `reports/JOB_35368_PREFETCH_DIAG.md` |
| **35357** | 30 | Graph500 same-day confirmation, compute00–03, 3 reps × `pin`/`pin_rnr1_mpl_mma`/`optimal_pf0_rnr1_mpl_mma`: gate PASS, 18/18 validated; variant / Pin-down paired 0.98 / 0.975 (paper settings), 1.02 / 1.00 (like-for-like): parity within variation; `g500conf_35357`; `reports/JOB_35357_G500_PF0_CONFIRM.md` |
| **35323** | 23b | Graph500 `optimal_pf0_rnr1_mpl_mma`, compute00–03: 2/2 validated, 0.97× / 0.94× Pin-down (1 rep, variant); `g500pf0_35323` |
| **35313** | 29 | start-up check compute04–07: **compute07 cannot start PBS tasks** (error 15010); 04 ↔ 06 PASS; `reports/JOB_35313_STARTUP_CHECK.md`; D-038 |
| 35312 | 23 | Graph500 `optimal_pf0_rnr1_mpl_mma`: both runs hung before MPI start-up on compute00/05/06/07 (06/07 new); no result; `reports/JOB_35312_GRAPH500_PF0.md` |
| **35303** | 21 | Graph500 SCALE 22/24, 64 ranks; walltime ended it in rep 3; 31/31 completed runs validated; `reports/JOB_35303_GRAPH500.md`; `g500_35303` |
| **35390** | 33 | **A1 final Fig. 11 baseline**, compute00 + compute01, 4 paper schemes × 3 reps, 4/4 checks, 24/24 runs accepted, libmpi md5 recorded; `reports/JOB_35390_FIG11_BASELINE.md`, `JOB_35390_FIG11_TABLES.md`; `fig11base_35390` |
| 35379 | 32 | prefetch micro-benchmark: stopped at the first data check (script pattern), no measurements; `reports/JOB_35379_PF_MICROBENCH_STOPPED.md` |
| 35615 | 34 | **A2 resubmitted** (student's decision), queued; replaces 35505 below |
| 35505 | 34 | **A2** 128-rank start-up/correctness check on compute00–06: submitted once, **deleted from the queue 2026-12-10 02:20 by `student3@master.local`, never ran** |
| **35302** | 19 | NPB class B 64 ranks, 126/126 verified, analysed: `reports/JOB_35302_NPB_CLASS_B.md`; log `…/output/student4_20261206_162013_150362778.out`; `npbB_35302` |

## 13. Do NOT repeat
- Do not re-run jobs 02 (34026), 03 (34027), 05 (34029) or 06 (34030) as they are — all complete and analysed; only changed experiments (e.g. deferred experiment (c)) are worth new jobs.
- Never change kernel settings (NUMA balancing, THP) to test hypotheses — not allowed on the shared cluster.
- Do not use `qsub -v`, `pbsdsh -h`, bash-only syntax in job scripts, SSH between nodes, `ssh student3@localhost`, chmod/chown/sudo, writes into the repo or into `/home/student3` from jobs.
- Do not claim full reproduction or call the accepted implicit registration "vendor-supported implicit ODP".
- Do not commit raw results/figures without the student's approval.

## 14. Reproduce the current working state
```
# cluster, as student4
cd /home/student4/BT2024105/Designing_Registration_Caching_Free_High-Performance_MPI_Library_with_Implicit_On-Demand_Paging_ODP_
git pull --ff-only origin master
qsub cluster_scripts/02_verbs_experiments.pbs     # ~2.5 min, 2 nodes x 20 cores
# results: /home/student4/.pbs_route/output/odp_results/verbs_<JOBID>/
# laptop: copy that folder to results/, then
python -I analysis/collect.py results/verbs_<JOBID>
python -I analysis/plot.py
```

**J1b (D-062):** job 35911 on compute01+03 passed 13/13; calibration chose 1 MB (top of probe range, no crossover found); no performance claim. 35665 (same tests) and A2 35615 still queued. J2/J3 not submitted.

**J2 (D-063):** prepared, NOT submitted; `reports/ext_design/E2_J2_PLAN.md`. Needs the student's approval; check node availability first.

**15:20 (D-064):** 4 h left. J2 (script 41) and small J3 (script 44) ready, not submitted; each needs approval.

**15:50 (D-065):** max 4 nodes; J1 and A2 cancelled; J2/J3 approved, not yet submitted (nodes busy).

**15:51 (D-066):** J2 = 35935, J3 = 35936, queued.

**17:45 (D-067):** J2/J3 done; E2 negative for applications; paper and video script final.
