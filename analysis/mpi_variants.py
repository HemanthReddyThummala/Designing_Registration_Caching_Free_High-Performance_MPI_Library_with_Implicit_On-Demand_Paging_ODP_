#!/usr/bin/env python3
"""
mpi_variants.py - compare any set of MPI-level variants of one job (job 09 style).

    python analysis/mpi_variants.py results/<folder> [baseline_variant]

Variants are found from file names latency_<variant>_r<k>.txt. Prints markdown:
latency and bandwidth (mean of reps) with ratio to the baseline (default: the
first variant starting with 'pin'), first-iteration medians, 64-buffer results
and the node-wide ODP counters (MV2_ODP_STATS node_*; max of the two nodes) of
each variant's latency_r1 and firstiter runs. Writes analysis/csv/<folder>_*.csv.
"""
import csv, glob, os, re, statistics as st, sys
from collections import defaultdict

d = sys.argv[1]
name = os.path.basename(os.path.normpath(d))
CSV = os.path.join(os.path.dirname(os.path.abspath(__file__)), "csv")
os.makedirs(CSV, exist_ok=True)
variants = []
for f in sorted(glob.glob(os.path.join(d, "latency_*_r1.txt"))):
    variants.append(re.match(r"latency_(.+)_r1\.txt", os.path.basename(f)).group(1))
order = {"pin": 0, "explicit": 1, "basic": 2, "optimal": 3}
variants.sort(key=lambda v: (order.get(v.split("_")[0], 9), v))
base = sys.argv[2] if len(sys.argv) > 2 else next(v for v in variants if v.startswith("pin"))

def osu(p):
    out = {}
    for line in open(p, errors="replace"):
        m = re.match(r"^(\d+)\s+([\d.]+)\s*$", line)
        if m: out[int(m.group(1))] = float(m.group(2))
    return out

def table(kind):
    t = defaultdict(lambda: defaultdict(list))
    for v in variants:
        for f in glob.glob(os.path.join(d, f"{kind}_{v}_r*.txt")):
            for s, x in osu(f).items(): t[v][s].append(x)
    with open(os.path.join(CSV, f"{name}_{kind}.csv"), "w", newline="") as fh:
        w = csv.writer(fh); w.writerow(["variant", "size", "mean", "min", "max", "reps"])
        for v in t:
            for s in sorted(t[v]): w.writerow([v, s, f"{st.mean(t[v][s]):.3f}", min(t[v][s]), max(t[v][s]), len(t[v][s])])
    return t

def stats(p):
    rows = []
    if not os.path.exists(p): return rows
    for line in open(p, errors="replace"):
        if line.startswith("MV2_ODP_STATS"):
            rows.append(dict(kv.split("=", 1) for kv in line.split()[1:] if "=" in kv))
    return rows

lat, bw = table("latency"), table("bw")
sizes = [8192, 16384, 32768, 65536, 131072, 262144, 524288, 1048576, 2097152, 4194304]
for kind, t, fmt in (("latency (us)", lat, "{:.1f}"), ("bandwidth (MB/s)", bw, "{:.0f}")):
    print(f"\n### {kind}, mean of reps; (ratio to {base})")
    print("| variant | " + " | ".join(f"{s >> 10}K" for s in sizes) + " |")
    print("|---" * (len(sizes) + 1) + "|")
    for v in variants:
        cells = []
        for s in sizes:
            if s in t[v] and s in t[base]:
                m = st.mean(t[v][s]); r = m / st.mean(t[base][s])
                cells.append(fmt.format(m) + f" ({r:.2f})")
            else: cells.append("-")
        print(f"| {v} | " + " | ".join(cells) + " |")

print("\n### first iteration / steady (median us) and 64-buffer round robin (us)")
for v in variants:
    p = os.path.join(d, f"firstiter_{v}.txt")
    if not os.path.exists(p): continue
    fi = defaultdict(lambda: ([], [])); mb = {}
    for line in open(p, errors="replace"):
        m = re.match(r"FIRST size=(\d+) round=\d+ first_us=([\d.]+) steady_us=([\d.]+)", line)
        if m: fi[int(m.group(1))][0].append(float(m.group(2))); fi[int(m.group(1))][1].append(float(m.group(3)))
        m = re.match(r"MULTIBUF size=(\d+) nbuf=\d+ avg_us=([\d.]+)", line)
        if m: mb[int(m.group(1))] = float(m.group(2))
    print(f"- {v}: first/steady " + ", ".join(f"{s >> 10}K {st.median(fi[s][0]):.0f}/{st.median(fi[s][1]):.0f}"
          for s in (65536, 1048576, 4194304) if s in fi) + " | 64buf " + ", ".join(f"{s >> 10}K {mb[s]:.0f}" for s in sorted(mb)))

keys = ["num_page_faults", "num_page_fault_pages", "num_invalidations", "num_invalidation_pages",
        "num_prefetches_handled", "num_prefetch_pages", "invalidations_faults_contentions"]
print("\n### node ODP counters (max of 2 nodes) per run")
print("| variant | run | " + " | ".join(keys) + " | other hw counters |")
print("|---" * (len(keys) + 3) + "|")
with open(os.path.join(CSV, f"{name}_counters.csv"), "w", newline="") as fh:
    w = csv.writer(fh); w.writerow(["variant", "run"] + keys + ["other"])
    for v in variants:
        for run in ("latency_%s_r1" % v, "bw_%s_r1" % v, "firstiter_%s" % v):
            rows = stats(os.path.join(d, run + ".txt"))
            if not rows: continue
            vals = [max(int(r.get("node_" + k, 0)) for r in rows) for k in keys]
            other = sorted({k[5:] + "=" + r[k] for r in rows for k in r if k.startswith("node_") and k[5:] not in keys})
            w.writerow([v, run.split("_")[0]] + vals + [";".join(other)])
            print(f"| {v} | {run.split('_')[0]} | " + " | ".join(map(str, vals)) + " | " + " ".join(other)[:80] + " |")
