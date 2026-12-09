# E1 design — adaptive prefetch skipping ("Optimal-PE")

_Offline design, 2026-12-10. **Not implemented.** No cluster job was run for it, no reproduction source or result was touched. Facts are tagged **[source]** (read in code), **[measured]** (our jobs), **[paper]** (HiPC 2017 text, read locally), **[to verify]** (must be checked by a probe job before E1 is trusted) and **[prediction]** (not measured)._

## 1. What E1 changes, and what it does not
- **Paper behaviour (unchanged when E1 is off):** Implicit-ODP-Optimal calls `ibv_exp_prefetch_mr` at two points of every zero-copy rendezvous: on the receiver before the CTS leaves (`mv2_zsr_post_recv`), and on the sender when the CTS arrives (`mv2_zsr_try_send`). Both go through `mv2_zsr_prefetch_at()` in `ibv_priv.c` **[source: patch 0001]**. The paper says the prefetch is "a best effort hint" whose pages "are not guaranteed to remain resident" **[paper, Sec. II-D]**.
- **E1:** before issuing a prefetch, ask "was this exact page range prefetched successfully a short time ago, and has nothing been unmapped from the HCA's page table since?". If yes, skip the call. If there is any doubt, issue it exactly as the paper does.
- **Why it matters:** the call costs 29–47 µs per rendezvous post, even for pages that are already mapped (1 MB: 42–58 µs) **[measured: jobs 35324, 35368]**. Graph500 SCALE 24 sends 653 731 zero-copy messages per process, i.e. 1 307 504 prefetch calls per process **[measured: job 35303 stats line]**. At 29–47 µs that is 38–61 s per process, against ≈107 s of total BFS time (64 BFS × 1.68 s). So prefetch is the dominant extra cost of paper-settings Optimal on this driver.
- **What E1 cannot do:** the first touch of a fresh buffer still needs a prefetch (or a fault). E1 only removes *redundant* calls.

## 2. Is an invalidation observable? What the driver exposes
### 2.1 The only user-space signal: device-wide counters in sysfs
- **[source, MLNX_OFED 4.5 tree on the login node, `drivers/infiniband/core/umem_odp.c` and `umem_odp_exp.c`]** `/sys/class/infiniband_verbs/uverbs0/` exposes read-only counters `num_invalidations`, `num_invalidation_pages`, `num_page_faults`, `num_page_fault_pages`, `num_prefetches_handled`, `num_prefetch_pages`, `invalidations_faults_contentions` (files confirmed present on the login node **[measured, `ls`]**; the compute nodes print the same names in our stats line, e.g. `node_num_invalidation_pages` **[measured]**).
- There is **no event, eventfd, uverbs async event or per-MR / per-process counter** for MMU invalidations in this source. The counters are `atomic_t` fields of `ib_dev->odp_statistics`, shared by **all processes on the node using that HCA**.
- **Software versions differ:** the compute nodes ran `MLNX_OFED_LINUX-4.3-1.0.1.0` **[measured, recorded in an earlier job]**; the login node has 4.5 and is the only tree with source. 4.3 source is not available. The semantics below are therefore **[source on 4.5] + [to verify on 4.3 by the probe in Sec. 8]**.

### 2.2 Where the counters change (source)
| Kernel event path | Driver callback | Counter effect |
|---|---|---|
| range invalidation (`munmap`, `madvise(DONTNEED)`, `mremap`, `mprotect`, migration of a range, THP collapse, NUMA hinting changes, …) | `ib_umem_notifier_invalidate_range_start` → per overlapping umem `ib_umem_notifier_start_account()` | `num_invalidations++` (once per overlapping umem, **before** the kernel changes the page tables) |
| single page unmapped by reclaim / swap-out / page migration (kernel 3.10.0-693 on the login node uses `invalidate_page`; compute-node kernel: [V]) | `ib_umem_notifier_invalidate_page` (added by the OFED backport patch `0025-BACKPORT-…umem_odp.c.patch`, `HAVE_INVALIDATE_PAGE`) → `start_account()` | `num_invalidations++` |
| the HCA mapping of each page that was actually mapped is dropped | `ib_umem_odp_unmap_dma_pages()` (called from the mlx5 `invalidate_range` callback) | `num_invalidation_pages++` **per page that had a mapping**, inside the notifier |
- Both counters are incremented **inside the MMU-notifier callback, which the kernel runs before it modifies or frees the page**. Therefore, for any invalidation that has *completed* (the `munmap`/migration/reclaim step has finished), the counter increment is already visible to a later `read()` of the sysfs file (a syscall is a full barrier).
- `num_invalidations` is incremented even when the overlapped umem leaf had no mapped page in the range; `num_invalidation_pages` only when a mapped page was dropped. **E1 therefore uses `num_invalidation_pages` by default** (tighter, higher hit rate) and offers `num_invalidations` as the conservative option.
- A concurrent invalidation that has *started but not yet reached* the counter is invisible. That is safe, because until the notifier finishes the HCA mapping still exists, and after it finishes the HCA must fault (hardware ODP guarantee, **[paper]**). The cost of that race is performance only (Sec. 3).

