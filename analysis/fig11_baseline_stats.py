#!/usr/bin/env python3
"""fig11_baseline_stats.py - acceptance checks and statistics for A1, the final
Fig. 11 baseline (job script cluster_scripts/33_fig11_baseline.pbs, D-045).

Usage: python analysis/fig11_baseline_stats.py <results folder> [--md out.md]

A run (scheme, benchmark, repetition) is ACCEPTED only if:
  1. its file exists and the OSU table has all 23 sizes 1 B .. 4 MB, each once;
  2. exactly 2 MV2_ODP_STATS lines (one per rank), on compute00 and compute01;
  3. the mode matches the scheme: pin -> mode=pin; explicit -> mode=explicit;
     basic -> mode=implicit, zsr=0; optimal -> mode=implicit, zsr=1,
     zsr_pf_mode=1 (paper prefetch) and the start-up line says
     "prefetch 1 ... no FIN (paper), lean 0, timing 0";
  4. prefetch_failures=0 on both ranks;
  5. the scheme's data check (check_<scheme>.txt) passed.
A value per scheme and size is reported only if all 3 repetitions are accepted
(otherwise "n/a" and the rejected runs are listed). Reported: mean, min-max and
standard deviation of the 3 repetitions; the mean of the 3 paired ratios to
Pin-down of the same repetition (bandwidth inverted: > 1 means slower); and the
paper's 256 KB values from analysis/paper_values.csv for comparison.
"""
import os
import re
import statistics
import sys

SCHEMES = ["pin", "explicit", "basic", "optimal"]
NAMES = {"pin": "Pin-down", "explicit": "Explicit-ODP", "basic": "Implicit-ODP-Basic",
         "optimal": "Implicit-ODP-Optimal"}
SIZES = [1 << k for k in range(23)]          # 1 B .. 4 MB
REPS = [1, 2, 3]
BENCH = {"latency": "us", "bw": "MB/s"}
NODES = {"compute00", "compute01"}


def kv(line):
    return dict(re.findall(r"(\w+)=(\S+)", line))


def check_run(folder, scheme, bench, rep):
    path = os.path.join(folder, f"{bench}_{scheme}_r{rep}.txt")
    if not os.path.exists(path):
        return None, "file missing"
    text = open(path, errors="replace").read().splitlines()
    table = {}
    for ln in text:
        m = re.match(r"^(\d+)\s+([0-9.]+)\s*$", ln)
        if m:
            size = int(m.group(1))
            if size in table:
                return None, f"size {size} twice"
            table[size] = float(m.group(2))
    missing = [s for s in SIZES if s not in table]
    if missing:
        return None, f"sizes missing: {missing[:4]}"
    stats = [kv(ln) for ln in text if ln.startswith("MV2_ODP_STATS")]
    if len(stats) != 2:
        return None, f"{len(stats)} stats lines (expected 2)"
    hosts = {s.get("host", "").split(".")[0] for s in stats}
    if hosts != NODES:
        return None, f"hosts {sorted(hosts)}"
    for s in stats:
        mode, zsr = s.get("mode"), s.get("zsr")
        want = {"pin": ("pin", None), "explicit": ("explicit", None),
                "basic": ("implicit", "0"), "optimal": ("implicit", "1")}[scheme]
        if mode != want[0] or (want[1] is not None and zsr != want[1]):
            return None, f"mode={mode} zsr={zsr}"
        if scheme == "optimal" and s.get("zsr_pf_mode") != "1":
            return None, f"zsr_pf_mode={s.get('zsr_pf_mode')} (paper = 1)"
        if s.get("prefetch_failures", "0") != "0":
            return None, f"prefetch_failures={s.get('prefetch_failures')}"
    if scheme == "optimal":
        start = [ln for ln in text if "ZSR (Implicit-ODP-Optimal) enabled" in ln]
        if not start or not all(("prefetch 1" in ln and "no FIN (paper)" in ln and "lean 0" in ln
                                 and "timing 0" in ln) for ln in start):
            return None, "Optimal start-up line is not the paper setting"
    return table, ""


def check_pass(folder, scheme):
    path = os.path.join(folder, f"check_{scheme}.txt")
    return os.path.exists(path) and any(ln.startswith("MPI_ODP_CHECK errors=0 PASS")
                                        for ln in open(path, errors="replace"))


