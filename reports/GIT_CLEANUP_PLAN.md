# Git cleanup plan: moving `pf4` and job 32 off `master` (plan only; not performed)

_Prepared 2026-12-09 (D-045). The student agreed to move this work off `master`. **Nothing here has been run yet.**_

## 1. What is on `master` and where it came from
| Commit | Date | Added or changed |
|---|---|---|
| `c1690e0` | 2026-12-08 | `mpi/patches/0002-async-prefetch-helper-placement.patch` (new) |
| `da85aae` | 2026-12-08 | patch 0002 fixed; `mpi/tests/mpi_pairs_check.c` (new) |
| `b77bf1e` | 2026-12-08 | `cluster_scripts/32_pf_microbench.pbs`, `analysis/pfbench_analyze.py`, `reports/PF_MICROBENCH_PLAN.md` (new); D-042 and status-document lines |
| `f1fd77b` | 2026-12-08 | `reports/ASYNC_PREFETCH_INVESTIGATION.md` Sec. 11; checklist line (text only) |
| `cd3b66a` | 2026-12-08 | `reports/JOB_35379_PF_MICROBENCH_STOPPED.md` (new); D-043; ASYNC Sec. 12; status-document lines |

**Files to move (code and the extension experiment's own documents):**
- `mpi/patches/0002-async-prefetch-helper-placement.patch`
- `mpi/tests/mpi_pairs_check.c`
- `cluster_scripts/32_pf_microbench.pbs`
- `analysis/pfbench_analyze.py`
- `reports/PF_MICROBENCH_PLAN.md`
- `reports/JOB_35379_PF_MICROBENCH_STOPPED.md`

**Stay on `master`:**
- **Text that is part of the reproduction record:**
  - D-039 … D-043 in `DECISIONS.md`, as history;
  - `ASYNC_PREFETCH_INVESTIGATION.md` Secs. 1–10, which explain the paper's prefetch on our driver (job 35368);
  - the job-31 diagnostic (`src/prefetch_diag.c`, `31_prefetch_async_diag.pbs`, report), which is part of the reproduction diagnosis.
- **`pf3` and the other named variants**, which are inside patch 0001 and are the reproduction's diagnostic variants. They are unchanged.

**Why the move is needed and not only tidy:** `mpi/build_mvapich2.sh` applies **every** `mpi/patches/*.patch`. A rebuild from today's `master` would therefore include patch 0002. 0002 also changes `pf3` a little (drain at finalize, completion counted under the mutex, a stats line) and adds the `MV2_ODP_BIND` line. Such a rebuild would **not** reproduce the validated library. After the move, a rebuild from the tag applies only 0001, which is exactly the validated install (see `A1_FIG11_BASELINE_PLAN.md` §1).

## 2. Removal without rewriting history
No `reset`, `rebase`, force-push or history edit. All earlier commits stay as they are on GitHub.

1. **Safety tag at the last commit that still has every file.** This makes the work reachable by name forever:
   ```
   git tag -a pf4-snapshot-2026-12-08 -m "pf4 (patch 0002) and job 32 files before moving them off master; see GIT_CLEANUP_PLAN.md" <HEAD at that time>
   git push origin pf4-snapshot-2026-12-08
   ```
2. **One normal commit on `master`** that removes the six files with `git rm`, after reviewing the staged list. The same commit updates the text that refers to them:
   - ASYNC Secs. 11–12, D-042/D-043, the checklist line and the status documents get a note: "moved to `extension/performance-improvements`; snapshot tag `pf4-snapshot-2026-12-08`".
   - Nothing about the reproduction results changes.
3. **Checks before pushing:**
   - `ls mpi/patches` shows only `0001-…`;
   - its md5 is unchanged;
   - `grep -r "0002-async\|32_pf_microbench\|pfbench_analyze\|mpi_pairs_check" -- '*.md' '*.sh' '*.pbs' '*.py'` finds only the historical notes;
   - `sh -n` passes for all remaining job scripts.
4. **Push `master` normally.**
5. **Cluster:**
   - the cluster repository is updated with `git pull` (a fast-forward);
   - the two `pf4` installs (`mpi_work_pf4/`) and the results of job 35379 are **left in place**: they are not in git, are not used by the reproduction, and keep the evidence.
   - The validated `mpi_work/install` is not touched.

**When:** before the freeze tag (Phase B). It needs a separate go-ahead from the student, who asked that it not be done yet.

## 3. Restoring `pf4` on the extension branch (Phase C)
After the tag `reproduction-baseline-v1`:
```
git switch -c extension/performance-improvements reproduction-baseline-v1
git checkout pf4-snapshot-2026-12-08 -- \
    mpi/patches/0002-async-prefetch-helper-placement.patch mpi/tests/mpi_pairs_check.c \
    cluster_scripts/32_pf_microbench.pbs analysis/pfbench_analyze.py \
    reports/PF_MICROBENCH_PLAN.md reports/JOB_35379_PF_MICROBENCH_STOPPED.md
git commit   # "Restore pf4 (extension E3) from tag pf4-snapshot-2026-12-08 (commits c1690e0, da85aae, b77bf1e, cd3b66a)"
```
- **Content:** the restored files are byte-identical to the snapshot. The original commits stay reachable through the tag and are named in the commit message.
- **Before any extension job:**
  - the job-32 defects (the check pattern, and `sibling` placement on compute01, D-043) are fixed on the branch;
  - the extension install (`mpi_work_ext`) is built from the branch;
  - patch numbering on the branch continues after 0001: 0002 = `pf4`, then E1, E2.
