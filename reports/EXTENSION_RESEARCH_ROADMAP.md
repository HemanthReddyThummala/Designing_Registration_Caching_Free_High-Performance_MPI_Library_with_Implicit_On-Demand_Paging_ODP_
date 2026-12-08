# Extensions beyond the paper: literature review, ranking and roadmap (2026-12-09)

_Prepared at the student's request (Parts 2–5, D-044). **Research and planning only.** No extension code was written, no job was submitted, and the validated reproduction (`mpi_work/install`, patch 0001) is unchanged. The extension branch is **not** created yet (Sec. 5)._

**Two rules used throughout:**
- **Published results** are the paper's own claims, quoted from its abstract or text as found. **Our predictions** are marked "prediction" and have not been measured.
- Every extension is compared with **(a)** paper-settings Implicit-ODP-Optimal (the reproduction scheme) **and (b)** the best existing diagnostic variant (e.g. `optimal_pf0_rnr1_mpl_mma`), so no gain is claimed that our earlier variants already gave.

## 1. What our measurements say the bottlenecks are (facts from our jobs)
| # | Bottleneck | Evidence |
|---|---|---|
| F1 | **Per-message prefetch cost.** `ibv_exp_prefetch_mr` takes 29–47 µs per rendezvous post, > 99 % of the post cost. Already-mapped 1 MB buffers still cost 42–58 µs | jobs 35324, 35368 |
| F2 | **Where the prefetch work runs.** The 4.3 driver queues it (`schedule_work`), but it runs on the **caller's** CPU and pre-empts it (one involuntary switch per call) | job 35368 (H2) |
| F3 | **Graph500 pays F1 per message.** About 666 k zero-copy 32 KB messages per process; paper-settings Optimal 1.40–1.51× Pin-down; without prefetch at Pin-down level (3 reps) | jobs 35303, 35357 |
| F4 | **Copy beats zero-copy at mid sizes on this platform** (16 KB eager split, 2 reps, ratio to Pin-down; values re-read from `results/mpivar_35259`). Latency: Basic 1.13–1.21× from 16 KB to 128 KB. Bandwidth: Basic 0.93–0.98× from 16 KB to 64 KB, falling to 0.85× at 128 KB. Optimal is 1.53–2.24× latency and 0.33–0.48× bandwidth in the paper settings, and 1.14–1.35× latency and 0.60–0.90× bandwidth for the best variant. From 256 KB, Optimal wins (best variant latency 1.07×, bandwidth 0.95×; Basic bandwidth 0.49× untuned, 0.84× tuned) | job 35259 |
| F5 | **OS invalidations** (NUMA balancing, `free`/`munmap`) cause refaults and 0.64 ms RNR waits. Per-process settings `mpl`, `mma` and `rnr1` remove most of them | jobs 34029, 35253, 35262, 35302 |
| F6 | **Spare cores are scarce.** compute01 has no SMT (20 logical CPUs); PBS reports 40 CPUs only on compute00/05/07. At 16–19 ranks per node there are at most 1–4 free cores | jobs 35379, D-034, D-041 |

## 2. Literature review

Every source below was found and checked on 2026-12-09 through its publisher page, the authors' page or DBLP. Unless the full text was read, "Published claim" repeats the abstract.

