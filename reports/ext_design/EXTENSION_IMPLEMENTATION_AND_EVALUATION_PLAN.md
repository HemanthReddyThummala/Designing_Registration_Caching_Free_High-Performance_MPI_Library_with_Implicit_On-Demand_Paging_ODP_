# Extension implementation and evaluation plan (E1, E2) — for approval, nothing implemented

_2026-12-10, **revised after the student's review: design direction approved, not approval to implement or to submit jobs.** Designs: `E1_PREFETCH_ELISION_DESIGN.md`, `E2_ADAPTIVE_COPY_ZEROCOPY_DESIGN.md`; sources: `LITERATURE_NOTES.md`; background: `../EXTENSION_RESEARCH_ROADMAP.md`, `../E1_CORRECTNESS_NOTES.md`. This plan changes no reproduction file and starts no job. It is not a request to implement: **implementation waits for the student's approval, and for the freeze (tag `reproduction-baseline-v1`) and the branch `extension/performance-improvements`, which do not exist yet.**_

## 1. Summary of the two designs
| | **E1 adaptive prefetch skipping** | **E2 adaptive copy / zero-copy** |
|---|---|---|
| Decision | skip `ibv_exp_prefetch_mr` when the same page range was prefetched and the node's ODP invalidation counter has not moved (no zero-stall guarantee, race documented) | per message, choose the copy path (R3) up to a threshold `T`, zero-copy (ZSR) above; L0 `T` fixed by hand (existing MVAPICH2 knob, not ours), L1 `T` calibrated at start-up, L2 per-size-class online feedback |
| Signal | `/sys/class/infiniband_verbs/uverbs0/num_invalidation_pages` (node-wide, read per decision) | message size; later, measured cost per path |
| Fallback | three-state trust rule (TRUSTED/SUSPECT/DISABLED), start-up self-test; any doubt → prefetch exactly as the paper | `off` = paper protocol; L2 bounded by the L0/L1 choice; consistency guard |
| Switch | `MV2_ODP_EXT_PF_ELIDE=0/1` | `MV2_ODP_EXT_ADAPTIVE=off/static/calibrate/online` (L0 static tuning / L1 start-up calibration / L2 online adaptation) |
| Files | `ibv_priv.c` | `ibv_rndv.c`, `ibv_priv.c` (+ `ch3u_rndv.c` CTS guard and send/completion hooks for L2 `online`) |
| Largest unknown | does every invalidating action move the counter, in order, on OFED 4.3? is a `pread` cheap enough (break-even hit rate)? does the node-wide counter flush too often under paper settings (≈ 20 events/s per node, Graph500)? | the sender/receiver consistency argument (the receiver can re-decide; the sender does not read the CTS protocol); a static threshold already exists in MVAPICH2, so only L1/L2 are ours; is `T0 = 256 KB` right? |
| Expected benefit (prediction) | OSU 16–64 KB: Optimal's 1.7–2.1× latency falls toward `pf0` level (≈ 1.1–1.2×); Graph500 close to `pf0` only with `mpl`/`mma`/`rnr1`; **not better than `pf0`**; faults/RNR are reported, no stall-free claim | **experimental target (not a guarantee):** within run-to-run variation of the better of Basic/Optimal per workload; Graph500 ≈ Basic (1.2×, paper settings), FT stays at Optimal's level |
| Complexity | ≈ 300 lines + unit test + probe + overhead benchmark; 1–1.5 weeks | L0 none; L1 ≈ 150 lines; L2 ≈ 300 lines + CTS guard; 1–2 weeks |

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
| 7 | **E2 L1 (calibrate):** patch 0011 statistics, agreement check, calibration; unit tests U1–U8; failure cases (Sec. 7 of the E2 design); evaluation | step 3 (and E1 for the combined study) | ≈ 2–3 jobs |
| 8 | **E2 L2 (online):** timing hooks, per-class statistics, receiver adoption rule, CTS guard | step 7 shows L0/L1 are insufficient | ≈ 2 jobs |
| 9 | **Combined E1 + E2** at 128 ranks (Graph500 SCALE 26, NPB class B), threshold re-calibrated with E1 on | steps 6–7 | 2–3 jobs (7 nodes, long queue) |
| 10 | Extension report, Part II of the final document, slides | all | no |
- **Order rationale:** E1 first (largest measured cost, F1; one file; independent of protocol), because E2's best `T` depends on E1 (E1 lowers the zero-copy cost). E2 step 0 can run in parallel with the freeze because it uses the frozen build with an existing environment variable.
- **Gate rule:** no extension step starts before step 2 passes. If E1's probe (step 4) shows a missed invalidation type, E1 stops and the design is revised before any code.

## 4. Exact files that would be modified or created
**Reproduction files that would be modified: none on `master`.** On the extension branch only:

