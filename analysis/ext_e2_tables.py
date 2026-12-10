#!/usr/bin/env python3
"""ext_e2_tables.py - tables for the E2 (L1) jobs J2 (regression + sweep) and J3 (applications).

Usage:
  python analysis/ext_e2_tables.py j2 <e2j2_folder> [--a1 <fig11base_35390 folder>] [--md out.md]
  python analysis/ext_e2_tables.py j3 <e2j3_folder> [--md out.md]

J2: per variant and repetition the OSU latency/bandwidth table (1 B-4 MB) must be complete
(23 sizes) with 2 MV2_ODP_STATS lines; a value is reported only if all repetitions are accepted.
Reports mean and min-max over the repetitions, for the sizes 16 KB-4 MB, ratios to the
paper Optimal of the same install (e_optimal) and to Pin-down (f_pin), and the E2-off
regression: e_<scheme> versus f_<scheme> (ratio of means and whether the min-max ranges overlap)
and versus job 35390 (--a1). Claims are never made here; this prints measured numbers.
"""
import os
import re
import statistics as st
import sys

SIZES = [1 << k for k in range(23)]
SHOW = [s for s in SIZES if s >= 16384]
J2_VARIANTS = ["f_pin", "f_explicit", "f_basic", "f_optimal", "e_pin", "e_explicit", "e_basic", "e_optimal",
               "e_opt_t64k", "e_opt_t128k", "e_opt_t256k", "e_opt_t512k", "e_opt_cal"]
J3_VARIANTS = ["pin", "basic", "optimal", "opt_l0", "opt_cal"]


def fmt_size(n):
    return f"{n >> 20} MB" if n >= 1 << 20 else (f"{n >> 10} KB" if n >= 1024 else f"{n} B")


def read_table(path):
    if not os.path.exists(path):
        return None, "missing"
    lines = open(path, errors="replace").read().splitlines()
    t = {}
    for ln in lines:
        m = re.match(r"^(\d+)\s+([0-9.]+)\s*$", ln)
        if m:
            if int(m.group(1)) in t:
                return None, "duplicate size"
            t[int(m.group(1))] = float(m.group(2))
    if any(s not in t for s in SIZES):
        return None, "incomplete table"
    e2 = [ln for ln in lines if "MV2_ODP_EXT_E2" in ln]
    if "_e_opt_cal_" in os.path.basename(path):
        if not any("status measured" in ln for ln in e2):
            return None, "no measured calibration threshold"
    elif e2:
        return None, "E2 output with calibration off"
    if sum(1 for ln in lines if ln.startswith("MV2_ODP_STATS")) != 2:
        return None, "stats lines != 2"
    return t, "ok"


def collect(folder, variants, reps):
    data, bad = {}, []
    for b in ("latency", "bw"):
        for v in variants:
            for r in reps:
                t, why = read_table(os.path.join(folder, f"{b}_{v}_r{r}.txt"))
                if t is None:
                    bad.append(f"{b}_{v}_r{r}: {why}")
                else:
                    data[(b, v, r)] = t
    return data, bad


def stat(data, b, v, size, reps):
    xs = [data[(b, v, r)][size] for r in reps if (b, v, r) in data]
    if len(xs) != len(reps):
        return None
    return st.mean(xs), min(xs), max(xs)


def compare(x, y):
    """x, y: lists of repetition values. Ratio of means x/y and whether the min-max ranges overlap."""
    if not x or not y:
        return "n/a"
    ov = "overlap" if not (min(x) > max(y) or max(x) < min(y)) else "NO overlap"
    return f"{st.mean(x) / st.mean(y):.3f} ({ov})"


