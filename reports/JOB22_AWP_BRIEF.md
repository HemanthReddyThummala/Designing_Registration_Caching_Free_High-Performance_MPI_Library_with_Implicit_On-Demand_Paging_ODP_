# Job 22 (AWP-ODC) — technical brief for approval

_Prepared 2026-12-06. Job 22 (`cluster_scripts/22_awp_measure.pbs`) is **not submitted**; it waits for the student's approval._

## 1. What Job 22 runs and measures
- **Application:** an earthquake simulation, **AWP-ODC-OS**, CPU version (`pmcl3d`). AWP-ODC stands for *Anelastic Wave Propagation*, by Olsen, Day and Cui. It solves the 3-D elastic wave equation on a regular grid with a 4th-order finite-difference stencil.
- **Communication:** each time step, every rank exchanges ghost-cell slabs with its 4 neighbours. The calls are `MPI_Irecv` / `MPI_Isend` / `MPI_Waitall` in `src/data/Mesh.cpp`. This is the **non-blocking point-to-point** pattern the paper describes ("It mainly uses non-blocking MPI primitives").
  - Each slab is a few tens to a few hundred KB.
  - That size goes through the rendezvous path, where Pin-down, Explicit-ODP, Basic and Optimal differ.
- **Purpose:** the program is used only as an MPI workload, to compare the four registration schemes (paper Fig. 12) and their pinned memory (Fig. 13). We do not study its seismology.
- **Configuration:**

  | parameter | value |
  |---|---|
  | grid | 360 × 360 × 360 |
  | ranks | 36 on 4 whole nodes (9 per node), 2-D 6 × 6 decomposition |
  | threads | 2 OpenMP threads per rank (thread 0 manages, thread 1 computes) |
  | run | 100 time steps; explosive point source; homogeneous medium |
  | repetitions | 3 |

- **Variants:** pin, explicit, basic, optimal, and the tuned variants pin / basic / optimal_pf3 with `rnr1_mpl_mma` (all defined in the final report, Sec. 3.3).

## 2. Is it the paper's AWP-ODC?
**No. It is a related open-source code, not the same program or input.**

| | Paper | Job 22 |
|---|---|---|
| Code | "AWP-ODC" (no version, no citation, no link given) | AWP-ODC-OS, `develop` branch, commit 436cc94 (2018-05-29), CPU kernels |
| Decomposition | 3-D, 8 × 4 × 4 (128 procs), 8 × 8 × 4 (256 procs) | 2-D, pX × pY. This code has no z-split. Only square grids run here: 8 × 4 and 2 × 1 crash with a segfault (job 35273). |
| Problem size | 512³ | 360³ (fits 36 ranks; 512³ would need ~1.9× the memory and time) |
| Processes | 128, 256 | 36 ranks × 2 threads |
| Input | not stated | no velocity-model file: a homogeneous medium built in, plus one point source |

- The paper's version was most likely the CPU AWP-ODC used by SCEC and SDSC around 2010–2017. That one has 3-D decomposition, and we found no public release of it.
- AWP-ODC-OS comes from the same group (HPGeoC, Univ. of California San Diego) and descends from that code. Its `AUTHORS` file says the GPU code's "numerical algorithm is based on the work related to the CPU-based AWP-ODC".
- **We will report it as "AWP-ODC-OS (CPU, develop) — substitute workload".** A successful run does **not** count as reproducing the paper's AWP-ODC result. At most it gives a qualitative comparison of how the schemes rank against each other.

## 3. Source and verifiability
- **Public:** https://github.com/HPGeoC/awp-odc-os, BSD-2-Clause licence (Regents of the University of California).
- **Exact version:** tarball of commit `436cc9478a2bdba1941b869c679d77999b411611`, downloaded by `mpi/build_awp.sh`.
- **Integrity:** SHA-256 `e18efe04b9201c142addb47a8044a37808b47bd0d4b1c26f4067d9e8336f8920`. It was recorded at the first download, and the build script checks it on every build.
- **Why `develop`:** the `master` branch is GPU-only (CUDA). The CPU code exists only on `develop`.
- **Modifications:** none to the source. We compile exactly the file list and flags of its own SCons build for `kernels=vanilla parallel=mpi+omp`, since SCons is not installed on the cluster.

