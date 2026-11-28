# PROGRESS LOG

Newest entries at the bottom. Never delete old entries.

---

## 2026-11-25 (before this log existed) — earlier system audit (by student)
- A system audit job was run on the cluster earlier (details reported by student, not yet re-checked by assistant).
- Output file on cluster: `/home/student4/.pbs_route/output/student4_20261125_183319_194567160.out`
- Local copy: **not yet present** (will be saved as `system_audit_output.txt`).
- Reported key finding: `ibv_devinfo` shows `ODP_SUPPORT` but **not** `ODP_SUPPORT_IMPLICIT`.
- PBS job ID of that run: not recorded (to be filled in from the file).

## 2026-11-25 ~17:20 IST — Phase A: project inspection (assistant, local only)
- Local project contained only: the paper PDF and empty `PROJECT_STATE.md`, `PROGRESS_LOG.md`, `DECISIONS.md`.
- No audit output, scripts, PBS files, source code or results found locally.
- Read the full paper (10 pages). Extracted design + methodology (see DECISIONS.md).
- Web check (2 searches): ODP parameters documented for MVAPICH2-X (binary-only); no public source/patch of the paper's design found yet.
- Nothing executed on the cluster.

## 2026-11-25 18:50 IST — Phase B: implicit-ODP audit script prepared (assistant, local only)
- Student confirmed: 8 nodes (compute00–07), queue `workq`, workdir `/home/student4/BT2024105`.
- Student correction recorded: previous `ibv_devinfo` lacked `ODP_SUPPORT_IMPLICIT`; implicit support must be checked first. MPI build / alternative library are on hold.
- Created `cluster_scripts/01_odp_audit.pbs` (read-only audit + small C probe that queries ODP caps and *attempts* explicit and implicit ODP registration of its own memory; no network traffic, nothing installed).
- Local checks: `bash -n` syntax OK; file has Unix (LF) line endings. C probe could **not** be compile-tested locally (no InfiniBand headers on Windows); the script dumps header definitions and retries in SAFE_MODE if the first build fails.
- Status: **waiting for student to run it.**
- Expected output: `/home/student4/BT2024105/odp_audit/odp_audit_<JOBID>.txt` and `ibv_devinfo_v_<JOBID>.txt`.

## 2026-11-27 — Search for reusable code, strategy selection, implementation (assistant, local files only)
- Student reported: audit job 01 submitted (job ID / output not yet received); cluster uses **PBS/Torque**; project is now a git repo (`origin = github.com/HemanthReddyThummala/Project`).
- **Searched** for reusable implementations (web search + reading public source files):
  - no public code of the paper; MVAPICH2-X ODP is binary-only;
  - UCX v1.5.x/v1.6.x: has an `odp` registration method = implicit ODP (`ibv_exp_reg_mr`, `IBV_EXP_IMPLICIT_MR_SIZE`), but `uct_ib_device_odp_has_global_mr()` requires the IMPLICIT cap bit **and firmware ≥ 12.21.2031** → excludes Connect-IB (FW 10.10.5020) — VERIFIED by reading the source;
  - rdma-core `rc_pingpong.c`: `-o` explicit ODP, `-O` implicit ODP, `-P` prefetch (upstream API);
  - perftest: `--odp` (explicit ODP only).
  - Source files were downloaded with `curl` into the session scratchpad (outside the project) and only read with `grep`/`sed`. A WSL availability check was also run. **These local commands were run before the student's new rule (2026-11-27): "no local execution". No further local commands will be run.**
- **Strategy selected:** Option D, standalone reproduction (see DECISIONS D-005).
- **Files created:**
  - `src/odp_common.h`, `src/odp_common.c` — verbs setup, TCP bootstrap, pinned/explicit/implicit registration, prefetch, sysfs ODP counters, VmPin.
  - `src/verbs_pingpong.c` — Figs. 4/5/6 experiments, registration-cost test, probe.
  - `src/proto_bench.c` — pin / xodp / basic / optimal schemes, OSU-style lat/bw, data validation, evidence counters.
  - `build.sh` — header feature detection + gcc build.
  - `cluster_scripts/lib_pair.sh`, `02_verbs_experiments.pbs`, `03_mpi_level_experiments.pbs`.
  - `analysis/collect.py`, `analysis/plot.py`, `analysis/paper_values.csv`.
  - `.gitignore`, `.gitattributes` (forces LF line endings for scripts).
