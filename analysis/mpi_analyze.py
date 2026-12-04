#!/usr/bin/env python3
"""
mpi_analyze.py - tables and figures for the MPI-level job 08 (ODP-patched MVAPICH2).

    python analysis/mpi_analyze.py results/mpiexp_<JOBID>

Reads latency_<v>_r<k>.txt, bw_<v>_r<k>.txt (OSU), firstiter_<v>.txt,
check_<v>.txt and the MV2_ODP_STATS lines in all of them.
Writes:
  analysis/csv/mpi_latency.csv, mpi_bw.csv      mean/min/max over repetitions
  analysis/csv/mpi_firstiter.csv, mpi_multibuf.csv, mpi_stats.csv
  analysis/figures/mpi_latency.png              paper Fig. 11a style
  analysis/figures/mpi_bw.png                   paper Fig. 11b style
  analysis/figures/mpi_ratio.png                latency / Pin-down of the same job
  analysis/figures/mpi_firstiter.png            first vs steady iteration (Fig. 6 style)
  analysis/figures/mpi_pinned.png               peak pinned memory per process (Fig. 13 style)
and prints a markdown summary to stdout. Only measured values are used.
"""
import csv
import glob
import os
import re
import statistics as st
import sys
from collections import defaultdict

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__))
CSV = os.path.join(HERE, "csv")
FIG = os.path.join(HERE, "figures")
os.makedirs(CSV, exist_ok=True)
os.makedirs(FIG, exist_ok=True)

VARIANTS = ["pin", "explicit", "explicit_nopf", "basic", "optimal", "optimal_nopf"]
LABEL = {"pin": "Pin-down", "explicit": "Explicit-ODP", "explicit_nopf": "Explicit-ODP (no prefetch)",
         "basic": "Implicit-ODP-Basic", "optimal": "Implicit-ODP-Optimal",
         "optimal_nopf": "Implicit-ODP-Optimal (no prefetch)"}
STYLE = {"pin": ("#1f77b4", "-"), "explicit": ("#2ca02c", "-"), "explicit_nopf": ("#2ca02c", ":"),
         "basic": ("#d62728", "-"), "optimal": ("#9467bd", "-"), "optimal_nopf": ("#9467bd", ":")}


def osu(path):
    out = {}
    for line in open(path, errors="replace"):
        m = re.match(r"^(\d+)\s+([\d.]+)\s*$", line)
        if m:
            out[int(m.group(1))] = float(m.group(2))
    return out


def stats_lines(path):
    res = []
    for line in open(path, errors="replace"):
        if line.startswith("MV2_ODP_STATS"):
            res.append(dict(kv.split("=", 1) for kv in line.split()[1:] if "=" in kv))
    return res


def osu_table(d, kind):
    table = defaultdict(lambda: defaultdict(list))   # v -> size -> [rep values]
    for v in VARIANTS:
        for f in sorted(glob.glob(os.path.join(d, f"{kind}_{v}_r*.txt"))):
            for s, val in osu(f).items():
                table[v][s].append(val)
    with open(os.path.join(CSV, f"mpi_{kind}.csv"), "w", newline="") as fh:
        w = csv.writer(fh)
        w.writerow(["variant", "size", "mean", "min", "max", "reps"])
        for v in table:
            for s in sorted(table[v]):
                x = table[v][s]
                w.writerow([v, s, f"{st.mean(x):.3f}", min(x), max(x), len(x)])
    return table


