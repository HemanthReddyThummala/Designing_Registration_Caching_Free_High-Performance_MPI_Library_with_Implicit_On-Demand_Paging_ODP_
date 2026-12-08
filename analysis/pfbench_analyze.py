#!/usr/bin/env python3
"""Job 32 (prefetch micro-benchmark, D-042): acceptance checks and statistics.

    python -X utf8 analysis/pfbench_analyze.py results/pfbench_<JOBID>

A run is ACCEPTED only if every check below passes:
  1. its output file exists and the OSU table has every expected size;
  2. one MV2_ODP_BIND line per rank: rank r ran on compute00 (r < PPN) or
     compute01, bound to exactly the planned CPU of its local rank;
  3. the library mode matches the variant (pin / implicit, zsr_pf_mode);
  4. prefetch completeness:
       direct call (optimal): prefetch_failures = 0 and
         prefetches >= zsr_recvs_posted + zsr_sends on every rank;
       helper modes (pf3t, pf4*): one MV2_ODP_PF_STATS line per rank with
         requested = enqueued = done, failed = 0, dropped = 0, pending = 0,
         and requested = zsr_recvs_posted + zsr_sends;
  5. helper placement (from MV2_ODP_PF_STATS helper_cpus and topology.txt):
       pf4sib  : helper = the other hardware thread of the rank's CPU;
       pf4spare: helper = planned spare CPU of the local rank, on the rank's
                 socket, and not a hardware thread of ANY rank's core on that node;
       pf3t    : recorded only (expected: inherits the rank's CPU).
Plus, per configuration: the gate passed and every variant's data check passed.
A variant/size result is reported only if all repetitions were accepted.

Printed per configuration: mean (min-max) per size and variant, ratios to the
direct-call Optimal (paper settings), to Pin-down and to no-prefetch, and the
prefetch cost table (MPI-thread time per prefetch point, helper call time,
enqueue->done latency, helper CPU time, max queue depth, drain time).
"""
import glob
import os
import re
import statistics as st
import sys

d = sys.argv[1].rstrip("/\\")
VARS = ["pin", "optimal", "optimal_pf0", "optimal_pf3t", "optimal_pf4sib", "optimal_pf4spare"]
LABEL = {"pin": "Pin-down", "optimal": "Optimal, paper settings (direct call)",
         "optimal_pf0": "no prefetch (variant)", "optimal_pf3t": "pf3 helper, inherited binding (variant)",
         "optimal_pf4sib": "pf4 sibling (experimental)", "optimal_pf4spare": "pf4 spare core (experimental)"}
PFMODE = {"optimal": 1, "optimal_pf0": 0, "optimal_pf3t": 3, "optimal_pf4sib": 4, "optimal_pf4spare": 4}
CFG = {
    "c1": dict(np=2, ppn=1, cpus=[2], spare=[4], benches=[("latency", 1, 1 << 22), ("bw", 1, 1 << 22)]),
    "c2": dict(np=8, ppn=4, cpus=[0, 1, 2, 3], spare=[4, 5, 6, 7],
               benches=[("mbwmr", 1 << 14, 1 << 22), ("multilat", 1 << 14, 1 << 22)]),
}
REPS = 3

# topology: host -> cpu -> (pkg, set of siblings)
topo = {}
tf = os.path.join(d, "topology.txt")
if os.path.exists(tf):
    for line in open(tf, errors="replace"):
        m = re.match(r"^(\S+) cpu=(\d+) pkg=(\d+) siblings=(\S+)", line)
        if m:
            sib = set()
            for part in m.group(4).split(","):
                if "-" in part:
                    a, b = part.split("-")
                    sib.update(range(int(a), int(b) + 1))
                elif part:
                    sib.add(int(part))
            topo.setdefault(m.group(1), {})[int(m.group(2))] = (int(m.group(3)), sib)


def kv(line):
    return dict(x.split("=", 1) for x in line.split()[1:] if "=" in x)


def short(h):
    return h.split(".")[0]


