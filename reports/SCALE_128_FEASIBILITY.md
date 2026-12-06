# 128-process experiments (paper Fig. 12a / Fig. 13a) — feasibility on the NHPC cluster

_Prepared 2026-12-06. Nothing described here has been submitted; every job below needs the student's approval._

## 1. Paper vs what we have run
- **Paper Fig. 12a / 13a:** 128 processes on 16 nodes.
  - NPB class B: CG, EP, FT, IS, MG, LU. SP was missing at 128 because it needs a square process count.
  - AWP-ODC: 512³, 8 × 4 × 4 grid.
  - Graph500: SCALE 26, edge factor 16.
- **Fig. 12b:** 256 processes. **Blocked:** the cluster has 160 cores.
- **Our NPB class B (job 35302):** 64 ranks, 4 nodes × 16.

## 2. Cluster resources (checked 2026-12-06 with `pbsnodes`)
- **Nodes:** 8 (compute00–07), each with 20 physical cores (2 × Xeon E5-2630 v4) and 125 GB of memory. Total: **160 cores**.
- **PBS cpu counts:** compute00/05/07 report 40 cpus (hyper-threads) and the others 20. So jobs request `select=N:ncpus=20:mpiprocs=20` with `place=scatter:excl` (D-034).
- **Network:** one Connect-IB HCA per node, all on the same switch.

## 3. NPB class B at 128 ranks — feasible
| item | assessment |
|---|---|
| Placement | 8 nodes × 16 ranks = 128. **Same density per node as our 64-rank runs** (16 of 20 cores), so the only change is twice as many nodes and more inter-node traffic. |
| Binaries | NPB 3.4.2 MPI binaries are built per class only (`cg.B.x`, …); the process count is a run-time choice. No rebuild needed. |
| Process-count rules | CG, FT, IS, MG, LU need a power of two → 128 is valid. EP accepts any count. SP/BT need a square (121 = 11² possible, but SP is not in the paper's 128-process figure and BT not at all) → not planned. |
| Memory | class B is small (≤ ~1 GB per rank). Pin-down pinned memory reaches ~73 MB per rank (FT, job 35302) → ~1.2 GB per node. |
| Connections | MVAPICH2 opens RC connections on demand: ≤ 127 per rank, plus ≤ 127 for the Optimal second QP set → ≤ ~4 100 QPs per node. Connect-IB supports far more. |
| Duration | job 35302 (64 ranks, 7 variants × 6 benchmarks × 3 reps = 126 runs) took **41 min**. At 128 ranks the compute per rank halves and communication grows. Estimate 30–50 min; walltime 1 h 30 min. |
| Untested | we have never run on all 8 nodes at once. compute04–07 have only run 4-node jobs. |
| Cost to others | the job needs **the whole cluster**, exclusively, for its run time. PBS starts it only when all 8 nodes are free, so it never pre-empts anyone, but it blocks other users while it runs. |

**Proposed plan (two jobs, each needing approval):**
1. **Smoke test (correctness gate)**, ~10 min, 8 nodes:
   - class A at 128 ranks, the 4 paper schemes, 1 repetition, all 8 benchmarks that accept 128 (CG, EP, FT, IS, LU, MG);
   - plus a 2-process `mpi_odp_check` on each node pair, which shows that every node's HCA works with all modes.
2. **Measurement**, only if every smoke run verifies; ~30–50 min, 8 nodes:
   - class B, CG/EP/FT/IS/MG/LU, 128 ranks;
   - the same 7 variants as job 35302, 3 repetitions.
   - This gives the direct analogue of paper Fig. 12a (NPB part) and Fig. 13a. The paper's LU numbers at 128 are explicit: Pin-down 12.59 s, Explicit-ODP 12.6 s, Basic 87.79 s, Optimal 12.59 s.

## 4. Graph500 at 128 ranks
- **Placement and memory:** 128 ranks are feasible (8 × 16). SCALE 26 needs about 2^26 × 16 ≈ 1.07 × 10⁹ edges ≈ 17 GB as an edge list, plus the CSR graph and validation buffers: tens of GB spread over 8 × 125 GB, which fits.
- **Time is the limit.** Every BFS (64 roots) is validated by the reference code, and that validation dominates the run time. Measured with 64 ranks in job 35303: see §6.

## 5. AWP-ODC at 128 processes — not feasible as in the paper
- **Decomposition:** the paper's 8 × 4 × 4 is 3-D. The open AWP-ODC-OS CPU code splits only in x and y (2-D). In our tests only square pX = pY works (8 × 4 and 2 × 1 crash, job 35273), and 128 is not a square.
- **Threads:** the code needs ≥ 2 OpenMP threads per rank, because thread 0 only manages (D-036). 128 ranks × 2 threads = 256 > 160 cores, so the node would be oversubscribed and the timings invalid.
- **Largest meaningful run:** 64 ranks (8 × 8) × 2 threads = 128 cores on 8 nodes; 81 ranks (9 × 9) would need 162 cores. That run could use the paper's 512³ input. **It would still be a substitute workload** (see `JOB22_AWP_BRIEF.md`), not the paper's AWP-ODC run.

## 6. Graph500 timing (job 35303, 64 ranks) and SCALE-26 estimate
**Measured.** Job 35303, Pin-down, 64 ranks; wall time per run including graph generation, construction, 64 BFS and validation:

| SCALE | wall time per run | mean BFS time | harmonic-mean TEPS |
|---|---|---|---|
| 22 | 2.0 min | 0.54 s | 1.25 × 10⁸ |
| 24 | 4.9 min | 1.19 s | 2.25 × 10⁸ |

**SCALE-26 estimate.**
- Going from SCALE 22 to 24 multiplied the run time by 2.5 for 4× the edges.
- Extrapolating gives **≈ 12–20 min per run at SCALE 26** for Pin-down at 64 ranks. The implicit schemes are slower (1.4–1.9× BFS time in the smoke test 35269).
- At 128 ranks per-rank work halves but communication grows. Assume a similar order.

| plan | runs | estimated time |
|---|---|---|
| 4 paper schemes × 1 repetition | 4 | ≈ 1–1.5 h, whole cluster |
| 7 variants × 3 repetitions | 21 | ≈ 6–8 h, whole cluster (not reasonable on a shared cluster) |

**Recommendation.** If the paper's SCALE 26 is wanted, run one 128-rank job with the 4 paper schemes, 1 repetition, and SCALE 26 only, with a 2 h limit. It would follow a successful 128-rank NPB smoke test. Approval required.

**Effect on job 35303 itself.**
- One repetition of 7 variants × SCALE 22 + 24 takes ≈ 60–70 min, so the 2 h limit ends the job during repetition 2. The earlier estimate of ~60 min for the whole job was wrong.
- Repetitions are the outer loop, so repetition 1 is complete for every variant. Repetition 2 is complete for the variants that finished before the limit.
