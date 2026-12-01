#!/usr/bin/env python3
"""
plot.py - draw the reproduction figures from analysis/csv/*.csv
(run analysis/collect.py first). Needs Python 3 + matplotlib.

    python analysis/plot.py

Writes PNG files into analysis/figures/. Each figure says in its title which
paper figure it corresponds to. Paper values are drawn ONLY where the paper
states a number in its text (analysis/paper_values.csv), as separate markers,
because our hardware (Connect-IB, 4X SDR link) differs from the paper's
(ConnectX-4 EDR) - absolute numbers are not directly comparable.
"""
import csv
import os
from collections import defaultdict

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__))
CSV = os.path.join(HERE, "csv")
FIG = os.path.join(HERE, "figures")
os.makedirs(FIG, exist_ok=True)

LABEL = {"pin": "Pin-down", "odp": "Explicit-ODP", "iodp": "Implicit-ODP",
         "xodp": "Explicit-ODP", "basic": "Implicit-ODP-Basic", "optimal": "Implicit-ODP-Optimal"}


def read(name):
    p = os.path.join(CSV, name + ".csv")
    if not os.path.exists(p):
        return []
    with open(p) as f:
        return list(csv.DictReader(f))


def size_label(s):
    s = int(s)
    return "%dM" % (s >> 20) if s >= 1 << 20 else "%dK" % (s >> 10) if s >= 1024 else str(s)


def curves(rows, group, x, y, err=True):
    out = defaultdict(list)
    for r in rows:
        out[r[group] if isinstance(group, str) else tuple(r[g] for g in group)].append(
            (int(r[x]), float(r[y + "_mean"]), float(r[y + "_min"]), float(r[y + "_max"])))
    return {k: sorted(v) for k, v in out.items()}


def draw(ax, data, label):
    xs = [d[0] for d in data]
    ax.plot(xs, [d[1] for d in data], marker="o", ms=3, label=label)
    ax.fill_between(xs, [d[2] for d in data], [d[3] for d in data], alpha=0.2)


def finish(ax, fig, name, title, xlabel="Message size (bytes)", ylabel=""):
    ax.set_xscale("log", base=2)
    ax.set_xlabel(xlabel); ax.set_ylabel(ylabel); ax.set_title(title, fontsize=10)
    ax.grid(alpha=0.3); ax.legend(fontsize=8)
    ticks = ax.get_xticks()
    fig.tight_layout()
    fig.savefig(os.path.join(FIG, name), dpi=150)
    plt.close(fig)
    print("wrote", os.path.join(FIG, name))


def paper(fig_id, quantity_part):
    rows = read_paper()
    return [r for r in rows if r["figure"] == fig_id and quantity_part in r["quantity"]]


def read_paper():
    with open(os.path.join(HERE, "paper_values.csv")) as f:
        return list(csv.DictReader(f))


