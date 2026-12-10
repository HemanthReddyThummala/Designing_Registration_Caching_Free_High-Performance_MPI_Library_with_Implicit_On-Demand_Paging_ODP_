# Presentation: Registration-cache-free MPI with implicit ODP — reproduction and extension E2

_Slide text, suggested diagrams and speaker notes for a university project evaluation (about 20 minutes plus questions). Written to be understood by a 10th-standard student, without losing accuracy. **Every number below is from a verified job or is marked PENDING.** No graph in this file is invented: figures named `figures_*` already exist in `reports/`; "diagram to draw" items are sketches with no data._

_Colour/label convention for the slides: **blue = reproduction of the paper**, **green = our extension (E2)**, **orange badge "PENDING" = not run yet**._

---
## Slide 1 — Title
**Registration-cache-free MPI with implicit On-Demand Paging (ODP): reproducing a HiPC 2017 paper on a real cluster, and one extension**
Name, course, date; paper: Li, Lu, Subramoni, Panda, HiPC 2017.
*Notes:* "We took a research paper, rebuilt its idea inside an open MPI library, tested it on our university cluster, compared with the paper's claims, and then added one improvement of our own."

## Slide 2 — The problem in one picture
Diagram to draw: *two computers, a network card (HCA) between memory and the cable; a padlock on the memory pages*.
- Fast networks send data **directly from memory**, without the CPU.
- The card may only touch memory that is **registered = pinned (locked)**.
- Registering is slow (tens of microseconds to milliseconds per buffer).
*Notes:* Analogy: before a courier may pick up a parcel from your room, you must give him a key and promise not to move the parcel. Doing that for every parcel is slow.

## Slide 3 — The usual fix and its price
- MPI libraries remember what is already registered: a **registration cache**.
- Price: complicated code, memory stays locked, wrong cache hits can give wrong data.
*Notes:* Analogy: leaving the key with the courier. Fast, but you can never rearrange the room.

## Slide 4 — The paper's idea: ODP
Diagram to draw: *card asks "where is page X?" only when needed; the OS answers (page fault)*.
- **On-Demand Paging**: the card looks pages up when needed (like the OS does for the CPU).
- **Implicit ODP**: register the **whole address space once**, at program start. No cache, nothing pinned by MPI.
- Cost: first touches cause **page faults**; the receiver answers "wait" (RNR NAK) while a fault is served.
*Notes:* "Instead of giving keys for each parcel, you give the courier one master permission once."

## Slide 5 — The four schemes compared in the paper
| Scheme | Idea |
|---|---|
| Pin-down | traditional: pin + cache (the reference) |
| Explicit-ODP | register each buffer with ODP |
| Implicit-ODP-**Basic** | register once; large messages copied through ready buffers |
| Implicit-ODP-**Optimal** | register once; large messages sent straight from memory to memory (zero-copy) |
*Notes:* Basic is simple but copies; Optimal avoids copies but is more complex (a second set of connections, prefetching).

## Slide 6 — What we had to do
- The authors' library is **not public** → we modified **MVAPICH2 2.3.7** ourselves (one patch: 10 files, 823 added lines).
- Each scheme is a run-time setting (`MV2_ODP_MODE`, `MV2_ODP_ZSR`).
- Built in our own user directory on the cluster; every run records which library was used (checksum).
Diagram to draw: *MVAPICH2 layers with the changed places marked: registration at start, eager buffers, rendezvous (R3 / zero-copy)*.

## Slide 7 — Our cluster vs the paper's
| | Paper | Ours |
|---|---|---|
| Nodes | 16 nodes, up to 256 processes | 8 nodes, **7 usable**, 160 cores |
| Network card | ConnectX-4, 100 Gb/s | Connect-IB, measured **3.97 GB/s** (about 3× slower) |
| Software | MLNX_OFED 3.4 | MLNX_OFED 4.3, kernel 3.10 |
| Implicit ODP | supported | not advertised, but it works (tested) |
*Notes:* Absolute numbers cannot match; we compare trends and ratios.

## Slide 8 — How we tested (method)
- Every job: right nodes? right library? **data check first**, then timing.
- Repetitions (3 for the final baseline), schemes in rotated order, raw files + SHA-256 manifest (1,031 files).
- A run counts only if its own verification passed.
- A provenance audit says which job used which build.
*Notes:* This is what makes the results trustworthy: nothing is accepted without verification.

