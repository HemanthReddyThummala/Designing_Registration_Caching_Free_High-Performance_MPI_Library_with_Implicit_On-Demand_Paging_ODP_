# E1 (residency-aware prefetch elision): correctness requirements

_Design investigation only (2026-12-09, D-045). **Not implemented.**_

**Sources read:**
- our patch 0001;
- MVAPICH2 2.3.7 source in our own build tree (`mpi_work/src/mvapich2-2.3.7-1`, read-only):
  - `common/src/memory/mem_hooks.c`, `ptmalloc2/mvapich_malloc.c`;
  - `gen2/ibv_param.c`, `rdma_iba_priv.c`;
- our earlier measurements.

Facts are marked **[source]** or **[measured]**. Statements still to be checked are marked **[to verify]**.

## 1. What E1 would do
- **Unchanged:** at the paper's two prefetch points (receiver after the RTS, sender before the IB SEND), Optimal keeps calling `ibv_exp_prefetch_mr`.
- **New:** a small per-process table of page-aligned ranges that were prefetched successfully. When a message's whole range is in the table, and nothing has been invalidated since, the call is **skipped**.

## 2. Two separate questions
**A. Can skipping a prefetch ever give wrong data or a failed transfer? (functional correctness)**

The answer is no, provided all of the following hold:

1. **Every user buffer is covered by the implicit ODP registration** (the whole address space) **[source: patch 0001; D-028]**. The HCA resolves any non-present page through its page-fault path. Prefetch is advisory in ODP and is never required for correctness.
2. **A receiver-side fault never becomes a fatal error.**
   - It produces RNR NAKs, and the sender retries.
   - MVAPICH2's QPs use `rnr_retry = 7` (`RDMA_DEFAULT_RNR_RETRY`, `ib_param.h:147`; set in `rdma_iba_priv.c`), and our ZSR QPs set `rnr_retry = 7` (`ibv_priv.c:780`) **[source]**.
   - In InfiniBand, 7 means retry without limit. So the cost is time, never an error. `MV2_DEFAULT_RNR_RETRY` must **not** be lowered in E1 runs, and the stats line will record it.
3. **Sender-side faults are resolved by the HCA before it reads the data** (requester ODP fault).
   - **[measured]** The no-prefetch variant `pf0`, which skips *every* prefetch, passed every data check (jobs 35262, 35324), all NPB verifications, and Graph500 validation (jobs 35323, 35357, 18/18).
   - E1 skips only a subset of what `pf0` skips, so its functional risk is bounded by evidence we already have.
4. **The table is used for nothing else.**
   - Posting, completion and the second-QP protocol do not depend on it.
   - A wrong table entry can only change *whether a hint is issued*.
   - The prefetch return code is still checked when the call is made, and `prefetch_failures` is still counted.
5. **Multithreading:** the table is accessed only under the existing ZSR progress lock. Our runs use `MPI_THREAD_SINGLE` / `FUNNELED`; for `THREAD_MULTIPLE` this lock is required.

**B. When does skipping lose the paper's benefit? (performance correctness)**

A skip is "right" only if the pages are still mapped in the HCA's ODP page table. If they are not, the transfer takes a fault, plus RNR waits at the receiver, as in `pf0`. **[measured]** For example, 1 MB receiver faults cost up to 0.64 ms each with the default RNR timer.

So the table must be **conservative**: when in doubt, prefetch. Then the worst case is the paper behaviour plus the lookup cost.