- **Files modified:** `cluster_scripts/01_odp_audit.pbs` — resource line changed to Torque `nodes=1:ppn=1` (was PBS-Pro `select=1:ncpus=1`, which Torque may reject; if the earlier submission failed for this reason, resubmit).
- **Tests performed:** none (cannot compile or run locally; all code is NOT TESTED).
- **Next action:** student pushes, pulls on cluster, submits job 02, sends back `job_log.txt`.

## 2026-11-28 — Static code review before first cluster run (assistant, no execution)
- Student request: full static review of all new sources and job scripts; no execution anywhere.
- Reviewed: `src/odp_common.[ch]`, `src/verbs_pingpong.c`, `src/proto_bench.c`, `build.sh`, `cluster_scripts/lib_pair.sh`, `01/02/03 *.pbs`, `analysis/collect.py`, `analysis/plot.py`.
- **Problems found and fixed:**
  1. Hang risk: server waited forever in `accept()` / CQ polling if the client failed → each failure could burn 20 min of walltime. Fixed: 180 s accept timeout (`poll`) in `odp_common.c`; `lib_pair.sh` stops a leftover server 60 s after the client ends; per-run timeout lowered 1200 → 600 s.
  2. Concurrent jobs 02 and 03 would rebuild the same `bin/` while the other runs it. Fixed: `build.sh [OUTDIR]`; each job builds into `results/<name>_<JOBID>/bin`.
  3. Results overwrite: job now refuses to start if its results folder already exists; checks it was submitted from the repo root.
  4. Fig. 5 method (implicit ODP): freeing each size's buffer let malloc reuse HCA-mapped pages → page faults undercounted. Fixed: separate buffers kept until the end.
  5. Control packets bypass credits; 64 spare receive buffers could be exceeded in a 64-message window → RNR retry would distort timing. Fixed: headroom 128.
  6. Pinned-memory limit only recorded on node A; client runs on node B. Fixed: both nodes recorded.
  7. Missing `<arpa/inet.h>` (htons/htonl) and `-lrt` (clock_gettime on older glibc) added for CentOS 7 safety.
  8. Build failure: job now prints "STOPPING" and exits; build log is inside the results folder.
  9. Analysis: `FATAL`/`REG_FAIL`/implicit-failure lines now go to `errors.csv`; plots and the 256 KB comparison table label arena results "EMULATED".
  10. `.gitignore`: per-job binaries and Torque output files ignored.
- **Checked, no change needed:** exp-verbs names/fields match UCX v1.5 source (`ibv_exp_reg_mr_in{pd,addr,length,exp_access}`, `IBV_EXP_IMPLICIT_MR_SIZE`, `IBV_EXP_ODP_SUPPORT_IMPLICIT`, `odp_caps.general_odp_caps`, `per_transport_caps.rc_odp_caps`, `ibv_exp_prefetch_attr{flags,addr,length,comp_mask}`, `IBV_EXP_PREFETCH_WRITE_ACCESS`); every optional API is behind a `HAVE_*` flag set by grepping the real headers; Torque directives valid; two-node identification via `sort -u $PBS_NODEFILE`.
- **Tests performed:** none (static review only). Code remains NOT TESTED until job 02.

## 2026-11-28 — Two corrections requested by student (assistant, no execution)
1. **Repository URL corrected.** The entry of 2026-11-27 above names `github.com/HemanthReddyThummala/Project` — that was WRONG. Correct repository:
   `https://github.com/HemanthReddyThummala/Designing_Registration_Caching_Free_High-Performance_MPI_Library_with_Implicit_On-Demand_Paging_ODP_.git`.
   Updated the clone/run commands in `PROJECT_STATE.md`. (Old entry kept unchanged as history.)
2. **SSH fallback removed** from `cluster_scripts/lib_pair.sh`: the second node is reached only with `pbsdsh`; if pbsdsh is missing or fails, the job stops with a clear error and saves pbsdsh's messages to `results/<name>_<JOBID>/pbsdsh_test.log` (DECISIONS D-012).
- Files changed: `cluster_scripts/lib_pair.sh`, `PROJECT_STATE.md`, `PROGRESS_LOG.md`, `DECISIONS.md`.
- Tests performed: none (no execution allowed).

