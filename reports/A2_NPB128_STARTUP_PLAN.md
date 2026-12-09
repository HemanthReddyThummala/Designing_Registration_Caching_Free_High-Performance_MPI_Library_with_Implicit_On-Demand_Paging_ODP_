# A2 plan — 128-rank start-up and correctness smoke test (prepared, NOT submitted)

_2026-12-09, D-047; binding checks revised 2026-12-09 (D-048, fixes A–C approved by the student, fix D declined). Job script `cluster_scripts/34_npb128_startup.pbs`; new test program `mpi/tests/mpi_rank_map.c` (test code only, compiled inside the job; the MPI library is not changed). Supersedes the earlier draft `24b_npb128_n7_smoke.pbs`, which is kept but must not be submitted: it had no library check, no per-node binding check and no stop on the first failure._

## 1. Purpose and scope
- Show that the **validated library** starts **128 ranks on compute00–06** with **all four paper schemes**, with the intended placement, binding and library, and that data and NPB verification are correct.
- **Not a measurement.** No NPB class B, no repetitions; run times are recorded but are not results.
- It is the gate before A3 (NPB class B at 128 ranks), which will be planned and approved separately.

## 2. Resource request and placement
```
#PBS -l select=1:ncpus=20:mpiprocs=19:host=compute00+1:ncpus=20:mpiprocs=19:host=compute01
             +1:ncpus=20:mpiprocs=18:host=compute02+1:ncpus=20:mpiprocs=18:host=compute03
             +1:ncpus=20:mpiprocs=18:host=compute04+1:ncpus=20:mpiprocs=18:host=compute05
             +1:ncpus=20:mpiprocs=18:host=compute06
#PBS -l place=scatter:excl
#PBS -l walltime=00:30:00
```
(one line in the script)

- **128 ranks = 19 + 19 + 18 + 18 + 18 + 18 + 18.** Ranks follow `PBS_NODEFILE`; `-ppn` is not passed.
- Whole nodes, exclusive. compute07 is never requested, and the job stops if it appears.

## 3. Node topology: what is known and what the job checks
| Node | PBS `ncpus` (read today with `pbsnodes`) | SMT | Known binding evidence |
|---|---|---|---|
| compute00 | 40 | yes (siblings c / c+20, measured earlier) | job 35357: MVAPICH2 "Hybrid / Linear" binding, local rank i → CPU i, CPUs 0–9 socket 0, 10–15 socket 1 |
| compute01 | 20 | no (measured, D-043) | none at rank level |
| compute02–04, 06 | 20 | presumably no — **not measured** | none |
| compute05 | 40 | yes — **sibling numbering not measured** | none |

- **Binding configuration (D-048):** A2 and every earlier NPB/Graph500 job use **MVAPICH2's default binding**. `MV2_ENABLE_AFFINITY=0` is used only in the 2-rank OSU jobs (A1/Fig. 11) and in AWP. Steps 3, 4 and 5 use the identical environment.
  - No explicit CPU mapping anywhere, and no `MV2_SHOW_CPU_BINDING`, which was also removed from step 3.
  - The job stops if the inherited environment carries any MVAPICH2 binding variable or `LD_PRELOAD` (fix A).
- **PBS `ncpus=20` does not pin CPUs.** With `place=excl` it reserves the whole node; physical-core placement comes only from MVAPICH2's binding, which step 4 verifies.
  - Whether PBS confines jobs to a CPU set is not known to us. The node facts now record each task's `Cpus_allowed_list`, `Mems_allowed_list`, cgroup and cpuset (fix C).
  - On the login node: `Cpus_allowed_list 0-191` (the kernel mask), cpuset `/` with cpus 0–19.
- **Assumption under test:** with 18–19 ranks per node, linear binding puts every rank on its own physical core (CPUs 0–18). On a 20-core node that leaves 1–2 cores free on socket 1.
- This holds only if CPUs 0–19 are 20 distinct physical cores on every node. That is measured on compute00 only.
- `MV2_SHOW_CPU_BINDING` prints only rank 0's node, so it cannot check the others. The new test program reads each rank's real binding on all 7 nodes.
- **PBS sets `OMP_NUM_THREADS=20`** (= `ncpus`), and MVAPICH2 prints a warning about it. This was the same in all earlier NPB jobs and is recorded, not changed.
- **Library resolution:** the NPB binaries have RUNPATH = our install, but `LD_LIBRARY_PATH` takes precedence over RUNPATH. On the login node it points to **Intel MPI**, so `ldd` there resolves `libmpi.so.12` to Intel MPI.
  - In the job, `$MPI/lib` is put first; earlier jobs worked because of this.
  - A2 checks it explicitly: per node with `ldd` in the job environment, and per rank from `/proc/self/maps`.

