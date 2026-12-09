# E2 (L1) build verification — B0 and B1 (cluster, 2026-12-10)

All builds and checks ran on the cluster login node in `ext_clone` / `mpi_work_ext` (gcc 4.8.5, x86_64). Nothing was run on the cluster nodes; no MPI program has run yet. Earlier, three local (laptop) runs of non-MPI helper code happened (unit-test compile, analysis-script test on mock data); they are superseded by the cluster runs below and are not evidence.

## B0 — patch 0001 only (`EXT_STAGE=B0`) vs the frozen build
| Item | Result |
|---|---|
| Patches applied | only `0001-odp-registration-modes.patch` (md5 `52edf434fa0e34ce236abfbd27ee6bea`) |
| Patched source | `git diff pristine` md5 identical to the frozen tree's; `diff -r` differs only by four generated hwloc configure files that exist only in the frozen tree |
| Configure | identical except `--prefix`; gcc 4.8.5; `-O2 -g` |
| Errors / warnings | 0 errors, 16 warnings (redefined `VERSION`/`HAVE_*` macros in romio/hydra headers; Fortran "nonexistent include directory"); none in files touched by patch 0001 |
| Library | B0 md5 `3c22057dcc8815b0a8204da4f54b5ce7` (frozen `576b17f3…`), 45 163 008 bytes (frozen 45 127 792); copy kept as `mpi_work_ext/libmpi_B0.so` |
| Exported symbols | 4953 in both, identical |
| 1 504-byte size difference | verified: `.text`, `.data`, `.bss` identical; `.rodata` +1 504 and the debug sections differ. The frozen `.rodata` holds 376 occurrences of `BT2024105/mpi_work/`, B0 holds 376 of `BT2024105/mpi_work_ext/` (4 characters longer): 376 × 4 = 1 504 exactly |
Logs: `mpi_work_ext/logs/b0_{configure,make,install}.log`.

## B1 — patches 0001 + 0011 (`EXT_STAGE=B1`)
Source revision: extension branch commit `edd28fc` (cluster `ext_clone` at the same commit, clean). Patch 0011 md5 `4febc0e05d71e2ae78d50a140cb9cd52`; patch 0001 unchanged. Patches change 12 files (1 047 insertions).
First B1 attempt **failed to compile** (a string literal in the self-check message was split over two lines by my patch-generation script); fixed without design change (`edd28fc`), rebuilt successfully.
| Item | Result |
|---|---|
| Errors / warnings (default flags) | 0 errors; 6 warnings, all the same generic header warnings as B0; none in `ibv_rndv.c`, `ibv_priv.c`, `init.c`, `initthread.c` |
| Extra check `-Wall -Wextra` on `ibv_rndv.c` | 2 warnings, both in the existing header `rdma_impl.h:600` ("type qualifiers ignored on function return type"); none in the E2 code |
| Library | md5 `e302c5a515e8370f468da225a13a80db`, 45 185 488 bytes |
| Exported symbols vs B0 | +2 only: `MPIDI_CH3I_ext_e2_startup` (T), `mv2_ext_e2_zsr_sends` (T); nothing removed or changed (4953 → 4955). Local symbols added: `e2_env_int`, `e2_median`, `e2_sizes` |
| Undefined symbols | 264 in B0 and B1, identical (the new code needs no new external symbol) |
| Dynamic dependencies (`ldd`) | identical to B0 |
| `sizeof(unsigned long)` | 8 (standalone gcc 4.8.5 program on the cluster; also `sizeof(long)` = 8, `sizeof(int)` = 4) |
| Unit test (cluster, final patch) | `e2_decision_unit: 4135 checks, 0 failures` |

### Function-level comparison B0 → B1 (disassembly, addresses and `# …` comments normalised)
5148 → 5154 functions; only-in-B1 = the two new functions, two small static helpers and their PLT stubs; none removed. Of the existing non-PLT functions only **8** changed:
- `PMPI_Init`: one added `callq MPIDI_CH3I_ext_e2_startup` (the hook).
- `PMPI_Init_thread`: the same hook call, plus compiler register re-allocation around it.
- `MPIDI_CH3I_MRAILI_Rendezvous_rput_push`, `…_rget_push`, `…_r3_ack_send`, `MPIDI_CH3I_MRAIL_Prepare_rndv_transfer`, `MRAILI_RDMA_Get_finish`, `MRAILI_RDMA_Put_finish`: instruction count unchanged; the **only** differences are immediates equal to `__LINE__` (+1), caused by the one `#include "ibv_ext_e2.h"` line added near the top of `ibv_rndv.c`. No behavioural change.
`MPIDI_CH3I_MRAIL_Prepare_rndv`, the CTS handler, `mv2_zsr_*` and every other path are byte-for-byte equal after normalisation. PLT stubs differ only by their position (2 099 → noise, not content).
Tool: `mpi_work_ext/funcdiff.py`, `fdump.py`; output `mpi_work_ext/funcdiff_b0_b1.txt`.

### Extension-off path
With `MV2_ODP_EXT_ADAPTIVE` unset/`off` the added code is one call per `MPI_Init`/`MPI_Init_thread` that executes `getenv("MV2_ODP_EXT_ADAPTIVE")`, one `strcmp`, and returns before any MPI call or state change (`int orig = rdma_inter_node_r3_threshold` is only read). The per-message rendezvous decision functions are unchanged (above). This is the static evidence; the dynamic evidence is J2(a) (not yet run).

### ZSR counter accessor (source review)
`mv2_ext_e2_zsr_sends()` returns the file-static `unsigned long mv2_zsr_n_send` (ibv_priv.c). It is initialised to 0 and incremented once per posted ZSR send in `mv2_zsr_try_send` (`++mv2_zsr_n_send`, after `ibv_post_send`); repeated pushes of the same request return earlier without incrementing; it is never reset. 64-bit: no practical overflow, and the differences used by the self-check are taken with unsigned subtraction (wrap-safe). The accessor performs a plain read: no lock, I/O or side effect. Progress is single-threaded (async progress thread not enabled), so the read is on the incrementing thread.

## Residual risks (kept explicitly; also in `E2_L1_IMPLEMENTATION.md`)
1. **Hang inside a measurement block:** the timeout is checked only between blocks; a hang inside a forced-path block is not recovered in-band (only the job walltime ends it).
2. **Fatal MPI errors:** a real MPI communication error aborts the job (default fatal handler); it does not fall back silently.
3. **Inconsistent environment across ranks:** if `MV2_ODP_EXT_ADAPTIVE` differs between ranks the first broadcast would hang; `mpiexec` forwards the environment uniformly, and this is an assumption.
Plus, not yet verified at run time: the in-band protocol self-check (a copy block issues no ZSR send; a zero-copy block above the eager limit issues exactly one per ping) — if its expectations are wrong on the real library the result is a safe fallback, visible in J1.
Out of scope / untested: truncated-receive error behaviour.
