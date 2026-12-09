# E1 design — adaptive prefetch skipping ("Optimal-PE")

_Offline design, 2026-12-10, **revised 2026-12-10 after the student's review (design direction approved; not approval to implement or to submit jobs).** **Not implemented.** No cluster job was run for it, no reproduction source or result was touched. Facts are tagged **[source]** (read in code), **[measured]** (our jobs), **[paper]** (HiPC 2017 text, read locally), **[to verify]** (must be checked by a probe job before E1 is trusted) and **[prediction]** (not measured)._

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
- Both counters are incremented **inside the MMU-notifier callback, which the kernel runs before it modifies or frees the page**. So, **by reading the 4.5 source**, an invalidation whose kernel operation has *completed* has already incremented the counter, and a later `read()` of the sysfs file should see it. This is a source-reading inference for OFED 4.5, **not yet established for the OFED 4.3 compute nodes**; the probe of Sec. 8 must verify it, including the ordering, before E1 is trusted.
- `num_invalidations` is incremented even when the overlapped umem leaf had no mapped page in the range; `num_invalidation_pages` only when a mapped page was dropped. **E1 therefore uses `num_invalidation_pages` by default** (tighter, higher hit rate) and offers `num_invalidations` as the conservative option.
- A concurrent invalidation that has *started but not yet reached* the counter is invisible. That is safe, because until the notifier finishes the HCA mapping still exists, and after it finishes the HCA must fault (hardware ODP guarantee, **[paper]**). The cost of that race is performance only (Sec. 3).

### 2.3 Is it "reliable and synchronous"? — honest answer
- **Reliable for "has a completed invalidation happened since time t?"** (monotonic counter, incremented before the page changes): yes by source reading, **to be verified on 4.3 by the probe**.
- **Not a push notification.** E1 must poll. A poll is a `pread()` on an open file descriptor (a syscall plus sysfs formatting); expected ≈ 1–2 µs **[prediction; must be measured]**, against 29–47 µs for the prefetch it replaces.
- **Not selective.** It cannot say *which* range was invalidated, only that something on the node was. With 16–19 ranks per node, any rank's `free`/NUMA migration flushes every rank's table. Measured rates: paper-settings Optimal Graph500 SCALE 24: ≈ 8 257 `num_invalidations` per node in a 406 s run (≈ 20 per second) and ≈ 203 000 invalidated pages per node; with `rnr1_mpl_mma`: ≈ 60 events per run (0.2 per second) **[measured, job 35303]**. So under paper settings an entry survives ≈ 50 ms on average, in which one rank sends ≈ 80 messages (653 731 messages per process over 406 s ≈ 1.6 k/s, a run average). **If a buffer is reused less often than every ≈ 80 messages, the table never hits.** This is why E1 is expected to help much more together with the mempolicy/malloc settings (`mpl`, `mma`) than on its own on Graph500 **[prediction]**; the evaluation must report both.

### 2.4 The race between reading the counter and the NIC's memory access (time of check / time of use)
A counter value is a statement about the past. The sequence is:

```
t1  E1 reads the counter and decides to skip the prefetch
t2  the receiver posts the receive WR / the sender posts the SEND WR
t3  the HCA reads or writes the buffer (sender: after the WR is picked up;
    receiver: when the peer's data arrives, which is after the CTS, the sender's
    own processing, and the wire time - unbounded if the peer is late)
```
- **An invalidation that completes in (t1, t3] is not seen by E1.** The HCA then finds no mapping and takes an ODP page fault (receiver: RNR NAKs and retries). This window is as long as the rendezvous handshake plus the transfer. For a receiver whose sender is late, it can be arbitrarily long.
- **The paper's unconditional prefetch has the same window.** It also happens at t1, and a page invalidated after it is faulted the same way. E1 adds exposure only for invalidations that completed before t1 and were not visible at t1: the notifier-versus-counter ordering of Sec. 2.2 (to be verified on 4.3) and the age limit are what close that gap.
- **An in-flight invalidation** (the kernel is inside the notifier but has not reached the counter increment) is indistinguishable from an invalidation after t1 and is covered by the same argument: until the notifier returns the old mapping still exists, afterwards the HCA must fault.
- **Memory ordering:** the counter is an `atomic_t` read by `atomic_read` inside the sysfs `show` function; `pread` is a syscall and therefore a full barrier on the reader side. No user-space memory ordering issue arises; the issue is only the time gap above.
- **Consequence:** a wrong skip is possible by design (it is not an implementation bug) and costs a fault. It can never produce wrong data, because the HCA resolves every unmapped page through its fault path (Sec. 3).

