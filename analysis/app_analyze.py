#!/usr/bin/env python3
"""
app_analyze.py - application results (paper Fig. 12 / Fig. 13) from the raw
per-run files of the application jobs (NPB, Graph500, AWP-ODC-OS).

    python analysis/app_analyze.py results/<folder> [--title TEXT]

Per-run files (written by cluster_scripts/lib_npb_run.sh):
    NPB       <bm>_<CLASS>_<variant>_r<k>.txt     metric: "Time in seconds"
    Graph500  g500_s<SCALE>_e<EF>_<variant>_r<k>.txt   metric: bfs mean_time
    AWP       awp_n<N>_<variant>_r<k>.txt          metric: time per time step
Correctness per run: NPB "Verification = SUCCESSFUL"; Graph500 results printed
and no "Validation failed"; AWP velocity record (<tag>.chkp) identical to the
Pin-down run of the same size and non-zero.

Prints markdown tables (mean over repetitions, min-max, ratio to "pin", runs OK
/ total) and summed per-job pinned memory (Fig. 13 style: sum over processes of
pinned_bytes_peak), page faults and invalidations (sum over distinct nodes).
Writes analysis/csv/<folder>_app.csv and, unless --no-plot,
reports/figures_app/<folder>_time.png and <folder>_pinned.png.
"""
import csv, glob, hashlib, os, re, statistics as st, sys
from collections import defaultdict

args = [a for a in sys.argv[1:] if not a.startswith("--")]
d = args[0]
title = None
if "--title" in sys.argv:
    title = sys.argv[sys.argv.index("--title") + 1]
    args = [a for a in args if a != title]
plot = "--no-plot" not in sys.argv
name = os.path.basename(os.path.normpath(d))
HERE = os.path.dirname(os.path.abspath(__file__))
CSV = os.path.join(HERE, "csv")
FIG = os.path.join(HERE, "..", "reports", "figures_app")
os.makedirs(CSV, exist_ok=True)

ORDER = {"pin": 0, "explicit": 1, "basic": 2, "optimal": 3}
LABEL = {"pin": "Pin-down", "explicit": "Explicit-ODP", "basic": "Implicit-ODP-Basic",
         "optimal": "Implicit-ODP-Optimal"}


def vlabel(v):
    head, _, rest = v.partition("_")
    return LABEL.get(head, head) + (f" [{rest}]" if rest else "")


def vkey(v):
    return (1 if "_" in v else 0, ORDER.get(v.split("_")[0], 9), v)


def stats_lines(text):
    """sum pinned/vmpin over processes; node counters summed over distinct hosts"""
    pin = vm = 0.0
    nodes = {}
    nproc = 0
    for line in text.splitlines():
        if not line.startswith("MV2_ODP_STATS"):
            continue
        kv = dict(t.split("=", 1) for t in line.split()[1:] if "=" in t)
        nproc += 1
        pin += float(kv.get("pinned_bytes_peak", 0))
        vm += float(kv.get("vmpin_kb_peak", 0)) * 1024
        h = kv.get("host", "?")
        for k in ("node_num_page_faults", "node_num_invalidations"):
            if k in kv:
                nodes.setdefault(h, {})[k] = max(nodes.get(h, {}).get(k, 0), int(kv[k]))
    faults = sum(n.get("node_num_page_faults", 0) for n in nodes.values())
    inval = sum(n.get("node_num_invalidations", 0) for n in nodes.values())
    return nproc, pin / 2**20, vm / 2**20, faults, inval


def num(rx, text):
    m = re.findall(rx, text)
    return float(m[-1]) if m else None


rows = []   # (bench, variant, rep, value, ok, nproc, pinMB, vmMB, faults, inval, extra)
ref_md5 = {}
# AWP fallback: the job log records chkp_md5 / nonzero_steps per run (used when
# the .chkp copy is not readable - jobs before the cat fix keep mode 0600)
logged = {}
jl = os.path.join(d, "job_log.txt")
if os.path.exists(jl):
    tag = None
    for line in open(jl, errors="replace"):
        m = re.match(r"^\[[\d:]+\]\s+(\S+)", line)
        if m:
            tag = m.group(1)
        m = re.search(r"chkp_md5=(\w*) ref_md5=\w* nonzero_steps=(\d*)", line)
        if m and tag:
            logged[tag] = (m.group(1) or None, int(m.group(2) or 0))
