#!/usr/bin/env python3
"""provenance_audit.py - read-only counts over the raw result folders (D-050).

Usage: python analysis/provenance_audit.py [results_dir]
For every folder it counts, from the raw files only (nothing is modified):
  runs      files that contain an application / benchmark result
  verified  NPB 'Verification = SUCCESSFUL'; Graph500 harmonic_mean_TEPS without
            'Validation failed'/'No results printed'; mpi_odp_check 'errors=0 PASS'
  failed    files with an explicit failure marker
  nonzero   'exit=N' lines with N != 0 in the job log
  md5       whether libmpi's md5 is recorded in the folder (provenance.txt)
The output is the basis of reports/PROVENANCE_AUDIT.md; the per-job report and
script columns there are filled in by hand from PROGRESS_LOG.md / the handover.
"""
import glob, os, re, sys

root = sys.argv[1] if len(sys.argv) > 1 else "results"
rows = []
for d in sorted(glob.glob(os.path.join(root, "*"))):
    if not os.path.isdir(d):
        continue
    files = [f for f in glob.glob(os.path.join(d, "*.txt")) if not f.endswith(("job_log.txt", "pbs_job_output.txt", "provenance.txt", "variants.txt", "hydra_info.txt", "analysis_fig11_baseline.md"))]
    npb = g5 = chk = bad = 0
    ok = {"npb": 0, "g500": 0, "chk": 0}
    for f in files:
        t = open(f, errors="replace").read()
        if "Time in seconds" in t or "Verification    =" in t:
            npb += 1
            if re.search(r"Verification *= *SUCCESSFUL", t):
                ok["npb"] += 1
            else:
                bad += 1
        elif "harmonic_mean_TEPS" in t or "Validation failed" in t or "No results printed" in t:
            g5 += 1
            if "harmonic_mean_TEPS" in t and not re.search(r"Validation failed|No results printed", t):
                ok["g500"] += 1
            else:
                bad += 1
        if "MPI_ODP_CHECK errors" in t:
            chk += 1
            if "MPI_ODP_CHECK errors=0 PASS" in t:
                ok["chk"] += 1
            else:
                bad += 1
    nonzero = 0
    jl = os.path.join(d, "job_log.txt")
    if os.path.exists(jl):
        for ln in open(jl, errors="replace"):
            m = re.search(r"(?<![\w])exit=(\d+)", ln)   # not vmpin_kb_exit=...
            if m and m.group(1) != "0":
                nonzero += 1
    md5 = "-"
    pv = os.path.join(d, "provenance.txt")
    if os.path.exists(pv):
        m = re.search(r"libmpi md5: ([0-9a-f]{32})", open(pv, errors="replace").read())
        md5 = m.group(1)[:8] + "…" if m else "none"
    rows.append((os.path.basename(d), len(os.listdir(d)), f"{ok['npb']}/{npb}", f"{ok['g500']}/{g5}", f"{ok['chk']}/{chk}", bad, nonzero, md5))
print("| folder | files | NPB verified/runs | Graph500 validated/runs | data checks PASS/total | failed markers | exit!=0 lines | libmpi md5 recorded |")
print("|---|---|---|---|---|---|---|---|")
for r in rows:
    print("| " + " | ".join(str(x) for x in r) + " |")