## 4. Steps (the first failure stops the job; no retries)
| Step | What | Timeout | Pass condition |
|---|---|---|---|
| 0 | Node set and exclusivity (`node_sharing_check`); `PBS_NODEFILE` counts | — | exactly compute00:19 compute01:19 compute02–06:18; no compute07 |
| 0 | Provenance | — | libmpi md5 = `576b17f3…` |
| 0 | Inherited environment recorded (`inherited_env.txt`) | — | no `MV2_ENABLE_AFFINITY`, `MV2_CPU_MAPPING`, `MV2_CPU_BINDING_POLICY`, `MV2_CPU_BINDING_LEVEL`, `MV2_HYBRID_BINDING_POLICY`, `MV2_THREADS_PER_PROCESS`, `MV2_SHOW_CPU_BINDING` or `LD_PRELOAD` |
| 1 | Node facts, 1 task per node (`mpiexec -n 7 -ppn 1 /bin/sh nodefacts.sh`, read-only): `lscpu`; SMT siblings, package and core of every CPU; NUMA CPU lists; NUMA balancing; THP; `ulimit -l`; memory; load; HCA state and firmware; `OMP_NUM_THREADS`; **the task's `Cpus_allowed_list`, `Mems_allowed_list`, cgroup and cpuset**; which libmpi `cg.A.x` resolves to, and its md5 | 120 s | exit 0; a facts file from all 7 nodes, each with `Cpus_allowed_list`; NPB resolves the validated libmpi on all 7 |
| 2 | 128 × `hostname` | 120 s | exit 0; launched counts = expected |
| 3 | 128 × `osu_init`, Pin-down (same environment as steps 4 and 5) | 120 s | exit 0; 128 `MV2_ODP_STATS` lines with `mode=pin`, per-host counts as expected |
| 4 | 128 × `mpi_rank_map`, each of the 4 schemes | 120 s each | exit 0 and `RANKMAP_RESULT PASS` (details below); 128 stats lines with the scheme's mode (Optimal: `zsr=1`, `zsr_pf_mode=1`), `prefetch_failures=0`, per-host counts as expected |
| 5 | NPB **class A CG, EP, IS, MG**, each scheme, 1 run (16 runs) | 240 s each | exit 0; `Verification = SUCCESSFUL`; `Total processes = 128`; stats check as in step 4 |

**`mpi_rank_map` (step 4)** inspects, after `MPI_Init` (where MVAPICH2 binds):
- the main thread's allowed CPU mask, from `sched_getaffinity(0)`;
- for **every** CPU in that mask: `physical_package_id`, `core_id` and `thread_siblings_list` from sysfs;
- `sched_getcpu()`, which is **recorded only and never used for pass/fail**;
- every thread's `Cpus_allowed_list` from `/proc/self/task/*/status` (recorded; the main-thread mask decides);
- host, local rank and size, and the real path of the mapped `libmpi`.

It fails unless all of these hold:
1. Per-host rank counts equal 19/19/18×5, with no other host; `local_size` matches on every rank.
2. **Bound to one physical core:** every CPU in the rank's mask belongs to one core, checked two independent ways:
   - exactly one distinct (package, core) pair;
   - the mask lies within the sibling list of its first CPU.

   A mask containing both hyper-threads of **one** core is allowed; a mask spanning two cores, or the whole node, fails. Topology must be readable for every CPU in the mask.
3. **No core sharing** between two ranks of a host, checked three ways:
   - the masks share no logical CPU;
   - their (package, core) sets are disjoint;
   - neither mask meets the other's sibling union. This catches hyper-thread siblings even if `core_id` were wrong.
4. Every rank maps exactly the validated `libmpi.so.12.1.1`.
5. Every byte is correct in the data check:
   - `MPI_Sendrecv` with shifts 1, 19, 37 and 64 at 1 B – 4 MB (shift 64 is always between nodes);
   - a 1 MB `MPI_Bcast`, an `MPI_Alltoall` and an `MPI_Allreduce`.

It prints each rank's mask, the topology of each CPU in it, the thread masks and the per-host socket split. The socket split is recorded, not required.

**Why CG, EP, IS and MG, not all six class A benchmarks:**
- At 64 ranks, Basic needed 157 s for FT and 25–34 s for LU in class A (jobs 35255/35263), so they are not "short".
- The four chosen cover start-up only (EP), point-to-point (CG, MG) and large all-to-all (IS).
- FT and LU run in A3. They can be added here on request (estimate +5–8 min, with the FT timeout raised to 420 s).