### 2.5 What E1 does **not** guarantee
- **E1 does not guarantee zero page faults, zero RNR waits or zero stalls.** Neither does the paper's prefetch. E1's property is narrower: *an entry is used only if no invalidation was visible in the counter between the prefetch that created it and the decision.*
- **E1 does not guarantee that the HCA mapping is present at t3.** It guarantees that the mapping was present at t1 and no completed invalidation was missed (subject to the 4.3 probe).
- **E1 does not attribute an invalidation to a range.** Any invalidation on the node flushes every rank's table.
- **Claims allowed in the report:** "reduced the number of prefetch calls by X %", "page faults changed from A to B", "time changed from C to D". **Not allowed:** "eliminates stalls", "guarantees mappings", "safe against all invalidations".
- The measured fault and RNR counters are therefore primary outputs of every E1 experiment, not secondary ones.

## 3. Soundness argument (correctness first)
**Claim:** E1 can change performance but cannot change the data transferred or make a transfer fail.
1. **Prefetch is advisory.** The whole address space is covered by the implicit ODP MR **[source: patch 0001; D-028]**; the HCA resolves any non-resident page through its page-fault path whether or not a prefetch happened **[paper]**. The no-prefetch variant `pf0` skips *every* prefetch and passed every data check (35262, 35324), NPB verification and Graph500 validation (35323, 35357, 18/18) **[measured]**. E1 skips a subset of what `pf0` skips.
2. **A fault is never fatal:** ZSR QPs use `rnr_retry = 7` (infinite) **[source: `ibv_priv.c:780`]**. E1 runs must not lower `MV2_DEFAULT_RNR_RETRY`; the stats line records it.
3. **E1 state is used only to decide whether to call a hint.** Posting, completions, the FIN-less protocol and the second-QP protocol never read it.
4. **Therefore a wrong skip costs time, not correctness** (and, by Sec. 2.4, wrong skips are possible and must be counted, not assumed away). A wrong skip means a page was unmapped from the HCA after the entry was inserted and the counter did not show it. The transfer then takes an HCA fault with RNR waits (up to 0.64 ms per fault at the default RNR timer, ≈ 15× the prefetch it saved) **[measured]**. This is the real risk to control: **a stale skip is expensive**, so the design reads the counter on every decision and never rate-limits it.

## 4. Mechanism
### 4.1 State (per process)
- `ctr_fd`: file descriptor of `/sys/class/infiniband_verbs/uverbs<k>/num_invalidation_pages`, opened once after the existing counter-directory discovery. If the device list is not exactly one uverbs device, or `open`/`read`/parse fails: E1 disables itself for the process (Sec. 6).
- A small direct-mapped table of `N` entries (default 256, power of two): `{ start_page, npages, write_flag, valid }`, indexed by a hash of `start_page`.
- `epoch`: counter value at which the table content is valid. Single value for the whole table.
- `trust_state` (TRUSTED / SUSPECT / DISABLED) and `last_c` (last counter value seen, to detect a decrease); `trust_state` starts as TRUSTED only after the **start-up self-test** of Sec. 6.1.