files = sorted(glob.glob(os.path.join(d, "*.txt")))
for f in files:
    b = os.path.basename(f)[:-4]
    m = (re.match(r"^(g500_s\d+_e\d+)_(.+)_r(\d+)$", b) or re.match(r"^(awp_n\d+)_(.+)_r(\d+)$", b)
         or re.match(r"^([a-z]{2}_[A-Z])_(.+)_r(\d+)$", b))
    if not m:
        continue
    bench, var, rep = m.group(1), m.group(2), int(m.group(3))
    text = open(f, errors="replace").read()
    extra = ""
    if bench.startswith("g500"):
        val = num(r"bfs  mean_time:\s+([\d.eE+-]+)", text)
        teps = num(r"bfs  harmonic_mean_TEPS:\s+!\s+([\d.eE+-]+)", text)
        ok = val is not None and not re.search(r"Validation failed|No results printed", text)
        extra = f"{teps:.3g}" if teps else ""
    elif bench.startswith("awp"):
        val = num(r"Final time per timestep:\s*([\d.eE+-]+)", text)
        mpi = num(r"MPI time:\s*([\d.eE+-]+)", text)
        ck = os.path.join(d, b + ".chkp")
        md5 = None
        nz = 0
        if os.path.exists(ck):
            data = open(ck, "rb").read()
            md5 = hashlib.md5(data).hexdigest()
            for line in data.decode(errors="replace").splitlines():
                p = line.split("\t")
                if len(p) >= 4 and any(float(x or 0) != 0 for x in p[1:4] if re.match(r"^-?[\d.eE+-]+$", x.strip() or "0")):
                    nz += 1
        elif b in logged:
            md5, nz = logged[b]
        if var == "pin" and md5 and bench not in ref_md5:
            ref_md5[bench] = md5
        ok = val is not None and md5 is not None and nz > 0
        extra = f"{mpi:.3g}" if mpi is not None else ""
        awp_md5 = md5
    else:
        awp_md5 = ""
        val = num(r"Time in seconds\s*=\s*([\d.]+)", text)
        ok = val is not None and re.search(r"Verification\s*=\s*SUCCESSFUL", text) is not None
    nproc, pin, vm, faults, inval = stats_lines(text)
    rows.append([bench, var, rep, val, ok, nproc, pin, vm, faults, inval, extra, awp_md5 or ""])

# AWP: identical to the Pin-down record of the same size
for r in rows:
    if r[0].startswith("awp") and r[4]:
        r[4] = r[11] == ref_md5.get(r[0])

benches = sorted({r[0] for r in rows}, key=lambda b: (b[:3], b))
variants = sorted({r[1] for r in rows}, key=vkey)
agg = {}
for b in benches:
    for v in variants:
        rr = [r for r in rows if r[0] == b and r[1] == v]
        if not rr:
            continue
        vals = [r[3] for r in rr if r[4] and r[3] is not None]
        agg[b, v] = dict(n=len(rr), ok=sum(1 for r in rr if r[4]), vals=vals,
                         mean=st.mean(vals) if vals else None,
                         pin=st.mean(r[6] for r in rr), vm=st.mean(r[7] for r in rr),
                         faults=st.mean(r[8] for r in rr), inval=st.mean(r[9] for r in rr),
                         extra=[r[10] for r in rr if r[10]])

metric = {"g500": "mean BFS time (s)", "awp_": "time per step (s)"}.get(benches[0][:4], "time (s)") if benches else ""
print(f"## {title or name}\n")
print(f"Metric: {metric}, mean of correct runs (min–max); (ratio to Pin-down); runs correct/total.\n")
print("| benchmark | " + " | ".join(vlabel(v) for v in variants) + " |")
print("|---|" + "---|" * len(variants))
for b in benches:
    base = agg.get((b, "pin"), {}).get("mean")
    cells = []
    for v in variants:
        a = agg.get((b, v))
        if not a:
            cells.append("–"); continue
        if a["mean"] is None:
            cells.append(f"FAIL {a['ok']}/{a['n']}"); continue
        rng = f" ({min(a['vals']):.3g}–{max(a['vals']):.3g})" if len(a["vals"]) > 1 else ""
        ratio = f" **{a['mean'] / base:.2f}×**" if base else ""
        cells.append(f"{a['mean']:.3g}{rng}{ratio} {a['ok']}/{a['n']}")
    print(f"| {b} | " + " | ".join(cells) + " |")

print("\nPer-job pinned memory (sum over processes of pinned_bytes_peak, MB; VmPin in brackets), "
      "and HCA page faults / invalidations (sum over nodes), mean over repetitions:\n")