## Slide 9 — Result 1: the core promise holds (blue)
- One registration per process, **0 MB pinned by MPI** with implicit ODP vs 100.7 MB per process for Pin-down (job 35252).
- Pinned memory in applications: Pin-down 715–4,642 MB total vs **0** for implicit ODP (NPB at 64 ranks, jobs 35263/35302).
- All data checks, NPB verifications, and Graph500 validations pass.
Figure: `reports/figures_mpi_35252/mpi_pinned.png`, `reports/figures_app/npbB_35302_pinned.png` (existing).

## Slide 10 — Result 2: small messages are fine (blue)
- Below 16 KB all schemes are within 0.99–1.10× of Pin-down (latency), final baseline job 35390.
- Verbs-level behaviour (page faults, first-iteration cost, RNR timer) matches the paper qualitatively.
Figure: `reports/figures_34026/fig4a_verbs_latency.png`, `fig5_pages_loaded.png`.

## Slide 11 — Result 3: large messages — the paper's speed claim did NOT reproduce (blue)
Final baseline, job 35390, 256 KB, ratio to Pin-down (above 1 = slower):
| | Explicit | Basic | Optimal | paper Optimal |
|---|---|---|---|---|
| latency | 1.00 | 1.09 | **1.33** | 0.99 |
| bandwidth | 1.00 | 1.12 | **1.17** | 1.00 |
- From 16 KB to 256 KB Optimal is even slower than Basic; at some larger sizes it is faster.
- Basic is "bimodal" at 512 KB–2 MB (one repetition in three differs strongly).
Figure: `reports/figures_34027/fig11a_latency.png`, `fig11b_bandwidth.png` (existing; note which job they come from).
*Notes:* We report this honestly: it is a finding, not a failure of the work.

## Slide 12 — Why? Two measured causes (blue)
1. **The prefetch call blocks.** The paper treats prefetch as a background hint; on our driver the calling CPU waits (+9 to +20 µs per message, job 35262; mechanism, job 35368).
2. **The operating system takes pages away** (NUMA balancing, memory freeing) → page fault → "wait" signal. 148–341 invalidations per run; with OS-side settings they drop to 0 (job 35262).
- With named variants that **keep the paper's algorithm** and avoid these two effects, Optimal reaches 1.00–1.04× Pin-down from 256 KB. These variants are **not** the paper's settings.
- A residual 1.12–1.20× at 16–64 KB stays **unexplained**.

## Slide 13 — Applications (blue)
- NPB class B and Graph500 at **64 processes**, all verified.
- Paper settings: 1.0–3.0× Pin-down (NPB FT: Optimal 5.35×, Basic 33.5×); Graph500 Basic 1.21–1.39×, Optimal 1.40–1.51×.
- With variants: NPB 0.84–1.12× (CG 1.38×); Graph500 without prefetch at Pin-down level within run-to-run variation (job 35357, 3 repetitions).
Figure: `reports/figures_app/npbB_35302_time.png`, `g500_cmp_35303_35323_time.png`.

## Slide 14 — What we could not do (and why)
| Item | Status |
|---|---|
| 128-process runs: start-up check A2 (job 35615), NPB class B (A3), Graph500 SCALE 26 (A4) | **PENDING** (need 7 free nodes at once; the queue has not allowed it) |
| 256 processes | blocked: the cluster has 160 cores |
| the paper's AWP-ODC application | blocked: version/source unavailable (a substitute ran as a functional check only) |
| Explicit-ODP pinned memory | differs from the paper; explained by the library's own buffer pools |
*Notes:* We say "not run" rather than guess.

## Slide 15 — The extension E2 (green): the idea
- Observation from our data: **the best way to send a large message depends on its size and on the machine** (copy wins 16–256 KB here, zero-copy wins at some larger sizes).
- MVAPICH2 already has a manual size threshold (`MV2_INTER_NODE_R3_THRESHOLD`) — **setting it by hand is not our contribution**.
- **E2 measures at start-up, on the running machine, which way is faster, picks the threshold itself, and checks that all processes agree.** If anything goes wrong it falls back to the original value. Off by default.
Diagram to draw: *start-up timeline: MPI_Init → short ping-pong (copy vs zero-copy, 16 KB…1 MB) → choose T → all ranks compare T → use T for the rest of the run*.

