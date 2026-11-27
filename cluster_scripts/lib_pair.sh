#!/bin/bash
#==============================================================================
# lib_pair.sh - helpers used by the PBS jobs (sourced, never run directly).
#
# Our benchmarks are two processes: a SERVER on node A and a CLIENT on node B
# that connects to A over TCP (setup only) and then over InfiniBand.
# Inside a Torque job:
#   - node A = first node in $PBS_NODEFILE (the job script runs there),
#   - node B = second distinct node; the client is started there ONLY with
#     `pbsdsh` (Torque's own task launcher). SSH is deliberately NOT used.
#     If pbsdsh does not work, the job stops with a clear error.
# Every job writes ONLY into its own new folder results/<name>_<JOBID>/
# (programs are built into results/<name>_<JOBID>/bin).
#==============================================================================

RUN_TIMEOUT=600     # seconds; one benchmark run never takes longer than this

pair_init() {
    # REPO_ROOT is resolved and validated by the job script before sourcing us;
    # PBS_O_WORKDIR is only a last resort.
    REPO="${REPO_ROOT:-${PBS_O_WORKDIR:-}}"
    if [ -z "$REPO" ] || [ ! -f "$REPO/build.sh" ] || [ ! -d "$REPO/src" ]; then
        echo "ERROR: repository root '$REPO' is not valid (needs build.sh and src/)."
        return 1
    fi
    if [ -z "${PBS_JOBID:-}" ] || [ -z "${PBS_NODEFILE:-}" ]; then
        echo "ERROR: not inside a PBS job (PBS_JOBID / PBS_NODEFILE unset)."
        return 1
    fi
    JOBTAG="${PBS_JOBID%%.*}"
    OUT="$REPO/results/$1_$JOBTAG"
    if [ -e "$OUT" ]; then
        echo "ERROR: $OUT already exists - refusing to overwrite earlier results."
        return 1
    fi
    mkdir -p "$OUT" || return 1
    BIN="$OUT/bin"
    mapfile -t NODES < <(sort -u "$PBS_NODEFILE")
    NODE_A="${NODES[0]}"
    NODE_B="${NODES[1]:-}"
    echo "job=$PBS_JOBID nodeA=$NODE_A nodeB=$NODE_B repo=$REPO out=$OUT"
    if [ -z "$NODE_B" ]; then
        echo "ERROR: the job got only one node; two different nodes are required."
        return 1
    fi
    # pbsdsh may send task output to the job log, so the test writes to a file
    if ! command -v pbsdsh >/dev/null 2>&1; then
        echo "ERROR: pbsdsh (Torque task launcher) not found on $(hostname). Stopping."
        echo "       This job needs pbsdsh to start the client on the second node; SSH is not used."
        return 1
    fi
    rm -f "$OUT/.launch_test"
    pbsdsh -h "$NODE_B" /bin/bash -c "hostname > '$OUT/.launch_test'" > "$OUT/pbsdsh_test.log" 2>&1
    if [ ! -s "$OUT/.launch_test" ]; then
        echo "ERROR: pbsdsh could not start a process on $NODE_B. Stopping (SSH is not used)."
        echo "       pbsdsh messages:"; cat "$OUT/pbsdsh_test.log"
        return 1
    fi
    echo "remote launcher: pbsdsh (test on $(cat "$OUT/.launch_test") OK)"
}

run_remote() {   # run_remote "<shell command>"  (runs on NODE_B via pbsdsh, waits for it)
    pbsdsh -h "$NODE_B" /bin/bash -c "$1"
}

# stop the local server if it is still running 60 s after the client ended
reap_server() {
    local spid=$1 i
    for i in $(seq 1 60); do
        kill -0 "$spid" 2>/dev/null || break
        sleep 1
    done
    if kill -0 "$spid" 2>/dev/null; then
        echo "   server still running after client ended -> stopped"
        kill "$spid" 2>/dev/null
    fi
    wait "$spid" 2>/dev/null
}

# run_pair <name> <program> "<arguments for both sides>"
#   writes $OUT/<name>.server.txt and $OUT/<name>.client.txt
run_pair() {
    local name="$1" prog="$2" args="$3"
    local port=$(( 20000 + RANDOM % 20000 ))
    echo "[$(date +%T)] $name : $prog $args"
    timeout $RUN_TIMEOUT "$BIN/$prog" $args -p $port > "$OUT/$name.server.txt" 2>&1 &
    local spid=$!
    sleep 1
    run_remote "cd '$REPO' && timeout $RUN_TIMEOUT '$BIN/$prog' $args -p $port -c $NODE_A > '$OUT/$name.client.txt' 2>&1"
    reap_server $spid
    if grep -q '^DONE' "$OUT/$name.client.txt" 2>/dev/null && grep -q '^DONE' "$OUT/$name.server.txt" 2>/dev/null; then
        echo "   ok"
    else
        echo "   PROBLEM - last client lines:"; tail -5 "$OUT/$name.client.txt" 2>/dev/null
        echo "   last server lines:";          tail -5 "$OUT/$name.server.txt" 2>/dev/null
    fi
}

# run_pair_cmd <name> "<server command>" "<client command with %SERVER%>"   (for perftest)
run_pair_cmd() {
    local name="$1" scmd="$2" ccmd="${3//%SERVER%/$NODE_A}"
    echo "[$(date +%T)] $name"
    timeout 300 bash -c "$scmd" > "$OUT/$name.server.txt" 2>&1 &
    local spid=$!
    sleep 2
    run_remote "timeout 300 $ccmd > '$OUT/$name.client.txt' 2>&1"
    reap_server $spid
}
