#!/usr/bin/env python3
"""ext_e2_quick.py <j2min folder|-> <j3min folder|->  - medians, min-max and % change (cluster only).
J2: each variant against e_optimal (E2 off). A change is marked * only if the min-max ranges do not overlap.
J3: opt_cal against optimal and pin."""
import os
import re
import sys
import statistics as st

V = ["f_pin", "f_optimal", "e_optimal", "e_basic", "e_opt_t256k", "e_opt_cal"]


def osu(p):
    if not os.path.exists(p):
        return {}
    return {int(a): float(b) for a, b in re.findall(r"^(\d+)\s+([0-9.]+)\s*$", open(p, errors="replace").read(), re.M)}


def pct(a, b):
    sep = min(a) > max(b) or max(a) < min(b)
    return "%+.1f%%%s" % (100 * (st.median(a) / st.median(b) - 1), "*" if sep else "")


j2, j3 = sys.argv[1], sys.argv[2]
if j2 != "-":
    for kind in ("latency", "bw"):
        d = {v: [osu("%s/%s_%s_r%d.txt" % (j2, kind, v, r)) for r in (1, 2, 3)] for v in V}
        print("\n== %s (median [min-max]; %% is against e_optimal; * ranges separate)" % kind)
        for size in (1, 4096, 16384, 32768, 65536, 131072, 262144, 524288, 1048576, 2097152, 4194304):
            ref = [t[size] for t in d["e_optimal"] if size in t]
            print("-- size %d" % size)
            for v in V:
                x = [t[size] for t in d[v] if size in t]
                if len(x) == 3 and len(ref) == 3:
                    print("   %-12s %10.2f [%.2f-%.2f] %s" % (v, st.median(x), min(x), max(x), pct(x, ref)))
                else:
                    print("   %-12s incomplete (%d runs)" % (v, len(x)))
if j3 != "-":
    for bm in ("ft", "is"):
        d = {}
        for v in ("pin", "optimal", "opt_cal"):
            xs = []
            for r in (1, 2, 3):
                p = "%s/%s_B_%s_r%d.txt" % (j3, bm, v, r)
                if os.path.exists(p):
                    t = open(p, errors="replace").read()
                    m = re.search(r"Time in seconds\s*=\s*(\S+)", t)
                    if m and re.search(r"Verification\s*=\s*SUCCESSFUL", t):
                        xs.append(float(m.group(1)))
            d[v] = xs
        print("\n== %s class B, seconds" % bm.upper())
        for v, x in d.items():
            print("   %-8s runs=%d %s" % (v, len(x), "median %.2f [%.2f-%.2f]" % (st.median(x), min(x), max(x)) if x else ""))
        if d["opt_cal"]:
            for ref in ("optimal", "pin"):
                if d[ref]:
                    print("   opt_cal vs %s: %s" % (ref, pct(d["opt_cal"], d[ref])))