## 2026-11-28 — Job 32978 (02_verbs_experiments.pbs) failed before compilation (run by student)
- **PBS job ID:** 32978 (server `master.local`).
- **Error (reported by student):** `/var/spool/pbs/mom_priv/jobs/32978.master.local.SC: line 29: cluster_scripts/lib_pair.sh: No such file or directory`.
- **Analysis (assistant, static):** `cd "$PBS_O_WORKDIR"` succeeded (otherwise the script would have exited), so the job ran in an existing folder that is **not** the repository root. Torque executes a spool copy of the script (`.SC` file), so the script's own path cannot be used either. Probable causes (NOT VERIFIED): `qsub` typed outside the repository root, or a site qsub wrapper (outputs earlier appeared in `~/.pbs_route/output/`) changing the submit directory; the reported line number (29) does not match line 26 of our script, which also hints that the submitted script was modified/prepended by a wrapper.
- **Fix:** `02_verbs_experiments.pbs` and `03_mpi_level_experiments.pbs` now resolve the repository root from candidates (`REPO_DIR` passed with `qsub -v`, `PBS_O_WORKDIR`, `PBS_O_WORKDIR/..`, documented clone path), validate it (`build.sh`, `src/`, `cluster_scripts/lib_pair.sh` must exist), print `PBS_O_WORKDIR`, `REPO_DIR`, initial pwd, every candidate with the reason it was rejected, the resolved root, pwd and helper existence, and stop with a clear message if none is valid. `lib_pair.sh` now uses the validated `REPO_ROOT` (and checks `PBS_JOBID`/`PBS_NODEFILE`). Resource requests, experiment steps and pbsdsh-only launching unchanged.
- **New submit command:** `qsub -v REPO_DIR=$PWD cluster_scripts/02_verbs_experiments.pbs` (from the repository root).

## 2026-11-28 — Job 32981 (02_verbs_experiments.pbs) failed in lib_pair.sh (run by student)
- **PBS job ID:** 32981. Repository-root resolution worked (student confirmed).
- **Error (reported by student):** `cluster_scripts/lib_pair.sh: line 38: syntax error near unexpected token '<'` at `mapfile -t NODES < <(sort -u "$PBS_NODEFILE")`.
- **Analysis (assistant, static):** the message format is bash's, so the job shell is bash running in POSIX "sh" mode (bash started as `sh`), where process substitution `<(...)`/`>(...)` is disabled. The job scripts contained a second instance, `exec > >(tee -a "$OUT/job_log.txt")`, which would have failed next.
- **Fix:**
  - `cluster_scripts/lib_pair.sh` rewritten in POSIX shell: node names via `NODE_A=$(sort -u "$PBS_NODEFILE" | sed -n '1p')` / `NODE_B=... '2p'` (same behaviour as before); no `mapfile`, arrays, `local`, `$RANDOM`, `${var//a/b}`; ports now taken from a per-job block of 100 derived from the job number (`next_port`); `%SERVER%` substitution via `sed`; leftover-server wait loop without `seq`; new `start_job_log` function = POSIX replacement for `exec > >(tee ...)` using a named pipe (`mkfifo`), falling back to appending to `job_log.txt` if mkfifo fails.
  - `02_verbs_experiments.pbs`, `03_mpi_level_experiments.pbs`: `source` → `.`; `exec > >(tee ...)` → `start_job_log`; perftest ports via `next_port` instead of `$RANDOM`. PBS resource requests and experiment steps unchanged; pbsdsh remains the only remote launcher.
  - Static check: searched the three files for `<(`, `>(`, `source`, `RANDOM`, `[[`, `mapfile`, `local`, `${..//..}`, arrays, `declare`, `+=`, `<<<`, `$'..'`, `==` in tests, `echo -e`, `pipefail` → none left outside comments. `build.sh` is still started explicitly with `bash`, and remote commands with `/bin/bash -c`, so their bash features are unaffected.
- **Tests performed:** none (static review only; not executed).
- **Next action:** push; on cluster `git pull` and resubmit with `qsub -v REPO_DIR=$PWD cluster_scripts/02_verbs_experiments.pbs`.

