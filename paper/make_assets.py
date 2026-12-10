#!/usr/bin/env python3
"""make_assets.py - figure and result fragments for paper/main.tex, from raw result folders.
Run on the cluster (paper/build.sh). Python 3.6 + matplotlib.

  python3 make_assets.py <odp_results dir> <output dir> [--j2 <e2j2* folder>] [--j3 <e2j3* folder>]

Without --j2/--j3 the fragments say PENDING. Every number comes from a raw output file.
"""
import os
import re
import sys
import statistics as st

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

R = sys.argv[1]
OUT = sys.argv[2]


def opt(name):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else None


def table(path):
    """OSU output -> {size: value}; None if the file is missing or incomplete."""
    if not os.path.exists(path):
        return None
    t = {}
    for ln in open(path, errors="replace"):
        m = re.match(r"^(\d+)\s+([0-9.]+)\s*$", ln)
        if m:
            t[int(m.group(1))] = float(m.group(2))
    return t if len(t) == 23 else None


def reps(folder, kind, variant, need_measured=False):
    out = []
    for r in (1, 2, 3):
        p = os.path.join(folder, "%s_%s_r%d.txt" % (kind, variant, r))
        t = table(p)
        if t and need_measured and "status measured" not in open(p, errors="replace").read():
            t = None
        if t:
            out.append(t)
    return out


def size_name(n):
    return "%dMB" % (n >> 20) if n >= 1 << 20 else ("%dKB" % (n >> 10) if n >= 1024 else "%dB" % n)


def write(name, text):
    with open(os.path.join(OUT, name), "w") as f:
        f.write(text + "\n")


# ---------------------------------------------------------------- figure
A1 = os.path.join(R, "fig11base_35390")
NPB = os.path.join(R, "npbB_35302")
J1B = os.path.join(R, "e2j1b_35911")
SCH = [("pin", "Pin-down", "#555555", "o"), ("explicit", "Explicit-ODP", "#2ca02c", "^"),
       ("basic", "Basic", "#d62728", "s"), ("optimal", "Optimal", "#1f77b4", "D")]
SIZES = [1 << k for k in range(23)]

plt.rcParams.update({"font.size": 7, "font.family": "serif", "axes.linewidth": 0.5, "lines.linewidth": 1.0,
                     "lines.markersize": 2.4, "pdf.fonttype": 42})
fig, ax = plt.subplots(1, 4, figsize=(7.1, 1.6))

lat = {s: reps(A1, "latency", s) for s, _, _, _ in SCH}
bw = {s: reps(A1, "bw", s) for s, _, _, _ in SCH}
for s, label, col, mk in SCH:
    assert len(lat[s]) == 3 and len(bw[s]) == 3, "A1 incomplete"
    xs = [x for x in SIZES if x >= 1024]
    ax[0].plot(xs, [st.mean(lat[s][i][x] / lat["pin"][i][x] for i in range(3)) for x in xs],
               color=col, marker=mk, label=label)
    ax[1].plot(xs, [st.mean(t[x] for t in bw[s]) / 1000.0 for x in xs], color=col, marker=mk, label=label)
for a in ax[:2]:
    a.set_xscale("log", basex=2)
    a.set_xticks([1024, 16384, 262144, 4194304])
    a.set_xticklabels(["1K", "16K", "256K", "4M"])
ax[0].axhline(1.0, color="#555555", lw=0.6, ls=":")
ax[0].set_title("(a) latency / Pin-down", fontsize=7)
ax[0].legend(fontsize=5.5, frameon=False)
ax[1].set_title("(b) bandwidth (GB/s)", fontsize=7)


def npb_time(bm, v):
    xs = []
    for r in (1, 2, 3):
        txt = open(os.path.join(NPB, "%s_B_%s_r%d.txt" % (bm, v, r)), errors="replace").read()
        assert re.search(r"Verification\s*=\s*SUCCESSFUL", txt)
        xs.append(float(re.search(r"Time in seconds\s*=\s*(\S+)", txt).group(1)))
    return st.mean(xs)