## 4. Measurements and comparison with the paper
- **Correctness first, for every run:**
  - exit code 0;
  - "Final time per timestep" printed;
  - rank 0's velocity record (`CHKP`) is non-zero and byte-identical (md5) to the Pin-down run.
  - Runs that fail this are not used for timing.
  - The smoke job 35274 passed this for all four schemes at 240³.
- **Metrics:**
  - time per time step;
  - MPI time;
  - MPI-pinned memory summed over ranks, plus kernel VmPin (Fig. 13);
  - HCA page faults and invalidations.
- **Comparison with the paper:** only *relative* results, each scheme as a ratio to Pin-down in the same job.
  - The paper says Optimal ≈ Pin-down ≈ Explicit, and Optimal is 11–12× faster than Basic (512³, 64/128 processes).
  - We will state whether our ranking and ratios agree, and label the result as obtained with a substitute workload of different size and decomposition.
  - Absolute times are **not** comparable (different code version, grid, process count and hardware).

## 5. Build and runtime requirements
- **Build** (already done, 2026-12-05):
  - C++11 compiler (system gcc 4.8.5) with OpenMP;
  - our ODP-patched MVAPICH2 (`mpicxx`);
  - flags `-O3 -march=native -fopenmp -DAWP_USE_MPI -DALIGNMENT=64`;
  - binary `/home/student4/BT2024105/mpi_work/awp/bin/pmcl3d`.
- **Runtime settings:**
  - `OMP_NUM_THREADS=2`;
  - `MV2_ENABLE_AFFINITY=0`. With affinity on, MVAPICH2 grants only `MPI_THREAD_SINGLE` to this multi-threaded code (D-036).
  - Every rank opens `input/media.<rank>` even for the built-in homogeneous medium, so the runner creates sparse empty files per run directory. They use no real disk space and are deleted after the run.
  - Core dumps are off.
- **Resources:**

  | item | amount |
  |---|---|
  | nodes | 4 whole nodes (`select=4:ncpus=20`, exclusive) |
  | memory | under 1 GB per rank (estimate: 360³ / 36 ≈ 1.3 M cells × a few tens of single-precision arrays ≈ 0.2 GB; not measured) |
  | duration | about 35 min (21 runs) |
  | walltime limit | 1 h 30 min |
  | output | < 50 MB in `odp_results/awp_<JOBID>/` |

- **Runs alone:** not together with job 21 or any other job of ours.

## 5b. Is the actual benchmark, or a verifiable equivalent, available? (investigated 2026-12-07)
The paper names "AWP-ODC" without version, citation or link. What the paper's description implies:
- a CPU code;
- 3-D process grids (8 × 4 × 4 and 8 × 8 × 4);
- 512³;
- "mainly non-blocking MPI primitives";
- 2017, from the same institution that collaborated with SDSC on AWP-ODC.

Public candidates found (web search, repository pages read 2026-12-07; nothing downloaded):