## 5. Runtime, output, cleanup
- **Estimate:** 6–10 min if everything passes. On a hang the job stops within 120 s (steps 1–4) or 240 s (step 5). Walltime 30 min is the hard limit.
- It waits in the queue until all 7 nodes are free.
- **Output:** `/home/student4/.pbs_route/output/odp_results/npb128start_<JOBID>/`:
  - `provenance.txt`, `pbs_nodefile.txt`, `gate.txt`, `variants.txt`, `hydra_info.txt`;
  - `nodefacts_compute0X.txt` (7 files), and `step*.txt` for every run;
  - a copy of the job script.
  - Job log: `~/.pbs_route/output/student4_<ts>.out`. Total size: a few MB.
- **Cleanup boundaries:**
  - The job writes only into its own results folder.
  - It never kills processes itself. Its own runs are ended by `timeout` (mpiexec and its proxies); at job end PBS ends any remaining tasks **of this job only**.
  - No `pkill`, nothing outside the folder, no access to other users' files or processes. The node facts read only system-wide `/sys`, `/proc` and `lscpu`, and not other processes.
  - No core files: `ulimit -c 0` and `MV2_DEBUG_CORESIZE=0`.

## 6. Failure handling
- Any failed condition prints `STOPPING: <reason>` and ends the job. The raw files are kept.
- No automatic resubmission. I report the diagnosis and wait.
- If step 4 shows binding sharing a core, or a different library, that is a finding for the A3 plan, not something to work around silently.

## 7. Risks
1. **First 128-rank, 7-node launch** of our library. compute05 and compute06 have never run at full load: compute06 passed only a 2-rank check (job 35313), and compute05 ran in 4-node jobs.
2. **compute05's SMT numbering is unknown.** If its siblings are numbered differently, linear binding could put two ranks on one core; step 4 would catch this and stop.
3. **Queue wait:** the job needs all 7 usable nodes free at once. Another job on the same account ran on 7 nodes today.
4. Basic and Optimal IS at 128 ranks may take longer than at 64 (18–24 s there); the timeout is 240 s.
5. The `/home` file system is 99 % full (179 GB free); the outputs are small.
6. Patch 0002 is still in `mpi/patches` (the Git cleanup has not been performed). It does not affect this job: the installed library is md5-checked, and every rank's mapped library is checked.

## 8. Verified before submission (done 2026-12-09, no job)
**After the D-048 revision:**
- **Syntax:** `sh -n`, `bash --posix -n` and `dash -n` pass for the script; the embedded `nodefacts.sh` passes `dash -n`; no CR characters.
- **Compiles:** `mpi_rank_map.c` with our `mpicc -O2 -std=gnu99 -Wall -Wextra` (**0 warnings**), and the unit-test build with `gcc -Wall -Wextra` (**0 warnings**). Both on the login node, compile only, scratch removed.
- **Unit tests of the real `evaluate()`** on 128 synthetic records (login node, plain gcc, no MPI): 13 of 13 as expected.
  - T0: sibling-list parser.
  - Should pass: T1 (linear binding, one CPU per rank) and T2 (rank allowed on both hyper-threads of one core).
  - Must fail, and did:
    - T3 SMT-sibling sharing on compute05;
    - T4 sibling sharing with a wrong `core_id`, caught only by the sibling-list test;
    - T5 unbound rank (whole-node mask);
    - T6 mask spanning two cores;
    - T7 the same logical CPU twice;
    - T8 a rank on compute07 / wrong counts;
    - T9 a foreign libmpi;
    - T10 unreadable topology;
    - T11 data errors;
    - T12 inconsistent `local_size`.
- **Shell checks** (dash, synthetic inputs):
  - A clean environment passes, and its recorded `inherited_env.txt` is correct. `MV2_ENABLE_AFFINITY=0`, `MV2_CPU_MAPPING` and `LD_PRELOAD` each stop the job.
  - A node-facts file without `Cpus_allowed_list` stops the job.
  - Node-file counts pass when correct. The stats check passes when valid; wrong mode, wrong per-host counts and 127 instead of 128 lines each stop the job.
- **Node-facts trial** on the login node (read-only): it ran and recorded the CPU set and cgroup. It also showed `cg.A.x` resolving to **Intel MPI** under the login environment — the case the job now detects and stops on.
- **Allocation:** the select line sums to 128 ranks (19+19+18+18+18+18+18) on compute00–06, with no compute07.

**Earlier (D-047):**
- `sh -n`, `bash --posix -n` and `dash -n` pass; the cluster's `/bin/sh` is bash.
- `mpi_rank_map.c` compiles cleanly with `-Wall -Wextra` using our `mpicc` (login node, compile only, scratch folder removed).
- The node-file and stats parsing was tested on synthetic files: the valid case passes, and a wrong mode and a prefetch failure each stop the job.
- `MV2_ODP_STATS` is printed through `atexit` in every program, so `osu_init` and `mpi_rank_map` print it too. The NPB output format ("Total processes", "Verification") was checked against job 35263.
- `pbsnodes` read today: compute00–06 `free`, `ncpus` 40/20/20/20/20/40/20.
