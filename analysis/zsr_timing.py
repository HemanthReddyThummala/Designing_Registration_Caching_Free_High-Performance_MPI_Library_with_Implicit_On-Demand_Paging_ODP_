#!/usr/bin/env python3
"""Per-message cost breakdown of Implicit-ODP-Optimal (ZSR) from the
MV2_ODP_ZSR_STATS lines (MV2_ODP_ZSR_TIMING=1, D-037).

    python -X utf8 analysis/zsr_timing.py results/<folder>

For every run file (<test>_<variant>[_r<N>].txt) with ZSR stats, prints per
process: messages posted/sent and the mean ns per message of each step, and
the poll counters. Values are sums over the run divided by message counts, so
they include warm-up iterations of the benchmark.
"""
import glob
import os
import re
import sys

if len(sys.argv) < 2:
    sys.exit(__doc__)
d = sys.argv[1]
rows = []
for f in sorted(glob.glob(os.path.join(d, "*.txt"))):
    name = os.path.basename(f)[:-4]
    for line in open(f, errors="replace"):
        if not line.startswith("MV2_ODP_ZSR_STATS"):
            continue
        kv = dict(t.split("=", 1) for t in line.split()[1:] if "=" in t)
        rows.append((name, kv))

if not rows:
    sys.exit("no MV2_ODP_ZSR_STATS lines found in " + d)


def per(kv, num, den):
    n = int(kv.get(den, 0))
    return float(kv.get(num, 0)) / n if n else float("nan")


print("| run | host | lean | recv posted | sends | recv post ns/msg (prefetch) | send post ns/msg (prefetch) "
      "| poll+complete ns per recv | send CQE->complete ns | polls | empty | skipped |")
print("|---|---|---|---|---|---|---|---|---|---|---|---|")
for name, kv in rows:
    print("| %s | %s | %s | %s | %s | %.0f (%.0f) | %.0f (%.0f) | %.0f | %.0f | %s | %s | %s |" % (
        name, kv.get("host", "?").split(".")[0], kv.get("lean"), kv.get("recv_posted"), kv.get("sends"),
        per(kv, "recv_post_ns", "recv_posted"), per(kv, "recv_prefetch_ns", "recv_posted"),
        per(kv, "send_post_ns", "sends"), per(kv, "send_prefetch_ns", "sends"),
        per(kv, "poll_and_complete_ns", "recv_posted"),
        per(kv, "send_cqe_to_complete_ns", "send_cqe_to_complete_n"),
        kv.get("polls"), kv.get("polls_empty"), kv.get("polls_skipped")))
