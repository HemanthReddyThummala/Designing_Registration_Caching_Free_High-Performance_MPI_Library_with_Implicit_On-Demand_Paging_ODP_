# E2 job J2 - regression and threshold sweep (prepared, NOT submitted)

## Questions
1. Does the extension build with E2 off perform like the frozen reproduction?
2. With calibration on, are latency and bandwidth better, equal or worse than paper Optimal?

## Test matrix (13 variants x latency and bandwidth x 3 repetitions = 78 runs)
| Variants | Library | Setting |
|---|---|---|
| f_pin, f_explicit, f_basic, f_optimal | frozen `mpi_work/install` | paper settings |
| e_pin, e_explicit, e_basic, e_optimal | extension `mpi_work_ext/install` | paper settings, `MV2_ODP_EXT_ADAPTIVE=off` |
| e_opt_t64k, t128k, t256k, t512k | extension | Optimal, fixed `MV2_INTER_NODE_R3_THRESHOLD`, E2 off |
| e_opt_cal | extension | Optimal, `MV2_ODP_EXT_ADAPTIVE=calibrate` |

OSU runs sweep 1 B-4 MB with the A1 iteration counts (job 35390), so the baseline comparison is like for like. Reported sizes: 64, 128, 256, 512 KB, with 1 MB as context.

**Baselines.** `f_*` runs in the same job on the same nodes and is the primary baseline. The stored A1 data (job 35390) ran on compute00+compute01 on 2026-12-09; on another pair that comparison also includes any difference between nodes and days.

## Effect of the 1 MB calibration limit
- In J1b every calibration chose 1048576 bytes, the largest size it probes. No crossover was found, so this is a limit of the probe range, not a measured optimum.
- With that threshold, all four reported sizes use the **copy path** under `calibrate`. At these sizes J2 therefore compares copy with zero-copy; it does not exercise a mixed threshold. Expect `e_opt_cal` to resemble `e_basic`; `calibrate / Basic` is in the table to check this.
- Above 1 MB the zero-copy path is used. J2 cannot show whether a threshold above 1 MB would be better.
- The calibration measures ping-pong latency with one reused buffer. The bandwidth results (many outstanding messages) are an independent test and may disagree with it.
- A gain from calibrate over paper Optimal at these sizes is a gain from choosing the copy path, which the existing MVAPICH2 setting can also choose by hand. The contribution is choosing it automatically; it is not a new protocol.

## Reading the results
A difference is claimed only if the three-repetition min-max ranges do not overlap. Three repetitions give a rough spread, not a confidence interval. Calibration runs without a measured threshold are excluded and listed.

## Run
- Script `cluster_scripts/41_ext_e2_j2_regress_sweep.pbs` (default pair compute01 + compute03). Another pair: `sh cluster_scripts/make_j2_pair.sh computeAA computeBB` on the login node, which writes to `/home/student4/BT2024105/job_scripts/`.
- Expected 15-25 minutes, walltime 45 minutes (the earlier 60-75 minute plan figure was an overestimate).
- Job stops if: wrong or shared nodes; library, patch or clean-tree check fails; data check fails; any run fails or has an incomplete table; E2 output appears with calibration off.
- Analysis (on the cluster): `python3 analysis/ext_e2_tables.py j2 <e2j2 folder> --a1 <fig11base_35390 folder> --md <out.md>`.

## Results (2026-12-10): reduced J2 = job 35935, J3 = job 35936
Both complete, all runs verified, every calibration measured (T = 1 MB). Calibrate vs Optimal (E2 off), medians of 3: latency -18..-38 % and bandwidth +20..+167 % at 16-128 KB; at 1 MB latency +66 %, bandwidth -43 %; NPB FT.B 65.62 s vs 11.14 s and IS.B 19.54 s vs 3.20 s at 32 ranks. A fixed 256 KB threshold had no 1 MB loss (micro-benchmarks only). Conclusion: E2 L1 as implemented should not be enabled.
