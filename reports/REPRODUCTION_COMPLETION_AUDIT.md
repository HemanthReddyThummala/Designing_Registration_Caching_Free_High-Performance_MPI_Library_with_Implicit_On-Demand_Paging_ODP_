# Reproduction completion audit (2026-12-09)

_Prepared at the student's request (Part 1 of the reproduction-plus-extensions plan, D-044). No job was submitted and no code was changed for this audit._

**Checked against:**
- `reports/PAPER_AUDIT_CHECKLIST.md`, `reports/FINAL_TECHNICAL_REPORT.md`, every `reports/JOB_*.md`, `DECISIONS.md` (D-001 … D-043);
- the raw result folders in `results/`, which were listed, and job 35259's raw files, which were re-read for Sec. 4 of the extension review.

Status legend (as in the checklist): **R** reproduced · **MM** measured, differs from the paper (cause measured) · **BL** blocked by a verified limitation · **IM** implemented, not adequately measured.

## 1. Completion criterion

The reproduction is **complete and can be frozen** when all of the following hold. Running most experiments is not enough.

1. **Every evaluation item of the paper has a final status:** Tables I–II, Figs. 3–13, and the Sec. V-C fault-count claim.
   - **R:** a validated measurement exists.
   - **MM:** a validated measurement exists, **and** a measured cause.
   - **BL:** a cited, verified limitation exists.
   - **No item may stay IM.**
2. **Paper settings first:** every figure has a paper-settings result for each of the four schemes. Named variants are reported beside it, never in its place.
3. **Paper scale where the hardware allows it:** Fig. 12a runs at **128 processes**, which is possible on the 7 usable nodes (D-040). Fig. 12b at 256 processes is BL (160 cores, 140 usable).
4. **Correctness:**
   - every reported run has passed its data check (MPI micro-benchmarks), NPB verification, or Graph500 validation;
   - every failure is listed, not hidden.
5. **Repetitions:**
   - micro-benchmarks: ≥ 3 repetitions;
   - NPB: ≥ 3;
   - Graph500: ≥ 2 at SCALE 22/24 and ≥ 1 at SCALE 26 (each run is already 64 BFS iterations; the D-040 plan states this);
   - min–max reported, per the rule agreed in D-041.
6. **One frozen build:** the final paper-settings Fig. 11 numbers come from the validated install that will be tagged (`mpi_work/install`, patch 0001 at the tagged commit), so that the extension work has one unambiguous baseline.
7. **The final report agrees with the evidence:**
   - Secs. 7.5, 7.6, 8 and 10 are finished, with no "awaiting approval" text left;
   - the four status documents agree;
   - raw results are preserved on the cluster and on the laptop.

## 2. Checklist

### 2.1 Completed reproduction work (evidence checked)

| Area | Paper | Evidence | Status |
|---|---|---|---|
| Verbs: page-fault pages (Fig. 5), first-iteration cost and RNR (Figs. 4a, 6), bandwidth dip (Fig. 4b), fault/invalidation flow (Fig. 3) | Sec. III | Job 34026 (`results/verbs_34026`, report), job 33090 | R (qualitative, different hardware) |
| Table I: implicit key rejects remote access; send/recv work | Sec. III | D-028, jobs 35251/35252 | R |
| Four schemes in MVAPICH2 2.3.7 (Figs. 7–10, Table II); Optimal without FIN (Fig. 10b) | Sec. IV | patch 0001; D-027, D-034; job 35262 | R (algorithm) |
| MPI correctness: data check 1 B – 4 MB for all schemes and variants | — | jobs 35252, 35259, 35262, 35324 (every run PASS) | R |
| No registration cache; 1 registration per process; 0 MB pinned under implicit ODP | Sec. IV, Fig. 13 | job 35252 (micro), job 35302 (applications) | R |
| Fig. 11, eager range ≤ 16 KB equal | Sec. V-B | jobs 35252, 35259 (0.97–1.00×) | R |
| Fig. 11, rendezvous range, paper settings | Sec. V-B | jobs 35252, 35259, 35262: Optimal 1.33–2.25× latency, Basic 1.08–1.49× | MM, cause measured: blocking prefetch, D-039 / job 35368; invalidations, job 34029; RNR, job 35253 |
| Fewer faults with Optimal than Basic (Sec. V-C) | Sec. V-C | job 35253 (6 402 vs 719 faults) | R (micro) |
| Fig. 12a NPB, class A and B, **64 ranks** | Sec. V-D | jobs 35263/35271 (152/152 verified), 35302 (126/126, 3 reps) | MM paper settings (explained); variants near Pin-down |
| Fig. 12a Graph500, SCALE 22/24, **64 ranks** | Sec. V-D | job 35303 (31 validated runs, ≥ 2 reps per variant), confirmation 35357 (18/18, 3 reps) | MM Optimal (explained: ≈ 666 k 32 KB zero-copy messages per process) |
| Fig. 13 application pinned memory | Sec. V-E | job 35302 | R Pin-down vs implicit; MM Explicit (MVAPICH2 pins its buffer pools) |
| Prefetch cost and mechanism | Sec. IV-C | jobs 35262, 35324, 35368: the 4.3 driver queues work that runs on the caller's CPU | **Explained** (BL for "asynchronous best-effort hint" on this platform) |
| Fig. 12b (256 processes) | Sec. V-D | 160 cores, compute07 unusable (D-038) | BL |