bms = ["cg", "ep", "ft", "is", "lu", "mg"]
for k, (s, label, col, _) in enumerate(SCH[1:]):
    ax[2].bar([i + (k - 1) * 0.27 for i in range(len(bms))],
              [npb_time(b, s) / npb_time(b, "pin") for b in bms], width=0.27, color=col, label=label)
ax[2].set_yscale("log")
ax[2].set_yticks([1, 3, 10, 30])
ax[2].set_yticklabels(["1", "3", "10", "30"])
ax[2].set_ylim(0.7, 45)
ax[2].set_xticks(range(len(bms)))
ax[2].set_xticklabels([b.upper() for b in bms])
ax[2].axhline(1.0, color="#555555", lw=0.6, ls=":")
ax[2].set_title("(c) NPB B, 64 ranks / Pin-down", fontsize=7)

cal = {}
for ln in open(os.path.join(J1B, "c2_cal_optimal_n2.txt")):
    m = re.match(r"MV2_ODP_EXT_E2: size (\d+) copy_us (\S+) zerocopy_us (\S+)", ln)
    if m:
        cal[int(m.group(1))] = (float(m.group(2)), float(m.group(3)))
assert len(cal) == 7
xs = sorted(cal)
ax[3].plot(xs, [cal[x][0] for x in xs], color="#d62728", marker="s", label="copy")
ax[3].plot(xs, [cal[x][1] for x in xs], color="#1f77b4", marker="D", label="zero-copy")
ax[3].set_xscale("log", basex=2)
ax[3].set_yscale("log")
ax[3].set_xticks([16384, 65536, 262144, 1048576])
ax[3].set_xticklabels(["16K", "64K", "256K", "1M"])
ax[3].set_title(u"(d) E2 calibration (µs)", fontsize=7)
ax[3].legend(fontsize=5.5, frameon=False)
ax[3].set_yticks([20, 50, 100, 300])
ax[3].set_yticklabels(["20", "50", "100", "300"])
ax[3].minorticks_off()
for a in ax:
    a.tick_params(labelsize=6, width=0.4, length=2)
    a.grid(True, lw=0.25, alpha=0.4)
fig.tight_layout(pad=0.3, w_pad=0.7)
fig.savefig(os.path.join(OUT, "results.pdf"))

# ---------------------------------------------------------------- A1 table
rows = []
for x in (16384, 65536, 262144, 1048576, 4194304):
    cells = [size_name(x)]
    for data, fmt in ((lat, "%.0f"), (bw, "%.0f")):
        for s in ("pin", "basic", "optimal"):
            cells.append(fmt % st.mean(t[x] for t in data[s]))
    rows.append(" & ".join(cells) + r" \\")
write("a1_rows.tex", "\n".join(rows) + r"\bottomrule")

# ---------------------------------------------------------------- J2 (E2 micro-benchmarks)
J2 = opt("--j2")
J2SIZES = (16384, 65536, 262144, 524288, 1048576, 4194304)


def apart(a, b):
    return min(a) > max(b) or max(a) < min(b)


