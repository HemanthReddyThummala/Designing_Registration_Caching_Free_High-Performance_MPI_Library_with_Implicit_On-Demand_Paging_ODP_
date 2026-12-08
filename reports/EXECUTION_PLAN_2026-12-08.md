# Execution plan, 2026-12-08: confirmation, asynchronous prefetch, 128 ranks on 7 nodes, AWP-ODC

_Prepared for the student's review. **Nothing here is submitted.** Every job needs explicit approval, and they run one at a time with no overlap. compute07 is never used (D-038). Paper-settings schemes and named variants stay in separate columns, and nothing replaces an existing result. Job scripts are in `cluster_scripts/` for review. **Revised 2026-12-08 after the student's review:** job 30 acceptance and statistics (Sec. 1), `pf4` placement design (Sec. 2). Still nothing submitted._

## Summary of proposed jobs
| # | Script | Purpose | Nodes | Runs | Est. time | Walltime |
|---|---|---|---|---|---|---|
| 1 | `30_g500_pf0_confirm.pbs` | Graph500 no-prefetch confirmation, same day as Pin-down | compute00–03 | 18 | 60–65 min | 1 h 45 min |
| 2a | (to write after approval) | read-only prefetch diagnostic: driver version, H1 vs H2 | compute00/01 | — | ≈ 5 min | 15 min |
| 2b | (to write after `pf4` is approved and built) | micro-benchmarks `pf1`/`pf3`/`pf4 spare`/`pf4 sibling`/`pf0` | compute00/01 | ≈ 56 | ≈ 14 min | 30 min |
| 3a | `24b_npb128_n7_smoke.pbs` | NPB class A, 128 ranks, correctness | compute00–06 | 24 | 8–12 min | 30 min |
| 3b | `25b_npb128_n7_classB.pbs` | NPB class B, 128 ranks, measurement | compute00–06 | 144 | 40–65 min | 2 h |
| 3c | `26b_g500_s26_n7_calib.pbs` | Graph500 SCALE 26, Pin-down calibration | compute00–06 | 1 | 10–20 min | 45 min |
| 3d | `27b_g500_s26_n7_measure.pbs` | Graph500 SCALE 26, 128 ranks, measurement | compute00–06 | 7 | 1.5–2.5 h | set from 3c (placeholder 3 h) |

**Suggested order:** 1 → 2a → (build `pf4`) → 2b → 3a → 3b → 3c → 3d. Each step is proposed only after the previous one has been checked.

**Cluster time:**
- 4-node or 2-node time: ≈ 1.5 h (jobs 1, 2a, 2b).
- 7-node time: ≈ 3–4.5 h (jobs 3a–3d).
- A 7-node job leaves only compute07 (unusable) free, so it blocks other users while it runs. It waits in the queue until 7 nodes are free and pre-empts nobody.

---

## 1. Graph500 no-prefetch confirmation (job 30)
**Question:** does `optimal_pf0_rnr1_mpl_mma` really reach Pin-down on Graph500 (job 35323: 0.97× / 0.94×, 1 repetition, reference from the day before)?

**Design:**
- Same day, same job, same nodes (compute00–03, 4 × 16 = 64 ranks, exclusive).
- 3 repetitions. Within each repetition the variants run in turn, `pin` → `pin_rnr1_mpl_mma` → `optimal_pf0_rnr1_mpl_mma`, for SCALE 22 then 24. Slow drift over the job therefore affects all variants alike.
- **Variants:**
  - `pin`: the paper-settings reference;
  - `pin_rnr1_mpl_mma`: Pin-down with the same OS/RNR settings, the like-for-like reference for the variant;
  - `optimal_pf0_rnr1_mpl_mma`: the named variant, never called "Optimal" without qualification.
- **Everything else identical to jobs 35303 and 35323:** Graph500 3.0.0 reference BFS, edge factor 16, `MV2_USE_SHMEM_COLL=0`, 16 KB eager limit, same binaries and library build.

**Checks:**
1. Start-up/placement gate:
   - 64 × `hostname` must give exactly 16 ranks on each of compute00–03;
   - 64 × `osu_init` (Pin-down) must start within 180 s;
   - otherwise the job stops before measuring.
2. Every run must report `verification=SUCCESSFUL` (all 64 BFS trees validated; `SKIP_VALIDATION` is never set). A failed run is excluded and reported.
3. Implicit runs must show 64 start-up lines with `prefetch 0`.