### 2.1 Background the extensions build on (cited, not extensions)
- **M. Li, K. Hamidouche, X. Lu, H. Subramoni, J. Zhang, D. K. Panda**, "Designing MPI Library with On-Demand Paging (ODP) of InfiniBand: Challenges and Benefits", **SC16**, pp. 433–443. [SC16 page](https://sc16.supercomputing.org/presentation/index-id=pap697&sess=sess157.html), [DBLP](https://dblp.org/rec/conf/sc/LiHLSZP16.html).
  - The Explicit-ODP baseline of our paper.
  - Published claim: pin-down buffer size reduced 11× without performance loss.
- **I. Lesokhin et al.**, "Page Fault Support for Network Controllers", **ASPLOS 2017**, DOI 10.1145/3037697.3037710. [PDF (course mirror)](https://courses.physics.illinois.edu/ece598ms/fa2019/papers/paper254.pdf).
  - The NIC page-fault (ODP) mechanism itself, by Technion, Mellanox and VMware authors.
- **H. Tezuka, F. O'Carroll, A. Hori, Y. Ishikawa**, "Pin-down cache: a virtual memory management technique for zero-copy communication", **IPPS 1998**, pp. 308–314. [record](https://www.sciweavers.org/node/169257).
  - The registration cache that our paper removes.
- **F. Mietke, R. Rex, R. Baumgartl, T. Mehlan, T. Hoefler, W. Rehm**, "Analysis of the Memory Registration Process in the Mellanox InfiniBand Software Stack", **Euro-Par 2006**, LNCS 4128, pp. 124–133. [Springer](https://www.springerprofessional.de/en/analysis-of-the-memory-registration-process-in-the-mellanox-infi/1233986).
  - Includes first results with huge pages to shorten registration.

### 2.2 Direction 1: NUMA-aware allocation and prefetch scheduling
**(a) S. Moreaud, B. Goglin**, "Impact of NUMA effects on high-speed networking with multi-opteron machines", **PDCS 2007** (HAL inria-00175747). [PDF](https://core.ac.uk/download/50358905.pdf)
- **Technique, problem and published claim:** measurement study. NUMA placement has a strong, asymmetric effect on high-bandwidth communication and little effect on latency.

**(b) F. Broquedis, J. Clet-Ortega, S. Moreaud, N. Furmento, B. Goglin, G. Mercier, S. Thibault, R. Namyst**, "hwloc: a Generic Framework for Managing Hardware Affinities in HPC Applications", **PDP 2010**, pp. 180–186, DOI 10.1109/PDP.2010.67. [PDF](https://www.open-mpi.org/papers/pdp-2010/hwloc-pdp-2010.pdf)
- **Technique:** portable topology discovery, so that processes, threads and memory can be placed near each other.

**(c) M. Dashti, A. Fedorova, J. Funston, F. Gaud, R. Lachaize, B. Lepers, V. Quéma, M. Roth**, "Traffic management: a holistic approach to memory placement on NUMA systems", **ASPLOS 2013**, pp. 381–394, DOI 10.1145/2451116.2451157. [PDF](https://people.ece.ubc.ca/~sasha/papers/asplos284-dashti.pdf)
- **Technique:** Carrefour places memory to avoid congesting memory controllers and interconnect links. Balance matters more than locality.

**How it would apply to us:**
- Place ranks, prefetch helpers and eager buffers on the HCA's socket.
- Replace the coarse `mpl` (local mempolicy) variant with an HCA-socket-aware policy.

**Assessment:**
- **Feasibility:** feasible. Placement uses `sched_setaffinity` / `set_mempolicy` inside our processes, with no system change. The HCA's socket can be read from sysfs (`/sys/class/infiniband/mlx5_0/device/numa_node`, read-only).
- **Expected benefit (prediction):** small. We have 2 sockets and one HCA. The big NUMA effect we measured, NUMA-balancing invalidations (F5), is already removed by `mpl`.
- **Difficulty:** low–medium.
- **Verdict:** weak as a stand-alone extension; useful inside E2.

### 2.3 Direction 2: Asynchronous prefetch and helper-thread scheduling
**(a) T. Hoefler, A. Lumsdaine**, "Message progression in parallel computing – to thread or not to thread?", **IEEE Cluster 2008**, pp. 213–222, DOI 10.1109/CLUSTR.2008.4663774. [BibTeX](https://www.unixer.de/publications/?bibtex=75)
- **Published claim:** a progress thread helps when a spare core is free. On a shared core, OS effects limit it, and real-time priority helps only a little.
- **Relevance:** this exactly matches our F2/F6 situation.

**(b) M. Si, A. J. Peña, J. Hammond, P. Balaji, M. Takagi, Y. Ishikawa**, "Casper: An Asynchronous Progress Model for MPI RMA on Many-Core Architectures", **IPDPS 2015**. [PDF](https://minsii.github.io/assets/pdf/ipdps2015-casper.pdf)
- **Technique:** a few dedicated "ghost" processes on reserved cores make asynchronous progress for the others.

**(c) K. Vaidyanathan, D. Kalamkar, K. Pamnany, J. Hammond, P. Balaji, D. Das, J. Park, B. Joó**, "Improving Concurrency and Asynchrony in Multithreaded MPI Applications using Software Offloading", **SC15**, DOI 10.1145/2807591.2807602. [PDF](https://pavanbalaji.github.io/pubs/2015/sc/sc15.async_mpi.pdf)
- **Technique:** offload communication to a dedicated thread.
- **Published claim:** up to 2× for QCD, 1-D FFT and CNN applications.

**How it would apply to us:** our `pf4` (patch 0002, already written) is the one-helper-per-rank form. Casper suggests a **shared** helper per socket or node serving all ranks. That fits our scarce spare cores (F6) much better.

**Assessment:**
- **Feasibility:** feasible. A node-shared helper needs a shared-memory queue between processes, plus a way to prefetch on behalf of another process. That is not possible with the verbs API: each process's MR is its own. **So a shared helper is not feasible.** Only per-rank helpers are possible.
- **Expected benefit (prediction):** it removes F1's CPU cost from the MPI thread, **only where a spare or sibling core exists**. With 16–19 ranks per node and no SMT on most nodes, the application-level benefit is limited.
- **Difficulty:** done (pf4). Measuring it needs job 32 to be repaired (D-043).
- **Verdict:** medium value; not the main extension.

### 2.4 Direction 3: Adaptive or predictive prefetching
**(a) H. Al Maruf, M. Chowdhury**, "Effectively Prefetching Remote Memory with Leap", **USENIX ATC 2020** (Best Paper). [USENIX](https://www.usenix.org/conference/atc20/presentation/al-maruf)
- **Technique:** an online majority-vote (Boyer–Moore) detector of each process's access trend. Prefetch only along the detected trend, with an adaptive window.
- **Published claim:** median and tail remote-page latency improved by up to 104× and 22×, and application performance by 1.75–3.36×, over Linux read-ahead and others.

**(b) C. Wang, Y. Qiao, H. Ma, S. Liu, Y. Zhang, W. Chen, R. Netravali, M. Kim, G. H. Xu**, "Canvas: Isolated and Adaptive Swapping for Multi-Applications on Remote Memory", **NSDI 2023**, pp. 161–179. [USENIX](https://www.usenix.org/conference/nsdi23/presentation/wang-chenxi)
- **Technique:** adaptive two-tier prefetching and scheduling that keeps prefetch requests from delaying demand requests on shared RDMA queues.

**(c) A. Psistakis, N. Chrysos, F. Chaix, M. Asiminakis, M. Gianioudis, P. Xirouchakis, V. Papaefstathiou, M. Katevenis**, "Optimized Page Fault Handling During RDMA", **IEEE TPDS 33 (2022)**, pp. 3990–4005, DOI 10.1109/TPDS.2022.3175666. [abstract](https://lammps.org/abstracts/abstract.28768.html)
- **Technique:** page-ahead after a network page fault, on a custom ARM/FPGA DMA engine.

**How it would apply to us:**
- The paper's design prefetches **unconditionally** at both rendezvous points.
- Our F1 shows the call costs tens of µs **even when the pages are already mapped**. Applications such as Graph500 and NPB reuse the same buffers repeatedly.
- So the key adaptive decision is **whether** to prefetch, more than *what* to prefetch. This becomes extension **E1** (Sec. 3).

**Assessment:**
- **Feasibility:** feasible in user space; no kernel change.
- **Difficulty:** medium.

### 2.5 Direction 4: Aggregation and per-message overhead
**(a) L. Wesolowski, R. Venkataraman, A. Gupta, J.-S. Yeom, K. Bisset, Y. Sun, P. Jetley, T. Quinn, L. V. Kalé**, "TRAM: Optimizing Fine-grained Communication with Topological Routing and Aggregation of Messages", **ICPP 2014**, pp. 211–220, DOI 10.1109/ICPP.2014.30. [paper page](https://charm.cs.illinois.edu/papers/14-18)
- **Technique:** combine small messages into larger ones along a virtual mesh.
- **Published claim:** up to 6× on communication benchmarks and 4× on applications (petascale systems).

**(b) T. Woodall, G. Shipman, G. Bosilca, R. Graham, A. Maccabe**, "High Performance RDMA Protocols in HPC", **EuroPVM/MPI 2006**, LNCS 4192, pp. 76–85. [Open MPI page](https://open-mpi.org/papers/euro-pvmmpi-2006-hpc-protocols)
- **Technique:** a pipelined long-message protocol that overlaps registration with RDMA; it sends the first fragment eagerly.
- **Published claim:** up to 67 % more bandwidth when buffers are not reused.

**How it would apply to us:**
- Graph500 already aggregates its messages (AML, 32 KB). Further aggregation would change the benchmark, so results would no longer be comparable.
- An MPI-level **prefetch batch** is possible: one prefetch call for adjacent buffers. It only helps when buffers are contiguous, which is not shown.
- A Woodall-style pipeline would overlap the receiver's prefetch with the first chunks.

**Assessment:**
- **Expected benefit (prediction):** E1 targets the same per-message cost more directly.
- **Difficulty:** high (pipeline).
- **Verdict:** lower priority.

### 2.6 Direction 5: Adaptive copy versus zero-copy
**(a) H. Subramoni, S. Chakraborty, D. K. Panda**, "Designing Dynamic and Adaptive MPI Point-to-Point Communication Protocols for Efficient Overlap of Computation and Communication", **ISC High Performance 2017**, LNCS 10266, pp. 334–354, DOI 10.1007/978-3-319-58667-0_18. [Springer](https://link.springer.com/10.1007/978-3-319-58667-0_18)
- **Technique:** choose the eager or rendezvous protocol dynamically, changing the threshold at run time without hurting throughput.
- **Published claim:** performance comparable to exhaustive manual tuning, with low memory use.

**(b) M. J. Rashti, A. Afsahi**, "A Speculative and Adaptive MPI Rendezvous Protocol over RDMA-enabled Interconnects", **Int. J. Parallel Programming 37 (2009)**, pp. 223–246, DOI 10.1007/s10766-009-0094-9. [PDF](https://www.queensu.ca/academia/afsahi/pprl/papers/IJPP-2009.pdf)
- **Technique:** speculative use of RDMA Read and Write, with adaptation that switches speculation off when it does not pay.
- **Published claim:** up to 50 % better progress and about 30 % less MPI wait time in some applications.

**(c) S. Sur, H.-W. Jin, L. Chai, D. K. Panda**, "RDMA Read Based Rendezvous Protocol for MPI over InfiniBand: Design Alternatives and Benefits", **PPoPP 2006**, pp. 32–39, DOI 10.1145/1122971.1122978. [slides](https://mvapich.cse.ohio-state.edu/static/media/publications/slide/surs-ppopp06.pdf)
- **Background:** rendezvous protocol choice in MVAPICH.

**(d) S. Pellegrini, J. Wang, T. Fahringer, H. Moritsch**, "Optimizing MPI Runtime Parameter Settings by Using Machine Learning", **EuroPVM/MPI 2009**, LNCS 5759, pp. 196–206, DOI 10.1007/978-3-642-03770-2_26. [Springer](https://link.springer.com/chapter/10.1007/978-3-642-03770-2_26)
- **Technique:** learned selection of MPI runtime parameters.

**How it would apply to us:** F4 is a direct, measured case.
- On this platform, the paper's **Basic (copy)** rendezvous beats every Optimal (zero-copy) setting from 16 KB to about 128 KB.
- Optimal wins from 256 KB.
- An **Implicit-ODP-Adaptive** scheme would pick Basic or Optimal per message, by size, and optionally by measured cost per peer. This becomes extension **E2** (Sec. 3).

### 2.7 Other techniques found
- **NP-RDMA (H. Shen, G. Chen, K. Tan et al.)**, "NP-RDMA: Using Commodity RDMA without Pinning Memory", **arXiv 2310.11062 (2023)**. [arXiv](https://arxiv.org/pdf/2310.11062)
  - **Technique:** software page-fault handling for NICs without ODP, through IOMMU and MMU notifiers.
  - **Published claim:** 0.1–2 µs extra latency without faults.
  - **Not feasible:** it needs a modified kernel module, which our rules forbid.
- **Huge pages for ODP** (idea from Mietke et al. 2006 for registration):
  - **Prediction:** fewer faults and fewer prefetch pages per message.
  - **Unknown:** whether mlx5 ODP on OFED 4.3 maps huge pages as such. This needs a read-only check first.
  - **Feasibility:** per-process `madvise(MADV_HUGEPAGE)` is allowed (THP is already "always" on compute00). There is no system change.
  - **Verdict:** a possible later add-on to E1.

## 3. The candidate extensions (our designs, derived from the literature and F1–F6)

### E1: Residency-aware prefetch elision ("Optimal-PE")
**Idea:** keep the paper's two prefetch points, but skip the call when the range was prefetched recently and nothing has been invalidated since.

**Design:**
- A small per-process interval table: page-aligned (address, length, epoch).
- Entries are invalidated:
  - **(i)** by MVAPICH2's existing `free`/`munmap` memory hooks, which already exist for its registration cache. This must be verified in the code before implementing;
  - **(ii)** in bulk, when the node's ODP invalidation counter has changed. The counter is read rate-limited; the read-only sysfs/debugfs path used in job 34029 must be confirmed;
  - **(iii)** by an age limit.
- **Correctness never depends on the table.** A prefetch is only a hint. If the table is stale, the HCA takes a normal page fault, as in pf0.

**Literature basis:** Leap/Canvas (adaptive prefetch decisions), the pin-down cache idea (Tezuka) applied to *hints* rather than registrations, and Hoefler (avoid CPU work that cannot be overlapped).

**Problem solved:** F1 and F3. The paper's unconditional prefetch costs 29–47 µs per message on this driver.

**Expected benefit (prediction):**
- Graph500 Optimal from 1.40–1.51× towards the no-prefetch level, which was ≈ Pin-down in job 35357. Pages first touched or invalidated would still be prefetched, so fault cost stays low.
- OSU loops reuse one buffer, so the gain there is large and easy to show.
- NPB FT, which frees and reallocates buffers, gains less.

**Trade-offs:**
- A stale entry costs one HCA fault plus RNR. Mitigation: combine with `rnr1`.
- Node-wide counters flush more than needed.
- The table must stay small and cheap: target < 0.5 µs per lookup, measured as for `zl`.

**Code changes:**
- `gen2/ibv_priv.c` (ZSR prefetch points): the table, lookups and statistics;
- a hook registration in MVAPICH2's memory-hook path;
- new `MV2_ODP_PF_ELIDE=1` settings, default off.

**Cluster/OFED 4.3:** user space only. Supported.

**Validation:**
- data checks;
- OSU latency/bandwidth plus a **buffer-rotation** benchmark (new buffers every k iterations), to show the cost when elision cannot apply;
- Graph500 SCALE 22/24 at 64 ranks, NPB class B;
- statistics: prefetches issued vs elided, faults, invalidations.

**Difficulty:** medium (≈ 1–1.5 weeks including tests).

**Correctness requirements of E1** (memory-region lifecycle, buffer reuse, reclamation, invalidation): `reports/E1_CORRECTNESS_NOTES.md` (D-045).

### E2: Adaptive copy/zero-copy rendezvous ("Implicit-ODP-Adaptive")
**Idea:** per message, choose Basic (copy over the implicit key) below a threshold T and Optimal (zero-copy) above it.
- **Static version:** T from a start-up calibration, Subramoni-style.
- **Adaptive version:** T adjusted per peer from measured completion times, Rashti-style, with a safeguard that falls back to the static T.

**Literature basis:** Subramoni et al. ISC 2017; Rashti & Afsahi 2009; Pellegrini et al. 2009.

**Problem solved:** F4. Neither of the paper's designs is best across the whole rendezvous range on this platform.

**Expected benefit (prediction):**
- OSU: close to the better of Basic and Optimal at every size. Measured lower envelope from job 35259: 16–128 KB latency ≈ 1.13–1.21× instead of Optimal's 1.53–2.24×; 16–64 KB bandwidth 0.93–0.98× instead of 0.33–0.41×.
- Graph500 (32 KB messages) would take the copy path. Tuned Basic measured 0.98–1.04× vs paper Optimal 1.40–1.51× (job 35303). **The combination itself is not measured.**

**Trade-offs:**
- The copy path uses CPU and memory bandwidth.
- Both peers must agree on the path. The sender decides in the RTS, and the receiver follows.
- T is platform-specific, which is the point of calibrating it.

**Code changes:**
- the rendezvous start path (`ch3u_rndv` / `ibv_rndv`): choose R3 or ZSR per message instead of globally;
- `MV2_ODP_ADAPTIVE=static|dynamic`, `MV2_ODP_ADAPTIVE_T`.

**Cluster/OFED 4.3:** supported. It uses only paths that already work.

**Validation:**
- data checks at sizes around T;
- OSU latency/bandwidth, multi-pair bandwidth;
- Graph500, NPB class B;
- a per-size path histogram, to prove which path ran.

**Difficulty:** medium (static ≈ 1 week; adaptive + 1 week).

### E3: Placed asynchronous prefetch helper (`pf4`, already written)
**Idea:** keep the prefetch call, but run it on a spare or sibling hardware thread (Sec. 2.3).

**Expected benefit (prediction):** the MPI thread's cost per message falls to about the enqueue cost (≈ 1 µs?). This is the H2 prediction and **not measured**.

**Limitation (F6):** only at low ranks per node, or on SMT nodes. It does not help the 128-rank applications.

**Code:** patch 0002 (exists).

**Validation:** repaired job 32 (option A or B, D-043).

**Difficulty:** low (code done) + a micro job.

### E4: HCA-socket-aware placement (from Direction 1)
Bind ranks, helpers and eager pools near the HCA, and replace `mpl` with an explicit `set_mempolicy` per socket.
- **Expected benefit (prediction):** small on 2 sockets.
- **Difficulty:** low.
- **Verdict:** a supporting feature only.

### E5: Pipelined prefetch for large messages (from Woodall et al.)
Split large rendezvous messages into chunks, so that the prefetch of chunk *i*+1 overlaps the transfer of chunk *i*.
- **Expected benefit (prediction):** at ≥ 1 MB only. There, Optimal with variants is already 1.00–1.02×.
- **Difficulty:** high.
- **Verdict:** small upside.

## 4. Ranking
Scores from 1 (poor) to 5 (best). "Potential" is predicted, based on the measured gaps F1–F6, **not** on measured extension results.

| Extension | Potential improvement | Novelty / academic value | Fit with our code | Feasible on cluster | Effort (5 = least) | Shown with existing benchmarks | Total |
|---|---|---|---|---|---|---|---|
| **E1 Prefetch elision** | 5 (removes F1 where buffers are reused; Graph500 gap 40–51 %) | 4 (adaptive prefetch applied to implicit-ODP MPI; not in the paper or its baselines as far as found) | 5 (two call sites) | 5 | 4 | 5 (OSU, Graph500, NPB) | **28** |
| **E2 Adaptive copy/zero-copy** | 4 (16–128 KB: 1.5–2.2× latency gap; Graph500 32 KB) | 4 (Subramoni/Rashti ideas applied to Basic vs Optimal under implicit ODP) | 4 (per-message switch in the rendezvous path) | 5 | 3 | 5 | **25** |
| E3 `pf4` helper | 3 (micro only) | 3 (follows Hoefler/Casper) | 5 (done) | 2 (spare/SMT cores scarce) | 5 | 3 (micro, low density) | 21 |
| E4 NUMA/HCA placement | 2 | 2 | 4 | 5 | 4 | 3 | 20 |
| E5 Pipelined prefetch | 2 | 3 | 2 | 5 | 2 | 3 | 17 |
| Aggregation (TRAM-like) | 2 for us (Graph500 already aggregates) | 2 | 2 | 5 | 2 | 2 (changes the benchmark) | 15 |
| NP-RDMA-style software faults | — | — | — | **0** (kernel module forbidden) | — | — | excluded |

**Recommendation:**
1. **E1, residency-aware prefetch elision. Start here.** It attacks the largest measured cost (F1), the one that keeps paper-settings Optimal from matching Pin-down. It is small and keeps the paper's algorithm intact: the prefetch points stay, only redundant calls are skipped. It can be shown on all three existing benchmarks.
2. **E2, adaptive copy/zero-copy.** It addresses the second measured gap (F4), at sizes where E1 cannot help, because the first touch of fresh buffers still faults. E1 + E2 together form one coherent "Implicit-ODP-Optimal+ (extension)" scheme.
3. **E3 `pf4`**, as a short supporting study only. It is already written, but its benefit is limited to low process density on this cluster.

## 5. Git separation and execution roadmap

**Rules:**
- The reproduction stays on **`master`**, the repository's main branch; "main" in the student's request.
- Extension code lives only on **`extension/performance-improvements`**, created from the tag **`reproduction-baseline-v1`**.
- Extension measurements go to separate result folders (`odp_results/ext_<name>_<JOBID>/`), separate reports (`reports/ext/`) and a separate install (`/home/student4/BT2024105/mpi_work_ext/install`).
- The validated `mpi_work/install` is never rebuilt.
- Every extension setting is named `MV2_ODP_EXT_*` or similar, default off, and every table labels it **"extension (ours), not in the paper"**.

| Phase | Content | Exit condition |
|---|---|---|
| **A. Remaining essential reproduction** | A1 frozen-build Fig. 11 baseline (2 nodes, ≈ 25 min). A2 → A3 NPB at 128 ranks (7 nodes, ≈ 1–1.3 h). A4 Graph500 SCALE 26 at 128 ranks (7 nodes, ≈ 2–3 h). Each job approved separately, one at a time | All validated, reports written (`REPRODUCTION_COMPLETION_AUDIT.md` §2.2) |
| **B. Final reproduction report and freeze** | A5 (AWP status), A6 (final report and checklist with no IM). Decide what happens to the `pf4` files on `master` (audit §2.4). Tag `reproduction-baseline-v1` on `master` and push the tag. Record the validated install's library checksum in the tag message | Tag pushed; checklist complete; student sign-off |
| **C. Extension branch** | `git switch -c extension/performance-improvements reproduction-baseline-v1`. Add `reports/ext/`, re-add `pf4` there if it was moved out of `master`. Build the separate `mpi_work_ext` install. **Regression gate:** with every extension off, the extension build must give the frozen A1 numbers within run-to-run variation and pass all data checks | Gate job passes (needs approval) |
| **D. Implementation** | E1 first: table, hooks, statistics, unit-style tests on the login node; then data checks. Then E2 (static, then adaptive). E3 job 32 repaired as a side study, if wanted | Code review; data checks PASS |
| **E. Evaluation** | Same nodes, same paper protocol split, interleaved variants, 3 reps. Columns: Pin-down, paper-settings Optimal, best diagnostic variant, E1, E2, E1+E2. Benchmarks: OSU latency, bandwidth, multi-pair; buffer-rotation micro; Graph500 SCALE 22/24 (64 ranks) and 26 (128); NPB class B (64/128). Validation as in the reproduction, plus elision and path statistics | Measured improvements with min–max; negative results reported too |
| **F. Documentation and presentation** | Final document in two clearly separated parts: Part I reproduction (frozen, from the tag), Part II extensions (from the branch). Slides; the README explains the branches and tag | Submitted |

**When extension implementation can safely start:** only after Phase B is complete.
- The tag must exist and be pushed.
- The final reproduction report must be committed at the tag.
- The `pf4` question must be settled.

From then on, nothing on the extension branch can change a reproduction result: the tag fixes the code and reports, and the separate install fixes the binaries.

**Allowed before the freeze:** literature work and design notes (this document), because they change neither the implementation nor any result.