### 2.3 Is it "reliable and synchronous"? — honest answer
- **Reliable for "has a completed invalidation happened since time t?"** (monotonic counter, incremented before the page changes): yes by source reading, **to be verified on 4.3 by the probe**.
- **Not a push notification.** E1 must poll. A poll is a `pread()` on an open file descriptor (a syscall plus sysfs formatting); expected ≈ 1–2 µs **[prediction; must be measured]**, against 29–47 µs for the prefetch it replaces.
- **Not selective.** It cannot say *which* range was invalidated, only that something on the node was. With 16–19 ranks per node, any rank's `free`/NUMA migration flushes every rank's table. Measured rates: paper-settings Optimal Graph500 SCALE 24: ≈ 8 257 `num_invalidations` per node in a 406 s run (≈ 20 per second) and ≈ 203 000 invalidated pages per node; with `rnr1_mpl_mma`: ≈ 60 events per run (0.2 per second) **[measured, job 35303]**. So under paper settings an entry survives ≈ 50 ms on average, in which one rank sends ≈ 80 messages (653 731 messages per process over 406 s ≈ 1.6 k/s, a run average). **If a buffer is reused less often than every ≈ 80 messages, the table never hits.** This is why E1 is expected to help much more together with the mempolicy/malloc settings (`mpl`, `mma`) than on its own on Graph500 **[prediction]**; the evaluation must report both.

## 3. Soundness argument (correctness first)
**Claim:** E1 can change performance but cannot change the data transferred or make a transfer fail.
1. **Prefetch is advisory.** The whole address space is covered by the implicit ODP MR **[source: patch 0001; D-028]**; the HCA resolves any non-resident page through its page-fault path whether or not a prefetch happened **[paper]**. The no-prefetch variant `pf0` skips *every* prefetch and passed every data check (35262, 35324), NPB verification and Graph500 validation (35323, 35357, 18/18) **[measured]**. E1 skips a subset of what `pf0` skips.
2. **A fault is never fatal:** ZSR QPs use `rnr_retry = 7` (infinite) **[source: `ibv_priv.c:780`]**. E1 runs must not lower `MV2_DEFAULT_RNR_RETRY`; the stats line records it.
3. **E1 state is used only to decide whether to call a hint.** Posting, completions, the FIN-less protocol and the second-QP protocol never read it.
4. **Therefore a wrong skip costs time, not correctness.** A wrong skip means a page was unmapped from the HCA after the entry was inserted and the counter did not show it. The transfer then takes an HCA fault with RNR waits (up to 0.64 ms per fault at the default RNR timer, ≈ 15× the prefetch it saved) **[measured]**. This is the real risk to control: **a stale skip is expensive**, so the design reads the counter on every decision and never rate-limits it.

## 4. Mechanism
### 4.1 State (per process)
- `ctr_fd`: file descriptor of `/sys/class/infiniband_verbs/uverbs<k>/num_invalidation_pages`, opened once after the existing counter-directory discovery. If the device list is not exactly one uverbs device, or `open`/`read`/parse fails: E1 disables itself for the process (Sec. 6).
- A small direct-mapped table of `N` entries (default 256, power of two): `{ start_page, npages, write_flag, valid }`, indexed by a hash of `start_page`.
- `epoch`: counter value at which the table content is valid. Single value for the whole table.

