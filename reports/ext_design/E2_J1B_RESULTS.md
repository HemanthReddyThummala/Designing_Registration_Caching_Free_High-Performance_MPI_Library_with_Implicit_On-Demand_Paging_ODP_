# E2 L1 — J1b correctness and calibration smoke test (job 35911)

**Verdict: all 13 runs passed.** This is a correctness test. It does **not** show that E2 improves performance.

## Run identity
| Item | Value |
|---|---|
| Job | 35911 (J1b: same tests as J1, on any two eligible nodes; D-061) |
| Nodes | compute01 + compute03, 20 slots each, `place=scatter:excl`; each node listed only this job |
| Submitted / started | 2026-12-10 14:49:47 (scheduler clock); the node clock in the job log reads about 12 minutes earlier |
| Source | `ext_clone` at `b86cadf`, clean working tree |
| Frozen library md5 | `576b17f3411046ad5968bd711d72b941` (as expected) |
| Extension (B1) library md5 | `e302c5a515e8370f468da225a13a80db` |
| Patch md5 | 0001 `52edf434fa0e34ce236abfbd27ee6bea`, 0011 `4febc0e05d71e2ae78d50a140cb9cd52` |
| Cluster results | `/home/student4/.pbs_route/output/odp_results/e2j1b_35911` |
| Local copy (not committed) | `results/e2j1b_35911/` (text files; the job's script copy is readable only by the job's account) |
| PBS exit status | not available (job history is off); every run in `job_log.txt` shows `exit=0` and the log ends with `DONE` |

## Results
| Test | What it checks | Result |
|---|---|---|
| check_pin / check_basic / check_optimal | data check, three schemes | PASS, errors=0 |
| c1_off_optimal | extension off, 2 ranks | PASS, 2042 tests; no `MV2_ODP_EXT_E2` line |
| c2_cal_optimal_n2 | calibration, 2 ranks | PASS, 2042 tests; threshold 1048576 |
| c3_cal_optimal_n8 | calibration, 8 ranks (4 per node) | PASS, 8168 tests; threshold 1048576 |
| c4_cal_basic / c5_cal_pin | calibration requested for a scheme it does not apply to | PASS; "not applicable", original 4096 kept |
| c6_cal_timeout | forced timeout | PASS; fell back to 4096 (timeout) |
| c7_cal_disagree | injected disagreement between ranks | PASS, 8168 tests; all fell back to 4096 |
| s1 / s2 / s3_cal_optimal | repeated calibration with data check | PASS; threshold 1048576 each time |

## Measured during calibration (one-way median, microseconds)
| Message size | c2 copy | c2 zero-copy | c3 copy | c3 zero-copy |
|---|---|---|---|---|
| 16 KB | 13.71 | 25.51 | 14.42 | 25.15 |
| 32 KB | 18.60 | 32.07 | 18.84 | 31.47 |
| 64 KB | 27.54 | 42.20 | 27.89 | 41.31 |
| 128 KB | 45.78 | 61.27 | 46.13 | 60.44 |
| 256 KB | 81.66 | 100.61 | 82.08 | 99.72 |
| 512 KB | 162.30 | 177.50 | 163.02 | 178.58 |
| 1 MB | 293.14 | 328.48 | 334.38 | 330.57 |

Calibration added 312–322 ms to start-up in the five calibrated runs.

## How to read the threshold
- 1048576 (1 MB) is the **largest size the calibration probes**. It found no crossover: this is a limit of the probe range, not a measured optimum.
- In c3, copy was 1.2 % slower than zero-copy at 1 MB and was still chosen because of the 3 % margin.
- The calibration is a ping-pong latency test that reuses one buffer. It does not measure bandwidth or many outstanding messages, and our earlier benchmarks (final report, Sec. 6.0) found zero-copy faster at some large sizes. Whether 1 MB is a good threshold is **open** until J2.

## Evidence level
**Seen at run time:** the results table; both fallbacks; the "not applicable" path; the same threshold in all five calibrated runs.

**Inferred from the code plus the output:** the protocol self-check passed. The ZSR send counts are not printed; the library prints a failure line and falls back if a copy block issues a ZSR send or a zero-copy block above the eager limit does not. No such line appeared and the status was "measured".

**Not exercised at run time:** self-check failure, partner allocation failure, "copy never competitive" (unit test only), a hang inside a measurement block, truncated receives. "Hot path not modified" rests on the source and binary comparison (`E2_L1_BUILD_VERIFICATION.md`).

## Other observations
`Failed to dealloc pd (Device or resource busy)` appears at exit, also with the extension off and in earlier reproduction results, so calibration does not cause it.
