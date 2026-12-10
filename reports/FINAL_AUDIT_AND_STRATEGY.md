# Final audit and experiment strategy (2026-12-10, 15:40)

## Evidence status
| Item | Status | Note |
|---|---|---|
| Frozen reproduction (`reproduction-baseline-v1`, libmpi `576b17f3…`) | Completed and verified | checksum rechecked today |
| A1 Fig. 11 baseline (35390), 24/24 runs | Completed and verified | Basic bimodal at 512 KB–2 MB |
| Verbs level (34026) | Completed and verified | qualitative match, different hardware |
| NPB class B, 64 ranks (35302), 126/126 | Completed with limitations | 64 ranks, not the paper's 128 |
| Graph500 SCALE 22/24 (35303) | Completed with limitations | 31 of 42 planned runs (walltime) |
| AWP-ODC-OS (35274) | Completed with limitations | substitute code, functional check only |
| E2 build, unit test (4135 checks) | Completed and verified | |
| E2 J1b (35911), 13/13 runs | Completed and verified | correctness only; threshold = probe limit |
| E2 protocol self-check passed | Inferred | no failure line; counters not printed |
| "E2 on resembles Basic up to 1 MB" | Not supported | at 1 MB latency was much worse than Basic |
| E2 performance (35935, 35936) | Completed and verified | mixed in micro-benchmarks, about 6x slower on FT and IS; 2 nodes only |
| J1 (35665) | Cancelled 15:49 | redundant after J1b |
| A2 (35615), A3, A4 | Dropped | 35615 cancelled 15:49; exceeds the 4-node limit |
| 256 ranks; the paper's AWP-ODC | Blocked | cluster size; code unavailable |

## Experiments, ranked
| Rank | Experiment | Baseline | Configuration | Metric | Reps | Time | Value |
|---|---|---|---|---|---|---|---|
| 1 | Reduced J2 (script 45) | Optimal, E2 off | E2 calibrate | latency, bandwidth 1 B–4 MB | 3 | 8–12 min | answers whether E2 helps or hurts; includes off-vs-frozen regression |
| 2 | Small J3 (script 44) | Optimal, Pin-down | E2 calibrate | NPB FT, IS time, 32 ranks | 3 | 5–25 min | application effect; FT is the likely failure case |
| 3 | Full J2 (script 41) | frozen + off, 4 schemes | 4 fixed thresholds + calibrate | latency, bandwidth | 3 | 15–25 min | adds manual-threshold comparison |
| 4 | J1 (35665) | – | – | pass/fail | 1 | queued | repeats J1b |
| 5 | A2–A4 | – | 128 ranks | – | – | hours | will not get nodes in time |

**Recommended:** 1 then 2; they use disjoint node pairs (01+03, 02+04) and may run together. Running together shares the switch fabric; disclose it.

**Reused, not rerun:** A1, 35302, 35303, 34026, J1b. 35302 is 64 ranks, so it is context for J3, not its baseline.

**Lost by choosing script 45 over 41:** thresholds 64, 128 and 512 KB (so no statement about the best manual threshold); the E2-off regression for Pin-down, Explicit-ODP and Basic.

**Claim rule:** claim a difference only if the three-run min–max ranges do not overlap. Latency and bandwidth are reported separately, never combined into one "speed-up".

## After a job finishes
On the login node (copy `paper/` there first if it changed):
`sh paper/build.sh --j2 /home/student4/.pbs_route/output/odp_results/e2j2min_<ID> --j3 /home/student4/.pbs_route/output/odp_results/e2j3min_<ID>`
Table III, the Q3 paragraph and the abstract's last sentence are then generated from the raw files. Check the page count stays 2.

## Time plan (from 15:45)
| Time | Step |
|---|---|
| 15:45–15:55 | approve and submit J2 and J3 |
| 15:55–16:30 | jobs run; read the paper, check name and affiliation |
| 16:30–17:00 | verify results, rebuild PDF, fill the video's result sentences |
| 17:00–18:00 | record the video |
| 18:00–19:30 | submit; buffer |

If jobs have not finished by 17:15, submit with Table III marked pending.
