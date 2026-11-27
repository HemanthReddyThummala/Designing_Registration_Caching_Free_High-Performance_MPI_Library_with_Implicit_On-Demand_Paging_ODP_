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

## Known differences from the paper (so far)
| Aspect | Paper | Ours | Effect |
|---|---|---|---|
| HCA | ConnectX-4 EDR (MT4115) | Connect-IB (MT27600) 🟡 | Implicit-ODP support on Connect-IB **unknown** |
| Link speed | 100 Gb/s EDR | 4X 10 Gb/s (SDR) 🟡 | ~10× lower bandwidth; absolute numbers not comparable |
| OFED | MLNX_OFED 3.4-2.0.0 | MLNX_OFED 4.3-1.0.1.0 🟡 | API (experimental verbs) should be similar; to verify |
| Nodes / cores | 16 × 28 = 448 | 8 × 20 = 160 🟡 | 256-process runs impossible; 128 possible at most |
| MPI | authors' modified MVAPICH2 (unreleased?) | to be decided in Phase C | — |

## Known limitations
- Absolute performance numbers will never be directly comparable to the paper (different HCA generation and 10× slower link). Only trends (Pin-down vs ODP, Basic vs Optimal) can be compared.