### 4.2 Decision (called from `mv2_zsr_prefetch_at()` for both receiver and sender sites)
```
prefetch_at(mr, buf, len):
    if !ext_pf_elide or trust_state != TRUSTED:   # default off, or counter not trusted (Sec. 6.1)
        return issue_prefetch(mr, buf, len)       # byte-for-byte paper behaviour
    if len < MIN_LEN or len > MAX_LEN:        # tiny or huge ranges are not tracked
        return issue_prefetch(mr, buf, len)
    c = read_counter()                        # one pread per decision, never cached
    if c == READ_FAILED or c < last_c:        # unreadable or DECREASED: cannot be trusted
        trust_anomaly(c);                     # -> SUSPECT or DISABLED (Sec. 6.1)
        return issue_prefetch(mr, buf, len)
    last_c = c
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
- Cost per message: hit = 1 `pread`; miss = 2 `pread` + the paper call. **These costs are predictions until measured (Sec. 8, item 3).**
- **Break-even:** with prefetch cost `Tp`, one counter read `Tr` and hit rate `h`, E1 costs `Tr + (1-h)(Tp + Tr)` per decision instead of `Tp`; it is profitable only if `h > 2·Tr / (Tp + Tr)`. For `Tp = 35 µs` and `Tr = 2 µs` that is `h > 11 %`; for `Tr = 10 µs` it is `h > 44 %`. If the measured `Tr` is close to `Tp`, E1 is abandoned.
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

### 6.1 When the counter cannot be trusted: a three-state rule
| State | Meaning | Behaviour |
|---|---|---|
| **TRUSTED** | start-up self-test passed, no anomaly seen | table in use as in Sec. 4.2 |
| **SUSPECT** | an anomaly that might be transient (one failed `pread` with `EINTR`/`EAGAIN`, or a value that did not change over a long interval in a run that is known to invalidate, see below) | issue every prefetch (no skipping), keep reading the counter, return to TRUSTED only after 1 000 consecutive normal reads |
| **DISABLED** | anomaly that cannot be transient: open/parse failure, value decreased, self-test failed, more than one device, two SUSPECT episodes | issue every prefetch for the rest of the process; never re-enabled; reason printed |
- **Start-up self-test (once per process, before the first message):** `mmap` a small anonymous region, touch it, prefetch it through the implicit MR, read the counter, `munmap` it, read the counter again. The counter must have **increased**. If it did not, the node's counter does not follow invalidations of this process: **DISABLED** (`self_test_failed`). The test costs ≈ tens of µs and runs once; it is part of the statistics.
- **Anomalies that move the state:** decrease or non-numeric content (DISABLED); read error other than `EINTR` (DISABLED); counter jump larger than a sanity bound within one decision (SUSPECT, one flush); no change for the whole run while the node's `num_page_faults` changed (reported, no action in production, treated as a failed trust check in the audit runs).
- **Optional fault guard** (`MV2_ODP_EXT_PF_ELIDE_GUARD=1`, off by default): every 1 024 decisions read `num_page_fault_pages`; if the fault rate per skipped message is above a bound (default 0.05 page faults per skip), suspend elision for 10 ms, doubling on repeated triggers. This limits the cost of an undetected systematic failure; it is an extra protection, not a guarantee.
- **Nothing in these states can lose data;** they only decide how often the paper's call is repeated.

## 7. Affected files (extension branch only; all code guarded by one runtime flag)
- `src/mpid/ch3/channels/mrail/src/gen2/ibv_priv.c` — the table, the counter reader, the wrapper inside/around `mv2_zsr_prefetch_at()`, the statistics line. Delivered as `mpi/patches_ext/0010-ext-e1-pf-elide.patch`, generated against the tree **after** patch 0001.
- No change to `ibv_rndv.c`, `ibv_send.c`, `ch3_*`: the two prefetch sites already go through `mv2_zsr_prefetch_at()`.
- New, never in the reproduction build: `mpi/build_mvapich2_ext.sh` (reads `mpi/patches_ext/`, installs to `mpi_work_ext/install`), `mpi/tests/ext/pf_elide_unit.c` (table logic, no MPI), `mpi/tests/ext/odp_inval_probe.c` (Sec. 8), `mpi/tests/ext/buffer_rotation_bench.c` (Sec. 9), `cluster_scripts/ext_*.pbs`, `analysis/ext_*.py`, `reports/ext/`.
- **Runtime settings (all default off / paper values):** `MV2_ODP_EXT_PF_ELIDE=0|1`, `MV2_ODP_EXT_PF_ELIDE_ENTRIES=256`, `MV2_ODP_EXT_PF_ELIDE_MAX_AGE_MS=1000`, `MV2_ODP_EXT_PF_ELIDE_COUNTER=pages|events`, `MV2_ODP_EXT_PF_ELIDE_AUDIT=0`.
- **Statistics (separate stats line, printed only when enabled, so the reproduction stats line stays byte-identical):** `prefetch_issued`, `prefetch_elided`, `table_flushes`, `inserts`, `insert_skipped_race`, `counter_reads`, `counter_read_ns` (timing mode), `disabled_reason`, `stale_skip_rate` (audit).
- Size: ≈ 250–350 lines of C for the patch, ≈ 150 for the unit test, ≈ 200 for the probe.

## 8. Tests
1. **Unit tests (login node, no HCA, no job; fake counter source and fake clock; compiled with `-Wall -Wextra`):**
   | # | Test / failure case | Expected |
   |---|---|---|
   | T1 | same range twice, counter constant | 1st miss (prefetch), 2nd hit (elided) |
   | T2 | counter changes between the two | 2nd is a miss, table flushed, `table_flushes = 1` |
   | T3 | counter changes **during** the prefetch (`c1 != c0`) | prefetch issued, **no insert**, `insert_skipped_race` counted |
   | T4 | range contained in a larger entry / larger than the entry / partially overlapping / adjacent | contained → hit; others → miss |
   | T5 | write-flag: entry from a read-only prefetch, then a write request | miss |
   | T6 | hash collision, table full, replacement policy | no false hit; oldest or colliding entry replaced |
   | T7 | age limit with a fake clock (just below / above) | hit / miss |
   | T8 | counter value **decreases** | DISABLED, every later call prefetches, reason recorded |
   | T9 | read fails (`EINTR` once; `EIO`), parse fails (empty, non-numeric, negative, overflow) | `EINTR` once → SUSPECT then recovery after 1 000 normal reads; others → DISABLED |
   | T10 | start-up self-test with a counter that does not move | DISABLED (`self_test_failed`) |
   | T11 | 32-bit wrap of the counter value (e.g. 0xFFFFFFFF → 0) | treated as a change (a decrease from the reader's view): flush and SUSPECT/DISABLED rule, never a false hit |
   | T12 | `len` below/above the tracked bounds, page-unaligned `buf`, `len = 0` | untracked sizes always prefetch; page rounding correct |
   | T13 | E1 off | zero state touched, zero extra calls, statistics line unchanged |
   | T14 | randomised stress against a reference model that never skips on any doubt | the table never skips where the model prefetches (10^7 operations, fixed seeds) |
2. **Probe program on a compute node (needs a 1-node job; separate approval; not submitted).** It must verify, on the **OFED 4.3 compute nodes**, the following, for **both** `num_invalidations` and `num_invalidation_pages`:
   - **(a) Ordering.** A thread prefetches a buffer, then calls `munmap` (and, in separate rounds, each action below); **immediately after the call returns** it reads the counter. The value must be **greater than** the one read before the call, in **every** one of ≥ 10^5 rounds (any violation = ordering not guaranteed). Repeated with other threads in the same process and other processes on the node generating invalidations concurrently.
   - **(b) Increments.** For each action — plain reuse (expect **no** change), `munmap`, `madvise(DONTNEED)`, `mremap`, `MAP_FIXED` over the range, `mprotect` write→read-only, `move_pages` / `mbind(MPOL_MF_MOVE)`, `MADV_NOHUGEPAGE` on part of a transparent huge page, `fork` + write (copy-on-write), another process freeing its own memory — record the delta of each counter. Also invalidate a range that was never prefetched (expect `num_invalidation_pages` unchanged).
   - **(c) Reset and decrease behaviour.** Create and destroy contexts, PDs, MRs and QPs, start and finish processes, and run 10^6 reads at 1 kHz for 60 s on an otherwise idle node: the counter must never decrease or reset to zero while the device stays loaded; record its value before and after process exit and after MR deregistration; record the idle drift.
   - **(d) Visibility after invalidation across processes.** Process A prefetches and `munmap`s and then signals process B through a pipe; B reads the counter after the signal: it must show A's increment (cross-process visibility after the call has returned).
   - **(e) Environment.** `ls /sys/class/infiniband_verbs/`, the kernel version, `ofed_info -s`, THP and NUMA-balancing settings of the node, so that the 4.3/3.10 assumptions of Sec. 2.2 are recorded rather than inferred.
   - **Decision rule:** if (a) or (d) fails once, or any invalidating action in (b) leaves both counters unchanged, or (c) shows a decrease, **E1 does not ship in its present form**; the report records which action was not observable.
3. **Counter-read overhead (part of the same probe job, and repeated inside the MPI build under load).** Measure, in ns, with `clock_gettime(CLOCK_MONOTONIC)` around 10^6 iterations after a warm-up, reporting mean, median, p99 and p99.9:
   - **cold path:** `open` + `read` + `close` of the sysfs file on every call;
   - **persistent descriptor:** `pread(fd, buf, n, 0)` on an open descriptor (the E1 design);
   - **persistent descriptor with `lseek` + `read`**, to confirm the difference;
   - parse cost (`strtoull`) separately;
   - **under contention:** the same measurement while 15–19 processes on the node read the counter concurrently (kernfs/sysfs locks) and while another process generates invalidations;
   - **the cost it must beat:** `ibv_exp_prefetch_mr` on an already-mapped range and on an unmapped range of 16 KB, 64 KB and 1 MB, measured in the same program.
   Success criterion: persistent-descriptor `Tr` under contention satisfies the break-even of Sec. 4.2 with a margin (`h_breakeven < 25 %`). If only the cold path is acceptable or `Tr` is of the order of `Tp`, E1 is stopped.
4. **Functional (extension build, E1 on):** the existing data checks (`mpi_rank_map`, OSU data check), NPB class A and B verification, Graph500 validation of all 64 BFS trees; `prefetch_failures = 0`; no abort.
5. **Targeted correctness stress:** a 2-rank program that sends from a buffer, then `free`s/`munmap`s/`madvise`s/`mremap`s it between rounds and verifies the received data every round, with E1 on, 10^5 rounds.
6. **Audit run:** stale-skip rate, with `rnr1` and without.

## 9. Performance metrics and expected benefit
- **Per-message:** OSU latency and bandwidth, 16 KB–4 MB, with the **buffer-rotation benchmark**: a fresh buffer every *k* iterations, *k* ∈ {1, 2, 8, 64, ∞}. *k* = 1 (always fresh) must show **no benefit and no loss beyond the lookup cost**; *k* = ∞ shows the maximum benefit.
- **Counters:** prefetch issued/elided, table flushes, node page faults and invalidations, RNR retries, `counter_read_ns`.
- **Applications:** Graph500 SCALE 22/24 at 64 ranks (and SCALE 26 at 128 ranks), NPB class B (FT frees and reallocates, so it is the adverse case), 3 repetitions, min–max shown.
- **Baselines for every table:** Pin-down; paper-settings Optimal; the best existing diagnostic variant (`optimal_pf0_rnr1_mpl_mma`, or `pf3`, whichever is better for that workload); E1 alone; E1 + `rnr1_mpl_mma`.
- **Acceptance:** correctness checks unchanged; a performance claim only if E1's min–max range lies below the baseline's; negative results reported. **Page faults, RNR retries and stale-skip rate are reported next to every timing; no result is described as "stall-free".**
- **Predictions (not measured):** OSU repeated buffers 16–64 KB: Optimal's latency penalty (2.1×/2.07×/1.74× Pin-down in job 35390) falls towards the `pf0` level (≈ 1.1–1.2× in job 35262) plus ≈ 1–2 µs per side for the lookups. Graph500 under paper settings: little change (flush interval ≈ 50 ms, Sec. 2.3); with `mpl`/`mma`/`rnr1`: close to `pf0` (≈ Pin-down level, job 35357) **but not better than `pf0`**. **E1's distinctive claim is therefore not "faster than pf0" but "pf0-like cost on reused buffers while keeping the paper's prefetch on fresh buffers"**: workloads where `pf0` loses (large messages, buffer churn) must show E1 ≥ `pf0` there. If no workload shows that, E1's value is limited to correctness-preserving robustness and the report must say so.

## 10. Complexity, dependencies, risks
- **Complexity:** medium-low; one file, one flag, no protocol change. About 1–1.5 weeks including the probe and tests, as in the roadmap.
- **Depends on:** the freeze and tag; the extension branch; `mpi_work_ext` build; the regression gate (all extensions off = A1 baseline); the probe job result for OFED 4.3.
- **Main risks:** (1) the node-wide counter flushes too often for any hit under paper settings (Sec. 2.3); (2) a counter that does not move for some action on 4.3; (3) `pread` cost larger than predicted; (4) lack of a workload where E1 beats `pf0`.
- **Not claimed:** novelty beyond "not found in the sources we could read" (see `LITERATURE_NOTES.md`).