def parse_run(path, cfg, var):
    """returns (table {size: value or (bw, rate)}, prefetch info dict, list of problems)"""
    c = CFG[cfg]
    if not os.path.exists(path):
        return None, None, ["missing"]
    txt = open(path, errors="replace").read()
    prob = []
    table = {}
    for line in txt.splitlines():
        m = re.match(r"^(\d+)\s+([\d.]+)(?:\s+([\d.]+))?\s*$", line)
        if m:
            table[int(m.group(1))] = float(m.group(2))
    lines = txt.splitlines()
    stats = [kv(l) for l in lines if l.startswith("MV2_ODP_STATS ")]
    binds = [kv(l) for l in lines if l.startswith("MV2_ODP_BIND ")]
    pfs = [kv(l) for l in lines if l.startswith("MV2_ODP_PF_STATS ")]
    zsr = [kv(l) for l in lines if l.startswith("MV2_ODP_ZSR_STATS ")]
    # 2. binding of every rank
    if len(binds) != c["np"]:
        prob.append("bind lines %d != %d" % (len(binds), c["np"]))
    rank_cpu = {}                                    # host -> list of rank CPUs
    for b in binds:
        r = int(b.get("rank", -1))
        host = short(b.get("host", "?"))
        exp_host = "compute00" if r < c["ppn"] else "compute01"
        exp_cpu = str(c["cpus"][r % c["ppn"]]) if r >= 0 else "?"
        if host != exp_host or b.get("cpus") != exp_cpu or b.get("ncpus") != "1":
            prob.append("rank %d on %s cpus=%s (expected %s cpu %s)" % (r, host, b.get("cpus"), exp_host, exp_cpu))
        if b.get("cpus", "").isdigit():
            rank_cpu.setdefault(host, []).append(int(b["cpus"]))
    # 3. mode
    for s in stats:
        mode = s.get("mode")
        if var == "pin":
            if mode != "pin":
                prob.append("mode %s" % mode)
        else:
            if mode != "implicit" or s.get("zsr") != "1" or int(s.get("zsr_pf_mode", -9)) != PFMODE[var]:
                prob.append("mode %s zsr %s pf %s" % (mode, s.get("zsr"), s.get("zsr_pf_mode")))
    if len(stats) != c["np"]:
        prob.append("stats lines %d != %d" % (len(stats), c["np"]))
    info = {}
    if var != "pin":
        zp = {z["pid"]: z for z in zsr}
        st_by_pid = {s["pid"]: s for s in stats}
        pts = sum(int(z.get("recv_posted", 0)) + int(z.get("sends", 0)) for z in zsr)
        pf_ns = sum(int(z.get("recv_prefetch_ns", 0)) + int(z.get("send_prefetch_ns", 0)) for z in zsr)
        info["mpi_thread_ns_per_point"] = pf_ns / pts if pts else None
        info["points"] = pts
        if var == "optimal":
            for pid, s in st_by_pid.items():
                z = zp.get(pid, {})
                need = int(z.get("recv_posted", 0)) + int(z.get("sends", 0))
                if int(s.get("prefetch_failures", 1)) != 0 or int(s.get("prefetches", 0)) < need:
                    prob.append("direct prefetch incomplete pid %s" % pid)
        if var in ("optimal_pf3t", "optimal_pf4sib", "optimal_pf4spare"):
            if len(pfs) != c["np"]:
                prob.append("pf stats lines %d != %d" % (len(pfs), c["np"]))
            agg = dict(done=0, call_ns=0, lat_ns=0, cpu_ns=0, call_max=0, lat_max=0, depth=0, drain=0)
            for p in pfs:
                z = zp.get(p["pid"], {})
                need = int(z.get("recv_posted", 0)) + int(z.get("sends", 0))
                req, enq, done = int(p["requested"]), int(p["enqueued"]), int(p["done"])
                if not (req == enq == done == need) or p["failed"] != "0" or p["dropped"] != "0" or p["pending"] != "0":
                    prob.append("rank %s prefetch req=%d enq=%d done=%d need=%d failed=%s dropped=%s pending=%s"
                                % (p.get("rank"), req, enq, done, need, p["failed"], p["dropped"], p["pending"]))
                agg["done"] += done
                agg["call_ns"] += int(p["call_ns"]); agg["lat_ns"] += int(p["enq_to_done_ns"])
                agg["cpu_ns"] += int(p["helper_cpu_ns"])
                agg["call_max"] = max(agg["call_max"], int(p["call_max_ns"]))
                agg["lat_max"] = max(agg["lat_max"], int(p["enq_to_done_max_ns"]))
                agg["depth"] = max(agg["depth"], int(p["max_queue_depth"]))
                agg["drain"] = max(agg["drain"], int(p["drain_ns"]))
                # 5. helper placement
                host = short(p.get("host", "?"))
                hc = p.get("helper_cpus", "?")
                rc = p.get("rank_cpus", "?")
                if var == "optimal_pf3t":
                    info.setdefault("pf3_helper_cpus", set()).add("%s->%s" % (rc, hc))
                    continue
                if not hc.isdigit() or not rc.isdigit():
                    prob.append("helper/rank cpus not single: %s / %s" % (hc, rc))
                    continue
                hcpu, rcpu = int(hc), int(rc)
                t = topo.get(host, {})
                if rcpu not in t or hcpu not in t:
                    prob.append("no topology for %s cpu %d/%d" % (host, rcpu, hcpu))
                    continue
                if var == "optimal_pf4sib":
                    if hcpu == rcpu or hcpu not in t[rcpu][1]:
                        prob.append("sibling helper %d is not the sibling of rank cpu %d" % (hcpu, rcpu))
                else:
                    lr = CFG[cfg]["cpus"].index(rcpu) if rcpu in CFG[cfg]["cpus"] else -1
                    if lr < 0 or hcpu != CFG[cfg]["spare"][lr]:
                        prob.append("spare helper %d not planned for rank cpu %d" % (hcpu, rcpu))
                    if t[hcpu][0] != t[rcpu][0]:
                        prob.append("spare helper %d on another socket" % hcpu)
                    for other in rank_cpu.get(host, []):
                        if other in t and hcpu in t[other][1]:
                            prob.append("spare helper %d shares a core with rank cpu %d" % (hcpu, other))
            if agg["done"]:
                info["helper_call_us"] = agg["call_ns"] / agg["done"] / 1e3
                info["helper_lat_us"] = agg["lat_ns"] / agg["done"] / 1e3
                info["helper_call_max_us"] = agg["call_max"] / 1e3
                info["helper_lat_max_us"] = agg["lat_max"] / 1e3
                info["helper_cpu_ms"] = agg["cpu_ns"] / 1e6 / max(1, len(pfs))
                info["max_depth"] = agg["depth"]
                info["drain_ms"] = agg["drain"] / 1e6
    return table, info, prob


