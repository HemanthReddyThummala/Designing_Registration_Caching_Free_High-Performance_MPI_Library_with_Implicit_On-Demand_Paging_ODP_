# DECISIONS

Each decision: what, why, alternatives, why rejected. Never delete old entries — mark them SUPERSEDED instead.

---

## Paper summary for reproduction (reference, extracted 2026-11-25)

**Paper says** (HiPC 2017, pp. 62–71):
- Implicit ODP = register the *whole* process address space once (at `MPI_Init`), so no registration cache is needed.
- At the time, implicit ODP supported IB **send/recv only, not RDMA write/read** (Table I).
- Designs inside MVAPICH2:
  1. **Eager** (small messages): copy into intermediate buffers **pre-allocated at MPI_Init** (not allocated per message), send with IB send/recv (Fig. 8).
  2. **Implicit-ODP-Basic** rendezvous: split the large message into chunks, each with a header, sent with IB send into pre-allocated buffers, copied/re-assembled at receiver (Fig. 9).
  3. **Implicit-ODP-Optimal** rendezvous: RTS → receiver posts the **user buffer** with IB recv → CTS → sender IB-sends straight from user buffer → FIN (Fig. 10b). Uses a **second, separate set of QPs** used only for this zero-copy data, so data cannot land in pre-posted eager buffers. After RTS/CTS, both sides issue **verbs prefetch** to avoid page faults.
- Verbs-level tests: ping-pong latency & bandwidth, 1,000 iterations, **no warm-up**, buffer allocated once (Fig. 4); page-fault count per message size using separate buffers per size (Fig. 5); per-iteration latency at 1 MB, default vs smaller RNR NACK timeout (Fig. 6).
- MPI tests: OSU micro-benchmarks latency/bandwidth (Fig. 11); NPB class B CG/EP/FT/IS/MG/LU/SP, AWP-ODC 512³, Graph500 scale 26 edgefactor 16, at 128 and 256 processes (Fig. 12); pinned-buffer size (Fig. 13).
- Hardware: 16 nodes, dual 14-core Broadwell 2.4 GHz, 132 GB, ConnectX-4 EDR (MT4115, 100 Gb/s), CentOS 7.2, kernel 3.10.0-327.10.1, MLNX_OFED 3.4-2.0.0.

**Paper does NOT give:** source code, eager threshold, chunk size, number of pre-allocated buffers, RNR timeout values, exact OSU/NPB versions, how pinned-buffer size was measured. Any value we pick later is **our choice** and will be recorded here.

---

## D-001 (2026-11-25): Treat earlier cluster facts as "reported", not "verified"
- **Decision:** Cluster facts given in the task description are marked 🟡 REPORTED until the local copy of `system_audit_output.txt` (or a new audit) shows them.
- **Why:** The project rule is "never invent completed work / mark unverified information". The evidence file was not in the local project.
- **Alternative:** Trust the summary as-is. **Rejected:** a summary can lose details (exactly what happened with `ODP_SUPPORT_IMPLICIT`).

