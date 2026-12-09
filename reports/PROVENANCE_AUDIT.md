# Provenance audit of all completed jobs

_2026-12-09, D-050. Read-only: no job was submitted or rerun, no code or raw result was changed. Jobs A2 (35505, queued), A3 and A4 are **pending** and are not in the tables. Method scripts: `analysis/provenance_audit.py` (counts from raw files); the fingerprint and commit tables below were produced with the commands in Sec. 6._

## 1. What "traceable" means here, and the grades
Every result should lead to: **source commit → patch → library binary (checksum) → job script → job ID → raw output → report**.

| Grade | Meaning | Jobs |
|---|---|---|
| **P1 complete** | the job itself recorded commit, patch md5, libmpi md5, build-log paths, PBS configuration and a script copy | 35390 (A1) |
| **P2** | library = the final build (patch `3510b11`, md5 `576b17f3…`). Its md5 was **not** recorded by the job, but the install file has been unchanged since 2026-12-07 22:13 (mtime and md5 re-checked 2026-12-09) and the run's own output carries the `3510b11` fingerprint | 35313, 35323, 35324, 35357 (+ 35368, 35379: no library result) |
| **P3** | patch commit identified from the run's **own output fingerprint** (Sec. 3) and consistent with the rebuild timeline; **md5 not recorded and the binary no longer exists** (overwritten by later builds) | 35252, 35253, 35255, 35256, 35259, 35262, 35263, 35269, 35271, 35274, 35302, 35303 |
| **P0** | no MPI library: standalone verbs/prototype programs built from `src/` inside the job | 34026, 34027, 34029, 34030 |
| cluster-only | folder on the cluster, no laptop copy | 35251 |

## 2. Reference facts (verified 2026-12-09)
- **Final install** `/home/student4/BT2024105/mpi_work/install`: `libmpi.so.12.1.1` md5 `576b17f3411046ad5968bd711d72b941`, built 2026-12-07 22:13:19; patch 0001 only at `3510b11` (md5 of the patch `52edf434fa0e34ce236abfbd27ee6bea`, identical at `3510b11` and `HEAD`); all 10 patched source files md5-identical to pristine MVAPICH2 2.3.7 + that patch (checked earlier, D-045). Build logs: `/home/student4/BT2024105/mpi_work/logs/{configure,make,install}.log`.
- **Patch 0001 history** (each rebuild log states file and insertion counts, which match these patch versions exactly):

| patch commit | login-clock time | patch size | rebuild log that survives |
|---|---|---|---|
| `5e474fc` | 12-05 04:50 | 9 files, 480 ins. | `logs/build_driver.log` (12-05 04:58) |
| `7184d67` | 12-05 05:26 | 10 files, 656 ins. | **none** (overwritten) |
| `dfb03e7` | 12-05 05:42 | 10 files, 670 ins. | `build_last.log` (12-05 05:53) |
| `0e61e95` | 12-05 08:26 | 10 files, 722 ins. | `logs/rebuild_finless.log` (12-05 08:28) |
| `353937b` | 12-05 18:34 | 10 files, 741 ins. | `logs/rebuild_vbufpf.log` (12-05 18:42) |
| `3510b11` | 12-07 22:11 | 10 files, 823 ins. | `logs/make.log`, `install.log` (12-07 22:12–22:13) |

- **Clocks:** compute-node clocks run **34–38 min behind** the login node (A1: job log 16:01, submitted 16:35). Times in Sec. 4 are compute-clock times from the raw logs.
- **Raw output:** all 25 folders exist on the cluster under `/home/student4/.pbs_route/output/odp_results/`. Local copies are in `results/` (git-ignored), without executables; `mpismoke_35251` has no local copy. A SHA-256 manifest of all 1 031 local raw files is committed: `reports/RESULTS_MANIFEST.sha256` (check with `sha256sum -c`).