def summary(data, a1, reps):
    """The reported sizes of J2: 64 KB-512 KB, plus 1 MB (the chosen threshold) as context."""
    L = ["## Summary: reported sizes (1 MB is context). Latency in us (lower is better), bandwidth in MB/s (higher is better)", "",
         "mean [min-max], cv = sample standard deviation / mean over the repetitions. Ratios are first/second.", ""]
    for b in ("latency", "bw"):
        L += [f"### {b}", "", "| size | variant | mean [min-max] | cv % |", "|---|---|---|---|"]
        comp = []
        for s in (65536, 131072, 262144, 524288, 1048576):
            vals = {}
            for v in J2_VARIANTS:
                xs = [data[(b, v, r)][s] for r in reps if (b, v, r) in data]
                if len(xs) != len(reps):
                    L.append(f"| {fmt_size(s)} | {v} | n/a | n/a |")
                    continue
                vals[v] = xs
                cv = f"{100 * st.stdev(xs) / st.mean(xs):.1f}" if len(xs) > 1 else "n/a"
                L.append(f"| {fmt_size(s)} | {v} | {st.mean(xs):.2f} [{min(xs):.2f}-{max(xs):.2f}] | {cv} |")
            stored = []
            if a1:
                for r in (1, 2, 3):
                    t, _ = read_table(os.path.join(a1, f"{b}_optimal_r{r}.txt"))
                    if t:
                        stored.append(t[s])
            g = vals.get
            comp.append(f"| {fmt_size(s)} | {compare(g('e_optimal'), g('f_optimal'))} | "
                        f"{compare(g('e_optimal'), stored if len(stored) == 3 else None)} | "
                        f"{compare(g('e_opt_cal'), g('e_optimal'))} | {compare(g('e_opt_cal'), g('e_basic'))} |")
        L += ["", "| size | off / frozen (Optimal) | off / A1 job 35390 (Optimal) | calibrate / off | calibrate / Basic |",
              "|---|---|---|---|---|"] + comp + [""]
    return L


def j2(folder, a1, out):
    reps = sorted({int(m.group(1)) for f in os.listdir(folder) for m in [re.match(r"latency_.*_r(\d+)\.txt$", f)] if m}) or [1, 2, 3]
    present = [v for v in J2_VARIANTS if any(os.path.exists(os.path.join(folder, f"latency_{v}_r{r}.txt")) for r in reps)]
    data, bad = collect(folder, present, reps)
    L = [f"# E2 J2 tables from {os.path.basename(folder.rstrip('/'))}", "",
         f"Repetitions: {reps}. Rejected/missing runs: {len(bad)}" + ("" if not bad else " - " + "; ".join(bad)), ""]
    L += summary(data, a1, reps)
    for b, unit in (("latency", "us"), ("bw", "MB/s")):
        L += [f"## {b} ({unit}): mean [min-max] over repetitions", "",
              "| size | " + " | ".join(J2_VARIANTS) + " |", "|---|" + "---|" * len(J2_VARIANTS)]
        for s in SHOW:
            row = []
            for v in J2_VARIANTS:
                x = stat(data, b, v, s, reps)
                row.append("n/a" if x is None else f"{x[0]:.2f} [{x[1]:.2f}-{x[2]:.2f}]")
            L.append(f"| {fmt_size(s)} | " + " | ".join(row) + " |")
        L.append("")
        L += [f"### {b}: slowdown vs paper Optimal of the same install (e_optimal); latency: >1 = slower than e_optimal, bandwidth: >1 = slower", "",
              "| size | basic | t64k | t128k | t256k | t512k | cal |", "|---|---|---|---|---|---|---|"]
        for s in SHOW:
            ref = stat(data, b, "e_optimal", s, reps)
            row = []
            for v in ("e_basic", "e_opt_t64k", "e_opt_t128k", "e_opt_t256k", "e_opt_t512k", "e_opt_cal"):
                x = stat(data, b, v, s, reps)
                if x is None or ref is None:
                    row.append("n/a")
                else:
                    r = x[0] / ref[0] if b == "latency" else ref[0] / x[0]
                    row.append(f"{r:.2f}")
            L.append(f"| {fmt_size(s)} | " + " | ".join(row) + " |")
        L.append("")
        L += [f"### {b}: E2-off regression, extension install vs frozen install (same job); ratio of means (ext/frozen) and range overlap", "",
              "| size | pin | explicit | basic | optimal |", "|---|---|---|---|---|"]
        for s in SHOW:
            row = []
            for sc in ("pin", "explicit", "basic", "optimal"):
                f, e = stat(data, b, "f_" + sc, s, reps), stat(data, b, "e_" + sc, s, reps)
                if f is None or e is None:
                    row.append("n/a")
                else:
                    ov = "overlap" if not (e[1] > f[2] or e[2] < f[1]) else "NO overlap"
                    row.append(f"{e[0] / f[0]:.3f} ({ov})")
            L.append(f"| {fmt_size(s)} | " + " | ".join(row) + " |")
        L.append("")
    if a1:
        L += ["## E2-off extension install vs job 35390 (A1): ratio of means, ext (this job) / A1; range overlap", ""]
        for b in ("latency", "bw"):
            L += [f"### {b}", "", "| size | pin | explicit | basic | optimal |", "|---|---|---|---|---|"]
            for s in SHOW:
                row = []
                for sc in ("pin", "explicit", "basic", "optimal"):
                    xs = []
                    for r in (1, 2, 3):
                        t, _ = read_table(os.path.join(a1, f"{b}_{sc}_r{r}.txt"))
                        if t:
                            xs.append(t[s])
                    e = stat(data, b, "e_" + sc, s, reps)
                    if len(xs) != 3 or e is None:
                        row.append("n/a")
                    else:
                        ov = "overlap" if not (e[1] > max(xs) or e[2] < min(xs)) else "NO overlap"
                        row.append(f"{e[0] / st.mean(xs):.3f} ({ov})")
                L.append(f"| {fmt_size(s)} | " + " | ".join(row) + " |")
            L.append("")
    cs = os.path.join(folder, "calibration_summary.txt")
    if os.path.exists(cs):
        L += ["## Calibration thresholds chosen in the e_opt_cal runs", "", "```", open(cs).read().strip(), "```"]
    open(out, "w").write("\n".join(L) + "\n") if out else print("\n".join(L))