## 3. Lifecycle events that make a table entry stale
| Event | Seen by MVAPICH2's user-space hooks? | Notes |
|---|---|---|
| `free()` of a small chunk (reused by a later `malloc` at the same address) | not needed | Pages stay mapped. Reuse at the same address is the **favourable** case: the entry stays valid |
| `free()` of a large (`mmap`ed) chunk → `munmap` | **yes**: MVAPICH2 overrides `munmap` (`mvapich2_munmap` → `mvapich2_mem_unhook(buf, len)`) **[source]** | The same hook the registration cache uses (`find_and_free_dregs_inside`). E1 would add a range-removal call there |
| Heap trim (`sbrk` with a negative delta) | **yes**: `MORECORE` = `mvapich2_sbrk`, which calls the unhook before shrinking **[source]** | Only when `DISABLE_TRAP_SBRK` is not defined. Otherwise `free` calls the unhook directly (`mvapich_malloc.c:3485`) |
| `mremap` / `realloc` of an mmapped chunk | not needed in the allocator: MVAPICH2's ptmalloc has `HAVE_MREMAP 0` **[source]** | An application's own `mremap` is **not** hooked |
| `madvise(MADV_DONTNEED/FREE)` | allocator: no use found (`grep`) **[source]** | An application or another library may call it: **not** hooked |
| `munmap` through a direct `syscall()`, `MAP_FIXED` `mmap` over a live range, `shmdt` | **no** | Rare in MPI codes, but possible |
| Kernel: NUMA-balancing migration, compaction, THP split/collapse (khugepaged), swap/reclaim, KSM | **no** (invisible to user space) | **[measured]** NUMA balancing caused ≈ 1 invalidation/s and refaults (job 34029). The `mpl` variant removes that cause |
| `fork()` (copy-on-write) | no | MVAPICH2 is not run with fork; out of scope, documented |
| Process exit / `MPI_Finalize` | n/a | The table is discarded |

**Conclusion:** user-space hooks alone are **not sufficient**. Kernel-side invalidations and un-hooked application calls would leave stale entries. Under requirement A these cost only performance, not correctness, but they would make E1 skip exactly when the paper's prefetch is needed.

## 4. A stronger signal: the ODP invalidation counter
- **[source]** Patch 0001 already reads the device's ODP statistics from `/sys/class/infiniband_verbs/<dev>/` (`num_invalidations`, `num_page_faults`, …), read-only.
- **The idea:** every change to our address space that unmaps or moves a page covered by the implicit MR goes through the kernel's MMU-notifier invalidation of that MR. In principle that covers all rows of the table above, including kernel-side events and un-hooked calls. If the counter has changed since an entry was added, E1 treats the entry as stale.

**[to verify] before implementing E1, by reading source and with a small test job (needs approval):**
1. In MLNX_OFED 4.3's `mlx5_ib` / `ib_core` source, the counter is incremented in the invalidation callback for **every** invalidated range of an implicit MR, synchronously before `munmap` / migration completes. That is, there is no window where the HCA mapping is gone but the counter is unchanged.
2. A test on one node:
   - `free` / `munmap` / `madvise(DONTNEED)` / direct-syscall `munmap` / `MAP_FIXED` on prefetched buffers each change the counter;
   - plain reuse does not.
3. The counter is **node-wide**, so other processes' invalidations also count. This only makes E1 more conservative: more prefetches, never fewer.
4. The cost of a read: keep the file descriptor open and use `pread`, rate-limited, for example once per progress-engine pass, not per message. The target is < 0.5 µs amortised per message, measured with the existing `MV2_ODP_ZSR_TIMING` method (as for `zl`, D-037).

**Design rule derived from this:** an entry is valid only if **all** of these hold:
- it was inserted after a **successful** prefetch whose call has returned. On this driver the call returns after the mapping is done (job 35368); for helper modes, only after completion;
- the unhook path has not removed it;
- the node invalidation counter has not changed since insertion;
- it is younger than an age limit, a safety net against unknown cases.

Any partial overlap with an unknown range means prefetch the whole message, as the paper does.

## 5. Statistics E1 must print (so it can be validated)
- prefetches issued, prefetches elided, entries removed by unhook, flushes caused by the counter;
- faults and invalidations (the existing node-counter deltas);
- the lookup time per message (`MV2_ODP_ZSR_TIMING` method);
- the RNR retry setting.

**Acceptance in Phase E:**
- data checks, NPB verification and Graph500 validation, unchanged;
- a buffer-rotation micro-benchmark (fresh buffers every *k* iterations) showing that elision switches off when it should;
- a test that frees and reallocates on purpose, showing the hook and counter paths work.
