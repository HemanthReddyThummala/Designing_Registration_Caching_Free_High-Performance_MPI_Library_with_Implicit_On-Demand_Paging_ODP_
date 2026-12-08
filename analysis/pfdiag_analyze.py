#!/usr/bin/env python3
"""Summarise job 31 (prefetch_diag) per caller CPU, key kind, buffer state and size.

    python -X utf8 analysis/pfdiag_analyze.py results/pfdiag_<JOBID>

Per group: number of calls, failed calls, median and max of wall_us, cpu_us,
wait_us, median of cpu_us/wall_us, mean involuntary/voluntary context switches
per call, the share of calls with >= 1 involuntary switch, CPU changes, and the
median increase of num_prefetch_pages at return / +1 ms / +10 ms.
"""
import csv
import glob
import os
import statistics as st
import sys

d = sys.argv[1]
print("| CPU | key | state | size | calls | rc!=0 | wall µs med (max) | cpu µs med (max) | wait µs med (max) | cpu/wall med | nivcsw/call | calls with nivcsw≥1 | nvcsw/call | CPU changed | pages at return / +1 ms / +10 ms (median) |")
print("|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|")
for f in sorted(glob.glob(os.path.join(d, "prefetch_diag_cpu*.txt"))):
    groups = {}
    for row in csv.reader(open(f, errors="replace")):
        if not row or row[0] != "CALL":
            continue
        kind, state, size = row[1], row[2], int(row[3])
        rc = int(row[5])
        wall, cpu, wait = float(row[6]), float(row[7]), float(row[8])
        niv, nv, c0, c1 = int(row[9]), int(row[10]), int(row[11]), int(row[12])
        pr, p1, p10, bound = int(row[13]), int(row[14]), int(row[15]), int(row[16])
        groups.setdefault((bound, kind, state, size), []).append((rc, wall, cpu, wait, niv, nv, c0 != c1, pr, p1, p10))
    order = {"explicit": 0, "implicit": 1}
    for (bound, kind, state, size), g in sorted(groups.items(), key=lambda kv: (kv[0][0], order[kv[0][1]], kv[0][2] != "fresh", kv[0][3])):
        col = list(zip(*g))
        n = len(g)
        med = lambda i: st.median(col[i])
        ratio = st.median([c / w if w > 0 else 0 for w, c in zip(col[1], col[2])])
        sz = "%d K" % (size // 1024) if size < 1 << 20 else "%d M" % (size >> 20)
        print("| %d | %s | %s | %s | %d | %d | %.1f (%.1f) | %.1f (%.1f) | %.1f (%.1f) | %.2f | %.2f | %d/%d | %.2f | %d | %d / %d / %d |" % (
            bound, kind, state, sz, n, sum(1 for x in col[0] if x), med(1), max(col[1]), med(2), max(col[2]),
            med(3), max(col[3]), ratio, sum(col[4]) / n, sum(1 for x in col[4] if x >= 1), n, sum(col[5]) / n,
            sum(col[6]), med(7), med(8), med(9)))