def j3(folder, out):
    rows = []
    L = [f"# E2 J3 tables from {os.path.basename(folder.rstrip('/'))}", ""]
    progs = [("g500_s22", "Graph500 SCALE 22 BFS mean time (s)", r"bfs  mean_time:\s*(\S+)"),
             ("ft_B", "NPB FT class B time (s)", r"Time in seconds\s*=\s*(\S+)"),
             ("is_B", "NPB IS class B time (s)", r"Time in seconds\s*=\s*(\S+)"),
             ("cg_B", "NPB CG class B time (s)", r"Time in seconds\s*=\s*(\S+)")]
    for key, title, rx in progs:
        L += [f"## {title}: mean [min-max], ratio to Pin-down (paired per repetition) and to paper Optimal", "",
              "| variant | runs ok | mean [min-max] | ratio to pin | ratio to optimal |", "|---|---|---|---|---|"]
        vals = {}
        for v in J3_VARIANTS:
            for r in (1, 2, 3):
                p = os.path.join(folder, f"{key}_{v}_r{r}.txt")
                if not os.path.exists(p):
                    continue
                txt = open(p, errors="replace").read()
                ok = ("harmonic_mean_TEPS" in txt and "Validation failed" not in txt and "No results printed" not in txt) if key.startswith("g500") \
                    else bool(re.search(r"Verification\s*=\s*SUCCESSFUL", txt))
                m = re.search(rx, txt)
                if ok and m:
                    vals.setdefault(v, {})[r] = float(m.group(1))
        for v in J3_VARIANTS:
            d = vals.get(v, {})
            if not d:
                L.append(f"| {v} | 0 | n/a | n/a | n/a |"); continue
            xs = list(d.values())

            def pr(ref):
                q = [d[r] / vals[ref][r] for r in d if ref in vals and r in vals[ref]]
                return f"{st.mean(q):.3f}" if q else "n/a"
            L.append(f"| {v} | {len(xs)} | {st.mean(xs):.3f} [{min(xs):.3f}-{max(xs):.3f}] | {pr('pin')} | {pr('optimal')} |")
        L.append("")
    cal = []
    for f in sorted(os.listdir(folder)):
        if "opt_cal" in f:
            for ln in open(os.path.join(folder, f), errors="replace"):
                if "MV2_ODP_EXT_E2: threshold" in ln or "FALLBACK" in ln:
                    cal.append(f"{f}: {ln.strip()}")
    L += ["## Calibration lines of the opt_cal runs", "", "```"] + cal + ["```"]
    open(out, "w").write("\n".join(L) + "\n") if out else print("\n".join(L))


if __name__ == "__main__":
    a = sys.argv[1:]
    if len(a) < 2 or a[0] not in ("j2", "j3"):
        print(__doc__); sys.exit(2)
    out = a[a.index("--md") + 1] if "--md" in a else None
    a1 = a[a.index("--a1") + 1] if "--a1" in a else None
    (j2(a[1], a1, out) if a[0] == "j2" else j3(a[1], out))
