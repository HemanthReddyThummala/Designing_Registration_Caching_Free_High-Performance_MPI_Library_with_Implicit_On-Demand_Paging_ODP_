#!/usr/bin/env python3
"""
plot_followup.py - figures for the D-025 follow-up experiments.

    python analysis/collect.py results/ablation_<JOBID>      # fills analysis/csv/
    python analysis/plot_followup.py results/diag_<JOBID>/prefetch_timing.txt

Writes into analysis/figures/:
  followup_ablation_ratio.png  latency and bandwidth of Optimal with / without
                               per-message prefetch, divided by Pin-down of the
                               SAME job (mean of 3 reps; bars = min..max ratio)
  followup_prefetch_cost.png   median time of one ibv_exp_prefetch_mr call
                               (explicit / implicit key, pages mapped / fresh)
Only measured values are plotted.
"""
import csv
import os
import statistics as st
import sys
from collections import defaultdict

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__))
CSV = os.path.join(HERE, "csv")
FIG = os.path.join(HERE, "figures")
os.makedirs(FIG, exist_ok=True)


def rows(name):
    with open(os.path.join(CSV, name + ".csv")) as f:
        return [r for r in csv.DictReader(f) if r["role"] == "client"]


def per_cfg(table, col):
    """{cfg: {size: [value per rep]}} using the run name prefix (pin, optimal, optimal_nopf)"""
    out = defaultdict(lambda: defaultdict(list))
    for r in rows(table):
        cfg = r["run"].rsplit("_rep", 1)[0]
        out[cfg][int(r["size"])].append(float(r[col]))
    return out


def ablation_plot():
    fig, axes = plt.subplots(1, 2, figsize=(11, 4))
    for ax, table, col, title in [(axes[0], "proto_lat", "latency_us", "Latency / Pin-down"),
                                  (axes[1], "proto_bw", "MBps", "Bandwidth / Pin-down")]:
        d = per_cfg(table, col)
        pin = {s: st.mean(v) for s, v in d["pin"].items()}
        for cfg, lab, ls in [("optimal", "Optimal WITH per-message prefetch (paper design)", "-"),
                             ("optimal_nopf", "Optimal WITHOUT per-message prefetch", "--")]:
            xs = sorted(s for s in d[cfg] if s in pin and s >= 1024)
            mean = [st.mean(d[cfg][s]) / pin[s] for s in xs]
            lo = [min(d[cfg][s]) / pin[s] for s in xs]
            hi = [max(d[cfg][s]) / pin[s] for s in xs]
            ax.plot(xs, mean, ls=ls, marker="o", ms=3, label=lab)
            ax.fill_between(xs, lo, hi, alpha=0.2)
        ax.axhline(1.0, color="k", lw=0.8)
        ax.axvline(16384, color="grey", lw=0.8, ls=":")
        ax.set_xscale("log", base=2)
        ax.set_xlabel("Message size (bytes)")
        ax.set_ylabel("ratio to Pin-down (same job)")
        ax.set_title(title, fontsize=10)
        ax.grid(alpha=0.3)
        ax.legend(fontsize=7)
    fig.suptitle("Follow-up (b): corrected prefetch ablation, 3 repetitions (eager threshold 16 KB dotted)", fontsize=10)
    fig.tight_layout()
    out = os.path.join(FIG, "followup_ablation_ratio.png")
    fig.savefig(out, dpi=150)
    plt.close(fig)
    print("wrote", out)


def prefetch_plot(path):
    data = defaultdict(list)
    with open(path) as f:
        for ln in f:
            if ln.startswith("PF,"):
                p = ln.strip().split(",")
                data[(p[1], p[3])].append((int(p[2]), float(p[6])))     # (kind,state) -> (size, median)
    if not data:
        print("no PF lines in", path)
        return
    fig, ax = plt.subplots(figsize=(6, 4))
    for (kind, state), v in sorted(data.items()):
        v.sort()
        ax.plot([x[0] for x in v], [x[1] for x in v], marker="o", ms=3,
                ls="-" if state == "fresh" else "--", label="%s key, %s pages" % (kind, state))
    ax.set_xscale("log", base=2)
    ax.set_yscale("log")
    ax.set_xlabel("Prefetched range (bytes)")
    ax.set_ylabel("median time of one prefetch call (us)")
    ax.set_title("Follow-up (a): ibv_exp_prefetch_mr call cost\n(mapped: 200 calls on one buffer; fresh: 20 new buffers)", fontsize=10)
    ax.grid(alpha=0.3)
    ax.legend(fontsize=8)
    fig.tight_layout()
    out = os.path.join(FIG, "followup_prefetch_cost.png")
    fig.savefig(out, dpi=150)
    plt.close(fig)
    print("wrote", out)


if __name__ == "__main__":
    ablation_plot()
    if len(sys.argv) > 1:
        prefetch_plot(sys.argv[1])