| File | Change |
|---|---|
| `mpi/patches_ext/0010-ext-e1-pf-elide.patch` (new) | edits `src/mpid/ch3/channels/mrail/src/gen2/ibv_priv.c`: table, counter reader, wrapper in/around `mv2_zsr_prefetch_at()`, statistics |
| `mpi/patches_ext/0011-ext-e2-adaptive-rndv.patch` (new) | edits `…/gen2/ibv_rndv.c` (decision at the existing R3-threshold test in `MPIDI_CH3I_MRAIL_Prepare_rndv()`, send/receive distinction, receiver adoption rule), `…/gen2/ibv_priv.c` (settings, path histogram, calibration, state table, statistics), `src/mpid/ch3/src/ch3u_rndv.c` (CTS consistency guard, L2 only); for L2 also `…/rdma/ch3_istartrndvmsg.c` (RTS timestamp) and the send-completion paths |
| `mpi/build_mvapich2_ext.sh` (new) | copy of the build script using `mpi/patches/` then `mpi/patches_ext/`, installing to `mpi_work_ext/install` |
| `mpi/tests/ext/pf_elide_unit.c`, `odp_inval_probe.c` (incl. counter-read overhead), `buffer_rotation_bench.c`, `e2_decision_unit.c`, `e2_failure_cases.c`, `mixed_size_bench.c`, `ext_datacheck.c` (new) | tests and micro-benchmarks |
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

## 5b. Hypotheses, measurements and success/failure criteria
"Variation" means the min–max of the 3 repetitions of the relevant baseline. "Faults" = node `num_page_fault_pages`, "RNR" = HCA RNR-retry counter. Every row is a hypothesis to be tested, not a result.

### E1
| # | Hypothesis | Measurement | Success | Failure → action |
|---|---|---|---|---|
| E1-1 | on the OFED 4.3 compute nodes every invalidating action increments the counter **before** the call returns, plain reuse does not, and the counter never decreases | probe (a)–(d), ≥ 10^5 rounds per action, both counters | 0 ordering violations; all listed actions detected; no decrease or reset; cross-process visibility | any violation or unobserved action → E1 stops or the unsupported action is excluded in the design; no code |
| E1-2 | a persistent-descriptor counter read is cheap | read-overhead benchmark (open/read/close, pread, lseek+read, parse; idle and 19-process contention; vs prefetch on mapped/unmapped 16 KB–1 MB) | `Tr` mean ≤ 2 µs and p99 ≤ 5 µs under contention; break-even hit rate `2Tr/(Tp+Tr)` < 25 % | `Tr` > 0.2·`Tp` → E1 abandoned |
| E1-3 | the table elides when it should and not otherwise | buffer-rotation micro, *k* ∈ {1, 8, ∞}, with and without `rnr1_mpl_mma` | *k* = ∞ (with `mpl/mma/rnr1`): ≥ 90 % elided; *k* = 1: ≤ 1 % elided and time within 3 % of paper Optimal | < 50 % at *k* = ∞ → the counter is too coarse, E1 limited to tuned settings or abandoned |
| E1-4 | E1 lowers OSU latency/bandwidth of Optimal for reused buffers at 16–64 KB | OSU latency/bandwidth with reuse, 3 reps | closes ≥ 50 % of the gap between paper Optimal and Pin-down; min–max does not overlap paper Optimal | overlap → no claim |
| E1-5 | with `rnr1_mpl_mma`, Graph500 under E1 approaches `pf0` | Graph500 SCALE 24 at 64 ranks, 3 reps | mean within 5 % of `pf0`, range not overlapping paper-settings Optimal | worse than `pf3`/paper Optimal beyond variation → report negative |
| E1-6 | under **paper settings** E1 gives little on Graph500 (flush interval ≈ 50 ms) | same job, hit rate and flush counters | hit rate reported; null result accepted | none (a null result is a result) |
| E1-7 | E1 does not hurt where buffers churn (NPB FT, IS) | NPB class B at 64 ranks | within variation of paper Optimal | slower beyond variation → fault-guard or abandon |
| E1-8 | staleness is rare and counted | audit mode in 2-rank runs; faults and RNR in all runs | stale-skip rate ≤ 1 % of skips; faults and RNR per message not above paper Optimal | > 10 % more faults than paper Optimal → E1 not accepted |
| E1-9 | correctness unchanged | `mpi_rank_map`, OSU data check, NPB verification, Graph500 validation, free/munmap/madvise/mremap stress | all pass, `prefetch_failures = 0` | any failure → stop and report |

