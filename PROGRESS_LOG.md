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
- **Open issue (answered 2026-11-28 by job 33090 follow-up: NOT readable by student4):** because jobs run as **student3**, results are written to `/home/student3/odp_results/...`. Whether the student4 login can read that folder is unknown — check with `ls -ld /home/student3 /home/student3/odp_results` on the login node.

## 2026-11-28 — Job 33090 (02_verbs_experiments.pbs) COMPLETED (run by student)
- **PBS job ID:** 33090. **Facts reported by the student (from the job output; raw files not yet in the project):**
  - node A `compute00.local`, node B `compute01.local`, HCA `mlx5_0`, firmware 10.10.5020;
  - results directory `/home/student3/odp_results/verbs_33090`;
  - all steps ran: build (both `verbs_pingpong` and `proto_bench` compiled), probe, registration cost, 4-scheme smoke tests, verbs latency, bandwidth, separate-buffer runs, per-iteration/RNR sweep, perftest cross-check;
  - smoke tests: VALIDATION PASS for pin, xodp, basic, optimal;
  - probe: `PROBE_IMPLICIT_REG=OK` on both nodes **but** `implicit_bit=0`.
- **Status of analysis:** NOT STARTED — the raw files are not accessible: `/home/student3` gives `Permission denied` to the student4 login.
- **Interpretation rule recorded now (before seeing data):** a successful implicit registration with `implicit_bit=0` means the driver *accepted* the call; it does **not** by itself establish that the HCA officially supports implicit ODP (the capability bit says it does not; UCX's own rule also excludes FW < 12.21). Evidence of *working* implicit ODP must come from data transfers through the implicit key (iodp runs completing, smoke basic/optimal with `key=implicit` passing validation, ODP page-fault counters increasing). Even then it is "works on this system", not "supported by the vendor".
- **Export method prepared:** `cluster_scripts/04_export_results.pbs` (new). It runs as student3, reads the folder only, prints a per-file manifest (bytes + sha256) and a base64 tar.gz of the folder into the PBS output file, which the student4 login can read. Compiled programs are excluded; `bin/build.log` is included.
- **Files the job SHOULD have produced (derived from the scripts; to be compared with the manifest):**
  - `job_log.txt`, `pbsdsh_test.log`, `.launch_test`, `limits.txt`, `bin/build.log`
  - `probe_nodeA.txt`, `probe_nodeB.txt`, `reg.txt`
  - `smoke_{pin,xodp,basic,optimal}.{server,client}.txt` (8)
  - MODES = `pin odp iodp` (probe OK on both nodes) →
    `lat_{pin,odp,iodp}_rep{1,2,3}.{server,client}.txt` (18), `bw_{pin,odp,iodp}_rep{1,2,3}.{server,client}.txt` (18),
    `sep_{pin,odp,iodp}.{server,client}.txt` (6), `iter_{pin,odp,iodp}_rnr{1,7,12,14,17}.{server,client}.txt` (30)
  - if perftest present: `perftest_help.txt`, `perftest_send_lat_pin.{server,client}.txt`, and only if `--odp` is supported `perftest_send_lat_odp.{server,client}.txt`
  - expected total ≈ 87–92 files (excluding the 2 binaries).
- **Next action:** student locates the job-output file of 33090 (confirms the output-file channel), pushes, submits the export job, decodes and verifies the archive, copies it to the laptop project folder `results/verbs_33090/`. **→ superseded 2026-12-01 (see next entry): export ON HOLD.**

## 2026-12-01 — Project audit under new working rules (assistant)
- **New instructions from student:** assistant is primary developer; may use local git with already-configured authentication (no credentials ever read or printed); cluster work strictly inside `/home/student4/BT2024105/`; never access `/home/student3`; no chmod/chown/sudo/SSH-bypass; `qsub -v` not verified (known-good: `qsub cluster_scripts/02_verbs_experiments.pbs`); approval needed before job submissions, pushes of significance, deletions; new file `CHATGPT_HANDOVER.md` required.
- **Local checks run (read-only):**
  - `git branch -vv` → `master` at `5303d0f` tracking `origin/master`.
  - `git log` → 5303d0f, 7ecad13, 05ee231, 138bd75, 3c1622c, 6958113.
  - `git remote -v` → correct repository URL (fetch/push).
  - `git status --short` → uncommitted: `DECISIONS.md`, `PROGRESS_LOG.md`, `PROJECT_STATE.md` (edits of 2026-11-28) and untracked `cluster_scripts/04_export_results.pbs`.
  - `git ls-remote --heads origin` (no prompt) → GitHub `master` = `5303d0f…` → **local and GitHub in sync**; read access works. Push access not yet tested.
  - Credential scan of project files (private-key headers, GitHub tokens, `password=`, `token=`, AWS keys) → **nothing found**.
  - No result files exist in the local project.
- **Findings:** job 33090 completed (facts relayed by student, see 2026-11-28 entry); numerical results unavailable; `PROJECT_STATE.md` was stale (still said "no measurements", "never compiled") → rewritten as the consistent main status record.
- **Blocker identified:** D-021 (job identity student3 vs. BT2024105-only rule). `04_export_results.pbs` put ON HOLD.
- **Files changed:** `PROJECT_STATE.md` (rewritten), `PROGRESS_LOG.md`, `DECISIONS.md` (D-021), new `CHATGPT_HANDOVER.md`. No code changed, nothing committed/pushed, no job submitted.
- **Next action:** student runs read-only checks inside BT2024105 (repo root, commit, location of `odp_verbs.o33090`), and decides D-021.

## 2026-12-01 — SSH access, cluster inspection, job 33090 output, wrapper investigation (assistant)
- **SSH:** student created key `~/.ssh/nhpc_key` and installed it; assistant connects with `ssh -o BatchMode=yes -i ~/.ssh/nhpc_key nhpc` (user student4, host master.local). No credentials read or stored. (Earlier test with `id_rsa`: server accepted the key but it is passphrase-protected; Windows ssh-agent disabled, could not be enabled without admin.)
- **Cluster repo (read-only):** `/home/student4/BT2024105/Designing_…_ODP_`, branch master, HEAD `5303d0f`, origin = correct GitHub URL, no local changes/untracked files. git 1.8.3.1. BT2024105 also contains older pre-project files (mvapich_*.pbs, RDMA.cpp, `system_audit_output.txt`, …). No PBS output files inside BT2024105.
- **`system_audit_output.txt` read** (inside BT2024105): confirms CentOS 7.4.1708, kernel 3.10.0-693, 2×E5-2630 v4 (40 threads), 125 GB, Connect-IB FW 10.10.5020, port 4X 10 Gb/s, MTU 4096, `general_odp_caps: ODP_SUPPORT` only, RC ODP send/recv/write/read, UD send, ODP `max_size 0x10000000` (256 MB), MLNX_OFED 4.3-1.0.1.0. Sanitisation recommendation: D-023.
- **Job 33090 PBS output (approved read-only access to this one file):** identified by name/size/time metadata only, then confirmed by its `PBS_JOBID` line: `/home/student4/.pbs_route/output/student4_20261128_071248_528175897.out` (13 310 B) and `.err` (0 B). Job ran 2026-11-28 06:34:45–06:37:07 on compute00 (A) + compute01 (B, pbsdsh index 20). Key content:
  - repo found via the documented-path fallback (PBS_O_WORKDIR = `/home/student4/.pbs_route/scripts`, REPO_DIR unset); job identity student3; results `/home/student3/odp_results/verbs_33090` (92 entries listed at the end).
  - build OK; flags `-DHAVE_VERBS_EXP -DHAVE_EXP_QUERY -DHAVE_EXP_ATTR_RESERVED -DHAVE_EXP_ODP_IMPLICIT_BIT -DHAVE_EXP_ODP_MAX_SIZE -DHAVE_EXP_REG_MR -DHAVE_EXP_IMPLICIT_MR_SIZE -DHAVE_EXP_PREFETCH -DHAVE_IBV_ACCESS_ON_DEMAND`.
  - probe (both nodes): `general=0x1, rc=0xf, implicit_bit=0, odp_max_mr=268435456`, `PROBE_IMPLICIT_REG=OK errno=0`, `PROBE_EXPLICIT_REG=OK`; `ulimit -l` unlimited on both.
  - registration cost, node A, 5 repetitions (µs):

    | size | pin reg | pin dereg | odp reg | odp dereg |
    |---|---|---|---|---|
    | 4 KB | 32.56 (first 83.44) | 14.14 | 503.17 | 58.19 |
    | 16 KB | 16.17 | 8.30 | 475.90 | 56.97 |
    | 64 KB | 20.94 | 11.97 | 480.50 | 57.96 |
    | 256 KB | 26.07 | 12.04 | 485.38 | 58.38 |
    | 1 MB | 55.74 | 22.88 | 491.37 | 59.62 |
    | 4 MB | 181.65 | 137.42 | 529.88 | 70.78 |
    | 16 MB | 622.14 | 651.77 | 581.24 | 111.28 |
    | 64 MB | 1992.56 | 2179.53 | 723.03 | 227.31 |
    | 256 MB | 6654.17 | 7447.14 | 1341.50 | 673.70 |
    | implicit (whole space) | — | — | 8.94 (1 sample) | 0.58 |
  - smoke tests (quick, ≤1 MB): VALIDATION PASS ×4 (both roles), 6 291 453 bytes checked per side, 0 errors. SUMMARY (client): pin regs 14 / hits 3936 / pinned 14 655 488 B / VmPin 16 636 kB; xodp regs 14 / pinned 10 526 720 B / ODP 4 128 768 B / VmPin 12 604 kB / prefetches 3948, 0 failed; basic key=implicit regs 0 / pinned 0 / VmPin 2 324 kB / copied 1 430 681 600 B; optimal key=implicit regs 0 / pinned 0 / VmPin 2 460 kB / prefetches 3950, 0 failed / copied 72 316 928 B.
  - steps 4–8: every run `ok` (9 lat, 9 bw, 3 sep, 15 iter runs, perftest pin + odp) — numbers only in per-run files (not accessible).
- **Wrapper investigation (read-only):** `type -a qsub` → `/home/student4/bin/qsub` (bash wrapper) then `/opt/pbs/bin/qsub`; wrapper read in full (see D-022); `~/.pbs_route/output` is `drwxrwxrwx`; `qstat -Bf` → PBS Professional 14.0.1; queue `workq` enabled/started, ACLs not visible. Listing of `~/.pbs_route/output` restricted to names/sizes/times; no other job's file content was read except the `PBS_JOBID` line of the one candidate.
- **Corrections to earlier docs:** batch system is PBS Pro 14.0.1 (not Torque); `qsub -v` was never supported by the wrapper; the job shell is `/bin/sh` because the wrapper writes `#!/bin/sh`.
- **Files changed:** `PROJECT_STATE.md` (rewritten), `PROGRESS_LOG.md`, `DECISIONS.md` (D-022, D-023), `CHATGPT_HANDOVER.md`.
- **Next action:** student approves/declines D-022 routing change and chooses re-run of job 02 vs. one-time copy of 33090 data.
- **Git:** commit `b63acacabdceb47bdd13deb20acdd57597e9f0ed` "Update project documentation: job 33090 findings, qsub wrapper analysis, handover file" (4 MD files; IP address and instructor name removed before committing; no co-author trailer) pushed `5303d0f..b63acac`.

## 2026-12-01 — D-022 implemented, job 02 re-run as job 34026, results analysed (assistant; approved by student)
- **Pre-checks (read-only):** `~/.pbs_route/output` = `drwxrwxrwx student4:student4`, no ACL entries; `odp_results` did not exist; student3-created folders there are `drwxrwxr-x` (readable by student4); student4 umask 0002; `qsub` in non-interactive SSH resolves to the wrapper; `/home` 99 % full (188 GB free).
- **Code change (D-022):** `lib_pair.sh` results base = `${PBS_O_WORKDIR%/scripts}/output/odp_results` only (requires PBS_O_WORKDIR `*/.pbs_route/scripts`), `umask 022` in the job and in every pbsdsh task; the HOME / passwd-home candidates were removed; job stops if the area is not writable. `02`/`03` job scripts: no `test -w $HOME`, comments/hints say `qsub <script>` (no `-v`). Experiment parameters unchanged. Local checks: `bash --posix -n` OK, no CR line endings.
- **Sanitised audit:** `evidence/system_audit_output.sanitized.txt` created by redacting while copying (hostname, node/sys GUIDs, board_id, LIDs, GID, module srcversion/sig_key); a first attempt was discarded because an IP-address rule corrupted package version strings and the header contained a user path; final diff vs original shows only the intended lines.
- **Git:** commit `686c9e3a3616ba1c217a1e52e9b17b7e9766174a` "Write results to the qsub wrapper output area (D-022); add sanitized system audit" (3 scripts + sanitised audit) pushed `b63acac..686c9e3`; cluster repo fast-forwarded (`git pull --ff-only`) to `686c9e3`, no local changes, `sh -n` OK.
- **Job 34026** submitted once: `/home/student4/bin/qsub cluster_scripts/02_verbs_experiments.pbs` from the repo root → `34026.master.local`, log `/home/student4/.pbs_route/output/student4_20261201_212155_807324595.out` (`.err` empty). Left the queue after ~240 s; job log 20:43:55–20:46:12 (compute-node clock, ~38 min behind login node). Identity student3; results folder `/home/student4/.pbs_route/output/odp_results/verbs_34026` (95 files, all readable by student4); pbsdsh test OK (index 20 → compute01); every run `ok`.
- **Copy:** `tar` over SSH (executables excluded) → local `results/verbs_34026/` (92 entries = exactly the expected file list). Not committed.
- **Analysis:** `python -I analysis/collect.py results/verbs_34026` → `analysis/csv/*.csv` (no errors.csv); `analysis/plot.py` → `analysis/figures/` (Fig. 6 plot restyled: line style = mode, colour = RNR code). Report: `reports/JOB_34026_VERBS_RESULTS.md`. Key measurements:
  - registration (µs, node A, 5 reps): pin 29.8 (4 KB) … 6 671.8 (256 MB); explicit ODP 546.0 … 1 587.1; implicit 5.90 (1 sample).
  - latency medians identical across pin/odp/iodp; ODP first iteration 1.4–2.6 ms at 1 B and at ≥ 8 KB (pin ≤ 27 µs below 1 MB).
  - Fig. 5: per side 1 fault event and size/4 KB pages (1,1,2,4,16,64,256 for 2 B…1 MB) for odp and iodp; 0 for pin. iodp also 2–8 `num_invalidations` (0 pages).
  - Fig. 6 (1 MB, it.1): odp 1 090 / 1 283 / 2 059 / 2 968 / 3 750 µs and iodp 1 923 / 2 010 / 2 902 / 3 963 / 5 785 µs for RNR codes 1/7/12/14/17; pin 276–278 µs; it.2+ 270.5 µs everywhere.
  - bandwidth (MB/s): 8 KB pin 3 658 vs odp 2 714 / iodp 2 717; 1 MB 3 966 / 3 940 / 3 944; peak 3 966.
  - perftest: 2 B 1.06 µs, 1 MB 267.6 µs, pinned = `--odp`.
  - smoke tests PASS ×4 (same SUMMARY values as 33090).
- **Corrections:** link speed is 4X × 10 Gb/s per lane, ~3.97 GB/s measured (not "SDR ~1 GB/s"); D-024 added.
- **Files changed:** `cluster_scripts/lib_pair.sh`, `02_…pbs`, `03_…pbs`, `evidence/system_audit_output.sanitized.txt` (committed `686c9e3`); `analysis/plot.py`, `.gitignore`, 4 MD files (this commit); new local-only: `results/verbs_34026/`, `analysis/csv/`, `analysis/figures/`, `reports/JOB_34026_VERBS_RESULTS.md`.
- **Next action:** approval to commit the report (and optionally figures), and to submit job 03 once.
- **Git:** commit `eb799bf8f66b5ab1ed13c41c6d1b369244f491a2` "Document job 34026 verbs results; fix Fig. 6 plot style; ignore generated data" (4 MD files, `analysis/plot.py`, `.gitignore`) pushed `686c9e3..eb799bf`. (This line itself is committed with the next change.)

## 2026-12-01 — Report figures prepared; job 03 run once as job 34027 and analysed (assistant; approved by student)
- **Figures for the 34026 report:** checked visually; added a direct paper-Fig.-5 plot (`fig5_pages_loaded.png`, pages loaded by ODP faults, sender + receiver, from sysfs counters) to `analysis/plot.py`; copied the 6 figures the report uses into `reports/figures_34026/` and linked them from a new "Figures" section of `reports/JOB_34026_VERBS_RESULTS.md`. `analysis/figures/` stays git-ignored scratch.
- **Job 03 review (before submit):** measures OSU-style latency/bandwidth 1 B–4 MB for pin/xodp/basic/optimal × 3 reps + Optimal without prefetch; results to the D-022 area; server on node A, client via `pbsdsh -n <index>` on node B; no `/home/student3` access (HOME only printed), no system changes. Cluster repo fast-forwarded to `eb799bf`, no local changes, `sh -n` OK, no queued jobs, no existing `mpi_*` results.
- **Job 34027** submitted once: `/home/student4/bin/qsub cluster_scripts/03_mpi_level_experiments.pbs` → `34027.master.local`, log `/home/student4/.pbs_route/output/student4_20261201_213334_629711408.out` (`.err` empty). Left the queue after ≤ 300 s; job log 20:55:33–20:58:49 (compute clock). 13 runs `ok`, VALIDATION PASS ×13 (25 165 821 B per side, 0 errors). Results `/home/student4/.pbs_route/output/odp_results/mpi_34027/` (34 files, readable by student4) → copied to `results/mpi_34027/` (executables excluded).
- **Analysis:** `collect.py results/verbs_34026 results/mpi_34027` (no errors.csv); `plot.py` extended: Fig. 11 plots now also show the ablation run (dotted, labelled), and `comparison_256KB.csv` gets ratio-to-Pin-down columns (a comma in the note column was removed after it broke the CSV). Report `reports/JOB_34027_PROTOCOL_RESULTS.md` (+ `reports/figures_34027/`). Key measurements (µs / MB/s, mean of 3):
  - latency 1 B: 1.75 / 1.77 / 1.78 / 1.79 (pin/xodp/basic/optimal); 16 KB: 9.13 / 9.13 / 9.18 / 9.19.
  - 32 KB: 14.70 / 29.00 / 14.08 / 29.11; 256 KB: 72.59 / 95.13 / 73.79 / 100.01; 1 MB: 271.76 / 343.93 / 272.60 / 725.87; 2 MB: 536.48 / 702.65 / 5 060.49 / 1 425.36; 4 MB: 1 064.97 / 1 426.73 / 3 146.85 / 1 981.48.
  - bandwidth 256 KB: 3 944 / 3 399 / 3 941 / 3 338; 4 MB: 3 967 / 3 672 / 3 950 / 2 972 (optimal rep 3: 1 648).
  - ablation (1 run): latency 32 KB 17.54, 64 KB 25.98, 4 MB 1 066.30; bandwidth 64 KB 288; eager-range spikes 1 B 46.33, 4 KB 122.06 (start-up prefetch also disabled).
  - SUMMARY per run: pin 18 regs / 27 456 hits / 27 238 400 B pinned / VmPin 28 924 kB; xodp 18 / 27 456 / 10 526 720 B pinned + 16 711 680 B ODP / 12 604 kB; basic 0 / 0 / 0 / 2 324 kB, copied 29 196 595 386 B; optimal 0 / 0 / 0 / 2 460 kB, 27 474 prefetches, 0 failures.
  - ODP counters: ODP schemes show ~2 000–3 300 invalidated pages and repeated faults at ≥ 1 MB (e.g. optimal 1 MB 98–134 faults; basic 4 MB 765 faults / 3 063 pages); pin none.
- **Conclusion recorded (D-025):** ≤ 16 KB equality and registration-cache-free / zero-pinning properties agree with the paper; the paper's rendezvous ordering (Optimal ≈ Pin-down, Basic worse) is not reproduced on our system.
- **Files changed (local):** `analysis/plot.py`, `reports/JOB_34026_VERBS_RESULTS.md`, `reports/figures_34026/*`, `reports/JOB_34027_PROTOCOL_RESULTS.md`, `reports/figures_34027/*`, 4 MD files. Not committed yet (student asked to see the list first).
- **Next action:** student confirms the commit list; decides on D-025 follow-ups.

## 2026-12-01 — Reports committed; follow-up experiments (a) and (b) run once each and analysed (assistant; approved by student)
- **Git:** commit `400a874cc800ce97d90d4b47c0305af318bd00bd` "Add job 34026/34027 result reports and figures; Fig. 5 page plot and ratio table in plot.py" — exactly the 16 approved files (2 reports, 6 + 3 figure/CSV files, `analysis/plot.py`, 4 MD files); pushed `eb799bf..400a874`; no co-author trailer.
- **Code for the follow-ups:** `src/verbs_pingpong.c` (`-t prefetch`: 200 timed calls on mapped pages, 20 on fresh `mmap` buffers, explicit and implicit keys, 4 KB–4 MB); `src/proto_bench.c` (`-P` = no per-message prefetch only, new `-N` = no start-up prefetch); `cluster_scripts/lib_pair.sh` (`results_init` split from `pair_init`, behaviour of jobs 02/03 unchanged); new `cluster_scripts/05_kernel_prefetch_diag.pbs`, `06_prefetch_ablation.pbs`; `analysis/collect.py` excludes `nopf` runs from scheme averages. Checks: `bash --posix -n` OK for all job scripts; compile-only check on the login node (`gcc -std=gnu99 -Wall -fsyntax-only` with the build flags, in a temporary folder inside BT2024105 that was removed afterwards) → all three C files OK, no warnings.
- **Git:** commit `cdfe74f8bc9585289c0d02e454e4b15ed2580e36` "Add prefetch timing test, split -P/-N prefetch options, follow-up jobs 05/06 (D-025)" pushed `400a874..cdfe74f`; cluster repo fast-forwarded to `cdfe74f`, clean, `sh -n` OK, queue empty, no existing diag_/ablation_ folders.
- **Jobs (each submitted once, wrapper, from repo root):**
  - **34029** (a) `05_kernel_prefetch_diag.pbs`, log `/home/student4/.pbs_route/output/student4_20261201_221154_529585924.out` (`.err` empty), compute00; results `…/odp_results/diag_34029/`.
  - **34030** (b) `06_prefetch_ablation.pbs`, log `/home/student4/.pbs_route/output/student4_20261201_221154_834082890.out` (`.err` empty), compute00 + compute01; 9/9 runs ok, 9/9 VALIDATION PASS; results `…/odp_results/ablation_34030/`.
  - Both left the queue within 220 s. Copied locally to `results/diag_34029/` (7 entries) and `results/ablation_34030/` (57 entries), executables excluded, uncommitted.
- **Measurements:**
  - kernel (compute00): `numa_balancing=1`, scan period 1–60 s, scan size 256 MB; THP `enabled=always`, `defrag=always`; `zone_reclaim_mode=0`; numactl not installed.
  - prefetch call median (µs), mapped / fresh: explicit 4 KB 6.05/7.73, 64 KB 0.67/13.48, 1 MB 0.58/48.66, 4 MB 159.98/197.62; implicit 4 KB 6.74/5.41, 64 KB 8.21/7.90, 1 MB 30.61/37.52, 4 MB 0.92/157.17; 0 failures.
  - ablation latency (µs, pin / optimal / optimal w/o per-message prefetch): 32 KB 14.68 / 27.47 / 17.45; 256 KB 72.57 / 101.10 / 75.39; 1 MB 271.54 / 740.14 / 273.78; 2 MB 536.44 / 1 382.03 / 1 646.50; 4 MB 1 064.98 / 1 963.11 / 1 403.41. Bandwidth w/o prefetch = pin (e.g. 1 MB 3 962 vs 3 963 MB/s); with prefetch 3 499.
  - 1 MB ODP counters: with prefetch 126–145 faults, 3 082 invalidated pages; without prefetch 2 faults, 0 invalidated pages. 4 MB: ~3 000 invalidated pages in both variants.
  - `/proc/vmstat` per run per node: `numa_pte_updates` 10 841–13 569, `numa_hint_faults` 1 818–2 916 (all configurations), `numa_pages_migrated` 0, `thp_split` 0, `thp_fault_alloc` ≈ 7.
- **Analysis files:** `analysis/plot_followup.py` (new) → `followup_ablation_ratio.png`, `followup_prefetch_cost.png`; report `reports/FOLLOWUP_34029_34030_RESULTS.md` (+ `reports/figures_followup/`, incl. `kernel_settings_compute00.txt`); update note added to `reports/JOB_34027_PROTOCOL_RESULTS.md`; `reports/FINAL_REPORT_OUTLINE.md` created.
- **Not committed yet** (waiting for the student's OK on the file list): the new reports/figures, `analysis/plot_followup.py`, the 4 MD files.
- **Next action:** student approves the commit list; then write the final report from the outline.
- Files changed: `cluster_scripts/02_verbs_experiments.pbs`, `cluster_scripts/03_mpi_level_experiments.pbs`, `cluster_scripts/lib_pair.sh`, the three documentation files.
- Tests performed: static review only (no execution).

## 2026-12-05 — MPI-level implementation in MVAPICH2 2.3.7 (assistant; autonomous mandate from student)
- **Git (student):** `3bbe4ea` "Add follow-up results (jobs 34029/34030) and final report outline" (12 files incl. `cluster_scripts/04_export_results.pbs`, which is obsolete and must not be run).
- **Phase 1 checks (login node, read-only):** internet OK (MVAPICH2 2.3.7 tarball 21 MB); gcc/g++/gfortran 4.8.5, autotools present; `/opt/pbs/include/tm.h` + `libpbs.so` (tm_init, tm_spawn) present; system MPIs: OpenMPI 1.10/2.1.1/4.0.0rc5, MPICH 3.2.1, MVAPICH2 2.0 module; `/home` 99 % full (182 GB free), no quota. Decision D-027: patch MVAPICH2 2.3.7.
- **Source:** downloaded locally to `third_party/` (git-ignored), sha256 `fdd971cf36d6476d007b5d63d19414546ca8a2937b66886f24a1d9ca154634e4`; local git baseline "pristine"; patch generated with `git diff pristine`.
- **Build script** `mpi/build_mvapich2.sh` (`99703d5`, `368ba86`): downloads+verifies tarball into `/home/student4/BT2024105/mpi_work/src`, keeps it as a git repo (pristine tag), applies `mpi/patches/*.patch`, configures `--with-device=ch3:mrail --with-rdma=gen2 --with-pm=hydra --with-pbs=/opt/pbs --enable-fortran=all LIBS="-lcrypto -lpthread"`, `nice make -j6`, installs to `mpi_work/install`.
  - Problems met: (1) hydra dropped the PBS launcher because `libpbs` needs `-lcrypto -lpthread` → fixed; (2) a build started with nohup/setsid was killed when the SSH session ended, and a second run deleted the build dir under it (two concurrent builds of ours) → builds now run in one held-open SSH session; (3) final build: `BUILD OK`, `checking for tm_init in -lpbs... yes`, launchers `ssh rsh fork slurm ll lsf sge pbs manual persist`, OSU micro-benchmarks 5.9 installed; 0 warnings in patched files.
- **Patch** `mpi/patches/0001-odp-registration-modes.patch` (9 files, +480 lines): `MV2_ODP_MODE`, implicit key, dreg bypass, vbuf pools on the implicit key, peak pinned accounting, `MV2_ODP_STATS`, ZSR (Optimal) — see D-027.
- **Correctness test** `mpi/tests/mpi_odp_check.c` (fresh buffer ping-pong, 16-message windows, unexpected messages, 1 B–4 MB, full pattern check) and job `cluster_scripts/07_mpi_odp_smoke.pbs` (4 schemes × check + quick osu_latency + quick osu_bw, `mpiexec -launcher pbs`).
- **Smoke jobs:**
  - **35248** (`e6db0ec`/`835a356`): pin and explicit PASS (0 errors) + OSU ran; basic and optimal crashed at the first eager message (SIGSEGV; "remote invalid request") → cause: SRQ receives cannot be ODP on Connect-IB; also implicit key created without remote access (RDMA not possible). VmPin read after MPI_Finalize was 0 → changed to peak tracking.
  - **35249** (`970245d`, `MV2_USE_SRQ=0`): pin, explicit PASS; basic: all sizes 1 B–4 MB 0 errors, OSU latency/bw ran, but the final collective failed with an RDMA write "remote access error" → zero-copy shared-memory collectives use RDMA → `MV2_USE_ZCOPY_BCAST=0 MV2_USE_ZCOPY_REDUCE=0` + guard; optimal hung in the rendezvous range (5-min timeouts).
  - **35250** (`06c5653`): **pin, explicit and basic: MPI_ODP_CHECK PASS (0 errors), OSU latency/bw ran**. Peak pinned (check run, per process): pin 64.6–66.7 MB (VmPin 71–73 MB), explicit 21.4 MB (VmPin 29 MB), basic 0 B (VmPin 8.3 MB). Optimal failed with "MPIDI_CH3_Rndv_transfer: unknown protocol" → diagnosed: the flow list called the rput push again after the ZSR completion handler had sent the FIN → duplicate FIN → request freed twice.
  - Fix `5e474fc`: the completion handler only marks the send done; the next push sends the FIN exactly once. Rebuild + smoke job pending.

## 2026-12-05 (later) — Optimal fixed and validated; MPI-level experiments (assistant; autonomous mandate)
- **Smoke job 35251** (library at `42b0ad0`, incl. duplicate-FIN fix `5e474fc`): **all four schemes MPI_ODP_CHECK PASS**, OSU latency/bw complete. ZSR counters non-zero (e.g. bw run: 8 448 zero-copy sends, 8 448 receives). Observation: OSU's first size (1 B) showed ~1.4 ms in implicit modes with only 10 warm-up iterations (first-touch of the vbuf pools) — gone with 200 warm-ups in job 35252.
- **New:** `mpi/tests/mpi_first_iter.c` (fresh-buffer first vs steady iteration; 64-buffer round robin), `cluster_scripts/08_mpi_odp_experiments.pbs` (6 variants × check + 3× osu_latency + 3× osu_bw + first_iter), commit `3c200e7`. Compile-checked on the login node, submitted once.
- **Job 35252** (~8 min, compute00+01): 48/48 runs exit 0, 6/6 checks PASS, repetitions within ~2 %. Analysis `analysis/mpi_analyze.py` → `reports/JOB_35252_MPI_RESULTS.md` + `reports/figures_mpi_35252/`.
  - Reproduced: registration-cache elimination (1 registration/process, 0 lookups vs Pin-down 114 registrations + 16 002 hits); pinned memory (Pin-down peak 100.7 MB, Explicit 20.4 MB vbufs, Basic/Optimal 0); small/medium latency (implicit 0.85–1.01× Pin-down ≤ 64 KB); Explicit-ODP = Pin-down (1.00–1.01×).
  - Not reproduced: Optimal (paper design, with prefetch) ≈ Pin-down for large messages — measured 1.36–2.04× latency, 0.67–0.85× bandwidth at 256 KB–4 MB. Without per-message prefetch (our ablation) 1.04–1.06× at 256 KB/4 MB but 1.71× at 1 MB.
  - Partially reproduced: Basic vs Optimal (Optimal better bandwidth at 1–4 MB, worse latency); first-iteration cost (Basic 2× at 4 KB, small elsewhere).
  - Open (unproven): 1 MB outlier for all implicit variants and slow 64-buffer runs for ODP variants (incl. Explicit-ODP at 256 KB–1 MB) fit repeated invalidations (NUMA balancing, D-026).

## 2026-12-05 (evening) — "maximum faithful reproduction" mandate: audit, diagnosis, applications (assistant)
- **Paper re-read** (text extracted with a stdlib script) → `reports/PAPER_AUDIT_CHECKLIST.md` (every table/figure/mechanism with status R/IM/MM/NI/BL).
- **Patch `7184d67` + `dfb03e7`:** node ODP/HCA counter deltas in `MV2_ODP_STATS`; ZSR prefetch modes 2 (sender at RTS) and 3 (async helper thread); `MV2_ODP_MEMPOLICY=local`. Builds clean (0 warnings in patched files).
- **Job 35253 (job 09, RNR × prefetch, 9 variants):** 54/54 runs OK, 9/9 checks PASS. RNR timer 0.01 ms and async prefetch each close a large part of the Optimal gap; counters: ODP schemes ~230–300 faults and ~10 invalidations per latency run (≈1/s), Pin-down 0; Basic 6 402 vs Optimal 719 faults in the bandwidth run (paper: Optimal has fewer page faults than Basic — confirmed).
- **NPB:** downloaded NPB 3.4.2 (442 KB, approved), built 24 binaries (gfortran-4.8 `ieee_is_nan` fix, D-030). Smoke job 35254 stopped (binaries in a mode-700 dir) → copy to `npb/bin`; **job 35255: 32/32 runs (8 benchmarks × 4 schemes, class A, 64 ranks) verification SUCCESSFUL.** Basic/Optimal much slower on FT/IS/LU (e.g. LU 7.6 s → 34/41 s); counters: tens of thousands of invalidations/faults per node.
- **Graph500 3.0.0** downloaded (341 KB) and built. **AWP-ODC-OS:** master GPU-only; develop branch has a CPU version (D-030).
- **Jobs 35256/35257** (micro variants with mempolicy/malloc retention; NPB class-A variants): all correctness checks PASS/SUCCESSFUL, but both ran on compute00 at the same time → timings invalid (D-031); scripts now request whole nodes and log node sharing. NPB variants (indicative only): mpl+mma cut LU 41 s → 7 s, SP 28 s → 12 s.
- **Job 35258 (ZSR multi-rank diagnosis):** ZSR enabled in all ranks but 0 zero-copy sends: MVAPICH2 2.3.7's eager threshold on Connect-IB is 128 KB, so NPB/alltoall messages were eager → Optimal ≡ Basic. Decision D-032: 16 KB eager threshold (paper's split) for all schemes.
- **Submitted:** 35259 (job 11: 4 paper schemes + tuned variants, 16 KB eager, whole nodes), 35260 (job 12: NPB class A, same variants).

## 2026-12-05 (night) — paper-faithful Optimal completion (D-034) (assistant)
- Job 35259 (job 11, 16 KB eager, whole nodes): 60/60 runs OK, 10/10 checks PASS. Latency ratio to Pin-down: Optimal (paper, blocking prefetch) 2.25× at 16 KB, 1.62× at 1 MB, 1.41× at 4 MB; Optimal without prefetch + rnr1/mpl/mma 1.36×, 1.02×, 1.00×. Basic 1.22×/1.49×/1.38× (tuned 1.03× at 1 MB).
- Gap found: our Optimal used a FIN message; the paper does not → patch `0e61e95` (no-FIN default, `fin` variant), MVAPICH2 rebuilt (BUILD OK).
- Job 35260 could never start (4 × 40 cpus requested; only 3 nodes have 40) → deleted; all jobs now use exclusive placement (D-034).
- Submitted job 35262 (job 14: FIN vs no-FIN Optimal, with prefetch modes).
- **Job 35262 (job 14)** analysed → `reports/JOB_35262_ZSR_COMPLETION.md`: no-FIN Optimal PASS; the Optimal gap, the 1 MB bump, the 64-buffer slowdown and the prefetch overhead each have a measured cause (blocking prefetch, RNR timer, OS invalidations); with variants Optimal is 1.00–1.04× Pin-down from 256 KB.
- **Job 35263 (job 12, NPB class A, 64 ranks, 10 variants):** 80/80 verification SUCCESSFUL (incl. no-FIN Optimal). Times (s) for Pin-down / Basic / Optimal: FT 0.35 / 157.5 / 16.9, IS 0.20 / 17.9 / 21.6, LU 5.5 / 24.9 / 25.6. Tuned variants cut LU to 5.0 (Basic) and 6.8 (Optimal pf3) but not FT/IS (126 k faults, almost no invalidations) → D-035.
- **Pinned memory (Fig. 13 style, sum over 64 processes, class A):** Pin-down 715–3 783 MB (`pinned_bytes_peak`), Explicit-ODP similar (vbufs and user buffers), Basic/Optimal 0 MB.
- **Graph500 smoke 35264:** hang on ≥ 2 nodes → job 17 (35267) stacks → D-036. **AWP smoke 35265:** crash (missing per-rank mesh files), core dumps removed by job 98 (35266); rerun 35268 ran but computed nothing (1 OpenMP thread) → D-036.
- **Patch:** prefetch of vbuf regions under implicit ODP (D-035), token `nvp`.
- **Job 35271 (job 18, NPB class A, vbuf prefetch D-035):** 72/72 verification SUCCESSFUL. Prefetching the vbuf regions removes the FT/IS collapse: Basic FT 88.1 s → 0.49 s (faults 191 k → 529), IS 17.5 → 0.49 s; Optimal FT 29.1 → 0.56 s, IS 17.6 → 0.49 s. Tuned variants (+ D-035): Basic and Optimal at or near Pin-down for all 8 benchmarks. Paper configuration still ~3× on LU/SP/BT (7–22 k invalidations per run: NUMA balancing + free()). Caveat: Pin-down times higher than in job 35263 (CG 3.6 vs 0.54 s) — our Graph500/AWP jobs ran on the other 4 nodes at the same time (shared switch); class-B measurement will run alone, 3 repetitions.
- **Graph500 smoke 35269** (`MV2_USE_SHMEM_COLL=0`, D-036): 8/8 runs validated (all 64 BFS roots). SCALE 22 mean BFS time: Pin-down 0.52 s, Explicit 0.53 s, Basic 0.72 s, Optimal 0.80 s (Optimal 10.5 M zero-copy sends).
- **AWP:** smoke 35270 (2 threads) timed out without output; diag 35272: 4 ranks × 2 threads on 2 nodes runs correctly (non-zero record); 1-rank runs need an unsuffixed mesh file (not used). Diag run 2 (35273) tests the smoke configuration.
- **AWP smoke 35274** (36 ranks × 2 threads, 6 × 6, 240³, 100 steps; 8 × 4 and 2 × 1 decompositions crash in AWP-ODC-OS, job 35273): 4/4 correct (receiver record md5-identical to Pin-down, 95 non-zero steps). s/step: Pin-down 0.267, Explicit 0.249, Basic 0.289, Optimal 0.250.

## 2026-12-06 — NPB class B measurement, documentation (assistant)
- Commit `093528e`: `analysis/app_analyze.py` (application tables, CSV, Fig. 12/13-style plots); `936aa60` fixes it for Graph500 folders.
- **Job 35302 (job 19, NPB class B, 64 ranks, 7 variants × 6 benchmarks × 3 reps, ran alone):** 126/126 verification SUCCESSFUL. Paper configuration: Basic/Optimal 1.0–3.0× Pin-down, FT 33.5× (Basic) / 5.35× (Optimal), with 20 k–665 k HCA faults and up to 327 k invalidations. Variants `rnr1_mpl_mma`: Basic 0.84–1.00×, Optimal `pf3` 0.98–1.12× (CG 1.38×), invalidations ≤ 30. Pinned memory: Pin-down 715–4 642 MB, implicit 0 MB, Explicit 715–3 454 MB (buffer pools pinned). Report `reports/JOB_35302_NPB_CLASS_B.md`.
- `reports/FINAL_TECHNICAL_REPORT.md` drafted; CHATGPT_HANDOVER.md, PAPER_AUDIT_CHECKLIST.md, PROJECT_STATE.md updated.
- Graph500 (job 21) and AWP (job 22) measurement jobs await the student's approval.
- Student approved job 21 (Graph500) and asked for a technical brief before job 22 (AWP) and a 128-process feasibility study. Brief: `reports/JOB22_AWP_BRIEF.md` (AWP-ODC-OS is a substitute: 2-D decomposition, 360³, not the paper's 3-D 512³ code). Feasibility: `reports/SCALE_128_FEASIBILITY.md`.
- **Job 35303 (job 21, Graph500 SCALE 22/24, 64 ranks, ran alone):** one repetition took 54 min (script estimate of 60 min for the whole job was wrong), so the 2 h walltime ended it during repetition 3; 31 runs completed, all validated; the interrupted run is kept as `*.walltime_killed.log` and not used. Basic 1.21–1.39× Pin-down, Optimal 1.40–1.51×; tuned Basic 0.98–1.04×, Optimal pf3 1.24–1.27×. Optimal's gap: ~666 k zero-copy 32 KB messages per process (AML aggregation), each with prefetch + second-QP overhead. Report `reports/JOB_35303_GRAPH500.md`.

## 2026-12-07 — Graph500 no-prefetch follow-up, Optimal overhead investigation, plans (assistant)
- The student approved one Graph500 run of `optimal_pf0_rnr1_mpl_mma` (job 23 → **35312**) and asked for plans for Graph500 SCALE 26 (128/256), NPB 128, AWP availability, and the Optimal overhead.
- **Job 35312:** both runs (SCALE 22, 24) hung before any rank finished `MPI_Init` (no start-up line from any of 64 ranks), on compute00/05/06/07. compute06/07 were never used by us before. Ended by the runner timeout and the walltime. **No result**, not resubmitted. Report `reports/JOB_35312_GRAPH500_PF0.md`; repeat prepared as `23b` (compute00–03).
- Another project (`BT2024001`) submits through the same student4 wrapper. Its jobs were in the queue; not ours, not touched, does not use our MPI.
- **Optimal overhead:** code analysis + `MV2_ODP_ZSR_LEAN` (zl) and `MV2_ODP_ZSR_TIMING` (zt), default off, built OK (D-037). Measurement job 28 prepared, not submitted. `reports/OPTIMAL_OVERHEAD_INVESTIGATION.md`.
- **Plans (not submitted):** `reports/EXECUTION_PLANS_128_256.md` covers jobs 24/25 (NPB 128) and 26/27 (Graph500 SCALE 26 at 128). 256 processes are not feasible (160 cores). A node launch check is a prerequisite.
- **AWP availability:** SCEC `cybershake-core` AWP-ODC-SGT (Fortran CPU, 3-D decomposition, BSD-3) is the closest verifiable public equivalent. It is not proven to be the paper's build (`reports/JOB22_AWP_BRIEF.md` §5b).
- **Job 35313 (job 29, start-up check of compute04–07, approved):**
  - compute07 refuses PBS task spawns (`error 15010 on spawn`, 6/6).
  - Every run including compute07 hung before start-up; compute04 ↔ compute06 passed the full Optimal data check.
  - This also explains job 35312.
  - `pbsdsh` did not return remote output, so the node facts and stacks were not captured.
  - D-038: compute07 excluded. 8-node plans blocked.
  - Stopped here as instructed, to report before jobs 23b and 28. Report `reports/JOB_35313_STARTUP_CHECK.md`.

## 2026-12-08 — jobs 23b and 28 (approved), sequential, compute07 not used (assistant)
- **Job 35323 (23b, Graph500 `optimal_pf0_rnr1_mpl_mma`, pinned compute00–03):** 64 start-up lines per run, both runs `verification=SUCCESSFUL`. BFS mean 0.505 s (SCALE 22) and 1.134 s (SCALE 24) → 0.97× / 0.94× Pin-down (paper settings, job 35303), 1.06× / 0.98× of Pin-down rnr1/mpl/mma. 10.5 M / 41.8 M zero-copy sends, 1 443 / 2 544 faults, 52 / 129 invalidations. 1 repetition; reference from the previous day.
- **Job 35324 (28, lean and timing, pinned compute00/01):** 5/5 `MPI_ODP_CHECK` PASS. Paper settings 2.18× Pin-down at 16 KB (lean 2.15×); no prefetch 1.21× (lean 1.21×), 1.00× at ≥ 2 MB. Prefetch verb = 29–47 µs per posted buffer (> 99 % of post cost); no-prefetch post 0.12–0.24 µs; lean saves ≈ 15–25 ns per post and skips 1.6–18 M empty polls; no consistent bandwidth effect. Residual +2.3 µs at 16 KB is not in the timed software steps (< 0.5 µs); unexplained.
- New: `analysis/zsr_timing.py`, `analysis/zsr_lean_plot.py`; figures `g500_cmp_35303_35323_{time,pinned}.png`, `zsrlean_35324_latency.png`; report `reports/JOB_35323_35324_PF0_LEAN.md`. D-037 (lean kept off) and D-038 (compute07 excluded from all jobs) updated.
- Not submitted (awaiting approval): 128-rank NPB, Graph500 SCALE 26, AWP.

## 2026-12-08 (later) — next execution plan (assistant; nothing submitted)
- The student asked for plans for: (1) a same-day Graph500 no-prefetch confirmation; (2) a faithful asynchronous prefetch investigation; (3) 128 ranks on compute00–06; (4) a final AWP recommendation. Plan: `reports/EXECUTION_PLAN_2026-12-08.md`.
- **Job 30 prepared** (`30_g500_pf0_confirm.pbs`): `pin`, `pin_rnr1_mpl_mma`, `optimal_pf0_rnr1_mpl_mma`, SCALE 22/24, 3 interleaved repetitions, compute00–03, ≈ 60–65 min, walltime 1 h 45 min.
- **Asynchronous prefetch (read-only desk work on the login node):**
  - the MLNX_OFED 4.5 driver source queues the prefetch with `schedule_work()` and returns (asynchronous API); the compute nodes run 4.3, where the call behaves as blocking;
  - the cause (H1 synchronous 4.3 vs H2 worker on the caller's CPU) is open;
  - the `pf3` helper thread inherits the rank's core binding in application runs;
  - proposed: a read-only diagnostic and the `pf4` variant (spare-CPU helper).
  - `reports/ASYNC_PREFETCH_INVESTIGATION.md`, D-039.
  - A mistyped command (`modinfo` not on PATH) printed a directory listing of the shared account's home; nothing in it was opened or used.
- **7-node 128-rank scripts 24b–27b prepared** (19/19/18 × 5 ranks, `mpiprocs` per host).
  - `lib_npb_run.sh`: optional `PPN=""` and a `PLACEMENT_EXPECT` start-up/placement gate. Existing scripts are unaffected (D-040).
- **AWP:** the original is documented as unavailable; an optional time-boxed AWP-ODC-SGT attempt is proposed (`JOB22_AWP_BRIEF.md` §7).

## 2026-12-08 (later) — plan revised after the student's review (assistant; nothing submitted)
- **`pf4` placement design** (`ASYNC_PREFETCH_INVESTIGATION.md` Sec. 8, D-041; **not implemented**):
  - one helper per rank, because the prefetch verb acts only on the caller's own registration;
  - modes `spare` (unused physical cores of the rank's socket) and `sibling` (SMT sibling of the rank's core); fail-closed binding checks; helper CPU time and queue depth logged.
  - Capacity estimate from jobs 35303/35323: ≈ 0.5–0.6 core per rank during BFS, about 8–9 cores per node needed at 16 ranks against 4 unused, and 9–11 at 18–19 ranks against 1–2.
  - So `spare` is only for micro-benchmarks, `sibling` for applications (labelled confound), and no `pf4` at 128 ranks.
  - The `pf3` runs of job 35303 dropped 0 prefetches (20.9 M and 83.7 M done).
- **Job 30 acceptance and statistics:**
  - new `analysis/g500_confirm_stats.py`: gate check, per-run acceptance (exit 0, validation SUCCESSFUL, 16 ranks on each of compute00–03, expected mode), three values, mean, sample SD, min–max, paired per-repetition ratios, unchanged min–max rule with below/above marked.
  - Tested on scratch copies of the job 35303/35323 files, including a failed exit, a rank on compute07 and a failed gate. On 35303 it reproduces the reported Pin-down values (0.523 s, 0.515–0.537; 1.202 s, 1.192–1.220). The test copies are not results.
- Confirmed in the plan: job 30 requests only compute00–03, gate before measurement, validation per run, no access to other users' files/jobs. **No cluster job submitted** (last submitted: 35324).

## 2026-12-08 (evening) — job 30 = 35357 (approved: "Job 30 only") (assistant)
- Cluster repo pulled to `5262694`; `30_g500_pf0_confirm.pbs` and `lib_npb_run.sh` checksums identical to the laptop. `qsub` resolved to the wrapper.
- Submitted once at 15:17: job **35357**, log `/home/student4/.pbs_route/output/student4_20261208_151727_255388185.out` (`.err` empty).
  - It queued behind another job on the account that held compute01–06 (not ours; untouched), and started at 15:40 on compute00–03, all exclusive.
  - It finished in ≈ 60 min. compute00's clock is ≈ 38 min behind the login node (noted; no effect on timings).
- Gate: placement PASS (16 per node on compute00–03), MPI start-up PASS. 18/18 runs exit 0 and `verification=SUCCESSFUL`; every run 64 ranks, 16 per node; modes as expected. No run rejected or repeated.
- Results:
  - SCALE 22 means: `pin` 0.511, tuned `pin` 0.494, variant 0.501 s.
  - SCALE 24 means: 1.177, 1.151, 1.147 s.
  - Mean paired ratios: variant / `pin` 0.98 / 0.975; variant / tuned `pin` 1.02 / 1.00.
  - Rule met against like-for-like Pin-down; against paper-settings Pin-down not met only because the variant is faster at SCALE 22. Conclusion: parity within variation; 35323's 0.94–0.97× not confirmed as an advantage.
- Raw results copied to `results/g500conf_35357/` (24 files, md5 identical to the cluster, plus `pbs_job_output.txt`). The wrapper log could not be placed in the cluster folder (owned by the job account); nothing was changed there.
- Side observations:
  - compute00 core map: ranks on CPUs 0–15, unused 16–19 all on socket 1 (relevant to `pf4`, D-041).
  - `OMP_NUM_THREADS=20` is set in the job environment; the Graph500 binary has no OpenMP (no symbols, no `libgomp`), so there is no effect.
- Report `reports/JOB_35357_G500_PF0_CONFIRM.md`; final report, checklist, D-041, state and handover updated. **No other job submitted; the prefetch diagnostic waits for the student's review.**

## 2026-12-08 (evening) — job 31 = 35368, read-only async-prefetch diagnostic (approved) (assistant)
- The student accepted job 35357 and approved only the read-only diagnostic of D-039.
- **New code:** `src/prefetch_diag.c` (new program; existing tests unchanged), `build.sh` builds it too, `cluster_scripts/31_prefetch_async_diag.pbs`. The interpretation table was fixed before the run (`ASYNC_PREFETCH_INVESTIGATION.md` Sec. 9, commit `4678294`).
- **Test build:** compiled without warnings on the login node in a scratch folder inside BT2024105, which was then removed.
- **Submitted once:** job **35368** at 17:04 (login clock). Ran at once on compute00 (exclusive), 12 s; `.err` empty; 720 of 720 calls returned 0. Log `/home/student4/.pbs_route/output/student4_20261208_170427_312408928.out`.
- **Facts:**
  - OFED 4.3-1.0.1.0, kernel 3.10.0-693;
  - module symbols `prefetch_work`, `mlx5_ib_prefetch_mr`; no `mlx5_ib_odp_async_prefetch_init`;
  - installed 4.3 source: `mlx5_ib_prefetch_mr` = `kmalloc` + `schedule_work` + `return 0`;
  - at 1 MB: CPU 6–9 µs, wall 54–66 µs, run-queue wait 49–64 µs, 1 involuntary switch per call, page counter complete at return.
- **Conclusion:** H1 rejected; H2 supported. The pre-empting task's identity is inferred, not observed.
- **Deviation:** 4 MB was not measured (size loop ×16).
- **Open observation:** the other 39 CPUs of compute00 showed heavy kernel time during the job (≈ 2 300–2 600 jiffies per ≈ 1 s block), cause not investigated.
- **Raw data:** `results/pfdiag_35368/` (binaries excluded).
- **Report:** `reports/JOB_35368_PREFETCH_DIAG.md`. Docs and final report updated.
- **No other job submitted.** `pf4` is not implemented. Waiting for the student's review.

## 2026-12-08 (night) — `pf4` implemented, prefetch micro-benchmark prepared (assistant; nothing submitted)
- The student accepted job 35368 and approved planning and implementing the micro-benchmark, without submission.
- **Patch `0002-async-prefetch-helper-placement.patch`** (0001 unchanged):
  - `pf4` with sibling/spare placement; fail-closed checks; instrumentation; drain at finalize; `MV2_ODP_BIND` per rank.
  - Developed against the pristine MVAPICH2 files of our own build tree (copied read-only to a local scratch folder). The regenerated 0001 was identical to the committed one.
- **Separate build** `/home/student4/BT2024105/mpi_work_pf4` (tarball copied from our `mpi_work/src`):
  - first attempt failed to compile (`ibv_error_abort` needs a literal message; fixed with `ibv_va_error_abort`);
  - hydra provides `MV2_COMM_WORLD_LOCAL_RANK` (not `MPI_LOCALRANKID`), now used first;
  - second build OK, both patches applied, no warnings in our code;
  - the original `mpi_work/install` is unchanged (library dated 2026-12-07, no `pf4` strings).
- **New test** `mpi/tests/mpi_pairs_check.c` (compiled with the separate build on the login node in a scratch folder inside BT2024105, then removed).
- **Job script** `cluster_scripts/32_pf_microbench.pbs`, analysis `analysis/pfbench_analyze.py` (tested on synthetic data in a local scratch folder: incomplete prefetch and wrong binding were rejected), plan `reports/PF_MICROBENCH_PLAN.md`, D-042.
- **No job submitted.** Waiting for the student's explicit approval of the final plan.

## 2026-12-08 (late) — job 32 submitted once as 35379; stopped at the first data check (assistant)
- **Approval:** the student wrote "approve job 32". The cluster repo was pulled to `f1fd77b`; there were no student3 jobs in the queue. Submitted once: `/home/student4/bin/qsub cluster_scripts/32_pf_microbench.pbs` → `35379.master.local` (log `student4_20261208_192857_811757151.out`, `.err` empty).
- **What passed:** the start-up checks (compute00 + compute01 exclusive, separate MPI build, PBS launcher, compiles, OSU binaries) and the C1 placement gate.
- **The stop:** `c1_check_pin` passed (`MPI_ODP_CHECK errors=0 PASS`; both ranks bound to CPU 2), but the script's pattern `^MPI_ODP_CHECK PASS` did not match, so the job stopped as designed after about 2 s.
- **Topology:** compute01 has 20 logical CPUs and no SMT; compute00 has 40.
- **No measurements; not retried; nothing changed.**
- **Evidence:** on the cluster, `odp_results/pfbench_35379/`; copied to `results/pfbench_35379/`.
- **Report** `reports/JOB_35379_PF_MICROBENCH_STOPPED.md`, D-043. Waiting for the student.

## 2026-12-09 — completion audit and extension research (assistant; nothing implemented or submitted)
- **Student's new goal:** the maximum faithful reproduction, then measurable extensions, as two separate parts; Git separation through a freeze tag and an extension branch.
- **Audit:** status documents, checklist, final report and job reports checked against the `results/` folders. Job 35259's raw files were re-read for the Basic vs Optimal mid-size comparison.
- **New documents:**
  - `reports/REPRODUCTION_COMPLETION_AUDIT.md`: completion criterion; completed, required (A1–A6) and optional items;
  - `reports/EXTENSION_RESEARCH_ROADMAP.md`: literature review of about 20 verified papers, extensions E1–E5, ranking and phases A–F.
- **Decision:** D-044.
- **Noted for the student:**
  - the repository's main branch is `master`;
  - patch 0002 (`pf4`) and the job-32 files are on `master` under earlier approvals, and need a decision before the freeze.

## 2026-12-09 (later) — A1 prepared, Git cleanup planned, E1 correctness notes (assistant; nothing submitted, nothing implemented)
- **Provenance of `mpi_work/install` (read-only, login node):**
  - only patch 0001 was applied;
  - all 10 patched source files are md5-identical to 0001 at `3510b11` (unchanged up to `HEAD`);
  - libmpi was built 2026-12-07 22:13, md5 `576b17f3…`; it has the lean/timing strings and no `pf4` strings; the build log has 6 warnings and no errors.
- **A1:** `cluster_scripts/33_fig11_baseline.pbs` (`sh -n` OK) and `analysis/fig11_baseline_stats.py`.
  - The analysis was tested on copies of job 35259's files in a local scratch folder.
  - Valid data: 24/24 accepted. Each of 4 injected faults was rejected.
  - The paper ratios match the text: Basic 1.27× / 1.52×, Optimal 0.99× / 1.00×.
  - Plan: `reports/A1_FIG11_BASELINE_PLAN.md`.
- **Git cleanup plan:** `reports/GIT_CLEANUP_PLAN.md`. Finding: `build_mvapich2.sh` applies every patch, so a rebuild from today's `master` would include 0002.
- **E1 correctness notes:** `reports/E1_CORRECTNESS_NOTES.md`. Read in MVAPICH2's own source: the `munmap`/`sbrk` hooks, `rnr_retry = 7`, and no `madvise`/`mremap` in its allocator.
- **D-045.** Waiting for the student's approval of A1.

## 2026-12-09 (evening) — A1 approved and run: job 35390 (assistant)
- **Approval (D-046)** with two requirements: full provenance in `provenance.txt`, and all three repetitions kept and their variation reported (the widened min–max rule is only an extension gate).
- **Script change, recording only** (commit `4d2f088`): job commit (git and direct `.git` read), patch 0001 commit, build logs with md5, configure line, PBS id and node file, script md5 and copy. Experiment unchanged.
- **Analysis change:** `fig11_baseline_stats.py` now also prints every repetition, the CV per size, the per-repetition paired ratios and a CV summary. Acceptance rules unchanged.
- **Submitted once:** cluster pulled to `4d2f088` (clean), `/home/student4/bin/qsub cluster_scripts/33_fig11_baseline.pbs` → `35390.master.local` (log `student4_20261209_163555_546278508.out`, `.err` empty). Queued behind another account user's 7-node job; ran 5 min 31 s; `Exit_status=0`.
- **Checks:** both nodes exclusive; libmpi md5 matched; 28/28 runs exit 0; 4/4 `MPI_ODP_CHECK errors=0 PASS`; 24/24 runs accepted; `prefetch_failures=0` everywhere.
- **Results (256 KB, ratio to Pin-down):** latency Explicit 1.00×, Basic 1.09×, Optimal 1.33×; bandwidth Explicit 1.00×, Basic 1.12×, Optimal 1.17×. Paper: Basic 1.27× / 1.52×, Optimal 0.99× / 1.00×.
- **Variation:** Pin-down/Explicit/Optimal mostly within a few per cent. Basic is bimodal at 512 KB–2 MB (one repetition differs, CV up to 39 %).
- **Deviations:** git-based provenance fields empty (git 1.8, no `-C`); the commit was recorded directly from `.git`, and patch `3510b11` verified afterwards. The spool copy of the script was not copied.
- Report: `reports/JOB_35390_FIG11_BASELINE.md`. Raw data: `results/fig11base_35390/` (git-ignored) and on the cluster.

## 2026-12-09 (night) — A1 accepted; documentation corrected; A2 prepared (assistant; nothing submitted)
- **The student accepted A1 (job 35390) as complete.**
- **Documentation fixes:**
  - bidirectional bandwidth is recorded as not measured and open (audit row A1-bibw, checklist);
  - the Git 1.8 limitation and how the commit was read from `.git` are explained in the job 35390 report;
  - the rule that all three repetitions and the bimodal Basic values must appear is written into the job report and the final-report section.
- **A2 investigation (read-only):**
  - `pbsnodes`: compute00–06 free; `ncpus` 40 on compute00 and compute05 (SMT), 20 on the rest.
  - The only binding evidence so far (job 35357) covers compute00 alone.
  - The NPB binaries have RUNPATH to our install, but the login-node `LD_LIBRARY_PATH` (Intel MPI) wins: `ldd` there resolves Intel's `libmpi.so.12`.
  - At 64 ranks, Basic needed 157 s for FT and 25–34 s for LU in class A.
- **A2 prepared:**
  - `cluster_scripts/34_npb128_startup.pbs`, `mpi/tests/mpi_rank_map.c`, `reports/A2_NPB128_STARTUP_PLAN.md`;
  - checked with `sh`/`bash --posix`/`dash -n`; the C file compiles cleanly with our `mpicc` (login node, compile only, scratch removed); the parsers were tested on synthetic files.
  - `24b` is marked superseded. **D-047.** Waiting for approval.

## 2026-12-09 (late night) — A2 binding verification revised, D-048 (assistant; nothing submitted)
- **Student's binding question answered:** A2 uses MVAPICH2's default binding, not `MV2_ENABLE_AFFINITY=0` (that is only in the 2-rank OSU jobs and AWP). PBS `ncpus` does not pin CPUs. Fixes A, B and C approved; D declined.
- **Changes:**
  - `34_npb128_startup.pbs`: inherited-environment record and guard; CPU-set facts in the node facts, with a check that they are present; `MV2_SHOW_CPU_BINDING` removed from step 3.
  - `mpi_rank_map.c`: physical-core binding and sharing checks through `evaluate()`; per-CPU topology and per-thread masks recorded; `sched_getcpu` recorded only.
  - The A2 plan is updated.
- **Tests:**
  - `sh`/`bash --posix`/`dash -n` OK; `mpicc` and `gcc` with `-Wall -Wextra`: 0 warnings.
  - Unit tests 13/13 as expected, including injected core-sharing and affinity failures.
  - Shell tests of the env guard, the CPU-set check, the node-file counts and the stats check: all as expected.
  - Node-facts trial on the login node (read-only) worked; it showed Intel MPI resolution under the login environment, which the job detects. Scratch removed.
  - The allocation sums to 128 ranks on compute00–06.
- Waiting for the student's approval to submit A2.

## 2026-12-09 (night) — A2 submitted; A3 prepared; A1-bibw and AWP closed (assistant)
- **A2:** `35505.master.local` submitted once from `a6de6f9` (log `student4_20261209_223808_338901301.out`). It is queued: other users' jobs hold nodes and a 7-node 12-hour job of another account is queued ahead. Nothing else was submitted.
- **A3 prepared:** `cluster_scripts/35_npb128_classB.pbs` (A2 gates plus 72 class B runs, four paper schemes, 3 rotated repetitions), `reports/A3_NPB128_CLASSB_PLAN.md`. `sh`/`bash --posix`/`dash -n` OK; the gate section differs from script 34 only in the class, paths and the measurement loop. Estimate from job 35302: 35–45 min.
- **A1-bibw:** the paper's Fig. 11 is uni-directional latency and bandwidth only. **AWP:** blocked (no original source). Both in `reports/A1_BIBW_AND_AWP_DECISIONS.md`.
- **D-049.**

## 2026-12-09 — Final report draft and provenance audit while A2 is queued (assistant)
- Wrote `reports/FINAL_TECHNICAL_REPORT.md` second draft, `reports/PROVENANCE_AUDIT.md`, `analysis/provenance_audit.py`, `reports/RESULTS_MANIFEST.sha256` (1031 files, `sha256sum -c` OK), `reports/JOB_35390_FIG11_TABLES.md`.
- Fixed inconsistencies in the A1 job report, `PAPER_AUDIT_CHECKLIST.md` and the report (Fig. 11 ordering wording, small-message ranges, B2, Fig. 12a, AWP).
- Updated PROJECT_STATE, CHATGPT_HANDOVER, DECISIONS (D-050). A2 job 35505 still queued; A3 prepared; A4 not prepared. Nothing submitted.

## 2026-12-10 — A2 job deleted; A4 prepared offline (assistant)
- PBS trace: job 35505 was deleted at 02:20:51 by `student3@master.local` before it ever ran. No results. Not resubmitted; reported to the student.
- A4: `cluster_scripts/36_g500_s26_calib.pbs`, `37_g500_s26_measure.pbs`, `reports/A4_G500_SCALE26_PLAN.md` (D-051). Offline tests: `sh -n`, `bash --posix -n`; the Graph500 check function against real SCALE 24 outputs (pass, wrong-mode stop, wrong-SCALE stop); calibration awk on synthetic data; GNU time 1.7 `%M` checked on the login node (400 MB allocation → 416 MB). Drafts 26/26b/27/27b marked superseded. Nothing submitted.

## 2026-12-10 — A2 resubmitted as job 35615 (student's decision, assistant)
- The student ordered: resubmit A2 exactly once from commit `a6de6f9`. Verified before submission: cluster clone at `a6de6f9`, clean working tree; `34_npb128_startup.pbs` md5 `d331f90177eac8f56b5d6f4ec21dc5b5`, `mpi_rank_map.c` md5 `7fb70e1a71178b9b0936ba661b58903f`, `lib_pair.sh` md5 `edb92af62ea2ebd9a9606cba609c9bae`, identical locally, in `a6de6f9` and on the cluster; no later commit touches them.
- `35615.master.local` submitted once (log `student4_20261210_023231_079751963.out`). Not retried, not modified. A3 and both A4 jobs not submitted.

## 2026-12-10 — E1/E2 offline design (assistant)
- Read: patch 0001 prefetch/ZSR code, MVAPICH2 rendezvous selection (`ibv_rndv.c`, `ch3_rndvtransfer.c`), OFED 4.5 `umem_odp.c`/`umem_odp_exp.c` and the 3.10 `invalidate_page` backport on the login node (read-only), the target paper, Rashti–Afsahi 2009 and Leap (text extracted); computed invalidation and message rates from the job 35303 stats lines.
- Wrote `reports/ext_design/*` (4 documents). Job 35615 (A2) still queued; the watcher keeps running. Nothing submitted.

## 2026-12-10 — E1/E2 design revisions (assistant)
- Applied the student's corrections (E1 race, no zero-stall claim, counter-read overhead, OFED 4.3 probe, fallbacks; E2 target not guarantee, L0/L1/L2 separation, attribution, overhead). Inspected `ibv_rndv.c`, `ch3_rndvtransfer.c`, `ch3u_rndv.c`, `ch3_istartrndvmsg.c`, `mpidi_ch3_post.h`, `ibv_param.c` (read-only): sender/receiver consistency analysis; added unit tests and failure cases, the hypotheses table and the minimum-experiment estimate. A2 job 35615 still queued, untouched.


## 2026-12-10 — Revised execution plan v2: parallel workstreams (assistant)
- Wrote `reports/REVISED_EXECUTION_PLAN_12H.md` v2 on the student's instruction (D-055). Time ledger starts at plan approval: remaining 12–14 h, nothing consumed yet. Job 35615 still queued, untouched. No code, tag, branch or job.
- Planning finding: job 35615 reads `mpi_rank_map.c` and `lib_pair.sh` from the cluster master clone at run time, so that clone must not be pulled or switched while A2 is queued; extension work uses a separate cluster clone.

## 2026-12-10 — Freeze F1/F2 (assistant)
- Safety tag `pf4-snapshot-2026-12-08` pushed; pf4/job-32 files removed in one normal commit (D-056). Time ledger: plan approved; ≈ 0.3 h of the 12–14 h used.

## 2026-12-10 — Freeze completed (assistant)
- F1 tag `pf4-snapshot-2026-12-08` (08fafad), F2 removal commit `43fb29b` (D-056), F4 tag `reproduction-baseline-v1` on `43fb29b`, F5 branch `extension/performance-improvements`. No job submitted or cancelled. Extension progress is logged on the extension branch.

## 2026-12-10 — E2 L1 implemented offline (assistant)
- Patch 0011, unit test, correctness program, J1/J2/J3 scripts, analysis script written and committed on `extension/performance-improvements` (D-058). B0 build running in `mpi_work_ext`. Time ledger: ≈ 1.5 h of the 12–14 h used (freeze 0.4 h, patch/tests/scripts 1.1 h). Next: B0 verification, B1 build, then report to the student before J1.

## 2026-12-10 — B0/B1 builds verified on the cluster (assistant)
- B0 vs frozen: identical sources and exported symbols; size difference explained (376 path strings x 4). B1: one compile defect in my patch (split string literal) fixed (`edd28fc`), rebuilt: 0 errors, +2 exported symbols, 8 changed functions explained (D-059). Unit test re-run on the cluster. Disclosed three earlier laptop runs of non-MPI helper code. Time ledger: about 2.7 h used. No job submitted.
## 2026-12-10 — Documentation pass during the queue wait (assistant)
- README, final report third draft, submission audit (D-060). Jobs 35665 (J1) and 35615 (A2) still queued at 06:48, untouched; nothing run locally. Time ledger: about 4.4 h of the 12–14 h budget used (queue waiting counted only when I worked), remaining about 7.6–9.6 h.

## 2026-12-10 14:39 — Node availability check and J1b script (assistant)
- 35665 and 35615 queued; J1b script prepared and syntax-checked (not submitted, D-061).

## 2026-12-10 14:55 - J1b (job 35911) run and verified (assistant)
- Submitted once with approval; ran on compute01+compute03; 13/13 runs pass. The qsub wrapper's internal ssh consumed the rest of the submission script, so the job ID was confirmed by a read-only lookup; no resubmission. 35665 and 35615 still queued, untouched. Time ledger: about 5.5 h of the 12-14 h budget used (estimate), 6.5-8.5 h left.

## 2026-12-10 15:10 - J2 prepared (assistant)
- J2 script, pair generator, analysis summary and plan written (D-063); checked on the cluster login node only (syntax, generator, analysis on a copy of A1 data). No job submitted; 35665 and 35615 queued, untouched. Time ledger: about 6 h of 12-14 h used (estimate).

## 2026-12-10 15:20 - Time ledger and small J3
- Student reports 4 h remaining (this replaces the 12-14 h estimate). Planned: J2 about 0.5 h, small J3 about 0.5 h, analysis 0.75 h, report and slides 1 h, buffer 1.25 h. J2 and small J3 prepared, not submitted; 35665 and 35615 queued.

## 2026-12-10 15:50 - Cancellations; J2/J3 waiting for nodes
- 35665 and 35615 cancelled and verified. Requested pairs busy (35933, 30 min walltime); nothing submitted.

## 2026-12-10 15:51 - J2 35935 and J3 35936 submitted
- All checks passed; queued; watcher running (read-only).

## 2026-12-10 17:45 - Results, paper and video script final
- J2 35935 and J3 35936 complete; two-page PDF rebuilt from raw results.