## 2026-11-28 — Job 32984 failed creating `results/` inside the repository (run by student)
- **PBS job ID:** 32984. Repository resolution and the POSIX fixes worked up to `pair_init`.
- **Error (reported by student):** `Permission denied` when creating the repository's `results/` directory. The job log showed the initial working directory as `/home/student3`.
- **Student-verified on the login node:** `id` = uid=1008(student4) gid=1009(student4); `/home/student4` and `/home/student4/BT2024105` writable; `test -w .` succeeds in the repository.
- **Analysis (assistant, static):** the only write into the repository was `mkdir -p "$REPO/results/<name>_<JOBID>"` in `lib_pair.sh: pair_init` (the per-job `bin/` is inside that folder). The job therefore ran with an identity or environment that cannot write the repository. An initial directory of `/home/student3` suggests the job runs as a different account or with a different `HOME` (e.g. via the site's qsub wrapper / `.pbs_route`). **NOT VERIFIED** — the new diagnostics will show it.
- **Fix:**
  - `lib_pair.sh: pair_init` no longer writes into the repository. Results (and the per-job build) go to `<base>/<name>_<JOBID>/`, where `<base>` is the first writable one of: `RESULTS_BASE` (given via `qsub -v`), `$HOME/odp_results`, `<passwd home of the job user>/odp_results`. Node-local paths (`/tmp`, `/var/tmp`, `/dev/shm`) are refused. The existing pbsdsh test (node B writes `$OUT/.launch_test`) now also serves as the check that node B can see and write the results folder; its error message says so. The chosen path is printed as `RESULTS FOLDER = ...`.
  - `02_verbs_experiments.pbs`, `03_mpi_level_experiments.pbs`: before any output folder is created they print `id`, `whoami`, `HOME`, `pwd`, `test -w $HOME`, `test -w $REPO_DIR`, `test -w $REPO_ROOT`, the passwd home of the job user, and `RESULTS_BASE`. These lines go to the Torque output file and are repeated in `job_log.txt`.
  - Nothing else changed: no change to the C sources, `build.sh`, PBS resource requests or experiment steps. No sudo/chmod. pbsdsh remains the only remote launcher.
- **Tests performed:** none (static review only).
- **Open question for next run (answered by job 33086, see below):** if `id` in the job shows a user other than student4, results will be in that account's home. The student may not be able to read them from the student4 login. In that case, decide together (e.g. `RESULTS_BASE` on a folder both can use, or ask the admins how the wrapper maps accounts).

## 2026-11-28 — Job 33086 (02_verbs_experiments.pbs) failed at the pbsdsh shared-storage test (run by student)
- **PBS job ID:** 33086. Reached the new output-directory logic.
- **Facts from the job output (reported by student, ✅ VERIFIED by job output):**
  - job identity: **`student3` (uid=1004, gid=1004)**, `HOME=/home/student3` — jobs submitted from the student4 login run as student3 on this cluster;
  - results folder chosen: `/home/student3/odp_results/verbs_33086`;
  - nodes: `compute00.local`, `compute01.local`;
  - pbsdsh error: `invalid option -- 'h'`; this cluster's pbsdsh usage: `pbsdsh [-n node_index][-s][-v][-o] -- program [args...]`.
- **Fix (`cluster_scripts/lib_pair.sh` only):**
  - node selection: `NODE_A` = the node the job script runs on (matched in `$PBS_NODEFILE`; previously the alphabetically first node, which is not guaranteed to be the server node); `NODE_B` = host of the first `$PBS_NODEFILE` line that belongs to another node; `NODE_B_INDEX` = that line number − 1. The slot count per node (`uniq -c $PBS_NODEFILE`) is printed.
  - all remote launches now use `pbsdsh -n <NODE_B_INDEX> -s -- /bin/bash -c "<command>"` (launch test and `run_remote`; the job scripts only use `run_remote`). No `-h`, no SSH.
  - launch/shared-storage test: the pbsdsh task writes its `hostname` into `<results folder>/.launch_test`; node A waits up to 10 s (NFS delay) for the file, then checks that the hostname in it is NODE_B (so a wrong index is detected, not silently used). pbsdsh exit code and messages are saved in `pbsdsh_test.log` and printed on failure.
  - Job scripts, C sources, build.sh, PBS resource requests and experiment steps unchanged. Results stay outside the repository; identity/results diagnostics unchanged.
- **Static check:** every `pbsdsh` call in `cluster_scripts/` uses only `-n`, `-s`, `--` (2 call sites, both in lib_pair.sh). POSIX syntax kept (awk/sed/uniq/cut only).
- **Tests performed:** none (static review only).
- **Open issue (not fixed, needs student decision):** because jobs run as **student3**, results are written to `/home/student3/odp_results/...`. Whether the student4 login can read that folder is unknown — check with `ls -ld /home/student3 /home/student3/odp_results` on the login node.
- Files changed: `cluster_scripts/02_verbs_experiments.pbs`, `cluster_scripts/03_mpi_level_experiments.pbs`, `cluster_scripts/lib_pair.sh`, the three documentation files.
- Tests performed: static review only (no execution).