### 4.2 Decision (called from `mv2_zsr_prefetch_at()` for both receiver and sender sites)
```
prefetch_at(mr, buf, len):
    if !ext_pf_elide:                         # default: byte-for-byte paper behaviour
        return issue_prefetch(mr, buf, len)
    if len < MIN_LEN or len > MAX_LEN:        # tiny or huge ranges are not tracked
        return issue_prefetch(mr, buf, len)
    c = read_counter()                        # one pread per decision, never cached
    if c == READ_FAILED:                      # uncertain -> paper behaviour, and stop using E1
        ext_disable("counter unreadable"); return issue_prefetch(mr, buf, len)
    if c != epoch:                            # something was unmapped on this node
        table_flush(); epoch = c; ++n_flush
    (s, e) = page_range(buf, len)             # 4 KB page aligned, e exclusive
    if exists entry E with E.start <= s and e <= E.end and (E.write or !need_write):
        if age_ok(E):  ++n_elided; return 0   # skip
    c0 = c                                    # counter value BEFORE the prefetch
    rc = issue_prefetch(mr, buf, len)         # paper call; counts failures as today
    if rc != 0: return rc                     # failed prefetch: never insert
    c1 = read_counter()
    if c1 == c0 and c1 == epoch:              # nothing was unmapped while we prefetched
        table_insert(s, e, write=1, now)
    return 0
```
- **Why `c0` is read before the prefetch:** an invalidation that happens between the snapshot and the end of the prefetch is detected by `c1 != c0`, and the entry is not inserted. Reading the counter only after the prefetch would miss it.
- Cost per message: hit = 1 `pread`; miss = 2 `pread` + the paper call.
- Entries need not be merged; a message hits only if one entry contains its whole page range (partial overlap = miss, the whole range is prefetched as in the paper).
- **Age limit** `MV2_ODP_EXT_PF_ELIDE_MAX_AGE_MS` (default 1000, 0 = off): safety net against unknown paths; checked with a coarse clock read amortised per 64 lookups.

### 4.3 Audit mode (development and Phase E only, off by default)
`MV2_ODP_EXT_PF_ELIDE_AUDIT=N`: every N-th would-be skip issues the prefetch anyway and compares `num_prefetch_pages` before and after. A positive delta means the skip was **stale** (pages had to be mapped). Reported as `stale_skip_rate`. Node-wide counters are only attributable when the audited rank is the only active one on the node, so the audit is run in 2-rank micro-benchmarks (one rank per node) and not in 128-rank runs.

## 5. Correctness risks, one by one
Evidence level: **[S]** = in the 4.5 notifier source; **[M]** = measured by us; **[V]** = to verify by the probe (Sec. 8). In every row, the consequence of a missed invalidation is *a stale skip → HCA fault → RNR wait → performance loss, not a wrong result* (Sec. 3).

| Event | Reaches the driver? | What E1 does | Residual risk |
|---|---|---|---|
| **Kernel page reclaim / swap-out** (`kswapd`, direct reclaim, cgroup limit) | `try_to_unmap` → `mmu_notifier_invalidate_page` → `ib_umem_notifier_invalidate_page` → `start_account` [S, 3.10 backport] | counter changes → table flushed | Notifier runs before the PTE is cleared; in-flight reclaim not yet visible → one stale skip possible (performance only). Reclaim cannot be provoked safely on shared nodes: **verified by reading, not by a test**. |
| **NUMA balancing** (hinting faults, `change_prot_numa`, then migration) | range-start notifier on the protection change [S]; measured ≈ 1 invalidation/s per node [M, job 34029] | counter changes → flush | Frequent flushes lower the hit rate; `MV2_ODP_MEMPOLICY=local` (`mpl`) removes most of them [M]. Not a correctness issue. |
| **Compaction / page migration** (`migrate_pages`, `move_pages`, `mbind`) | `try_to_unmap(TTU_MIGRATION)` → invalidate_page / range [S] | counter changes | probe: `move_pages` on prefetched pages must change the counter [V] |
| **Transparent huge pages**: split | A split keeps the same physical pages; DMA mappings stay correct, so no staleness; the notifier may or may not fire | at worst an extra flush | probe: `MADV_NOHUGEPAGE` on part of a THP [V] |
| **THP collapse** (`khugepaged` copies 512 pages into a new huge page and frees the old ones) | must call `pmdp_clear_flush_notify` / range notifier [S, kernel behaviour, **not read in the kernel source here**] | counter changes | If a kernel path did not notify, ODP itself would be unsafe (the HCA would DMA into freed pages); that is a kernel/driver bug class outside E1. Fallback: age limit. THP is "always" on compute00 [M] |
| **`munmap`** (and `free` of an mmapped chunk) | range-start notifier [S]; MVAPICH2 additionally hooks `munmap` for its registration cache [S] | counter changes | none beyond the generic ones |
| **`madvise(MADV_DONTNEED)`** and `MADV_REMOVE` | zap range → range-start notifier [S] | counter changes | probe [V]. `MADV_FREE` does not exist in kernel 3.10 |
| **`mremap`** | `move_page_tables` → range notifier on the old range [S] | counter changes; the new address has no entry | MVAPICH2's ptmalloc has `HAVE_MREMAP 0`, so only an application's own `mremap` matters. probe [V] |
| **`mprotect`** (write → read-only) | `change_protection` → range notifier [S, 3.10 backport] | counter changes | If the notifier did not fire, the HCA's write mapping would survive: a driver/kernel concern, not E1's. probe [V] |
| **`fork` / copy-on-write** | COW break clears the old PTE with a notifier [S] | counter changes | MVAPICH2 is not run with `fork`; documented out of scope |
| **KSM** (page merging) | write-protect uses a notifier [S] | counter changes | KSM is not enabled by default; not tested |
| **`MAP_FIXED` mmap over a live range**, direct `syscall(SYS_munmap)` | range notifier in the kernel [S]; **not** seen by MVAPICH2's user-space hooks | counter changes | This is why E1 relies on the **kernel counter** and not on MVAPICH2's allocator hooks |
| **Memory reused at the same address after `free`/`malloc` of a small chunk** | no invalidation (pages stay mapped) | entry stays valid: the favourable case | The new owner's data is irrelevant: E1 tracks mappings, not contents |
| **Counter wrap** | 32-bit `atomic_t` | compared for equality only | An alias needs exactly 2^32 events between two reads: impossible |
| **Several HCAs / rails** | counters are per `ib_dev` | E1 requires exactly one uverbs device, else disabled | Our counter reader already stops at the first `uverbs*`; the login node has one (`uverbs0`) [M]; compute nodes: [V] by the probe (`ls`) |

