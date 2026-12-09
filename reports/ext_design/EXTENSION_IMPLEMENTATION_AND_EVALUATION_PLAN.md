# Extension implementation and evaluation plan (E1, E2) — for approval, nothing implemented

_2026-12-10. Designs: `E1_PREFETCH_ELISION_DESIGN.md`, `E2_ADAPTIVE_COPY_ZEROCOPY_DESIGN.md`; sources: `LITERATURE_NOTES.md`; background: `../EXTENSION_RESEARCH_ROADMAP.md`, `../E1_CORRECTNESS_NOTES.md`. This plan changes no reproduction file and starts no job. It is not a request to implement: **implementation waits for the student's approval, and for the freeze (tag `reproduction-baseline-v1`) and the branch `extension/performance-improvements`, which do not exist yet.**_

## 1. Summary of the two designs
| | **E1 adaptive prefetch skipping** | **E2 adaptive copy / zero-copy** |
|---|---|---|
| Decision | skip `ibv_exp_prefetch_mr` when the same page range was prefetched and the node's ODP invalidation counter has not moved | per message, choose the copy path (R3) below a threshold `T`, zero-copy (ZSR) above |
| Signal | `/sys/class/infiniband_verbs/uverbs0/num_invalidation_pages` (node-wide, read per decision) | message size; later, measured cost per path |
| Fallback | any doubt → prefetch exactly as the paper | `off` = paper protocol; `dynamic` bounded by the static choice |
| Switch | `MV2_ODP_EXT_PF_ELIDE=0/1` | `MV2_ODP_EXT_ADAPTIVE=off/static/auto/dynamic` |
| Files | `ibv_priv.c` | `ibv_rndv.c`, `ibv_priv.c` (+ send/completion hooks for `dynamic`) |
| Largest unknown | does the node-wide counter flush too often under paper settings (≈ 20 events/s per node, Graph500)? does every invalidating action move it on OFED 4.3? | a static threshold already exists in MVAPICH2, so only the adaptive parts are new; is `T0 = 256 KB` right? |
| Expected benefit (prediction) | OSU 16–64 KB: Optimal's 1.7–2.1× latency falls toward `pf0` level (≈ 1.1–1.2×); Graph500 close to `pf0` only with `mpl`/`mma`/`rnr1`; **not better than `pf0`** | never worse than the better of Basic/Optimal per workload; Graph500 ≈ Basic (1.2×, paper settings), FT stays at Optimal |
| Complexity | ≈ 300 lines + unit test + probe; 1–1.5 weeks | static ≈ 0–80 lines, auto ≈ 150, dynamic ≈ 300; 1–2 weeks |

## 2. Independence and the all-disabled mode
- E1 and E2 are separate patches (`0010`, `0011`) with separate runtime switches. Each works alone; each is tested alone, then together.
- **All off = reproduction behaviour:** (1) every new setting defaults to off; (2) the extra statistics line is printed only when an extension is on; (3) **compile-out build** (`-DMV2_ODP_EXT=0`): the preprocessed `ibv_priv.c` and `ibv_rndv.c` are diffed against the reproduction's and must be identical; (4) **runtime regression gate**: the extension build with everything on its default must reproduce the A1 baseline (job 35390: Fig. 11 four schemes × 3 repetitions inside the A1 min–max, ±3 % widened rule as a gate, not as proof of equivalence), pass all data checks, and verify NPB class A at small scale.

## 3. Implementation order, with dependencies
| Step | Work | Needs | Cluster job? |
|---|---|---|---|
| **0** | Complete the reproduction (A2, A3, A4), freeze, tag `reproduction-baseline-v1`, create `extension/performance-improvements` from the tag | the student's approvals for each | A2–A4 only |
| 1 | `mpi/build_mvapich2_ext.sh` + `mpi_work_ext/install` (separate install; `mpi_work/install` is never rebuilt); `mpi/patches_ext/` directory (the reproduction build script applies every file of `mpi/patches/`, so extension patches must not be placed there) | step 0 | build on login node |
| 2 | **Regression gate:** extension build, all off, = A1 baseline; compile-out preprocessor diff | step 1 | 1 job (A1 pattern, 2 nodes, ≈ 25 min) |
| 3 | **E2 step 0 (zero code, may run earlier on the frozen install):** Optimal + `MV2_INTER_NODE_R3_THRESHOLD ∈ {64K,128K,256K,512K}` OSU sweep; verifies the existing knob and gives `T` | frozen install | 1 job (2 nodes, ≈ 25 min) |
| 4 | **E1 part a:** unit test of the table (login node); `odp_inval_probe.c` | step 1 | **probe job** (1 node, ≈ 5 min): counter semantics on OFED 4.3, counter read cost |
| 5 | **E1 part b:** patch 0010; data checks; targeted free/munmap/madvise/mremap stress; audit mode | step 4 passes | 1–2 short jobs (2 nodes) |
| 6 | **E1 evaluation:** buffer-rotation OSU, Graph500 SCALE 22/24 (64 ranks), NPB class B | step 5 | ≈ 3 jobs |
| 7 | **E2 static/auto:** patch 0011 statistics + calibration; correctness at `T−1, T, T+1`; evaluation | step 3 (and E1 for the combined study) | ≈ 3 jobs |
| 8 | **E2 dynamic (stretch):** timing hooks, per-class statistics, guard | step 7 shows static is insufficient | ≈ 2 jobs |
| 9 | **Combined E1 + E2** at 128 ranks (Graph500 SCALE 26, NPB class B), threshold re-calibrated with E1 on | steps 6–7 | 2–3 jobs (7 nodes, long queue) |
| 10 | Extension report, Part II of the final document, slides | all | no |
- **Order rationale:** E1 first (largest measured cost, F1; one file; independent of protocol), because E2's best `T` depends on E1 (E1 lowers the zero-copy cost). E2 step 0 can run in parallel with the freeze because it uses the frozen build with an existing environment variable.
- **Gate rule:** no extension step starts before step 2 passes. If E1's probe (step 4) shows a missed invalidation type, E1 stops and the design is revised before any code.