**Resources and time:**
- Per-run times from jobs 35303/35323 (start to start): pin 2.0 + 4.9 min, pin tuned 1.8 + 4.7 min, pf0 1.9 + 4.7 min. That is ≈ 20 min per repetition, so ≈ 60–65 min in total.
- Walltime 1 h 45 min. Job 21 showed that our estimates can be low, so the margin is about 60 %.
- Memory per node: < 10 GB of 125 GB.

**Acceptance, in this order (revised 2026-12-08):**
1. **Gate first.** If `gate.txt` does not show both a passed placement check (16 ranks on each of compute00–03) and a passed MPI start-up check, the job has already stopped before measuring. No result is accepted and no conclusion is drawn.
2. **Per run** (`analysis/g500_confirm_stats.py`), a run is accepted only if:
   - its `job_log.txt` line says `exit=0` and `verification=SUCCESSFUL` (Graph500's own validation of every BFS tree);
   - the run file has a BFS result and no "Validation failed" or "No results printed";
   - it has exactly 64 per-rank statistics lines, 16 on each of compute00–03, and none on any other host;
   - the mode matches the variant: `mode=pin` on all 64 ranks for `pin*`, and `zsr=1` with `zsr_pf_mode=0` on all 64 ranks for the no-prefetch variant.
3. A rejected run is listed with its reason. It is never re-run inside the job or silently left out.

**Result reported (revised 2026-12-08), per SCALE:**
- the **three individual BFS mean times** of each variant (r1, r2, r3);
- **mean**, **sample standard deviation** (n − 1) and **min–max**. With n = 3 the SD is only a rough spread indicator; this is stated next to it;
- **paired ratios per repetition**: each ratio uses the variant run and the reference run of the *same* repetition, so drift between repetitions cancels:
  - `optimal_pf0_rnr1_mpl_mma / pin` (paper-settings reference),
  - `optimal_pf0_rnr1_mpl_mma / pin_rnr1_mpl_mma` (like-for-like reference),
  - `pin_rnr1_mpl_mma / pin` (effect of the tuning on Pin-down itself);
- for each ratio, the mean of the three paired ratios and the ratio of the means;
- the faults and invalidations seen.

**Decision rule (unchanged):** the variant counts as "at Pin-down level" against a reference only if its mean lies within that reference's min–max range at **both** SCALEs, and only if all 3 repetitions of every variant were accepted.
- Otherwise the measured ratios are reported as they are.
- The output also says which side of the range a mean falls on, because the rule as written rejects a variant that is **faster** than every Pin-down run. For example, the old 35323 value at SCALE 24 (1.134 s) is below Pin-down's 1.192–1.220. Such a case is reported as "below the range (faster)", never as "at Pin-down level". The rule itself is not changed.

**Confirmations for job 30 (checked in the script and plan, 2026-12-08):**
- **Nodes:** the PBS request names only compute00, compute01, compute02 and compute03 (`host=` in each `select` chunk, `place=scatter:excl`). The gate and every accepted run check that all 64 ranks ran there, 16 per node. compute04–07 are not requested.
- **Order:** the placement and start-up gate run before the first measurement; Graph500's validation runs inside every run; the analysis accepts nothing that fails either.
- **Access:** the job reads only our repository and our MPI install under `/home/student4/BT2024105/`, and writes only to `/home/student4/.pbs_route/output/odp_results/g500conf_<JOBID>/`. No other user's files, jobs or directories are read or touched.
- **Status:** not submitted. No cluster job has been submitted since job 35324.
- **Side benefit:** the gate's start-up check prints MVAPICH2's core binding of all 64 ranks (`MV2_SHOW_CPU_BINDING=1`). That gives the measured 16-per-node core map that the `pf4` placement design (Sec. 2) needs, at no extra cost.

The analysis script was tested on copies of the job 35303/35323 files, including deliberately broken cases: a failed exit code, a rank on compute07, and a failed gate. These were test copies in a scratch folder, not results.

---

## 2. Asynchronous prefetch (full analysis: `ASYNC_PREFETCH_INVESTIGATION.md`)
**Findings so far (desk work, read-only):**
- The paper calls prefetch "an asynchronous verbs-level call … a best effort hint".
- Our `pf1` makes the only available call (`ibv_exp_prefetch_mr`) at the paper's two points and does not wait. **The call site is faithful.**
- The MLNX_OFED **4.5** driver source on the login node queues the prefetch on a kernel worker (`schedule_work`) and returns. **The API is asynchronous by design.**
- Our **compute nodes run 4.3**. There, the call behaves as blocking in our measurements. Two explanations remain:
  - **H1:** 4.3 maps the pages inside the call;
  - **H2:** the worker runs on the caller's own CPU and pre-empts it.
- **Hardware is not the likely cause:** the mapping is CPU/driver work. It is not fully excluded.
- **Weakness found in our `pf3` variant:** in application runs, MVAPICH2 binds each rank to one core. The helper thread inherits that binding, so it shares the rank's core. This may explain `pf3`'s 1.24–1.27× on Graph500 (hypothesis).

**Plan (each step needs approval):**
1. **2a — diagnostic job** (≈ 5 min):
   - `ofed_info` and the module symbols on a compute node;
   - extended `verbs_pingpong -t prefetch` recording wall time vs thread CPU time, involuntary context switches, and when `num_prefetch_pages` changes.
   - This separates H1 from H2. Read-only.
2. **Code:** new named variant `pf4`, default off. **Not implemented until the placement design below is approved** (revised 2026-12-08; full design: `ASYNC_PREFETCH_INVESTIGATION.md` Sec. 8).
   - It uses the paper's prefetch points; the MPI thread only enqueues.
   - The queue is bounded, with drops counted.
   - `pf1` is not touched.
   - **One helper thread per MPI rank, not per node.** The prefetch verb acts on the calling process's own memory registration and address space, so a thread in another process cannot prefetch for a rank.
   - **Two explicit placement modes, nothing automatic:**
     - **`spare`:** the helpers of all ranks on a socket share the unused physical cores of that socket, from a CPU list written by the job script from the measured core map;
     - **`sibling`:** each helper runs on the unused second hardware thread of its own rank's core.
   - **Fail-closed:** if the binding cannot be set or read back as intended, the run aborts. There is no silent fallback.
   - **Capacity check:** from jobs 35303/35323, each rank needs about 0.5 of a core for prefetch work during BFS, so about 8–9 cores per node at 16 ranks and 9–11 at 18–19 ranks. Unused physical cores: 19 (micro-benchmark, 1 rank per node), 4 (16 per node), 1–2 (18–19 per node).
   - **Therefore:**
     - `spare` is sound only for the 1-rank-per-node micro-benchmarks;
     - for applications only `sibling` has enough capacity, and it shares the rank's core (a labelled confound);
     - `pf4` is **not** proposed for the 128-rank runs.
3. **2b — micro-benchmarks** (≈ 12 min, compute00/01):
   - `pin`, `optimal` (`pf1`), `optimal_pf3`, `optimal_pf4`, `optimal_pf0`, with and without `rnr1_mpl_mma`, with timing on;
   - data check first; 2 repetitions.
   - In 2b, `pf4` runs in both modes: `spare` (helper on an idle physical core of the rank's socket) and `sibling`. Comparing them measures the cost of sharing the core.
4. **Graph500 with `pf4`:** only if 2b shows a clear gain, as a separate later proposal, in `sibling` mode at 64 ranks (16 per node).
   - Its best possible result is about the no-prefetch variant's time, because `pf0` already reaches Pin-down level. Its value is faithfulness to the paper's asynchronous design, not speed.

**Labelling:** `pf4` is "our realisation of the paper's asynchronous call (helper thread on a spare CPU)". It uses CPU capacity that is reported. It is a variant; the paper-settings Optimal (`pf1`) stays the reproduction result.

---

## 3. 128 processes on 7 nodes (compute00–06)
### 3.1 Placement (D-040)
| Node | Ranks | Socket split (expected, recorded by the gate) | Idle physical cores |
|---|---|---|---|
| compute00 | 19 (ranks 0–18) | 10 + 9 | 1 |
| compute01 | 19 (ranks 19–37) | 10 + 9 | 1 |
| compute02 | 18 (ranks 38–55) | 10 + 8 or 9 + 9 | 2 |
| compute03 | 18 (ranks 56–73) | same | 2 |
| compute04 | 18 (ranks 74–91) | same | 2 |
| compute05 | 18 (ranks 92–109) | same | 2 |
| compute06 | 18 (ranks 110–127) | same | 2 |

- **PBS request:**
  - `select=1:ncpus=20:mpiprocs=19:host=compute00+1:ncpus=20:mpiprocs=19:host=compute01+1:ncpus=20:mpiprocs=18:host=compute02+…+…:host=compute06`;
  - `place=scatter:excl`.
- **Launch:** hydra `mpiexec -launcher pbs -n 128` with **no `-ppn`**, so ranks are placed in blocks exactly as `PBS_NODEFILE` lists them. `lib_npb_run.sh` now allows `PPN=""` for this; existing scripts are unchanged.
- **Core binding:** MVAPICH2's default, as in all our earlier multi-rank runs. The exact core map is recorded by `MV2_SHOW_CPU_BINDING=1` in the gate.
- **Hyper-threads are not used:** 1 rank per physical core, at most 19 of 20 cores busy.
- **Each node:** 2 × Xeon E5-2630 v4 (10 cores each, 2.2 GHz), 125 GB, one Connect-IB HCA.

### 3.2 Effect of the changed process density (documented, not corrected)
| Aspect | 64-rank runs (4 × 16) | 128 on 7 nodes (18–19 per node) | Consequence |
|---|---|---|---|
| Busy cores per node | 16 of 20 | 18–19 of 20 | less room for OS work, including the kernel's ODP fault and prefetch workers. This may penalise the implicit schemes slightly more than Pin-down |
| Memory bandwidth per rank | 1/16 of the node | 1/18–1/19 (≈ 11–16 % less) | longer absolute compute times; ratios are less affected |
| Ranks sharing one HCA | 16 | 18–19 | more concurrent QPs and faults per HCA. Optimal's second QP set: one extra QP per off-node peer, ≤ 19 × 109 ≈ 2 100 extra QPs per node (≈ 4 200 with MVAPICH2's own), within Connect-IB limits |
| Load balance | even | compute00/01 carry 19, the others 18 | slight imbalance, identical for every scheme |
| On-node peers per rank | 15 of 63 | 17–18 of 127 | a larger share of traffic leaves the node |
| Paper | 128 processes on a 16-node, 28-core cluster; placement **not stated** | — | absolute times are never compared; only ratios to Pin-down from the same job |

All schemes run with the same placement in the same job, so the **ratios to Pin-down** remain a valid comparison. Absolute times are not compared with our 64-rank runs or with the paper.

### 3.3 Validation in every 7-node job
1. **Start-up/placement gate** (new in `lib_npb_run.sh`, `PLACEMENT_EXPECT`):
   - 128 × `hostname` must give exactly `compute00:19 compute01:19 compute02:18 … compute06:18`;
   - then 128 × `osu_init` (Pin-down) must finish within 180 s.
   - Otherwise the job **stops before any measurement**, so a hang wastes at most ~6 min of cluster time, unlike job 35312.
   - This also re-checks compute05 and compute06 at full load: compute06 has only passed a 2-rank check so far, and compute05 last ran our MPI in job 35263.
2. **NPB:** `Verification = SUCCESSFUL` per run. **Graph500:** built-in validation of all 64 BFS trees per run.
3. **Implicit runs:** 128 start-up lines each, with the expected ZSR settings.
4. **Any failure:** the job is not resubmitted. It is diagnosed and reported (standing rule).

### 3.4 NPB class B at 128 ranks
| Job | Content | Runs | Est. time | Walltime |
|---|---|---|---|---|
| 24b smoke | class A, CG EP FT IS LU MG × `pin explicit basic optimal`, 1 rep | 24 | 8–12 min | 30 min |
| 25b measurement | class B, CG EP FT IS MG LU × 8 variants × 3 reps | 144 | 40–65 min | 2 h |

- **25b variants:**
  - the 7 of job 35302: `pin explicit basic optimal pin_rnr1_mpl_mma basic_rnr1_mpl_mma optimal_pf3_rnr1_mpl_mma`;
  - plus `optimal_pf0_rnr1_mpl_mma`.
- **Estimate basis:** job 35302 ran the same set at 64 ranks (126 runs) in 41 min. At 128 ranks the work per rank halves and communication grows.
- **SP is not run:** it needs a square process count, and the paper has no SP value at 128 either.
- **Memory:** class B ≤ 1 GB per rank, ≤ 19 GB per node.
- **Paper comparison:**
  - LU has exact paper values at 128 processes: Pin-down 12.59 s, Explicit 12.6 s, Basic 87.79 s, Optimal 12.59 s. So Basic/Pin = 6.97 and Optimal/Pin = 1.00 are compared as ratios.
  - The other benchmarks are compared from the paper's figure, as ratios to Pin-down only.

### 3.5 Graph500 SCALE 26 at 128 ranks (the paper's size and process count)
| Job | Content | Runs | Est. time | Walltime |
|---|---|---|---|---|
| 26b calibration | `pin`, 1 run | 1 | 10–20 min | 45 min |
| 27b measurement | `pin explicit basic optimal` + `pin_rnr1_mpl_mma basic_rnr1_mpl_mma optimal_pf0_rnr1_mpl_mma`, 1 rep | 7 | 1.5–2.5 h | from 26b (placeholder 3 h) |

- **Memory:** ≈ 40–50 GB in total (estimate, `EXECUTION_PLANS_128_256.md` §2.2), so ≈ 6–7 GB per node on 7 nodes. Each node has 125 GB.
- **Run-time estimate:**
  - At 64 ranks, Pin-down took 2.0 min at SCALE 22 and 4.9 min at SCALE 24, i.e. ×2.5 per 2 SCALEs. So SCALE 26 would take ≈ 12–20 min at 64 ranks, and ≈ 8–15 min at 128.
  - Implicit schemes took 1.2–1.5× longer BFS and ≈ 2.5× longer graph construction (job 35303), so ≈ 12–25 min per run.
  - The 27b walltime is set to 1.5× the sum predicted from 26b's measured time.
- **One repetition:** the spread between repetitions was ≤ 5 % at SCALE 22/24. A second repetition can follow if a result is borderline.
- **256 processes:** still not feasible (160 cores, 140 usable without compute07). Fig. 12b stays **BL**.

---

## 4. AWP-ODC: final recommendation
**Recommendation:**
- **Document the paper's original AWP-ODC build as unavailable**: no version or source is given, and the official distribution page cannot be read.
- **Do not run a substitute as a claimed reproduction of the AWP result.**
- **Optionally**, after jobs 1–3, make a **time-boxed** attempt with SCEC **AWP-ODC-SGT**, clearly labelled as a substitute from the same code family. Keep the existing AWP-ODC-OS smoke result only as a functional check.

**Why AWP-ODC-SGT is worth a time-boxed attempt:**
- It is the only verifiable public candidate that matches **both** concrete parameters the paper gives:
  - the 3-D process grid **8 × 4 × 4** at 128 ranks;
  - the problem size **512³**.
- It is the original Fortran CPU code family, from an official repository, under BSD-3.
- AWP-ODC-OS (our working substitute) has only a 2-D decomposition, so it cannot run the 8 × 4 × 4 grid at all.
- Our MVAPICH2 build has Fortran bindings (`mpif90`; `--enable-fortran=all`), and gfortran 4.8.5 is installed.

**Why a time box and not an open-ended port:**
- The build files target Cray `ftn`.
- The sample input is for strain-Green-tensor output, not a forward run. We would have to create a forward-mode `IN3D` file, a homogeneous medium and a point source ourselves.
- Even when it runs, it is **not proven** to be the paper's build. The result can only ever be "AWP-ODC-SGT (SCEC cybershake-core, commit X), substitute".

**Proposed time box (each step needs approval):**
1. Download the pinned commit to `/home/student4/BT2024105` (SHA-256 recorded).
2. Build with gfortran and our `mpif90`. **Stop if** it needs more than small, documented build-file changes.
3. Run a 2-node forward-mode smoke test. Correctness: receiver output byte-identical across the four schemes and non-zero.
4. Then a 128-rank 8 × 4 × 4, 512³ run on compute00–06 (18–19 ranks per node), as a separate approval.

- If step 2 or 3 fails within about one working day, AWP stays documented as "original unavailable; substitute not completed".
- **Under all outcomes**, Fig. 12's AWP entry is never labelled "AWP-ODC reproduced".

## 5. Not proposed
- 256 processes (160 cores).
- Any job on compute07, until a new start-up check passes after an administrator fix.
- Changes to kernel settings (NUMA balancing, THP, workqueue CPU masks). These are not allowed. `pf4` works within our own processes only.
