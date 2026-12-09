# Final project report — outline

> **Superseded by `reports/FINAL_TECHNICAL_REPORT.md` (second draft, 2026-12-09).** Kept for history; do not use its status statements.

**Working title:** *Reproducing "Designing Registration Caching Free High-Performance MPI Library with Implicit On-Demand Paging (ODP) of InfiniBand" (Li et al., HiPC 2017) on a Connect-IB cluster: a verbs-level study and a two-process protocol prototype*

_Outline prepared 2026-12-01. Every number in the final text must come from the job reports listed in §10. Nothing in this report may claim that the paper's MPI library was reproduced._

---

## 1. Introduction (≈ 1 page)
- Problem: memory registration (pinning) is expensive; MPI libraries hide it with a registration cache; the cache costs memory, pinned pages and complexity.
- Paper's idea: implicit ODP — one registration for the whole address space, no cache, nothing pinned; three MPI-level designs (eager, Basic packetized rendezvous, Optimal zero-copy rendezvous with RTS/CTS + prefetch on a second QP).
- **Our goal and scope:** reproduce the paper's verbs-level findings (Figs. 4–6) and its protocol comparison (Fig. 11, Fig. 13 idea) with a **standalone two-process prototype**; applications (Fig. 12) out of scope.

## 2. Background (≈ 1 page)
- InfiniBand verbs, memory regions, lkey/rkey; pin-down registration and registration caches.
- ODP: explicit vs implicit; HCA page faults, RNR NACK, invalidations (mmu notifiers), prefetch.
- Eager vs rendezvous protocols; RDMA write vs send/recv.

## 3. Reproduction approach (≈ 1.5 pages) — sources: DECISIONS D-004…D-008, D-020/D-022/D-024
- Search for existing code: paper code not public; MVAPICH2-X closed; UCX refuses implicit ODP for FW < 12.21; rdma-core/perftest reused as references.
- Chosen strategy: verbs benchmark (`verbs_pingpong`) + protocol prototype (`proto_bench`: pin, xodp, basic, optimal), OSU-style tests, data validation, evidence counters.
- Parameters not given by the paper (our choices): eager 16 KB, chunk 16 KB, credits 256 + 128, OSU iterations, RNR codes.
- Implicit ODP status on our hardware: capability bit **not set**, registration **accepted** and **functional** (page-fault counters) — wording rule from D-020/D-024.
- Fallback "arena" emulation exists but was **not needed** (all reported Basic/Optimal runs used `key=implicit`).

## 4. Experimental environment (table) — sources: `evidence/system_audit_output.sanitized.txt`, job logs
- Ours vs paper: nodes, CPU, HCA (Connect-IB FW 10.10.5020 vs ConnectX-4 EDR), link (≈ 3.97 GB/s measured vs ≈ 11.8 GB/s), OS/kernel/OFED, ODP caps (implicit bit 0, ODP MR max 256 MB), kernel settings (NUMA balancing on, THP always).
- Batch environment: PBS Pro 14.0.1 via a qsub wrapper; two nodes, one process each; jobs ran as a routed account (documented in DECISIONS D-022).

## 5. Verbs-level results (≈ 2 pages) — source: `JOB_34026_VERBS_RESULTS.md`
- 5.1 Registration cost (pinned vs explicit ODP vs one implicit registration) + figure.
- 5.2 Latency (Fig. 4a analogue): medians equal; first-iteration page-fault cost at the first size and ≥ 8 KB. **Reproduced qualitatively.**
- 5.3 Pages loaded per size (Fig. 5 analogue): 2 → 512 pages, one fault event per side. **Reproduced.**
- 5.4 First iteration vs RNR timer at 1 MB (Fig. 6 analogue): 1.1–5.8 ms vs 270 µs, monotonic in the RNR timer. **Mechanism reproduced.**
- 5.5 Bandwidth (Fig. 4b analogue): ODP dip at 8 KB, recovery to −0.7 % at 1 MB. **Reproduced qualitatively.**
- 5.6 perftest cross-check and our harness overhead.

## 6. Protocol-level results (≈ 2.5 pages) — sources: `JOB_34027_PROTOCOL_RESULTS.md`, `FOLLOWUP_34029_34030_RESULTS.md`
- 6.1 Correctness: 13/13 + 9/9 validated runs.
- 6.2 Registration-cache-free and pinned memory (Fig. 13 idea): Basic/Optimal 0 registrations, 0 B pinned vs Pin-down 27.2 MB, Explicit-ODP 10.5 MB. **Agrees.**
- 6.3 Eager range ≤ 16 KB: all schemes equal. **Agrees.**
- 6.4 Rendezvous range (Fig. 11): paper ordering **not reproduced** with the paper's design (Optimal 1.38 × pin at 256 KB; Basic ≈ pin up to 1 MB) + ratio table vs paper.
- 6.5 Diagnosis: per-message prefetch cost (erratic 0.6–160 µs per call); corrected ablation → Optimal without per-message prefetch ≈ Pin-down (32 KB–1 MB); ≥ 2 MB residual gap with ODP invalidations (NUMA balancing plausible, unproven).

## 7. Discussion (≈ 1 page)
- What the reproduction confirms: ODP page-fault behaviour and costs; cache-free/zero-pinning operation; eager equivalence.
- Why Fig. 11 differs: driver/firmware-specific prefetch cost; kernel-induced invalidations; slower link hides Basic's copies (untested).
- What our modification (no per-message prefetch) shows, and why it is not the paper's design.
- Threats to validity: 2 processes; different hardware; implicit ODP not advertised; node-wide counters; harness overhead; few repetitions for some points.

## 8. What was not reproduced and why (table)
- Fig. 12 applications (NPB, AWP-ODC, Graph500): no full MPI library with the designs (paper code not public).
- 128/256-process scale: only 2 processes.
- Absolute numbers: different hardware.
- Explicit-ODP baseline of the paper (SC16 design): approximated by our `xodp` scheme.

## 9. Conclusion and future work (≈ 0.5 page)
- Summary of reproduced / partially reproduced / not reproduced.
- Future work: RNR-timer sweep for Basic/Optimal at 1–4 MB (experiment (c)); repeat on a system where NUMA balancing can be disabled (admin) or on ConnectX-4+ with advertised implicit ODP; prefetch-on-first-use variant; integration into an MPI library (e.g. MVAPICH2/UCX) for application runs; more repetitions and nodes.

## 10. Appendices / artefacts
- A. Job table (IDs, scripts, commits, outcomes): 33090, 34026, 34027, 34029, 34030 (+ earlier failed setup jobs 32978–33086 with their fixes).
- B. Reproduction instructions (from `CHATGPT_HANDOVER.md` §14).
- C. Source layout (`src/`, `cluster_scripts/`, `analysis/`).
- D. Figures: `reports/figures_34026/`, `reports/figures_34027/`, `reports/figures_followup/`.
- E. Parameter table (D-007) and decision log summary (DECISIONS.md).