## 4. Exact files that would be modified or created
**Reproduction files that would be modified: none on `master`.** On the extension branch only:

| File | Change |
|---|---|
| `mpi/patches_ext/0010-ext-e1-pf-elide.patch` (new) | edits `src/mpid/ch3/channels/mrail/src/gen2/ibv_priv.c`: table, counter reader, wrapper in/around `mv2_zsr_prefetch_at()`, statistics |
| `mpi/patches_ext/0011-ext-e2-adaptive-rndv.patch` (new) | edits `…/gen2/ibv_rndv.c` (decision at the existing R3-threshold test in `MPIDI_CH3I_MRAIL_Prepare_rndv()`), `…/gen2/ibv_priv.c` (settings, path histogram, calibration, statistics); for `dynamic` also `…/gen2/ibv_send.c` and `…/rdma/ch3_istartrndvmsg.c` (timestamps) |
| `mpi/build_mvapich2_ext.sh` (new) | copy of the build script using `mpi/patches/` then `mpi/patches_ext/`, installing to `mpi_work_ext/install` |
| `mpi/tests/ext/pf_elide_unit.c`, `odp_inval_probe.c`, `buffer_rotation_bench.c`, `mixed_size_bench.c`, `ext_datacheck.c` (new) | tests and micro-benchmarks |
| `cluster_scripts/ext_*.pbs` (new) | one script per job, same safeguards as the A2/A3/A4 scripts (allocation checks, libmpi md5, environment guard, per-run acceptance, stop on first failure) |
| `analysis/ext_*.py` (new) | tables with all repetitions, min–max, ratios to Pin-down, to paper-settings Optimal, and to the best diagnostic variant |
| `reports/ext/*.md` (new) | per-job reports labelled "extension (ours), not in the paper" |
| `DECISIONS.md`, `PROGRESS_LOG.md`, `PROJECT_STATE.md`, `CHATGPT_HANDOVER.md` | status updates |
Unchanged: `mpi/patches/0001-…patch`, everything under `results/`, the validated `mpi_work/install`, the A1–A4 scripts.

## 5. Evaluation plan (common)
- **Variants in every table:** Pin-down; paper-settings Basic and Optimal; the best existing diagnostic variant for that workload (`optimal_pf0_rnr1_mpl_mma`, `basic_rnr1_mpl_mma`, `optimal_pf3_…`); E1; E2; E1 + E2; each labelled paper / diagnostic variant / extension.
- **Protocol:** same nodes and protocol split as the reproduction (eager 16 KB), interleaved variants, **3 repetitions where practical**, all repetitions shown with min–max; a claim of improvement requires non-overlapping ranges against both the paper-settings Optimal and the best diagnostic variant; negative and neutral results are reported.
- **Workloads:** OSU latency, bandwidth, multi-pair (16 KB–4 MB); buffer-rotation (E1) and mixed-size (E2) micro-benchmarks; Graph500 SCALE 22/24 at 64 ranks and SCALE 26 at 128 ranks; NPB class B (CG, EP, FT, IS, LU, MG) at 64 and 128 ranks.
- **Correctness (every job):** `mpi_rank_map` data check, OSU data check, NPB `Verification = SUCCESSFUL`, Graph500 validation of all 64 BFS trees, `prefetch_failures = 0`, expected `MV2_ODP_STATS` lines.
- **Extension metrics:** E1 — prefetch issued/elided, flushes, stale-skip rate (audit), counter-read ns, faults, invalidations, RNR retries. E2 — path histogram per size, `T`, calibration time, flips, CPU in copies.
- **Where to look for failure of the idea:** E1 on fresh buffers (*k* = 1) and on FT (frees/reallocates); E2 at ≥ 512 KB (Basic bimodal), and on workloads where zero-copy already wins.

## 6. Risks to the whole plan
1. **Time:** the queue for 7 nodes (A2 was deleted once and has waited hours) can dominate; most extension jobs need 1–2 nodes and queue fast.
2. **Kernel/driver uncertainty for E1** (OFED 4.3 compute nodes versus 4.5 source) — settled only by the probe job.
3. **The best diagnostic variants already capture most of the gain** (`pf0` for Graph500); extension results must beat the variants, or be reported as matching them with the safety/robustness argument.
4. **E2-static is an existing knob.**
5. **Literature gap:** two relevant papers could not be opened; the novelty statement is provisional.

## 7. What I need from you
- Approval of the designs (or changes) before any implementation.
- The freeze and the branch happen only after A2–A4, on your instruction.
- Separate approvals for each cluster job above; the first extension-related candidates are the **zero-code E2 step 0 job** (frozen install, 2 nodes, ≈ 25 min) and the **E1 probe job** (1 node, ≈ 5 min); neither is submitted.