def main(d):
    lat = osu_table(d, "latency")
    bw = osu_table(d, "bw")

    first = defaultdict(lambda: defaultdict(lambda: ([], [])))
    multi = defaultdict(dict)
    for v in VARIANTS:
        p = os.path.join(d, f"firstiter_{v}.txt")
        if not os.path.exists(p):
            continue
        for line in open(p, errors="replace"):
            m = re.match(r"FIRST size=(\d+) round=\d+ first_us=([\d.]+) steady_us=([\d.]+)", line)
            if m:
                first[v][int(m.group(1))][0].append(float(m.group(2)))
                first[v][int(m.group(1))][1].append(float(m.group(3)))
            m = re.match(r"MULTIBUF size=(\d+) nbuf=(\d+) avg_us=([\d.]+)", line)
            if m:
                multi[v][int(m.group(1))] = float(m.group(3))
    with open(os.path.join(CSV, "mpi_firstiter.csv"), "w", newline="") as fh:
        w = csv.writer(fh)
        w.writerow(["variant", "size", "first_median_us", "steady_median_us", "rounds"])
        for v in first:
            for s in sorted(first[v]):
                a, b = first[v][s]
                w.writerow([v, s, f"{st.median(a):.2f}", f"{st.median(b):.2f}", len(a)])
    with open(os.path.join(CSV, "mpi_multibuf.csv"), "w", newline="") as fh:
        w = csv.writer(fh)
        w.writerow(["variant", "size", "nbuf64_avg_us"])
        for v in multi:
            for s in sorted(multi[v]):
                w.writerow([v, s, multi[v][s]])

    # registration / pinning counters: max over processes, per run type
    stat = {}
    for v in VARIANTS:
        for kind in ("check", "latency", "firstiter"):
            files = glob.glob(os.path.join(d, f"{kind}_{v}.txt")) + glob.glob(os.path.join(d, f"{kind}_{v}_r1.txt"))
            for f in files:
                sl = stats_lines(f)
                if sl:
                    stat[(v, kind)] = {k: max(int(s.get(k, 0)) for s in sl) for k in
                                       ("register_memory_calls", "real_registrations", "dreg_cache_hits",
                                        "dreg_cache_misses", "dreg_bypassed", "prefetches",
                                        "pinned_bytes_peak", "vmpin_kb_peak", "zsr_sends", "zsr_recvs_done")}
    keys = ["register_memory_calls", "real_registrations", "dreg_cache_hits", "dreg_cache_misses",
            "dreg_bypassed", "prefetches", "pinned_bytes_peak", "vmpin_kb_peak", "zsr_sends", "zsr_recvs_done"]
    with open(os.path.join(CSV, "mpi_stats.csv"), "w", newline="") as fh:
        w = csv.writer(fh)
        w.writerow(["variant", "run"] + keys)
        for (v, kind), s in stat.items():
            w.writerow([v, kind] + [s[k] for k in keys])

    # ---- figures
    for kind, table, ylab, fname in (("latency", lat, "one-way latency (us)", "mpi_latency.png"),
                                     ("bw", bw, "bandwidth (MB/s)", "mpi_bw.png")):
        fig, axes = plt.subplots(1, 2, figsize=(11, 4))
        for ax, (lo, hi) in zip(axes, ((1, 8192), (16384, 4 << 20))):
            for v in VARIANTS:
                if v not in table:
                    continue
                xs = [s for s in sorted(table[v]) if lo <= s <= hi]
                c, ls = STYLE[v]
                ax.plot(xs, [st.mean(table[v][s]) for s in xs], ls, color=c, marker=".", label=LABEL[v])
            ax.set_xscale("log", base=2)
            if kind == "latency" and lo > 1:
                ax.set_yscale("log")
            ax.set_xlabel("message size (bytes)")
            ax.set_ylabel(ylab)
            ax.grid(alpha=.3)
        axes[0].legend(fontsize=7)
        fig.suptitle(f"MPI-level {kind} (ODP-patched MVAPICH2 2.3.7, 2 nodes, mean of 3 runs)")
        fig.tight_layout()
        fig.savefig(os.path.join(FIG, fname), dpi=130)
        plt.close(fig)

    if "pin" in lat:
        fig, ax = plt.subplots(figsize=(7, 4))
        for v in VARIANTS:
            if v == "pin" or v not in lat:
                continue
            xs = [s for s in sorted(lat[v]) if s in lat["pin"] and s >= 2]
            c, ls = STYLE[v]
            ax.plot(xs, [st.mean(lat[v][s]) / st.mean(lat["pin"][s]) for s in xs], ls, color=c, marker=".", label=LABEL[v])
        ax.axhline(1, color="k", lw=.8)
        ax.set_xscale("log", base=2)
        ax.set_xlabel("message size (bytes)")
        ax.set_ylabel("latency / Pin-down latency")
        ax.legend(fontsize=7)
        ax.grid(alpha=.3)
        fig.tight_layout()
        fig.savefig(os.path.join(FIG, "mpi_ratio.png"), dpi=130)
        plt.close(fig)

    if first:
        fig, ax = plt.subplots(figsize=(7, 4))
        for v in VARIANTS:
            if v not in first:
                continue
            xs = sorted(first[v])
            c, ls = STYLE[v]
            ax.plot(xs, [st.median(first[v][s][0]) / st.median(first[v][s][1]) for s in xs], ls, color=c,
                    marker=".", label=LABEL[v])
        ax.set_xscale("log", base=2)
        ax.set_yscale("log")
        ax.set_xlabel("message size (bytes)")
        ax.set_ylabel("first-iteration / steady latency (median)")
        ax.legend(fontsize=7)
        ax.grid(alpha=.3)
        fig.tight_layout()
        fig.savefig(os.path.join(FIG, "mpi_firstiter.png"), dpi=130)
        plt.close(fig)

    pv = [v for v in VARIANTS if (v, "firstiter") in stat]
    if pv:
        fig, ax = plt.subplots(figsize=(7, 4))
        ax.bar([LABEL[v].replace(" (", "\n(") for v in pv],
               [stat[(v, "firstiter")]["pinned_bytes_peak"] / 2**20 for v in pv],
               color=[STYLE[v][0] for v in pv])
        ax.set_ylabel("peak MPI-pinned memory per process (MB)")
        ax.set_title("pinned memory during mpi_first_iter (fresh + 64 buffers)")
        plt.setp(ax.get_xticklabels(), fontsize=7)
        fig.tight_layout()
        fig.savefig(os.path.join(FIG, "mpi_pinned.png"), dpi=130)
        plt.close(fig)

    # ---- markdown summary
    sel = [1, 8, 1024, 8192, 16384, 65536, 262144, 1048576, 4194304]
    print("## latency (us, mean of reps)  |  ratio to Pin-down")
    print("| size | " + " | ".join(LABEL[v] for v in VARIANTS if v in lat) + " |")
    print("|---" * (1 + len(lat)) + "|")
    for s in sel:
        cells = []
        for v in VARIANTS:
            if v in lat and s in lat[v]:
                m = st.mean(lat[v][s])
                r = m / st.mean(lat["pin"][s]) if "pin" in lat and s in lat["pin"] else float("nan")
                cells.append(f"{m:.2f} ({r:.2f}x)")
        print(f"| {s} | " + " | ".join(cells) + " |")
    print("\n## bandwidth (MB/s, mean of reps)")
    print("| size | " + " | ".join(LABEL[v] for v in VARIANTS if v in bw) + " |")
    print("|---" * (1 + len(bw)) + "|")
    for s in sel:
        print(f"| {s} | " + " | ".join(f"{st.mean(bw[v][s]):.0f}" for v in VARIANTS if v in bw and s in bw[v]) + " |")
    print("\n## first iteration vs steady (median us)")
    for v in first:
        print(f"- {LABEL[v]}: " + ", ".join(
            f"{s >> 10}K {st.median(first[v][s][0]):.0f}/{st.median(first[v][s][1]):.0f}"
            for s in sorted(first[v]) if s in (4096, 65536, 1048576, 4194304)))
    print("\n## 64-buffer round robin (avg one-way us)")
    for v in multi:
        print(f"- {LABEL[v]}: " + ", ".join(f"{s >> 10}K {multi[v][s]:.1f}" for s in sorted(multi[v])))
    print("\n## counters (max over the 2 processes)")
    print("| variant | run | " + " | ".join(keys) + " |")
    print("|---" * (2 + len(keys)) + "|")
    for (v, kind), s in stat.items():
        print(f"| {v} | {kind} | " + " | ".join(str(s[k]) for k in keys) + " |")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