def main():
    # ---- Fig 4a / 4b: verbs latency and bandwidth --------------------------
    agg = [r for r in read("verbs_lat_agg") if r["separate"] == "0" and r["rnr_code"] == "12"]
    if agg:
        fig, ax = plt.subplots(figsize=(6, 4))
        for mode, d in curves(agg, "mode", "size", "avg_us").items():
            draw(ax, d, LABEL.get(mode, mode))
        ax.set_yscale("log")
        finish(ax, fig, "fig4a_verbs_latency.png",
               "Ours vs paper Fig. 4(a): verbs ping-pong latency, 1000 iters, no warm-up\n"
               "(band = min..max over repetitions)", ylabel="Latency (us)")
    agg = read("verbs_bw_agg")
    if agg:
        fig, ax = plt.subplots(figsize=(6, 4))
        for mode, d in curves(agg, "mode", "size", "MBps").items():
            draw(ax, d, LABEL.get(mode, mode))
        finish(ax, fig, "fig4b_verbs_bandwidth.png",
               "Ours vs paper Fig. 4(b): verbs bandwidth (window 64)", ylabel="Bandwidth (MB/s)")

    # ---- Fig 5: first-iteration cost and ODP counters with separate buffers --
    rows = [r for r in read("verbs_lat") if r["separate"] == "1" and r["role"] == "client"]
    if rows:
        fig, ax = plt.subplots(figsize=(6, 4))
        by = defaultdict(list)
        for r in rows:
            by[r["mode"]].append((int(r["size"]), float(r["first_us"]), float(r["median_us"])))
        for mode, d in by.items():
            d.sort()
            ax.plot([x[0] for x in d], [x[1] for x in d], marker="o", ms=3, label=LABEL.get(mode, mode) + " first iteration")
            ax.plot([x[0] for x in d], [x[2] for x in d], ls="--", label=LABEL.get(mode, mode) + " median")
        ax.set_yscale("log")
        finish(ax, fig, "fig5_first_iteration.png",
               "Related to paper Fig. 5: first-iteration vs median latency,\nfresh buffer per size",
               ylabel="Latency (us)")
        # paper Fig. 5 itself: pages loaded by page faults per message size,
        # summed over both sides (client row + server row), from sysfs counters
        pages = defaultdict(dict)
        for r in read("verbs_lat"):
            if r["separate"] != "1" or r["mode"] == "pin":
                continue
            kv = dict(p.split("=") for p in r["odp_counters"].split(";") if "=" in p)
            if "num_page_fault_pages" in kv:
                pages[r["mode"]][int(r["size"])] = pages[r["mode"]].get(int(r["size"]), 0) + int(kv["num_page_fault_pages"])
        if pages:
            fig2, ax2 = plt.subplots(figsize=(6, 4))
            for mode, d in sorted(pages.items()):
                xs = sorted(d)
                ax2.plot(xs, [d[x] for x in xs], marker="o", ms=3, label=LABEL.get(mode, mode) + " (both sides)")
            ax2.set_yscale("log", base=2)
            finish(ax2, fig2, "fig5_pages_loaded.png",
                   "Ours vs paper Fig. 5: pages loaded by ODP page faults per message size\n"
                   "(sysfs num_page_fault_pages, sender + receiver)", ylabel="Total num. of loaded pages")
        # counters table (text), because counter names depend on the driver
        with open(os.path.join(FIG, "fig5_odp_counters.txt"), "w") as f:
            f.write("mode,size,client_side_odp_counter_deltas\n")
            for r in sorted(rows, key=lambda r: (r["mode"], int(r["size"]))):
                f.write("%s,%s,%s\n" % (r["mode"], r["size"], r["odp_counters"]))
        print("wrote", os.path.join(FIG, "fig5_odp_counters.txt"))

    # ---- Fig 6: per-iteration latency at 1 MB, RNR sweep -------------------
    it = read("verbs_iter")
    if it:
        fig, ax = plt.subplots(figsize=(6, 4))
        by = defaultdict(list)
        for r in it:
            by[(r["mode"], r["rnr_code"])].append((int(r["iteration"]), float(r["latency_us"])))
        styles = {"pin": ":", "odp": "--", "iodp": "-"}           # line style = memory mode
        rnrs = sorted({int(k[1]) for k in by})
        cmap = plt.get_cmap("viridis")                             # colour = RNR timer code
        for (mode, rnr), d in sorted(by.items(), key=lambda kv: (kv[0][0], int(kv[0][1]))):
            d.sort()
            ax.plot([x[0] for x in d], [x[1] for x in d], lw=1.2, ls=styles.get(mode, "-"),
                    color=cmap(rnrs.index(int(rnr)) / max(1, len(rnrs) - 1)),
                    label="%s, RNR code %s" % (LABEL.get(mode, mode), rnr))
        for p in paper("Fig6", "latency"):
            ax.scatter([1 if "first" in p["quantity"] else 2], [float(p["value"])], marker="x", color="k", zorder=5)
        ax.set_xscale("log", base=2)
        ax.set_xlabel("Iteration"); ax.set_ylabel("Latency (us)")
        ax.set_title("Ours vs paper Fig. 6: per-iteration latency, 1 MB (x = paper text values)", fontsize=10)
        ax.grid(alpha=0.3); ax.legend(fontsize=7)
        fig.tight_layout(); fig.savefig(os.path.join(FIG, "fig6_per_iteration.png"), dpi=150); plt.close(fig)
        print("wrote", os.path.join(FIG, "fig6_per_iteration.png"))

    # ---- registration cost --------------------------------------------------
    reg = [r for r in read("reg") if r["size"].isdigit()]
    if reg:
        fig, ax = plt.subplots(figsize=(6, 4))
        by = defaultdict(list)
        for r in reg:
            by[r["kind"]].append((int(r["size"]), float(r["reg_us_avg"])))
        for k, d in by.items():
            d = sorted(set(d))
            ax.plot([x[0] for x in d], [x[1] for x in d], marker="o", ms=3,
                    label={"pin": "Pinned registration", "odp": "Explicit-ODP registration"}.get(k, k))
        ax.set_yscale("log")
        finish(ax, fig, "reg_cost.png", "Memory registration cost (motivation of the paper)",
               xlabel="Buffer size (bytes)", ylabel="ibv_reg_mr time (us)")

    # ---- Fig 11: MPI-level latency / bandwidth ------------------------------
    for table, val, fname, title, ylab in [
            ("proto_lat_agg", "latency_us", "fig11a_latency.png", "Ours vs paper Fig. 11(a): point-to-point latency", "Latency (us)"),
            ("proto_bw_agg", "MBps", "fig11b_bandwidth.png", "Ours vs paper Fig. 11(b): point-to-point bandwidth", "Bandwidth (MB/s)")]:
        agg = read(table)
        if not agg:
            continue
        fig, ax = plt.subplots(figsize=(6, 4))
        for (scheme, key), d in curves(agg, ("scheme", "key"), "size", val).items():
            # results obtained with the arena substitute must never look like true implicit ODP
            lab = LABEL.get(scheme, scheme) + (" (EMULATED: explicit-ODP arena)" if key == "arena" else "")
            draw(ax, d, lab)
        # our ablation (single run): Optimal without prefetch - clearly labelled, not a paper scheme
        raw = read("proto_lat" if "latency" in val else "proto_bw")
        abl = sorted((int(r["size"]), float(r[val])) for r in raw
                     if r["role"] == "client" and r["run"].startswith("optimal_noprefetch"))
        if abl:
            ax.plot([a[0] for a in abl], [a[1] for a in abl], ls=":", color="k", marker="x", ms=3,
                    label="Optimal WITHOUT prefetch (our ablation, 1 run)")
        if "latency" in val:
            ax.set_yscale("log")
        finish(ax, fig, fname, title + "\n(band = min..max over repetitions)", ylabel=ylab)

    # ---- comparison table at 256 KB (the size the paper quotes) -------------
    lines = ["quantity,scheme,ours_mean,paper,unit,ours_relative_to_pin,paper_relative_to_pin,note"]
    for table, val, fid, unit in [("proto_lat_agg", "latency_us", "Fig11a", "us"), ("proto_bw_agg", "MBps", "Fig11b", "MB/s")]:
        ours = {r["scheme"]: r for r in read(table) if r["size"] == "262144"}
        keys = {r["scheme"]: r["key"] for r in read(table) if r["size"] == "262144"}
        prows = paper(fid, "MPI")
        ppin = [float(p["value"]) for p in prows if p["scheme"] == "Pin-down"]
        opin = float(ours["pin"][val + "_mean"]) if "pin" in ours else None
        for p in prows:
            sch = {"Pin-down": "pin", "Explicit-ODP": "xodp", "Implicit-ODP-Basic": "basic",
                   "Implicit-ODP-Optimal": "optimal"}[p["scheme"]]
            o = ours.get(sch)
            note = "different hardware: compare ratios to Pin-down and not absolutes"
            if keys.get(sch) == "arena":
                note += "; ours = EMULATED implicit ODP (explicit-ODP arena)"
            orel = "%.3f" % (float(o[val + "_mean"]) / opin) if (o and opin) else "n/a"
            prel = "%.3f" % (float(p["value"]) / ppin[0]) if ppin else "n/a"
            lines.append("%s 256KB,%s,%s,%s,%s,%s,%s,%s" %
                         (fid, p["scheme"], o[val + "_mean"] if o else "not measured", p["value"], unit,
                          orel, prel, note))
    with open(os.path.join(FIG, "comparison_256KB.csv"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print("wrote", os.path.join(FIG, "comparison_256KB.csv"))


if __name__ == "__main__":
    main()
