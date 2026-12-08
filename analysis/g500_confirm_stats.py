#!/usr/bin/env python3
"""Job 30 (Graph500 no-prefetch confirmation): per-repetition statistics.

    python -X utf8 analysis/g500_confirm_stats.py results/g500conf_<JOBID> [--variants a,b,c] [--expect-gate]

A run is ACCEPTED only if all of these hold:
  - its line in job_log.txt says exit=0 and verification=SUCCESSFUL
    (Graph500's own validation of every BFS tree; set by lib_npb_run.sh);
  - the run file has "bfs  mean_time" and no "Validation failed" / "No results printed";
  - it has exactly 64 MV2_ODP_STATS lines (one per rank), 16 on each of
    compute00-03 and none on any other host;
  - the mode matches the variant: "pin*" runs have mode=pin; the no-prefetch
    variant has zsr=1 and zsr_pf_mode=0 on all 64 ranks.
With --expect-gate the results are only accepted if gate.txt shows a passed
placement gate (16 ranks on each of compute00-03) and a passed MPI start-up
gate. Without it (older jobs, which had no gate) the check is skipped and
this is stated in the output.

Printed per SCALE:
  - the three individual BFS mean times, mean, sample SD (n-1), min-max;
  - paired ratios per repetition (variant run / reference run of the SAME
    repetition), their mean, and the ratio of means;
  - the unchanged decision rule: the variant is "at Pin-down level" against a
    reference only if its mean lies inside that reference's min-max range at
    BOTH SCALEs, and only if all 3 repetitions of every variant were accepted.
Writes analysis/csv/<folder>_stats.csv.
"""
import csv
import os
import re
import statistics as st
import sys

args = [a for a in sys.argv[1:] if not a.startswith("--")]
d = args[0].rstrip("/\\")
name = os.path.basename(d)
VARS = ["pin", "pin_rnr1_mpl_mma", "optimal_pf0_rnr1_mpl_mma"]
if "--variants" in sys.argv:
    VARS = sys.argv[sys.argv.index("--variants") + 1].split(",")
    args = [a for a in args if a != ",".join(VARS)]
EXPECT_GATE = "--expect-gate" in sys.argv
NODES = ["compute00", "compute01", "compute02", "compute03"]
NP, PER_NODE, REPS, SCALES = 64, 16, 3, [22, 24]
REF, VAR = VARS[0], VARS[-1]
REFS = VARS[:-1]

# --- gate ------------------------------------------------------------------
gate_ok, gate_note = True, "gate not checked (job had no gate; --expect-gate not given)"
if EXPECT_GATE:
    g = os.path.join(d, "gate.txt")
    txt = open(g, errors="replace").read() if os.path.exists(g) else ""
    exp = " ".join("%s:%d" % (n, PER_NODE) for n in NODES)
    place = re.search(r"gate hostname: rc=0 got=\[%s\] expected=\[%s\]" % (re.escape(exp), re.escape(exp)), txt)
    start = re.search(r"gate osu_init \(Pin-down, %d ranks\): rc=0" % NP, txt)
    gate_ok = bool(place and start)
    gate_note = "gate: placement %s, MPI start-up %s" % ("PASS" if place else "FAIL/missing",
                                                          "PASS" if start else "FAIL/missing")

# --- job_log: exit status and validation per run tag ------------------------
status = {}
jl = os.path.join(d, "job_log.txt")
if os.path.exists(jl):
    tag = None
    for line in open(jl, errors="replace"):
        m = re.match(r"^\[[\d:]+\] (\S+)", line)
        if m:
            tag = m.group(1)
            continue
        m = re.search(r"exit=(\S+) .*verification=(\S+)", line)
        if m and tag:
            status[tag] = (m.group(1), m.group(2))


def run(scale, var, rep):
    tag = "g500_s%d_e16_%s_r%d" % (scale, var, rep)
    f = os.path.join(d, tag + ".txt")
    if not os.path.exists(f):
        return None, "missing"
    t = open(f, errors="replace").read()
    why = []
    ex, ver = status.get(tag, ("?", "?"))
    if ex != "0":
        why.append("exit=" + ex)
    if ver != "SUCCESSFUL":
        why.append("verification=" + ver)
    m = re.search(r"bfs  mean_time:\s+([\d.eE+-]+)", t)
    if not m or re.search(r"Validation failed|No results printed", t):
        why.append("no validated result")
    stats = [l for l in t.splitlines() if l.startswith("MV2_ODP_STATS")]
    hosts = {}
    for l in stats:
        h = re.search(r"host=([a-z0-9]+)", l)
        hosts[h.group(1) if h else "?"] = hosts.get(h.group(1) if h else "?", 0) + 1
    if len(stats) != NP or hosts != {n: PER_NODE for n in NODES}:
        why.append("placement %s" % sorted(hosts.items()))
    if var.startswith("pin"):
        if sum("mode=pin " in l for l in stats) != NP:
            why.append("mode not pin on all ranks")
    elif "pf0" in var:
        if sum(" zsr=1 " in l and " zsr_pf_mode=0 " in l for l in stats) != NP:
            why.append("not zsr=1/zsr_pf_mode=0 on all ranks")
    if why:
        return None, "; ".join(why)
    return float(m.group(1)), "ok"