def paper_values(repo_root):
    path = os.path.join(repo_root, "analysis", "paper_values.csv")
    vals = {}
    if os.path.exists(path):
        for ln in open(path, encoding="utf-8"):
            p = ln.split(",")
            if p[0] in ("Fig11a", "Fig11b") and p[1] in ("MPI latency", "MPI bandwidth") and p[3] == "262144" and p[2] in NAMES.values():
                vals[(p[0], p[2])] = float(p[4])
    return vals


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    folder = sys.argv[1]
    out_md = sys.argv[sys.argv.index("--md") + 1] if "--md" in sys.argv else None
    lines = [f"# Fig. 11 baseline (A1): {os.path.basename(os.path.normpath(folder))}", ""]
    data, rejected = {}, []
    checks = {s: check_pass(folder, s) for s in SCHEMES}
    lines.append("Data checks: " + ", ".join(f"{s} {'PASS' if ok else 'FAIL/missing'}" for s, ok in checks.items()))
    for s in SCHEMES:
        for b in BENCH:
            for r in REPS:
                t, why = check_run(folder, s, b, r)
                if t is not None and not checks[s]:
                    t, why = None, "data check not passed"
                if t is None:
                    rejected.append(f"{b}_{s}_r{r}: {why}")
                data[(s, b, r)] = t
    lines.append(f"Accepted runs: {sum(v is not None for v in data.values())} of {len(data)}")
    if rejected:
        lines += ["", "Rejected runs:"] + [f"- {x}" for x in rejected]
    for b, unit in BENCH.items():
        lines += ["", f"## {'Latency' if b == 'latency' else 'Bandwidth'} ({unit}): mean (min-max) [sd]; "
                  f"x = mean paired ratio to Pin-down{' (inverted: >1 slower)' if b == 'bw' else ''}", "",
                  "| size | " + " | ".join(NAMES[s] for s in SCHEMES) + " |",
                  "|---|" + "---|" * len(SCHEMES)]
        for size in SIZES:
            cells = []
            for s in SCHEMES:
                runs = [data[(s, b, r)] for r in REPS]
                if any(t is None for t in runs):
                    cells.append("n/a")
                    continue
                v = [t[size] for t in runs]
                cell = f"{statistics.mean(v):.2f} ({min(v):.2f}-{max(v):.2f}) [{statistics.stdev(v):.2f}]"
                pins = [data[("pin", b, r)] for r in REPS]
                if s != "pin" and all(p is not None for p in pins):
                    ratios = [(t[size] / p[size]) if b == "latency" else (p[size] / t[size])
                              for t, p in zip(runs, pins)]
                    cell += f" {statistics.mean(ratios):.2f}x"
                cells.append(cell)
            label = f"{size} B" if size < 1024 else (f"{size // 1024} KB" if size < 1 << 20 else f"{size >> 20} MB")
            lines.append(f"| {label} | " + " | ".join(cells) + " |")
    # D-046: every repetition individually, and its variation
    for b, unit in BENCH.items():
        lines += ["", f"## Individual repetitions, {'latency' if b == 'latency' else 'bandwidth'} ({unit}): "
                  "r1 / r2 / r3; CV = sample sd / mean", "",
                  "| size | " + " | ".join(NAMES[s] for s in SCHEMES) + " |",
                  "|---|" + "---|" * len(SCHEMES)]
        for size in SIZES:
            cells = []
            for s in SCHEMES:
                v = [data[(s, b, r)][size] if data[(s, b, r)] is not None else None for r in REPS]
                txt = " / ".join(f"{x:.2f}" if x is not None else "rej" for x in v)
                if None not in v:
                    txt += f" (CV {100 * statistics.stdev(v) / statistics.mean(v):.1f} %)"
                cells.append(txt)
            label = f"{size} B" if size < 1024 else (f"{size // 1024} KB" if size < 1 << 20 else f"{size >> 20} MB")
            lines.append(f"| {label} | " + " | ".join(cells) + " |")
        lines += ["", f"Paired ratio to Pin-down per repetition ({b}; r1 / r2 / r3):", "",
                  "| size | " + " | ".join(NAMES[s] for s in SCHEMES[1:]) + " |",
                  "|---|" + "---|" * (len(SCHEMES) - 1)]
        for size in SIZES:
            cells = []
            for s in SCHEMES[1:]:
                rr = []
                for r in REPS:
                    t, p = data[(s, b, r)], data[("pin", b, r)]
                    rr.append("rej" if t is None or p is None else
                              f"{(t[size] / p[size]) if b == 'latency' else (p[size] / t[size]):.2f}")
                cells.append(" / ".join(rr))
            label = f"{size} B" if size < 1024 else (f"{size // 1024} KB" if size < 1 << 20 else f"{size >> 20} MB")
            lines.append(f"| {label} | " + " | ".join(cells) + " |")
        lines += ["", f"CV summary over the 23 sizes ({b}): median / max per scheme", ""]
        for s in SCHEMES:
            cvs = []
            for size in SIZES:
                v = [data[(s, b, r)][size] for r in REPS if data[(s, b, r)] is not None]
                if len(v) == len(REPS):
                    cvs.append((100 * statistics.stdev(v) / statistics.mean(v), size))
            if cvs:
                mx = max(cvs)
                lines.append(f"- {NAMES[s]}: median {statistics.median(c for c, _ in cvs):.1f} %, "
                             f"max {mx[0]:.1f} % at {mx[1]} B")
    lines += ["", "Note (D-046): the extension regression gate (A1 min-max widened by 3 %) is a "
              "validation gate only, not a test of statistical equivalence; n = 3 per point."]
    pv = paper_values(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    if pv:
        lines += ["", "## Paper 256 KB values (Sec. V-B text) as ratios to Pin-down", "",
                  "| scheme | paper latency ratio | paper bandwidth ratio (inverted) |", "|---|---|---|"]
        for s in SCHEMES[1:]:
            lat = pv.get(("Fig11a", NAMES[s])), pv.get(("Fig11a", "Pin-down"))
            bw = pv.get(("Fig11b", NAMES[s])), pv.get(("Fig11b", "Pin-down"))
            lr = f"{lat[0] / lat[1]:.2f}x" if None not in lat else "-"
            br = f"{bw[1] / bw[0]:.2f}x" if None not in bw else "-"
            lines.append(f"| {NAMES[s]} | {lr} | {br} |")
    text = "\n".join(lines) + "\n"
    print(text)
    if out_md:
        open(out_md, "w", encoding="utf-8").write(text)


if __name__ == "__main__":
    main()
