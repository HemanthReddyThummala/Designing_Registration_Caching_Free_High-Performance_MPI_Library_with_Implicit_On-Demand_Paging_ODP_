#!/usr/bin/env python
"""
collect.py - turn raw benchmark outputs into CSV tables.

Usage (works with Python 2.7 and 3.x, no extra packages):
    python analysis/collect.py ~/odp_results/verbs_12345 ~/odp_results/mpi_12346 ...
    python analysis/collect.py ~/odp_results/*    (all result folders)
(result folders live outside the repository - see DECISIONS D-016)

Writes into analysis/csv/:
    verbs_lat.csv, verbs_bw.csv, verbs_iter.csv, reg.csv, probe.csv,
    proto_lat.csv, proto_bw.csv, validation.csv, summary.csv,
    and *_agg.csv files with mean / min / max over repetitions.

Only lines actually printed by the programs are used - nothing is invented.
"""
from __future__ import print_function
import csv
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUTDIR = os.path.join(HERE, "csv")

TABLES = {
    # prefix      -> (csv name, header)
    "LAT,":  ("verbs_lat", ["job", "run", "mode", "role", "size", "iters", "warmup", "separate", "rnr_code",
                            "avg_us", "median_us", "min_us", "max_us", "first_us", "second_us", "reg_us",
                            "vmpin_kb", "odp_counters"]),
    "BW,":   ("verbs_bw", ["job", "run", "mode", "role", "size", "iters", "window", "rnr_code", "MBps",
                           "first_window_us", "vmpin_kb", "odp_counters"]),
    "ITER,": ("verbs_iter", ["job", "run", "mode", "size", "rnr_code", "iteration", "latency_us"]),
    "REG,":  ("reg", ["job", "run", "kind", "size", "reps", "reg_us_avg", "dereg_us_avg", "first_reg_us"]),
}
PROTO = {
    "LAT,": ("proto_lat", ["job", "run", "scheme", "key", "role", "size", "latency_us", "new_registrations",
                           "cache_hits", "copied_bytes", "vmpin_kb", "odp_counters"]),
    "BW,":  ("proto_bw", ["job", "run", "scheme", "key", "role", "size", "MBps", "new_registrations",
                          "cache_hits", "copied_bytes", "vmpin_kb", "odp_counters"]),
}


def kv_line(line):
    """'SUMMARY,a=1,b=x' -> dict"""
    d = {}
    for part in line.strip().split(",")[1:]:
        if "=" in part:
            k, v = part.split("=", 1)
            d[k] = v
    return d


def main(folders):
    if not folders:
        print(__doc__)
        return 1
    rows = {}
    def add(table, header, row):
        rows.setdefault(table, (header, []))[1].append(row)

    for folder in folders:
        job = os.path.basename(os.path.normpath(folder))
        for fn in sorted(os.listdir(folder)):
            if not fn.endswith(".txt") or fn == "job_log.txt":   # job log repeats lines
                continue
            run = fn[:-4]
            path = os.path.join(folder, fn)
            is_proto = False
            with open(path) as f:
                lines = f.readlines()
            for ln in lines:
                if ln.startswith("INFO,") and "scheme=" in ln:
                    is_proto = True
            for ln in lines:
                ln = ln.strip()
                if ln.startswith("FATAL") or ln.startswith("REG_FAIL") or "implicit_odp_registration=FAILED" in ln:
                    add("errors", ["job", "run", "line"], [job, run, ln])
                elif ln.startswith("PROBE,") or ln.startswith("PROBE_"):
                    add("probe", ["job", "run", "line"], [job, run, ln])
                elif ln.startswith("VALIDATION,"):
                    p = ln.split(",")
                    add("validation", ["job", "run", "scheme", "key", "role", "bytes_checked", "errors", "result"],
                        [job, run] + p[1:4] + [p[4].split("=")[1], p[5].split("=")[1], p[6]])
                elif ln.startswith("SUMMARY,"):
                    d = kv_line(ln)
                    keys = ["scheme", "key", "role", "registrations", "cache_hits", "cache_entries", "pinned_bytes",
                            "odp_registered_bytes", "vmpin_kb", "prefetches", "prefetch_failures",
                            "unexpected_msgs", "copied_bytes"]
                    add("summary", ["job", "run"] + keys, [job, run] + [d.get(k, "") for k in keys])
                else:
                    table_set = PROTO if is_proto else TABLES
                    for prefix, (table, header) in table_set.items():
                        if ln.startswith(prefix):
                            vals = ln.split(",", len(header) - 2)[1:]  # keep counters field intact
                            add(table, header, [job, run] + vals)

    if not os.path.isdir(OUTDIR):
        os.makedirs(OUTDIR)
    for table, (header, data) in sorted(rows.items()):
        out = os.path.join(OUTDIR, table + ".csv")
        with open(out, "w") as f:
            w = csv.writer(f)
            w.writerow(header)
            w.writerows(data)
        print("wrote %-28s %5d rows" % (out, len(data)))

    aggregate(rows)
    return 0


def aggregate(rows):
    """mean/min/max over repetitions for the main curves (client side only)."""
    specs = [
        ("verbs_lat", ["mode", "separate", "rnr_code", "size"], "avg_us", lambda r: r["role"] == "client" and r["run"].startswith("lat_")),
        ("verbs_bw", ["mode", "size"], "MBps", lambda r: r["role"] == "client" and r["run"].startswith("bw_")),
        ("proto_lat", ["scheme", "key", "size"], "latency_us", lambda r: r["role"] == "client" and "smoke" not in r["run"] and "noprefetch" not in r["run"] and "nopf" not in r["run"]),
        ("proto_bw", ["scheme", "key", "size"], "MBps", lambda r: r["role"] == "client" and "smoke" not in r["run"] and "noprefetch" not in r["run"] and "nopf" not in r["run"]),
    ]
    for table, keys, val, filt in specs:
        if table not in rows:
            continue
        header, data = rows[table]
        groups = {}
        for row in data:
            r = dict(zip(header, row))
            if not filt(r):
                continue
            k = tuple(r[x] for x in keys)
            try:
                groups.setdefault(k, []).append(float(r[val]))
            except ValueError:
                pass
        out = os.path.join(OUTDIR, table + "_agg.csv")
        with open(out, "w") as f:
            w = csv.writer(f)
            w.writerow(keys + ["n", val + "_mean", val + "_min", val + "_max"])
            for k in sorted(groups, key=lambda t: tuple(int(x) if re.match(r"^\d+$", x) else x for x in t)):
                v = groups[k]
                w.writerow(list(k) + [len(v), "%.3f" % (sum(v) / len(v)), "%.3f" % min(v), "%.3f" % max(v)])
        print("wrote %-28s %5d groups" % (out, len(groups)))


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