## 3. Library fingerprint of each MPI job (from its own output)
`MV2_ODP_STATS` and the start-up line gained fields with each patch version. A field present means the library was **at least** that commit; the next absent field bounds it above.

| field (first appears in) | 35252 | 35253 | 35255 | 35256 | 35259 | 35262 | 35263 | 35269 | 35271 | 35274 | 35302 | 35303 | 35313 | 35323 | 35324 | 35357 | 35390 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `node_num_*`, `zsr_pf_mode` (`7184d67`) | – | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y |
| `mempolicy=` (`dfb03e7`) | – | – | – | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y |
| "no FIN (paper)" (`0e61e95`) | – | – | – | – | – | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y |
| `vbuf_prefetch_kb=` (`353937b`) | – | – | – | – | – | – | – | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y |
| "lean N, timing N" (`3510b11`) | – | – | – | – | – | – | – | – | – | – | – | – | Y | Y | Y | Y | Y |
| **library state** | ≤ `5e474fc` | `7184d67` | `7184d67` | `dfb03e7` | `dfb03e7` | `0e61e95` | `0e61e95` | `353937b` | `353937b` | `353937b` | `353937b` | `353937b` | `3510b11` | `3510b11` | `3510b11` | `3510b11` | `3510b11` |

**This corrected an inference.** From the timeline alone I would have attributed 35253 and 35255 to the `5e474fc` build (04:58). Their outputs carry `7184d67` counters, so a **`7184d67` build existed between 05:26 and 05:53 and its log was overwritten**. The fingerprint is therefore the evidence used for those jobs, and it also settles the two boundary cases (35263 on `0e61e95`, 35269 on `353937b`).

## 4. Job table
Script version = the file at the commit shown. Early scripts (08–12) were committed minutes **after** submission and some were edited later (scripts 11 and 14 changed on 12-07), so the version actually run is reconstructed with `git show <commit>:cluster_scripts/<script>` at the commit listed, not the current file.