if J2:
    off = {k: reps(J2, k, "e_optimal") for k in ("latency", "bw")}
    cl = {k: reps(J2, k, "e_opt_cal", need_measured=True) for k in ("latency", "bw")}
    fr = {k: reps(J2, k, "f_optimal") for k in ("latency", "bw")}
    for d in (off, cl, fr):
        for k in d:
            assert len(d[k]) == 3, "J2: missing or rejected repetitions"
    rows, better, worse = [], {"latency": [], "bw": []}, {"latency": [], "bw": []}
    for x in J2SIZES:
        cells = [size_name(x)]
        for k in ("latency", "bw"):
            a = [t[x] for t in off[k]]
            b = [t[x] for t in cl[k]]
            ch = 100.0 * (st.median(b) / st.median(a) - 1.0)
            sig = apart(a, b)
            gain = (ch < 0) if k == "latency" else (ch > 0)
            if sig:
                (better if gain else worse)[k].append((x, ch))
            cells += ["%.0f" % st.median(a), "%.0f" % st.median(b), "%+.0f\\%%%s" % (ch, "" if sig else r"$^{\circ}$")]
        rows.append(" & ".join(cells) + r" \\")
    write("j2_rows.tex", "\n".join(rows) + r"\bottomrule")
    over = total = 0
    for k in ("latency", "bw"):
        for x in J2SIZES:
            total += 1
            over += not apart([t[x] for t in off[k]], [t[x] for t in fr[k]])

    def phrase(lst, word):
        if not lst:
            return ""
        return "%s at %s (%s)" % (word, ", ".join(size_name(x) for x, _ in lst),
                                  ", ".join("%+.0f\\%%" % c for _, c in lst))
    lp = [p for p in (phrase(better["latency"], "lower"), phrase(worse["latency"], "higher")) if p]
    bp = [p for p in (phrase(better["bw"], "higher"), phrase(worse["bw"], "lower")) if p]
    text = ("Against Optimal with E2 off, calibration gave latency %s and bandwidth %s; other sizes are within "
            "run-to-run ranges. With E2 off, the extension build overlapped the frozen build in %d of %d "
            "size--metric cells." % ("; ".join(lp) or "no separable change",
                                     "; ".join(bp) or "no separable change", over, total))
    write("j2_text.tex", text)
    nb, nw = len(better["latency"]) + len(better["bw"]), len(worse["latency"]) + len(worse["bw"])
    if nb and nw:
        verdict = "calibration helps some message sizes and metrics and hurts others"
    elif nb:
        verdict = "calibration helped where it changed anything"
    elif nw:
        verdict = "calibration hurt where it changed anything"
    else:
        verdict = "calibration made no separable difference"
    write("j2_verdict.tex", "In the micro-benchmarks, %s." % verdict)
else:
    rows = [" & ".join([size_name(x)] + ["--"] * 6) + r" \\" for x in J2SIZES]
    write("j2_rows.tex", "\n".join(rows) + r"\bottomrule")
    write("j2_text.tex", r"\textbf{PENDING:} job J2 has not run; no performance claim is made. From the "
          "stored baseline, whose copy path is Basic, we expect lower latency up to 1\\,MB but lower bandwidth "
          "at 1\\,MB; this is a hypothesis, not a result.")
    write("j2_verdict.tex", "Its effect on performance is not yet measured.")

# ---------------------------------------------------------------- J3 (applications)
J3 = opt("--j3")


def app(bm, v):
    xs = []
    for r in (1, 2, 3):
        p = os.path.join(J3, "%s_B_%s_r%d.txt" % (bm, v, r))
        if not os.path.exists(p):
            continue
        txt = open(p, errors="replace").read()
        if v == "opt_cal" and "status measured" not in txt:
            continue
        if re.search(r"Verification\s*=\s*SUCCESSFUL", txt):
            xs.append(float(re.search(r"Time in seconds\s*=\s*(\S+)", txt).group(1)))
    return xs


rows, notes = [], []
for bm in ("ft", "is"):
    cells = [bm.upper() + " class B"]
    got = {v: app(bm, v) if J3 else [] for v in ("pin", "optimal", "opt_cal")}
    for v in ("pin", "optimal", "opt_cal"):
        x = got[v]
        cells.append("%.2f (%.2f--%.2f)" % (st.median(x), min(x), max(x)) if x else "--")
    rows.append(" & ".join(cells) + r" \\")
    a, b = got["optimal"], got["opt_cal"]
    if len(a) == 3 and len(b) == 3:
        ch = 100.0 * (st.median(b) / st.median(a) - 1.0)
        notes.append("%s took %+.0f\\%% time against Optimal (%s)" %
                     (bm.upper(), ch, "ranges separate" if apart(a, b) else "ranges overlap"))
write("j3_rows.tex", "\n".join(rows) + r"\bottomrule")
if notes:
    write("j3_text.tex", "In the applications at 32 ranks, with calibration " + " and ".join(notes) + ".")
elif J3:
    write("j3_text.tex", "The application job did not produce three accepted repetitions per variant; only the "
          "values shown are reported.")
else:
    write("j3_text.tex", r"\textbf{PENDING:} application job J3 (NPB FT and IS, 32 ranks) has not run.")
print("assets written to", OUT)
