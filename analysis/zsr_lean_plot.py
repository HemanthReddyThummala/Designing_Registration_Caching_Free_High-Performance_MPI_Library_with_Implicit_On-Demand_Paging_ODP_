#!/usr/bin/env python3
"""Latency ratio to Pin-down vs message size for job 28 (Optimal paper
settings / no prefetch, each with and without the lean implementation).

    python -X utf8 analysis/zsr_lean_plot.py results/zsrlean_<JOBID> reports/figures_app/<name>.png
"""
import glob
import os
import re
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

d, out = sys.argv[1], sys.argv[2]


def lat(v):
    vals = {}
    for f in glob.glob(os.path.join(d, "latency_%s_r*.txt" % v)):
        for line in open(f, errors="replace"):
            m = re.match(r"^(\d+)\s+([\d.]+)\s*$", line)
            if m:
                vals.setdefault(int(m.group(1)), []).append(float(m.group(2)))
    return {k: sum(x) / len(x) for k, x in vals.items()}


pin = lat("pin")
series = [  # (variant, label, colour, dashed)
    ("optimal_zt", "Optimal, paper settings (blocking prefetch)", "#f2a600", False),
    ("optimal_zl_zt", "Optimal, paper settings + lean", "#f2a600", True),
    ("optimal_pf0_rnr1_mpl_mma_zt", "Optimal, no prefetch + rnr1/mpl/mma (variant)", "#00b894", False),
    ("optimal_pf0_rnr1_mpl_mma_zl_zt", "Optimal, no prefetch + rnr1/mpl/mma + lean", "#00b894", True),
]
TXT, GRID = "#333333", "#e5e5e5"
fig, ax = plt.subplots(figsize=(9, 4.6))
ax.axhline(1.0, color="#257de0", lw=1.5, label="Pin-down (= 1.0)")
for v, label, col, dashed in series:
    s = lat(v)
    xs = sorted(k for k in s if k in pin and k >= 8192)
    ax.plot(xs, [s[k] / pin[k] for k in xs], color=col, lw=2, ls="--" if dashed else "-",
            marker="o", ms=4, label=label)
ax.set_xscale("log", base=2)
ax.set_xticks([2 ** i for i in range(13, 23)])
ax.set_xticklabels(["8K", "16K", "32K", "64K", "128K", "256K", "512K", "1M", "2M", "4M"])
ax.set_xlabel("message size", color=TXT)
ax.set_ylabel("latency / Pin-down latency", color=TXT)
ax.set_title("OSU latency, 2 nodes (compute00/01), job %s: Optimal with and without prefetch, with and without lean"
             % os.path.basename(d.rstrip("/\\")).split("_")[-1], color=TXT, fontsize=10, loc="left")
ax.grid(True, color=GRID, lw=0.8)
for sp in ("top", "right"):
    ax.spines[sp].set_visible(False)
ax.legend(frameon=False, fontsize=8, loc="upper right")
fig.tight_layout()
fig.savefig(out, dpi=110)
print("figure:", out)