| Job | Script (commit of the run version) | Run date (compute clock) | Library / patch | Result folder | Report | Raw check (Sec. 5) | Grade |
|---|---|---|---|---|---|---|---|
| 34026 | 02 (`686c9e3`) | 12-01 20:43 | none (`src/`) | `verbs_34026` | `JOB_34026_VERBS_RESULTS.md` | — | P0 |
| 34027 | 03 (`686c9e3`) | 12-01 20:55 | none (`src/`) | `mpi_34027` | `JOB_34027_PROTOCOL_RESULTS.md` | 13/13 validated (report) | P0 |
| 34029 | 05 (`cdfe74f`, committed after the run) | 12-01 21:33 | none | `diag_34029` | `FOLLOWUP_34029_34030_RESULTS.md` | — | P0 |
| 34030 | 06 (`cdfe74f`, committed after the run) | 12-01 21:33 | none | `ablation_34030` | same | 9/9 validated (report) | P0 |
| 35251 | 07 (≤ `e6db0ec`…) | 12-05 early | unknown (before `5e474fc`) | `mpismoke_35251` (cluster only) | PROGRESS_LOG | not re-checkable locally | — |
| 35252 | 08 (`3c200e7`, after the run) | 12-05 04:25 | ≤ `5e474fc` (FIN design) | `mpiexp_35252` | `JOB_35252_MPI_RESULTS.md` | 6/6 data checks | P3 |
| 35253 | 09 (`c130c6c`, after the run) | 12-05 04:50 | `7184d67` | `mpirnr_35253` | PROGRESS_LOG, checklist | 9/9 | P3 |
| 35255 | 10 (`c130c6c`) | 12-05 05:02 | `7184d67` | `npbsmoke_35255` | PROGRESS_LOG | 32/32 NPB verified | P3 |
| 35256 | 11 (`dfb03e7`) | 12-05 05:15 | `dfb03e7` | `mpivar_35256` | PROGRESS_LOG | 10/10; **timings invalid** (two jobs on one node, D-031) | P3 |
| 35259 | 11 (`4fbeb5a`) | 12-05 05:32 | `dfb03e7` | `mpivar_35259` | PROGRESS_LOG, Final report 6.3–6.4 | 10/10 | P3 |
| 35262 | 14 (`0e61e95`) | 12-05 16:59 | `0e61e95` | `zsrfin_35262` | `JOB_35262_ZSR_COMPLETION.md` | 10/10 | P3 |
| 35263 | 12 (`8b845f7`) | 12-05 17:46 | `0e61e95` | `npbvarA_35263` | Final report 7.2 | 80/80 NPB verified | P3 |
| 35269 | 15 (`353937b`) | 12-05 18:05 | `353937b` | `g500smoke_35269` | PROGRESS_LOG | 8/8 validated | P3 |
| 35271 | 18 (`353937b`) | 12-05 18:21 | `353937b` | `npbvbufA_35271` | Final report 7.2 | 72/72 verified | P3 |
| 35274 | 16 (`73f83de`) | 12-05 18:48 | `353937b` | `awpsmoke_35274` | Final report 7.6 | 4/4 identical record (report) | P3 |
| 35302 | 19 (`148ee65`) | 12-06 15:42 | `353937b` | `npbB_35302` | `JOB_35302_NPB_CLASS_B.md` | **126/126 verified** | P3 |
| 35303 | 21 (`7a04f73`) | 12-06 17:37 | `353937b` | `g500_35303` | `JOB_35303_GRAPH500.md` | **31/31 validated** (walltime ended rep 3) | P3 |
| 35312 | 23 (`31a8e9c`) | 12-07 21:04 | (hung before start-up) | `g500pf0_35312` | `JOB_35312_GRAPH500_PF0.md` | **hung, no result** (compute07) | — |
| 35313 | 29 (`8a5a874`) | 12-07 22:25 | `3510b11` | `startup0407_35313` | `JOB_35313_STARTUP_CHECK.md` | 1 data check (04↔06) PASS; compute07 error 15010 | P2 |
| 35323 | 23b (`1f3dc12`) | 12-08 04:43 | `3510b11` | `g500pf0_35323` | `JOB_35323_35324_PF0_LEAN.md` | 2/2 validated | P2 |
| 35324 | 28 (`1f3dc12`) | 12-08 04:52 | `3510b11` | `zsrlean_35324` | same | 5/5 data checks | P2 |
| 35357 | 30 (`c6bbaba`) | 12-08 15:02 | `3510b11` | `g500conf_35357` | `JOB_35357_G500_PF0_CONFIRM.md` | **18/18 validated** | P2 |
| 35368 | 31 (`4678294`) | 12-08 16:26 | read-only driver diagnostic | `pfdiag_35368` | `JOB_35368_PREFETCH_DIAG.md` | — | P2 |
| 35379 | 32 (`b77bf1e`) | 12-08 ~18:50 | stopped at the first check | `pfbench_35379` | `JOB_35379_PF_MICROBENCH_STOPPED.md` | check 1/1 PASS; no measurements | — |
| **35390** | **33 (`4d2f088`)**, copy in the results | 12-09 16:01 | **`3510b11`, md5 `576b17f3…` recorded** | `fig11base_35390` | `JOB_35390_FIG11_BASELINE.md` | **4/4 checks, 24/24 runs accepted** | **P1** |
| 35505 (A2) | 34 (`a6de6f9`) | queued | `3510b11` (md5 checked in-job) | `npb128start_<id>` | pending | pending | pending |
| A3, A4 | 35 (prepared); 26b/27b (to be revised) | not submitted | — | — | pending | pending | pending |

Failed or superseded earlier jobs (32978, 32981, 32984, 33086, 33090, 35248–35250, 35260, 35264–35268, 35270, 35272–35273) produced no reported result; their causes are in the handover table and DECISIONS.

