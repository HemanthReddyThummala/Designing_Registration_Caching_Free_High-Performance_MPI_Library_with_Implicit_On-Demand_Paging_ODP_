# Submission audit and checklist (2026-12-10, documentation review; nothing executed)

Scope: README, final report, status documents, repository structure. Method: reading and `git ls-files`/`grep` only; no project code was run.

## 1. Inconsistencies found and what was done
| # | Finding | Action |
|---|---|---|
| 1 | **No `README.md`** at the repository root: a reader had no entry point | `README.md` added (status table, Git layout, repository map, reproduce, caveats) |
| 2 | Final report header and Appendix A named A2 as job **35505, queued**; 35505 was deleted unrun and A2 is job **35615** | corrected in the report (third draft) |
| 3 | Report said patch 0001 is "about 740 lines"; the patch adds 823 lines (10 files) | corrected |
| 4 | Report Sec. 3.3 said pf4 "was implemented on `master`"; after the freeze it is only in tag `pf4-snapshot-2026-12-08` | reworded |
| 5 | Report had no plain-language overview, glossary, method summary, extension section or pending register | added (Sec. 0, 11, 12) |
| 6 | `mpi/build_mvapich2.sh` applies *every* patch in `mpi/patches/`; this was only a note | now safe (only patch 0001 remains); noted in Appendix B; extension uses a separate script |
| 7 | Job scripts contain site-specific absolute paths (`/home/student4/BT2024105`, `compute00–06`, qsub wrapper) | stated in the README; they are part of the provenance, not changed |
| 8 | `results/` (23 MB, 25 folders) is not in Git by design; the analysis scripts and the manifest cannot be re-run from the repository alone | **decision needed:** hand in `results/` as a separate archive (the manifest `RESULTS_MANIFEST.sha256` lets a reader verify it), or state that raw data is available on request |
| 9 | The paper PDF is committed (1 MB) | acceptable as the task document; remove it if the course forbids redistributing the paper |
| 10 | Numbered scripts 24–27, 24b/25b etc. are superseded but still present | marked in their headers and in the plans; README says so |
| 11 | `analysis/csv`, `analysis/figures`, `third_party/`, build output are git-ignored | intentional (rebuilt by scripts) |
| 12 | Status documents (PROJECT_STATE, PROGRESS_LOG, DECISIONS, CHATGPT_HANDOVER) live on both branches; the extension branch carries the extension entries (D-058, D-059, …), `master` carries the freeze entries | keep both updated; at submission, say which branch is the deliverable |

## 2. Claims that need qualification or evidence
| Claim | Qualification |
|---|---|
| "Reproduced" for the four-scheme design | The Optimal protocol is **our reconstruction** from the paper's text; the authors' code is unavailable |
| "Optimal ≈ Pin-down with named variants" | Diagnostic variants (`pf0`, `pf3`, `rnr1`, `mpl`, `mma`), **not** the paper's settings; with them a residual 1.12–1.20× at 16–64 KB is **unexplained** |
| Cause of the Optimal gap (blocking prefetch, OS invalidations) | Measured on our platform (jobs 35262, 35368); the driver-side cause of the blocking is open (D-039) |
| Explicit-ODP pinned memory | Differs from the paper; explained by MVAPICH2 2.3.7's pre-allocated pools, but the paper's SC16 design cannot be inspected |
| "Applications run correctly" | At **64** ranks (verified); 128 ranks **PENDING**; AWP-ODC is a substitute used as a functional check only |
| Provenance | Only job 35390 has a recorded library checksum; earlier jobs are attributed by output fingerprints (`PROVENANCE_AUDIT.md`) |
| Basic's large-message numbers | bimodal between repetitions; n = 3 cannot characterise it |
| Extension E2 | implemented and built; **no runtime result yet**, so no performance or correctness-on-cluster claim; target is experimental, not a guarantee |
| Slides and report wording | never write "128-rank results confirm …" or "E2 improves …" until A2–A4 / J2–J3 exist |

## 3. Final submission checklist
**Content**
- [ ] A2 / A3 / A4 either finished and added as labelled post-freeze results, or reported as **not run** in the report, README and slides
- [ ] E2 J1 (correctness) result added or stated pending; J2/J3 likewise; no improvement claimed without non-overlapping measured ranges
- [ ] Report Sec. 1, 1b, 8, 10, 11, 12 re-read after the last result is added; every PENDING marker either replaced by data or kept
- [ ] `PROVENANCE_AUDIT.md` and the manifest regenerated for post-freeze results (`RESULTS_MANIFEST_POSTFREEZE.sha256`; the tagged manifest is never rewritten)
- [ ] Presentation figures only from real data (`reports/figures_*`), none invented
**Repository**
- [ ] `README.md` present on the branch handed in; branch chosen and named in the hand-in text (extension branch contains everything; `master` is the reproduction)
- [ ] Tags `reproduction-baseline-v1` and `pf4-snapshot-2026-12-08` pushed (done); no history rewritten
- [ ] No secrets, no raw `results/`, no unsanitised `system_audit_output.txt` committed (checked: only the sanitised file is tracked)
- [ ] `git log` author is the student; no co-author trailers (checked for every commit in this session)
- [ ] The four status documents consistent with the report
**Reproducibility**
- [ ] Build instructions tested by the actual build (done: B0 rebuilt the validated source on the cluster; patched sources identical to the frozen build)
- [ ] Raw results archive handed in with the manifest (decision #8)
- [ ] Cluster-specific paths explained (README)
**Oral evaluation**
- [ ] Slides in `reports/PRESENTATION.md` converted to the course format; speaker notes rehearsed; PENDING rows visible on the slides
- [ ] Be ready to answer: why Optimal is slower here; what is ours vs the paper's vs MVAPICH2's; why 128 ranks are pending; what E2 does and does not claim

## 4. Time ledger note
This audit and the documentation polish are part of the 12–14 h budget (see `PROGRESS_LOG.md`).
