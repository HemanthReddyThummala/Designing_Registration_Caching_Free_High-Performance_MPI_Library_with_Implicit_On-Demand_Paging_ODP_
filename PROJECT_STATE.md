# PROJECT STATE

_Last updated: 2026-11-25 18:50 IST_

## Current objective
Reproduce (functionally, and as faithfully as our hardware allows) the HiPC 2017 paper
**"Designing Registration Caching Free High-Performance MPI Library with Implicit On-Demand Paging (ODP) of InfiniBand"** (Li, Lu, Subramoni, Panda — OSU).

**Current phase: Phase B — check whether IMPLICIT ODP actually works on our cluster.**
This is a go/no-go gate. No MPI build and no alternative library work until it is answered.

## Environment

### Verification legend
- ✅ VERIFIED = we have saved output in this project that shows it.
- 🟡 REPORTED = told to us by the student from an earlier audit; the evidence file
  (`system_audit_output.txt`, original location
  `/home/student4/.pbs_route/output/student4_20261125_183319_194567160.out`) is **not yet in the local project**.
- ❓ UNKNOWN = not checked yet.

| Item | Value | Status |
|---|---|---|
| Compute nodes | 8 (compute00 – compute07) | 🟡 REPORTED |
| PBS queue | `workq` | 🟡 REPORTED |
| Queue max resources / walltime | — | ❓ UNKNOWN (checked by 01_odp_audit.pbs §9) |
| Working directory | `/home/student4/BT2024105` (home `/home/student4`) | 🟡 REPORTED |
| OS / kernel | CentOS 7.4.1708 / 3.10.0-693.el7.x86_64 | 🟡 REPORTED |
| CPU / RAM | 2 × Xeon E5-2630 v4 (10 cores each) / ~125 GB | 🟡 REPORTED |
| HCA | Mellanox MT27600 Connect-IB, `mlx5_0`, FW 10.10.5020 | 🟡 REPORTED |
| Driver / OFED | mlx5_core 4.3-1.0.1 / MLNX_OFED_LINUX-4.3-1.0.1.0 | 🟡 REPORTED |
| Link | 4X, 10 Gb/s (= SDR speed, ~1 GB/s max) | 🟡 REPORTED |
| ODP_SUPPORT (explicit ODP) | present | 🟡 REPORTED |
| RC ODP SEND/RECV/WRITE/READ | present | 🟡 REPORTED |
| **ODP_SUPPORT_IMPLICIT** | **NOT shown in previous ibv_devinfo output** | 🟡 REPORTED — **critical, under investigation** |
| ODP verbs API in headers (`ibv_exp_reg_mr`, `IBV_EXP_ACCESS_ON_DEMAND`, implicit size, prefetch) | — | ❓ UNKNOWN |
| Implicit registration actually succeeds | — | ❓ UNKNOWN |
| ODP page-fault counters in /sys | — | ❓ UNKNOWN |
| Locked-memory limit (`ulimit -l`) | — | ❓ UNKNOWN |
| Internet access (login / compute node) | — | ❓ UNKNOWN |
| MPI installations | broken MVAPICH2 2.0 module, OpenMPI 1.10.0, OpenMPI 2.1.1, MPICH 3.2.1 (ch3:nemesis), Intel MPI | 🟡 REPORTED |

## Implementation status
- Paper fully read; design and methodology extracted (see DECISIONS.md, "Paper summary for reproduction").
- No MPI library built. No benchmark code written yet (deliberately — waiting for Phase B).
- Phase B audit script written: `cluster_scripts/01_odp_audit.pbs` (**not yet run**).

## Completed work
1. Inspected local project (only the paper + 3 empty Markdown files existed).
2. Read the paper completely.
3. Quick web check: ODP runtime parameters (`MV2_USE_ODP`, `MV2_USE_ODP_PREFETCH`) are documented for
   **MVAPICH2-X** (binary-only distribution). No public source code/patches from the authors found yet (search not exhaustive).
4. Wrote Phase B audit script.

## Remaining work
- [ ] Copy `system_audit_output.txt` into the local project so the 🟡 items can be checked.
- [ ] Run `01_odp_audit.pbs`, bring back its output, analyse it → GO / NO-GO for implicit ODP.
- [ ] Phase C: choose MPI path (authors' implementation if obtainable; otherwise documented port).
- [ ] Phase D: build plan (user space only).
- [ ] Phase E: functional proof that ODP is exercised (page-fault counters etc.).
- [ ] Phase F: verbs-level benchmarks (paper Figs. 4–6), MPI-level latency/bandwidth (Fig. 11), applications if possible (Figs. 12–13).
- [ ] Phase G: final analysis/report.

## Exact next action
**Student:** (1) copy `system_audit_output.txt` into this project folder; (2) upload
`cluster_scripts/01_odp_audit.pbs` to `/home/student4/BT2024105/`, submit with `qsub`, and send back
`/home/student4/BT2024105/odp_audit/odp_audit_<JOBID>.txt`.