| Candidate | What it is | Matches the paper's description? | Verifiability |
|---|---|---|---|
| **AWP-ODC-OS** `develop` (our current substitute) | HPGeoC/UCSD, C++ CPU port, BSD-2 | CPU yes; **2-D decomposition only**; non-blocking halo exchange | official repository, pinned commit + SHA-256 |
| **AWP-ODC-SGT** in `SCECcode/cybershake-core` | Fortran CPU MPI AWP-ODC (`pmcl3d.f`) used by SCEC CyberShake; BSD-3-Clause | CPU yes; **3-D decomposition** (`NPX`, `NPY`, `NPZ` in `IN3D`); has a forward wave-propagation mode (`0 wave propagation mode`). The sample input is set up for strain-Green-tensor output, and the build files target Cray (`ftn`). | official SCEC organisation repository; no AWP-ODC version stated |
| **hzfmer/awp_odc_cpu** | personal GitHub copy, "CPU Version of the AWP-ODC 4th order staggered-grid finite difference anelastic wave propagation code"; header credits Olsen, Cui et al. 2004–2009, "ASYNCHRONOUS COMMUNICATION CODE" (2009); MIT licence shown | CPU yes; **3-D decomposition** (`npx,npy,npz`, `MPI_CART_CREATE` with 3 dims); homogeneous-medium option (`mediarestart = 0`). Non-blocking calls not yet confirmed (they are in files not read). | personal copy, 2 commits; provenance not documented |
| HPGeoC distribution page (`hpgeoc.sdsc.edu/AWPODC/`) | official AWP-ODC distribution (Fortran, per search summary) | unknown | page not readable (TLS certificate error); may require contacting the authors |

**Conclusion.**
- **The paper's exact AWP-ODC build is not identifiable.** No version is given, and the official distribution page could not be read.
- **The SCEC AWP-ODC-SGT code is the closest verifiable public equivalent:**
  - official repository and licence;
  - the original Fortran CPU code family;
  - 3-D decomposition, so the paper's 8 × 4 × 4 grid at 512³ could be run;
  - a forward-simulation mode.
  - It is still not proven identical to the paper's build.
- **Using it would need:**
  - a download (approval);
  - a port of its Cray-specific build to gfortran 4.8 and our MPI;
  - an `IN3D` file for forward mode with a homogeneous medium and a point source (we would have to create the input files ourselves);
  - a correctness check (identical receiver output across schemes, as now);
  - a smoke job.
- **Rule kept:** whatever is used, the result is labelled with the exact code and version. "AWP-ODC" without qualification is never claimed.

## 6. Options for the student
1. **Approve Job 22 as is.** It gives a qualitative AWP-style data point, clearly labelled as a substitute.
2. **Approve a larger, closer variant instead.** 512³ (the paper's size) with 64 ranks × 2 threads (8 × 8) on all 8 nodes. That is about 1.5–2× the run time per step, so roughly 60–80 min. It needs the whole cluster.
3. **Decline.** The AWP entry of Fig. 12 stays "not reproduced (code not available)", and the smoke result is reported only as a functional check.
4. **(Added 2026-12-07) Evaluate SCEC AWP-ODC-SGT (Fortran CPU, 3-D decomposition) as the closer equivalent.**
   - Download the pinned repository commit (approval), build with gfortran, and run a 2-node smoke test in forward mode.
   - If it is correct, plan a 128-process 8 × 4 × 4 run at 512³ on the whole cluster: 8 nodes × 16 ranks, about 1 GB per rank (estimate).
   - Each step needs separate approval.

## 7. Final recommendation (2026-12-08)
- **The paper's original AWP-ODC build is documented as unavailable.** No version or source is given, and the official distribution page is unreadable.
- **No substitute is reported as a reproduction of the paper's AWP result.** AWP-ODC-OS (2-D decomposition only; cannot run 8 × 4 × 4) stays a functional check (job 35274).
- **Optional, time-boxed (≈ 1 working day), after the confirmation/prefetch/128-rank jobs:** SCEC AWP-ODC-SGT.
  - It is the only verifiable public candidate that matches the paper's 8 × 4 × 4 grid and 512³ size; Fortran bindings and gfortran 4.8.5 are available.
  - Steps:
    1. download the pinned commit;
    2. gfortran build, stopping if more than small documented changes are needed;
    3. 2-node forward-mode smoke test with byte-identical receiver output across schemes;
    4. 128 ranks on compute00–06.
  - Each step needs approval.
  - The result is labelled "AWP-ODC-SGT (SCEC cybershake-core, commit …), substitute"; it is never called "AWP-ODC reproduced".
- Details: `EXECUTION_PLAN_2026-12-08.md` §4.