## D-002 (2026-11-25): Implicit-ODP capability is a go/no-go gate before any MPI work
- **Decision:** Phase B must answer "does implicit ODP work on Connect-IB + MLNX_OFED 4.3 on our nodes?" before building MPI or writing any library.
- **Why:** `ODP_SUPPORT` (explicit ODP) and `ODP_SUPPORT_IMPLICIT` are **separate** capability bits. The whole paper depends on the implicit one, and the earlier `ibv_devinfo` output did not list it (student's correction).
- **How we test it:** two independent kinds of evidence:
  1. the capability bit reported by `ibv_exp_query_device` (and `ibv_devinfo -v`);
  2. actually attempting an implicit registration (`addr = 0`, `length = IBV_EXP_IMPLICIT_MR_SIZE`, `IBV_EXP_ACCESS_ON_DEMAND`) of the probe's own memory. An explicit-ODP 1 MB registration is done first as a control.
- **Important limitation:** even a successful registration only proves the *registration* works. Data transfer through an implicit MR (with page faults) must still be shown in Phase E.
- **Alternative:** Only grep `ibv_devinfo`. **Rejected:** `ibv_devinfo` may not print every bit in every OFED version; a real API call is stronger evidence.

## D-003 (2026-11-25): Audit runs on a compute node via PBS, read-only
- **Decision:** One PBS job (`cluster_scripts/01_odp_audit.pbs`), 1 core, 10 min. It refuses to run outside PBS (checks `PBS_JOBID`), writes only inside `/home/student4/BT2024105/odp_audit/`, uses only `rpm -q`, `cat`, `grep`, `nm`, `ls` of /sys, `qstat`, `gcc`, one HTTPS header request, and the probe.
- **Why:** Compute nodes are where experiments will run; the login node may differ and should not be loaded.
- **Open point:** PBS flavour unknown. Script uses PBS Pro syntax `select=1:ncpus=1`, with a commented Torque alternative `nodes=1:ppn=1`.

## D-003b (2026-11-27): Torque syntax — UPDATE to D-003
- Student confirmed PBS/**Torque**. All jobs now use `#PBS -l nodes=N:ppn=M`. D-003's PBS-Pro default is SUPERSEDED.

## D-004 (2026-11-27): Survey of reusable implementations
| Repository / source | What it provides | Implicit or explicit ODP | Paper's protocols? | Usable on our cluster? | Modifications needed |
|---|---|---|---|---|---|
| Paper's modified MVAPICH2 | the real design | implicit | yes | **not available** — no public repo/patch found (web + GitHub search) | — |
| MVAPICH2-X 2.3 (mvapich.cse.ohio-state.edu, user guide lists `MV2_USE_ODP`, `MV2_USE_ODP_PREFETCH`) | MPI with ODP | not documented which; binary-only | unknown | RPMs for exactly MLNX_OFED 4.3/CentOS 7.4 not verified; cannot inspect/modify | cannot modify (closed) |
| MVAPICH2 2.3.7 open source (mvapich.cse.ohio-state.edu; mirror github.com/nmorey/mvapich2) | full MPI | no ODP code documented (user guide has no ODP section) | no | buildable in user space | would need the paper's whole design added to the CH3/mrail channel — weeks of work |
| UCX v1.5.x / v1.6.x — github.com/openucx/ucx `src/uct/ib/base/ib_md.c`, `ib_device.c` | `UCX_IB_REG_METHODS=odp` = implicit ODP global key, prefetch, explicit ODP via MLNX exp verbs | **implicit** (and explicit) | no (UCX's own protocols, uses RDMA) | **No for implicit**: `uct_ib_device_odp_has_global_mr()` requires `IBV_EXP_ODP_SUPPORT_IMPLICIT` and FW ≥ 12.21.2031 (ConnectX-4 class); our Connect-IB has FW 10.10.5020 (VERIFIED from source code) | reused as **reference for correct exp-verbs calls** (struct fields, prefetch flags, cap macros) |
| rdma-core `libibverbs/examples/rc_pingpong.c` (github.com/linux-rdma/rdma-core) | RC send/recv ping-pong, `-o` ODP, `-O` implicit ODP, `-P` prefetch (`ibv_advise_mr`) | both | verbs level only | uses upstream API (`ibv_query_device_ex`, `ibv_advise_mr`) not present in MLNX_OFED 4.3 legacy verbs (🔵 ASSUMED, build.sh detects) | design reused for verbs_pingpong; ported to exp API |
| perftest (github.com/linux-rdma/perftest) `ib_send_lat/bw --odp` | tested verbs benchmarks | explicit only | no | probably installed with MLNX_OFED (job 02 checks) | none — used as independent cross-check |

## D-005 (2026-11-27): Selected strategy = Option D (standalone reproduction)
- **Compared:** A (original code) — impossible, not public. B (modify MVAPICH2 or use Open MPI+UCX) — MVAPICH2 has no ODP base, adding the design to CH3/mrail is far too slow; UCX implicit mode refuses our HCA and uses different protocols (would not test the paper's designs). C (reuse ODP examples, add protocols) — this is what D does at the verbs level. D (standalone experimental reproduction) — **chosen**.
- **Why D is scientifically credible:** the paper's claims are about (1) verbs-level ODP behaviour and (2) four point-to-point protocol designs. Both are implemented directly over IB verbs, following the paper's figures step by step (Fig. 8, 9, 10b, second QP set, RTS/CTS + prefetch, registration cache for baselines). The benchmarks follow OSU defaults.
- **What it is NOT:** not MVAPICH2, not a full MPI (no tags/communicators/collectives), only 2 processes. Results show the *protocol-level* effect, not application-level effect.
- **Evidence collected per run:** registration count, cache hits, pinned bytes (our accounting + kernel `VmPin`), copied bytes, prefetch count, sysfs ODP page-fault counters, full-buffer data validation.

## D-006 (2026-11-27): Substitute when implicit ODP is unavailable ("arena" key)
- **Decision:** `proto_bench -k auto` tries a true implicit registration; if it fails it reserves a large virtual region (`mmap(MAP_NORESERVE)`, default 1 GB, halves down to 64 MB if `odp_mr_max_size` is smaller) and registers it ONCE with **explicit ODP**; all communication buffers are allocated from it. The output always states `key=implicit` or `key=arena`.
- **Why:** keeps the paper's essential properties — one registration at init, **no registration cache**, **nothing pinned**, pages faulted in on demand, prefetch possible — on hardware without implicit ODP.
- **Difference from the paper:** only memory inside the arena is covered (implicit ODP covers the whole address space). Our benchmarks allocate all buffers from the arena, so the measured protocols are unaffected; a real MPI would need `malloc` interposition. Results labelled "arena" must be reported as "emulated implicit ODP".
- **Alternative rejected:** report only Pin-down vs Explicit-ODP. Rejected because then Basic vs Optimal (the paper's main contribution) could not be evaluated at all.

## D-007 (2026-11-27): Parameter values the paper does not give (OUR CHOICES)
| Parameter | Value | Source of choice |
|---|---|---|
| Eager threshold | 16384 B | inferred: paper says all schemes identical below 16 KB |
| Basic chunk size | 16384 B (= bounce buffer payload) | our choice (MVAPICH2-like) |
| Pre-posted receive buffers / credits | 256 credits + 64 headroom per connection | our choice |
| Send bounce buffers | 256 | our choice |
| OSU iterations | lat 10000/100 skip (≤8 KB), 1000/10 skip (>8 KB); bw 100/10, 20/2, window 64 | OSU micro-benchmark defaults |
| Verbs tests | 1000 iterations, 0 warm-up, sizes 1 B–1 MB | **paper** |
| RNR timer | sweep codes 1, 7, 12, 14, 17 (0.01–3.84 ms); 12 = default | paper gives no values |
| Repetitions | 3 per configuration | our choice |
| Prefetch | Optimal: receiver on RTS, sender on CTS (paper); xodp: on each rendezvous use | paper (Optimal), our choice (xodp) |
| Explicit-ODP bounce buffers | pinned | paper Sec. V-D ("only the preallocated buffers are pinned") |
| Pin-down rendezvous | RTS/CTS + RDMA WRITE + FIN, cache never evicts | paper Fig. 10a / MVAPICH2 lazy deregistration |
| Inline sends | disabled | so the HCA really reads (faults on) the buffer |
- **Extra experiment (our addition):** Optimal without prefetch (`-P`) to measure the prefetch contribution. Labelled as an ablation.

## D-008 (2026-11-27): Application benchmarks (paper Fig. 12) are out of scope
- NPB/AWP-ODC/Graph500 need a complete MPI library with the paper's designs inside. Not achievable without the authors' code (D-004/D-005). Running them with stock OpenMPI would not test ODP and would be misleading. Reported as "not reproduced" in the final report.
- Fig. 13 (pinned memory) is reproduced only at the 2-process protocol level (bytes pinned by each scheme), not per application.

## D-009 (2026-11-27): Two-node launch inside Torque jobs
- Server runs on the job's first node; client is started on the second node with `pbsdsh` (Torque's own launcher). ~~falling back to ssh to our own allocated node~~ — **SUPERSEDED by D-012: no SSH fallback.** Out-of-band setup uses a TCP socket (like rc_pingpong/perftest), so **no MPI library is needed** — avoids the broken MVAPICH2 module and unknown module names.
- Whole nodes are requested (`ppn=20`) to reduce noise from other users' jobs.

## D-010 (2026-11-27): Workflow rule from student
- Assistant never executes anything locally or on the cluster; writes code + exact commands; student pushes to GitHub, pulls on cluster, runs, returns output.

## D-011 (2026-11-28): Decisions from the static code review
- **Per-job build directory** (`results/<name>_<JOBID>/bin` — location SUPERSEDED by D-016: now `$HOME/odp_results/<name>_<JOBID>/bin`): the exact binary used for each result is kept next to the results (reproducibility) and concurrent jobs cannot interfere.
- **Fail fast instead of hanging:** 180 s accept timeout, 600 s per-run timeout, leftover server stopped 60 s after client exit. A failed run is reported as "PROBLEM" in `job_log.txt` and in `errors.csv`, never silently skipped.
- **Credit headroom 128** (was 64): avoids RNR retries caused by our own flow control; RNR delays must come only from ODP page faults, which is what the paper studies.
- **Fig. 5 buffers kept alive:** each message size uses never-before-used pages, as the paper intends ("allocate separate buffers for each message size").
- **Known measurement caveats (documented, not fixed):**
  - verbs bandwidth (`-t bw`) includes one small "receives posted" handshake per 64-message window (needed so the receiver never RNRs). Slightly lowers small-message bandwidth vs. a pure streaming test.
  - sysfs ODP counters are device-wide per node (other users' ODP traffic on the same node would be counted). We request whole nodes (`ppn=20`) to minimise this.
  - TCP connection between nodes (setup only) relies on hostname resolution and open ports between compute nodes — 🔵 ASSUMED; failure would show as "could not connect" in the client file.
  - Shared `/home` between nodes — 🔵 ASSUMED (needed for the client to write its result file).

## D-012 (2026-11-28): pbsdsh only — no SSH between compute nodes (student instruction)
- **Decision:** `cluster_scripts/lib_pair.sh` starts the client on the second allocated node exclusively with Torque's `pbsdsh -h <node>`. The SSH fallback was removed.
- **Behaviour on failure:** if `pbsdsh` is missing or cannot start a test process on node B, the job prints a clear error (plus pbsdsh's own messages, saved to `pbsdsh_test.log`) and stops before any benchmark.
- **Why:** respects the cluster usage rules; all process placement goes through the batch system.
- **Consequence:** if pbsdsh is disabled on this cluster, two-node experiments cannot run until we agree on another batch-system-supported launcher (e.g. an installed MPI's `mpirun` with Torque/TM support, used only as a launcher).

## D-013 (2026-11-28): Repository location
- Correct repository: `https://github.com/HemanthReddyThummala/Designing_Registration_Caching_Free_High-Performance_MPI_Library_with_Implicit_On-Demand_Paging_ODP_.git`. The earlier reference `github.com/HemanthReddyThummala/Project` (PROGRESS_LOG 2026-11-27) was wrong; kept in the log as history, corrected here.
- Job scripts use `$PBS_O_WORKDIR` (the folder `qsub` is run from), so they work in any clone folder name.

## D-014 (2026-11-28): Do not trust the job's working directory (after job 32978)
- **Decision:** job scripts locate the repository root explicitly: (1) `REPO_DIR` given with `qsub -v REPO_DIR=$PWD`, (2) `PBS_O_WORKDIR`, (3) `PBS_O_WORKDIR/..`, (4) `/home/student4/BT2024105/Designing_Registration_Caching_Free_High-Performance_MPI_Library_with_Implicit_On-Demand_Paging_ODP_`. The first candidate containing `build.sh`, `src/` and `cluster_scripts/lib_pair.sh` wins; otherwise the job stops before doing any work. All path facts are printed into the Torque output and repeated in `job_log.txt`.
- **Why:** Torque runs a spool copy of the script (so `$0` is useless) and `PBS_O_WORKDIR` depends on where/how `qsub` was invoked (a site wrapper may alter it). Job 32978 proved that relying on it is fragile.
- **Alternatives rejected:** hard-coding only the clone path (breaks if cloned elsewhere); `#PBS -d` (Torque-specific option to set the working dir, but still needs a hard-coded path and may be overridden by a wrapper).

## D-015 (2026-11-28): Job scripts and lib_pair.sh are POSIX sh (after job 32981)
- **Evidence:** job 32981 failed on process substitution with a bash-style error → the job shell is bash in POSIX/sh mode (🔵 inferred from the error text, not verified directly).
- **Decision:** everything the job shell parses (`02/03 *.pbs`, `lib_pair.sh`) uses POSIX shell only. Bash is used only where it is invoked explicitly (`bash build.sh`, `pbsdsh ... /bin/bash -c`).
- **Alternative not chosen:** adding `#PBS -S /bin/bash`. It may also work, but the student asked for syntax compatible with the available shell, and POSIX code works under either shell.

## D-016 (2026-11-28): Results are stored outside the git repository (after job 32984)
- **Decision:** jobs only READ the repository. All output (results, per-job binaries, logs) goes to `$HOME/odp_results/<name>_<JOBID>/` (or `RESULTS_BASE` given with `qsub -v`, or the passwd home of the job user). This supersedes D-011's "results/<name>_<JOBID> inside the repository".
- **Why:** job 32984 could not write inside the repository although the login account can. Keeping output out of git also prevents accidental commits of large raw data and conflicts on `git pull`.
- **Shared-storage requirement:** the results folder must be visible on both nodes (client on node B writes its file there). Node-local paths are refused, and the pbsdsh start-up test verifies node B can write the folder before any benchmark runs.
- **Consequence for analysis:** `analysis/collect.py` takes any folder path, so it is used as `python analysis/collect.py ~/odp_results/verbs_<JOBID>` (or on copies of these folders downloaded to the laptop).

## D-017 (2026-11-28): pbsdsh by node index (after job 33086)
- **Evidence:** this cluster's `pbsdsh` rejects `-h`; usage `pbsdsh [-n node_index][-s][-v][-o] -- program [args...]` (✅ job 33086 output).
- **Decision:** node B is addressed by its index: the 0-based line number of its first entry in `$PBS_NODEFILE`. Every launch is `pbsdsh -n <index> -s -- /bin/bash -c "<cmd>"`. NODE_A is the node the job script actually runs on. Supersedes the `pbsdsh -h <host>` form in D-009/D-012 (the pbsdsh-only policy of D-012 remains).
- **Assumption, guarded:** Torque's node index order = `$PBS_NODEFILE` line order (🔵 ASSUMED). The launch test verifies it on every job by checking which host actually wrote the test file; a mismatch stops the job instead of running the client on the wrong node.
- **Why `-s`:** student-specified form; with a single `-n` target it has no effect on parallelism.

## D-018 (2026-11-28): Jobs run as student3 (fact, consequences)
- **Fact (✅ job 33086):** jobs submitted from the student4 login execute as `student3` (uid 1004) with `HOME=/home/student3`.
- **Consequences:** (1) the repository in `/home/student4/...` is readable but not writable by jobs → results must stay outside it (D-016); (2) results go to `/home/student3/odp_results/<name>_<JOBID>/`; (3) the student4 login may or may not be able to read them — **open, to be checked**. No permission changes are made by our scripts.

## D-019 (2026-11-28): Export results through the PBS job-output file
- **Problem:** results of jobs (run as student3) are in `/home/student3/...`, unreadable by the student4 login.
- **Decision:** a read-only export job (`cluster_scripts/04_export_results.pbs`) prints a checksum manifest and a base64 tar.gz of one results folder into its PBS output file; student4 decodes it and verifies every file's sha256 against the manifest.
- **Why:** the PBS output file is the only channel already proven to reach the student4 login (all earlier job outputs were read by the student). It needs no shared writable folder and no permission changes.
- **Rejected:** chmod/chown/sudo (forbidden); a shared folder writable by student3 and readable by student4 (none verified to exist; would require assuming permissions); re-running the experiment with a different output location (forbidden: do not repeat experiments).
- **Raw-data location in the project:** `results/verbs_33090/` on the laptop (executables excluded).

## D-020 (2026-11-28): How the "implicit ODP" probe result is interpreted
- `PROBE_IMPLICIT_REG=OK` + `implicit_bit=0` (job 33090) = the driver accepts an implicit registration although the device does not advertise implicit ODP. We will report it as **"implicit registration accepted by MLNX_OFED 4.3 on Connect-IB (capability bit not set)"**, never as "hardware implicit ODP supported".
- Functional claims require transfer evidence: completed iodp runs, validated basic/optimal runs with `key=implicit`, and ODP page-fault counter deltas. Performance claims for iodp are labelled with this caveat.

## D-021 (2026-12-01): Directory restriction vs. job identity — OPEN, needs decision
- **New rule (student, 2026-12-01):** all project work on the cluster stays inside `/home/student4/BT2024105/`; do not access `/home/student3`; no chmod/chown/sudo; `qsub -v` only if verified; known-good form `qsub cluster_scripts/02_verbs_experiments.pbs`.
- **Conflict with observed facts:** jobs run as `student3` (D-018); they cannot write inside BT2024105 (job 32984); our jobs therefore write results to `/home/student3/odp_results` (D-016). Job 33090's raw data is only there. `04_export_results.pbs` (D-019) would read that folder (as student3) → **put on hold, not committed for use**.
- **Options (not yet chosen):**
  1. **Ask the instructor/admin** why jobs run as student3 and whether they can run as student4 (cleanest; then results can live inside BT2024105 and D-016 can be reverted).
  2. **Explicit one-time approval** to export our own job's output from student3's home via the PBS output file (04 job) — student never touches `/home/student3` directly.
  3. **Redesign result transport** so jobs write nothing to any home directory: each run's measurement lines go only to the job's PBS output file (client output sent back to node A over the existing TCP connection, or printed via pbsdsh). Compliant with the rule, but a code change; and the PBS output file must land inside BT2024105 (unverified).
  4. Re-run job 02 under option 1 or 3 (costs ~20 min of 2 nodes; only if 33090 data cannot be obtained).
- **Assistant recommendation:** option 1 first (one question to the instructor), option 2 only with explicit approval, option 3 if neither is possible.
- **Cluster access by the assistant:** the assistant has no cluster shell and will not use SSH (original project rule). The student runs every cluster command; the assistant cannot technically enforce the BT2024105 boundary on the cluster, so commands are written to stay inside it and the student reviews them.

## D-022 (2026-12-01): Why jobs run as student3, and the recommended result route
- **Facts (✅ read on the cluster):** student4's `qsub` is `/home/student4/bin/qsub`, a bash wrapper (owned by student4, dated 6 Sep). It stages the script into `~/.pbs_route/scripts/` (forcing `#!/bin/sh`, removing `#PBS -o/-e/-N`), redirects the job's stdout/stderr into `~/.pbs_route/output/<tag>.out/.err` (made world-readable), and submits it through `ssh student3@localhost qsub …`. A comment in the wrapper states that this routing is known to and agreed with the course instructor. The server is **PBS Professional 14.0.1** (earlier docs said Torque — corrected). The wrapper accepts only `qsub <script>`; `qsub -v` was never passed on.
- **This explains** jobs 32978 (`PBS_O_WORKDIR` = staging dir), 32981 (`#!/bin/sh`), 32984 (student3 cannot write the repo), 33086/33090 (identity student3).
- **Recommended solution (not yet implemented, awaiting approval):** use the routing area the wrapper already provides for exactly this purpose. Job scripts set `umask 022` and write results to `<dirname of PBS_O_WORKDIR>/output/odp_results/<name>_<JOBID>/` = `/home/student4/.pbs_route/output/odp_results/…` (the directory is `drwxrwxrwx`, owned by student4; files created there by student3 are readable by student4, like the existing `.out` files). student4 then copies the folder into `BT2024105/<repo>/results/`. Both nodes see it (shared `/home`), verified per job by the existing pbsdsh launch test.
  - No permission/ownership changes, no access to `/home/student3`, no use of the student3 SSH trust by the assistant, no change to the wrapper or cluster.
  - Fallback if that directory is not writable: stop with an error (no silent fallback to `/home/student3`).
- **Alternatives considered:** (a) submit directly with `/opt/pbs/bin/qsub` as student4 — cleanest, but whether student4 may submit/execute is unknown and would bypass the agreed wrapper; needs explicit approval and one tiny test job; (b) stream all results only through the job's stdout file — works but mixes data with logs and needs base64 for many files; (c) one-time export job for 33090 (D-019) — reads student3's home (as student3); kept on hold.
- **Not done and will not be done:** using `ssh student3@localhost` directly, editing the wrapper, chmod/chown.

## D-023 (2026-12-01): `system_audit_output.txt` — commit only a sanitised copy
- Contents (read): OS/kernel, CPU, memory, PCI devices, full `ibv_devinfo -v`, OFED packages, driver info. **No passwords, keys, tokens, IP addresses or user names.** Contains hardware identifiers: node/system-image GUIDs, port GID, LIDs, hostname `compute00.local`, module signing-key fingerprint (public).
- Recommendation: commit a sanitised copy (`evidence/system_audit_output.sanitized.txt`) with GUID/GID lines replaced by `<redacted>`; keep the original only on the cluster. Same rule for job logs (redact user/home paths if the report is published).

## D-024 (2026-12-01): Interpretation rules for job 34026 (verbs-level results)
- **Link speed correction:** `active_speed: 10.0 Gbps` is per lane; with 4X the link signals 40 Gb/s. Measured verbs peak 3 966 MB/s (pin, 1 MB). Paper EDR ≈ 11.8 GB/s → our link is ≈ 3× slower, not 12×.
- **Our verbs harness has a fixed overhead vs. perftest** (2.33 µs vs 1.06 µs at 2 B; 22.5 vs 19.4 µs at 64 KB; 270.2 vs 267.5 µs at 1 MB). Reasons (by design): no inline sends (HCA must read the buffer so ODP faults are exercised), every send is signalled and waited for on both sides, one timer read per iteration. Comparisons **between memory modes inside our harness are valid** (identical code path); absolute small-message latency must be quoted from perftest, not from our harness.
- **"Implicit" in job 34026 means:** the MLNX_OFED driver accepted an implicit (whole-address-space) registration on a device that does not advertise `ODP_SUPPORT_IMPLICIT`, and transfers through that key were served by ODP page faults (sysfs counters: 1 fault event, size/4 KB pages per side). Report as "implicit registration accepted and functional on this system", not "vendor-supported implicit ODP".
- **Average vs. median:** with 0 warm-up iterations (paper method) the 1000-iteration *average* includes the one-time page-fault cost (~1.5–2.5 ms → +1.5–2.5 µs on the average); the *median* removes it. Both are reported.
- **Clock note:** compute-node clocks were ~38 min behind the login node during job 34026 (job log 20:43–20:46, file times 21:21–21:24). Only relative times inside a node are used, so measurements are unaffected.

## D-025 (2026-12-01): How the job 34027 (Fig. 11) results are reported
- **Reported as "not reproduced on our system"**: Optimal is slower than Pin-down in the rendezvous range and Basic is not worse up to 1 MB — opposite to the paper's Fig. 11 ordering. Agreement is claimed only where measured: equal performance ≤ 16 KB; no registrations/cache/pinning for Basic and Optimal.
- **Comparisons are made as ratios to Pin-down** (`comparison_256KB.csv` now has `ours_relative_to_pin` and `paper_relative_to_pin`), because absolute numbers differ by hardware.
- **Explanations are labelled as interpretation**, with the counters that support them: per-call prefetch cost (≈ 7 µs, inferred from +14 µs/message with 2 calls and 0 faults), kernel-driven ODP invalidations causing re-faults at ≥ 1 MB (cause unverified), copy hidden by the slower link for Basic (unverified).
- **Ablation flaw acknowledged:** `proto_bench -P` turns off both the per-message prefetch and the start-up prefetch of the eager buffers. Its results are shown (dotted line, "1 run") but not used as proof. A fix would split the option into two (code change, needs approval).
- **Alternatives considered:** tuning our implementation until it matches the paper (rejected — would bias the reproduction; any optimisation must be labelled as ours); dropping the ablation from the plots (rejected — hiding a run is worse than explaining it).
- **Follow-ups proposed (not run):** read-only kernel-settings + prefetch-latency diagnostic job; corrected ablation × 3; RNR sweep for Basic/Optimal at 1–4 MB.

## D-026 (2026-12-01): Follow-up results (jobs 34029/34030) and how they are reported
- **Code decisions:** `proto_bench -P` now means only "no per-message prefetch"; new `-N` means only "no start-up prefetch of eager buffers" (fixes the D-025 confound). `verbs_pingpong -t prefetch` added to time single prefetch calls. `lib_pair.sh` got `results_init` so single-node jobs use the same D-022 results area. Jobs 05 (diagnostics, 1 node) and 06 (ablation, 2 nodes, with Pin-down and paper-design Optimal as same-job controls). Kernel settings and `/proc/vmstat` are only read.
- **Verdicts (see `reports/FOLLOWUP_34029_34030_RESULTS.md` §5):**
  - per-message prefetch is the main reason Optimal is slower than Pin-down in 32 KB–1 MB on our system — **supported** (removing it restores Pin-down bandwidth 0.999–1.000× and latency 1.01–1.19×);
  - "≈ 7 µs per call" — **partly supported** (measured 0.6–160 µs, erratic);
  - prefetch-related faults/invalidations at 1 MB — **supported (observational)**;
  - kernel NUMA balancing causes the ≥ 2 MB invalidations — **plausible, unproven** (enabled and active; cannot be disabled by us);
  - Basic copy cost hidden by the slower link; RNR waits for Basic at 2–4 MB — **untested** (experiment (c) skipped by the student).
- **Reporting rule:** "Optimal without per-message prefetch" is **our diagnostic modification**, never presented as the paper's design. The paper's Fig. 11 result stays "not reproduced with the paper's design on our system"; the follow-up explains why.
- **Alternatives considered:** disabling NUMA balancing / THP to test the hypothesis (rejected: system change, forbidden); running experiment (c) (deferred by the student).

## D-027 (2026-12-05): MPI-level implementation inside MVAPICH2 2.3.7 (supersedes the "no MPI library" scope of D-005/D-008)
- **Decision:** implement the paper's designs inside the real MPI library the authors used: MVAPICH2 2.3.7 (BSD licence, OFA-IB-CH3 "mrail/gen2" channel), built from the official tarball in user space (`/home/student4/BT2024105/mpi_work`) by `mpi/build_mvapich2.sh`; our changes are kept as one patch, `mpi/patches/0001-odp-registration-modes.patch` (the 21 MB source tree is not committed).
- **Why MVAPICH2:** it is the paper's base; its gen2 channel already has the registration cache (`dreg.c`), pre-registered vbuf pools, the eager protocol, RPUT (RDMA-write rendezvous = Pin-down) and R3 (packetized send/recv rendezvous = the paper's Basic). Only registration, cache bypass and the Optimal protocol had to be added. Builds with gcc 4.8.5 + MLNX_OFED 4.3 headers.
- **Alternatives rejected:** Open MPI + UCX (UCX refuses implicit ODP on FW < 12.21; different protocol stack), MPICH ch3:nemesis (no IB rendezvous code to modify), staying with the standalone prototype (cannot run MPI benchmarks/applications).
- **Launching:** hydra `mpiexec -launcher pbs` = PBS TM (`tm_spawn`), the same mechanism pbsdsh uses; configure needs `LIBS="-lcrypto -lpthread"` because PBS Pro's `libpbs` depends on them (otherwise hydra silently drops the PBS launcher and could only use ssh).
- **Runtime switches added by the patch:**
  - `MV2_ODP_MODE=pin|explicit|implicit` — pin = original; explicit = user buffers registered with explicit ODP (+ prefetch, `MV2_ODP_PREFETCH`) through the cache, vbufs pinned; implicit = one implicit-ODP key per HCA (whole address space) used by `register_memory()`, the vbuf pools and `dreg_register()` (registration cache bypassed entirely).
  - `MV2_ODP_ZSR=1` (with implicit + `MV2_RNDV_PROTOCOL=RPUT`) = Implicit-ODP-Optimal: one extra RC QP per non-SMP peer created in `MPI_Init` (QPN/LID exchanged through PMI), receiver posts the user buffer on it + prefetch before the CTS, sender prefetches and does one IB SEND from the user buffer; the normal MVAPICH2 FIN is sent after the send completion, exactly once, from the rput push (fixed after a duplicate-FIN bug).
  - `MV2_ODP_STATS=1` = per-process counters at exit (registrations, implicit returns, dreg bypasses/hits, prefetches, peak pinned bytes, peak VmPin, ZSR counts).
- **Scheme definitions used for experiments:** Pin-down = `pin`+RPUT; Explicit-ODP = `explicit`+RPUT; Implicit-ODP-Basic = `implicit`+R3; Implicit-ODP-Optimal = `implicit`+RPUT+ZSR. Common: `MV2_USE_RDMA_FAST_PATH=0` (eager via send/recv in every scheme, like the paper), `MV2_USE_SRQ=0`, `MV2_USE_ZCOPY_BCAST=0`, `MV2_USE_ZCOPY_REDUCE=0`.

## D-028 (2026-12-05): Hardware constraints discovered at MPI level (verified on compute00/01)
- **Implicit key cannot carry remote access** on Connect-IB FW 10.10/MLNX_OFED 4.3: registration with REMOTE_READ/WRITE fails, local-only succeeds → no RDMA through the implicit key. This matches the paper's Table I ("Implicit-ODP: no RDMA read/write"). Consequence: RDMA fast path, RPUT/RGET data transfer and zero-copy collectives cannot use the implicit key; Basic uses R3 and Optimal uses ZSR (send/recv), exactly as in the paper.
- **No ODP for SRQ receives** (`rc_odp_caps = 0xf`, no `SRQ_RECV`): MVAPICH2's default shared receive queue made the first eager receive fail ("remote invalid request"). Consequence: `MV2_USE_SRQ=0` for all schemes.
- **Zero-copy shared-memory collectives use RDMA writes** → disabled (`MV2_USE_ZCOPY_BCAST/REDUCE=0`) in all schemes; the patch aborts with a clear message if they are left on in implicit mode.
- **Login node kills a user's processes when the SSH session ends** → long builds run inside a held-open SSH session (not nohup/setsid).

## D-029 (2026-12-05): MPI-level measurement design and reporting rules
- **Decision:** the MPI-level Fig. 11/13 comparison uses job 08: 6 variants (4 paper schemes + prefetch-off ablations for Explicit-ODP and Optimal), OSU 5.9 `osu_latency -i 1000 -x 200` and `osu_bw -i 100 -x 10`, 3 repetitions each, ratios always to Pin-down **of the same job**, plus `mpi_first_iter` (first iteration on fresh malloc'd memory; 64 buffers round robin to load the registration cache) and the `MV2_ODP_STATS` counters.
- **Why:** same-job ratios remove day-to-day link differences; OSU is what the paper used; the counters give direct evidence for cache elimination and pinned memory instead of inferring them from timings. 200 warm-up iterations because job 35251 showed a large first-size outlier with 10 (first touch of vbuf pools under ODP).
- **Reporting:** "Optimal without prefetch" is our diagnostic ablation, never the paper's design. Verdicts per claim are in `reports/JOB_35252_MPI_RESULTS.md` §6.
- **Alternative rejected:** more repetitions/longer runs — repetitions already agree within ~2 %; extra node-hours would not change the verdicts.

## D-030 (2026-12-05): Applications — NPB 3.4.2, Graph500 3.0.0, AWP-ODC-OS (CPU) investigation
- **NPB 3.4.2** (MPI, official NASA tarball, sha256 recorded on first download): built by `mpi/build_npb.sh` for CG, EP, FT, IS, MG, LU, SP, BT, classes A/B/C (process count chosen at run time). **Compatibility fix:** gfortran 4.8.5 has no `ieee_arithmetic` module; NPB uses it only for `ieee_is_nan()` in result verification, replaced by the equivalent IEEE test `x /= x` (no `-ffast-math`); kernels unchanged. Binaries are copied to `mpi_work/npb/bin` (umask-readable) because the tarball's directories are mode 700 and the job account cannot enter them — copying instead of chmod (permission rule).
- **Graph500 3.0.0** (official reference, GitHub tag `graph500-3.0.0`): its BFS uses the AML layer with per-node aggregation, which matches the paper's description ("root processes per node receive random messages"). Built by `mpi/build_graph500.sh` (`graph500_reference_bfs`).
- **AWP-ODC:** the public AWP-ODC-OS `master` is GPU-only (CUDA). Its `develop` branch (commit 436cc94) contains a CPU version (C++11, MPI + OpenMP, `cpu_vanilla` kernels, 2-D pX×pY decomposition, homogeneous medium via MEDIASTART=0). The paper's 8×4×4 3-D grid suggests the older closed CPU code; the open CPU version is the same code family but **not identical** — results will be labelled "AWP-ODC-OS (CPU, develop)". Build pending.

## D-031 (2026-12-05): Whole-node job requests; jobs 35256/35257 invalid for timing
- **Finding:** PBS reports 40 cpus per node (hyperthreads) with `sharing = default_shared`; jobs requesting `ppn=20` can share a node. Jobs 35256 (micro variants) and 35257 (NPB variants) both ran on compute00 → their timings and node-wide counters are contaminated (Pin-down even showed ODP faults from the other job). Their correctness results (all PASS/SUCCESSFUL) remain valid.
- **Decision:** all measurement jobs request whole nodes (`ppn=40`) and log the jobs present on each node at start (`node_sharing_check`, read-only `pbsnodes`). Earlier measurement jobs (34026–34030, 35252, 35253, 35255) ran without overlapping jobs.

## D-032 (2026-12-05): Paper protocol split — 16 KB eager threshold for all schemes
- **Finding (job 35258):** MVAPICH2 2.3.7 on Connect-IB uses `MV2_IBA_EAGER_THRESHOLD = 131072`, so messages ≤ 128 KB are eager and never use the rendezvous designs (Basic packetized / Optimal zero-copy). In NPB class A at 64 ranks Optimal therefore sent **0** zero-copy messages and behaved exactly like Basic.
- **Paper:** Fig. 11 — "all schemes achieve the same performance for message sizes smaller than 16K bytes"; Basic deviates from 16 KB → the paper's split is ~16 KB (also typical in MVAPICH2's own EDR tuning tables, 16–20 KB vbufs).
- **Decision:** from job 35259 on, all schemes use `MV2_IBA_EAGER_THRESHOLD=16384 MV2_VBUF_TOTAL_SIZE=16384`. Jobs 35252/35253 (128 KB default) are kept as an additional data point, clearly labelled.

## D-033 (2026-12-05): Improvement variants (never replacing the paper design)
Named variant tokens (job 11 / `lib_npb_run.sh`); the paper-faithful scheme is always run alongside:
- `rnr1` — `MV2_DEFAULT_MIN_RNR_TIMER=1` (0.01 ms instead of 0.64 ms). Paper Fig. 6 "Implicit-ODP-Tuned" uses a smaller RNR timer; job 35253: Optimal 1 MB 2.04× → 1.65×, Basic 4 MB 1.24× → 1.06× of Pin-down.
- `pf2` — sender prefetch at RTS time; `pf3` — the paper's prefetch points but asynchronous (helper thread), because `ibv_exp_prefetch_mr` blocks on this driver while the paper assumes "an asynchronous verbs-level call"; `pf0` — no prefetch. Job 35253: pf3 best (1.02–1.10× at 1–4 MB).
- `mpl` — `MV2_ODP_MEMPOLICY=local`: per-process explicit local memory policy (`set_mempolicy`), which makes the kernel's NUMA balancing skip the process; counters in job 35253 show ~1 invalidation/s (NUMA-balancing scan period) for ODP schemes only.
- `mma` — `MALLOC_MMAP_MAX_=0 MALLOC_TRIM_THRESHOLD_=-1` (standard malloc settings read by MVAPICH2's allocator): freed memory is not unmapped, so frees do not invalidate implicit-ODP pages (NPB FT: ~57 000 invalidations/node in 20 s without it).
- Node-wide ODP/HCA counters are printed per run (`node_*` in `MV2_ODP_STATS`).

## D-034 (2026-12-05): Optimal completes without a FIN message (paper Fig. 10b); placement fix
- **Fidelity gap found (job 35259 + paper re-read):** our first Optimal (ZSR) sent MVAPICH2's RPUT FIN packet after the IB SEND had completed. The paper's Fig. 10b has no FIN: "Once the entire message has been received into the receive buffer, the posted MPI recv is completed and returned." The FIN added one message and one round of waiting per transfer (16 KB, no prefetch: 15.3 µs vs Pin-down 11.3 µs).
- **Decision:** the default Optimal (`MV2_ODP_ZSR_FIN=0`) completes the receive on the IB RECV completion and the send on the IB SEND completion (RC ack = data is placed). Both run MVAPICH2's own completion code locally (`MPIDI_CH3_Rendezvous_rput_finish`, and the same steps as the FIN-send completion handler). `MV2_ODP_ZSR_FIN=1` (variant token `fin`) keeps the earlier design for comparison. Optimal results from jobs 35252, 35253 and 35259 were obtained with the FIN design.
- **Placement:** only compute00/05/07 report 40 cpus; the others report 20. So `nodes=4:ppn=40` (job 35260) could never start; it was deleted (qdel, our own job). All jobs now use `select=N:ncpus=20:mpiprocs=20` + `place=scatter:excl` (whole nodes on any node type), and `node_sharing_check` still logs the jobs on each node.

## D-035 (2026-12-05): Prefetch of pre-allocated vbuf regions under implicit ODP (fidelity gap)
- **Finding:** in NPB class A (job 35263) Basic stays very slow even with our OS variants (FT 179 s vs Pin-down 0.37 s), with ~126 000 HCA page faults and almost no invalidations. In Basic the HCA touches only MVAPICH2's vbufs, which MVAPICH2 allocates at MPI_Init and grows at run time. Our patch put them on the implicit key but never prefetched them, so every first HCA access to a vbuf page faulted (receive side: RNR NAK and retry).
- **Paper:** eager/packetized buffers are pre-allocated at MPI_Init (Sec. IV-C), and "we are reusing the same design [7] to pre-fetch communication buffers to avoid page faults" (Sec. IV-A).
- **Decision:** `allocate_vbuf_pool` prefetches each new vbuf region under implicit ODP (`mv2_odp_prefetch_vbuf_region`); `MV2_ODP_PREFETCH=0` (variant token `nvp`) disables it, for the ablation. `MV2_ODP_STATS` prints `vbuf_prefetch_kb`. Results before this change (jobs ≤ 35268) are the `nvp` behaviour.

## D-036 (2026-12-05): Application run settings (Graph500, AWP-ODC-OS) — same for all schemes
- **Graph500 3.0.0:** hangs on ≥ 2 nodes with every scheme (job 35264). Stacks from job 17: MVAPICH2 creates its two-level shared-memory communicator lazily inside `MPI_Ibarrier` (a blocking `MPI_Allreduce`), while AML's barrier polls `MPI_Testany` → deadlock. It is not related to ODP: it works on 1 node. **Setting for all schemes:** `MV2_USE_SHMEM_COLL=0`.
- **AWP-ODC-OS:** (1) every rank opens `input/media.<rank>` even with `MEDIASTART=0` (homogeneous medium, values hard-coded) and crashes without it (job 35265; 4.6 GB of core dumps, removed by job 98) → sparse placeholder files, core dumps off (`MV2_DEBUG_CORESIZE=0`); (2) thread 0 is a manager and `OMP_NUM_THREADS − 1` threads compute, so with 1 thread nothing is computed (job 35268: 3.5 µs/step, all-zero record) → 2 threads per rank, 32 ranks (8 × 4) on 4 nodes, `MV2_ENABLE_AFFINITY=0`.
- **Correctness criteria:** Graph500 built-in BFS validation; AWP: rank 0's per-step velocity record must be non-zero and byte-identical to the Pin-down run.

## D-037 (2026-12-07): Optimal per-message overhead — lean implementation switch, timing, job 35312 not repeated blindly
- **Lean switch.** `MV2_ODP_ZSR_LEAN=1` (token `zl`) polls the second CQ only while zero-copy work requests are outstanding, and uses free lists instead of `malloc`/`free` per message.
  - Same protocol, verbs and order, so it counts as a faithful implementation change.
  - Default **off** until measured. All earlier results used the default.
  - If it is adopted later, it is reported as "lean implementation" next to the unchanged paper-settings results.
- **Timing switch.** `MV2_ODP_ZSR_TIMING=1` (token `zt`) adds a `MV2_ODP_ZSR_STATS` line with the per-message cost breakdown. Measurement only.
- **Build.** Both were built on 2026-12-07 (EXIT=0); the default path is unchanged.
- **Job 35312** (Graph500 `optimal_pf0_rnr1_mpl_mma`, approved): both runs hung before any rank finished `MPI_Init`, on compute00/05/06/07. compute06/07 were never used by us before.
  - No result is reported.
  - The job is not resubmitted without approval; repeating it on compute00–03 is prepared as `23b`.
  - A node launch check comes before any 8-node job.
- **Measured 2026-12-08 (job 35324):** lean saves ≈ 15–25 ns per post (≤ 0.4 µs latency) and has no consistent bandwidth effect. **Kept default off**; it is not used for any reported number (`reports/JOB_35323_35324_PF0_LEAN.md`).
- **Job 23b = 35323 (compute00–03):** `optimal_pf0_rnr1_mpl_mma` on Graph500 validated, 0.97× / 0.94× Pin-down (SCALE 22/24, 1 repetition). Reported as a named variant only; the paper-settings Optimal (1.51× / 1.40×) stays the reproduction result.
- **Other users.** Another project shares the student4 account and submits through the same wrapper. Its jobs (`BT2024001`) are not ours: we never touch them. Our job logs record node sharing.

## Known differences from the paper (so far)
| Aspect | Paper | Ours | Effect |
|---|---|---|---|
| HCA | ConnectX-4 EDR (MT4115) | Connect-IB (MT27600) 🟡 | Implicit-ODP support on Connect-IB **unknown** |
| Link speed | 100 Gb/s EDR (~11.8 GB/s measured in paper) | 4X × 10 Gb/s per lane (40 Gb/s signalling); **measured peak 3 966 MB/s** (job 34026). ~~"SDR, ~1 GB/s"~~ was a misreading of `active_speed` (per lane) — corrected 2026-12-01 | ~3× lower bandwidth; absolute numbers not comparable |
| OFED | MLNX_OFED 3.4-2.0.0 | MLNX_OFED 4.3-1.0.1.0 🟡 | API (experimental verbs) should be similar; to verify |
| Nodes / cores | 16 × 28 = 448 | 8 × 20 = 160 🟡 | 256-process runs impossible; 128 possible at most |
| MPI | authors' modified MVAPICH2 (unreleased) | own 2-process messaging layer (D-005) **and, since 2026-12-05, our own patch of MVAPICH2 2.3.7 implementing the four schemes (D-027), all four validated (jobs 35251/35252)** | MVAPICH2 version differs (paper: 2017 MVAPICH2, ours 2.3.7); our Optimal is a reconstruction from the paper's description |
| Implicit ODP | true implicit MR | implicit if it works, else "arena" emulation (D-006) | arena results = emulated implicit ODP |
| Process count | 128 / 256 | 2 (one per node) | point-to-point only |

## Known limitations
- Absolute performance numbers will never be directly comparable to the paper (different HCA generation and ~3× slower link — corrected from "10×" on 2026-12-01). Only trends (Pin-down vs ODP, Basic vs Optimal) can be compared.

## D-038 (2026-12-07): compute07 excluded from our jobs
- **Evidence (job 35313):** PBS task spawn fails on compute07 (`error 15010 on spawn`), so every `mpiexec -launcher pbs` run including it hangs before start-up. This also explains job 35312.
- **Rule:**
  - our jobs are host-pinned to nodes that passed a start-up check;
  - compute07 is not used until a new start-up check passes;
  - we do not try to repair it (system/admin matter, outside our permissions).
- **Consequence:** whole-cluster (8-node) plans are blocked. A 7-node 128-rank alternative (18–19 ranks per node) needs the student's decision.
- **Update 2026-12-08:** jobs 35323 (compute00–03) and 35324 (compute00/01) were host-pinned away from compute07 and both started normally (64 and 2 start-up lines). compute07 stays excluded from **all** our jobs, pinned or not, until the student approves a new start-up check and it passes. Scripts 24–27 (select=8) must not be submitted in their current form.

## D-039 (2026-12-08): asynchronous prefetch — finding and labelling rule
- **Finding (read-only desk work):** MLNX_OFED's `ibv_exp_prefetch_mr` is the only prefetch API. It has no sync/async flag and is documented as a best-effort hint.
  - The **4.5** driver source (login node) queues the work with `schedule_work()` and returns, so it is **asynchronous by design**.
  - Compute nodes run **4.3**; there the call behaves as blocking in our measurements (jobs 34029, 35324).
  - Open: H1, 4.3 maps inside the call; H2, the worker runs on the caller's CPU and pre-empts it.
- **Our call site (`pf1`) is faithful:** the paper's points, no waiting. It stays the reproduction baseline and is not changed.
- **`pf3` weakness:** in application runs (MVAPICH2 core binding on), the helper thread inherits the rank's single core. Earlier `pf3` application results are interpreted with that caveat.
- **Proposed `pf4`** (named variant, default off, not built yet): `pf3` with the helper bound to a spare CPU. It is labelled "our realisation of the paper's asynchronous call" and its CPU use is reported.
- **Proposed read-only diagnostic job** to separate H1 and H2.
- **Result, job 35368 (2026-12-08, approved):**
  - **H1 rejected, H2 supported.** The 4.3 source and module queue the prefetch (`schedule_work`).
  - At 1 MB the caller uses 6–9 µs CPU of a 54–66 µs call, waits 49–64 µs runnable, with 1 involuntary switch per call (720 of 720), and the pages are mapped at return.
  - **Report wording from now on:** "asynchronous in the driver, but the kernel runs the work on the caller's CPU and pre-empts it, so the caller waits".
  - The identity of the pre-empting task (the worker) is inferred, not observed.
  - `pf1` unchanged; `pf4` still not implemented (needs separate approval).
  - `JOB_35368_PREFETCH_DIAG.md`.
- All of the above needs approval. Report: `reports/ASYNC_PREFETCH_INVESTIGATION.md`.

## D-040 (2026-12-08): 128 ranks on 7 nodes (proposal, not approved yet)
- **Placement:** compute00–06 whole nodes, 19 ranks on compute00/01 and 18 on compute02–06, taken from `PBS_NODEFILE` (`mpiprocs` per host, no `-ppn`). MVAPICH2 default binding; no hyper-threads.
- **Gate first:** `lib_npb_run.sh` `PLACEMENT_EXPECT` checks 128 × `hostname` counts and a 128 × `osu_init` start-up (180 s timeout each) before any measurement, and stops the job on failure.
- **Reporting:** the changed density (18–19 vs 16 per node) is documented. Only ratios to Pin-down from the same job are compared.
- **Scripts:** 24b–27b replace 24–27, which must not be submitted (D-038).

## D-049 (2026-12-09): priority is now speed to the frozen baseline; A3 reduced and prepared; A1-bibw and AWP closed as documentation
- **Student's new priority:** finish the reproduction as quickly as reasonable and move to the extensions; no optional investigations.
- **A2:** job 35505 (script 34, commit `a6de6f9`) was submitted once and is queued ("Not enough free nodes", other users hold nodes). It is **not** resubmitted.
- **A3 reduced:** `35_npb128_classB.pbs` = four paper schemes only, 72 runs (6 benchmarks × 4 schemes × 3 repetitions, rotated order), same gates as A2. Diagnostic variants are dropped (already measured at 64 ranks). Estimate 35–45 min plus queue wait. **Not submitted**; needs approval after A2 passes. `25b` is superseded.
- **A1-bibw closed:** the paper's Fig. 11 is uni-directional latency and bandwidth only. Documented as not part of the paper.
- **AWP-ODC blocked:** no original version/source; no substitute run for the comparison; job 22 and AWP-ODC-SGT dropped.
- **A4 (Graph500 SCALE 26)** follows A3 with its own approval; calibration limited to selecting a valid configuration.
- **Freeze order** (Phase 2) and extension order (Phase 3) as in the student's message; nothing started.

## D-048 (2026-12-09): A2 binding verification revised (fixes A–C approved, D declined); still not submitted
- **Student's question:** how does the rank-map test establish real CPU binding, given `MV2_ENABLE_AFFINITY=0`?
- **Answer:** that setting is used only in the 2-rank OSU jobs (A1, Fig. 11) and in AWP. A2 and all earlier NPB/Graph500 jobs use MVAPICH2's default binding (evidence: script 10's comment, empty `EXTRA_ENV` in the NPB records, job 35357's binding banner). PBS `ncpus=20` does not pin CPUs.
- **Fix A:** the inherited environment is recorded (`inherited_env.txt`). The job stops on `MV2_ENABLE_AFFINITY`, `MV2_CPU_MAPPING`, `MV2_CPU_BINDING_POLICY`, `MV2_CPU_BINDING_LEVEL`, `MV2_HYBRID_BINDING_POLICY`, `MV2_THREADS_PER_PROCESS`, `MV2_SHOW_CPU_BINDING` or `LD_PRELOAD`.
- **Fix B (`mpi_rank_map.c`):**
  - Reads `sched_getaffinity` after `MPI_Init`; `sched_getcpu` is recorded only.
  - **Bound** = all mask CPUs on one physical core, by (package, core) and by sibling list. Both hyper-threads of one core are allowed.
  - **Core sharing** between ranks is rejected by logical-CPU, (package, core) and sibling-union overlap.
  - Records every CPU's topology and every thread's mask.
  - The check logic is in `evaluate()`, unit-tested 13/13.
- **Fix C:** the node facts record `Cpus_allowed_list`, `Mems_allowed_list`, cgroup and cpuset on every node; the job stops if any is missing.
- **Fix D** (`MV2_SHOW_CPU_BINDING` for NPB) declined. `MV2_SHOW_CPU_BINDING` was also removed from step 3, so steps 3–5 have the identical environment and no explicit mapping.
- **Not submitted.**

## D-047 (2026-12-09): A1 documentation corrected; A2 = 128-rank start-up and correctness smoke test (prepared, not submitted)
- **Student accepted A1 (job 35390) as complete** and asked for three documentation fixes, now done:
  - **Bidirectional bandwidth:** marked as not measured and open, not complete (audit row A1-bibw, checklist).
  - **Git 1.8 and the commit:** the job report explains the limitation and how the commit was read from `.git`.
  - **Final analysis:** must show all three repetitions and the bimodal Basic sizes, not only means (job report Sec. 5, final report Sec. 6).
- **A2 redefined** by the student as a short start-up and correctness smoke test at 128 ranks:
  - compute00–06 with 19+19+18×5 ranks; compute07 never;
  - no NPB class B.
- **Prepared:** `cluster_scripts/34_npb128_startup.pbs`, new test program `mpi/tests/mpi_rank_map.c` (test code only), plan `reports/A2_NPB128_STARTUP_PLAN.md`.
- **The job checks at runtime:** the allocation and node-file counts; the libmpi md5; the node CPU topology (via `mpiexec`, since `pbsdsh` output is lost, job 35313); which libmpi the NPB binary resolves to on every node; the launched placement; and, for every rank and scheme, its binding, physical core, library and the data check. It then runs NPB class A CG/EP/IS/MG once per scheme.
- **Rules:** the first failure stops the job; timeouts are 120 s / 240 s; walltime 30 min.
- **Why the check is needed:**
  - binding has so far been seen only on compute00;
  - compute05 has SMT, with unmeasured numbering;
  - login-node `LD_LIBRARY_PATH` resolves the NPB binaries to Intel MPI.
- `24b_npb128_n7_smoke.pbs` is superseded and must not be submitted.
- **Not submitted.**

## D-046 (2026-12-09): A1 approved for exactly one submission; fuller provenance; repetitions reported individually
- **Student's approval** with two requirements:
  1. `provenance.txt` must record the repository commit actually used by the job, the patch 0001 commit (`3510b11`), the libmpi checksum, the build-log path and the exact PBS script and job configuration;
  2. all three repetitions are kept and their variation reported. The "A1 min–max widened by 3 %" rule is only an extension validation gate, **not** proof of statistical equivalence.
- **Script change (recording only; experiment, schemes and settings unchanged):** the provenance block now also writes:
  - the commit, both from `git` and read directly from `.git`, since jobs run as student3;
  - the working-tree status;
  - the patch 0001 last-changing commit and the list of patches;
  - `mpi_work/logs/{configure,make,install}.log` with md5 and time;
  - the configure line, the PBS job id, queue and node file, the script md5;
  - copies of the job script.
- **Submit once; no automatic resubmission.** On any failure, stop and report.
- **Outcome:** submitted once as job 35390 → exit 0, 4/4 data checks PASS, 24/24 runs accepted. These are the frozen paper-settings Fig. 11a/b numbers (`reports/JOB_35390_FIG11_BASELINE.md`).
  - Provenance deviation: the compute nodes' git 1.8 has no `-C`, so the git-derived fields are empty. The commit `4d2f088` was recorded from `.git` directly; patch 0001 = `3510b11` was verified afterwards from the repository.
  - Basic is bimodal at 512 KB–2 MB (one repetition out of three differs); all three values are reported, not only the mean.

## D-045 (2026-12-09): A1 prepared (not submitted); Git cleanup and E1 correctness planned
- **Student's decisions:** agrees with the completion criteria, the three Git decisions (move `pf4` off `master` before the tag, `master` = main branch, diagnostic variants stay) and the E1 → E2 order.
- **A1 prepared:** `cluster_scripts/33_fig11_baseline.pbs`, `analysis/fig11_baseline_stats.py`, `reports/A1_FIG11_BASELINE_PLAN.md`.
  - validated install only: md5-checked, patch 0001 at `3510b11`, source verified file by file;
  - 4 paper schemes, paper settings, compute00 + compute01;
  - 3 repetitions in rotated order; the job stops on any failure.
  - **Not submitted.**
- **Git cleanup plan:** `reports/GIT_CLEANUP_PLAN.md`.
  - Six files from commits `c1690e0`, `da85aae`, `b77bf1e`, `cd3b66a`.
  - The method: a safety tag `pf4-snapshot-2026-12-08` first, then a normal `git rm` commit; no history rewrite.
  - It is required because `build_mvapich2.sh` applies every patch in `mpi/patches/`.
  - **Not performed.**
- **E1 correctness notes:** `reports/E1_CORRECTNESS_NOTES.md`.
  - Skipping a prefetch cannot affect data correctness: implicit MR, `rnr_retry = 7`, and the `pf0` evidence.
  - MVAPICH2's `munmap`/`sbrk` hooks are not enough to know that pages are still resident; the node ODP invalidation counter is the proposed signal, still to be verified.
  - **Not implemented.**

## D-044 (2026-12-09): reproduction completion criterion; extensions only after a tagged freeze, on a separate branch
- **Student's goal:** complete the faithful reproduction, then add performance extensions, presented as two separate parts.
- **Completion criterion and remaining essential work:** `reports/REPRODUCTION_COMPLETION_AUDIT.md`.
  - A1: frozen-build Fig. 11 baseline;
  - A2/A3: NPB at 128 ranks;
  - A4: Graph500 SCALE 26 at 128 ranks;
  - A5: AWP status recorded as BL;
  - A6: final report.
  - Job 32 / `pf4` and AWP-ODC-SGT are optional and do not block the freeze.
- **Literature review, ranking and roadmap:** `reports/EXTENSION_RESEARCH_ROADMAP.md`.
  - Recommended: **E1 residency-aware prefetch elision** first, then **E2 adaptive copy/zero-copy rendezvous**; `pf4` only as a side study.
- **Git:**
  - the reproduction stays on `master` (the repository's main branch);
  - freeze tag `reproduction-baseline-v1`;
  - extensions only on `extension/performance-improvements`, created from the tag, with a separate install `mpi_work_ext`, separate result folders and separate reports;
  - every extension setting is default-off and labelled "extension, not in the paper".
- **Open decision for the student:** whether patch 0002 and the job-32 files leave `master` before the tag (audit §2.4).
- **Nothing implemented or submitted.**

## D-043 (2026-12-08): job 32 submitted once as 35379 — stopped at the first data check; not retried
- **Approved by the student:** "approve job 32" (one submission, unchanged).
- **The stop:** the job stopped because the script's C1 check pattern (`^MPI_ODP_CHECK PASS`) does not match the program's output (`MPI_ODP_CHECK errors=0 PASS`). The data check itself passed, with the binding as planned.
- **Topology evidence:** compute01 has 20 logical CPUs and one hardware thread per core; compute00 has 40 and two. So `pf4sib` is impossible on compute01.
- **No measurements.** Options A/B/C are in `reports/JOB_35379_PF_MICROBENCH_STOPPED.md`. **Waiting for the student's decision; no changes, no job.**

## D-042 (2026-12-08): `pf4` implemented (patch 0002, separate build); prefetch micro-benchmark planned, not submitted
- **Approved by the student:** planning and implementing the micro-benchmark; **no submission** until the final plan is approved.
- **Code:**
  - `mpi/patches/0002-async-prefetch-helper-placement.patch` (0001 unchanged): `MV2_ODP_ZSR_PREFETCH=4` with `MV2_ODP_PF_PLACE=sibling|spare` and `MV2_ODP_PF_CPUS`;
  - fail-closed binding checks; per-request instrumentation; queue drain at `MPI_Finalize`; `MV2_ODP_BIND` per rank;
  - `MV2_ODP_PF_TRACE` instruments `pf3` only on request.
- **Separate install** `/home/student4/BT2024105/mpi_work_pf4/install`; the validated `mpi_work/install` is unchanged.
- **Plan:** `reports/PF_MICROBENCH_PLAN.md`, job script `cluster_scripts/32_pf_microbench.pbs`, analysis `analysis/pfbench_analyze.py`.
  - compute00/01;
  - C1: 1 rank per node; C2: 4 ranks per node; every spare helper on its own unused physical core;
  - 6 variants × 3 interleaved repetitions; ≈ 22–30 min.
- **Labelling:** `optimal` (paper settings, direct call) is the reproduction scheme. `pf0` and `pf3` are named variants. `pf4` is experimental and **never** the paper's result.

## D-041 (2026-12-08): `pf4` placement design and job 30 acceptance/statistics (revised plan, not approved yet)
- **`pf4`: one helper thread per MPI rank**, not per node. The prefetch verb works only on the calling process's own registration and address space; a per-node helper would need a cross-process path that MLNX_OFED 4.x does not have.
- **Two explicit placement modes:**
  - `spare`: unused physical cores of the rank's socket, from a CPU list derived from the measured core map;
  - `sibling`: the SMT sibling of the rank's own CPU.
  - Fail-closed: the run aborts if the binding cannot be set or verified. No fallback.
- **Capacity estimate** (jobs 35303/35323): ≈ 0.5–0.6 core per rank during BFS, so ≈ 8–9 cores per node at 16 ranks and ≈ 9–11 at 18–19, against 4 and 1–2 unused physical cores.
  - `spare` is sound only for 1-rank-per-node micro-benchmarks;
  - applications only in `sibling` mode, labelled as sharing the rank's core;
  - no `pf4` at 128 ranks.
- **Job 30:**
  - results are accepted only after a passed placement/start-up gate, and per run only with exit 0, Graph500 validation SUCCESSFUL, 16 ranks on each of compute00–03 and the expected mode;
  - reported: all three values, mean, sample SD, min–max, paired per-repetition ratios;
  - the min–max decision rule is unchanged; the output marks means below the range (faster) separately;
  - script `analysis/g500_confirm_stats.py`.
- Design and details: `reports/ASYNC_PREFETCH_INVESTIGATION.md` Sec. 8, `reports/EXECUTION_PLAN_2026-12-08.md` Sec. 1–2.
- **Job 30 run 2026-12-08 as job 35357 (approved):** gate passed, 18/18 validated.
  - The variant meets the rule against like-for-like Pin-down. Against paper-settings Pin-down it does not, only because it is faster at SCALE 22.
  - **Wording decided by this result:** "Optimal without prefetch (named variant) runs Graph500 at Pin-down level within run-to-run variation". Never "faster than Pin-down".
  - The measured core map (compute00: ranks on CPUs 0–15; unused cores 16–19 all on socket 1) confirms that `pf4 spare` is unusable at 16 ranks per node.

## D-050 — Final report draft, provenance audit and results manifest (2026-12-09)
- **Decision:** while A2 (job 35505) is queued, write the second draft of `reports/FINAL_TECHNICAL_REPORT.md` (paper-vs-reproduction table for every figure and table, hardware differences, limitations, reproducibility instructions) using only verified results; A2, A3 and A4 are marked PENDING.
- **Provenance audit:** `reports/PROVENANCE_AUDIT.md`, generated with the read-only `analysis/provenance_audit.py`. Each completed job is graded P0–P3 (P1 complete: only job 35390 has a recorded libmpi md5; earlier jobs are attributed to a patch commit by fingerprints in their own output). Gaps are listed, not hidden: no md5 before 35390; no build log for patch `7184d67`; early scripts committed after submission.
- **Manifest:** `reports/RESULTS_MANIFEST.sha256` holds SHA-256 of every file under `results/` (raw results are not in Git); to be regenerated at the freeze.
- **Corrections made:** Fig. 11 wording (Optimal vs Basic is not uniformly ordered: latency better at 512 KB, 2 MB, 4 MB, worse at 1 MB; bandwidth tie at 512 KB, better from 1 MB); small-message ranges; B2 (bidirectional bandwidth) closed as not in the paper; Fig. 12a row split into 64 processes (done) and 128 (PENDING); pf4 text; the audit script's two counting defects (`vmpin_kb_exit=` and duplicated copies).
- **Not done (by instruction):** no job submitted, no experimental code or raw result changed, no pf4/job-32 removal, no branch or tag, no freeze.

## D-051 — A4 prepared: Graph500 SCALE 26, 128 ranks, calibration separated from measurement (2026-12-10)
- Job 35505 (A2) was **deleted from the queue at 2026-12-10 02:20:51 by `student3@master.local`** (PBS trace; never started, no results, not deleted by us). Not resubmitted: the student decides (resubmit A2, or go to A3). Status documents corrected.
- A4 scripts: `36_g500_s26_calib.pbs` (one Pin-down SCALE 26 run, per-rank peak RSS, verdict GO/NO_GO at 48 GB per node, suggests walltime) and `37_g500_s26_measure.pbs` (four paper schemes, REPS default 1, refuses to start without a GO calibration with the same libmpi and Graph500 md5). Gates identical to A2/A3 plus Graph500 md5, MemAvailable and disk gates. Plan: `reports/A4_G500_SCALE26_PLAN.md`. Drafts 26/26b/27/27b marked superseded.
- Calibration results are not final results. Nothing submitted.

## D-052 — A2 resubmitted as job 35615 (2026-12-10)
- The student decided to resubmit A2 after job 35505 was deleted unrun. Submitted once from the unchanged approved version (commit `a6de6f9`; script, `mpi_rank_map.c`, `lib_pair.sh` byte-identical to that commit locally and on the cluster). No retry on failure; A3 and A4 need separate approval.

## D-053 — E1/E2 designed offline (2026-12-10)
- On the student's instruction, E1 (adaptive prefetch skipping) and E2 (adaptive copy vs zero-copy) were designed completely offline: `reports/ext_design/` (`E1_PREFETCH_ELISION_DESIGN.md`, `E2_ADAPTIVE_COPY_ZEROCOPY_DESIGN.md`, `LITERATURE_NOTES.md`, `EXTENSION_IMPLEMENTATION_AND_EVALUATION_PLAN.md`). No reproduction file, raw result or cluster job was touched; no branch or tag created; nothing implemented.
- **Findings that change the plan:** (1) the driver exposes ODP invalidations only as node-wide polled counters (`num_invalidations`, `num_invalidation_pages`), incremented inside the MMU-notifier callbacks before the kernel changes the page (source read on the login node, OFED 4.5; compute nodes run 4.3: to verify by a probe job); no per-event or per-process signal. (2) Under paper settings Graph500 sees ≈ 20 invalidation events per second per node, so a node-wide counter flushes an E1 table every ≈ 50 ms: E1 is expected to help clearly only with `mpl/mma/rnr1`, and cannot beat `pf0`. (3) MVAPICH2 already has a static copy/zero-copy threshold (`MV2_INTER_NODE_R3_THRESHOLD`; sender decides in the RTS, receiver follows), so E2-static is a configuration, not new code; initial `T0 = 256 KB` from job 35390, a hypothesis. (4) Two relevant papers (Subramoni ISC'17, Li SC16) could not be opened; novelty is provisional.
- Implementation waits for the student's approval, the freeze, and the branch.

## D-054 — E1/E2 design revisions after the student's review (2026-12-10)
- Design direction approved by the student; **not** approval to implement or to submit jobs. Revisions made in `reports/ext_design/`:
  - **E1:** the race between the counter read and the NIC access is documented (Sec. 2.4); no zero-stall claim (Sec. 2.5); counter-read overhead measurement (open/read/close, pread, lseek, parse, contention, break-even hit rate `2Tr/(Tp+Tr)`); the OFED 4.3 probe verifies ordering, increments, reset/decrease behaviour and cross-process visibility; a three-state trust rule (TRUSTED/SUSPECT/DISABLED) with a start-up self-test and an optional fault guard; unit tests T1–T14.
  - **E2:** the "never worse than the better of Basic and Optimal" statement is an experimental target; E2 is split into L0 static tuning (existing MVAPICH2 `MV2_INTER_NODE_R3_THRESHOLD`, not our contribution), L1 start-up calibration and L2 online adaptation, each with its own overhead; modes renamed `off/static/calibrate/online`.
  - **Source finding (E2):** the decision point (`MPIDI_CH3I_MRAIL_Prepare_rndv`, Step 1.5) controls the protocol on the sender and travels in the RTS, **but the receiver can re-decide** (the same function runs in `MPIDI_CH3_Prepare_rndv_cts`) **and the sender's CTS handler does not copy the CTS protocol** (it dispatches on its own request). Consistency holds today only because both sides apply the same static threshold to the same size. A sender/receiver mismatch (sender RPUT, receiver R3) would hang or corrupt; L1/L2 need an agreement check, a receiver adoption rule and a CTS guard. `MV2_R3_THRESHOLD` alone does not control inter-node messages; only `MV2_INTER_NODE_R3_THRESHOLD` does.
  - Plan: hypotheses/measurements/success-failure tables for E1, E2 and E1+E2; minimum 7 jobs (≈ 6.5–7 h cluster time) for a defensible result.
- Nothing implemented, no job submitted, no branch or tag, master code untouched.


## D-055 — Time budget 12–14 h: two parallel workstreams (2026-12-10) — PLAN PROPOSED, awaiting approval
- The student set a 12–14 h total budget and then chose parallel workstreams: **A** reproduction in the background (A2 job 35615 stays queued untouched; A3, A4 and A5 stay in the plan, scripts prepared offline, submitted one at a time with separate approval); **B** extension development started now, **E2 startup calibration (L1) only**; E1 and E2-L2 deferred.
- Plan: `reports/REVISED_EXECUTION_PLAN_12H.md` (v2). Key points: freeze = the code and the verified evidence at tag `reproduction-baseline-v1`; A2–A4 results are **post-freeze additions** (results/documents only, same libmpi md5, separate manifest `RESULTS_MANIFEST_POSTFREEZE.sha256`, labelled in report, audit and status documents); extension branch from the tag; extension build, patches (`mpi/patches_ext/`), tests and binaries (`mpi_work_ext/`) separate; on the cluster all extension work in a separate clone `ext_clone` so that job 35615's run-time dependencies in the master clone are never changed.
- Build ladder: B0 (patch 0001 only, must equal the frozen sources/symbols), B1 (+E2 patch, default off), E2-off regression against A1 in the same job (J2a). Minimum jobs: J1 smoke+correctness, J2 regression+sweep, J3 applications, all two-node, each needing separate approval.
- A5 is documentation only (AWP-ODC status). Open questions to the student: approve v2; waive the one-job-at-a-time rule for 2-node extension jobs while A2 is only queued; go-ahead for F1/F2/F4/F5 (safety tag, pf4 removal commit, baseline tag, branch); J3 application set.
- Nothing implemented, no tag or branch created, no job submitted or cancelled, master code untouched.

## D-056 — Freeze steps F1/F2 executed (2026-12-10)
- Approved by the student with plan v2. F1: annotated safety tag `pf4-snapshot-2026-12-08` on `08fafad`, pushed. F2: one normal commit removing only `mpi/patches/0002-async-prefetch-helper-placement.patch`, `mpi/tests/mpi_pairs_check.c`, `cluster_scripts/32_pf_microbench.pbs`, `analysis/pfbench_analyze.py`, `reports/PF_MICROBENCH_PLAN.md`, `reports/JOB_35379_PF_MICROBENCH_STOPPED.md`. Checks: `mpi/patches` holds only patch 0001 (md5 `52edf434fa0e34ce236abfbd27ee6bea`), `sh -n` passes on all cluster/build scripts, `RESULTS_MANIFEST.sha256` all files OK. Historical documents keep their references; pf4 is recoverable from the tag. Cluster master clone untouched (job 35615).

## D-057 — Reproduction baseline frozen; extension branch created (2026-12-10)
- Tag `reproduction-baseline-v1` (annotated, pushed) = commit `43fb29b` (pf4/job-32 removed, D-056); tag `pf4-snapshot-2026-12-08` = `08fafad`; branch `extension/performance-improvements` created from the tag and pushed. Verified before tagging: `RESULTS_MANIFEST.sha256` 1031/1031 OK, patch 0001 md5 `52edf434fa0e34ce236abfbd27ee6bea`, frozen libmpi md5 `576b17f3411046ad5968bd711d72b941` (read-only check on the cluster), job 35615's three dependency files unchanged (md5 `d331f901…`, `7fb70e1a…`, `edb92af6…`), job 35615 still queued, cluster master clone untouched at `a6de6f9`.
- A2 (35615), A3, A4 pending: NOT part of the tag. Results arriving later are post-freeze additions (results/documents only, same libmpi md5), listed in `reports/RESULTS_MANIFEST_POSTFREEZE.sha256` (created when the first one arrives); the tagged manifest is never rewritten.
- Extension work: branch `extension/performance-improvements`, cluster clone `/home/student4/BT2024105/ext_clone`, install `mpi_work_ext/` (`mpi/build_mvapich2_ext.sh`, refuses reproduction directories). Extension status entries are kept in this file on that branch.

## D-058 — E2 (L1) implemented offline on the extension branch (2026-12-10)
- Design simplification found while implementing: forcing the copy / zero-copy path during calibration needs **no new flag in the hot path**: the existing `rdma_inter_node_r3_threshold` is set to 2^30 (copy) or 0 (zero-copy) on the two measuring ranks in lockstep, so `MPIDI_CH3I_MRAIL_Prepare_rndv` is not modified and the disabled mode is trivially unchanged. The `_T` override and mode `static` were dropped (that is L0 = existing knob). The new code lives in `ibv_ext_e2.h` + a driver appended to `ibv_rndv.c` (no new .c file, so no Makefile/automake change) and two hook calls (`init.c`, `initthread.c`).
- Patch `mpi/patches_ext/0011-ext-e2-startup-calibration.patch`; unit tests (4135 checks pass, login-node gcc); correctness program; prepared jobs J1 (`40_…`), J2 (`41_…`), J3 (`42_…`, refuses to run until `L0_BEST` is set from J2), `lib_ext_gate.sh`, `analysis/ext_e2_tables.py`. Details: `reports/ext_design/E2_L1_IMPLEMENTATION.md`.
- Build ladder: B0 (patch 0001 only) building in `mpi_work_ext` since 04:24; B1 (+0011) next. **No job submitted; J1–J3 each need the student's separate approval.**

## D-059 — B0 and B1 built and verified on the cluster (2026-12-10)
- B0 (patch 0001 only) matches the frozen build in sources and exported symbols; the 1 504-byte size difference is verified to be exactly 376 embedded path strings × 4 characters. B1 (+0011) built after fixing one string-literal defect in the patch (`edd28fc`): 0 errors, no warning in touched files, exactly two new exported symbols, identical undefined symbols and dependencies, only 8 existing functions differ (2 init hooks, 6 `__LINE__` immediates). Details and checksums: `reports/ext_design/E2_L1_BUILD_VERIFICATION.md`.
- Student's rule (2026-12-10): ALL project code executes on the cluster only; three earlier laptop runs of non-MPI helper code are disclosed there and superseded. J1, J2, J3 not submitted; awaiting the student's review and approval of J1.
## D-060 — Documentation pass while J1 (35665) and A2 (35615) are queued (2026-12-10)
- Student's instruction: use the queue wait for documentation only. Done: `README.md` (none existed), final report third draft (plain-language Sec. 0, glossary, method summary, extension Sec. 11, pending register Sec. 12; stale A2 job id 35505 -> 35615, patch size 740 -> 823 lines, pf4 wording), `reports/SUBMISSION_AUDIT.md` (12 findings, claims needing qualification, checklist). No result was added or changed; all PENDING items stay pending. Presentation material: `reports/PRESENTATION.md` (20 slides with speaker notes, real figures only, PENDING marked) on the extension branch.
- Open decision for the student: hand in raw `results/` (23 MB) as a separate archive, and which branch is the deliverable.

## D-061 — J1b prepared: J1 on any two eligible nodes (2026-12-10), NOT submitted
- J1 (35665, compute00+compute01) is still queued; compute00 is held by other users' long jobs. Prepared `cluster_scripts/43_ext_e2_j1b_correctness_anypair.pbs` (copy of script 40; only name, results prefix `e2j1b_`, node request and node validation differ). Script 40 and job 35665 are unchanged.
- PBS cannot express "any node except compute07" here (node resources: arch, host, mem, ncpus, vnode only; no negation in `select`), so the request line names two hosts (currently compute01 + compute03, to be re-checked before submission); the script accepts any two distinct nodes of compute00..compute06 and stops otherwise (checked on the cluster login node with sample node files).
- Submission would need the student's approval, and approval to delete 35665 so that J1 is not run twice. `ext_clone` has not been pulled yet.

## D-062 - J1b submitted as a second job and passed (2026-12-10)
- Student's explicit approval: submit J1b once, keep J1 35665 and A2 35615. This supersedes the "delete 35665 first" condition in D-061. Submitted once: job 35911, compute01+compute03.
- Result: 13/13 runs pass (`reports/ext_design/E2_J1B_RESULTS.md`). The chosen threshold (1 MB) is the top of the probe range, so no crossover was found; performance is undecided until J2.
- 35665 is still queued and would repeat the same tests on compute00+01; the student decides whether to keep it. J2 and J3 are not submitted.

## D-063 - J2 prepared with a selectable node pair, NOT submitted (2026-12-10)
- Student's instruction: prepare only. Script 41 updated: default pair compute01+03, `make_j2_pair.sh` for others, gates now enforce B1 library md5, patch md5s, clean tree, exclusive nodes; explicit `MV2_ODP_EXT_ADAPTIVE=off`; walltime 45 min. Plan and the effect of the 1 MB calibration limit: `reports/ext_design/E2_J2_PLAN.md`. The four fixed-threshold variants of the approved plan are kept.

## D-064 - Small J3 prepared, NOT submitted; 4 h left (2026-12-10 15:20)
- Student: 4 h remaining, finish existing work. `cluster_scripts/44_ext_e2_j3min_ft_is.pbs`: NPB class B FT and IS, 32 ranks, pin/optimal/calibrate, 3 repetitions, compute02+04; independent of J2. Script 42 is not used. A3 and A4 are left out; A2 stays queued.

## D-065 - Four-node limit; J1 35665 and A2 35615 cancelled (2026-12-10 15:49)
- Student's permanent rule: at most 4 compute nodes allocated to project experiments at once.
- Both cancelled on the student's authorisation (ownership checked in the wrapper audit log; verified gone). A2/A3/A4 (7 nodes) are therefore dropped and reported as not run.
- J2 and J3 approved on compute01+03 and compute02+04; not submitted yet because job 35933 (not ours) took compute01, 02, 04 at 15:47.

## D-066 - J2 (script 45) = job 35935, J3 (script 44) = job 35936, submitted once (2026-12-10 15:51)
- Student's explicit approval. compute01+03 and compute02+04 (4 nodes total). Queued behind job 35933 (not ours). E2 result tables use medians.

## D-067 - Final E2 result recorded as measured; no further tuning (2026-12-10)
- Jobs 35935 and 35936 verified. E2 is reported as a negative result for applications; implementation unchanged.
