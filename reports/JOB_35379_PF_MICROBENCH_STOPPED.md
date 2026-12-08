# Job 35379 (job 32, prefetch micro-benchmark): stopped at the first data check, no measurements

_2026-12-08. Submitted once with the student's explicit approval ("approve job 32"), exactly as reviewed (`cluster_scripts/32_pf_microbench.pbs` at commit `f1fd77b`). The job stopped itself after about 2 s of work. Following the approval conditions, it was **not retried and not modified**._

## 1. Facts (observed directly)
- **Submission:** `/home/student4/bin/qsub cluster_scripts/32_pf_microbench.pbs` → `35379.master.local`, log `student4_20261208_192857_811757151.out` (`.err` empty).
  - Ran 18:50:56 – 18:50:58 on the compute-node clock, as student3.
  - Results folder `odp_results/pfbench_35379/`.
- **Start-up checks passed:**
  - nodes exactly compute00 + compute01, both exclusive (only job 35379 on them);
  - MPI was the separate build `mpi_work_pf4/install`, with the PBS launcher present;
  - both test programs compiled;
  - all four OSU programs found.
- **C1 placement gate passed:** `got [compute00:1 compute01:1] expected [compute00:1 compute01:1]`.
- **First data check `c1_check_pin` (Pin-down) ran correctly:**
  - exit 0; every size 1 B – 4 MB `errors=0`; final line `MPI_ODP_CHECK errors=0 PASS`, 92 274 669 bytes checked;
  - both ranks report `mode=pin`;
  - `MV2_ODP_BIND`: rank 0 on compute00 `ncpus=1 cpus=2`; rank 1 on compute01 `ncpus=1 cpus=2`, as planned.
- **The job then stopped with `STOPPING: c1_check_pin data check failed`.** The script tests `grep -q "^MPI_ODP_CHECK PASS"`, but `mpi_odp_check.c` (line 109) prints `MPI_ODP_CHECK errors=<n> PASS|FAIL`.
  - **The data check passed; the job script's check of it was wrong.**
  - The C2 check (`^MPI_PAIRS_CHECK PASS`) matches the format of `mpi_pairs_check.c` and is not affected.
- **The topology file shows the nodes differ:**

  | node | logical CPUs | per socket | hardware threads per core (`thread_siblings_list`) |
  |---|---|---|---|
  | compute00 | 40 | 20 + 20 | 2 (e.g. cpu 2 → `2,22`, cpu 4 → `4,24`) |
  | compute01 | **20** | 10 + 10 | **1** (cpu 2 → `2`, every CPU its own sibling only) |

  Hyper-threading is visible on compute00 but **not on compute01**.
- **Another message:** MVAPICH2 warned `OMP_NUM_THREADS is greater than one (20)` with binding on. PBS sets `OMP_NUM_THREADS` from `ncpus=20`. The test programs use no OpenMP, so this is a warning only.
- **No OSU measurement was run.** No variant other than Pin-down was started, and no `pf4` code path was exercised.

## 2. Diagnosis
1. **Job script defect (cause of the stop):** a wrong pattern in the C1 data-check test. It would have stopped the job on any variant.
2. **Plan defect found from the evidence (would have stopped the job at `optimal_pf4sib`):**
   - The plan assumed every node has two hardware threads per core, with sibling *c*+20. That had been seen only on compute00 (job 35368).
   - On compute01 the rank's CPU 2 has no second hardware thread. The `pf4` library is fail-closed ("sibling mode needs exactly one other hardware thread"), so the `pf4sib` data check would have aborted on rank 1.
   - So **`sibling` placement is not possible on compute01** as the node is currently configured.
   - `spare` placement (CPU 4 / 4–7) is still valid on compute01: all on socket 0, no rank on those cores.
   - With SMT off on that node, "whole physical core" is automatic.
3. **Nothing indicates a problem with the MPI build, the binding, or the data path.** The one run that executed was correct and bound exactly as planned.

## 3. Hypotheses (not tested)
- compute01 probably has hyper-threading disabled in its BIOS or kernel settings, while compute00 has it enabled. We did not and will not change or investigate system settings.
- Other nodes may differ too; only compute00 and compute01 were read.

## 4. Options for the student (nothing done; no job submitted)
- **A. Fix only the check pattern** (`MPI_ODP_CHECK errors=0 PASS`) and **use a node pair where both nodes show 2 hardware threads per core**, read first from the existing topology data. This needs to know which nodes those are, which would take a short read-only topology job or a node choice by the student.
- **B. Keep compute00 + compute01** and drop `pf4sib` (or run it only where it is possible). This changes the experiment and needs approval.
- **C. Keep compute00 + compute01 and all variants,** and make `sibling` fall back to "no helper" on nodes without SMT. **Not recommended:** it is not fail-closed and would mix two different modes.

Recommendation: A, if a second SMT node exists among compute00–06; otherwise B.

## 5. Preserved evidence
- **Cluster:** `/home/student4/.pbs_route/output/odp_results/pfbench_35379/`:
  - `c1_check_pin.txt`, `c1_gate_hostname.txt`, `gate.txt`, `hydra_info.txt`, `job_log.txt`, `topology.txt`, `variants.txt`, `bin/`;
  - PBS log `student4_20261208_192857_811757151.out/.err`.
- **Laptop:** `results/pfbench_35379/`, the same text files and the PBS log (not committed, per the existing rule).