## 6. Fallback: uncertainty always means "prefetch as the paper does"
| Situation | Behaviour |
|---|---|
| E1 off (default), or any of the fallbacks below | identical code path and statistics as the reproduction |
| counter file missing, `open`/`pread` error, parse error, or the value **decreases** | issue the prefetch; disable E1 for the rest of the process; print `ext_pf_elide_disabled=<reason>` |
| counter changed since `epoch` | flush the whole table, then proceed (miss) |
| range not fully inside one entry (partial overlap) | miss, prefetch the whole message range |
| range outside `[MIN_LEN, MAX_LEN]` (defaults 4 KB, 64 MB), table full or hash collision | miss |
| entry older than the age limit | miss |
| prefetch call returned an error | no insert, error counted as today |
| more than one uverbs device, or a different HCA type | E1 disabled at start-up |
| threading level above `MPI_THREAD_FUNNELED` | table accesses under the existing ZSR progress lock; if the lock is not held at the call site, E1 disabled |

## 7. Affected files (extension branch only; all code guarded by one runtime flag)
- `src/mpid/ch3/channels/mrail/src/gen2/ibv_priv.c` — the table, the counter reader, the wrapper inside/around `mv2_zsr_prefetch_at()`, the statistics line. Delivered as `mpi/patches_ext/0010-ext-e1-pf-elide.patch`, generated against the tree **after** patch 0001.
- No change to `ibv_rndv.c`, `ibv_send.c`, `ch3_*`: the two prefetch sites already go through `mv2_zsr_prefetch_at()`.
- New, never in the reproduction build: `mpi/build_mvapich2_ext.sh` (reads `mpi/patches_ext/`, installs to `mpi_work_ext/install`), `mpi/tests/ext/pf_elide_unit.c` (table logic, no MPI), `mpi/tests/ext/odp_inval_probe.c` (Sec. 8), `mpi/tests/ext/buffer_rotation_bench.c` (Sec. 9), `cluster_scripts/ext_*.pbs`, `analysis/ext_*.py`, `reports/ext/`.
- **Runtime settings (all default off / paper values):** `MV2_ODP_EXT_PF_ELIDE=0|1`, `MV2_ODP_EXT_PF_ELIDE_ENTRIES=256`, `MV2_ODP_EXT_PF_ELIDE_MAX_AGE_MS=1000`, `MV2_ODP_EXT_PF_ELIDE_COUNTER=pages|events`, `MV2_ODP_EXT_PF_ELIDE_AUDIT=0`.
- **Statistics (separate stats line, printed only when enabled, so the reproduction stats line stays byte-identical):** `prefetch_issued`, `prefetch_elided`, `table_flushes`, `inserts`, `insert_skipped_race`, `counter_reads`, `counter_read_ns` (timing mode), `disabled_reason`, `stale_skip_rate` (audit).
- Size: ≈ 250–350 lines of C for the patch, ≈ 150 for the unit test, ≈ 200 for the probe.