def f3(x):
    return "—" if x is None else "%.3f" % x


print("# %s: Graph500 confirmation statistics\n" % name)
print("- %s" % gate_note)
print("- accepted run = exit 0, Graph500 validation SUCCESSFUL, 64 ranks = 16 on each of compute00-03, mode as expected")
print("- SD = sample standard deviation (n-1); with n = 3 it is a rough spread indicator only\n")

rows, verdict, complete = [], {r: [] for r in REFS}, True
for s in SCALES:
    data, notes = {}, []
    for v in VARS:
        data[v] = []
        for k in range(1, REPS + 1):
            val, why = run(s, v, k)
            data[v].append(val)
            if val is None:
                notes.append("SCALE %d %s r%d rejected: %s" % (s, v, k, why))
    print("## SCALE %d\n" % s)
    print("| variant | r1 | r2 | r3 | mean | SD | min–max | accepted |")
    print("|---|---|---|---|---|---|---|---|")
    summ = {}
    for v in VARS:
        ok = [x for x in data[v] if x is not None]
        mean = st.mean(ok) if ok else None
        sd = st.stdev(ok) if len(ok) >= 2 else None
        summ[v] = (mean, sd, min(ok) if ok else None, max(ok) if ok else None, len(ok))
        if len(ok) < REPS:
            complete = False
        print("| %s | %s | %s | %s | %s | %s | %s–%s | %d/%d |" % (
            v, *[f3(x) for x in data[v]], f3(mean), f3(sd), f3(summ[v][2]), f3(summ[v][3]), len(ok), REPS))
        rows.append([s, v] + data[v] + [mean, sd, summ[v][2], summ[v][3], len(ok)])
    print("\n**Paired ratios (same repetition):**\n")
    pairs = [(VAR, r) for r in REFS] + ([(REFS[1], REFS[0])] if len(REFS) > 1 else [])
    print("| ratio | r1 | r2 | r3 | mean of paired | ratio of means |")
    print("|---|---|---|---|---|---|")
    for a, b in pairs:
        pr = [(x / y if x is not None and y is not None else None) for x, y in zip(data[a], data[b])]
        okp = [x for x in pr if x is not None]
        rom = summ[a][0] / summ[b][0] if summ[a][0] and summ[b][0] else None
        print("| %s / %s | %s | %s | %s | %s | %s |" % (a, b, *[f3(x) for x in pr],
                                                       f3(st.mean(okp)) if okp else "—", f3(rom)))
        rows.append([s, "ratio %s/%s" % (a, b)] + pr + [st.mean(okp) if okp else None, None, None, None, len(okp)])
    print()
    for r in REFS:
        m, lo, hi = summ[VAR][0], summ[r][2], summ[r][3]
        if m is None or lo is None:
            pos = "n/a"
        else:
            pos = "inside" if lo <= m <= hi else ("BELOW (faster than every reference run)" if m < lo
                                                  else "ABOVE (slower than every reference run)")
        verdict[r].append((s, pos))
        print("- decision rule vs `%s`: variant mean %s is %s range %s–%s" % (r, f3(m), pos, f3(lo), f3(hi)))
    for n in notes:
        print("- " + n)
    print()

print("## Decision (rule unchanged: inside the reference's min–max at both SCALEs)\n")
if not gate_ok:
    print("- **NOT ACCEPTED: start-up/placement gate not passed.** No conclusion is drawn.")
elif not complete:
    print("- **INCOMPLETE:** not all 3 repetitions of every variant were accepted; ratios are reported as measured, no 'at Pin-down level' claim.")
else:
    for r in REFS:
        if all(p == "inside" for _, p in verdict[r]):
            print("- vs `%s`: **at Pin-down level** (inside the range at both SCALEs)" % r)
        else:
            print("- vs `%s`: **not** 'at Pin-down level' by the rule (%s); the measured ratios above are reported as they are"
                  % (r, ", ".join("SCALE %d %s" % (s, p.split(" (")[0].lower()) for s, p in verdict[r])))

os.makedirs(os.path.join(os.path.dirname(os.path.abspath(__file__)), "csv"), exist_ok=True)
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "csv", name + "_stats.csv")
with open(out, "w", newline="") as fh:
    w = csv.writer(fh)
    w.writerow(["scale", "variant_or_ratio", "r1", "r2", "r3", "mean", "sd", "min", "max", "n"])
    w.writerows(rows)
print("\ncsv:", out)
