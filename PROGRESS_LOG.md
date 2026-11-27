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
