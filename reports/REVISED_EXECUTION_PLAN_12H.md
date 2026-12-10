# Revised execution plan, v2: two parallel workstreams (for approval — nothing started)

_2026-12-10. Replaces v1 of this file (which proposed to defer A2–A4). Basis: your instruction — **A: reproduction in the background; B: E2-L1 extension, started now**. Budget: **12–14 h total working time**; the extension must never wait for the cluster queue. This file creates no branch, tag, code or job._

## 0. Facts (checked 2026-12-10 ≈ 04:12)
- **Job 35615 (A2)** is queued, submitted once, untouched; PBS: "Insufficient amount of resource: host" (other accounts' jobs occupy nodes; it needs 7 exclusive nodes). It stays queued (not cancelled, modified, duplicated or resubmitted). Watcher `wait35615.sh` is running.
- **Complete and verified** (`PROVENANCE_AUDIT.md`, `RESULTS_MANIFEST.sha256`, `FINAL_TECHNICAL_REPORT.md`): verbs level; Fig. 11 two-node baseline A1 (job 35390, 24/24 runs, 4/4 data checks, libmpi md5 `576b17f3…`); NPB class A/B and Graph500 SCALE 22/24 at 64 ranks; pinned-memory (Fig. 13) at 64 ranks.
- **Pending (Workstream A):** A2 (job 35615, 128-rank start-up check), A3 (NPB class B, 128 ranks, 72 runs), A4 (Graph500 SCALE 26: calibration job 36, then measurement 37). **A5 is documentation only** (AWP-ODC status, D-049, no job; the final wording goes into the report). Blocked, unchanged: 256 ranks (160 cores), AWP-ODC source.
- **Cluster hazard that shapes the plan:** job 35615 reads its dependencies (`mpi_rank_map.c`, `lib_pair.sh`) **from the cluster clone at run time**. So the cluster clone stays on `master` and is **not pulled or switched** while A2 is queued/running (unless those files' md5 are re-verified identical afterwards). **All extension work on the cluster happens in a separate clone** `/home/student4/BT2024105/ext_clone` (own `mpi_work_ext/`), which cannot disturb A2–A4.

## 1. Meaning of "the freeze" while reproduction runs continue
- **Frozen = the code and the evidence that exist at the tag.** `reproduction-baseline-v1` marks the reproduction *implementation* (patch 0001, build script, tests, scripts, analysis, and the verified results in the manifest). Its message records the commit, patch md5 `52edf434…`, libmpi md5 `576b17f3…`, and "A2, A3, A4 pending, not part of this tag".
- **Results obtained after the tag** (A2, A3, A4) are added to `master` as **results and documents only** (no change to library, patch or build), run with the **same libmpi md5**, and labelled **"post-freeze additions"** in the final report, the provenance audit (column "frozen / post-freeze"), the status documents, and a second manifest `RESULTS_MANIFEST_POSTFREEZE.sha256` (the tagged manifest is never rewritten). If a post-freeze run needs a *code* change, that is a new decision with its own tag (`reproduction-baseline-v1.1`), never a silent edit.
- The extension branch is cut from the tag, so extension work never contains post-freeze reproduction commits.

## 2. Workstream B — Extension (start now, critical path)
### 2.1 Freeze and branch (≈ 45–60 min; ★ = needs your go-ahead)
| # | Action | How / checks | Time |
|---|---|---|---|
| F1 | ★ Safety tag `pf4-snapshot-2026-12-08` on current `master`, push the tag | keeps pf4 and job 32 recoverable | 2 min |
| F2 | ★ One normal commit removing the six pf4/job-32 files (`mpi/patches/0002-…pf4….patch`, `mpi/tests/mpi_pairs_check.c`, `cluster_scripts/32_pf_microbench.pbs`, `analysis/pfbench_analyze.py`, `reports/PF_MICROBENCH_PLAN.md`, `reports/JOB_35379_PF_MICROBENCH_STOPPED.md`) | checks per `GIT_CLEANUP_PLAN.md`: `mpi/patches` holds only patch 0001, md5 `52edf434fa0e34ce236abfbd27ee6bea`; `sh -n` on all cluster scripts; historical documents keep their references. Plain `git push`, no history rewrite | 15 min |
| F3 | Verify evidence unchanged | `sha256sum -c reports/RESULTS_MANIFEST.sha256` (1 031 files); on the cluster only *read* the libmpi md5 of `mpi_work/install`; mark status documents "frozen" | 10 min |
| F4 | ★ Annotated tag `reproduction-baseline-v1` on the F2 commit (message per Sec. 1), push the tag | | 5 min |
| F5 | ★ Branch `extension/performance-improvements` from the tag; push; check out | master changes from now on: post-freeze results/documents only | 3 min |
| F6 | Do **not** pull or switch the cluster's master clone. Create `ext_clone` (git clone from origin, checkout the extension branch; git 1.8, no `-C`) | verify A2's dependency files' md5 unchanged afterwards | 10 min |
Nothing is deleted on the cluster; `mpi_work_pf4/` and the job 35379 results stay.

### 2.2 Build ladder (the "preserves A1" checks you asked for)
| Stage | Content | Verification | Time |
|---|---|---|---|
| **B0** | new `mpi/build_mvapich2_ext.sh` (reads `mpi/patches/` then `mpi/patches_ext/`; installs only into `mpi_work_ext/install`; refuses to touch `mpi_work/`) builds **patch 0001 only** | patched sources identical to the frozen build's (`diff -r`); libmpi size and symbol list equal; md5 reported honestly (may differ through build paths/timestamps: a source or symbol difference is a failure, an md5 difference alone is not) | 30–45 min background + 10 min |
| **B1** | + `mpi/patches_ext/0011-ext-e2-startup-calibration.patch`, **default off** | every new path sits behind one global flag; review checklist "no behaviour change when off"; unit test; **J2(a) cluster gate** | with 2.3 |

### 2.3 Minimum implementation for a working demonstration (E2-L1 only; ≈ 3.5–4 h)
| Part | Content | File | Time |
|---|---|---|---|
| a | `MV2_ODP_EXT_ADAPTIVE=off\|calibrate` (default `off`); optional `…_T` (fixed override = L0, not our contribution), `…_CAL_MARGIN` (3 %), `…_CAL_ITERS` (100), `…_CAL_TIMEOUT_MS` (3000) | `ibv_priv.c`, `ibv_rndv.c` | 30 min |
| b | **Forced-protocol flag** read in `MPIDI_CH3I_MRAIL_Prepare_rndv()` Step 1.5; the measuring pair runs in lockstep and both read the same global flag; outside calibration the flag is 0 and the original code runs | `ibv_rndv.c` | 30 min |
| c | **Calibration** at the end of `MPI_Init` (hook in `src/mpi/init/initthread.c`, a file not in the earlier design): cross-node pair, sizes {16K…1M}, copy vs zero-copy, warm-up discarded, median; `T` = largest size where copy is not slower than zero-copy by more than the margin at that and all smaller sizes; clamp 16 KB–4 MB | new `ibv_ext_e2.c` (pure decision function separated for unit tests) | 1.5 h |
| d | **Agreement:** rank 0 broadcasts `T`; `Allreduce` MIN/MAX; MIN ≠ MAX or error/timeout → **all** ranks restore the original `rdma_inter_node_r3_threshold` (all see the same MIN/MAX, so all decide alike); only then `rdma_inter_node_r3_threshold = T` | `ibv_ext_e2.c` | 30 min |
| e | **Sender/receiver consistency:** after calibration it is the existing static mechanism with one `T` on all ranks (sender decides, RTS carries the protocol, the receiver's re-decision in `Prepare_rndv_cts` applies the same `T` to the same size); agreement enforces identical `T`. Debug-only assertion (not in the default build): `cts protocol == sreq->mrail.protocol` | verified in J1 | 15 min |
| f | **Applicability and fallback:** inactive unless scheme = Implicit-ODP-Optimal and ≥ 2 nodes; any failure → original threshold + one-line reason; statistics line only when enabled | `ibv_ext_e2.c` | 20 min |
| g | **Unit tests** (login node, no cluster): decision edges, leading-run, clamp, flat/non-monotone tables, agreement/fallback with simulated rank vectors | `mpi/tests/ext/e2_decision_unit.c` | 45 min |
| h | **Correctness program** (J1): sizes `T−1,T,T+1`, odd sizes, zero length, truncated receive, larger receive buffer, vector datatype, `ANY_SOURCE`, unexpected messages, `Isend/Irecv` windows, `Sendrecv`, injected rank with a different `T` (must fall back), calibration off; data-pattern checks | `mpi/tests/ext/e2_correctness.c` | 45 min |
| i | Offline compile check (`-Wall` on touched files) | | 20 min |
**Deferred (future work):** E1; L2 online learning; CTS guard; receiver adoption rule.

### 2.4 Smallest useful two-node jobs (prepared offline; each needs your separate approval)
| Job | Content | Size / time | Gate |
|---|---|---|---|
| **J1** smoke + correctness | allocation and library gates (A1 style, md5 of **both** installs); correctness program with calibrate on/off; 3 calibration starts (print `T` and the 14 medians); injected-mismatch fallback | 2 nodes, ≈ 20 min (walltime 40) | all data checks pass; `T` stable within one size step; calibration < 1 s; mismatch falls back on all ranks |
| **J2** regression + sweep | **(a)** E2-off regression against A1, *in the same job*: frozen `mpi_work/install` vs `mpi_work_ext/install` (E2 off), four schemes × 3 reps, Fig. 11 pattern, also compared with job 35390; **(b)** OSU latency/bandwidth 16 KB–4 MB: Optimal with `MV2_INTER_NODE_R3_THRESHOLD` ∈ {64K,128K,256K,512K} (L0, existing knob) and `calibrate` (L1), plus Basic and paper-Optimal baselines, 3 reps | 2 nodes, 60–75 min (walltime 1.75 h) | (a) ext-off inside the frozen build's own min–max; (b) reported either way |
| **J3** applications | Graph500 SCALE 22 and NPB class B FT/IS/CG, 32 ranks (2 × 16); Pin-down, paper Optimal, paper Basic, best L0, L1; 3 reps; all BFS trees validated, NPB verified | 2 nodes, 45–60 min (walltime 1.5 h) | all verified; improvement claimed only if ranges do not overlap paper Optimal |
Cut order if time runs short: J3's NPB part → all of J3 → never J1 or J2(a). No job waits for seven nodes.

## 3. Workstream A — Reproduction in the background (never blocks B)
| Item | Prerequisite | Action | Approval |
|---|---|---|---|
| A2 / job 35615 | — | stays queued, watcher continues; when it ends: verify (allocation, 128 rank checks, binding, md5, 16 NPB class A runs), update report Sec. 1b, audit, status documents; label **post-freeze** | I report first |
| A3 (`35_npb128_classB.pbs`, 72 runs) | A2 passed; no extension job queued/running | submit | separate approval |
| A4 calibration (`36_…`) then measurement (`37_…`) | A3 not running; calibration verdict GO | each separately | two approvals |
| A5 | none (documentation) | write the final AWP-ODC "blocked, not claimed" wording into the report now (offline, ≈ 30 min) | none |
- **Conflict rules:** no duplicate or conflicting jobs; I check `qstat` before every submission; A3/A4 are not submitted while an extension job is queued or running, and vice versa (subject to your answer to Sec. 6, question 2).
- **Every completion updates:** `FINAL_TECHNICAL_REPORT.md`, `PROVENANCE_AUDIT.md`, `RESULTS_MANIFEST_POSTFREEZE.sha256`, the four status documents, each tagged "post-freeze". Cost ≈ 30–45 min per completed job ("A-overhead").

## 4. Timeline and running time ledger
Clock starts at plan approval (T0) with **12–14 h** remaining. I record "elapsed / remaining / next" in `PROGRESS_LOG.md` at every milestone.
| Block | Hours | Parallel with |
|---|---|---|
| Approval + freeze F1–F6 | 0.8–1.0 | A2 queued |
| Build B0 | 0.7 (background) | writing 2.3 g/h |
| Implementation 2.3 a–f, i | 3.0 | build, queue |
| Tests g, h; job scripts; analysis script | 2.0 (≥ 1 h overlapped) | A2 / J1 queue |
| J1 → J2 → J3 (approval, submit, monitor, verify) | 3.0 working + queue waits | A-overhead |
| A-overhead (A2, A5; A3/A4 only if they run) | 1.0–2.5 | all |
| Final report + presentation material | 2.5 | jobs running |
| **Total** | **≈ 12–14 h** | |
Critical path: F1–F5 → B0 → implementation → J1 → J2 → J3 → report. Reproduction jobs are off it. If A3/A4 and J1–J3 compete, the extension has priority, and A3/A4 are first to be dropped (reported as "not run", never as done).

## 5. Innovation and honesty statement (report and demo)
- Not ours: a copy/zero-copy size threshold already exists (`MV2_INTER_NODE_R3_THRESHOLD`); L0 manual tuning is configuration.
- Ours (L1): start-up self-calibration that **measures both ODP rendezvous paths on the real machine, derives the threshold, enforces rank agreement, and falls back to the original behaviour** on any failure. Motivation: in job 35390 the copy path is ahead from 16 KB to 256 KB, and Optimal is bimodal-sensitive above 512 KB.
- Cost: one-off start-up time (target < 1 s, reported); no per-message cost.
- Not claimed: optimality; any L2/E1 result; any improvement without non-overlapping measured ranges; any 128-rank result before it is run.

## 6. What I need from you
1. **Approve v2**, in particular the freeze meaning of Sec. 1 (tag now; A2–A4 added later as labelled post-freeze results with a second manifest).
2. **Waiver or not:** the standing rule is "one cluster job at a time". J1–J3 are 2-node jobs while A2 (7 nodes) is only *queued*. Do you **waive** the rule so an approved extension job may be queued alongside 35615? Without it J1 cannot be submitted until A2 ends, which could block the extension for hours. If A2 starts while an extension job runs, PBS makes one wait.
3. **Go-ahead for F1, F2, F4, F5** (tags/branch are deletable; F2 is a normal commit), or "go for all of F1–F5".
4. Confirm **32 ranks (2 × 16) + Graph500 SCALE 22 + NPB class B FT/IS/CG** for J3.
5. Separate approval later for J1, J2, J3, A3, A4-calibration and A4-measurement.

Nothing is cancelled or submitted automatically. After your go-ahead the first actions are F1→F5, then B0 in the background.

## 7. Status update (2026-12-10)
- J1: done as J1b, job 35911, 13/13 runs pass (`ext_design/E2_J1B_RESULTS.md`). The original J1 (35665) is still queued.
- J2: prepared, **not submitted** (`ext_design/E2_J2_PLAN.md`). Estimate revised to 15-25 min (walltime 45 min); node pair selectable.
- J3: not submitted; waits for J2 (`L0_BEST`).
- Time used: about 6 h of 12-14 h (estimate).
