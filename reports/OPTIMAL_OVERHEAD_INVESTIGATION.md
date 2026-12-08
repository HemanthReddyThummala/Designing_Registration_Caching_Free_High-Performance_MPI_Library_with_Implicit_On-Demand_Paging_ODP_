# Optimal (zero-copy send/recv rendezvous) per-message overhead — investigation

_2026-12-07. Code analysis of our Optimal implementation (`gen2/ibv_priv.c`, `mv2_zsr_*`). Implementation of two switches (default off), built on the cluster (build log `logs/build_zsrlean.log`, EXIT=0). **No measurement yet**: the measuring job needs approval._

## 1. What is known from measurements
- **At 16–64 KB, Optimal costs more per message than Pin-down** (job 35262, 2 processes):

  | variant | extra time per message vs Pin-down |
  |---|---|
  | paper settings (blocking prefetch) | +9 to +13 µs |
  | asynchronous prefetch thread (`pf3`) | +5 µs |
  | no prefetch (`pf0`) | +2–3 µs |
  | Pin-down itself | 11.2 µs (16 KB), 23.5 µs (64 KB) |

- **Graph500 sends ~666 000 such 32 KB messages per process per SCALE-24 run** (job 35303). That is why Optimal is 1.24–1.51× Pin-down there, while Basic (2 × 16 KB copies) reaches Pin-down speed when tuned.

## 2. Per-message work in our Optimal, step by step (code: `gen2/ibv_priv.c`)
**Receiver**, when it answers the RTS (`mv2_zsr_post_recv`):
1. `malloc` of a 24-byte bookkeeping record;
2. **prefetch** of the receive buffer: paper settings = blocking `ibv_exp_prefetch_mr`, a system call that walks the page tables;
3. `ibv_post_recv` on the second QP;
4. the CTS is then sent by MVAPICH2's normal code.

**Sender**, on the CTS (`mv2_zsr_try_send`):
1. **prefetch** of the send buffer (blocking in paper settings);
2. `malloc` of a bookkeeping record;
3. `ibv_post_send` (signalled).

**Both sides**, every progress-engine pass (`mv2_zsr_progress`):
- one `ibv_poll_cq` on the second CQ, **also when no zero-copy message is in flight**: eager messages, collectives and idle polling all pay it.
- On a completion: the receiver runs MVAPICH2's RPUT-finish code locally (no FIN, D-034). The sender only marks the record and completes the MPI request on the next pass of MVAPICH2's rendezvous flow list (one extra progress pass).

## 3. Which of these can be improved while staying faithful to the paper

| item | paper says | change | faithful? |
|---|---|---|---|
| prefetch call | receiver and sender prefetch; described as an asynchronous, best-effort hint | the verb **blocks** on our driver, so no faithful way to make the call itself cheaper. `pf3` keeps the paper's prefetch points but moves the call to a helper thread (variant, already measured); `pf0` drops it (variant). | blocking call = paper settings; pf3/pf0 = **variants** |
| `malloc`/`free` per message | not specified (implementation detail) | free lists (`MV2_ODP_ZSR_LEAN=1`) | **yes**: same protocol, same verbs, same order |
| empty polls of the second CQ | not specified | poll only while zero-copy work requests are outstanding (`MV2_ODP_ZSR_LEAN=1`) | **yes**: identical completions; only skips polls that cannot return anything |
| sender completion on the next flow-list pass | "the send completes when the data is sent" | complete the MPI send directly at the CQE. Needs removing the request from MVAPICH2's flow list at that point: more invasive, **not implemented**; only worth it if timing shows the delay matters | yes, if done |
| second QP set + receive post before CTS | required by the paper (Fig. 10b) | none: this is the design | — |

**Expected size of the faithful gains.**
- An empty `ibv_poll_cq` and a `malloc`/`free` pair each cost on the order of 0.05–0.2 µs.
- The faithful changes therefore probably remove a **small part** of the +2–3 µs (no-prefetch case). They cannot remove the +9–13 µs of the blocking prefetch, which is a property of the platform's verb.
- This is an expectation, **not a measurement**.

## 4. Instrumentation added (measurement only)
`MV2_ODP_ZSR_TIMING=1` adds a `MV2_ODP_ZSR_STATS` line per process. All times are total ns over the run, measured with `CLOCK_MONOTONIC`.

| field | meaning |
|---|---|
| `recv_post_ns`, `recv_prefetch_ns` | receiver: time to post the receive in total, and the prefetch part of it |
| `send_post_ns`, `send_prefetch_ns` | sender: the same for the send |
| `poll_and_complete_ns` | time in the second-CQ poll, including the completion handling |
| `send_cqe_to_complete_ns` / `_n` | delay from the send CQE to the MPI send completion |
| `polls`, `polls_empty`, `polls_skipped` | number of second-CQ polls, empty ones, and ones the lean mode skipped |

Dividing by the message counts (`recv_posted`, `sends`) gives the cost per message of each step. That splits the +2–3 µs (pf0) and +9–13 µs (paper settings) into their parts.

## 5. Proposed measurement (needs approval; not submitted)
- **Placement:** 2 nodes, 1 rank each (the job 35262 set-up), on compute00/01. ~10 min.
- **Variants:**
  - `pin`;
  - `optimal` (paper settings) with timing;
  - `optimal_zl` (paper settings + lean) with timing;
  - `optimal_pf0_rnr1_mpl_mma` with timing;
  - `optimal_pf0_rnr1_mpl_mma_zl` with timing.
- **Benchmarks:** OSU latency and bandwidth 1 B–4 MB, 2 repetitions, data check first.
- **Result:** per-step cost per message, and whether lean changes latency at 16–64 KB.
- **Decision rule:** if lean is faithful (it is) and measurably faster with all checks passing, propose it as a documented implementation improvement of Optimal. It would be reported as "Optimal (paper algorithm, lean implementation)" next to the existing paper-settings numbers, which are **not** replaced or re-labelled.

## 6. Result so far
- **Most of Optimal's per-message cost on this platform comes from the blocking prefetch verb.** Removing it is a deviation from the paper, so it stays a named variant.
- ~~The faithful improvements (lean) are implemented and built, but not yet measured.~~ **Measured in job 35324 (2026-12-08):** lean saves ≈ 15–25 ns per post and skips 1.6–18 M empty polls, i.e. ≤ 0.4 µs latency; no consistent bandwidth effect. Paper settings with lean: 2.15× Pin-down at 16 KB (2.18× without). **Lean does not close the gap; kept default off.**
- **Per-step costs (job 35324):** paper settings 29–47 µs per posted buffer, > 99 % in the prefetch verb; no-prefetch variant 0.12–0.24 µs per post, send CQE → completion 0.10–0.15 µs. The residual no-prefetch gap (+2.3 µs at 16 KB) is **not** in these timed steps and remains unexplained (handshake / second QP / HCA ODP path, not measured).
- ~~Graph500 follow-up (job 35312): no data.~~ **Repeated as job 35323 on compute00–03:** validated; no-prefetch Optimal 0.97× / 0.94× Pin-down (SCALE 22/24, 1 repetition), against 1.51× / 1.40× for the paper settings.
- Full report: `JOB_35323_35324_PF0_LEAN.md`.