## 8. Tests
1. **Unit test (login node, no HCA, no job):** the table with a fake counter: hit/miss, flush on counter change, partial overlap, collision, age expiry, insert refused on a race (`c1 != c0`), disable on a decreasing counter. Compiled with `-Wall -Wextra`.
2. **Probe program on a compute node (needs a 1-node job; separate approval):** one process, implicit-ODP MR, `ibv_exp_prefetch_mr` on a buffer, then each of: plain reuse (expect **no** counter change); `munmap`; `madvise(DONTNEED)`; `mremap`; `MAP_FIXED` over the range; `mprotect`; `move_pages` / `mbind(MPOL_MF_MOVE)`; `MADV_NOHUGEPAGE` split on a THP; another process on the node freeing memory (node-wide effect). Expect `num_invalidation_pages` to increase for each invalidating action and stay equal for reuse. Also measures the counter-read cost (`pread` ns, 1 M reads). Result: confirms or refutes Sec. 2.2 on **4.3**. If any invalidating action does not change the counter, E1 must not ship as is (the age limit becomes the only guard, or the action is documented as unsupported).
3. **Functional (extension build, E1 on):** the existing data checks (`mpi_rank_map`, OSU data check), NPB class A and B verification, Graph500 validation of all 64 BFS trees; `prefetch_failures = 0`; no abort.
4. **Targeted correctness stress:** a 2-rank program that sends from a buffer, then `free`s/`munmap`s/`madvise`s/`mremap`s it between rounds and verifies the received data every round, with E1 on, 10^5 rounds.
5. **Audit run:** stale-skip rate, with `rnr1` and without.

## 9. Performance metrics and expected benefit
- **Per-message:** OSU latency and bandwidth, 16 KB–4 MB, with the **buffer-rotation benchmark**: a fresh buffer every *k* iterations, *k* ∈ {1, 2, 8, 64, ∞}. *k* = 1 (always fresh) must show **no benefit and no loss beyond the lookup cost**; *k* = ∞ shows the maximum benefit.
- **Counters:** prefetch issued/elided, table flushes, node page faults and invalidations, RNR retries, `counter_read_ns`.
- **Applications:** Graph500 SCALE 22/24 at 64 ranks (and SCALE 26 at 128 ranks), NPB class B (FT frees and reallocates, so it is the adverse case), 3 repetitions, min–max shown.
- **Baselines for every table:** Pin-down; paper-settings Optimal; the best existing diagnostic variant (`optimal_pf0_rnr1_mpl_mma`, or `pf3`, whichever is better for that workload); E1 alone; E1 + `rnr1_mpl_mma`.
- **Acceptance:** correctness checks unchanged; a performance claim only if E1's min–max range lies below the baseline's; negative results reported.
- **Predictions (not measured):** OSU repeated buffers 16–64 KB: Optimal's latency penalty (2.1×/2.07×/1.74× Pin-down in job 35390) falls towards the `pf0` level (≈ 1.1–1.2× in job 35262) plus ≈ 1–2 µs per side for the lookups. Graph500 under paper settings: little change (flush interval ≈ 50 ms, Sec. 2.3); with `mpl`/`mma`/`rnr1`: close to `pf0` (≈ Pin-down level, job 35357) **but not better than `pf0`**. **E1's distinctive claim is therefore not "faster than pf0" but "pf0-like cost on reused buffers while keeping the paper's prefetch on fresh buffers"**: workloads where `pf0` loses (large messages, buffer churn) must show E1 ≥ `pf0` there. If no workload shows that, E1's value is limited to correctness-preserving robustness and the report must say so.

## 10. Complexity, dependencies, risks
- **Complexity:** medium-low; one file, one flag, no protocol change. About 1–1.5 weeks including the probe and tests, as in the roadmap.
- **Depends on:** the freeze and tag; the extension branch; `mpi_work_ext` build; the regression gate (all extensions off = A1 baseline); the probe job result for OFED 4.3.
- **Main risks:** (1) the node-wide counter flushes too often for any hit under paper settings (Sec. 2.3); (2) a counter that does not move for some action on 4.3; (3) `pread` cost larger than predicted; (4) lack of a workload where E1 beats `pf0`.
- **Not claimed:** novelty beyond "not found in the sources we could read" (see `LITERATURE_NOTES.md`).