## Slide 16 — E2: how it stays correct (green)
- A message must be sent and received with the **same** method. Both sides use "size ≤ T → copy, else zero-copy", so every process must hold **the same T**: rank 0 broadcasts T; an all-reduce (min = max?) confirms it; otherwise **all** processes keep the original value.
- During the measurement the two test processes force the method by setting the same threshold in lockstep; the normal per-message code is **not modified**.
- A built-in self-check counts zero-copy sends to prove the forced method was really used (otherwise: fall back).
- Unit tests: 4,135 checks pass. Built on the cluster; compared with the frozen build: **2 new functions, 8 changed (2 start-up hooks, 6 line-number constants)**.
*Notes:* "Think of everyone agreeing on one rule before the game starts."

## Slide 17 — E2: status and honest limits (green)
| Item | Status |
|---|---|
| Design, code, unit tests, build, binary comparison | **done** |
| J1: correctness + calibration on 2 nodes (job 35911, J1b) | **Done**: 13/13 runs pass; threshold chosen 1 MB (top of the probe range); no performance result |
| J2: extension-off regression + threshold sweep | **PENDING** (not submitted) |
| J3: Graph500 SCALE 22, NPB class B FT/IS/CG, 32 ranks | **PENDING** (not submitted) |
| Any speed-up | **no claim until measured** |
- Limits: a hang inside one measurement block is not recovered; fatal MPI errors abort; settings must be identical on all ranks; one process pair in an idle network is measured; E1 and online adaptation are future work.

## Slide 18 — Reproduction vs extension: what is whose
| | Paper | MVAPICH2 | Us |
|---|---|---|---|
| ODP idea, four schemes | ✔ | | rebuilt it (patch 0001) |
| size threshold knob | | ✔ (existing) | – |
| start-up calibration, agreement, fallback | | | ✔ (E2) |
| measurements, causes of the gap, audits | | | ✔ |

## Slide 19 — Conclusions
1. The registration-cache-free design **works**: zero MPI-pinned memory, correct results, from micro-benchmarks to applications at 64 ranks.
2. The paper's **speed** claim holds only partly on our slower, different platform; we measured why.
3. We added **E2**, a self-calibrating threshold with safe fallback; its correctness test passed on 2 nodes; its performance tests are **pending**.
4. Everything is reproducible: scripts, checksums, provenance audit, frozen tag.

## Slide 20 — Questions to expect (with short answers)
- *Why is Optimal slower than in the paper?* Blocking prefetch and OS page invalidation on our platform; measured, and removable with settings that keep the algorithm.
- *Is E2 just a tuned parameter?* No: tuning is the existing knob (L0). E2 is the automatic measurement, agreement and fallback — but its benefit is not yet measured.
- *Why no 128-rank results?* They need 7 whole nodes at once on a shared cluster; they are queued and reported as pending.
- *Could E2 make things worse?* Off by default; falls back on any failure; the extension-off path is unchanged in the code (verified by binary comparison) and will be checked by J2(a).
- *How do you know results are not mixed up between builds?* Library checksum recorded per job; provenance audit; frozen tag and manifest.

---
## Suggested diagrams (to draw; no data)
1. Registration/pinning (slide 2). 2. ODP page-fault flow (slide 4). 3. Four schemes side by side (slide 5). 4. MVAPICH2 layers with our changes (slide 6). 5. E2 start-up timeline and agreement (slides 15–16).
## Existing real figures to reuse
`reports/figures_34026/*` (verbs), `figures_34027/fig11*` (protocol-level Fig. 11 from the prototype; the MPI-level final baseline tables are in `JOB_35390_FIG11_TABLES.md` — if a plot of job 35390 is wanted, generate it on the cluster from the raw files), `figures_mpi_35252/*`, `figures_app/*`, `figures_followup/*`.
## Before presenting
Update slides 14, 17 and 20 with whatever A2–A4 and J1–J3 have produced, and **delete the word PENDING only where data exist**.