def fmt(x, nd=1):
    return "—" if x is None else ("%.*f" % (nd, x))


gate = open(os.path.join(d, "gate.txt"), errors="replace").read() if os.path.exists(os.path.join(d, "gate.txt")) else ""
print("# %s: prefetch micro-benchmark\n" % os.path.basename(d))
print("Labels: **Optimal, paper settings (direct call)** is the reproduction scheme; pf0 and pf3 are named variants; "
      "**pf4 is our experimental realisation, never the paper's measured result**.\n")
for cfg, c in CFG.items():
    print("## Configuration %s: %d ranks, %d per node, rank CPUs %s, spare helper CPUs %s\n"
          % (cfg, c["np"], c["ppn"], c["cpus"], c["spare"]))
    ok_gate = re.search(r"^%s gate: got \[compute00:%d compute01:%d \]" % (cfg, c["ppn"], c["ppn"]), gate, re.M)
    print("- gate: %s" % ("PASS" if ok_gate else "FAIL/missing"))
    checks_ok = True
    for v in VARS:
        f = os.path.join(d, "%s_check_%s.txt" % (cfg, v))
        t = open(f, errors="replace").read() if os.path.exists(f) else ""
        passed = re.search(r"^MPI_(ODP|PAIRS)_CHECK PASS", t, re.M) is not None
        _, _, pr = parse_run(f, cfg, v) if t else (None, None, ["missing"])
        pr = [p for p in pr if not p.startswith("pf stats") or v not in ("pin", "optimal", "optimal_pf0")]
        checks_ok &= passed and not pr
        print("- data check %s: %s%s" % (v, "PASS" if passed else "FAIL/missing", "" if not pr else " — " + "; ".join(pr[:3])))
    res, infos, rejected = {}, {}, []
    for bench, lo, hi in c["benches"]:
        for v in VARS:
            for rep in range(1, REPS + 1):
                f = os.path.join(d, "%s_%s_%s_r%d.txt" % (cfg, bench, v, rep))
                table, info, pr = parse_run(f, cfg, v)
                sizes = [s for s in (table or {}) if lo <= s <= hi]
                need = [1 << k for k in range(lo.bit_length() - 1, hi.bit_length())]
                if table is not None and [s for s in need if s not in table]:
                    pr.append("missing sizes")
                if pr:
                    rejected.append("%s %s r%d: %s" % (bench, v, rep, "; ".join(pr[:4])))
                    continue
                for s in sizes:
                    res.setdefault((bench, v, s), []).append(table[s])
                if info:
                    infos.setdefault(v, []).append(info)
    print("- rejected runs: %d%s" % (len(rejected), "" if not rejected else ""))
    for r in rejected:
        print("  - " + r)
    if not ok_gate or not checks_ok:
        print("\n**Configuration not accepted (gate or data check failed); no numbers are reported.**\n")
        continue
    for bench, lo, hi in c["benches"]:
        unit = {"latency": "µs", "multilat": "µs", "bw": "MB/s", "mbwmr": "MB/s"}[bench]
        sizes = [1 << k for k in range(max(lo, 1 << 14).bit_length() - 1, hi.bit_length())]
        print("\n### %s (%s, mean of %d reps, min–max)\n" % (bench, unit, REPS))
        print("| size | " + " | ".join(LABEL[v] for v in VARS) + " |")
        print("|---" * (len(VARS) + 1) + "|")
        for s in sizes:
            cells = []
            for v in VARS:
                x = res.get((bench, v, s), [])
                cells.append("%s (%s–%s)" % (fmt(st.mean(x)), fmt(min(x)), fmt(max(x))) if len(x) == REPS else "n/a")
            print("| %s | %s |" % ("%dK" % (s >> 10) if s < 1 << 20 else "%dM" % (s >> 20), " | ".join(cells)))
        print("\n**Ratios of means (time-like: latency; for bandwidth the ratio is inverted so that > 1 = slower):**\n")
        refs = [("optimal", "vs direct call"), ("pin", "vs Pin-down"), ("optimal_pf0", "vs no prefetch")]
        print("| size | variant | " + " | ".join(r[1] for r in refs) + " |")
        print("|---|---|---|---|---|")
        for s in sizes:
            for v in ["optimal_pf3t", "optimal_pf4sib", "optimal_pf4spare", "optimal_pf0", "optimal"]:
                x = res.get((bench, v, s), [])
                if len(x) != REPS:
                    continue
                cells = []
                for rv, _ in refs:
                    y = res.get((bench, rv, s), [])
                    if len(y) != REPS or rv == v:
                        cells.append("—")
                        continue
                    r = st.mean(x) / st.mean(y)
                    cells.append("%.2f" % (r if unit == "µs" else 1 / r))
                print("| %s | %s | %s |" % ("%dK" % (s >> 10) if s < 1 << 20 else "%dM" % (s >> 20), LABEL[v], " | ".join(cells)))
    print("\n### Prefetch cost (mean over accepted runs of all benchmarks of this configuration)\n")
    print("| variant | MPI-thread time per prefetch point (µs) | helper call (µs) mean / max | enqueue→done (µs) mean / max | helper CPU per rank per run (ms) | max queue depth | drain at finalize (ms) | pf3 rank→helper CPUs |")
    print("|---|---|---|---|---|---|---|---|")
    for v in VARS[1:]:
        L = infos.get(v, [])
        if not L:
            continue
        g = lambda k: [i[k] for i in L if i.get(k) is not None]
        mt = g("mpi_thread_ns_per_point")
        row = [fmt(st.mean(mt) / 1e3, 2) if mt else "—"]
        if g("helper_call_us"):
            row += ["%.1f / %.1f" % (st.mean(g("helper_call_us")), max(g("helper_call_max_us"))),
                    "%.1f / %.1f" % (st.mean(g("helper_lat_us")), max(g("helper_lat_max_us"))),
                    fmt(st.mean(g("helper_cpu_ms")), 1), str(max(g("max_depth"))), fmt(max(g("drain_ms")), 2)]
        else:
            row += ["—"] * 5
        row.append(", ".join(sorted(set().union(*[i.get("pf3_helper_cpus", set()) for i in L]))) or "—")
        print("| %s | %s |" % (LABEL[v], " | ".join(row)))
    print()
