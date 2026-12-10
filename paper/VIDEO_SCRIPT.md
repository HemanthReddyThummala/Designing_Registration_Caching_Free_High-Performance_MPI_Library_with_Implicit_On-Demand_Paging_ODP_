# Five-minute video: script and storyboard

Total 4:50, about 650 words at a normal pace. Open all windows before recording. Where you see **[A]** or **[B]**, read only the sentence that matches the real J2/J3 result.

**Prepare these tabs, in order**
1. `paper/NHPC_ODP_paper_BT2024105.pdf`
2. `mpi/patches/0001-odp-registration-modes.patch` (line 273)
3. `mpi/patches_ext/0011-ext-e2-startup-calibration.patch` (lines 67, 111, 270, 341)
4. `results/e2j1b_35911/c2_cal_optimal_n2.txt`, `c6_cal_timeout.txt`, `c7_cal_disagree.txt`
5. After J2/J3: the new result folders and the rebuilt PDF

---

### 0:00–0:35 Problem (35 s)
**Show:** PDF page 1, title and Introduction.
**Say:** "This project is about how MPI sends data over InfiniBand. Before the network card can touch a buffer, that memory has to be registered, which pins it in RAM. Registration is slow, so MPI libraries cache it, and the cache keeps memory pinned. On-Demand Paging changes this: the network card can take page faults like a CPU. With implicit ODP, the whole address space is registered once. I reproduced a HiPC 2017 paper by Li, Lu, Subramoni and Panda that uses this to remove the registration cache."

### 0:35–1:10 The four approaches (35 s)
**Show:** Table I.
**Say:** "The paper compares four schemes. Pin-down is the traditional one: pin and cache. Explicit-ODP registers each buffer with ODP. Implicit-Basic registers everything once and copies large messages through pre-allocated buffers. Implicit-Optimal also registers once, but sends large messages with no copy, using a second set of connections and a prefetch. The paper says Optimal is as fast as Pin-down without its memory cost."

### 1:10–1:45 What I implemented (35 s)
**Show:** patch 0001 at line 273 (`IBV_EXP_IMPLICIT_MR_SIZE`).
**Say:** "The authors' library is not public, so I rebuilt the schemes inside MVAPICH2 2.3.7, as one patch of 823 lines across ten files. This line is the single implicit registration of the whole address space. One surprise: our card rejects an implicit key with remote access, so I could not use RDMA writes, and built the rendezvous on send and receive."

### 1:45–2:40 The extension E2 (55 s)
**Show:** Fig. 1; then patch 0011 lines 270 (forcing a path), 67 (decision), 111 (agreement), 341 (fallback); then `c6` and `c7` output.
**Say:** "Which method is faster, copying or zero-copy, depends on message size and hardware. MVAPICH2 lets a user set that threshold by hand. My extension measures it at start-up. Two processes on two nodes ping-pong messages from 16 kilobytes to 1 megabyte, once with each method, by switching the existing threshold. The decision rule picks the largest size where copying is still not more than three percent slower. The important part is safety: sender and receiver must choose the same method. So rank zero broadcasts the value, an all-reduce checks that everyone has it, and if anything fails, every rank keeps the original value. Here I force a timeout, and here a disagreement: both fall back cleanly. The extension is off by default."

### 2:40–3:10 Cluster and method (30 s)
**Show:** Methodology section of the PDF.
**Say:** "Experiments ran on the NHPC cluster: dual ten-core Xeon nodes with Connect-IB InfiniBand, about three times slower than the paper's network, scheduled with PBS. I used OSU latency and bandwidth, NAS Parallel Benchmarks and Graph500, with three repetitions on exclusive nodes, and I call a difference real only when the ranges do not overlap."

### 3:10–4:10 Results (60 s)
**Show:** Fig. 2 (a), (b), (c), then (d), then Table III.
**Say:** "The memory result reproduces: pinned application memory drops from gigabytes to zero. Small messages match Pin-down. But Optimal does not: at 256 kilobytes it is 1.33 times slower than Pin-down, where the paper reports parity. I traced this to a prefetch call that blocks on our driver, and to the operating system invalidating pages.
For my extension, all thirteen correctness runs passed. Calibration chose one megabyte, the largest size it tests, so copying never lost in its ping-pong test."
**[A, if J2 has run]** "In the benchmarks, with calibration on, latency was ___ at ___, and bandwidth was ___ at ___. Application time for FT was ___ times Optimal, and for IS ___."
**[B, if J2 has not run]** "I have not measured whether it improves performance, so I do not claim that it does. The older baseline suggests it would help latency but could hurt bandwidth at one megabyte."

### 4:10–4:35 Challenges (25 s)
**Show:** Challenges section.
**Say:** "Three challenges stood out. New buffer pools faulted on first use, which made one benchmark take 88 seconds; prefetching them brought it to half a second. Graph500 deadlocked in a collective, which I disabled for every scheme equally. And the shared cluster had a faulty node and long queues, so I excluded that node and let jobs run on any free pair."

### 4:35–4:50 Conclusion (15 s)
**Show:** Limitations and Conclusion.
**Say:** "In short: implicit ODP removes the registration cache, but zero-copy needs care to match pinned performance. My extension chooses the protocol threshold safely. The main limits are that applications ran at 64 processes, not 128, and that calibration only measures latency. Thank you."