print("| benchmark | " + " | ".join(vlabel(v) for v in variants) + " |")
print("|---|" + "---|" * len(variants))
for b in benches:
    cells = []
    for v in variants:
        a = agg.get((b, v))
        cells.append("–" if not a else f"{a['pin']:.0f} [{a['vm']:.0f}] · {a['faults']:.0f} / {a['inval']:.0f}")
    print(f"| {b} | " + " | ".join(cells) + " |")

out = os.path.join(CSV, f"{name}_app.csv")
with open(out, "w", newline="") as fh:
    w = csv.writer(fh)
    w.writerow(["benchmark", "variant", "rep", "value", "correct", "procs", "pinned_MB_sum",
                "vmpin_MB_sum", "node_page_faults", "node_invalidations", "extra"])
    for r in rows:
        w.writerow(r[:11])
print(f"\nCSV: {os.path.relpath(out)}")

if not plot or not benches:
    sys.exit(0)
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

# validated categorical slots (dataviz reference palette, light), fixed order
SLOT = ["#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac", "#008a17", "#6a4ce2", "#ec4647"]
TXT, TXT2, GRID = "#191919", "#666666", "#e6e6e6"
os.makedirs(FIG, exist_ok=True)


def bars(groups, title_txt, ylab, fname, value, logy=False, ref=None):
    paper = [v for v in variants if "_" not in v]
    tuned = [v for v in variants if "_" in v]
    sets = [s for s in (paper, tuned) if s]
    fig, axes = plt.subplots(len(sets), 1, figsize=(max(6, 1.1 * len(groups) + 2), 3.2 * len(sets)),
                             squeeze=False)
    # colour follows the scheme (fixed slot per paper scheme); variants of the
    # same scheme are told apart by texture (hatch) + legend, never by new hues
    hatches = ["", "////", "xxxx", "....", "\\\\\\\\", "++++"]
    seen = defaultdict(list)
    for v in variants:
        seen[v.split("_")[0]].append(v)
    for ax, vs in zip(axes[:, 0], sets):
        n = len(vs)
        w = 0.8 / n
        ymax = 0
        for i, v in enumerate(vs):
            xs, ys = [], []
            for j, b in enumerate(groups):
                y = value(b, v)
                if y is not None:
                    xs.append(j - 0.4 + w * (i + 0.5)); ys.append(y)
            ymax = max([ymax] + ys)
            base = v.split("_")[0]
            k = [u for u in seen[base] if ("_" in u) == ("_" in v)].index(v)
            ax.bar(xs, ys, width=w * 0.92, color=SLOT[ORDER.get(base, 4)], label=vlabel(v),
                   hatch=hatches[k % len(hatches)], edgecolor="white", linewidth=1.0, zorder=2)
        if ref is not None:
            ax.axhline(ref, color=TXT2, linewidth=1, linestyle=(0, (4, 3)), zorder=1)
        ax.set_xticks(range(len(groups)))
        ax.set_xticklabels(groups, color=TXT, fontsize=9)
        ax.set_ylabel(ylab + (" (log)" if (logy or ymax > 10) and "log" not in ylab else ""),
                      color=TXT2, fontsize=9)
        if logy or ymax > 10:
            ax.set_yscale("log")
        ax.grid(axis="y", color=GRID, linewidth=0.8, zorder=0)
        for s in ("top", "right"):
            ax.spines[s].set_visible(False)
        for s in ("left", "bottom"):
            ax.spines[s].set_color("#bbbbbb")
        ax.tick_params(colors=TXT2, labelsize=8)
        nc = 4 if max(len(vlabel(v)) for v in vs) < 22 else 2
        ax.legend(fontsize=8, frameon=False, ncol=min(nc, n), loc="lower left",
                  bbox_to_anchor=(0, 1.0))
    axes[0, 0].set_title(title_txt, color=TXT, fontsize=10, loc="left",
                         pad=14 + 11 * ((len(sets[0]) + 3) // 4))
    fig.tight_layout()
    p = os.path.join(FIG, fname)
    fig.savefig(p, dpi=150)
    plt.close(fig)
    print(f"figure: {os.path.relpath(p)}")


def norm(b, v):
    a, p = agg.get((b, v)), agg.get((b, "pin"))
    return a["mean"] / p["mean"] if a and p and a["mean"] and p["mean"] else None


bars(benches, f"{title or name}: {metric} relative to Pin-down (lower is better)",
     "time / Pin-down time", f"{name}_time.png", norm, ref=1.0)
bars(benches, f"{title or name}: pinned memory per job (sum over processes)",
     "pinned MB (log scale)", f"{name}_pinned.png",
     lambda b, v: max(agg[b, v]["pin"], 0.1) if (b, v) in agg else None, logy=True)
