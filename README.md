# Registration-cache-free MPI with implicit ODP — reproduction on the NHPC cluster

Reproduction of *M. Li, X. Lu, H. Subramoni, D. K. Panda, "Designing Registration Caching Free High-Performance MPI Library with Implicit On-Demand Paging (ODP) of InfiniBand", HiPC 2017* (paper PDF in this repository), done on the NHPC cluster (Connect-IB, MLNX_OFED 4.3, PBS) with a patched **MVAPICH2 2.3.7**, because the authors' library is not public.

> **Start with `reports/FINAL_TECHNICAL_REPORT.md`** (Sec. 0 explains the project in plain words; Sec. 1b compares every paper figure with our result). Status of every claim: verified results are reported; items marked **PENDING** have not been run.

## Status at a glance (2026-12-10)
| Part | State |
|---|---|
| Verbs-level benchmarks (paper Figs. 4–6) | done, reproduced qualitatively |
| MPI micro-benchmarks (Fig. 11), final baseline job 35390 | done; Optimal ≈ Pin-down **not** reproduced in the paper's configuration (causes measured) |
| NPB class A/B and Graph500 at **64** ranks (Figs. 12–13) | done, all runs verified |
| **128-rank** runs (A2 job 35615, A3 NPB class B, A4 Graph500 SCALE 26) | **PENDING** (A2 queued; A3, A4 not submitted) |
| 256 ranks, original AWP-ODC | **blocked** (160 cores; paper's version unavailable) |
| Extension E2 (startup calibration of the copy/zero-copy threshold) | implemented on branch `extension/performance-improvements`; 2-node correctness test passed (job 35911); performance tests **PENDING**; no performance claim |

## Git layout
| Ref | Meaning |
|---|---|
| tag `reproduction-baseline-v1` (`43fb29b`) | the frozen reproduction: code and evidence verified up to the freeze |
| tag `pf4-snapshot-2026-12-08` | an experimental variant (patch 0002, "pf4") removed from the reproduction tree; recoverable here, no reported result uses it |
| `master` | the reproduction; after the tag only documents and clearly labelled post-freeze results are added |
| `extension/performance-improvements` | the extension E2: `mpi/patches_ext/`, `mpi/build_mvapich2_ext.sh`, `mpi/tests/ext/`, `cluster_scripts/40–42_*`, `reports/ext_design/` |

## Repository map
| Path | Content |
|---|---|
| `src/`, `build.sh` | stage-1 verbs benchmark (`verbs_pingpong.c`) and protocol prototype (`proto_bench.c`) |
| `mpi/patches/0001-odp-registration-modes.patch` | our MVAPICH2 patch: the four schemes (Pin-down, Explicit-ODP, Implicit-Basic, Implicit-Optimal) |
| `mpi/build_mvapich2.sh`, `build_npb.sh`, `build_graph500.sh`, `build_awp.sh` | user-space builds (login node) |
| `mpi/tests/` | MPI data-check and placement helpers |
| `cluster_scripts/NN_*.pbs`, `lib_*.sh` | PBS job scripts (numbered in the order they were written; scripts 24–27 are superseded, see the plans in `reports/`) |
| `analysis/` | collection, statistics, plots, provenance audit |
| `reports/` | final report, per-job reports, plans, audits, figures, `RESULTS_MANIFEST.sha256` |
| `PROJECT_STATE.md`, `PROGRESS_LOG.md`, `DECISIONS.md`, `CHATGPT_HANDOVER.md` | running status, chronological log, numbered decisions (D-001…), hand-over summary |
| `results/` | **not in Git** (raw job output; checksums in `reports/RESULTS_MANIFEST.sha256`) |

## Reproduce (summary; details in report Appendix B)
All commands run **on the cluster** (login node for builds, PBS for experiments) inside your own project directory.
```
git clone <this repository> && cd <repo> && git checkout reproduction-baseline-v1
bash mpi/build_mvapich2.sh           # MVAPICH2 2.3.7 + patch 0001 -> ../mpi_work/install (about 25 min)
md5sum ../mpi_work/install/lib/libmpi.so.12.1.1   # ours: 576b17f3411046ad5968bd711d72b941 (another toolchain gives another value; record yours)
qsub cluster_scripts/33_fig11_baseline.pbs        # Fig. 11 baseline, 2 nodes, about 10 min
python analysis/fig11_baseline_stats.py results/fig11base_<JOBID>
sha256sum -c reports/RESULTS_MANIFEST.sha256      # raw-file integrity (needs the raw results folder)
```
Job scripts contain site-specific paths (`/home/student4/BT2024105`, the `qsub` wrapper, node names compute00–06); adapt them to your cluster. Known pitfalls (compute07 cannot start PBS tasks, clock skew, git 1.8 on compute nodes, shared-node timing) are listed in the report, Appendix B step 6.

## Extension (branch `extension/performance-improvements`)
`git checkout extension/performance-improvements`, then `EXT_STAGE=B1 bash mpi/build_mvapich2_ext.sh` (installs only into `../mpi_work_ext/install`; refuses to touch the reproduction directories). Enable with `MV2_ODP_EXT_ADAPTIVE=calibrate`; the default (`off`) changes nothing. Unit test: `sh mpi/tests/ext/run_e2_unit.sh` (run on the cluster). Design and verification: `reports/ext_design/`.

## Caveats
- Absolute numbers differ from the paper (≈ 3× slower link, different CPUs and OFED); we compare trends and ratios.
- The Optimal protocol is our reconstruction from the paper's text.
- Library checksums before job 35390 were not recorded (`reports/PROVENANCE_AUDIT.md`).

**Final E2 result (2026-12-10):** correct, but not a performance win: better at 16-128 KB, worse at 1 MB, about 6x slower on NPB FT and IS. Paper: `paper/NHPC_ODP_paper_BT2024105.pdf`.