### E2
| # | Hypothesis | Measurement | Success | Failure → action |
|---|---|---|---|---|
| E2-1 | sender and receiver always agree on the protocol | unit test U6–U8, failure cases (truncation, non-contiguous, `ANY_SOURCE`, unexpected messages, injected mismatch) | CTS protocol = RTS protocol in all cases; guard never needed in normal runs; data verified | any hang or mismatch → design change before any further test |
| E2-2 (L0, zero code) | a fixed `MV2_INTER_NODE_R3_THRESHOLD` brings Optimal to the lower envelope of Basic and Optimal | OSU latency/bandwidth 16 KB–4 MB for `T ∈ {64K,128K,256K,512K}`, 3 reps | for the best `T`, every size within 3 % of the better of paper-settings Basic/Optimal (or better), data checks pass | no `T` achieves this → report the gap; L1/L2 may still be tested |
| E2-3 (L1) | calibration finds a `T` close to the L0 best, cheaply | calibration time and chosen `T` over ≥ 5 independent job starts, compared with E2-2 | `T` within one size step (factor 2) of the L0 best in ≥ 4/5 starts; time < 1 s | farther or slower → L1 not accepted |
| E2-4 (L2) | online selection converges and its overhead is small | mixed-size loop with scripted phase changes; small-message ping-pong for per-message overhead; flip counter | within 3 % of the best static after convergence; per-message overhead ≤ 150 ns; regret ≤ 2 %; no guard trigger | slower than best static by > 5 %, or the guard triggers → L2 not accepted |
| E2-5 | applications follow the experimental target | Graph500 (32 KB), NPB FT/IS/CG/LU/MG, 3 reps | each workload within variation of the better of Basic/Optimal, or better; paper-Optimal's Graph500 gap (1.40–1.51×) reduced with non-overlapping ranges | any workload worse than both beyond variation → reported, `T` revisited |

### E1 + E2
| # | Hypothesis | Measurement | Success | Failure → action |
|---|---|---|---|---|
| C-1 | with E1 on, the best `T` is lower than or equal to the best `T` without E1 | the L0 sweep repeated on the extension build with E1 on | best `T` (E1 on) ≤ best `T` (E1 off) | higher or unchanged within noise → the interaction is reported as absent |
| C-2 | the combination is not worse than the better single extension | Graph500, NPB (same jobs as E1-5, E1-7, E2-5, additional variant) | within variation of the better of E1-alone and E2-alone | worse beyond variation → interaction bug or conflicting decisions; combination not claimed |
| C-3 | the combination preserves correctness and does not increase faults | all checks; faults and RNR vs E1 alone | pass; faults not above E1 alone | any failure → stop |

## 5c. Minimum experiments for a defensible result
**What "defensible" means here:** a claim for E1 or E2 is made only if (i) all correctness checks pass in the jobs that support it; (ii) there are ≥ 3 repetitions per variant, all shown with min–max; (iii) the extension's range does not overlap the range of **both** paper-settings Optimal **and** the best existing diagnostic variant (otherwise the result is reported as "matches the variant"); (iv) the direction is consistent in **two** independent workloads (one micro-benchmark and one application); (v) the effect exceeds max(5 %, 2 × the baseline's spread); (vi) fault and RNR counters are shown next to every timing. Anything less is reported as inconclusive. Negative results are reported with the same prominence.

| Job | Purpose | Nodes / time (estimate) | Needed for |
|---|---|---|---|
| J0 | regression gate (extension build, all off, A1 pattern) | 2 nodes, ≈ 25 min | everything |
| J1 | E2 L0 sweep, zero code, frozen install (7 variants incl. Pin-down, Basic, Optimal) | 2 nodes, ≈ 45 min | E2-2; possibly before the freeze |
| J2 | E1 probe + read-overhead benchmark | 1 node, ≈ 10 min | E1-1, E1-2 (gate for all E1 code) |
| J3 | E1 micro: buffer rotation, OSU, free/munmap stress, audit | 2 nodes, ≈ 40 min | E1-3, E1-4, E1-8, E1-9 |
| J4 | E2 micro: calibration repeatability, mixed-size, failure cases, overhead | 2 nodes, ≈ 40 min | E2-1, E2-3, E2-4 |
| J5 | Graph500 SCALE 24 at 64 ranks: Pin-down, paper Optimal, best diagnostic, E1 (paper settings), E1 (tuned), best E2, E1+E2 = 7 variants × 3 reps | 4 nodes, ≈ 2.2 h (≈ 6 min per run) | E1-5/6, E2-5, C-2 |
| J6 | NPB class B at 64 ranks (FT, IS, CG, LU, MG × the same 7 variants × 3 reps) | 4 nodes, ≈ 50 min | E1-7, E2-5, C-1/2/3 |
- **Minimum: 7 jobs, ≈ 6.5–7 h of cluster time, queue wait excluded** (J0 and J2 are prerequisites, not results). Only J5/J6 need 4 nodes; the 7-node 128-rank runs (Graph500 SCALE 26, NPB class B at 128) are **optional** and are not needed for a defensible result.
- **If time is short:** J2 first (it can end E1 cheaply); J1 next (it can show that L0 already gives the E2 benefit); then J3/J4, then J5/J6 with only the variants that survived. This ordering lets the early jobs stop work that would not pay off.
- **Not included:** repetitions beyond 3, SCALE 22, 128-rank runs, and any pf4 study.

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