## 5. Report claims re-checked against the raw files
`python -X utf8 analysis/provenance_audit.py` over `results/` (2026-12-09), summarised:

| Claim in the reports | Raw count | Match |
|---|---|---|
| NPB class A, 64 ranks: 80/80 (35263) and 72/72 (35271) → "152 runs verified" | 80/80 and 72/72 | ✅ |
| NPB smoke 35255 | 32/32 | ✅ |
| NPB class B, 64 ranks (35302): 126/126 | 126/126 | ✅ |
| Graph500 35303: 31 validated of 42 planned | 31/31 | ✅ |
| Graph500 35269: 8/8; 35323: 2/2; 35357: 18/18 | 8/8, 2/2, 18/18 | ✅ |
| MPI data checks: 35252 (6), 35253 (9), 35256/35259 (10 each), 35262 (10), 35324 (5) | all `errors=0 PASS` | ✅ |
| A1: 4 checks, 24 runs | 4/4; 24/24 accepted by `fig11_baseline_stats.py` | ✅ |
| Non-zero exit statuses | only 35312 (hang, exit 124) and 35313 (compute07 spawn, exit 124); no run in any reported result | ✅ |

(Two defects of the first version of the audit script were found by cross-checking and fixed: it counted `vmpin_kb_exit=…` in the statistics lines as exit codes (~600 false non-zero exits), and it counted the copy of the PBS output as an extra run in 35313 and 35324. The corrected run is the one in the table.)

## 6. Findings and gaps
1. **No libmpi checksum before job 35390.** Intermediate binaries were overwritten by later builds. For all earlier MPI jobs the library state rests on the fingerprint (Sec. 3). Mitigation: all four baseline jobs after the freeze (A1, A2, A3, A4) record the md5 and are md5-checked before running; earlier jobs are diagnosis history, not the baseline.
2. **One build had no surviving log** (`7184d67`, between 05:26 and 05:53 on 12-05), and builds before `5e474fc` have none.
3. **Early scripts were committed after submission and some were edited later.** The version that ran is reconstructed from Git (Sec. 4 column 2). Jobs 29 onward were committed before submission; 33 onward save a copy of the script in the results.
4. **Job 35256's timings are invalid** (D-031: two of our jobs shared one node) and must not be cited; its data checks are valid.
5. **Several jobs have no standalone report** (35251, 35253, 35255, 35256, 35259, 35263, 35269, 35271, 35274): their results are in PROGRESS_LOG and Final report Sec. 6.3, 7.2, 7.6.
6. **`git` on the compute nodes is 1.8** (no `-C`), so git-derived fields in job-recorded provenance were empty in 35390; the commit was read from `.git` directly (see `JOB_35390_FIG11_BASELINE.md`). Script 34 onward uses `--git-dir/--work-tree`.
7. **Raw results are not in Git.** They are on the cluster (authoritative) and the laptop; `RESULTS_MANIFEST.sha256` fixes their content. It must be regenerated at the freeze, after A2–A4 are copied.
8. **Derived folder:** `g500_cmp_35303_35323` contains analysis outputs combining two jobs, not a job.
9. **Clock offset** of 34–38 min between login and compute nodes means that timestamps across the two clocks differ; boundaries were therefore decided by fingerprint, not by time.

## 7. Commands used
```
python -X utf8 analysis/provenance_audit.py                    # counts from raw files
git log --format="%h %ci" --follow -- mpi/patches/0001-odp-registration-modes.patch
git show <commit>:mpi/patches/0001-odp-registration-modes.patch | grep '^+' | grep -vc '^+++'   # insertions per version
find results -type f | LC_ALL=C sort | xargs sha256sum > reports/RESULTS_MANIFEST.sha256
sha256sum -c reports/RESULTS_MANIFEST.sha256                    # verify the raw files
# on the cluster (read-only): md5sum /home/student4/BT2024105/mpi_work/install/lib/libmpi.so.12.1.1
```