### 2.2 Reproduction work still required (essential)

| # | Item | Why necessary | Paper | Evidence needed to close | Effort, resources |
|---|---|---|---|---|---|
| **A1** — **Fig. 11a latency and Fig. 11b bandwidth: ✅ done**, job 35390 (2026-12-09, D-046, `reports/JOB_35390_FIG11_BASELINE.md`). **Bidirectional bandwidth: not measured, and not required** — the paper's Fig. 11 is uni-directional latency and bandwidth only (D-049, `reports/A1_BIBW_AND_AWP_DECISIONS.md`) | **Frozen-build Fig. 11 baseline**: OSU latency, bandwidth and bidirectional bandwidth, 4 schemes, paper settings only, 3 reps, data check first | The current Fig. 11 numbers are spread over jobs 35252/35259/35262, built at different patch states (FIN and no-FIN, 2–3 reps). The extensions need one baseline from the tagged build | Fig. 11a/b | Job report with 3 reps per scheme and size (min–max), all data checks PASS, build commit and library date recorded | ≈ 20–25 min, compute00 + compute01. Script: a reduced copy of job 11 (no new code) |
| **A1-bibw** ✅ closed (D-049): **not part of the paper, not measured.** Was: OSU bidirectional bandwidth, 4 schemes, paper settings. Listed in this row's original A1 scope but not in the approved A1 plan or job 35390 | Not a panel of Fig. 11 (11a = latency, 11b = bandwidth); was meant as supporting evidence | — | A separate approved run on the same validated build | ≈ 5 min, compute00 + compute01; needs approval |
| **A2** | **NPB class A at 128 ranks, start-up gate** — redefined 2026-12-09 (D-047) as a 128-rank start-up and correctness smoke test: `34_npb128_startup.pbs`, plan `reports/A2_NPB128_STARTUP_PLAN.md`, **prepared, binding checks revised (D-048), not submitted** (24b superseded) | Proves compute00–06 can start 128 ranks with all schemes before the long job. compute05/06 not checked at full load | Fig. 12a (scale) | Placement gate passed; 24/24 verified | 8–12 min, 7 nodes (prepared, D-040) |
| **A3** | **NPB class B at 128 ranks** — reduced (D-049): four paper schemes, 72 runs, script `35_npb128_classB.pbs`, plan `reports/A3_NPB128_CLASSB_PLAN.md`, **prepared, not submitted** (25b superseded) | Fig. 12a is at 128 processes; LU has exact paper values (Pin 12.59 s, Basic 87.79 s, Optimal 12.59 s) to compare as ratios | Fig. 12a | 144/144 verified, 3 reps, ratios to Pin-down, paper settings and variants in separate columns | 40–65 min, 7 nodes (prepared) |
| **A4** | **Graph500 SCALE 26 at 128 ranks** (26b calibration, then 27b) | The paper's problem size and process count. At present only SCALE 22/24 at 64 ranks exist | Fig. 12a | Pin-down calibration time, then 7 validated runs (4 schemes + 3 variants); walltime set from 26b | 26b 10–20 min, 27b 1.5–2.5 h, 7 nodes (prepared) |
| **A5** ✅ **AWP-ODC blocked** (D-049, `reports/A1_BIBW_AND_AWP_DECISIONS.md`) — |  **AWP-ODC decision recorded** | Fig. 12a has an AWP entry. The paper's build is unavailable (no version or source). We need a final, cited status, not an open item | Fig. 12a | D-entry plus final-report text: "original unavailable (BL); AWP-ODC-OS smoke = functional check only". This needs no job | 1 h of writing |
| **A6** | **Final reproduction report and documents** | Criterion 7 | all | Secs. 7.5, 7.6, 8 and 10 final; checklist without IM; Appendix A job table complete | 1–2 days of writing, no cluster |

**Cluster total for A1–A4:** ≈ 25 min on 2 nodes + ≈ 3–4.5 h on 7 nodes. Each job needs separate approval and runs alone.
- The 7-node jobs occupy every usable node, so they wait for a free cluster.
- Every 7-node job has a start-up gate that stops it within about 6 min on a hang (D-040).

### 2.3 Optional investigations (must not block the freeze)

| Item | Status | Why optional |
|---|---|---|
| **Job 32 / pf4 micro-benchmark (failed 35379)** | stopped by a script pattern defect; compute01 has no SMT (D-043) | `pf4` is not the paper's design. The paper's prefetch behaviour is already explained (job 35368). It belongs to the extension part (Sec. 2 of `EXTENSION_RESEARCH_ROADMAP.md`) |
| **AWP-ODC-SGT time-boxed port** | proposed (`JOB22_AWP_BRIEF.md` §7) | Even if it succeeds, it remains a substitute and can never close AWP as "reproduced" |
| **AWP-ODC-OS measurement (job 22, 3 reps at 360³)** | prepared | Substitute code; the smoke run already shows function and pinned memory |
| **Residual 16–64 KB Optimal gap** (1.12–1.20×, unexplained) | open, job 35324 | Already documented as unexplained; it is not one of the paper's own claims |
| **Graph500 SCALE 24 3rd repetition** (35303 ran out of walltime) | 2 reps per variant exist; pf0 vs Pin-down has 3 (35357) | Repetition spread ≤ 5 %; noted as a threat to validity |
| **Explicit-ODP as in SC16** (only user buffers registered) | MM, explained | The SC16 design is not public |
| **Optimal/Basic at 128 ranks with `pf3`** | — | Named variant; not needed for the paper comparison |

### 2.4 Things to fix in the record before freezing (no job)
1. **`pf4` code on `master`.** Patch `0002`, `mpi_pairs_check.c`, job script 32 and `pfbench_analyze.py` were committed to `master` under the student's earlier approvals (D-042). Under the new rule (extension code only on the extension branch), they should leave `master` before the tag, with a normal commit, not a history rewrite, and be re-added on the extension branch. **The student must decide this** (roadmap Phase B).
2. **Branch name.** The repository's main branch is called **`master`**, not `main`. The plan treats `master` as "main". Renaming it is possible but changes the remote, so only on request.
3. **Named variants in patch 0001.** These are `pf0`, `pf2`, `pf3`, `rnr1`, `mpl`, `mma`, `fin` and `zl`.
   - They were used to **explain** the MM results (D-033), and they are default-off.
   - They stay in the baseline as **diagnostic variants of the reproduction**, clearly labelled. They are not extensions, and they are not the paper's design.
   - Every extension result will be compared with both the paper-settings scheme **and** the best of these variants, so no improvement is claimed that the variants already gave.

## 3. What remains before the freeze (short)
1. **Jobs (each needs approval):**
   - A1: frozen-build Fig. 11 baseline, 2 nodes, ≈ 25 min;
   - A2 → A3: NPB at 128 ranks, 7 nodes, ≈ 1–1.3 h;
   - A4: Graph500 SCALE 26 at 128 ranks, 7 nodes, ≈ 2–3 h.
2. **Decisions and writing:** A5 (AWP status), A6 (final report), and the two record fixes of Sec. 2.4.
3. **Then Phase B:** freeze tag `reproduction-baseline-v1` on `master` (roadmap Sec. 5).
